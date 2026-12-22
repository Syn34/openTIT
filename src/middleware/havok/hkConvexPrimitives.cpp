// Queries of the convex primitives (hkpConvexShape defaults, hkpBoxShape,
// hkpCapsuleShape); see hkConvexShape.h.
#include "middleware/havok/hkSphereShape.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkHullRayCast.h"

#include <algorithm>
#include <cmath>
#include <limits>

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

// @func 0x008A054C hkpSphereShape::castRay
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

// --- rays against the other primitives ------------------------------------------------------------

namespace {
Vector4 pointOf(const RayVector& v) { return {v.v[0], v.v[1], v.v[2], 0.0f}; }

bool reportHit(const Vector4& normal, float fraction, ShapeRayCastOutput& output)
{
    output.normal = normal;
    output.hitFraction = fraction;
    output.setKey(kInvalidShapeKey);
    return true;
}
} // namespace

// Against the box grown by the convex radius (sharp edged). Rays that start inside do not hit.
// @func 0x00899204 hkpBoxShape::castRay
bool BoxShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    const Vector4 from = pointOf(input.m_from);
    const Vector4 path = pointOf(input.m_to) - from;
    float enter = -std::numeric_limits<float>::max(), leave = std::numeric_limits<float>::max();
    int side = 0;
    bool startsInside = true;
    for (int i = 0; i < 3; ++i) {
        const float extent = (&m_halfExtents.x)[i] + m_radius;
        const float start = (&from.x)[i], along = (&path.x)[i];
        if ((start <= -extent && start + along <= -extent) || (start >= extent && start + along >= extent))
            return false;
        startsInside &= std::fabs(start) < extent;
        if (along == 0.0f)
            continue;
        const float a = (-extent - start) / along, b = (extent - start) / along;
        if (std::min(a, b) > enter) {
            enter = std::min(a, b);
            side = i;
        }
        leave = std::min(leave, std::max(a, b));
    }
    if (startsInside || enter > leave || enter < 0.0f || enter >= output.hitFraction)
        return false;
    Vector4 normal;
    (&normal.x)[side] = (&path.x)[side] > 0.0f ? -1.0f : 1.0f;
    return reportHit(normal, enter, output);
}

// The tube between the two ends first, then the sphere of the end the ray meets the tube beyond.
// output.extraInfo tells what was hit: 0 and 1 the end spheres, 2 the tube.
// @func 0x00899C74 hkpCapsuleShape::castRay
bool CapsuleShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    constexpr int kHitTube = 2;
    const Vector4 from = pointOf(input.m_from);
    const Vector4 path = pointOf(input.m_to) - from;
    const Vector4 start = from - m_vertexA;
    Vector4 axis = m_vertexB - m_vertexA;
    axis.w = 0.0f;
    const float length = std::sqrt(axis.lengthSquared3());
    axis = length > 0.0f ? axis * (1.0f / length) : Vector4{};
    const float radiusSquared = m_radius * m_radius;

    const float startAlong = start.dot3(axis);
    const float nearestAlong = std::clamp(startAlong, 0.0f, length);
    if ((start - axis * nearestAlong).lengthSquared3() < radiusSquared)
        return false;   // starts inside

    const Vector4 startAcross = start - axis * startAlong;
    const Vector4 pathAcross = path - axis * path.dot3(axis);
    const float a = pathAcross.lengthSquared3();
    float fraction = -1.0f;   // where the ray enters the endless tube
    if (a > 0.0f) {
        const float nearest = -startAcross.dot3(pathAcross) / a;
        const float inside = radiusSquared - (startAcross + pathAcross * nearest).lengthSquared3();
        if (inside < 0.0f)
            return false;
        fraction = nearest - std::sqrt(inside / a);
    }
    if (fraction >= output.hitFraction)
        return false;
    const float along = startAlong + fraction * path.dot3(axis);
    if (fraction >= 0.0f && along > 0.0f && along < length) {
        Vector4 normal = startAcross + pathAcross * fraction;
        normal = normal * (1.0f / std::sqrt(normal.lengthSquared3()));
        output.extraInfo = kHitTube;
        return reportHit(normal, fraction, output);
    }
    if (fraction < 0.0f && startAcross.lengthSquared3() > radiusSquared)
        return false;   // moving away from the tube
    const int end = along <= 0.0f ? 0 : 1;
    Vector4 centre = end == 0 ? m_vertexA : m_vertexB;
    centre.w = 0.0f;
    if (!castRayAtOriginSphere(from - centre, from + path - centre, m_radius, output))
        return false;
    output.extraInfo = end;
    return true;
}

// The hull's face planes. NOTE: like the original these leave the convex radius out; only a hull without
// planes is cast against with it.
// @func 0x0089DBE0 hkpConvexVerticesShape::castRay
bool ConvexVerticesShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    const Vector4 from = pointOf(input.m_from), to = pointOf(input.m_to);
    if (m_planeEquations.size() == 0)
        return gsk::castRayAtHull(*this, from, to, output);
    float enter = -1.0f, leave = output.hitFraction;
    const Vector4* entered = nullptr;
    for (int i = 0; i < m_planeEquations.size(); ++i) {
        const Vector4& plane = m_planeEquations[i];
        const float atStart = plane.dot3(from) + plane.w, atEnd = plane.dot3(to) + plane.w;
        if (atStart >= 0.0f && atEnd >= 0.0f)
            return false;
        if (atStart < 0.0f && atEnd < 0.0f)
            continue;
        const float crossing = atStart / (atStart - atEnd);
        if (atStart < 0.0f) {
            leave = std::min(leave, crossing);
        } else if (crossing > enter) {
            enter = crossing;
            entered = &plane;
        }
    }
    if (!entered || enter < 0.0f || enter > leave)
        return false;
    return reportHit(*entered, enter, output);
}

} // namespace hk
