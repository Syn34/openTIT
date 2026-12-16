// hkpStorageExtendedMeshShape: an extended mesh that keeps its own copy of every subpart
// added to it, so the caller's vertex, index and material buffers can go away.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk {

class StorageExtendedMeshShape : public ExtendedMeshShape {
public:
    // hkpStorageExtendedMeshShape::Material: a mesh material with its own surface values.
    struct Material {
        std::uint32_t filterInfo = 0;
        std::uint16_t restitution = 0;        // hkHalf 0.0
        std::uint16_t friction = 0x3F80;      // hkHalf 1.0
        std::uint32_t userData = 0;
    };

    // Copies `part` (vertices widened to 16-byte points, its indices, material indices
    // and materials) into a new MeshSubpartStorage and adds a triangles subpart that
    // points into the copy. Returns the subpart index.
    int addTrianglesSubpart(const TrianglesSubpart& part);
    // Copies `part` (its child shape list, each child referenced, material indices and
    // materials) into a new ShapeSubpartStorage and adds a shapes subpart over the copy.
    int addShapesSubpart(const ShapesSubpart& part);

    ~StorageExtendedMeshShape() override;

private:
    struct MeshSubpartStorage {
        std::vector<Vector4> vertices;
        std::vector<std::uint8_t> indices8;
        std::vector<std::uint16_t> indices16;
        std::vector<std::uint32_t> indices32;
        std::vector<std::uint8_t> materialIndices;
        std::vector<Material> materials;
        std::vector<std::uint16_t> materialIndices16;
    };
    struct ShapeSubpartStorage {
        std::vector<const Shape*> shapes;
        std::vector<std::uint8_t> materialIndices;
        std::vector<Material> materials;
        std::vector<std::uint16_t> materialIndices16;
    };

    // Copies a subpart's material indices (one per child) and materials into `storage`
    // and points `part` at the copies.
    template <class Storage>
    void copyMaterials(const Subpart& source, int numChildren, Storage& storage, Subpart& part) const;

    std::vector<std::unique_ptr<MeshSubpartStorage>> m_meshStorage;     // +0xF0
    std::vector<std::unique_ptr<ShapeSubpartStorage>> m_shapesStorage;  // +0xFC
};

} // namespace hk
