// hkpConvexTranslateShape's convex queries: the child's answers moved by the
// translation. Also the one hkpConvexTransformShape query that needs no transform.
#include "middleware/havok/hkMeshShapes.h"

#include <algorithm>
#include <cmath>

namespace hk {

// The child's box is computed in the same frame and then moved by the translation
// rotated into world space.
// @func 0x0089BFE0 hkpConvexTranslateShape::getAabb
void ConvexTranslateShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    child().getAabb(localToWorld, tolerance, out);
    const Vector4 offset = rotatedDir(localToWorld.rotation, m_translation);
    out.min = out.min + offset;
    out.max = out.max + offset;
}

// @func 0x0089C10C hkpConvexTranslateShape::calcSizeForSpu
int ConvexTranslateShape::calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const
{
    constexpr int kOwnSize = 0x30;   // sizeof(hkpConvexTranslateShape) on the console
    const int bufferLeft = spuBufferSizeLeft - kOwnSize;
    const int childSize = child().calcSizeForSpu(input, bufferLeft);
    if (childSize < 0 || childSize > bufferLeft)
        return -1;
    const bool childFollows = m_childShape == reinterpret_cast<const Shape*>(this + 1);
    if (childFollows) {
        m_childShapeSizeForSpu = 0;
        return kOwnSize + childSize;
    }
    m_childShapeSizeForSpu = childSize;
    return kOwnSize;
}

// @func 0x0089C1C4 hkpConvexTranslateShape::getSupportingVertex
void ConvexTranslateShape::getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const
{
    child().getSupportingVertex(direction, supportingVertexOut);
    supportingVertexOut = translated(supportingVertexOut);
}

// @func 0x0089BD70 hkpConvexTranslateShape::convertVertexIdsToVertices
void ConvexTranslateShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds,
                                                      Vector4* verticesOut) const
{
    child().convertVertexIdsToVertices(ids, numIds, verticesOut);
    for (int i = 0; i < numIds; ++i)
        verticesOut[i] = translated(verticesOut[i]);
}

// @func 0x0089BD00 hkpConvexTranslateShape::getCentre
void ConvexTranslateShape::getCentre(Vector4& centreOut) const
{
    child().getCentre(centreOut);
    centreOut = centreOut + m_translation;
}

// @func 0x0089BBCC hkpConvexTranslateShape::getNumCollisionSpheres
int ConvexTranslateShape::getNumCollisionSpheres() const
{
    return child().getNumCollisionSpheres();
}

// @func 0x0089BC18 hkpConvexTranslateShape::getCollisionSpheres
const Vector4* ConvexTranslateShape::getCollisionSpheres(Vector4* buffer) const
{
    const int numSpheres = child().getNumCollisionSpheres();
    const Vector4* spheres = child().getCollisionSpheres(buffer);
    for (int i = 0; i < numSpheres; ++i)
        buffer[i] = spheres[i] + m_translation;
    return buffer;
}

// @func 0x0089BB38 hkpConvexTranslateShape::getMaximumProjection
float ConvexTranslateShape::getMaximumProjection(const Vector4& direction) const
{
    return child().getMaximumProjection(direction) + direction.dot3(m_translation);
}

// @func 0x0089BF70 hkpConvexTranslateShape::getFirstVertex
void ConvexTranslateShape::getFirstVertex(Vector4& vertexOut) const
{
    child().getFirstVertex(vertexOut);
    vertexOut = vertexOut + m_translation;
}

// @func 0x0089A414 hkpConvexTransformShape::getNumCollisionSpheres
int ConvexTransformShape::getNumCollisionSpheres() const
{
    return child().getNumCollisionSpheres();
}

// @func 0x0089AAA8 hkpConvexTransformShape::hkpConvexTransformShape
ConvexTransformShape::ConvexTransformShape(const ConvexShape* child, const Transform& transform)
{
    initConvexTransformShapeBase(*this, kShapeTypeConvexTransform, child->m_radius, child);
    m_transform.setFromTransformNoScale(transform);
    m_extraScale = {0.0f, 0.0f, 0.0f, 0.0f};
}

