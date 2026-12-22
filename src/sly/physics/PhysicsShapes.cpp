// openTIT - Shape tests of the PC physics world (see PhysicsWorld.h).
#include "sly/physics/PhysicsWorld.h"

#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkHullRayCast.h"
#include "middleware/havok/hkWeldingUtility.h"
#include "sly/physics/PhysicsClosestPoints.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace sly {
namespace physics {

namespace {

ape::Vec3 V(float x, float y, float z) { return { x, y, z, 0.0f }; }
ape::Vec3 VAdd(const ape::Vec3& a, const ape::Vec3& b) { return V(a.x + b.x, a.y + b.y, a.z + b.z); }
ape::Vec3 VSub(const ape::Vec3& a, const ape::Vec3& b) { return V(a.x - b.x, a.y - b.y, a.z - b.z); }
ape::Vec3 Scale(const ape::Vec3& a, float s) { return V(a.x * s, a.y * s, a.z * s); }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return V(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
float Component(const ape::Vec3& v, int axis) { return axis == 0 ? v.x : (axis == 1 ? v.y : v.z); }
const ape::Vec3& Axis(const ape::Matrix34& m, int axis)
{
    return axis == 0 ? m.xAxis : (axis == 1 ? m.yAxis : m.zAxis);
}

// A shape resolved to world space: a sphere centre, a box frame or a
// capsule frame (its segment runs along the frame's y axis).
struct Placed {
    ShapeKind kind;
    ape::Matrix34 frame;   // box/capsule frame (axes unit length) / sphere centre in translation
    float radius;
    ape::Vec3 half;        // box half extents; capsule / cylinder half length in y
    const ConvexHull* hull = nullptr;   // ConvexHull only (local corners)
};

Placed Place(const Shape& shape, const ape::Matrix34& owner)
{
    Placed p;
    p.kind = shape.kind == ShapeKind::None ? ShapeKind::Sphere : shape.kind;
    p.frame = shape.hasOffset ? Concatenate(shape.offset, owner) : owner;
    p.radius = shape.kind == ShapeKind::Sphere || shape.kind == ShapeKind::Capsule ||
                       shape.kind == ShapeKind::Cylinder || shape.kind == ShapeKind::ConvexHull
                   ? shape.radius
                   : 0.0f;
    p.half = shape.halfExtents;
    p.hull = shape.hull.get();
    return p;
}

// End points of a placed capsule's segment.
void CapsuleSegment(const Placed& c, ape::Vec3& a, ape::Vec3& b)
{
    ape::Vec3 along = Scale(c.frame.yAxis, c.half.y);
    a = VSub(c.frame.translation, along);
    b = VAdd(c.frame.translation, along);
}

// Point of the segment [a, b] nearest to `point`.
ape::Vec3 ClosestOnSegment(const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& point)
{
    ape::Vec3 ab = VSub(b, a);
    float lenSq = Dot(ab, ab);
    float t = lenSq > 1e-12f ? std::clamp(Dot(VSub(point, a), ab) / lenSq, 0.0f, 1.0f) : 0.0f;
    return VAdd(a, Scale(ab, t));
}

// Nearest points of the segments [p1, q1] and [p2, q2].
void ClosestSegmentPoints(const ape::Vec3& p1, const ape::Vec3& q1, const ape::Vec3& p2, const ape::Vec3& q2,
                          ape::Vec3& c1, ape::Vec3& c2)
{
    ape::Vec3 d1 = VSub(q1, p1), d2 = VSub(q2, p2), r = VSub(p1, p2);
    float a = Dot(d1, d1), e = Dot(d2, d2), f = Dot(d2, r);
    float s = 0.0f, t = 0.0f;
    if (a <= 1e-12f && e <= 1e-12f) {
        c1 = p1;
        c2 = p2;
        return;
    }
    if (a <= 1e-12f) {
        t = std::clamp(f / e, 0.0f, 1.0f);
    } else {
        float c = Dot(d1, r);
        if (e <= 1e-12f) {
            s = std::clamp(-c / a, 0.0f, 1.0f);
        } else {
            float b = Dot(d1, d2);
            float denom = a * e - b * b;
            s = denom > 1e-12f ? std::clamp((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = std::clamp(-c / a, 0.0f, 1.0f);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = std::clamp((b - c) / a, 0.0f, 1.0f);
            }
        }
    }
    c1 = VAdd(p1, Scale(d1, s));
    c2 = VAdd(p2, Scale(d2, t));
}

// A sphere of a capsule's radius at `centre`.
Placed SphereAt(const Placed& capsule, const ape::Vec3& centre)
{
    Placed sphere = capsule;
    sphere.kind = ShapeKind::Sphere;
    sphere.frame.translation = centre;
    return sphere;
}

bool SphereSphere(const Placed& a, const Placed& b, ape::Vec3* normal, float* depth)
{
    ape::Vec3 d = VSub(a.frame.translation, b.frame.translation);
    float r = a.radius + b.radius;
    float distSq = Dot(d, d);
    if (distSq > r * r)
        return false;
    float dist = std::sqrt(distSq);
    if (normal)
        *normal = dist > 1e-6f ? Scale(d, 1.0f / dist) : V(0.0f, 1.0f, 0.0f);
    if (depth)
        *depth = r - dist;
    return true;
}

// Sphere `s` against box `b`; the normal points from the box to the sphere.
bool SphereBox(const Placed& s, const Placed& b, ape::Vec3* normal, float* depth)
{
    ape::Vec3 local = InverseTransformPoint(b.frame, s.frame.translation);
    ape::Vec3 closest = V(std::clamp(local.x, -b.half.x, b.half.x), std::clamp(local.y, -b.half.y, b.half.y),
                          std::clamp(local.z, -b.half.z, b.half.z));
    ape::Vec3 d = VSub(local, closest);
    float distSq = Dot(d, d);
    if (distSq > s.radius * s.radius)
        return false;
    ape::Vec3 localNormal;
    float penetration;
    if (distSq > 1e-12f) {
        float dist = std::sqrt(distSq);
        localNormal = Scale(d, 1.0f / dist);
        penetration = s.radius - dist;
    } else {
        // Centre inside the box: leave through the nearest face.
        float best = 1e30f;
        int bestAxis = 1;
        float sign = 1.0f;
        for (int axis = 0; axis < 3; ++axis) {
            float h = Component(b.half, axis), c = Component(local, axis);
            float room = h - std::fabs(c);
            if (room < best) {
                best = room;
                bestAxis = axis;
                sign = c < 0.0f ? -1.0f : 1.0f;
            }
        }
        localNormal = V(bestAxis == 0 ? sign : 0.0f, bestAxis == 1 ? sign : 0.0f, bestAxis == 2 ? sign : 0.0f);
        penetration = best + s.radius;
    }
    if (normal)
        *normal = RotateVector(b.frame, localNormal);
    if (depth)
        *depth = penetration;
    return true;
}

// Separating axis test of two oriented boxes; the normal points from b to a.
bool BoxBox(const Placed& a, const Placed& b, ape::Vec3* normal, float* depth)
{
    ape::Vec3 axes[15];
    int count = 0;
    for (int i = 0; i < 3; ++i)
        axes[count++] = Axis(a.frame, i);
    for (int i = 0; i < 3; ++i)
        axes[count++] = Axis(b.frame, i);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            axes[count++] = Cross(Axis(a.frame, i), Axis(b.frame, j));

    ape::Vec3 between = VSub(a.frame.translation, b.frame.translation);
    float bestDepth = 1e30f;
    ape::Vec3 bestAxis = V(0.0f, 1.0f, 0.0f);
    for (int k = 0; k < count; ++k) {
        float lenSq = Dot(axes[k], axes[k]);
        if (lenSq < 1e-8f)
            continue;   // parallel edges
        ape::Vec3 axis = Scale(axes[k], 1.0f / std::sqrt(lenSq));
        float ra = 0.0f, rb = 0.0f;
        for (int i = 0; i < 3; ++i) {
            ra += Component(a.half, i) * std::fabs(Dot(Axis(a.frame, i), axis));
            rb += Component(b.half, i) * std::fabs(Dot(Axis(b.frame, i), axis));
        }
        float distance = Dot(between, axis);
        float overlap = ra + rb - std::fabs(distance);
        if (overlap < 0.0f)
            return false;
        if (overlap < bestDepth) {
            bestDepth = overlap;
            bestAxis = distance < 0.0f ? Scale(axis, -1.0f) : axis;
        }
    }
    if (normal)
        *normal = bestAxis;
    if (depth)
        *depth = bestDepth;
    return true;
}

// Capsule `c` against sphere, box or capsule `o`; the normal points from
// `o` to the capsule. The capsule is treated as the sphere at the point of
// its segment nearest to the other shape.
bool CapsuleOther(const Placed& c, const Placed& o, ape::Vec3* normal, float* depth)
{
    ape::Vec3 a, b;
    CapsuleSegment(c, a, b);
    if (o.kind == ShapeKind::Sphere)
        return SphereSphere(SphereAt(c, ClosestOnSegment(a, b, o.frame.translation)), o, normal, depth);
    if (o.kind == ShapeKind::Capsule) {
        ape::Vec3 oa, ob, nearC, nearO;
        CapsuleSegment(o, oa, ob);
        ClosestSegmentPoints(a, b, oa, ob, nearC, nearO);
        return SphereSphere(SphereAt(c, nearC), SphereAt(o, nearO), normal, depth);
    }
    // Box: the distance to a convex shape has a single minimum along the segment, found by halving from the
    // point nearest to the box's centre towards the end it falls to.
    const ape::Vec3 along = VSub(b, a);
    const auto slopeAt = [&](const ape::Vec3& point) {
        const ape::Vec3 local = InverseTransformPoint(o.frame, point);
        const ape::Vec3 outside = V(local.x - std::clamp(local.x, -o.half.x, o.half.x),
                                    local.y - std::clamp(local.y, -o.half.y, o.half.y),
                                    local.z - std::clamp(local.z, -o.half.z, o.half.z));
        return Dot(RotateVector(o.frame, outside), along);
    };
    ape::Vec3 onSegment = ClosestOnSegment(a, b, o.frame.translation);
    const float slope = slopeAt(onSegment);
    if (slope != 0.0f) {
        ape::Vec3 falling = onSegment, end = slope > 0.0f ? a : b;
        constexpr int kHalvings = 24;
        for (int i = 0; i < kHalvings; ++i) {
            const ape::Vec3 middle = i == 0 ? end : Scale(VAdd(falling, end), 0.5f);
            if (slopeAt(middle) * slope > 0.0f)
                falling = middle;
            else
                end = middle;
        }
        onSegment = end;
    }
    return SphereBox(SphereAt(c, onSegment), o, normal, depth);
}

// Ray against a sphere (start inside: no hit, as Havok).
bool RaySphere(const ape::Vec3& from, const ape::Vec3& to, const ape::Vec3& centre, float radius, float& fraction,
               ape::Vec3& normal)
{
    ape::Vec3 dir = VSub(to, from);
    ape::Vec3 rel = VSub(from, centre);
    float a = Dot(dir, dir);
    float b = Dot(rel, dir);
    float c = Dot(rel, rel) - radius * radius;
    if (a < 1e-12f || c < 0.0f)
        return false;
    float disc = b * b - a * c;
    if (disc < 0.0f)
        return false;
    float t = (-b - std::sqrt(disc)) / a;
    if (t < 0.0f || t > 1.0f)
        return false;
    fraction = t;
    ape::Vec3 n = VSub(VAdd(from, Scale(dir, t)), centre);
    float len = std::sqrt(Dot(n, n));
    normal = len > 1e-6f ? Scale(n, 1.0f / len) : V(0.0f, 1.0f, 0.0f);
    return true;
}

// Ray against a capsule: the side (a cylinder in the capsule's frame) and
// the two end spheres; the nearest hit wins.
bool RayCapsule(const ape::Vec3& from, const ape::Vec3& to, const Placed& c, float& fraction, ape::Vec3& normal)
{
    ape::Vec3 a, b;
    CapsuleSegment(c, a, b);
    const ape::Vec3 fromAxis = VSub(from, ClosestOnSegment(a, b, from));
    if (Dot(fromAxis, fromAxis) < c.radius * c.radius)
        return false;   // starts inside
    bool hit = false;
    float best = 2.0f;
    ape::Vec3 bestNormal = V(0.0f, 1.0f, 0.0f);
    float t;
    ape::Vec3 n;
    if (RaySphere(from, to, a, c.radius, t, n) && t < best) {
        best = t;
        bestNormal = n;
        hit = true;
    }
    if (RaySphere(from, to, b, c.radius, t, n) && t < best) {
        best = t;
        bestNormal = n;
        hit = true;
    }
    // Side: in the capsule frame the cylinder is x^2 + z^2 = r^2, |y| <= h.
    ape::Vec3 o = InverseTransformPoint(c.frame, from);
    ape::Vec3 d = InverseRotateVector(c.frame, VSub(to, from));
    float qa = d.x * d.x + d.z * d.z;
    if (qa > 1e-12f) {
        float qb = o.x * d.x + o.z * d.z;
        float qc = o.x * o.x + o.z * o.z - c.radius * c.radius;
        float disc = qb * qb - qa * qc;
        if (disc >= 0.0f) {
            t = (-qb - std::sqrt(disc)) / qa;
            float y = o.y + d.y * t;
            if (t >= 0.0f && t <= 1.0f && std::fabs(y) <= c.half.y && t < best) {
                best = t;
                ape::Vec3 local = V(o.x + d.x * t, 0.0f, o.z + d.z * t);
                bestNormal = RotateVector(c.frame, Scale(local, 1.0f / c.radius));
                hit = true;
            }
        }
    }
    if (hit) {
        fraction = best;
        normal = bestNormal;
    }
    return hit;
}

// -- cylinders and convex hulls ---------------------------------------------------
// Neither has a closed-form test against every other kind here, so they go
// through a separating axis test over support points: the candidate axes are
// the face normals / main axes of both shapes, the line between their
// centres, the radial direction of round sides and the crosses of edge
// directions. It is exact for polyhedra and close for round shapes.

bool IsConvexKind(ShapeKind kind) { return kind == ShapeKind::Cylinder || kind == ShapeKind::ConvexHull; }

// A convex solid in world space: a placed shape or a triangle.
struct Solid {
    const Placed* placed = nullptr;
    ape::Vec3 corners[3]{};   // triangle when `placed` is null
    float thickness = 0.0f;   // of the triangle, to every side

    ape::Vec3 Centre() const
    {
        if (placed)
            return placed->frame.translation;
        return Scale(VAdd(VAdd(corners[0], corners[1]), corners[2]), 1.0f / 3.0f);
    }
};

// Farthest point of the solid along `dir` (any length).
ape::Vec3 Support(const Solid& s, const ape::Vec3& dir)
{
    if (!s.placed) {
        int best = 0;
        for (int i = 1; i < 3; ++i)
            if (Dot(s.corners[i], dir) > Dot(s.corners[best], dir))
                best = i;
        const float size = std::sqrt(Dot(dir, dir));
        return s.thickness > 0.0f && size > 1e-8f ? VAdd(s.corners[best], Scale(dir, s.thickness / size))
                                                  : s.corners[best];
    }
    const Placed& p = *s.placed;
    const ape::Vec3 local = InverseRotateVector(p.frame, dir);
    ape::Vec3 out = V(0.0f, 0.0f, 0.0f);
    switch (p.kind) {
    case ShapeKind::Box:
        out = V(local.x >= 0.0f ? p.half.x : -p.half.x, local.y >= 0.0f ? p.half.y : -p.half.y,
                local.z >= 0.0f ? p.half.z : -p.half.z);
        break;
    case ShapeKind::Capsule:
    case ShapeKind::Sphere: {
        if (p.kind == ShapeKind::Capsule)
            out.y = local.y >= 0.0f ? p.half.y : -p.half.y;
        const float len = std::sqrt(Dot(local, local));
        if (len > 1e-8f)
            out = VAdd(out, Scale(local, p.radius / len));
        break;
    }
    case ShapeKind::Cylinder: {
        out.y = local.y >= 0.0f ? p.half.y : -p.half.y;
        const float len = std::sqrt(local.x * local.x + local.z * local.z);
        if (len > 1e-8f) {
            out.x = local.x * p.radius / len;
            out.z = local.z * p.radius / len;
        }
        break;
    }
    case ShapeKind::ConvexHull:
        if (p.hull && !p.hull->vertices.empty()) {
            out = p.hull->vertices.front();
            for (const ape::Vec3& v : p.hull->vertices)
                if (Dot(v, local) > Dot(out, local))
                    out = v;
            const float len = std::sqrt(Dot(local, local));
            if (p.radius > 0.0f && len > 1e-8f)
                out = VAdd(out, Scale(local, p.radius / len));
        }
        break;
    default:
        break;
    }
    return TransformPoint(p.frame, out);
}

// Unit `v` added to `axes` unless it is (nearly) zero or already there.
void AddAxis(std::vector<ape::Vec3>& axes, const ape::Vec3& v)
{
    const float lenSq = Dot(v, v);
    if (lenSq < 1e-10f)
        return;
    const ape::Vec3 axis = Scale(v, 1.0f / std::sqrt(lenSq));
    for (const ape::Vec3& known : axes)
        if (std::fabs(Dot(known, axis)) > 0.9999f)
            return;
    axes.push_back(axis);
}

// Face normals and edge directions of a solid (world space); `towards` is
// the other solid's centre, for the radial side of round shapes.
void SolidFeatures(const Solid& s, const ape::Vec3& towards, std::vector<ape::Vec3>& normals,
                   std::vector<ape::Vec3>& edges)
{
    if (!s.placed) {
        AddAxis(normals, Cross(VSub(s.corners[1], s.corners[0]), VSub(s.corners[2], s.corners[0])));
        for (int i = 0; i < 3; ++i)
            AddAxis(edges, VSub(s.corners[(i + 1) % 3], s.corners[i]));
        return;
    }
    const Placed& p = *s.placed;
    switch (p.kind) {
    case ShapeKind::Box:
        for (int i = 0; i < 3; ++i) {
            AddAxis(normals, Axis(p.frame, i));
            AddAxis(edges, Axis(p.frame, i));
        }
        break;
    case ShapeKind::Capsule:
    case ShapeKind::Cylinder: {
        AddAxis(normals, p.frame.yAxis);
        AddAxis(edges, p.frame.yAxis);
        const ape::Vec3 rel = VSub(towards, p.frame.translation);
        AddAxis(normals, VSub(rel, Scale(p.frame.yAxis, Dot(rel, p.frame.yAxis))));
        break;
    }
    case ShapeKind::ConvexHull:
        if (p.hull) {
            for (const ape::Vec4& plane : p.hull->planes)
                AddAxis(normals, RotateVector(p.frame, V(plane.x, plane.y, plane.z)));
            const std::vector<uint32_t>& tris = p.hull->triangles;
            for (size_t i = 0; i + 2 < tris.size() && edges.size() < 48; i += 3)
                for (int k = 0; k < 3; ++k)
                    AddAxis(edges, RotateVector(p.frame, VSub(p.hull->vertices[tris[i + (k + 1) % 3]],
                                                              p.hull->vertices[tris[i + k]])));
        }
        break;
    default:
        break;
    }
}

// Separating axis test of two solids; the normal points from b to a.
bool SolidsOverlap(const Solid& a, const Solid& b, ape::Vec3& normal, float& depth)
{
    const ape::Vec3 ca = a.Centre(), cb = b.Centre();
    std::vector<ape::Vec3> axes, edgesA, edgesB;
    AddAxis(axes, VSub(ca, cb));
    SolidFeatures(a, cb, axes, edgesA);
    SolidFeatures(b, ca, axes, edgesB);
    for (const ape::Vec3& ea : edgesA)
        for (const ape::Vec3& eb : edgesB)
            AddAxis(axes, Cross(ea, eb));
    if (axes.empty())
        axes.push_back(V(0.0f, 1.0f, 0.0f));

    float bestDepth = 3.4e38f;
    ape::Vec3 bestAxis = axes.front();
    for (const ape::Vec3& axis : axes) {
        const float hiA = Dot(Support(a, axis), axis), loA = Dot(Support(a, Scale(axis, -1.0f)), axis);
        const float hiB = Dot(Support(b, axis), axis), loB = Dot(Support(b, Scale(axis, -1.0f)), axis);
        const float pushUp = hiB - loA;     // move a along +axis
        const float pushDown = hiA - loB;   // move a along -axis
        if (pushUp <= 0.0f || pushDown <= 0.0f)
            return false;
        if (pushUp < bestDepth) {
            bestDepth = pushUp;
            bestAxis = axis;
        }
        if (pushDown < bestDepth) {
            bestDepth = pushDown;
            bestAxis = Scale(axis, -1.0f);
        }
    }
    normal = bestAxis;
    depth = bestDepth;
    return true;
}

// Point of a placed cylinder nearest to `point` (the point itself inside).
ape::Vec3 ClosestOnCylinder(const Placed& c, const ape::Vec3& point)
{
    ape::Vec3 local = InverseTransformPoint(c.frame, point);
    const float radial = std::sqrt(local.x * local.x + local.z * local.z);
    if (radial > c.radius) {
        local.x *= c.radius / radial;
        local.z *= c.radius / radial;
    }
    local.y = std::clamp(local.y, -c.half.y, c.half.y);
    return TransformPoint(c.frame, local);
}

ape::Vec3 ClosestOnTriangleFwd(const ape::Vec3& p, const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& c);

// Point of a placed hull nearest to `point` (the point itself inside).
ape::Vec3 ClosestOnHull(const Placed& h, const ape::Vec3& point)
{
    if (!h.hull || h.hull->triangles.empty())
        return h.frame.translation;
    const ape::Vec3 local = InverseTransformPoint(h.frame, point);
    bool inside = true;
    for (const ape::Vec4& plane : h.hull->planes)
        if (plane.x * local.x + plane.y * local.y + plane.z * local.z + plane.w > 0.0f) {
            inside = false;
            break;
        }
    if (inside)
        return point;
    const std::vector<ape::Vec3>& v = h.hull->vertices;
    const std::vector<uint32_t>& tris = h.hull->triangles;
    float best = 3.4e38f;
    ape::Vec3 closest = local;
    for (size_t i = 0; i + 2 < tris.size(); i += 3) {
        const ape::Vec3 q = ClosestOnTriangleFwd(local, v[tris[i]], v[tris[i + 1]], v[tris[i + 2]]);
        const ape::Vec3 d = VSub(q, local);
        if (Dot(d, d) < best) {
            best = Dot(d, d);
            closest = q;
        }
    }
    if (h.radius > 0.0f) {   // on its rounding
        if (best <= h.radius * h.radius)
            return point;
        closest = VAdd(closest, Scale(VSub(local, closest), h.radius / std::sqrt(best)));
    }
    return TransformPoint(h.frame, closest);
}

ape::Vec3 ClosestOnConvex(const Placed& p, const ape::Vec3& point)
{
    return p.kind == ShapeKind::Cylinder ? ClosestOnCylinder(p, point) : ClosestOnHull(p, point);
}

// A sphere against a cylinder or hull, exact while the centre is outside;
// the normal points from the convex shape to the sphere.
bool SphereConvex(const Placed& sphere, const Placed& convex, ape::Vec3& normal, float& depth)
{
    const ape::Vec3 centre = sphere.frame.translation;
    const ape::Vec3 closest = ClosestOnConvex(convex, centre);
    const ape::Vec3 d = VSub(centre, closest);
    const float distSq = Dot(d, d);
    if (distSq > 1e-12f) {
        if (distSq > sphere.radius * sphere.radius)
            return false;
        const float dist = std::sqrt(distSq);
        normal = Scale(d, 1.0f / dist);
        depth = sphere.radius - dist;
        return true;
    }
    return SolidsOverlap(Solid{ &sphere }, Solid{ &convex }, normal, depth);
}

// Any placed primitive against a cylinder or hull (one of the two is one);
// the normal points from b to a.
bool ConvexPair(const Placed& a, const Placed& b, ape::Vec3* normal, float* depth)
{
    ape::Vec3 n;
    float d;
    bool hit;
    if (a.kind == ShapeKind::Sphere && IsConvexKind(b.kind)) {
        hit = SphereConvex(a, b, n, d);
    } else if (b.kind == ShapeKind::Sphere && IsConvexKind(a.kind)) {
        hit = SphereConvex(b, a, n, d);
        n = Scale(n, -1.0f);
    } else {
        hit = SolidsOverlap(Solid{ &a }, Solid{ &b }, n, d);
    }
    if (hit) {
        if (normal)
            *normal = n;
        if (depth)
            *depth = d;
    }
    return hit;
}

// Ray against a placed cylinder: the round side and the two caps (start
// inside: no hit).
bool RayCylinder(const ape::Vec3& from, const ape::Vec3& to, const Placed& c, float& fraction, ape::Vec3& normal)
{
    const ape::Vec3 o = InverseTransformPoint(c.frame, from);
    const ape::Vec3 d = InverseRotateVector(c.frame, VSub(to, from));
    if (o.x * o.x + o.z * o.z <= c.radius * c.radius && std::fabs(o.y) <= c.half.y)
        return false;
    bool hit = false;
    float best = 2.0f;
    ape::Vec3 bestNormal = V(0.0f, 1.0f, 0.0f);
    const float qa = d.x * d.x + d.z * d.z;
    if (qa > 1e-12f) {
        const float qb = o.x * d.x + o.z * d.z;
        const float qc = o.x * o.x + o.z * o.z - c.radius * c.radius;
        const float disc = qb * qb - qa * qc;
        if (disc >= 0.0f) {
            const float t = (-qb - std::sqrt(disc)) / qa;
            if (t >= 0.0f && t <= 1.0f && std::fabs(o.y + d.y * t) <= c.half.y) {
                best = t;
                bestNormal = Scale(V(o.x + d.x * t, 0.0f, o.z + d.z * t), 1.0f / c.radius);
                hit = true;
            }
        }
    }
    if (std::fabs(d.y) > 1e-12f) {
        for (float side : { -1.0f, 1.0f }) {
            const float t = (side * c.half.y - o.y) / d.y;
            if (t < 0.0f || t > 1.0f || t >= best || (o.y - side * c.half.y) * side < 0.0f)
                continue;
            const float x = o.x + d.x * t, z = o.z + d.z * t;
            if (x * x + z * z > c.radius * c.radius)
                continue;
            best = t;
            bestNormal = V(0.0f, side, 0.0f);
            hit = true;
        }
    }
    if (!hit)
        return false;
    fraction = best;
    normal = RotateVector(c.frame, bestNormal);
    return true;
}

// Ray against a placed hull, clipped by its face planes (start inside: no hit).
bool RayHull(const ape::Vec3& from, const ape::Vec3& to, const Placed& h, float& fraction, ape::Vec3& normal)
{
    if (!h.hull || h.hull->planes.empty())
        return false;
    const ape::Vec3 o = InverseTransformPoint(h.frame, from);
    const ape::Vec3 d = InverseRotateVector(h.frame, VSub(to, from));
    if (h.radius > 0.0f) {
        std::vector<hk::Vector4> points;
        points.reserve(h.hull->vertices.size());
        for (const ape::Vec3& v : h.hull->vertices)
            points.push_back({ v.x, v.y, v.z, 0.0f });
        hk::ShapeRayCastOutput output;
        if (!hk::gsk::castRayAtPoints(points.data(), int(points.size()), h.radius, { o.x, o.y, o.z, 0.0f },
                                      { o.x + d.x, o.y + d.y, o.z + d.z, 0.0f }, output))
            return false;
        fraction = output.hitFraction;
        normal = RotateVector(h.frame, V(output.normal.x, output.normal.y, output.normal.z));
        return true;
    }
    float enter = 0.0f, leave = 1.0f;
    int enterPlane = -1;
    for (size_t i = 0; i < h.hull->planes.size(); ++i) {
        const ape::Vec4& plane = h.hull->planes[i];
        const float dist = plane.x * o.x + plane.y * o.y + plane.z * o.z + plane.w;
        const float rate = plane.x * d.x + plane.y * d.y + plane.z * d.z;
        if (std::fabs(rate) < 1e-12f) {
            if (dist > 0.0f)
                return false;
            continue;
        }
        const float t = -dist / rate;
        if (rate < 0.0f) {
            if (t > enter) {
                enter = t;
                enterPlane = int(i);
            }
        } else {
            leave = std::min(leave, t);
        }
        if (enter > leave)
            return false;
    }
    if (enterPlane < 0)
        return false;
    const ape::Vec4& plane = h.hull->planes[size_t(enterPlane)];
    fraction = enter;
    normal = RotateVector(h.frame, V(plane.x, plane.y, plane.z));
    return true;
}

} // namespace

ape::Matrix34 IdentityFrame()
{
    return { V(1.0f, 0.0f, 0.0f), V(0.0f, 1.0f, 0.0f), V(0.0f, 0.0f, 1.0f), V(0.0f, 0.0f, 0.0f) };
}

ape::Vec3 RotateVector(const ape::Matrix34& m, const ape::Vec3& v)
{
    return VAdd(VAdd(Scale(m.xAxis, v.x), Scale(m.yAxis, v.y)), Scale(m.zAxis, v.z));
}

ape::Vec3 TransformPoint(const ape::Matrix34& m, const ape::Vec3& p)
{
    return VAdd(RotateVector(m, p), m.translation);
}

ape::Vec3 InverseRotateVector(const ape::Matrix34& m, const ape::Vec3& v)
{
    return V(Dot(v, m.xAxis), Dot(v, m.yAxis), Dot(v, m.zAxis));
}

ape::Vec3 InverseTransformPoint(const ape::Matrix34& m, const ape::Vec3& p)
{
    return InverseRotateVector(m, VSub(p, m.translation));
}

ape::Matrix34 Concatenate(const ape::Matrix34& a, const ape::Matrix34& b)
{
    ape::Matrix34 out;
    out.xAxis = RotateVector(b, a.xAxis);
    out.yAxis = RotateVector(b, a.yAxis);
    out.zAxis = RotateVector(b, a.zAxis);
    out.translation = TransformPoint(b, a.translation);
    return out;
}

// -- triangle meshes ---------------------------------------------------------------

void TriangleMesh::Finish()
{
    radius = 0.0f;
    m_nodes.clear();
    m_order.clear();
    welding.clear();
    if (vertices.empty()) {
        bounds = {};
        return;
    }
    bounds.min = bounds.max = vertices.front();
    for (const ape::Vec3& v : vertices) {
        bounds.min = V(std::min(bounds.min.x, v.x), std::min(bounds.min.y, v.y), std::min(bounds.min.z, v.z));
        bounds.max = V(std::max(bounds.max.x, v.x), std::max(bounds.max.y, v.y), std::max(bounds.max.z, v.z));
        radius = std::max(radius, std::sqrt(Dot(v, v)));
    }
    BuildTree();
    BuildWelding();
}

// Halves the triangles at the middle of the longest side of their centres' box.
void TriangleMesh::BuildTree()
{
    constexpr uint32_t kLeafSize = 4;
    const size_t count = triangles.size();
    if (count == 0)
        return;
    std::vector<ape::Aabb> boxes(count);
    m_order.resize(count);
    for (size_t i = 0; i < count; ++i) {
        ape::Vec3 a, b, c;
        Corners(i, a, b, c);
        boxes[i] = { V(std::min({ a.x, b.x, c.x }), std::min({ a.y, b.y, c.y }), std::min({ a.z, b.z, c.z })),
                     V(std::max({ a.x, b.x, c.x }), std::max({ a.y, b.y, c.y }), std::max({ a.z, b.z, c.z })) };
        m_order[i] = uint32_t(i);
    }
    const auto grow = [](ape::Aabb& box, const ape::Aabb& by) {
        box.min = V(std::min(box.min.x, by.min.x), std::min(box.min.y, by.min.y), std::min(box.min.z, by.min.z));
        box.max = V(std::max(box.max.x, by.max.x), std::max(box.max.y, by.max.y), std::max(box.max.z, by.max.z));
    };
    const auto centreOf = [&boxes](uint32_t triangle, int axis) {   // (twice)
        return Component(boxes[triangle].min, axis) + Component(boxes[triangle].max, axis);
    };
    // The middle one splits every range, so the tree is never deeper than the count has bits.
    const std::function<void(uint32_t, uint32_t)> build = [&](uint32_t first, uint32_t last) {
        const size_t index = m_nodes.size();
        m_nodes.emplace_back();
        ape::Aabb box = boxes[m_order[first]];
        for (uint32_t i = first + 1; i < last; ++i)
            grow(box, boxes[m_order[i]]);
        m_nodes[index].box = box;
        if (last - first <= kLeafSize) {
            m_nodes[index].first = first;
            m_nodes[index].count = last - first;
            return;
        }
        const ape::Vec3 size = VSub(box.max, box.min);
        const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
        const uint32_t middle = first + (last - first) / 2;
        std::nth_element(m_order.begin() + first, m_order.begin() + middle, m_order.begin() + last,
                         [&](uint32_t a, uint32_t b) { return centreOf(a, axis) < centreOf(b, axis); });
        build(first, middle);
        m_nodes[index].first = uint32_t(m_nodes.size());
        build(middle, last);
    };
    build(0, uint32_t(count));
}

// Triangles are neighbours over an edge when its ends are in the same places, whatever their vertex numbers.
// The console reads the codes from the mesh. An edge of three or more triangles gets none.
void TriangleMesh::BuildWelding()
{
    const size_t count = triangles.size();
    welding.assign(count, 0);

    // One number for all vertices in the same place.
    std::vector<uint32_t> byPlace(vertices.size()), place(vertices.size());
    for (size_t i = 0; i < vertices.size(); ++i)
        byPlace[i] = uint32_t(i);
    const auto isBefore = [this](uint32_t a, uint32_t b) {
        const ape::Vec3 &p = vertices[a], &q = vertices[b];
        return p.x != q.x ? p.x < q.x : p.y != q.y ? p.y < q.y : p.z < q.z;
    };
    std::sort(byPlace.begin(), byPlace.end(), isBefore);
    for (size_t i = 0; i < byPlace.size(); ++i)
        place[byPlace[i]] = i > 0 && !isBefore(byPlace[i - 1], byPlace[i]) ? place[byPlace[i - 1]] : byPlace[i];

    struct Side {
        uint32_t low, high;   // the places it joins
        uint32_t triangle;
        int edge;
        bool isReversed;      // the triangle runs along it from high to low
    };
    std::vector<Side> sides;
    sides.reserve(count * 3);
    for (size_t i = 0; i < count; ++i)
        for (int e = 0; e < 3; ++e) {
            const uint32_t from = place[triangles[i].v[e]], to = place[triangles[i].v[(e + 1) % 3]];
            sides.push_back({ std::min(from, to), std::max(from, to), uint32_t(i), e, from > to });
        }
    std::sort(sides.begin(), sides.end(), [](const Side& a, const Side& b) {
        return a.low != b.low ? a.low < b.low : a.high != b.high ? a.high < b.high : a.triangle < b.triangle;
    });

    const auto normalOf = [this](uint32_t triangle) {
        ape::Vec3 a, b, c;
        Corners(triangle, a, b, c);
        return Cross(VSub(b, a), VSub(c, a));
    };
    const auto setCode = [this](const Side& side, int code) {
        welding[side.triangle] = uint16_t(welding[side.triangle] | (code << (5 * side.edge)));
    };
    for (size_t first = 0, last; first < sides.size(); first = last) {
        for (last = first + 1; last < sides.size() && sides[last].low == sides[first].low
                               && sides[last].high == sides[first].high; ++last) {
        }
        if (last - first != 2) {
            for (size_t i = first; i < last; ++i)
                setCode(sides[i], hk::WeldingUtility::kNoWeldingCode);
            continue;
        }
        for (int i = 0; i < 2; ++i) {
            const Side &own = sides[first + size_t(i)], &other = sides[first + size_t(1 - i)];
            const ape::Vec3 normal = normalOf(own.triangle);
            ape::Vec3 neighbour = normalOf(other.triangle);
            if (own.isReversed == other.isReversed)   // wound the other way round
                neighbour = Scale(neighbour, -1.0f);
            const Triangle& t = triangles[own.triangle];
            const ape::Vec3 along = VSub(vertices[t.v[(own.edge + 1) % 3]], vertices[t.v[own.edge]]);
            const ape::Vec3 outward = Cross(along, normal);
            const float across = std::sqrt(Dot(outward, outward)), up = std::sqrt(Dot(normal, normal));
            const bool isFlat = across <= 0.0f || up <= 0.0f || Dot(neighbour, neighbour) <= 0.0f;
            const float angle = isFlat ? 0.0f
                                       : std::atan2(Dot(neighbour, outward) / across, Dot(neighbour, normal) / up);
            setCode(own, hk::WeldingUtility::codeOf(angle));
        }
    }
}

bool TriangleMesh::SegmentMeets(const ape::Aabb& box, const ape::Vec3& from, const ape::Vec3& to, float end)
{
    constexpr float kMargin = 1e-4f;
    float enter = 0.0f, leave = end;
    for (int axis = 0; axis < 3; ++axis) {
        const float start = Component(from, axis), way = Component(to, axis) - start;
        const float low = Component(box.min, axis) - kMargin, high = Component(box.max, axis) + kMargin;
        if (std::fabs(way) < 1e-12f) {
            if (start < low || start > high)
                return false;
            continue;
        }
        const float a = (low - start) / way, b = (high - start) / way;
        enter = std::max(enter, std::min(a, b));
        leave = std::min(leave, std::max(a, b));
        if (enter > leave)
            return false;
    }
    return true;
}

float TriangleMesh::DistanceSquared(const ape::Aabb& box, const ape::Vec3& point)
{
    const auto beyond = [](float p, float low, float high) { return std::max({ low - p, 0.0f, p - high }); };
    const float x = beyond(point.x, box.min.x, box.max.x), y = beyond(point.y, box.min.y, box.max.y),
                z = beyond(point.z, box.min.z, box.max.z);
    return x * x + y * y + z * z;
}

void TriangleMesh::Corners(size_t index, ape::Vec3& a, ape::Vec3& b, ape::Vec3& c) const
{
    const Triangle& t = triangles[index];
    a = vertices[t.v[0]];
    b = vertices[t.v[1]];
    c = vertices[t.v[2]];
}

int TriangleMesh::FindKey(uint32_t key) const
{
    for (size_t i = 0; i < triangles.size(); ++i)
        if (triangles[i].key == key)
            return int(i);
    return -1;
}

namespace {

// The mesh's frame in world space (owner frame and shape offset).
ape::Matrix34 MeshFrame(const Shape& shape, const ape::Matrix34& owner)
{
    return shape.hasOffset ? Concatenate(shape.offset, owner) : owner;
}

ape::Aabb TransformBounds(const ape::Aabb& box, const ape::Matrix34& frame)
{
    const ape::Vec3 centre = TransformPoint(frame, Scale(VAdd(box.min, box.max), 0.5f));
    const ape::Vec3 half = Scale(VSub(box.max, box.min), 0.5f);
    ape::Vec3 extent = V(0.0f, 0.0f, 0.0f);
    for (int i = 0; i < 3; ++i) {
        const ape::Vec3& axis = Axis(frame, i);
        const float h = Component(half, i);
        extent = VAdd(extent, V(std::fabs(axis.x) * h, std::fabs(axis.y) * h, std::fabs(axis.z) * h));
    }
    return { VSub(centre, extent), VAdd(centre, extent) };
}

// World box into the mesh's local space (conservative).
ape::Aabb InverseTransformBounds(const ape::Aabb& box, const ape::Matrix34& frame)
{
    ape::Matrix34 inverse;
    inverse.xAxis = V(frame.xAxis.x, frame.yAxis.x, frame.zAxis.x);
    inverse.yAxis = V(frame.xAxis.y, frame.yAxis.y, frame.zAxis.y);
    inverse.zAxis = V(frame.xAxis.z, frame.yAxis.z, frame.zAxis.z);
    inverse.translation = V(0.0f, 0.0f, 0.0f);
    inverse.translation = Scale(RotateVector(inverse, frame.translation), -1.0f);
    return TransformBounds(box, inverse);
}

ape::Aabb Grown(const ape::Aabb& box, float by)
{
    return { V(box.min.x - by, box.min.y - by, box.min.z - by), V(box.max.x + by, box.max.y + by, box.max.z + by) };
}

bool BoxesTouch(const ape::Aabb& a, const ape::Aabb& b)
{
    return a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.y <= b.max.y && a.max.y >= b.min.y &&
           a.min.z <= b.max.z && a.max.z >= b.min.z;
}

ape::Aabb TriangleBounds(const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& c)
{
    return { V(std::min({ a.x, b.x, c.x }), std::min({ a.y, b.y, c.y }), std::min({ a.z, b.z, c.z })),
             V(std::max({ a.x, b.x, c.x }), std::max({ a.y, b.y, c.y }), std::max({ a.z, b.z, c.z })) };
}

// Closest point of triangle abc to p (Ericson, Real-Time Collision Detection 5.1.5).
ape::Vec3 ClosestOnTriangle(const ape::Vec3& p, const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& c)
{
    const ape::Vec3 ab = VSub(b, a), ac = VSub(c, a), ap = VSub(p, a);
    const float d1 = Dot(ab, ap), d2 = Dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f)
        return a;
    const ape::Vec3 bp = VSub(p, b);
    const float d3 = Dot(ab, bp), d4 = Dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3)
        return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f)
        return VAdd(a, Scale(ab, d1 / (d1 - d3)));
    const ape::Vec3 cp = VSub(p, c);
    const float d5 = Dot(ab, cp), d6 = Dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6)
        return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f)
        return VAdd(a, Scale(ac, d2 / (d2 - d6)));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
        return VAdd(b, Scale(VSub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
    const float denom = 1.0f / (va + vb + vc);
    return VAdd(a, VAdd(Scale(ab, vb * denom), Scale(ac, vc * denom)));
}

ape::Vec3 ClosestOnTriangleFwd(const ape::Vec3& p, const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& c)
{
    return ClosestOnTriangle(p, a, b, c);
}

ape::Vec3 Normalized(const ape::Vec3& v, const ape::Vec3& fallback)
{
    const float len = std::sqrt(Dot(v, v));
    return len > 1e-8f ? Scale(v, 1.0f / len) : fallback;
}

// Segment [from, to] against triangle abc, both sides (Moller-Trumbore).
bool SegmentTriangle(const ape::Vec3& from, const ape::Vec3& to, const ape::Vec3& a, const ape::Vec3& b,
                     const ape::Vec3& c, float& fraction)
{
    const ape::Vec3 dir = VSub(to, from), e1 = VSub(b, a), e2 = VSub(c, a);
    const ape::Vec3 p = Cross(dir, e2);
    const float det = Dot(e1, p);
    if (std::fabs(det) < 1e-12f)
        return false;
    const float inv = 1.0f / det;
    const ape::Vec3 s = VSub(from, a);
    const float u = Dot(s, p) * inv;
    if (u < 0.0f || u > 1.0f)
        return false;
    const ape::Vec3 q = Cross(s, e1);
    const float v = Dot(dir, q) * inv;
    if (v < 0.0f || u + v > 1.0f)
        return false;
    const float t = Dot(e2, q) * inv;
    if (t < 0.0f || t > 1.0f)
        return false;
    fraction = t;
    return true;
}

// A primitive against one world-space triangle; the normal points from the
// triangle to the primitive.
bool PrimitiveTriangle(const Placed& p, const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& c, float thickness,
                       ape::Vec3& normal, float& depth)
{
    const ape::Vec3 faceNormal = Normalized(Cross(VSub(b, a), VSub(c, a)), V(0.0f, 1.0f, 0.0f));
    if (IsConvexKind(p.kind)) {
        Solid triangle;
        triangle.corners[0] = a;
        triangle.corners[1] = b;
        triangle.corners[2] = c;
        triangle.thickness = thickness;
        return SolidsOverlap(Solid{ &p }, triangle, normal, depth);
    }
    if (p.kind == ShapeKind::Sphere || p.kind == ShapeKind::Capsule) {
        const float radius = p.radius + thickness;
        ape::Vec3 centre = p.frame.translation;
        if (p.kind == ShapeKind::Capsule) {
            ape::Vec3 s0, s1;
            CapsuleSegment(p, s0, s1);
            float t;
            if (SegmentTriangle(s0, s1, a, b, c, t)) {
                // The axis pierces the triangle: push out along the face
                // normal by the deeper end.
                const float d0 = Dot(VSub(s0, a), faceNormal), d1 = Dot(VSub(s1, a), faceNormal);
                const bool up = std::fabs(d0) > std::fabs(d1) ? d0 > 0.0f : d1 > 0.0f;
                normal = up ? faceNormal : Scale(faceNormal, -1.0f);
                depth = radius + std::min(std::fabs(d0), std::fabs(d1));
                return true;
            }
            // Nearest axis point: the end points against the face and the
            // axis against the three edges.
            float best = 3.4e38f;
            auto consider = [&](const ape::Vec3& onAxis, const ape::Vec3& onTriangle) {
                const ape::Vec3 d = VSub(onAxis, onTriangle);
                const float distSq = Dot(d, d);
                if (distSq < best) {
                    best = distSq;
                    centre = onAxis;
                }
            };
            consider(s0, ClosestOnTriangle(s0, a, b, c));
            consider(s1, ClosestOnTriangle(s1, a, b, c));
            const ape::Vec3 corners[3] = { a, b, c };
            for (int i = 0; i < 3; ++i) {
                ape::Vec3 onAxis, onEdge;
                ClosestSegmentPoints(s0, s1, corners[i], corners[(i + 1) % 3], onAxis, onEdge);
                consider(onAxis, onEdge);
            }
        }
        const ape::Vec3 closest = ClosestOnTriangle(centre, a, b, c);
        const ape::Vec3 d = VSub(centre, closest);
        const float distSq = Dot(d, d);
        if (distSq > radius * radius)
            return false;
        const float dist = std::sqrt(distSq);
        normal = dist > 1e-6f ? Scale(d, 1.0f / dist)
                              : (Dot(VSub(centre, a), faceNormal) >= 0.0f ? faceNormal : Scale(faceNormal, -1.0f));
        depth = radius - dist;
        return true;
    }

    // Box: separating axes (face normal, three box axes, nine edge crosses);
    // the axis of least overlap gives the push.
    const ape::Vec3 corners[3] = { a, b, c };
    const ape::Vec3 edges[3] = { VSub(b, a), VSub(c, b), VSub(a, c) };
    ape::Vec3 axes[13];
    int count = 0;
    axes[count++] = faceNormal;
    for (int i = 0; i < 3; ++i)
        axes[count++] = Axis(p.frame, i);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            const ape::Vec3 axis = Cross(Axis(p.frame, i), edges[j]);
            const float len = std::sqrt(Dot(axis, axis));
            if (len > 1e-6f)
                axes[count++] = Scale(axis, 1.0f / len);
        }
    float bestDepth = 3.4e38f;
    ape::Vec3 bestAxis = faceNormal;
    const ape::Vec3& centre = p.frame.translation;
    for (int k = 0; k < count; ++k) {
        const ape::Vec3& axis = axes[k];
        const float boxCentre = Dot(centre, axis);
        const float boxRadius = std::fabs(Dot(p.frame.xAxis, axis)) * p.half.x +
                                std::fabs(Dot(p.frame.yAxis, axis)) * p.half.y +
                                std::fabs(Dot(p.frame.zAxis, axis)) * p.half.z + thickness;
        float lo = Dot(corners[0], axis), hi = lo;
        for (int i = 1; i < 3; ++i) {
            const float d = Dot(corners[i], axis);
            lo = std::min(lo, d);
            hi = std::max(hi, d);
        }
        const float pushUp = hi - (boxCentre - boxRadius);     // move the box along +axis
        const float pushDown = (boxCentre + boxRadius) - lo;   // move the box along -axis
        if (pushUp <= 0.0f || pushDown <= 0.0f)
            return false;
        if (pushUp < bestDepth) {
            bestDepth = pushUp;
            bestAxis = axis;
        }
        if (pushDown < bestDepth) {
            bestDepth = pushDown;
            bestAxis = Scale(axis, -1.0f);
        }
    }
    normal = bestAxis;
    depth = bestDepth;
    return true;
}

