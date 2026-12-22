// Triangle-mesh shapes as shape containers: hkpSimpleMeshShape (vertex + triangle
// arrays), hkpMeshShape (strided subparts referencing user memory) and
// hkpFastMeshShape (16-bit index variant). Each child is a triangle, handed out as an
// hkpTriangleShape built in the caller's shape buffer; key iteration skips degenerate
// triangles.
#pragma once
#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

#include "middleware/havok/hkHeightFieldShape.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkShapeContainer.h"
#include "middleware/havok/hkString.h"
#include "middleware/havok/hkConvexShape.h"

namespace hk {

class CollisionFilter;

enum : std::uint8_t { kShapeTypeTriangle = 2 };   // hkcdShapeType::TRIANGLE

// hkpShapeRayBundleCastInput / Output: four rays cast together (the console works on
// them as transposed SIMD lanes); each ray has its own output.
struct ShapeRayBundleCastInput {
    Vector4 from[4];
    Vector4 to[4];
    std::uint32_t filterInfo = 0;
    const CollisionFilter* rayShapeCollectionFilter = nullptr;
};
struct ShapeRayBundleCastOutput {
    ShapeRayCastOutput outputs[4];
};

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
    // From either side; the normal faces the start. NOTE: as in the original neither the radius nor the
    // extrusion counts.
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    // hkpShape vslot 8: casts the rays selected by `activeMask` (bit i = ray i) and
    // returns the mask of rays that hit closer than their output's fraction.
    int castRayBundle(const ShapeRayBundleCastInput& input, ShapeRayBundleCastOutput& output,
                      int activeMask) const override;

    // hkpTriangleShape vslot 14 (hkpWeldingUtility): checks a contact on one of the
    // triangle's corners / edges against the welding code of that edge. The normal
    // points from the triangle towards the other shape (w = distance); a modified
    // result has the snapped normal and distance written back. featureIds may be
    // reordered along the winding. collidingShape / collidingToWorld may be null.
    enum class WeldResult { Reject = 0, AcceptModified = 1, AcceptUnmodified = 2 };
    WeldResult weldContactPoint(std::uint16_t* featureIds, std::uint8_t& numFeatures, const Vector4& contactPointWs,
                                const Transform& triangleToWorld, const ConvexShape* collidingShape,
                                const Transform* collidingToWorld, Vector4& separatingNormal) const;

private:
    WeldResult weldTwoSided(const std::uint16_t* featureIds, int numFeatures, const Vector4& contactPointWs,
                            const Transform& triangleToWorld, const ConvexShape* collidingShape,
                            const Transform* collidingToWorld, Vector4& separatingNormal) const;

public:
    std::uint16_t m_weldingInfo = 0;
    std::uint8_t m_weldingType = 0;
    bool m_isExtruded = false;
    Vector4 m_vertices[3];
    Vector4 m_extrusion{0.0f, 0.0f, 0.0f, 0.0f};
};

// hkpConvexTranslateShape / hkpConvexTransformShape (as built for a container
// child): a convex child placed by a translation or a full transform.
enum : std::uint8_t { kShapeTypeConvexTranslate = 10, kShapeTypeConvexTransform = 11 };

// hkpConvexTransformShapeBase's constructor, shared by both wrappers: the convex shape
// part (type, radius) and the single child. NOTE: the console also takes a reference
// on the child when the reference policy asks for it; port shapes are not counted.
// @func 0x00898B30 hkpConvexTransformShapeBase::hkpConvexTransformShapeBase
template <class Wrapper>
void initConvexTransformShapeBase(Wrapper& shape, std::uint8_t type, float radius, const Shape* child)
{
    shape.m_type = type;
    shape.m_radius = radius;
    shape.m_childShape = child;
    shape.m_childShapeSizeForSpu = 0;
}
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
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;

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
// The child is placed by a translation / rotation / scale; m_extraScale additionally
// grows or shrinks it around the centre of the child's box. That centre is kept in the
// w components of the transform's translation, scale and m_extraScale.
class ConvexTransformShape : public ConvexShape {
public:
    ConvexTransformShape() = default;
    ConvexTransformShape(const ConvexShape* child, const Transform& transform);
    // With a scale: the extra scale is chosen so that the child's box, convex radius
    // included, scales exactly while the radius itself is kept (or shrunk when a side
    // becomes thinner than it).
    ConvexTransformShape(const ConvexShape* child, const QsTransform& transform);

    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    int calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const override;
    void getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const override;
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const override;
    void getCentre(Vector4& centreOut) const override;
    int getNumCollisionSpheres() const override;
    const Vector4* getCollisionSpheres(Vector4* buffer) const override;
    void getFirstVertex(Vector4& vertexOut) const override;
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;

