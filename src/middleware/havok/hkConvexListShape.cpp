// hkpConvexListShape's convex queries; see hkConvexListShape.h.
#include "middleware/havok/hkConvexListShape.h"

#include <algorithm>
#include <cmath>

namespace hk {

namespace {
constexpr int listVertexId(int childIndex, int childVertexId) { return (childIndex << 8) + childVertexId; }
} // namespace

// @func 0x008A22C0 hkpConvexListShape::getAabb
void ConvexListShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    if (m_useCachedAabb) {
        const float grow = m_radius + tolerance;
        Vector4 extent{grow, grow, grow, grow};
        for (int axis = 0; axis < 3; ++axis) {
            const float h = (&m_aabbHalfExtents.x)[axis];
            const Vector4& column = localToWorld.rotation.col[axis];
            extent.x += std::fabs(column.x * h);
            extent.y += std::fabs(column.y * h);
            extent.z += std::fabs(column.z * h);
        }
        const Vector4 center = transformedPos(localToWorld, m_aabbCenter);
        out.min = center - extent;
        out.max = center + extent;
        return;
    }
    m_childShapes[0]->getAabb(localToWorld, tolerance, out);
    for (int i = 1; i < m_childShapes.size(); ++i) {
        Aabb child;
        m_childShapes[i]->getAabb(localToWorld, tolerance, child);
        out.min = {std::min(out.min.x, child.min.x), std::min(out.min.y, child.min.y),
                   std::min(out.min.z, child.min.z), std::min(out.min.w, child.min.w)};
        out.max = {std::max(out.max.x, child.max.x), std::max(out.max.y, child.max.y),
                   std::max(out.max.z, child.max.z), std::max(out.max.w, child.max.w)};
    }
}

// The children's support points are compared along `direction`; the best one wins and
// is tagged with its child index.
// @func 0x008A2150 hkpConvexListShape::getSupportingVertex
void ConvexListShape::getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const
{
    float bestDistance = -3.40282e38f;
    int bestChild = 0;
    for (int i = 0; i < m_childShapes.size(); ++i) {
        Vector4 support;
        m_childShapes[i]->getSupportingVertex(direction, support);
        const float distance = support.dot3(direction);
        if (distance > bestDistance) {
            bestDistance = distance;
            bestChild = i;
            supportingVertexOut = support;
        }
    }
    setVertexId(supportingVertexOut, listVertexId(bestChild, vertexId(supportingVertexOut)));
}

// @func 0x008A2950 hkpConvexListShape::convertVertexIdsToVertices
void ConvexListShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i) {
        const int childIndex = ids[i] >> 8;
        const std::uint16_t childId = ids[i] & 0xFF;
        m_childShapes[childIndex]->convertVertexIdsToVertices(&childId, 1, &verticesOut[i]);
        setVertexId(verticesOut[i], listVertexId(childIndex, vertexId(verticesOut[i])));
    }
}

// @func 0x008A25D8 hkpConvexListShape::getNumCollisionSpheres
int ConvexListShape::getNumCollisionSpheres() const
{
    int numSpheres = 0;
    for (int i = 0; i < m_childShapes.size(); ++i)
        numSpheres += m_childShapes[i]->getNumCollisionSpheres();
    return numSpheres;
}

// @func 0x008A24F8 hkpConvexListShape::getCollisionSpheres
const Vector4* ConvexListShape::getCollisionSpheres(Vector4* buffer) const
{
    Vector4* next = buffer;
    for (int i = 0; i < m_childShapes.size(); ++i) {
        m_childShapes[i]->getCollisionSpheres(next);
        next += m_childShapes[i]->getNumCollisionSpheres();
    }
    return buffer;
}

// @func 0x008A2678 hkpConvexListShape::getFirstVertex
void ConvexListShape::getFirstVertex(Vector4& vertexOut) const
{
    m_childShapes[0]->getFirstVertex(vertexOut);
}

// @func 0x008A2708 hkpConvexListShape::castRay
bool ConvexListShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    ShapeKey hitKey = kInvalidShapeKey;
    output.changeLevel(+1);
    for (int i = 0; i < m_childShapes.size(); ++i)
        if (m_childShapes[i]->castRay(input, output))
            hitKey = ShapeKey(i);
    output.changeLevel(-1);
    if (hitKey != kInvalidShapeKey)
        output.setKey(hitKey);
    return hitKey != kInvalidShapeKey;
}

// @func 0x008A2A40 hkpConvexListShape::castRayWithCollector
void ConvexListShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                           RayHitCollector& collector) const
{
    for (int i = 0; i < m_childShapes.size(); ++i) {
        const ConvexShape* child = m_childShapes[i];
        const CdBody childBody{child, ShapeKey(i), cdBody.m_motion, &cdBody};
        child->castRayWithCollector(input, childBody, collector);
    }
}

} // namespace hk