// A primitive against every triangle of a mesh; reports the deepest contact
// (normal from the mesh to the primitive).
bool PrimitiveMesh(const Shape& primitive, const ape::Matrix34& primitiveFrame, const Shape& meshShape,
                   const ape::Matrix34& meshOwner, ape::Vec3* normal, float* depth)
{
    const TriangleMesh* mesh = meshShape.mesh.get();
    if (!mesh || primitive.kind == ShapeKind::None)
        return false;
    const ape::Matrix34 frame = MeshFrame(meshShape, meshOwner);
    const Placed p = Place(primitive, primitiveFrame);
    const float thickness = meshShape.radius;
    const ape::Aabb local = Grown(InverseTransformBounds(primitive.WorldBounds(primitiveFrame), frame), thickness);
    if (!BoxesTouch(local, mesh->bounds))
        return false;
    bool hit = false;
    float bestDepth = -1.0f;
    ape::Vec3 bestNormal = V(0.0f, 1.0f, 0.0f);
    const bool anyWillDo = !normal && !depth;
    mesh->ForEachNear(local, [&](size_t i) {
        ape::Vec3 a, b, c;
        mesh->Corners(i, a, b, c);
        if (!BoxesTouch(local, TriangleBounds(a, b, c)))
            return true;
        ape::Vec3 n;
        float d;
        if (!PrimitiveTriangle(p, TransformPoint(frame, a), TransformPoint(frame, b), TransformPoint(frame, c),
                               thickness, n, d))
            return true;
        if (d > bestDepth) {
            bestDepth = d;
            bestNormal = n;
            hit = true;
        }
        return !anyWillDo;
    });
    if (hit) {
        if (normal)
            *normal = bestNormal;
        if (depth)
            *depth = bestDepth;
    }
    return hit;
}