    // hkpConvexTransformShape::transformVertex: a child point in this shape's frame
    // (w is not kept).
    Vector4 transformVertex(const Vector4& local) const;

    const Shape* m_childShape = nullptr;      // +0x18
    mutable int m_childShapeSizeForSpu = 0;   // +0x1C
    QsTransform m_transform;                  // +0x20
    Vector4 m_extraScale{0.0f, 0.0f, 0.0f, 0.0f};   // +0x50

private:
    const ConvexShape& child() const { return *static_cast<const ConvexShape*>(m_childShape); }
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

    SimpleMeshShape() = default;
    // An empty mesh (triangle collection) whose triangles are rounded by `radius`.
    explicit SimpleMeshShape(float radius);

    // Bounds of every placed vertex, grown by the radius and `tolerance`.
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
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

    // Box around the vertices of every triangle (degenerate ones included).
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    ShapeKey getFirstKey() const override;
    ShapeKey getNextKey(ShapeKey key) const override;
    std::uint32_t getCollisionFilterInfo(ShapeKey key) const override;
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;

    // Appends a copy of `part`; a part without per-triangle materials gets the shared
    // default material (one material, every triangle using it). The subpart list is
    // owned once this has run.
    void addSubpart(const Subpart& part);

    Vector4 m_scaling{1.0f, 1.0f, 1.0f, 0.0f};   // +0x20
    int m_numBitsForSubpartIndex = 12;          // +0x30: a key is subpart << (32 - bits) | triangle
    const Subpart* m_subparts = nullptr;        // +0x34
    int m_numSubparts = 0;                      // +0x38
    const std::uint16_t* m_weldingInfo = nullptr;   // +0x40
    int m_numWeldingInfo = 0;
    std::uint8_t m_weldingType = kWeldingTypeNone;  // +0x4C
    float m_radius = 0.0f;                      // +0x50
    std::vector<Subpart> m_ownedSubparts;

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
    template <class T> struct View {   // hkArray<T> as laid out in the image
        const T* data = nullptr;
        int size = 0;
        int capacityAndFlags = 0;
    };
    struct BigTriangle {
        std::uint16_t a, b, c;
        std::uint32_t material;   // +0x08
        std::uint16_t weldingInfo;
        std::uint16_t transformIndex;
    };
    // A block of quantised triangles: vertices are offset + xyz * error, triangles are
    // triangle strips (lengths in m_stripLengths, counted in indices) followed by a
    // plain triangle list.
    struct Chunk {
        Vector4 offset;                          // +0x00
        View<std::uint16_t> vertices;            // +0x10 (x, y, z per vertex)
        View<std::uint16_t> indices;             // +0x1C
        View<std::uint16_t> stripLengths;        // +0x28
        View<std::uint16_t> weldingInfo;         // +0x34
        std::uint32_t materialInfo = 0;   // +0x40: single material, or offset into the per-triangle table
        std::uint16_t reference = 0xFFFF; // +0x44: chunk whose data this one shares, 0xFFFF = own
        std::uint16_t transformIndex = 0xFFFF;   // +0x46
    };
    struct ConvexPiece {
        Vector4 offset;                          // +0x00
        View<std::uint16_t> vertices;            // +0x10 (x, y, z per vertex)
        std::uint16_t reference = 0xFFFF;        // +0x1C
        std::uint16_t transformIndex = 0xFFFF;   // +0x1E
    };

