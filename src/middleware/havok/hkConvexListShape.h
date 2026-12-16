// hkpConvexListShape: a convex shape made of several convex children (their hull).
// Vertex ids of the list are the child index in the high byte and the child's own
// vertex id in the low byte.
#pragma once
#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkConvexShape.h"

namespace hk {

class ConvexListShape : public ConvexShape, public ShapeContainer {
public:
    // hkpShapeContainer: the children are keyed by their index and are not filtered.
    const ShapeContainer* getContainer() const override { return this; }
    int getNumChildShapes() const override { return m_childShapes.size(); }
    ShapeKey getFirstKey() const override { return m_childShapes.size() ? 0 : kInvalidShapeKey; }
    ShapeKey getNextKey(ShapeKey key) const override
    {
        return int(key) + 1 < m_childShapes.size() ? key + 1 : kInvalidShapeKey;
    }
    std::uint32_t getCollisionFilterInfo(ShapeKey) const override { return 0; }
    const Shape* getChildShape(ShapeKey key, ShapeBuffer&) const override { return m_childShapes[int(key)]; }

    // The cached box (grown by radius and tolerance) when enabled, otherwise the union
    // of the children's boxes.
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    void getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const override;
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const override;
    int getNumCollisionSpheres() const override;
    // The children's spheres one after the other.
    const Vector4* getCollisionSpheres(Vector4* buffer) const override;
    void getFirstVertex(Vector4& vertexOut) const override;
    // Rays go to every child (no collection filter); the key of the last child that
    // improved the hit is recorded one level down.
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;

    Vector4 m_aabbHalfExtents;                 // +0x20
    Vector4 m_aabbCenter;                      // +0x30
    bool m_useCachedAabb = false;              // +0x40
    Array<const ConvexShape*> m_childShapes;   // +0x44
};

} // namespace hk