bool RayMesh(const ape::Vec3& from, const ape::Vec3& to, const Shape& shape, const ape::Matrix34& owner,
             float& fraction, ape::Vec3& normal)
{
    const TriangleMesh* mesh = shape.mesh.get();
    if (!mesh)
        return false;
    const ape::Matrix34 frame = MeshFrame(shape, owner);
    const ape::Vec3 localFrom = InverseTransformPoint(frame, from), localTo = InverseTransformPoint(frame, to);
    const ape::Aabb rayBox = TriangleBounds(localFrom, localTo, localTo);
    if (!BoxesTouch(rayBox, mesh->bounds))
        return false;
    bool hit = false;
    float best = 1.0001f;
    ape::Vec3 bestNormal = V(0.0f, 1.0f, 0.0f);
    const ape::Vec3 dir = VSub(localTo, localFrom);
    mesh->ForEachAlong(localFrom, localTo, best, [&](size_t i) {
        ape::Vec3 a, b, c;
        mesh->Corners(i, a, b, c);
        float t;
        if (!SegmentTriangle(localFrom, localTo, a, b, c, t) || t >= best)
            return true;
        best = t;
        bestNormal = Normalized(Cross(VSub(b, a), VSub(c, a)), V(0.0f, 1.0f, 0.0f));
        if (Dot(bestNormal, dir) > 0.0f)
            bestNormal = Scale(bestNormal, -1.0f);   // meshes are two-sided
        hit = true;
        return true;
    });
    if (!hit)
        return false;
    fraction = best;
    normal = RotateVector(frame, bestNormal);
    return true;
}