    // hkpNamedMeshMaterial: a mesh material with its name (8 bytes on the console).
    struct NamedMaterial {
        std::uint32_t filterInfo = 0;
        StringPtr name;
    };
    // The arrays a built (rather than loaded-in-place) shape owns. The shape's members
    // above view into them; a loaded image leaves the shape without storage.
    struct Storage {
        std::vector<std::uint32_t> materials;
        std::vector<std::uint16_t> materials16;
        std::vector<std::uint8_t> materials8;
        std::vector<QsTransform> transforms;
        std::vector<Vector4> bigVertices;
        std::vector<BigTriangle> bigTriangles;
        std::vector<Chunk> chunks;
        std::vector<ConvexPiece> convexPieces;
        std::deque<NamedMaterial> namedMaterials;   // +0xCC
        // Moves `values` into the storage and returns a view of them (for a chunk's or a
        // convex piece's vertex / index / strip / welding arrays).
        View<std::uint16_t> keep(std::vector<std::uint16_t> values);

    private:
        std::deque<std::vector<std::uint16_t>> m_buffers;
    };

    CompressedMeshShape() = default;
    // Frees whatever the shape owns: named materials, convex pieces and chunks with
    // their arrays, big triangles and vertices, transforms and material tables.
    ~CompressedMeshShape() override;
    // The deleting destructor.
    static void destroyAndFree(CompressedMeshShape* shape);
    // Makes the shape own `storage` and point its arrays at it.
    void takeStorage(std::unique_ptr<Storage> storage);

    ShapeKey getFirstKey() const override;
    ShapeKey getNextKey(ShapeKey key) const override;
    std::uint32_t getCollisionFilterInfo(ShapeKey key) const override;
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;
    // Goes to the SPU (its own 0xE0 bytes) unless the body is dynamic and the agent3
    // mid-phase is in use.
    int calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const override;

    std::uint32_t m_bitsPerWIndex = 16;              // +0x18 (shift of the winding bit)
    int m_bitsPerIndex = 17;                         // +0x1C (key bits below the chunk id)
    std::uint32_t m_wIndexMaskWithWinding = 0;       // +0x20 (winding + triangle index)
    std::uint32_t m_wIndexMask = 0;                  // +0x24 (triangle index)
    float m_radius = 0.0f;                           // +0x28
    std::uint8_t m_weldingType = kWeldingTypeNone;   // +0x2C
    MaterialType m_materialType = MaterialNone;      // +0x2D
    const std::uint32_t* m_materials = nullptr;      // +0x30 (four-byte material indices)
    const std::uint16_t* m_materials16 = nullptr;    // +0x3C
    const std::uint8_t* m_materials8 = nullptr;      // +0x48
    const QsTransform* m_transforms = nullptr;       // +0x54
    const Vector4* m_bigVertices = nullptr;          // +0x60
    const BigTriangle* m_bigTriangles = nullptr;     // +0x6C
    int m_numBigTriangles = 0;                       // +0x70
    const Chunk* m_chunks = nullptr;                 // +0x78
    int m_numChunks = 0;                             // +0x7C
    const ConvexPiece* m_convexPieces = nullptr;     // +0x84
    int m_numConvexPieces = 0;                       // +0x88
    float m_error = 0.0f;                            // +0x90 (quantisation step)
    std::uint32_t m_defaultCollisionFilterInfo = 0;  // +0xC0
    const std::uint8_t* m_meshMaterials = nullptr;   // +0xC4: each starts with its filter info
    std::uint16_t m_materialStriding = 0;            // +0xC8

private:
    std::unique_ptr<Storage> m_storage;
    std::uint32_t convexPiecesId() const { return (1u << (32 - m_bitsPerIndex)) - 1; }
    const Chunk& dataOf(const Chunk& c) const { return c.reference != 0xFFFF ? m_chunks[c.reference] : c; }
    const QsTransform& transformOf(std::uint16_t index) const;
};

// hkpMultiRayShape: a bundle of rays (a wheel's suspension probes) that collides like a shape.
class MultiRayShape : public Shape {
public:
    struct Ray {
        Vector4 start;
        Vector4 end;
    };
    // The box around all the ray ends. NOTE: neither the tolerance nor the ray penetration
    // distance goes into it.
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;

    std::vector<Ray> m_rays;               // +0x10
    float m_rayPenetrationDistance = 0.0f; // +0x1C
};

