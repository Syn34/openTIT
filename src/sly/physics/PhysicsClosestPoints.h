// Closest points between two placed shapes (what the console's collision agents answer for
// hkpWorldObject queries), over the GSK search in middleware/havok/hkGsk.h.
#pragma once

#include "sly/physics/PhysicsWorld.h"

#include <cstdint>
#include <functional>

namespace sly {
namespace physics {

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

} // namespace physics
} // namespace sly