ape::Vec3 ClosestPointOnMesh(const Shape& shape, const ape::Matrix34& owner, const ape::Vec3& point)
{
    const TriangleMesh* mesh = shape.mesh.get();
    const ape::Matrix34 frame = MeshFrame(shape, owner);
    if (!mesh || mesh->triangles.empty())
        return frame.translation;
    const ape::Vec3 local = InverseTransformPoint(frame, point);
    float best = 3.4e38f;
    ape::Vec3 closest = local;
    mesh->ForEachAround(local, best, [&](size_t i) {
        ape::Vec3 a, b, c;
        mesh->Corners(i, a, b, c);
        const ape::Vec3 q = ClosestOnTriangle(local, a, b, c);
        const ape::Vec3 d = VSub(q, local);
        if (Dot(d, d) < best) {
            best = Dot(d, d);
            closest = q;
        }
    });
    return TransformPoint(frame, closest);
}

} // namespace

Shape Shape::MakeMesh(std::shared_ptr<const TriangleMesh> mesh)
{
    Shape shape;
    if (!mesh || mesh->triangles.empty())
        return shape;
    shape.kind = ShapeKind::Mesh;
    shape.mesh = std::move(mesh);
    return shape;
}

// NOTE: the console cylinder also derives its two perpendicular rim directions here;
// the PC cylinder is axis-aligned in its local frame.
// @func 0x0089FC28 hkpCylinderShape::hkpCylinderShape
Shape Shape::MakeCylinder(const ape::Vec3& a, const ape::Vec3& b, float radius)
{
    Shape shape = MakeCapsule(a, b, radius);   // same placement along the axis
    shape.kind = ShapeKind::Cylinder;
    return shape;
}

