// Triangle-mesh shapes as shape containers: hkpSimpleMeshShape (vertex + triangle
// arrays), hkpMeshShape (strided subparts referencing user memory) and
// hkpFastMeshShape (16-bit index variant). Each child is a triangle, handed out as an
// hkpTriangleShape built in the caller's shape buffer; key iteration skips degenerate
// triangles.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk {

enum : std::uint8_t { kShapeTypeTriangle = 2 };   // hkcdShapeType::TRIANGLE

// hkpTriangleShape (as built for a mesh child).
class TriangleShape : public Shape {
public:
    float m_radius = 0.0f;
    std::uint16_t m_weldingInfo = 0;
    std::uint8_t m_weldingType = 0;
    bool m_isExtruded = false;
    Vector4 m_vertices[3];
    Vector4 m_extrusion{0.0f, 0.0f, 0.0f, 0.0f};
};

// hkpTriangleUtil::isDegenerate: a triangle without usable area (or a sliver whose
// height is negligible against its longest edge).
bool isDegenerateTriangle(const Vector4& a, const Vector4& b, const Vector4& c, float tolerance = 1e-7f);

// hkpWeldingUtility::WeldingType
enum : std::uint8_t { kWeldingTypeNone = 6 };

// --- hkpSimpleMeshShape ------------------------------------------------------------------

class SimpleMeshShape : public ShapeCollection {
public:
    struct Triangle {
        std::int32_t a, b, c;
        std::uint16_t weldingInfo;
    };

    ShapeKey getFirstKey() const override;
    ShapeKey getNextKey(ShapeKey key) const override;
    std::uint32_t getCollisionFilterInfo(ShapeKey) const override { return 0; }
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;

    const Vector4* m_vertices = nullptr;     // +0x18
    int m_numVertices = 0;
    const Triangle* m_triangles = nullptr;   // +0x24
    int m_numTriangles = 0;
    float m_radius = 0.0f;                   // +0x3C
    std::uint8_t m_weldingType = kWeldingTypeNone;   // +0x40

private:
    // First non-degenerate triangle at or after `index`, or the invalid key.
    ShapeKey firstValidFrom(int index) const;
};

// --- hkpMeshShape ---------------------------------------------------------------------

class MeshShape : public ShapeCollection {
public:
    enum IndexStridingType : std::uint8_t { Indices16 = 1, Indices32 = 2 };
    enum MaterialIndexStridingType : std::uint8_t { MaterialIndices8 = 1, MaterialIndices16 = 2 };

    // hkpMeshMaterial: the first word of each material is its collision filter info.
    struct Material { std::uint32_t filterInfo; };

    // One block of triangles in user memory (hkpMeshShape::Subpart).
    struct Subpart {
        const std::uint8_t* vertexBase = nullptr;    // float x, y, z per vertex
        int vertexStriding = 0;
        int numVertices = 0;
        const std::uint8_t* indexBase = nullptr;
        IndexStridingType stridingType = Indices16;
        MaterialIndexStridingType materialIndexStridingType = MaterialIndices8;
        int indexStriding = 0;
        // Triangles whose index has this bit set have their winding flipped (strips).
        std::uint32_t flipAlternateTriangles = 0;
        int numTriangles = 0;
        const std::uint8_t* materialIndexBase = nullptr;
        int materialIndexStriding = 0;
        const std::uint8_t* materialBase = nullptr;
        int materialStriding = 0;
        int numMaterials = 0;
        int triangleOffset = 0;   // index of this subpart's first welding entry
    };

    ShapeKey getFirstKey() const override;
    ShapeKey getNextKey(ShapeKey key) const override;
    std::uint32_t getCollisionFilterInfo(ShapeKey key) const override;
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;

    Vector4 m_scaling{1.0f, 1.0f, 1.0f, 0.0f};   // +0x20
    int m_numBitsForSubpartIndex = 12;          // +0x30: a key is subpart << (32 - bits) | triangle
    const Subpart* m_subparts = nullptr;        // +0x34
    int m_numSubparts = 0;                      // +0x38
    const std::uint16_t* m_weldingInfo = nullptr;   // +0x40
    int m_numWeldingInfo = 0;
    std::uint8_t m_weldingType = kWeldingTypeNone;  // +0x4C
    float m_radius = 0.0f;                      // +0x50

protected:
    int subpartIndex(ShapeKey key) const { return int(key >> (32 - m_numBitsForSubpartIndex)); }
    int triangleIndex(ShapeKey key) const { return int(key & (0xFFFFFFFFu >> m_numBitsForSubpartIndex)); }
    ShapeKey makeKey(int subpart, int triangle) const
    {
        return (ShapeKey(subpart) << (32 - m_numBitsForSubpartIndex)) | ShapeKey(triangle);
    }
    bool isValidTriangle(ShapeKey key) const;
    // Fills the triangle (scaled vertices, welding) for `key`.
    TriangleShape* buildTriangle(ShapeKey key, ShapeBuffer& buffer, const int indices[3]) const;
    void triangleIndices(const Subpart& part, int triangle, int out[3]) const;
};

// hkpFastMeshShape: every subpart uses 16-bit indices.
class FastMeshShape : public MeshShape {
public:
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;
};

} // namespace hk
