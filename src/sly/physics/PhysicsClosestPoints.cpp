// Closest points between two placed shapes; see PhysicsClosestPoints.h.
#include "sly/physics/PhysicsClosestPoints.h"

#include "middleware/havok/hkCylinderShape.h"
#include "middleware/havok/hkGsk.h"
#include "middleware/havok/hkMeshShapes.h"
#include "middleware/havok/hkSphereShape.h"

#include <algorithm>
#include <cmath>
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
    // With `isInner` the hull is the inner one already, and its faces lie further out by the rounding.
    HullShape(const ConvexHull& hull, float rounding, bool isInner) : hk::ConvexVerticesShape(rounding)
    {
        const int count = int(hull.vertices.size());
        const std::vector<ape::Vec3> corners =
            rounding > 0.0f && !isInner ? InnerCorners(hull, rounding) : hull.vertices;
        m_blocks.resize(std::size_t(count + 3) / 4);
        for (int lane = 0; lane < int(m_blocks.size()) * 4; ++lane) {
            const ape::Vec3& corner = corners[std::size_t(std::min(lane, count - 1))];   // the last one fills up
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
        for (float* extent : { &m_aabbHalfExtents.x, &m_aabbHalfExtents.y, &m_aabbHalfExtents.z })
            *extent = std::max(*extent - (isInner ? 0.0f : rounding), 0.0f);
    }
    int calcSizeForSpu(const hk::CalcSizeForSpuInput&, int) const override { return -1; }
    int getNumCollisionSpheres() const override { return m_numVertices; }
    void getFirstVertex(hk::Vector4& vertexOut) const override
    {
        vertexOut = { m_blocks[0].x.x, m_blocks[0].y.x, m_blocks[0].z.x, 0.0f };
    }

private:
    // The corners of the hull with every face moved in by `depth`. Where more than three faces meet, as well as
    // they can go together.
    static std::vector<ape::Vec3> InnerCorners(const ConvexHull& hull, float depth)
    {
        constexpr float kOnFace = 1e-3f;
        constexpr float kFurthest = 3.0f;   // times the depth: sharp corners stay a little outside
        std::vector<ape::Vec3> corners = hull.vertices;
        for (ape::Vec3& corner : corners) {
            // The least squares solution of normal . move = -depth over the corner's faces.
            hk::Matrix3 sum;
            sum.col[0] = { 1e-4f, 0.0f, 0.0f, 0.0f };
            sum.col[1] = { 0.0f, 1e-4f, 0.0f, 0.0f };
            sum.col[2] = { 0.0f, 0.0f, 1e-4f, 0.0f };
            hk::Vector4 wanted{};
            for (const ape::Vec4& plane : hull.planes) {
                if (std::fabs(plane.x * corner.x + plane.y * corner.y + plane.z * corner.z + plane.w) > kOnFace)
                    continue;
                const hk::Vector4 normal{ plane.x, plane.y, plane.z, 0.0f };
                sum.col[0] = sum.col[0] + normal * plane.x;
                sum.col[1] = sum.col[1] + normal * plane.y;
                sum.col[2] = sum.col[2] + normal * plane.z;
                wanted = wanted - normal * depth;
            }
            const hk::Vector4 c12 = sum.col[1].cross(sum.col[2]), c20 = sum.col[2].cross(sum.col[0]),
                              c01 = sum.col[0].cross(sum.col[1]);
            const float determinant = sum.col[0].dot3(c12);
            if (!(determinant > 0.0f))
                continue;
            hk::Vector4 move = hk::Vector4{ c12.dot3(wanted), c20.dot3(wanted), c01.dot3(wanted), 0.0f }
                             * (1.0f / determinant);
            const float length = std::sqrt(move.lengthSquared3());
            if (length > kFurthest * depth)
                move = move * (kFurthest * depth / length);
            corner = { corner.x + move.x, corner.y + move.y, corner.z + move.z, 0.0f };
        }
        return corners;
    }

    std::vector<FourVectors> m_blocks;
};