Shape Shape::MakeConvexHull(std::shared_ptr<const ConvexHull> hull)
{
    Shape shape;
    if (!hull || hull->triangles.empty())
        return shape;
    shape.kind = ShapeKind::ConvexHull;
    shape.hull = std::move(hull);
    return shape;
}

namespace {
// Outward plane through a, b, c (w = offset); false when degenerate.
bool PlaneThrough(const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& c, ape::Vec4& plane)
{
    const ape::Vec3 n = Cross(VSub(b, a), VSub(c, a));
    const float len = std::sqrt(Dot(n, n));
    if (len < 1e-8f)
        return false;
    plane = { n.x / len, n.y / len, n.z / len, -Dot(n, a) / len };
    return true;
}

float PlaneDistance(const ape::Vec4& plane, const ape::Vec3& p)
{
    return plane.x * p.x + plane.y * p.y + plane.z * p.z + plane.w;
}
} // namespace

bool ConvexHull::Finish()
{
    triangles.clear();
    radius = 0.0f;
    if (vertices.size() < 4)
        return false;
    bounds.min = bounds.max = vertices.front();
    for (const ape::Vec3& v : vertices) {
        bounds.min = V(std::min(bounds.min.x, v.x), std::min(bounds.min.y, v.y), std::min(bounds.min.z, v.z));
        bounds.max = V(std::max(bounds.max.x, v.x), std::max(bounds.max.y, v.y), std::max(bounds.max.z, v.z));
        radius = std::max(radius, std::sqrt(Dot(v, v)));
    }
    const ape::Vec3 size = VSub(bounds.max, bounds.min);
    const float eps = 1e-4f * std::max({ size.x, size.y, size.z, 1e-3f });

    if (planes.empty()) {
        // No planes given: every triple with all corners behind it is a face.
        const size_t n = std::min<size_t>(vertices.size(), 64);
        for (size_t i = 0; i < n; ++i)
            for (size_t j = i + 1; j < n; ++j)
                for (size_t k = j + 1; k < n; ++k) {
                    ape::Vec4 plane;
                    if (!PlaneThrough(vertices[i], vertices[j], vertices[k], plane))
                        continue;
                    int above = 0, below = 0;
                    for (size_t m = 0; m < n; ++m) {
                        const float d = PlaneDistance(plane, vertices[m]);
                        above += d > eps;
                        below += d < -eps;
                    }
                    if (above && below)
                        continue;
                    if (above)
                        plane = { -plane.x, -plane.y, -plane.z, -plane.w };
                    bool known = false;
                    for (const ape::Vec4& p : planes)
                        known |= p.x * plane.x + p.y * plane.y + p.z * plane.z > 0.9999f &&
                                 std::fabs(p.w - plane.w) <= eps;
                    if (!known)
                        planes.push_back(plane);
                }
    }

    BuildFaces(eps * 10.0f);
    return !triangles.empty();
}

