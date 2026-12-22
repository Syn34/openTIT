#include "sly/physics/HavokShapeAdapters.h"

#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMatrixOps.h"

#include <cmath>
#include <cstring>

namespace sly {
namespace physics {
namespace havok {

namespace {
ape::Vec4 point(float x, float y, float z, float w = 0.0f) { return ape::Vec4{ x, y, z, w }; }
ape::Vec4 toVec4(const ape::Vec3& v) { return point(v.x, v.y, v.z); }
} // namespace

// The box's first vertex is its +x+y+z corner, i.e. the half extents.
// @func 0x008990D0 hkpBoxShape::getFirstVertex
void BoxShape::getFirstVertex(ape::Vec4& out) const { out = toVec4(m_shape.halfExtents); }

// Boxes and spheres are centred on their origin.
// @func 0x008990E0 hkpBoxShape::getCentre
void BoxShape::getCentre(ape::Vec4& out) const { out = point(0, 0, 0); }

// @func 0x0089FECC hkpSphereShape::getFirstVertex
void SphereShape::getFirstVertex(ape::Vec4& out) const { out = point(0, 0, 0); }

// @func 0x0089FF34 hkpSphereShape::getCentre
void SphereShape::getCentre(ape::Vec4& out) const { out = point(0, 0, 0); }

// A sphere is a point with a convex radius: its only vertex is the origin (id 0)
// whatever the direction.
// @func 0x0089FF10 hkpSphereShape::getSupportingVertex
void SphereShape::getSupportingVertex(const ape::Vec4&, SupportVertex& out) const
{
    out.position = point(0, 0, 0);
}

// One collision sphere: the origin with the shape radius in w.
// @func 0x0089FF1C hkpSphereShape::getCollisionSpheres
ape::Vec4* SphereShape::getCollisionSpheres(ape::Vec4* spheresOut) const
{
    spheresOut[0] = point(0, 0, 0, m_shape.radius);
    return spheresOut;
}

// The capsule/cylinder segment runs along y; the first vertex is its second end point
// (vertex B on the console). NOTE: the console stores both end points freely; the PC
// shape is always axis-aligned in its local space.
// @func 0x008998C4 hkpCapsuleShape::getFirstVertex
void CapsuleShape::getFirstVertex(ape::Vec4& out) const { out = point(0, m_shape.halfExtents.y, 0); }

// @func 0x0089ECE0 hkpCylinderShape::getFirstVertex
void CylinderShape::getFirstVertex(ape::Vec4& out) const { out = point(0, m_shape.halfExtents.y, 0); }

// The centre of a convex hull is the centre of its bounds.
// @func 0x0089D4D4 hkpConvexVerticesShape::getCentre
void ConvexVerticesShape::getCentre(ape::Vec4& out) const
{
    if (!m_shape.hull) {
        out = point(0, 0, 0);
        return;
    }
    ape::Vec3 centre;
    ape::AabbCenter(m_shape.hull->bounds, centre);
    out = toVec4(centre);
}

// One collision sphere per hull vertex.
// @func 0x0089D4C8 hkpConvexVerticesShape::getNumCollisionSpheres
int ConvexVerticesShape::getNumCollisionSpheres() const
{
    return m_shape.hull ? static_cast<int>(m_shape.hull->vertices.size()) : 0;
}

// @func 0x008A0958 hkpTriangleShape::getFirstVertex
void TriangleShape::getFirstVertex(ape::Vec4& out) const { out = vertices[0]; }

// Three corners, plus three more for the far face of an extruded triangle.
// @func 0x008A08B0 hkpTriangleShape::getNumCollisionSpheres
int TriangleShape::getNumCollisionSpheres() const { return extruded ? 6 : 3; }

// @func 0x008B49FC hkpTransformShape::getContainer
// @func 0x008ED9E8 hkpListShape::getContainer
// @func 0x0089A408 hkpConvexTransformShape::getContainer
// @func 0x0089BB2C hkpConvexTranslateShape::getContainer
// @func 0x008A3758 hkpConvexPieceShape::getContainer
// @func 0x008B41BC hkpBvShape::getContainer
// @func 0x0099E130 hkpBvCompressedMeshShape::getContainer
// @func 0x009BEEA8 hkpStaticCompoundShape::getContainer
// @func 0x008A20FC hkpConvexListShape::getContainer
const ShapeContainer* ContainerShape::getContainer() const { return this; }


namespace {
// The console keeps a vertex id in the w word of each returned vertex: the id in the
// mantissa of a float with exponent bits 0x3F000000.
float vertexIdAsW(std::uint16_t id)
{
    std::uint32_t bits = 0x3F000000u | id;
    float w;
    std::memcpy(&w, &bits, sizeof(w));
    return w;
}
} // namespace

// @func 0x008995D8 hkpBoxShape::convertVertexIdsToVertices
void BoxShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, ape::Vec4* verticesOut) const
{
    const ape::Vec3& h = m_shape.halfExtents;
    for (int i = 0; i < numIds; ++i) {
        const std::uint16_t id = ids[i];
        verticesOut[i] = point((id & 1) ? -h.x : h.x, (id & 2) ? -h.y : h.y, (id & 4) ? -h.z : h.z,
                               vertexIdAsW(id));
    }
}

// A sphere's only vertex is its centre.
// @func 0x0089FED8 hkpSphereShape::convertVertexIdsToVertices
void SphereShape::convertVertexIdsToVertices(const std::uint16_t*, int numIds, ape::Vec4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i)
        verticesOut[i] = point(0, 0, 0);
}

// @func 0x0089FF40 hkpSphereShape::getAabb
void SphereShape::getAabb(const ape::Matrix34& localToWorld, float tolerance, ape::Aabb& out) const
{
    const float r = m_shape.radius + tolerance;
    const ape::Vec3& c = localToWorld.translation;
    out.min = ape::Vec3{c.x - r, c.y - r, c.z - r, c.pad - r};
    out.max = ape::Vec3{c.x + r, c.y + r, c.z + r, c.pad + r};
}

// The midpoint of the segment (the PC segment is centred on the origin).
// @func 0x00899894 hkpCapsuleShape::getCentre
void CapsuleShape::getCentre(ape::Vec4& out) const { out = point(0, 0, 0); }

// @func 0x008998D8 hkpCapsuleShape::convertVertexIdsToVertices
void CapsuleShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, ape::Vec4* verticesOut) const
{
    for (int i = 0; i < numIds; ++i) {
        const float y = ids[i] ? m_shape.halfExtents.y : -m_shape.halfExtents.y;
        verticesOut[i] = point(0, y, 0, vertexIdAsW(ids[i]));
    }
}