std::unique_ptr<hk::ConvexShape> MakeConvex(const Shape& shape) { return MakeConvexShape(shape, 0.0f); }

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

// The triangles whose boxes meet `reach` (in the mesh's space).
template <class Visit>
void ForEachTriangleIn(const TriangleMesh& mesh, float thickness, const hk::Aabb& reach, Visit&& visit)
{
    hk::TriangleShape triangle;
    triangle.m_type = hk::kShapeTypeTriangle;
    triangle.m_radius = thickness;
    mesh.ForEachNear({ FromHk(reach.min), FromHk(reach.max) }, [&](std::size_t i) {
        ape::Vec3 corners[3];
        mesh.Corners(i, corners[0], corners[1], corners[2]);
        const auto [lowX, highX] = std::minmax({ corners[0].x, corners[1].x, corners[2].x });
        const auto [lowY, highY] = std::minmax({ corners[0].y, corners[1].y, corners[2].y });
        const auto [lowZ, highZ] = std::minmax({ corners[0].z, corners[1].z, corners[2].z });
        if (lowX > reach.max.x || highX < reach.min.x || lowY > reach.max.y || highY < reach.min.y ||
            lowZ > reach.max.z || highZ < reach.min.z)
            return true;
        for (int corner = 0; corner < 3; ++corner)
            triangle.m_vertices[corner] = ToHk(corners[corner]);
        visit(triangle, mesh.triangles[i].key, i);
        return true;
    });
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
    shape->getAabb(shapeInMesh, maxDistance + meshShape.radius, reach);

    ForEachTriangleIn(*mesh, meshShape.radius, reach, [&](const hk::TriangleShape& triangle, uint32_t key, size_t) {
        ClosestPoint point;
        if (!ClosestOfConvexPair(*shape, frame, triangle, meshFrame, maxDistance, point))
            return;
        point.keyB = key;
        report(point);
    });
}

} // namespace

void ForEachPairOfParts(const Shape& a, const ape::Matrix34& frameA, const Shape& b, const ape::Matrix34& frameB,
                        float reach, const PartPairVisit& visit)
{
    const auto forEachPart = [](const Shape& shape, const ape::Matrix34& owner, const auto& visitPart) {
        if (shape.kind != ShapeKind::Compound)
            return visitPart(shape, owner, shape.WorldBounds(owner));
        if (!shape.compound)
            return;
        const ape::Matrix34 frame = WorldFrame(shape, owner);
        for (const Shape& part : shape.compound->parts)
            visitPart(part, frame, part.WorldBounds(frame));
    };
    forEachPart(a, frameA, [&](const Shape& partA, const ape::Matrix34& placedA, const ape::Aabb& boxA) {
        forEachPart(b, frameB, [&](const Shape& partB, const ape::Matrix34& placedB, const ape::Aabb& boxB) {
            if (boxA.min.x - reach <= boxB.max.x && boxA.max.x + reach >= boxB.min.x
                && boxA.min.y - reach <= boxB.max.y && boxA.max.y + reach >= boxB.min.y
                && boxA.min.z - reach <= boxB.max.z && boxA.max.z + reach >= boxB.min.z)
                visit(partA, placedA, partB, placedB);
        });
    });
}

ape::Matrix34 WorldFrame(const Shape& shape, const ape::Matrix34& owner)
{
    return shape.hasOffset ? Concatenate(shape.offset, owner) : owner;
}