// Each face: the corners on its plane, ordered around their centre and cut into a fan. The planes are put in the
// order of the faces, with those that touch no face last.
// NOTE: on the console the faces are an object of their own (hkpConvexVerticesConnectivity: corners per face and
// their numbers), made when the wind first asks for them.
// @func 0x0089C778 hkpConvexVerticesConnectivityUtil::createConnectivity
// @func 0x0089E4F8 hkpConvexVerticesShape::setConnectivity
void ConvexHull::BuildFaces(float tolerance)
{
    std::vector<ape::Vec4> ofFaces, others;
    for (const ape::Vec4& plane : planes) {
        std::vector<uint32_t> face;
        ape::Vec3 centre = V(0.0f, 0.0f, 0.0f);
        for (size_t i = 0; i < vertices.size(); ++i)
            if (std::fabs(PlaneDistance(plane, vertices[i])) <= tolerance) {
                face.push_back(uint32_t(i));
                centre = VAdd(centre, vertices[i]);
            }
        if (face.size() < 3) {
            others.push_back(plane);
            continue;
        }
        ofFaces.push_back(plane);
        centre = Scale(centre, 1.0f / float(face.size()));
        const ape::Vec3 n = V(plane.x, plane.y, plane.z);
        const ape::Vec3 u = Normalized(VSub(vertices[face[0]], centre), V(1.0f, 0.0f, 0.0f));
        const ape::Vec3 w = Cross(n, u);
        std::sort(face.begin(), face.end(), [&](uint32_t l, uint32_t r) {
            const ape::Vec3 dl = VSub(vertices[l], centre), dr = VSub(vertices[r], centre);
            return std::atan2(Dot(dl, w), Dot(dl, u)) < std::atan2(Dot(dr, w), Dot(dr, u));
        });
        for (size_t i = 1; i + 1 < face.size(); ++i) {
            triangles.push_back(face[0]);
            triangles.push_back(face[i]);
            triangles.push_back(face[i + 1]);
        }
    }
    planes = std::move(ofFaces);
    planes.insert(planes.end(), others.begin(), others.end());
}

