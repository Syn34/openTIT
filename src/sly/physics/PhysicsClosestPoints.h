// Closest points between two placed shapes (what the console's collision agents answer for
// hkpWorldObject queries), over the GSK search in middleware/havok/hkGsk.h.
#pragma once

#include "sly/physics/PhysicsWorld.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace hk {
class ConvexShape;
} // namespace hk

namespace sly {
namespace physics {

// A convex shape for the Havok routines, in its own frame (without `offset`); null for meshes, compounds and empty
// shapes. The edges of boxes, cylinders and hulls are rounded by up to `maxRounding`, as the convex radius does on the
// console; their faces stay where they are. A hull that has a radius of its own keeps that.
std::unique_ptr<hk::ConvexShape> MakeConvexShape(const Shape& shape, float maxRounding);
// The rounding the contacts use. It keeps resting shapes from overlapping in their cores, where the search for the
// closest points is slow and less sure. NOTE: the console's shapes come with a convex radius of their own, 0.05 for
// most.
constexpr float kContactRounding = 0.03f;
// That frame in the world, for an owner at `owner`.
ape::Matrix34 WorldFrame(const Shape& shape, const ape::Matrix34& owner);

// Calls `visit` for the parts of two shapes whose boxes are within `reach` of each other; a shape that is no
// compound is its own only part. Each part comes with the frame its offset counts from.
using PartPairVisit = std::function<void(const Shape& partA, const ape::Matrix34& frameA, const Shape& partB,
                                         const ape::Matrix34& frameB)>;
void ForEachPairOfParts(const Shape& a, const ape::Matrix34& frameA, const Shape& b, const ape::Matrix34& frameB,
                        float reach, const PartPairVisit& visit);

// The key of a hit on a shape that has no children (hkpShapeKey's invalid key).
constexpr uint32_t kNoTriangleKey = 0xFFFFFFFFu;

// Where two shapes are nearest to each other (hkpCdPoint).
struct ClosestPoint {
    ape::Vec3 position{ 0.0f, 0.0f, 0.0f, 0.0f };   // on B's surface
    ape::Vec3 normal{ 0.0f, 1.0f, 0.0f, 0.0f };     // unit, from B towards A
    float distance = 0.0f;                          // between the surfaces; negative while they overlap
    uint32_t keyA = kNoTriangleKey;                 // the triangle, when that side is a mesh
    uint32_t keyB = kNoTriangleKey;

    ape::Vec3 PositionOnA() const
    {
        return { position.x + normal.x * distance, position.y + normal.y * distance, position.z + normal.z * distance,
                 0.0f };
    }
};

// Reports the closest points of the pair that are less than `maxDistance` apart: one for two convex shapes,
// one per near triangle against a mesh. Two meshes, or a shape of kind None, have none.
void ForEachClosestPoint(const Shape& a, const ape::Matrix34& frameA, const Shape& b, const ape::Matrix34& frameB,
                         float maxDistance, const std::function<void(const ClosestPoint& point)>& report);

// The nearest of those points; false when the shapes are `maxDistance` or more apart.
bool FindClosestPoint(const Shape& a, const ape::Matrix34& frameA, const Shape& b, const ape::Matrix34& frameB,
                      float maxDistance, ClosestPoint& out);

// A shape on its way, over a stretch of time that is measured from 0 to 1.
struct ShapeSweep {
    std::function<ape::Matrix34(float fraction)> frameAt;   // the owner's frame
    ape::Vec3 travel{ 0.0f, 0.0f, 0.0f, 0.0f };             // how far its centre gets (in a straight line)
    float turn = 0.0f;   // no point of the shape gets further than this by the owner's turning
};

// What counts as an impact of two moving shapes. Separations are signed distances (negative: overlap).
struct ImpactSettings {
    float minSeparation = 0.0f;   // it is one when they would get this close ...
    float separation = 0.0f;      // ... and it is placed where they are this close: a bit before
    float accuracy = 0.001f;
    // Shapes that are that close from the start: how much further they would have to move into each other.
    float minExtraDepth = 0.0f;
    // How deep the shape is in the things around it from the start (<= 0): getting as deep in others is no impact.
    float startDepth = 0.0f;
    // Whether children with these filter words may meet (none: all may); see Shape::filterInfo.
    const std::function<bool(uint32_t childOfA, uint32_t childOfB)>* accepts = nullptr;
};
struct ShapeImpact {
    float fraction = 0.0f;
    ClosestPoint point;
};
// The first impact of the shapes (a mesh's triangles count one by one). False when there is none.
bool FindImpact(const Shape& a, const ShapeSweep& sweepA, const Shape& b, const ShapeSweep& sweepB,
                const ImpactSettings& settings, ShapeImpact& out);

} // namespace physics
} // namespace sly