std::unique_ptr<hk::ConvexShape> MakeConvexShape(const Shape& shape, float maxRounding)
{
    constexpr float kLargestShare = 0.2f;   // of the thinnest half
    const auto roundingOf = [maxRounding](float thinnest) { return std::min(maxRounding, kLargestShare * thinnest); };
    const ape::Vec3& half = shape.halfExtents;
    hk::Vector4 top{ 0.0f, half.y, 0.0f, 0.0f };
    switch (shape.kind) {
    case ShapeKind::Sphere: return std::make_unique<hk::SphereShape>(shape.radius);
    case ShapeKind::Box: {
        const float r = roundingOf(std::min({ half.x, half.y, half.z }));
        return std::make_unique<hk::BoxShape>(hk::Vector4{ half.x - r, half.y - r, half.z - r, 0.0f }, r);
    }
    case ShapeKind::Capsule: return std::make_unique<hk::CapsuleShape>(top * -1.0f, top, shape.radius);
    case ShapeKind::Cylinder: {
        const float r = roundingOf(std::min(half.y, shape.radius));
        top.y -= r;
        return std::make_unique<hk::CylinderShape>(top * -1.0f, top, shape.radius - r, r);
    }
    case ShapeKind::ConvexHull: {
        if (!shape.hull || shape.hull->vertices.empty())
            return nullptr;
        if (shape.radius > 0.0f)
            return std::make_unique<HullShape>(*shape.hull, shape.radius, true);
        const ape::Vec3 &low = shape.hull->bounds.min, &high = shape.hull->bounds.max;
        const float r = roundingOf(0.5f * std::min({ high.x - low.x, high.y - low.y, high.z - low.z }));
        return std::make_unique<HullShape>(*shape.hull, r, false);
    }
    default: return nullptr;
    }
}