// @func 0x0089FE70 hkpSphereShape::hkpSphereShape
Shape Shape::MakeSphere(float radius)
{
    Shape shape;
    shape.kind = ShapeKind::Sphere;
    shape.radius = radius;
    return shape;
}

Shape Shape::MakeBox(const ape::Vec3& halfExtents)
{
    Shape shape;
    shape.kind = ShapeKind::Box;
    shape.halfExtents = V(halfExtents.x, halfExtents.y, halfExtents.z);
    return shape;
}

Shape Shape::MakeCapsule(const ape::Vec3& a, const ape::Vec3& b, float radius)
{
    Shape shape;
    shape.kind = ShapeKind::Capsule;
    shape.radius = radius;
    ape::Vec3 axis = VSub(b, a);
    float length = std::sqrt(Dot(axis, axis));
    shape.halfExtents = V(0.0f, length * 0.5f, 0.0f);
    ape::Vec3 centre = Scale(VAdd(a, b), 0.5f);
    ape::Vec3 dir = length > 1e-6f ? Scale(axis, 1.0f / length) : V(0.0f, 1.0f, 0.0f);
    // A capsule centred on the origin along y needs no placement.
    const bool alongY = std::fabs(dir.x) < 1e-6f && std::fabs(dir.z) < 1e-6f;
    if (alongY && Dot(centre, centre) < 1e-12f)
        return shape;
    shape.hasOffset = true;
    ape::Vec3 side = std::fabs(dir.x) < 0.9f ? V(1.0f, 0.0f, 0.0f) : V(0.0f, 0.0f, 1.0f);
    ape::Vec3 z = Cross(side, dir);
    z = Scale(z, 1.0f / std::sqrt(Dot(z, z)));
    shape.offset.xAxis = Cross(dir, z);
    shape.offset.yAxis = dir;
    shape.offset.zAxis = z;
    shape.offset.translation = centre;
    return shape;
}

ape::Aabb Shape::LocalBounds() const
{
    return WorldBounds(IdentityFrame());
}

ape::Aabb Shape::WorldBounds(const ape::Matrix34& frame) const
{
    if (kind == ShapeKind::Mesh)
        return mesh ? Grown(TransformBounds(mesh->bounds, MeshFrame(*this, frame)), radius) : ape::Aabb{};
    if (kind == ShapeKind::ConvexHull)
        return hull ? Grown(TransformBounds(hull->bounds, MeshFrame(*this, frame)), radius) : ape::Aabb{};
    if (kind == ShapeKind::Compound)
        return compound ? TransformBounds(compound->bounds, MeshFrame(*this, frame)) : ape::Aabb{};
    Placed p = Place(*this, frame);
    ape::Aabb box;
    ape::Vec3 extent;
    if (p.kind == ShapeKind::Box) {
        extent = V(0.0f, 0.0f, 0.0f);
        for (int i = 0; i < 3; ++i) {
            const ape::Vec3& axis = Axis(p.frame, i);
            float h = Component(p.half, i);
            extent.x += std::fabs(axis.x) * h;
            extent.y += std::fabs(axis.y) * h;
            extent.z += std::fabs(axis.z) * h;
        }
    } else if (p.kind == ShapeKind::Cylinder) {
        // The axis segment plus a disc of the radius across it.
        const ape::Vec3& axis = p.frame.yAxis;
        auto across = [&](float a) { return p.radius * std::sqrt(std::max(0.0f, 1.0f - a * a)); };
        extent = V(std::fabs(axis.x) * p.half.y + across(axis.x), std::fabs(axis.y) * p.half.y + across(axis.y),
                   std::fabs(axis.z) * p.half.y + across(axis.z));
    } else if (p.kind == ShapeKind::Capsule) {
        const ape::Vec3& axis = p.frame.yAxis;
        extent = V(std::fabs(axis.x) * p.half.y + p.radius, std::fabs(axis.y) * p.half.y + p.radius,
                   std::fabs(axis.z) * p.half.y + p.radius);
    } else {
        extent = V(p.radius, p.radius, p.radius);
    }
    box.min = VSub(p.frame.translation, extent);
    box.max = VAdd(p.frame.translation, extent);
    return box;
}

float Shape::BoundingRadius() const
{
    float centre = hasOffset ? std::sqrt(Dot(offset.translation, offset.translation)) : 0.0f;
    switch (kind) {
    case ShapeKind::Sphere: return centre + radius;
    case ShapeKind::Box: return centre + std::sqrt(Dot(halfExtents, halfExtents));
    case ShapeKind::Capsule: return centre + halfExtents.y + radius;
    case ShapeKind::Mesh: return centre + (mesh ? mesh->radius + radius : 0.0f);
    case ShapeKind::Cylinder: return centre + std::sqrt(halfExtents.y * halfExtents.y + radius * radius);
    case ShapeKind::ConvexHull: return centre + (hull ? hull->radius + radius : 0.0f);
    case ShapeKind::Compound: return centre + (compound ? compound->radius : 0.0f);
    default: return centre;
    }
}

// -- compounds ----------------------------------------------------------------------

Shape Shape::PlacedBy(const ape::Matrix34& frame) const
{
    Shape placed = *this;
    placed.offset = hasOffset ? Concatenate(offset, frame) : frame;
    placed.hasOffset = true;
    return placed;
}

bool Shape::HasMesh() const
{
    if (kind == ShapeKind::Mesh)
        return true;
    return kind == ShapeKind::Compound && compound
        && std::any_of(compound->parts.begin(), compound->parts.end(), [](const Shape& part) { return part.HasMesh(); });
}

Shape Shape::MakeCompound(const std::vector<Shape>& parts)
{
    auto compound = std::make_shared<CompoundShape>();
    for (const Shape& part : parts) {
        if (part.kind == ShapeKind::None)
            continue;
        if (part.kind != ShapeKind::Compound) {
            compound->parts.push_back(part);
            continue;
        }
        if (part.compound)
            for (const Shape& inner : part.compound->parts)
                compound->parts.push_back(part.hasOffset ? inner.PlacedBy(part.offset) : inner);
    }
    if (compound->parts.empty())
        return {};
    if (compound->parts.size() == 1)
        return compound->parts.front();
    for (const Shape& part : compound->parts) {
        const ape::Aabb box = part.LocalBounds();
        if (compound->boxes.empty())
            compound->bounds = box;
        ape::Aabb& all = compound->bounds;
        all.min = V(std::min(all.min.x, box.min.x), std::min(all.min.y, box.min.y), std::min(all.min.z, box.min.z));
        all.max = V(std::max(all.max.x, box.max.x), std::max(all.max.y, box.max.y), std::max(all.max.z, box.max.z));
        compound->boxes.push_back(box);
        compound->radius = std::max(compound->radius, part.BoundingRadius());
        compound->contactShapes.push_back(MakeConvexShape(part, kContactRounding));
    }
    Shape shape;
    shape.kind = ShapeKind::Compound;
    shape.compound = std::move(compound);
    return shape;
}

