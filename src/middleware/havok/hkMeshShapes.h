// Triangle-mesh shapes as shape containers: hkpSimpleMeshShape (vertex + triangle
// arrays), hkpMeshShape (strided subparts referencing user memory) and
// hkpFastMeshShape (16-bit index variant). Each child is a triangle, handed out as an
// hkpTriangleShape built in the caller's shape buffer; key iteration skips degenerate
// triangles.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkShapeContainer.h"
#include "middleware/havok/hkConvexShape.h"

namespace hk {

enum : std::uint8_t { kShapeTypeTriangle = 2 };   // hkcdShapeType::TRIANGLE

// hkpTriangleShape (as built for a mesh child).
// Vertices 0-2 are the corners; 3-5 the same corners moved by the extrusion.
class TriangleShape : public ConvexShape {
public:
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    int calcSizeForSpu(const CalcSizeForSpuInput&, int) const override { return 0x60; }
    void getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const override;
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const override;
    void getCentre(Vector4& centreOut) const override;
    int getNumCollisionSpheres() const override { return m_isExtruded ? 6 : 3; }
    // The corners (and their extruded copies), w = radius.
    const Vector4* getCollisionSpheres(Vector4* buffer) const override;
    void getFirstVertex(Vector4& vertexOut) const override { vertexOut = m_vertices[0]; }

    std::uint16_t m_weldingInfo = 0;
    std::uint8_t m_weldingType = 0;
    bool m_isExtruded = false;
    Vector4 m_vertices[3];
    Vector4 m_extrusion{0.0f, 0.0f, 0.0f, 0.0f};
};

// hkpConvexTranslateShape / hkpConvexTransformShape (as built for a container
// child): a convex child placed by a translation or a full transform.
enum : std::uint8_t { kShapeTypeConvexTranslate = 10, kShapeTypeConvexTransform = 11 };
class ConvexTranslateShape : public ConvexShape {
public:
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    // A child stored right behind the wrapper travels with it; otherwise only the wrapper
    // counts and the child's size is remembered for a separate transfer.
    int calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const override;
    void getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const override;
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const override;
    void getCentre(Vector4& centreOut) const override;
    int getNumCollisionSpheres() const override;
    const Vector4* getCollisionSpheres(Vector4* buffer) const override;
    float getMaximumProjection(const Vector4& direction) const override;
    void getFirstVertex(Vector4& vertexOut) const override;

    const Shape* m_childShape = nullptr;   // always convex
    mutable int m_childShapeSizeForSpu = 0;
    Vector4 m_translation{0.0f, 0.0f, 0.0f, 0.0f};

private:
    const ConvexShape& child() const { return *static_cast<const ConvexShape*>(m_childShape); }
    // Moves a point of the child by the translation, keeping its w (vertex id / radius).
    Vector4 translated(const Vector4& p) const
    {
        return {p.x + m_translation.x, p.y + m_translation.y, p.z + m_translation.z, p.w};
    }
};
class ConvexTransformShape : public Shape {
public:
    // Asks the convex child.
    int getNumCollisionSpheres() const;

    const Shape* m_childShape = nullptr;
    Transform m_transform;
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

// --- hkpCompressedMeshShape -------------------------------------------------------------
// Quantised triangle chunks plus lone "big" triangles and convex pieces. A key holds
// the chunk id in its top m_bitsPerIndex bits (0 = big triangles, all ones = convex
// pieces, otherwise chunk id - 1) and the triangle / piece index below. Only the
// material lookup is modelled here; key walking and child construction are left to
// the derived port shape.
class CompressedMeshShape : public ShapeCollection {
public:
    enum MaterialType : std::uint8_t {
        MaterialNone = 0, MaterialSingleValuePerChunk = 1,
        MaterialOneByte = 2, MaterialTwoBytes = 3, MaterialFourBytes = 4,
    };
    struct BigTriangle {
        std::uint16_t a, b, c;
        std::uint32_t material;   // +0x08
        std::uint16_t weldingInfo;
        std::uint16_t transformIndex;
    };
    struct Chunk {
        std::uint32_t materialInfo = 0;   // +0x40: single material, or offset into the per-triangle table
        std::uint16_t reference = 0xFFFF; // +0x44: chunk whose data this one shares, 0xFFFF = own
    };

    ShapeKey getFirstKey() const override;
    std::uint32_t getCollisionFilterInfo(ShapeKey key) const override;

    int m_bitsPerIndex = 17;                         // +0x1C (bits of the chunk id)
    std::uint32_t m_wIndexMask = 0;                  // +0x24
    MaterialType m_materialType = MaterialNone;      // +0x2D
    const std::uint32_t* m_materials = nullptr;      // +0x30 (four-byte material indices)
    const std::uint16_t* m_materials16 = nullptr;    // +0x3C
    const std::uint8_t* m_materials8 = nullptr;      // +0x48
    const BigTriangle* m_bigTriangles = nullptr;     // +0x6C
    const Chunk* m_chunks = nullptr;                 // +0x78
    std::uint32_t m_defaultCollisionFilterInfo = 0;  // +0xC0
    const std::uint8_t* m_meshMaterials = nullptr;   // +0xC4: each starts with its filter info
    std::uint16_t m_materialStriding = 0;            // +0xC8
};

} // namespace hk