// @func 0x0089B780 hkpConvexTransformShape::hkpConvexTransformShape(child, hkQsTransform)
ConvexTransformShape::ConvexTransformShape(const ConvexShape* child, const QsTransform& transform)
{
    initConvexTransformShapeBase(*this, kShapeTypeConvexTransform, child->m_radius, child);
    m_transform = transform;
    m_extraScale = {0.0f, 0.0f, 0.0f, 0.0f};

    const float scale[3] = {transform.scale.x, transform.scale.y, transform.scale.z};
    constexpr float kUnitTolerance = 1.1920929e-7f;
    if (std::fabs(scale[0] - 1.0f) < kUnitTolerance && std::fabs(scale[1] - 1.0f) < kUnitTolerance
        && std::fabs(scale[2] - 1.0f) < kUnitTolerance)
        return;

    // Spheres and capsules are nothing but their radius: that scales instead.
    if (child->getNumCollisionSpheres() <= 2) {
        m_radius = child->m_radius * std::fabs(scale[0]);
        return;
    }

    Transform identity;
    static_cast<Matrix3&>(identity.rotation) = Matrix3::identity();
    Aabb box;
    child->getAabb(identity, 0.0f, box);
    const float radius = child->m_radius;
    const float centre[3] = {(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f,
                             (box.min.z + box.max.z) * 0.5f};
    // Half extents of the child without its radius, and of the scaled shape with it.
    const float core[3] = {(box.max.x - box.min.x) * 0.5f - radius, (box.max.y - box.min.y) * 0.5f - radius,
                           (box.max.z - box.min.z) * 0.5f - radius};
    float outer[3];
    for (int i = 0; i < 3; ++i)
        outer[i] = (core[i] + radius) * std::fabs(scale[i]);
    const float thinnest = std::min(outer[0], std::min(outer[1], outer[2]));
    if (!(thinnest > radius))
        m_radius = thinnest;

    float extra[3];
    for (int i = 0; i < 3; ++i) {
        const float e = core[i] == 0.0f ? 0.0f : (radius * std::fabs(scale[i]) - m_radius) / core[i];
        extra[i] = std::signbit(scale[i]) ? -e : e;
    }
    m_extraScale = {extra[0], extra[1], extra[2], centre[2]};
    m_transform.translation.w = centre[0];
    m_transform.scale.w = centre[1];
}

Vector4 ConvexTransformShape::transformVertex(const Vector4& v) const
{
    const Vector4& s = m_transform.scale;
    const Vector4 centre{m_transform.translation.w, s.w, m_extraScale.w, 0.0f};
    const Vector4 local{v.x * s.x + m_extraScale.x * (v.x - centre.x),
                        v.y * s.y + m_extraScale.y * (v.y - centre.y),
                        v.z * s.z + m_extraScale.z * (v.z - centre.z), 0.0f};
    const Vector4 p = rotatedDir(m_transform.rotation, local) + m_transform.translation;
    return {p.x, p.y, p.z, 0.0f};
}

// The child's box in its own frame, scaled, then boxed again in world space.
// @func 0x0089A8BC hkpConvexTransformShape::getAabb
void ConvexTransformShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    Transform identity;
    identity.rotation.col[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    identity.rotation.col[1] = {0.0f, 1.0f, 0.0f, 0.0f};
    identity.rotation.col[2] = {0.0f, 0.0f, 1.0f, 0.0f};
    identity.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    Aabb local;
    child().getAabb(identity, 0.0f, local);
    const Vector4& s = m_transform.scale;
    const Vector4 centre{(local.min.x + local.max.x) * 0.5f * s.x, (local.min.y + local.max.y) * 0.5f * s.y,
                         (local.min.z + local.max.z) * 0.5f * s.z, 0.0f};
    const Vector4 half{(local.max.x - local.min.x) * 0.5f * s.x, (local.max.y - local.min.y) * 0.5f * s.y,
                       (local.max.z - local.min.z) * 0.5f * s.z, 0.0f};
    Transform placement;
    m_transform.copyToTransformNoScale(placement);
    Transform world;
    world.setMul(localToWorld, placement);
    const Vector4 c = world.rotation.multiply(centre) + world.translation;
    Vector4 extent{tolerance, tolerance, tolerance, 0.0f};
    for (int axis = 0; axis < 3; ++axis) {
        const Vector4& col = world.rotation.col[axis];
        const float h = std::fabs((&half.x)[axis]);   // mirrored scales give negative halves
        extent = {extent.x + std::fabs(col.x) * h, extent.y + std::fabs(col.y) * h, extent.z + std::fabs(col.z) * h, 0.0f};
    }
    out.min = c - extent;
    out.max = c + extent;
}

// The wrapper is 0x60 bytes on the console; the child travels with it only when it
// is stored right behind the wrapper.
// @func 0x0089A804 hkpConvexTransformShape::calcSizeForSpu
int ConvexTransformShape::calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const
{
    constexpr int kOwnSize = 0x60;
    const int bufferLeft = spuBufferSizeLeft - kOwnSize;
    const int childSize = child().calcSizeForSpu(input, bufferLeft);
    if (childSize < 0 || childSize > bufferLeft)
        return -1;
    if (m_childShape == reinterpret_cast<const Shape*>(reinterpret_cast<const std::uint8_t*>(this) + kOwnSize)) {
        m_childShapeSizeForSpu = 0;
        return kOwnSize + childSize;
    }
    m_childShapeSizeForSpu = childSize;
    return kOwnSize;
}

// The direction goes into the child's frame (inverse rotation, then the scale).
// @func 0x0089B03C hkpConvexTransformShape::getSupportingVertex
void ConvexTransformShape::getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const
{
    const Vector4 d = rotatedInverseDir(m_transform.rotation, direction);
    const Vector4& s = m_transform.scale;
    Vector4 local;
    child().getSupportingVertex({d.x * s.x, d.y * s.y, d.z * s.z, 0.0f}, local);
    const Vector4 p = transformVertex(local);
    supportingVertexOut = {p.x, p.y, p.z, local.w};
}

// @func 0x0089A460 hkpConvexTransformShape::convertVertexIdsToVertices
void ConvexTransformShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds,
                                                      Vector4* verticesOut) const
{
    child().convertVertexIdsToVertices(ids, numIds, verticesOut);
    for (int i = 0; i < numIds; ++i) {
        const Vector4 p = transformVertex(verticesOut[i]);
        verticesOut[i] = {p.x, p.y, p.z, verticesOut[i].w};
    }
}

