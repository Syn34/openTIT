// Queries of the convex primitives (hkpConvexShape defaults, hkpBoxShape,
// hkpCapsuleShape); see hkConvexShape.h.
#include "middleware/havok/hkSphereShape.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkForwarders.h"

#include <algorithm>
#include <cmath>

namespace hk {

namespace {
Vector4 componentMin(const Vector4& a, const Vector4& b)
{
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z), std::min(a.w, b.w)};
}
Vector4 componentMax(const Vector4& a, const Vector4& b)
{
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z), std::max(a.w, b.w)};
}
Vector4 splat(float s) { return {s, s, s, s}; }
} // namespace

// @func 0x00898E00 hkpConvexShape::getMaximumProjection
float ConvexShape::getMaximumProjection(const Vector4& direction) const
{
    Vector4 support;
    getSupportingVertex(direction, support);
    return support.dot3(direction) + m_radius * std::sqrt(direction.lengthSquared3());
}

// --- hkpBoxShape --------------------------------------------------------------------

// The rotated box's extent along each world axis, grown by radius and tolerance.
// @func 0x008990EC hkpBoxShape::getAabb
void BoxShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    const Matrix3& r = localToWorld.rotation;
    Vector4 extent = splat(m_radius + tolerance);
    for (int axis = 0; axis < 3; ++axis) {
        const float h = (&m_halfExtents.x)[axis];
        const Vector4& column = r.col[axis];
        extent.x += std::fabs(column.x * h);
        extent.y += std::fabs(column.y * h);
        extent.z += std::fabs(column.z * h);
    }
    out.min = localToWorld.translation - extent;
    out.max = localToWorld.translation + extent;
}

// @func 0x00899180 hkpBoxShape::getSupportingVertex
void BoxShape::getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const
{
    const Vector4 corner{std::copysign(m_halfExtents.x, direction.x), std::copysign(m_halfExtents.y, direction.y),
                         std::copysign(m_halfExtents.z, direction.z), 0.0f};
    const int id = (corner.x < 0.0f ? 1 : 0) | (corner.y < 0.0f ? 2 : 0) | (corner.z < 0.0f ? 4 : 0);
    supportingVertexOut = corner;
    setVertexId(supportingVertexOut, id);
}

// @func 0x00899630 hkpBoxShape::getCollisionSpheres
const Vector4* BoxShape::getCollisionSpheres(Vector4* buffer) const
{
    for (int i = 0; i < 8; ++i) {
        buffer[i] = {(i & 1) ? -m_halfExtents.x : m_halfExtents.x, (i & 2) ? -m_halfExtents.y : m_halfExtents.y,
                     (i & 4) ? -m_halfExtents.z : m_halfExtents.z, m_radius};
    }
    return buffer;
}

void BoxShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i) {
        const int id = ids[i];
        verticesOut[i] = {(id & 1) ? -m_halfExtents.x : m_halfExtents.x, (id & 2) ? -m_halfExtents.y : m_halfExtents.y,
                          (id & 4) ? -m_halfExtents.z : m_halfExtents.z, 0.0f};
        setVertexId(verticesOut[i], id);
    }
}

// --- hkpCapsuleShape ----------------------------------------------------------------

void CapsuleShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i) {
        verticesOut[i] = ids[i] == 0 ? m_vertexA : m_vertexB;
        setVertexId(verticesOut[i], ids[i]);
    }
}

// @func 0x008999A8 hkpCapsuleShape::getAabb
void CapsuleShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    const Vector4 a = transformedPos(localToWorld, m_vertexA);
    const Vector4 b = transformedPos(localToWorld, m_vertexB);
    const Vector4 grow = splat(m_radius + tolerance);
    out.min = componentMin(a, b) - grow;
    out.max = componentMax(a, b) + grow;
}

// @func 0x00899920 hkpCapsuleShape::getSupportingVertex
void CapsuleShape::getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const
{
    const bool towardsA = direction.dot3(m_vertexB - m_vertexA) < 0.0f;
    supportingVertexOut = towardsA ? m_vertexA : m_vertexB;
    setVertexId(supportingVertexOut, towardsA ? 0 : 16);
}

// @func 0x00899ABC hkpCapsuleShape::getCollisionSpheres
const Vector4* CapsuleShape::getCollisionSpheres(Vector4* buffer) const
{
    buffer[0] = m_vertexA;
    buffer[1] = m_vertexB;
    return buffer;
}

// --- hkpConvexVerticesShape --------------------------------------------------------

// @func 0x00898C04 hkpConvexShape::getCentre
void ConvexShape::getCentre(Vector4& centreOut) const
{
    Transform identity;
    static_cast<Matrix3&>(identity.rotation) = Matrix3::identity();
    Aabb box;
    getAabb(identity, 0.0f, box);
    centreOut = (box.min + box.max) * 0.5f;
}

// @func 0x00898C88 hkpConvexShape::castRayWithCollector
void ConvexShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                       RayHitCollector& collector) const
{
    castRayWithCollectorViaCastRay(*this, input, cdBody, collector);
}

