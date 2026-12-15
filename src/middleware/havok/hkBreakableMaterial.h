// hkpBreakableMaterial and its shape-specific multi-materials (Havok destruction): a
// breakable body's material can differ per sub-shape. Each multi-material keeps a list
// of sub-materials and finds the one of a shape key through the index the shape stores
// for that key: per instance (static compound), per child (list shape) or per subpart
// (extended mesh).
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk::breakable {

using ShapeKey = std::uint32_t;
using MaterialIndex = std::int16_t;

class Material;

// Shape layouts the materials read (console offsets).
struct ShapeHeader {
    std::uint8_t pad00[8];
    std::uint8_t type;   // +0x08 hkcdShapeType
};

// A shape of type 9 wraps the real shape (its child at +0x34) and is looked through.
constexpr std::uint8_t kWrapperShapeType = 9;
struct WrapperShapeView : ShapeHeader {
    std::uint8_t pad09[0x34 - 0x09];
    const ShapeHeader* child;   // +0x34
};

struct StaticCompoundShapeView {
    std::uint8_t pad00[0x2C];
    const MaterialIndex* instanceMaterialIndices;   // +0x2C, one per instance
};

struct ListShapeView : ShapeHeader {
    struct ChildInfo {
        std::uint8_t pad00[8];
        MaterialIndex materialIndex;   // +0x08 (the child's user index)
        std::uint8_t pad0A[6];
    };
    std::uint8_t pad09[0x18 - 0x09];
    const ChildInfo* childInfo;   // +0x18
};

struct ExtendedMeshShapeView : ShapeHeader {
    struct TrianglesSubpart {   // 0x70 bytes
        std::uint8_t pad00[2];
        MaterialIndex materialIndex;   // +0x02
        std::uint8_t pad04[0x70 - 4];
    };
    struct ShapesSubpart {      // 0x40 bytes
        std::uint8_t pad00[2];
        MaterialIndex materialIndex;
        std::uint8_t pad04[0x40 - 4];
    };
    std::uint8_t pad09[0xB4 - 0x09];
    int numBitsForSubpartIndex;           // +0xB4
    const TrianglesSubpart* trianglesSubparts;   // +0xB8
    std::uint8_t padBC[0xC4 - 0xBC];
    const ShapesSubpart* shapesSubparts;  // +0xC4
};

// hkpBreakableMaterial: strength plus a type/flags word, and an optional
// reference-counted properties object.
class Material : public hk::ReferencedObject {
public:
    Material() = default;
    Material(const Material&) = delete;
    Material& operator=(const Material&) = delete;
    // Drops the reference on the properties.
    ~Material() override;

protected:
    // Copies strength, flags and type and shares the properties (one more reference).
    void copyBaseFrom(const Material& other);

    float m_strength = 0.0f;               // +0x08
    std::uint16_t m_flags = 0;             // +0x0C
    std::uint8_t m_numBitsPerSubpart = 0;  // +0x0E
    std::uint8_t m_typeAndFlags = 0;       // +0x0F (type in the high nibble)
    hk::ReferencedObject* m_properties = nullptr;   // +0x10
};

// hkpSimpleBreakableMaterial: one material for the whole body.
class SimpleMaterial : public Material {
public:
    struct FinishLoading {};
    SimpleMaterial() = default;
    // Packfile finish constructor: when finishing a load, the type word is reset to
    // "simple" with its flag bit set.
    SimpleMaterial(FinishLoading, bool finishing);
    // A new reference-counted copy.
    SimpleMaterial* duplicate() const;
};

// hkpBreakableMultiMaterial::InverseMapping: for each sub-material, the range of
// sub-shape ids that use it.
class InverseMapping : public hk::ReferencedObject {
public:
    struct Descriptor {
        std::uint16_t firstSubShapeIndex;
        std::uint16_t numSubShapes;
    };
    ~InverseMapping() override;
    // Deleting destructor: destroys and returns the object's memory to the heap.
    static void destroyAndFree(InverseMapping* mapping);

    Array<Descriptor> m_descriptors;     // +0x08
    Array<std::uint32_t> m_subShapeIds;  // +0x14
};

// hkpBreakableMultiMaterial: the sub-materials, indexed by the shape's material indices.
class MultiMaterial : public Material {
public:
    // Drops the inverse mapping and every sub-material (last to first).
    ~MultiMaterial() override;
    // Deleting destructors of the multi-material and of its shape-specific
    // subclasses (none of which add members).
    static void destroyAndFree(MultiMaterial* material);

protected:
    MultiMaterial() = default;
    // The copy shares the sub-materials and the inverse mapping (one more reference
    // on each).
    void copyFrom(const MultiMaterial& other);

    Material* subMaterial(MaterialIndex index) const { return m_subMaterials[index]; }
    // Appends one index per key, found by `indexOf`.
    template <typename IndexOf>
    static void appendIndices(const Array<ShapeKey>& keys, Array<MaterialIndex>& out, IndexOf indexOf);

    Array<Material*> m_subMaterials;            // +0x14
    InverseMapping* m_inverseMapping = nullptr; // +0x20
};

class StaticCompoundMaterial : public MultiMaterial {
public:
    ~StaticCompoundMaterial() override;
    // A new reference-counted copy.
    StaticCompoundMaterial* duplicate() const;
    // Shape keys of a static compound become instance (sub-shape) ids.
    void convertShapeKeysToSubShapeIds(Array<ShapeKey>& keys) const;
    MaterialIndex getSubShapeMaterialIndex(const StaticCompoundShapeView& shape, std::uint32_t subShapeId) const;
    Material* getShapeKeyMaterial(const StaticCompoundShapeView& shape, ShapeKey key) const;
    void getSubShapeMaterialIndices(const StaticCompoundShapeView& shape, const Array<std::uint32_t>& subShapeIds,
                                    Array<MaterialIndex>& out) const;
};

class ListShapeMaterial : public MultiMaterial {
public:
    ~ListShapeMaterial() override;
    ListShapeMaterial* duplicate() const;
    MaterialIndex getSubShapeMaterialIndex(const ShapeHeader& shape, ShapeKey key) const;
    Material* getShapeKeyMaterial(const ShapeHeader& shape, ShapeKey key) const;
    void getSubShapeMaterialIndices(const ShapeHeader& shape, const Array<ShapeKey>& keys,
                                    Array<MaterialIndex>& out) const;
};

class ExtendedMeshMaterial : public MultiMaterial {
public:
    ~ExtendedMeshMaterial() override;
    ExtendedMeshMaterial* duplicate() const;
    // Shape keys keep only their subpart bits.
    void convertShapeKeysToSubpartKeys(Array<ShapeKey>& keys) const;
    MaterialIndex getSubShapeMaterialIndex(const ShapeHeader& shape, ShapeKey key) const;
    Material* getShapeKeyMaterial(const ShapeHeader& shape, ShapeKey key) const;
};

} // namespace hk::breakable