// @func 0x0089B60C hkpConvexTransformShape::getCentre
void ConvexTransformShape::getCentre(Vector4& centreOut) const
{
    Vector4 local;
    child().getCentre(local);
    centreOut = transformVertex(local);
}

// Each sphere centre moves; its radius (w) stays.
// @func 0x0089B2A0 hkpConvexTransformShape::getCollisionSpheres
const Vector4* ConvexTransformShape::getCollisionSpheres(Vector4* buffer) const
{
    const int numSpheres = child().getNumCollisionSpheres();
    const Vector4* spheres = child().getCollisionSpheres(buffer);
    for (int i = 0; i < numSpheres; ++i) {
        const Vector4 p = transformVertex(spheres[i]);
        buffer[i] = {p.x, p.y, p.z, spheres[i].w};
    }
    return buffer;
}

// @func 0x0089B498 hkpConvexTransformShape::getFirstVertex
void ConvexTransformShape::getFirstVertex(Vector4& vertexOut) const
{
    Vector4 local;
    child().getFirstVertex(local);
    vertexOut = transformVertex(local);
}

} // namespace hk

// --- hkpTriangleShape ------------------------------------------------------------------

namespace hk {

namespace {
// Corner and extrusion factor of each triangle vertex id: ids 3-5 are the extruded
// copies of corners 0-2.
int kCornerOfVertexId[6];
constexpr float kExtrusionOfVertexId[6] = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};

// hkpTriangleShape's static initialiser builds the corner table once at start-up
// (the console's static-init entry passes (1, 0xFFFF) to the builder).
// @func 0x008A0908 hkpTriangleShape static vertex-id table builder
void buildTriangleVertexIdTable()
{
    for (int id = 0; id < 6; ++id)
        kCornerOfVertexId[id] = id % 3;
}

// @func 0x008A0948 _GLOBAL__I_ hkpTriangleShape static vertex-id table
struct TriangleVertexIdTableInit {
    TriangleVertexIdTableInit() { buildTriangleVertexIdTable(); }
} g_triangleVertexIdTableInit;

Vector4 componentMin(const Vector4& a, const Vector4& b)
{
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z), std::min(a.w, b.w)};
}
Vector4 componentMax(const Vector4& a, const Vector4& b)
{
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z), std::max(a.w, b.w)};
}
} // namespace

