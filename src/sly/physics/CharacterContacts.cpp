#include "sly/physics/CharacterContacts.h"

#include "sly/physics/PhysicsClosestPoints.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace physics {

namespace {

ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z, 0.0f }; }
ape::Vec3 Mul(const ape::Vec3& a, float s) { return { a.x * s, a.y * s, a.z * s, 0.0f }; }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f };
}

bool AlreadyListed(const std::vector<CharacterContact>& list, size_t first, const Body* other)
{
    for (size_t i = first; i < list.size(); ++i)
        if (list[i].other == other)
            return true;
    return false;
}

} // namespace

int CollectCharacterContacts(const Body& body, const ape::Vec3& up, float range, std::vector<CharacterContact>& out)
{
    World* world = body.GetWorld();
    if (!world)
        return 0;
    const size_t first = out.size();
    const ape::Matrix34& frame = body.Transform();

    std::vector<ShapeCastResult> hits;
    world->CastShapeAll(body.GetShape(), frame, Sub(frame.translation, Mul(up, range)), body.FilterInfo(), &body,
                        hits);
    for (const ShapeCastResult& hit : hits) {
        Body* other = hit.object ? hit.object->AsBody() : nullptr;
        if (!other)
            continue;
        out.push_back({ hit.position, hit.normal, other });
    }

    std::vector<BodyContact> overlaps;
    world->ContactsOf(body, overlaps);
    for (const BodyContact& contact : overlaps) {
        if (!contact.other || AlreadyListed(out, first, contact.other))
            continue;
        // The point on the other body nearest the character's centre.
        const ape::Vec3 point = ClosestPointOnShape(contact.other->GetShape(), contact.other->Transform(),
                                                    frame.translation);
        out.push_back({ point, contact.normal, contact.other });
    }
    return int(out.size() - first);
}

ape::Matrix34 ShapeWorldFrame(const Body& body)
{
    const Shape& shape = body.GetShape();
    return shape.hasOffset ? Concatenate(shape.offset, body.Transform()) : body.Transform();
}

int RayMeshTriangle(const Shape& shape, const ape::Matrix34& frame, const ape::Vec3& from, const ape::Vec3& to)
{
    if (shape.kind != ShapeKind::Mesh || !shape.mesh)
        return -1;
    const TriangleMesh& mesh = *shape.mesh;
    const ape::Vec3 origin = InverseTransformPoint(frame, from);
    const ape::Vec3 dir = Sub(InverseTransformPoint(frame, to), origin);
    int best = -1;
    float bestT = 1.0f;
    mesh.ForEachAlong(origin, InverseTransformPoint(frame, to), bestT, [&](size_t i) {
        ape::Vec3 a, b, c;
        mesh.Corners(i, a, b, c);
        const ape::Vec3 e1 = Sub(b, a), e2 = Sub(c, a);
        const ape::Vec3 p = Cross(dir, e2);
        const float det = Dot(e1, p);
        if (std::fabs(det) < 1e-12f)
            return true;
        const float inv = 1.0f / det;
        const ape::Vec3 s = Sub(origin, a);
        const float u = Dot(s, p) * inv;
        if (u < 0.0f || u > 1.0f)
            return true;
        const ape::Vec3 q = Cross(s, e1);
        const float v = Dot(dir, q) * inv;
        if (v < 0.0f || u + v > 1.0f)
            return true;
        const float t = Dot(e2, q) * inv;
        if (t >= 0.0f && t <= bestT) {
            bestT = t;
            best = int(i);
        }
        return true;
    });
    return best;
}

void MeshTriangleCorners(const Shape& shape, const ape::Matrix34& frame, size_t index, ape::Vec3 corner[3])
{
    ape::Vec3 a, b, c;
    shape.mesh->Corners(index, a, b, c);
    corner[0] = TransformPoint(frame, a);
    corner[1] = TransformPoint(frame, b);
    corner[2] = TransformPoint(frame, c);
}

float ShapeMaximumProjection(const Shape& shape, const ape::Matrix34& frame, const ape::Vec3& direction)
{
    const ape::Vec3 d = InverseRotateVector(frame, direction);
    const float base = Dot(direction, frame.translation);
    const ape::Vec3& h = shape.halfExtents;
    float extent = 0.0f;
    switch (shape.kind) {
    case ShapeKind::Sphere:
        extent = shape.radius * std::sqrt(Dot(d, d));
        break;
    case ShapeKind::Box:
        extent = std::fabs(d.x * h.x) + std::fabs(d.y * h.y) + std::fabs(d.z * h.z);
        break;
    case ShapeKind::Capsule:
        extent = std::fabs(d.y * h.y) + shape.radius * std::sqrt(Dot(d, d));
        break;
    case ShapeKind::Cylinder:
        extent = std::fabs(d.y * h.y) + shape.radius * std::sqrt(d.x * d.x + d.z * d.z);
        break;
    case ShapeKind::Mesh:
    case ShapeKind::ConvexHull: {
        const std::vector<ape::Vec3>* points = nullptr;
        if (shape.kind == ShapeKind::Mesh && shape.mesh)
            points = &shape.mesh->vertices;
        else if (shape.kind == ShapeKind::ConvexHull && shape.hull)
            points = &shape.hull->vertices;
        if (!points || points->empty())
            break;
        extent = -3.402823466e+38f;
        for (const ape::Vec3& p : *points)
            extent = std::max(extent, Dot(d, p));
        extent += shape.radius * std::sqrt(Dot(d, d));
        break;
    }
    case ShapeKind::Compound: {
        if (!shape.compound)
            break;
        float furthest = -3.402823466e+38f;
        for (const Shape& part : shape.compound->parts)
            furthest = std::max(furthest, ShapeMaximumProjection(part, WorldFrame(part, frame), direction));
        return furthest;
    }
    case ShapeKind::None:
        break;
    }
    return base + extent;
}

} // namespace physics
} // namespace sly