// hkpSampledHeightFieldShape, as far as its triangle collection needs it: a grid of
// m_xRes x m_zRes height samples; sample (x, z) sits at (x, height, z) * m_intToFloatScale.
class SampledHeightFieldShape : public HeightFieldShape {
public:
    virtual float getHeightAt(int x, int z) const = 0;
    // True when each grid cell is split along its other diagonal.
    virtual bool getTriangleFlip() const = 0;

    // Box of the whole field. The height range is measured from the samples the first
    // time (a negative m_extents.y marks it as unknown).
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    // Per sphere (w = radius): the normal of the triangle under it and, in w, the
    // distance of its surface; spheres outside the grid get the up axis and a huge
    // distance.
    void collideSpheres(const Vector4* spheres, int numSpheres, Vector4* outputArray) const;
    void collideSpheres(const CollideSpheresInput& input, Vector4* outputArray) const override
    {
        collideSpheres(input.spheres, input.numSpheres, outputArray);
    }

    // Rays and swept spheres that come through the surface from above. A hit's extra info
    // is the key of the triangle (as in hkpTriSampledHeightFieldCollection).
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;
    void castSphere(const SphereCastInput& input, const CdBody& cdBody, RayHitCollector& collector) const override;

    int m_xRes = 0;                          // +0x28
    int m_zRes = 0;                          // +0x2C
    mutable float m_minHeight = 0.0f;        // +0x20
    mutable float m_maxHeight = 0.0f;        // +0x24
    mutable float m_heightCenter = 0.0f;     // +0x30
    // Distances are measured along the triangle's normal instead of straight down.
    bool m_useProjectionBasedHeight = false;   // +0x34
    Vector4 m_intToFloatScale{1.0f, 1.0f, 1.0f, 0.0f};   // +0x40
    Vector4 m_floatToIntScale{1.0f, 1.0f, 1.0f, 0.0f};   // +0x50
    Vector4 m_floatToIntOffsetFloorCorrected{0.0f, 0.0f, 0.0f, 0.0f};   // +0x60
    mutable Vector4 m_extents{0.0f, -1.0f, 0.0f, 0.0f};   // +0x70

private:
    // Reports every triangle that the segment goes through from above, in order, for as
    // long as the collector's early out allows. `minDescent`: how much closer (in height
    // steps) to a triangle's plane the whole segment has to come for it to count.
    void castSegment(const Vector4& from, const Vector4& to, float minDescent, const CdBody& cdBody,
                     RayHitCollector& collector) const;
};

// hkpTriSampledHeightFieldCollection: a sampled height field seen as a collection of
// triangles. Key layout: bit 0 picks one of the two triangles of a grid cell, bits
// 1-15 the cell's x and bits 16-31 its z.
// Its box is the height field's box, grown by the triangle radius and swept along the
// triangle extrusion; on an SPU the height field travels with it when it fits.
class TriSampledHeightFieldCollection : public ShapeCollection {
public:
    ShapeKey getNextKey(ShapeKey key) const override;
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    int calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const override;
    void setWeldingInfo(ShapeKey key, std::int16_t weldingInfo);
    // Sizes the welding table for the grid (two triangles per cell), or drops it for
    // kWeldingTypeNone (6). The table is owned once this has run.
    void initWeldingInfo(std::uint8_t weldingType);
    // One triangle of a grid cell, built in `buffer` (m_heightfield must be a
    // SampledHeightFieldShape).
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;
    // The wrapped height field.
    // @func 0x008B37C4 hkpTriSampledHeightFieldCollection::getHeightFieldShape
    const Shape* getHeightFieldShape() const { return m_heightfield; }

    const Shape* m_heightfield = nullptr;        // +0x18
    mutable int m_heightfieldSizeForSpu = 0;     // +0x1C
    float m_radius = 0.0f;                       // +0x20
    Vector4 m_triangleExtrusion;                 // +0x30
    int m_xRes = 0;                              // resolution of the wrapped height field
    int m_zRes = 0;
    std::int16_t* m_weldingInfo = nullptr;       // one entry per triangle
    std::vector<std::int16_t> m_ownedWeldingInfo;
};

} // namespace hk