// The extrusion is applied to the world box as stored (it is zero for flat triangles).
// @func 0x008A0F48 hkpTriangleShape::getAabb
void TriangleShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    const Vector4 a = transformedPos(localToWorld, m_vertices[0]);
    const Vector4 b = transformedPos(localToWorld, m_vertices[1]);
    const Vector4 c = transformedPos(localToWorld, m_vertices[2]);
    out.min = componentMin(componentMin(a, b), c);
    out.max = componentMax(componentMax(a, b), c);
    out.min = componentMin(out.min, out.min + m_extrusion);
    out.max = componentMax(out.max, out.max + m_extrusion);
    const float grow = m_radius + tolerance;
    const Vector4 growVector{grow, grow, grow, grow};
    out.min = out.min - growVector;
    out.max = out.max + growVector;
}

// The furthest corner; when the extrusion points along the direction, its extruded copy.
// @func 0x008A0968 hkpTriangleShape::getSupportingVertex
void TriangleShape::getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const
{
    int best = 0;
    float bestDistance = m_vertices[0].dot3(direction);
    for (int i = 1; i < 3; ++i) {
        const float distance = m_vertices[i].dot3(direction);
        if (distance > bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    supportingVertexOut = m_vertices[best];
    if (m_extrusion.dot3(direction) > 0.0f) {
        supportingVertexOut = supportingVertexOut + m_extrusion;
        best += 3;
    }
    setVertexId(supportingVertexOut, best);
}

// @func 0x008A0EC8 hkpTriangleShape::convertVertexIdsToVertices
void TriangleShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i) {
        const int id = ids[i];
        verticesOut[i] = m_vertices[kCornerOfVertexId[id]] + m_extrusion * kExtrusionOfVertexId[id];
        setVertexId(verticesOut[i], id);
    }
}