// @func 0x00899720 hkpBoxShape::hkpBoxShape
BoxShape::BoxShape(const Vector4& halfExtents, float radius)
{
    constexpr std::uint8_t kBoxType = 3;
    m_type = kBoxType;
    m_radius = radius;
    m_halfExtents = halfExtents;
    m_halfExtents.w = std::min(std::min(halfExtents.x, halfExtents.y), halfExtents.z);
}

// @func 0x00899B24 hkpCapsuleShape::hkpCapsuleShape
CapsuleShape::CapsuleShape(const Vector4& a, const Vector4& b, float radius)
{
    constexpr std::uint8_t kCapsuleType = 4;
    m_type = kCapsuleType;
    m_radius = radius;
    m_vertexA = {a.x, a.y, a.z, radius};
    m_vertexB = {b.x, b.y, b.z, radius};
}

// @func 0x0089D708 hkpConvexVerticesShape::hkpConvexVerticesShape
ConvexVerticesShape::ConvexVerticesShape(float radius)
{
    constexpr std::uint8_t kConvexVerticesType = 5;
    m_type = kConvexVerticesType;
    m_radius = radius;
}

// @func 0x0089D4F0 hkpConvexVerticesShape::getAabb
void ConvexVerticesShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    Vector4 extent = splat(m_radius + tolerance);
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
}

// @func 0x0089D600 hkpConvexVerticesShape::convertVertexIdsToVertices
void ConvexVerticesShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i) {
        const int id = ids[i];
        verticesOut[i] = vertex(id);
        setVertexId(verticesOut[i], id);
    }
}

// @func 0x0089D8F8 hkpConvexVerticesShape::getSupportingVertex
void ConvexVerticesShape::getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const
{
    int best = 0;
    float bestDistance = -3.40282e38f;
    for (int i = 0; i < m_numVertices; ++i) {
        const float distance = vertex(i).dot3(direction);
        if (distance > bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    supportingVertexOut = vertex(best);
    setVertexId(supportingVertexOut, best);
}

// Unpacks the transposed blocks; each vertex carries its id for the collision agents.
// @func 0x00A7C7E0 hkpConvexVerticesShape rotated-vertex unpacking (transposed blocks to points with ids)
// @func 0x0089DA90 hkpConvexVerticesShape::getOriginalVertices
void ConvexVerticesShape::getOriginalVertices(Array<Vector4>& verticesOut) const
{
    verticesOut.clear();
    if (verticesOut.capacity() < m_numVertices)
        verticesOut.reserve(ContainerHeapAllocator::s_alloc, m_numVertices, int(sizeof(Vector4)));
    for (int i = 0; i < m_numVertices; ++i) {
        Vector4 v = vertex(i);
        setVertexId(v, i);
        verticesOut.pushBack(v);
    }
}

// @func 0x0089D7B8 hkpConvexVerticesShape::getCollisionSpheres
const Vector4* ConvexVerticesShape::getCollisionSpheres(Vector4* buffer) const
{
    for (int i = 0; i < m_numVertices; ++i) {
        buffer[i] = vertex(i);
        buffer[i].w = m_radius;
    }
    return buffer;
}

// --- hkpSphereShape rays -----------------------------------------------------------------

namespace {
bool castRayAtOriginSphere(const Vector4& from, const Vector4& to, float radius, ShapeRayCastOutput& output)
{
    const Vector4 dir = to - from;
    const float lengthSquared = dir.lengthSquared3();
    if (lengthSquared <= 0.0f)
        return false;
    // Measured from the point of the line nearest to the centre, which keeps the
    // precision of rays that start far away.
    const float nearest = -from.dot3(dir) / lengthSquared;
    const Vector4 closest = from + dir * nearest;
    const float inside = radius * radius - closest.lengthSquared3();
    if (inside <= 0.0f)
        return false;
    const float fraction = nearest - std::sqrt(inside / lengthSquared);
    if (fraction < 0.0f || fraction >= output.hitFraction)
        return false;
    output.normal = (from + dir * fraction) * (1.0f / radius);
    output.normal.w = 0.0f;
    output.hitFraction = fraction;
    output.setKey(kInvalidShapeKey);
    return true;
}
} // namespace

bool SphereShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    const float* a = input.m_from.v;
    const float* b = input.m_to.v;
    return castRayAtOriginSphere(Vector4{a[0], a[1], a[2], 0.0f}, Vector4{b[0], b[1], b[2], 0.0f}, m_radius, output);
}

// @func 0x0089FFC0 hkpSphereShape::castRayBundle
int SphereShape::castRayBundle(const ShapeRayBundleCastInput& input, ShapeRayBundleCastOutput& output,
                               int activeMask) const
{
    int hits = 0;
    for (int i = 0; i < 4; ++i) {
        if ((activeMask & (1 << i)) && castRayAtOriginSphere(input.from[i], input.to[i], m_radius, output.outputs[i]))
            hits |= 1 << i;
    }
    return hits;
}

} // namespace hk
