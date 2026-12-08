// openTIT - Shape tests of the PC physics world (see PhysicsWorld.h).
#include "sly/physics/PhysicsWorld.h"

#include <algorithm>
#include <cmath>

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
    ape::Vec3 half;        // box half extents; capsule half segment length in y
};

Placed Place(const Shape& shape, const ape::Matrix34& owner)
{
    Placed p;
    p.kind = shape.kind == ShapeKind::None ? ShapeKind::Sphere : shape.kind;
    p.frame = shape.hasOffset ? Concatenate(shape.offset, owner) : owner;
    p.radius = shape.kind == ShapeKind::Sphere || shape.kind == ShapeKind::Capsule ? shape.radius : 0.0f;
    p.half = shape.halfExtents;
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
    // Box: alternate between the box point nearest to the segment point and
    // the segment point nearest to that box point (converges quickly for a
    // convex box).
    ape::Vec3 onSegment = ClosestOnSegment(a, b, o.frame.translation);
    for (int i = 0; i < 4; ++i) {
        ape::Vec3 local = InverseTransformPoint(o.frame, onSegment);
        ape::Vec3 clamped = V(std::clamp(local.x, -o.half.x, o.half.x), std::clamp(local.y, -o.half.y, o.half.y),
                              std::clamp(local.z, -o.half.z, o.half.z));
        onSegment = ClosestOnSegment(a, b, TransformPoint(o.frame, clamped));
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
    default: return centre;
    }
}

bool ShapesOverlap(const Shape& a, const ape::Matrix34& frameA, const Shape& b, const ape::Matrix34& frameB,
                   ape::Vec3* normal, float* depth)
{
    Placed pa = Place(a, frameA), pb = Place(b, frameB);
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

ape::Vec3 ClosestPointOnShape(const Shape& shape, const ape::Matrix34& frame, const ape::Vec3& point)
{
    Placed p = Place(shape, frame);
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
    Placed p = Place(shape, frame);
    if (p.kind == ShapeKind::Sphere)
        return RaySphere(from, to, p.frame.translation, p.radius, fraction, normal);
    if (p.kind == ShapeKind::Capsule)
        return RayCapsule(from, to, p, fraction, normal);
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