// Two-sided ray / triangle test per ray: the hit point must lie inside all three edges
// (with a small tolerance relative to the triangle's size); the reported normal is the
// unit face normal turned towards the ray's start, and the hit's key slot is cleared.
// @func 0x008A18D0 hkpTriangleShape::castRayBundle
int TriangleShape::castRayBundle(const ShapeRayBundleCastInput& input, ShapeRayBundleCastOutput& output,
                                 int activeMask) const
{
    const Vector4 edge0 = m_vertices[1] - m_vertices[0];
    const Vector4 edge1 = m_vertices[2] - m_vertices[1];
    const Vector4 edge2 = m_vertices[0] - m_vertices[2];
    Vector4 normal = edge0.cross(m_vertices[2] - m_vertices[0]);
    const float normalLengthSquared = normal.lengthSquared3();
    if (normalLengthSquared <= 0.0f)
        return 0;
    normal = normal * (1.0f / std::sqrt(normalLengthSquared));
    const float planeDistance = normal.dot3(m_vertices[0]);
    const float edgeTolerance = -1e-5f * normalLengthSquared;

    int hits = 0;
    for (int i = 0; i < 4; ++i) {
        if (!(activeMask & (1 << i)))
            continue;
        const float startDistance = normal.dot3(input.from[i]) - planeDistance;
        const float endDistance = normal.dot3(input.to[i]) - planeDistance;
        if (startDistance * endDistance > 0.0f || startDistance == endDistance)
            continue;   // both ends on the same side
        const float fraction = startDistance / (startDistance - endDistance);
        ShapeRayCastOutput& out = output.outputs[i];
        if (!(fraction < out.hitFraction))
            continue;

        const Vector4 point = input.from[i] + (input.to[i] - input.from[i]) * fraction;
        const Vector4 unitNormalScaled = normal * std::sqrt(normalLengthSquared);
        const bool inside = edge0.cross(point - m_vertices[0]).dot3(unitNormalScaled) >= edgeTolerance
                         && edge1.cross(point - m_vertices[1]).dot3(unitNormalScaled) >= edgeTolerance
                         && edge2.cross(point - m_vertices[2]).dot3(unitNormalScaled) >= edgeTolerance;
        if (!inside)
            continue;

        out.normal = startDistance >= 0.0f ? normal : normal * -1.0f;
        out.normal.w = 0.0f;
        out.hitFraction = fraction;
        out.setKey(kInvalidShapeKey);
        hits |= 1 << i;
    }
    return hits;
}

// @func 0x008A0B40 hkpTriangleShape::castRay
bool TriangleShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    const Vector4 from{input.m_from.v[0], input.m_from.v[1], input.m_from.v[2], 0.0f};
    const Vector4 to{input.m_to.v[0], input.m_to.v[1], input.m_to.v[2], 0.0f};
    const Vector4 normal = (m_vertices[1] - m_vertices[0]).cross(m_vertices[2] - m_vertices[0]);
    const float size = normal.lengthSquared3();
    const float startDistance = normal.dot3(from - m_vertices[0]);
    const float endDistance = startDistance + normal.dot3(to - from);
    // The ends must lie on different sides; a ray may start in the plane but not run in it.
    if (size <= 0.0f || startDistance * endDistance > 0.0f || endDistance == startDistance)
        return false;
    const float fraction = startDistance / (startDistance - endDistance);
    if (!(fraction < output.hitFraction))
        return false;
    // Hits a little outside the edges count, so that rays do not slip between two triangles.
    const float edgeTolerance = -1.0e-4f * size;
    const Vector4 point = from + (to - from) * fraction;
    for (int i = 0; i < 3; ++i) {
        const Vector4 a = m_vertices[i] - point, b = m_vertices[(i + 1) % 3] - point;
        if (a.cross(b).dot3(normal) < edgeTolerance)
            return false;
    }
    output.normal = normal * ((std::signbit(startDistance) ? -1.0f : 1.0f) / std::sqrt(size));
    output.normal.w = 0.0f;
    output.hitFraction = fraction;
    output.setKey(kInvalidShapeKey);
    return true;
}

// @func 0x008A08C8 hkpTriangleShape::getCentre
void TriangleShape::getCentre(Vector4& centreOut) const
{
    centreOut = (m_vertices[0] + m_vertices[1] + m_vertices[2]) * (1.0f / 3.0f);
}

// @func 0x008A0A68 hkpTriangleShape::getCollisionSpheres
const Vector4* TriangleShape::getCollisionSpheres(Vector4* buffer) const
{
    for (int i = 0; i < 3; ++i) {
        buffer[i] = m_vertices[i];
        buffer[i].w = m_radius;
    }
    if (m_isExtruded) {
        for (int i = 0; i < 3; ++i) {
            buffer[3 + i] = m_vertices[i] + m_extrusion;
            buffer[3 + i].w = m_radius;
        }
    }
    return buffer;
}

} // namespace hk