// @func 0x0089ECB0 hkpCylinderShape::getCentre
void CylinderShape::getCentre(ape::Vec4& out) const { out = point(0, 0, 0); }

// hkpCylinderShape's rim is virtually tessellated into a few segments per quadrant (the
// console's tessellation parameter, 0.3721 in sine steps); a vertex id picks one
// segment midpoint on one end disc.
// @func 0x0089EEA0 hkpCylinderShape::convertVertexIdsToVertices
void CylinderShape::convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, ape::Vec4* verticesOut) const
{
    constexpr float kSegmentStep = 0.37210527f;
    const float radius = m_shape.radius;
    const float halfHeight = m_shape.halfExtents.y;
    for (int i = 0; i < numIds; ++i) {
        const std::uint16_t id = ids[i];
        const float sine = ((id & 0xF) + 0.5f) * kSegmentStep;
        const float cosine = std::sqrt(1.0f - sine * sine);
        float a = (id & 0x10) ? cosine : sine;
        float b = (id & 0x10) ? sine : cosine;
        if (!(id & 0x20))
            a = -a;
        if (!(id & 0x40))
            b = -b;
        const float y = (id & 0x80) ? -halfHeight : halfHeight;
        verticesOut[i] = point(a * radius, y, b * radius, vertexIdAsW(id));
    }
}

// @func 0x0089ECF0 hkpCylinderShape::getAabb
void CylinderShape::getAabb(const ape::Matrix34& localToWorld, float tolerance, ape::Aabb& out) const
{
    out = m_shape.WorldBounds(localToWorld);
    out.min = ape::Vec3{out.min.x - tolerance, out.min.y - tolerance, out.min.z - tolerance, out.min.pad};
    out.max = ape::Vec3{out.max.x + tolerance, out.max.y + tolerance, out.max.z + tolerance, out.max.pad};
}