void ForEachClosestPoint(const Shape& a, const ape::Matrix34& frameA, const Shape& b, const ape::Matrix34& frameB,
                         float maxDistance, const std::function<void(const ClosestPoint& point)>& report)
{
    if (a.kind == ShapeKind::Compound || b.kind == ShapeKind::Compound) {
        ForEachPairOfParts(a, frameA, b, frameB, maxDistance,
                           [&](const Shape& partA, const ape::Matrix34& placedA, const Shape& partB,
                               const ape::Matrix34& placedB) {
                               ForEachClosestPoint(partA, placedA, partB, placedB, maxDistance, report);
                           });
        return;
    }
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

namespace {

// Two convex shapes that move towards each other in small, safe steps: they never go further than the gap
// between them allows at the greatest speed it can close with (conservative advancement).
class ConvexAdvance {
public:
    ConvexAdvance(const hk::ConvexShape& a, const Shape& ownerA, const ShapeSweep& sweepA, const hk::ConvexShape& b,
                  const Shape& ownerB, const ShapeSweep& sweepB, float accuracy)
        : m_a(a), m_b(b), m_ownerA(ownerA), m_ownerB(ownerB), m_sweepA(sweepA), m_sweepB(sweepB),
          m_travel{ sweepA.travel.x - sweepB.travel.x, sweepA.travel.y - sweepB.travel.y,
                    sweepA.travel.z - sweepB.travel.z, 0.0f },
          m_turn(sweepA.turn + sweepB.turn), m_accuracy(accuracy)
    {
        m_reach = std::sqrt(m_travel.x * m_travel.x + m_travel.y * m_travel.y + m_travel.z * m_travel.z) + m_turn
                + accuracy;
    }

    // Looks at the shapes at `fraction`. False when they are too far apart ever to meet.
    bool MoveTo(float fraction)
    {
        m_fraction = fraction;
        return ClosestOfConvexPair(m_a, ToHk(WorldFrame(m_ownerA, m_sweepA.frameAt(fraction))), m_b,
                                   ToHk(WorldFrame(m_ownerB, m_sweepB.frameAt(fraction))), m_reach, m_point);
    }
    // Goes on until they are `separation` apart; false when that does not happen before `end`.
    bool AdvanceTo(float separation, float end)
    {
        constexpr int kMaxSteps = 100;
        for (int step = 0; step < kMaxSteps; ++step) {
            const float gap = m_point.distance - separation;
            if (gap <= m_accuracy)
                return true;
            const float closing = Approach() + m_turn;
            if (closing * (end - m_fraction) < gap)
                return false;
            if (!MoveTo(m_fraction + gap / closing))
                return false;
        }
        return true;   // all but there
    }
    // Whether they really get as close as `separation` before `end`. The present normal alone doesn't tell: a
    // foot that rolls on to the next triangle of a flat floor comes nearer to that one's edge, but never below
    // the floor. Along a straight way the distance is a convex function, so its tangents never overshoot.
    bool GetsBelow(float separation, float end)
    {
        constexpr int kMaxSteps = 32;
        constexpr float kFine = 1e-5f;
        for (int step = 0; step < kMaxSteps; ++step) {
            const float gap = m_point.distance - separation;
            if (gap <= kFine)
                return true;
            const float closing = Approach() + m_turn;
            if (closing * (end - m_fraction) < gap)
                return false;
            if (!MoveTo(m_fraction + gap / closing))
                return false;
        }
        return true;
    }
    // How far they would get towards each other over the whole time, going by the present normal.
    float Approach() const
    {
        const ape::Vec3& n = m_point.normal;
        return -(m_travel.x * n.x + m_travel.y * n.y + m_travel.z * n.z);
    }
    float Fraction() const { return m_fraction; }
    const ClosestPoint& Point() const { return m_point; }

private:
    const hk::ConvexShape& m_a;
    const hk::ConvexShape& m_b;
    const Shape& m_ownerA;
    const Shape& m_ownerB;
    const ShapeSweep& m_sweepA;
    const ShapeSweep& m_sweepB;
    ape::Vec3 m_travel;   // of A as B sees it
    float m_turn;
    float m_accuracy;
    float m_reach = 0.0f;
    float m_fraction = 0.0f;
    ClosestPoint m_point;
};

// Only impacts before `end` count.
bool FindConvexImpact(ConvexAdvance& pair, const ImpactSettings& settings, float end, ShapeImpact& out)
{
    if (!pair.MoveTo(0.0f))
        return false;
    // (Within the accuracy counts as well: a shape that slides along another one keeps that gap.)
    if (pair.Point().distance <= settings.minSeparation + settings.accuracy) {
        const ClosestPoint start = pair.Point();
        const float deepest = std::min({ pair.Point().distance, settings.minSeparation, settings.startDepth })
                            - settings.minExtraDepth;
        if (pair.Approach() * end <= settings.minExtraDepth || !pair.GetsBelow(deepest, end))
            return false;
        out = { 0.0f, start };
        return true;
    }
    if (!pair.AdvanceTo(settings.separation, end))
        return false;
    const ShapeImpact impact{ pair.Fraction(), pair.Point() };
    if (!pair.AdvanceTo(settings.minSeparation, 1.0f))
        return false;
    out = impact;
    return true;
}

// The box around all places a shape gets to.
ape::Aabb WayOf(const Shape& shape, const ShapeSweep& sweep)
{
    const ape::Aabb a = shape.WorldBounds(sweep.frameAt(0.0f)), b = shape.WorldBounds(sweep.frameAt(1.0f));
    const float t = sweep.turn;
    return { { std::min(a.min.x, b.min.x) - t, std::min(a.min.y, b.min.y) - t, std::min(a.min.z, b.min.z) - t, 0.0f },
             { std::max(a.max.x, b.max.x) + t, std::max(a.max.y, b.max.y) + t, std::max(a.max.z, b.max.z) + t, 0.0f } };
}

bool Meet(const ape::Aabb& a, const ape::Aabb& b, float reach)
{
    return a.min.x - reach <= b.max.x && a.max.x + reach >= b.min.x && a.min.y - reach <= b.max.y
        && a.max.y + reach >= b.min.y && a.min.z - reach <= b.max.z && a.max.z + reach >= b.min.z;
}

} // namespace

bool FindImpact(const Shape& a, const ShapeSweep& sweepA, const Shape& b, const ShapeSweep& sweepB,
                const ImpactSettings& settings, ShapeImpact& out)
{
    if (a.kind == ShapeKind::Compound || b.kind == ShapeKind::Compound) {
        // The first impact of any two parts, which move with their owners.
        const bool splitA = a.kind == ShapeKind::Compound;
        const Shape& whole = splitA ? a : b;
        if (!whole.compound)
            return false;
        const ShapeSweep& sweep = splitA ? sweepA : sweepB;
        ShapeSweep sweepOfParts = sweep;
        if (whole.hasOffset)
            sweepOfParts.frameAt = [&](float fraction) { return WorldFrame(whole, sweep.frameAt(fraction)); };
        const ape::Aabb wayA = WayOf(a, sweepA), wayB = WayOf(b, sweepB);
        bool found = false;
        for (const Shape& part : whole.compound->parts) {
            const ape::Aabb way = WayOf(part, sweepOfParts);
            if (!Meet(way, splitA ? wayB : wayA, settings.accuracy))
                continue;
            ShapeImpact impact;
            if (!(splitA ? FindImpact(part, sweepOfParts, b, sweepB, settings, impact)
                         : FindImpact(a, sweepA, part, sweepOfParts, settings, impact))
                || (found && impact.fraction >= out.fraction))
                continue;
            out = impact;
            found = true;
        }
        return found;
    }
    if (a.kind == ShapeKind::Mesh) {
        ImpactSettings turned = settings;
        std::function<bool(uint32_t, uint32_t)> accepts;
        if (settings.accepts) {
            accepts = [&settings](uint32_t childOfB, uint32_t childOfA) { return (*settings.accepts)(childOfA, childOfB); };
            turned.accepts = &accepts;
        }
        if (b.kind == ShapeKind::Mesh || !FindImpact(b, sweepB, a, sweepA, turned, out))
            return false;
        const ClosestPoint found = out.point;   // the same from the other side
        out.point.position = found.PositionOnA();
        out.point.normal = { -found.normal.x, -found.normal.y, -found.normal.z, 0.0f };
        std::swap(out.point.keyA, out.point.keyB);
        return true;
    }
    if (settings.accepts && !(*settings.accepts)(a.filterInfo, b.filterInfo))
        return false;
    const std::unique_ptr<hk::ConvexShape> shapeA = MakeConvex(a);
    if (!shapeA)
        return false;
    if (b.kind != ShapeKind::Mesh) {
        const std::unique_ptr<hk::ConvexShape> shapeB = MakeConvex(b);
        if (!shapeB)
            return false;
        ConvexAdvance pair(*shapeA, a, sweepA, *shapeB, b, sweepB, settings.accuracy);
        return FindConvexImpact(pair, settings, 1.0f, out);
    }
    if (!b.mesh)
        return false;

    // The box around A's way, as the mesh sees it.
    hk::Aabb reach;
    for (const float fraction : { 0.0f, 1.0f }) {
        hk::Transform inMesh;
        inMesh.setMulInverseMul(ToHk(WorldFrame(b, sweepB.frameAt(fraction))),
                                ToHk(WorldFrame(a, sweepA.frameAt(fraction))));
        hk::Aabb box;
        shapeA->getAabb(inMesh, sweepA.turn + sweepB.turn + settings.accuracy + b.radius, box);
        if (fraction == 0.0f) {
            reach = box;
            continue;
        }
        reach.min = { std::min(reach.min.x, box.min.x), std::min(reach.min.y, box.min.y),
                      std::min(reach.min.z, box.min.z), 0.0f };
        reach.max = { std::max(reach.max.x, box.max.x), std::max(reach.max.y, box.max.y),
                      std::max(reach.max.z, box.max.z), 0.0f };
    }
    bool found = false;
    ForEachTriangleIn(*b.mesh, b.radius, reach, [&](const hk::TriangleShape& triangle, uint32_t key, size_t index) {
        if (settings.accepts && !b.mesh->filterInfos.empty() &&
            !(*settings.accepts)(a.filterInfo, b.mesh->filterInfos[index]))
            return;
        ConvexAdvance pair(*shapeA, a, sweepA, triangle, b, sweepB, settings.accuracy);
        ShapeImpact impact;
        if (!FindConvexImpact(pair, settings, found ? out.fraction : 1.0f, impact)
            || (found && impact.fraction >= out.fraction))
            return;
        out = impact;
        out.point.keyB = key;
        found = true;
    });
    return found;
}

} // namespace physics
} // namespace sly