namespace {

// Calls `visit(part, frame)` for the parts of a compound (`frame`: the compound's in the world) whose boxes
// meet the world box, until it answers false.
template <class Visit>
void ForEachPartNear(const Shape& shape, const ape::Matrix34& owner, const ape::Aabb& box, Visit&& visit)
{
    if (!shape.compound)
        return;
    const ape::Matrix34 frame = WorldFrame(shape, owner);
    shape.compound->ForEachNear(InverseTransformBounds(box, frame),
                                [&](size_t i) { return visit(shape.compound->parts[i], frame); });
}

bool OverlapOnAxes(const Shape& a, const ape::Matrix34& frameA, const Shape& b, const ape::Matrix34& frameB,
                   ape::Vec3* normal, float* depth)
{
    if (a.kind == ShapeKind::Mesh || b.kind == ShapeKind::Mesh) {
        if (a.kind == ShapeKind::Mesh && b.kind == ShapeKind::Mesh)
            return false;   // static meshes never meet each other
        if (b.kind == ShapeKind::Mesh)
            return PrimitiveMesh(a, frameA, b, frameB, normal, depth);
        if (!PrimitiveMesh(b, frameB, a, frameA, normal, depth))
            return false;
        if (normal)
            *normal = Scale(*normal, -1.0f);
        return true;
    }
    Placed pa = Place(a, frameA), pb = Place(b, frameB);
    if (IsConvexKind(pa.kind) || IsConvexKind(pb.kind))
        return ConvexPair(pa, pb, normal, depth);
    if (pa.kind == ShapeKind::Capsule)
        return CapsuleOther(pa, pb, normal, depth);
    if (pb.kind == ShapeKind::Capsule) {
        if (!CapsuleOther(pb, pa, normal, depth))
            return false;
        if (normal)
            *normal = Scale(*normal, -1.0f);
        return true;
    }
    if (pa.kind == ShapeKind::Sphere && pb.kind == ShapeKind::Sphere)
        return SphereSphere(pa, pb, normal, depth);
    if (pa.kind == ShapeKind::Sphere)
        return SphereBox(pa, pb, normal, depth);
    if (pb.kind == ShapeKind::Sphere) {
        if (!SphereBox(pb, pa, normal, depth))
            return false;
        if (normal)
            *normal = Scale(*normal, -1.0f);
        return true;
    }
    return BoxBox(pa, pb, normal, depth);
}

} // namespace

// The axes tried for a round rim are only a selection, so they may miss the one that parts a cylinder from the
// other shape; the search for the closest points has the last word there.
bool ShapesOverlap(const Shape& a, const ape::Matrix34& frameA, const Shape& b, const ape::Matrix34& frameB,
                   ape::Vec3* normal, float* depth)
{
    if (a.kind == ShapeKind::Compound || b.kind == ShapeKind::Compound) {
        // The deepest contact of any two parts.
        const bool splitA = a.kind == ShapeKind::Compound;
        const bool anyWillDo = !normal && !depth;
        bool hit = false;
        float deepest = 0.0f;
        const auto test = [&](const Shape& part, const ape::Matrix34& frame) {
            ape::Vec3 n;
            float d = 0.0f;
            ape::Vec3* const wantedNormal = anyWillDo ? nullptr : &n;
            float* const wantedDepth = anyWillDo ? nullptr : &d;
            if (!(splitA ? ShapesOverlap(part, frame, b, frameB, wantedNormal, wantedDepth)
                         : ShapesOverlap(a, frameA, part, frame, wantedNormal, wantedDepth)))
                return true;
            if (!hit || d > deepest) {
                deepest = d;
                if (normal)
                    *normal = n;
                if (depth)
                    *depth = d;
            }
            hit = true;
            return !anyWillDo;
        };
        if (splitA)
            ForEachPartNear(a, frameA, b.WorldBounds(frameB), test);
        else
            ForEachPartNear(b, frameB, a.WorldBounds(frameA), test);
        return hit;
    }
    if (!OverlapOnAxes(a, frameA, b, frameB, normal, depth))
        return false;
    if (a.kind != ShapeKind::Cylinder && b.kind != ShapeKind::Cylinder)
        return true;
    ClosestPoint nearest;
    return FindClosestPoint(a, frameA, b, frameB, 0.0f, nearest);
}

ape::Vec3 ClosestPointOnShape(const Shape& shape, const ape::Matrix34& frame, const ape::Vec3& point)
{
    if (shape.kind == ShapeKind::Compound && shape.compound) {
        const ape::Matrix34 placed = WorldFrame(shape, frame);
        ape::Vec3 closest = placed.translation;
        float best = 3.4e38f;
        for (const Shape& part : shape.compound->parts) {
            const ape::Vec3 q = ClosestPointOnShape(part, placed, point);
            const ape::Vec3 d = VSub(q, point);
            if (Dot(d, d) < best) {
                best = Dot(d, d);
                closest = q;
            }
        }
        return closest;
    }
    if (shape.kind == ShapeKind::Mesh)
        return ClosestPointOnMesh(shape, frame, point);
    Placed p = Place(shape, frame);
    if (IsConvexKind(p.kind))
        return ClosestOnConvex(p, point);
    if (p.kind == ShapeKind::Box) {
        ape::Vec3 local = InverseTransformPoint(p.frame, point);
        ape::Vec3 clamped = V(std::clamp(local.x, -p.half.x, p.half.x), std::clamp(local.y, -p.half.y, p.half.y),
                              std::clamp(local.z, -p.half.z, p.half.z));
        return TransformPoint(p.frame, clamped);
    }
    if (p.kind == ShapeKind::Capsule) {
        ape::Vec3 a, b;
        CapsuleSegment(p, a, b);
        p.frame.translation = ClosestOnSegment(a, b, point);
    }
    ape::Vec3 d = VSub(point, p.frame.translation);
    float dist = std::sqrt(Dot(d, d));
    if (dist <= p.radius)
        return V(point.x, point.y, point.z);
    return VAdd(p.frame.translation, Scale(d, p.radius / dist));
}

bool ShapeOverlapsAabb(const Shape& shape, const ape::Matrix34& frame, const ape::Aabb& box)
{
    Shape boxShape = Shape::MakeBox(Scale(VSub(box.max, box.min), 0.5f));
    ape::Matrix34 boxFrame = IdentityFrame();
    boxFrame.translation = Scale(VAdd(box.min, box.max), 0.5f);
    return ShapesOverlap(shape, frame, boxShape, boxFrame);
}

bool RayAabb(const ape::Vec3& from, const ape::Vec3& to, const ape::Aabb& box, float& fraction, ape::Vec3& normal)
{
    ape::Vec3 dir = VSub(to, from);
    float enter = 0.0f, leave = 1.0f;
    int enterAxis = -1;
    float enterSign = 0.0f;
    for (int axis = 0; axis < 3; ++axis) {
        float o = Component(from, axis), d = Component(dir, axis);
        float lo = Component(box.min, axis), hi = Component(box.max, axis);
        if (std::fabs(d) < 1e-12f) {
            if (o < lo || o > hi)
                return false;
            continue;
        }
        float t0 = (lo - o) / d, t1 = (hi - o) / d;
        float sign = -1.0f;
        if (t0 > t1) {
            std::swap(t0, t1);
            sign = 1.0f;
        }
        if (t0 > enter) {
            enter = t0;
            enterAxis = axis;
            enterSign = sign;
        }
        leave = std::min(leave, t1);
        if (enter > leave)
            return false;
    }
    if (enterAxis < 0)
        return false;   // the ray starts inside: not a hit (Havok ignores start-inside hits)
    fraction = enter;
    normal = V(enterAxis == 0 ? enterSign : 0.0f, enterAxis == 1 ? enterSign : 0.0f,
               enterAxis == 2 ? enterSign : 0.0f);
    return true;
}

bool RayShape(const ape::Vec3& from, const ape::Vec3& to, const Shape& shape, const ape::Matrix34& frame,
              float& fraction, ape::Vec3& normal)
{
    if (shape.kind == ShapeKind::None)
        return false;
    if (shape.kind == ShapeKind::Mesh)
        return RayMesh(from, to, shape, frame, fraction, normal);
    if (shape.kind == ShapeKind::Compound) {
        bool hit = false;
        ForEachPartNear(shape, frame, TriangleBounds(from, to, to), [&](const Shape& part, const ape::Matrix34& placed) {
            float t;
            ape::Vec3 n;
            if (RayShape(from, to, part, placed, t, n) && (!hit || t < fraction)) {
                fraction = t;
                normal = n;
                hit = true;
            }
            return true;
        });
        return hit;
    }
    Placed p = Place(shape, frame);
    if (p.kind == ShapeKind::Sphere)
        return RaySphere(from, to, p.frame.translation, p.radius, fraction, normal);
    if (p.kind == ShapeKind::Capsule)
        return RayCapsule(from, to, p, fraction, normal);
    if (p.kind == ShapeKind::Cylinder)
        return RayCylinder(from, to, p, fraction, normal);
    if (p.kind == ShapeKind::ConvexHull)
        return RayHull(from, to, p, fraction, normal);
    ape::Aabb local{ Scale(p.half, -1.0f), V(p.half.x, p.half.y, p.half.z) };
    ape::Vec3 localNormal;
    if (!RayAabb(InverseTransformPoint(p.frame, from), InverseTransformPoint(p.frame, to), local, fraction,
                 localNormal))
        return false;
    normal = RotateVector(p.frame, localNormal);
    return true;
}

} // namespace physics
} // namespace sly