// Every convex adapter casts through the PC world's ray-against-shape test in the
// shape's own frame.
// @func 0x0089F3F8 hkpCylinderShape::castRay
// @func 0x00899204 hkpBoxShape::castRay
// @func 0x008A054C hkpSphereShape::castRay
// @func 0x00899C74 hkpCapsuleShape::castRay
bool ConvexShapeAdapter::castRay(const ape::Vec3& from, const ape::Vec3& to, float& fractionInOut,
                            ape::Vec3& normalOut) const
{
    ape::Matrix34 identity;
    ape::Matrix34FromTranslation(identity, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
    float fraction = 1.0f;
    ape::Vec3 normal;
    if (!RayShape(from, to, m_shape, identity, fraction, normal) || fraction >= fractionInOut)
        return false;
    fractionInOut = fraction;
    normalOut = normal;
    return true;
}

// Picks the end by the sign of the direction along the axis, then the rim segment whose
// midpoint lies closest to the direction's projection onto the end disc.
// @func 0x008A0B40 hkpTriangleShape::castRay
bool TriangleShape::castRay(const ape::Vec3& from, const ape::Vec3& to, float& fractionInOut,
                            ape::Vec3& normalOut) const
{
    const ape::Vec4& a = vertices[0];
    const ape::Vec4& b = vertices[1];
    const ape::Vec4& c = vertices[2];
    const float e1[3] = {b.x - a.x, b.y - a.y, b.z - a.z};
    const float e2[3] = {c.x - a.x, c.y - a.y, c.z - a.z};
    float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
    const float dir[3] = {to.x - from.x, to.y - from.y, to.z - from.z};
    const float denom = n[0] * dir[0] + n[1] * dir[1] + n[2] * dir[2];
    if (std::fabs(denom) < 1e-12f)
        return false;   // parallel to the plane
    const float rel[3] = {a.x - from.x, a.y - from.y, a.z - from.z};
    const float t = (n[0] * rel[0] + n[1] * rel[1] + n[2] * rel[2]) / denom;
    if (t < 0.0f || t >= fractionInOut)
        return false;
    // Inside test: the hit point must be on the inner side of all three edges.
    const float p[3] = {from.x + dir[0] * t, from.y + dir[1] * t, from.z + dir[2] * t};
    const ape::Vec4* corners[3] = {&a, &b, &c};
    for (int i = 0; i < 3; ++i) {
        const ape::Vec4& u = *corners[i];
        const ape::Vec4& v = *corners[(i + 1) % 3];
        const float edge[3] = {v.x - u.x, v.y - u.y, v.z - u.z};
        const float toP[3] = {p[0] - u.x, p[1] - u.y, p[2] - u.z};
        const float cross[3] = {edge[1] * toP[2] - edge[2] * toP[1], edge[2] * toP[0] - edge[0] * toP[2],
                                edge[0] * toP[1] - edge[1] * toP[0]};
        if (cross[0] * n[0] + cross[1] * n[1] + cross[2] * n[2] < 0.0f)
            return false;
    }
    const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    const float sign = denom > 0.0f ? -1.0f : 1.0f;   // face the ray's start
    fractionInOut = t;
    normalOut = ape::Vec3{n[0] * sign / len, n[1] * sign / len, n[2] * sign / len, 0.0f};
    return true;
}

// @func 0x0089F9A4 hkpCylinderShape::getSupportingVertex
void CylinderShape::getSupportingVertex(const ape::Vec4& direction, SupportVertex& out) const
{
    constexpr float kSegmentStep = 0.37210527f;
    float x = direction.x;
    float z = direction.z;
    const float lengthSq = x * x + z * z;
    if (lengthSq > 1e-30f) {
        const float inv = 1.0f / std::sqrt(lengthSq);
        x *= inv;
        z *= inv;
    } else {
        x = 1.0f;
        z = 0.0f;
    }
    // The smaller of the two components selects the segment, the larger the quadrant half.
    const bool xIsMinor = std::fabs(x) <= std::fabs(z);
    const float minor = xIsMinor ? std::fabs(x) : std::fabs(z);
    // 0.05 plus the 0.01 the console's round-up threshold comes to (see finishCylinderShape).
    int segment = static_cast<int>(minor / kSegmentStep + 0.06f);
    if (segment < 0)
        segment = 0;
    if (segment > 15)
        segment = 15;
    std::uint16_t id = static_cast<std::uint16_t>(segment);
    if (!xIsMinor)
        id |= 0x10;
    if (x >= 0.0f)
        id |= 0x20;
    if (z >= 0.0f)
        id |= 0x40;
    if (direction.y < 0.0f)
        id |= 0x80;
    convertVertexIdsToVertices(&id, 1, &out.position);
}

// @func 0x0089F0C8 hkpCylinderShape::getCollisionSpheres
ape::Vec4* CylinderShape::getCollisionSpheres(ape::Vec4* spheresOut) const
{
    constexpr float kDiagonal = 0.70710677f;
    const float r = m_shape.radius;
    const float d = r * kDiagonal;
    const float rim[8][2] = { { r, 0 }, { -r, 0 }, { 0, r }, { 0, -r }, { d, d }, { -d, -d }, { d, -d }, { -d, d } };
    ape::Vec4* out = spheresOut;
    for (float y : { m_shape.halfExtents.y, -m_shape.halfExtents.y })
        for (const auto& p : rim)
            *out++ = point(p[0], y, p[1], 0.0f);
    *out++ = point(0, m_shape.halfExtents.y, 0, 0.0f);
    *out++ = point(0, -m_shape.halfExtents.y, 0, 0.0f);
    return out;
}

} // namespace havok
} // namespace physics
} // namespace sly
