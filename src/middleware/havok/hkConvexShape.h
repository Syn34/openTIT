// hkpConvexShape's query interface, as far as the shapes that wrap a convex child need
// it: the wrapper answers each query by asking its child and moving the answer into
// its own frame.
#pragma once
#include <cstdint>
#include <cstring>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkCollectors.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk {

struct Aabb {
    Vector4 min;
    Vector4 max;
};

// hkVector4::setInt24W / getInt24W: a vertex id kept in the w component of a point as a
// float of the form 0x3F00xxxx (so it stays a harmless number in [0.5, 1)).
inline void setVertexId(Vector4& v, int id)
{
    const std::uint32_t bits = 0x3F000000u | std::uint32_t(id);
    std::memcpy(&v.w, &bits, sizeof bits);
}
inline int vertexId(const Vector4& v)
{
    std::uint32_t bits;
    std::memcpy(&bits, &v.w, sizeof bits);
    return int(bits & 0xFFFFu);
}

// hkpShapeRayCastOutput: the closest hit so far plus the shape keys that lead to it.
// Wrappers push a level (shapeKeyIndex) while their child is cast and fill in their
// own key on a hit.
struct ShapeRayCastOutput : ShapeRayCastCollectorOutput {
    static constexpr int kMaxHierarchyDepth = 8;
    ShapeKey shapeKeys[kMaxHierarchyDepth] = {kInvalidShapeKey};
    std::int32_t shapeKeyIndex = 0;

    void changeLevel(int delta) { shapeKeyIndex += delta; }
    void setKey(ShapeKey key) { shapeKeys[shapeKeyIndex] = key; }
};

// hkpRayHitCollector: receives every hit of a castRayWithCollector query.
class RayHitCollector {
public:
    virtual ~RayHitCollector() = default;
    virtual void addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo) = 0;

    // Hits at or beyond this fraction are of no interest to the collector.
    float m_earlyOutHitFraction = 1.0f;
};


class ConvexShape : public Shape {
public:
    // Bounding box of the shape placed by `localToWorld`, grown by `tolerance`.
    virtual void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const = 0;
    // Bytes the shape needs on an SPU, or -1 when it does not fit in `spuBufferSizeLeft`.
    int calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const override = 0;
    // Furthest point along `direction`; w carries the vertex id.
    virtual void getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const = 0;
    // Turns vertex ids (as found in supporting vertices) back into points, w = id.
    virtual void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const = 0;
    // By default the centre of the shape's own bounding box.
    virtual void getCentre(Vector4& centreOut) const;
    virtual int getNumCollisionSpheres() const = 0;
    // Fills `buffer` (getNumCollisionSpheres() entries, w = radius) and returns it.
    virtual const Vector4* getCollisionSpheres(Vector4* buffer) const = 0;
    // max over the shape of dot(point, direction): the support point's projection
    // plus the convex radius along the direction.
    float getMaximumProjection(const Vector4& direction) const override;
    virtual void getFirstVertex(Vector4& vertexOut) const = 0;
    // Ray against the shape in its own frame; only a hit closer than
    // output.hitFraction is reported (normal and fraction replaced).
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override
    {
        (void)input;
        (void)output;
        return false;
    }
    // Same, reporting a hit (normal in world space) to `collector`; `cdBody` places the
    // shape in the world.
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;

    float m_radius = 0.0f;   // convex radius (+0x10)
};

// hkpBoxShape: a box of the given half extents around the origin, rounded by the
// convex radius. Its 8 corners are its vertices; corner i is negative along x, y, z
// where bits 0, 1, 2 of i are set.
class BoxShape : public ConvexShape {
public:
    BoxShape() = default;
    // A box of the given half extents; w keeps the smallest one.
    BoxShape(const Vector4& halfExtents, float radius);
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    void getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const override;
    // The 8 corners, w = radius.
    const Vector4* getCollisionSpheres(Vector4* buffer) const override;
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    int getNumCollisionSpheres() const override { return 8; }
    int calcSizeForSpu(const CalcSizeForSpuInput&, int) const override { return 0x30; }
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const override;
    void getFirstVertex(Vector4& vertexOut) const override { vertexOut = m_halfExtents; }

    Vector4 m_halfExtents;   // +0x20
};

// hkpConvexVerticesShape: a convex hull. Its vertices are stored transposed four at a
// time (x0..x3, y0..y3, z0..z3); vertex id i is lane i % 4 of block i / 4.
class ConvexVerticesShape : public ConvexShape {
public:
    struct FourVectors {
        Vector4 x, y, z;
    };

    ConvexVerticesShape() = default;
    // An empty hull with the given convex radius; vertices and planes are set later.
    explicit ConvexVerticesShape(float radius);

    // The cached box around the hull, rotated and grown by radius and tolerance.
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const override;
    void getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const override;
    // One sphere of the convex radius per vertex.
    const Vector4* getCollisionSpheres(Vector4* buffer) const override;
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    // The hull's vertices one by one, each with its vertex id in w.
    void getOriginalVertices(Array<Vector4>& verticesOut) const;
    // @func 0x0089D4E4 hkpConvexVerticesShape::getPlaneEquations
    const Array<Vector4>& getPlaneEquations() const { return m_planeEquations; }

    Vector4 m_aabbHalfExtents;              // +0x20
    Vector4 m_aabbCenter;                   // +0x30
    const FourVectors* m_rotatedVertices = nullptr;   // +0x40
    int m_numRotatedVertices = 0;
    int m_numVertices = 0;                  // +0x4C
    Array<Vector4> m_planeEquations;        // +0x54 face planes (normal, w = offset)

private:
    Vector4 vertex(int i) const
    {
        const FourVectors& block = m_rotatedVertices[i >> 2];
        const int lane = i & 3;
        return {(&block.x.x)[lane], (&block.y.x)[lane], (&block.z.x)[lane], 0.0f};
    }
};

// hkpCapsuleShape: the segment A-B swept by the radius. A is vertex 0, B vertex 16.
class CapsuleShape : public ConvexShape {
public:
    CapsuleShape() = default;
    // The segment a-b swept by `radius`; both end points carry the radius in w.
    CapsuleShape(const Vector4& a, const Vector4& b, float radius);
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    void getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const override;
    // The two end spheres.
    const Vector4* getCollisionSpheres(Vector4* buffer) const override;
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    int getNumCollisionSpheres() const override { return 2; }
    int calcSizeForSpu(const CalcSizeForSpuInput&, int) const override { return 0x40; }
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const override;
    void getFirstVertex(Vector4& vertexOut) const override { vertexOut = m_vertexB; }

    Vector4 m_vertexA;   // +0x20
    Vector4 m_vertexB;   // +0x30
};

} // namespace hk