// ---------------------------------------------------------------------------
// Ray casts through the convex wrappers: the ray is moved into the child's frame,
// cast against the child one shape-key level down, and the hit is moved back.

namespace hk {

namespace {

Vector4 normalized3(const Vector4& v)
{
    const float lengthSq = v.lengthSquared3();
    if (lengthSq <= 0.0f)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    const float inv = 1.0f / std::sqrt(lengthSq);
    return {v.x * inv, v.y * inv, v.z * inv, 0.0f};
}

ShapeRayCastInput withEnds(const ShapeRayCastInput& input, const Vector4& from, const Vector4& to)
{
    ShapeRayCastInput out = input;
    out.m_from = {{from.x, from.y, from.z, input.m_from.v[3]}};
    out.m_to = {{to.x, to.y, to.z, input.m_to.v[3]}};
    return out;
}

Vector4 toVector(const RayVector& r) { return {r.v[0], r.v[1], r.v[2], r.v[3]}; }

} // namespace

// @func 0x0089C24C hkpConvexTranslateShape::castRay
bool ConvexTranslateShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    const ShapeRayCastInput local =
        withEnds(input, toVector(input.m_from) - m_translation, toVector(input.m_to) - m_translation);
    output.changeLevel(+1);
    const bool hit = child().castRay(local, output);
    output.changeLevel(-1);
    if (hit)
        output.setKey(0);
    return hit;
}

// The child is cast as a body placed by the parent's transform followed by the
// translation, so the hits it reports are already in world space.
// @func 0x0089BE28 hkpConvexTranslateShape::castRayWithCollector
void ConvexTranslateShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                                RayHitCollector& collector) const
{
    const ShapeRayCastInput local =
        withEnds(input, toVector(input.m_from) - m_translation, toVector(input.m_to) - m_translation);

    Transform translation;
    static_cast<Matrix3&>(translation.rotation) = Matrix3::identity();
    translation.translation = m_translation;
    Transform childToWorld;
    childToWorld.setMul(*static_cast<const Transform*>(cdBody.m_motion), translation);

    const CdBody childBody{m_childShape, 0, &childToWorld, &cdBody};
    child().castRayWithCollector(local, childBody, collector);
}

// The ray goes into the child's frame through the inverse rotation and scale; the hit
// fraction is unchanged by the affine map, the normal comes back through the
// inverse-transpose (divide by scale, rotate) and is renormalized.
// @func 0x0089AC78 hkpConvexTransformShape::castRay
bool ConvexTransformShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    const Vector4& s = m_transform.scale;
    const auto toChild = [&](const Vector4& p) {
        const Vector4 r = rotatedInverseDir(m_transform.rotation, p - m_transform.translation);
        return Vector4{r.x / s.x, r.y / s.y, r.z / s.z, 0.0f};
    };
    const ShapeRayCastInput local = withEnds(input, toChild(toVector(input.m_from)), toChild(toVector(input.m_to)));

    output.changeLevel(+1);
    const bool hit = child().castRay(local, output);
    output.changeLevel(-1);
    if (hit) {
        const Vector4 n{output.normal.x / s.x, output.normal.y / s.y, output.normal.z / s.z, 0.0f};
        output.normal = normalized3(rotatedDir(m_transform.rotation, n));
        output.setKey(0);
    }
    return hit;
}

// Casts against itself and reports the hit (normal in world space) for the child body.
// @func 0x0089A5F0 hkpConvexTransformShape::castRayWithCollector
void ConvexTransformShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                                RayHitCollector& collector) const
{
    ShapeRayCastOutput output;
    if (!castRay(input, output))
        return;
    const Transform& bodyToWorld = *static_cast<const Transform*>(cdBody.m_motion);
    output.normal = rotatedDir(bodyToWorld.rotation, output.normal);
    const CdBody childBody{m_childShape, 0, cdBody.m_motion, &cdBody};
    collector.addRayHit(childBody, output);
}

} // namespace hk
