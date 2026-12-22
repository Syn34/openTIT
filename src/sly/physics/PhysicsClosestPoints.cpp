// Closest points between two placed shapes; see PhysicsClosestPoints.h.
#include "sly/physics/PhysicsClosestPoints.h"

#include "middleware/havok/hkCylinderShape.h"
#include "middleware/havok/hkGsk.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkSphereShape.h"

#include <algorithm>
#include <memory>
#include <vector>

namespace sly {
namespace physics {
namespace {

hk::Vector4 ToHk(const ape::Vec3& v) { return { v.x, v.y, v.z, 0.0f }; }
ape::Vec3 FromHk(const hk::Vector4& v) { return { v.x, v.y, v.z, 0.0f }; }

hk::Transform ToHk(const ape::Matrix34& frame)
{
    hk::Transform out;
    out.rotation.col[0] = ToHk(frame.xAxis);
    out.rotation.col[1] = ToHk(frame.yAxis);
    out.rotation.col[2] = ToHk(frame.zAxis);
    out.translation = ToHk(frame.translation);
    return out;
}

// A ConvexHull as the hull shape the search walks; it keeps its own transposed copy of the corners.
class HullShape final : public hk::ConvexVerticesShape {
public:
    explicit HullShape(const ConvexHull& hull) : hk::ConvexVerticesShape(0.0f)
    {
        const int count = int(hull.vertices.size());
        m_blocks.resize(std::size_t(count + 3) / 4);
        for (int lane = 0; lane < int(m_blocks.size()) * 4; ++lane) {
            const ape::Vec3& corner = hull.vertices[std::size_t(std::min(lane, count - 1))];   // the last one fills up
            FourVectors& block = m_blocks[std::size_t(lane / 4)];
            (&block.x.x)[lane % 4] = corner.x;
            (&block.y.x)[lane % 4] = corner.y;
            (&block.z.x)[lane % 4] = corner.z;
        }
        m_rotatedVertices = m_blocks.data();
        m_numRotatedVertices = int(m_blocks.size());
        m_numVertices = count;
        m_aabbCenter = (ToHk(hull.bounds.min) + ToHk(hull.bounds.max)) * 0.5f;
        m_aabbHalfExtents = (ToHk(hull.bounds.max) - ToHk(hull.bounds.min)) * 0.5f;
    }
    int calcSizeForSpu(const hk::CalcSizeForSpuInput&, int) const override { return -1; }
    int getNumCollisionSpheres() const override { return m_numVertices; }
    void getFirstVertex(hk::Vector4& vertexOut) const override
    {
        vertexOut = { m_blocks[0].x.x, m_blocks[0].y.x, m_blocks[0].z.x, 0.0f };
    }

private:
    std::vector<FourVectors> m_blocks;
};

// The convex shape in its own frame (without `offset`); null for meshes and empty shapes.
std::unique_ptr<hk::ConvexShape> MakeConvex(const Shape& shape)
{
    const hk::Vector4 top{ 0.0f, shape.halfExtents.y, 0.0f, 0.0f };
    switch (shape.kind) {
    case ShapeKind::Sphere: return std::make_unique<hk::SphereShape>(shape.radius);
    case ShapeKind::Box: return std::make_unique<hk::BoxShape>(ToHk(shape.halfExtents), 0.0f);
    case ShapeKind::Capsule: return std::make_unique<hk::CapsuleShape>(top * -1.0f, top, shape.radius);
    case ShapeKind::Cylinder: return std::make_unique<hk::CylinderShape>(top * -1.0f, top, shape.radius, 0.0f);
    case ShapeKind::ConvexHull:
        return shape.hull && !shape.hull->vertices.empty() ? std::make_unique<HullShape>(*shape.hull) : nullptr;
    default: return nullptr;
    }
}

ape::Matrix34 WorldFrame(const Shape& shape, const ape::Matrix34& owner)
{
    return shape.hasOffset ? Concatenate(shape.offset, owner) : owner;
}

bool ClosestOfConvexPair(const hk::ConvexShape& a, const hk::Transform& frameA, const hk::ConvexShape& b,
                         const hk::Transform& frameB, float maxDistance, ClosestPoint& out)
{
    hk::Transform bInA;
    bInA.setMulInverseMul(frameA, frameB);
    hk::GskFeatureCache cache;
    if (b.m_type == hk::kShapeTypeTriangle)
        cache.initForTriangle(a, b, bInA);
    else
        cache.init(a, b, bInA);

    hk::gsk::ClosestPointInput input;
    input.aTb = &bInA;
    input.transformA = &frameA;
    input.shapeA = &a;
    input.shapeB = &b;
    input.tolerance = maxDistance;
    hk::Vector4 normal, position;
    if (!hk::gsk::getClosestPoint(input, cache, normal, position))
        return false;
    out.position = FromHk(position);
    out.normal = FromHk(normal);
    out.distance = normal.w;
    return true;
}

// Every triangle of `mesh` near the convex shape; the normals point from the mesh to it.
void AgainstMesh(const Shape& convex, const ape::Matrix34& owner, const Shape& meshShape,
                 const ape::Matrix34& meshOwner, float maxDistance,
                 const std::function<void(const ClosestPoint& point)>& report)
{
    const std::unique_ptr<hk::ConvexShape> shape = MakeConvex(convex);
    const TriangleMesh* mesh = meshShape.mesh.get();
    if (!shape || !mesh)
        return;
    const hk::Transform frame = ToHk(WorldFrame(convex, owner));
    const hk::Transform meshFrame = ToHk(WorldFrame(meshShape, meshOwner));

    hk::Transform shapeInMesh;
    shapeInMesh.setMulInverseMul(meshFrame, frame);
    hk::Aabb reach;
    shape->getAabb(shapeInMesh, maxDistance, reach);

    hk::TriangleShape triangle;
    triangle.m_type = hk::kShapeTypeTriangle;
    for (std::size_t i = 0; i < mesh->triangles.size(); ++i) {
        ape::Vec3 corners[3];
        mesh->Corners(i, corners[0], corners[1], corners[2]);
        const auto [lowX, highX] = std::minmax({ corners[0].x, corners[1].x, corners[2].x });
        const auto [lowY, highY] = std::minmax({ corners[0].y, corners[1].y, corners[2].y });
        const auto [lowZ, highZ] = std::minmax({ corners[0].z, corners[1].z, corners[2].z });
        if (lowX > reach.max.x || highX < reach.min.x || lowY > reach.max.y || highY < reach.min.y ||
            lowZ > reach.max.z || highZ < reach.min.z)
            continue;
        for (int corner = 0; corner < 3; ++corner)
            triangle.m_vertices[corner] = ToHk(corners[corner]);
        ClosestPoint point;
        if (!ClosestOfConvexPair(*shape, frame, triangle, meshFrame, maxDistance, point))
            continue;
        point.keyB = mesh->triangles[i].key;
        report(point);
    }
}

} // namespace

void ForEachClosestPoint(const Shape& a, const ape::Matrix34& frameA, const Shape& b, const ape::Matrix34& frameB,
                         float maxDistance, const std::function<void(const ClosestPoint& point)>& report)
{
    if (b.kind == ShapeKind::Mesh) {
        AgainstMesh(a, frameA, b, frameB, maxDistance, report);
        return;
    }
    if (a.kind == ShapeKind::Mesh) {
        // Found the other way round: the same points, seen from the other side.
        AgainstMesh(b, frameB, a, frameA, maxDistance, [&report](const ClosestPoint& found) {
            ClosestPoint point = found;
            point.position = found.PositionOnA();
            point.normal = { -found.normal.x, -found.normal.y, -found.normal.z, 0.0f };
            std::swap(point.keyA, point.keyB);
            report(point);
        });
        return;
    }
    const std::unique_ptr<hk::ConvexShape> shapeA = MakeConvex(a), shapeB = MakeConvex(b);
    ClosestPoint point;
    if (shapeA && shapeB
        && ClosestOfConvexPair(*shapeA, ToHk(WorldFrame(a, frameA)), *shapeB, ToHk(WorldFrame(b, frameB)), maxDistance,
                               point))
        report(point);
}

bool FindClosestPoint(const Shape& a, const ape::Matrix34& frameA, const Shape& b, const ape::Matrix34& frameB,
                      float maxDistance, ClosestPoint& out)
{
    bool found = false;
    ForEachClosestPoint(a, frameA, b, frameB, maxDistance, [&](const ClosestPoint& point) {
        if (!found || point.distance < out.distance)
            out = point;
        found = true;
    });
    return found;
}

} // namespace physics
} // namespace sly
