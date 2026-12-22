// hkcdGsk::rayCast: a ray against a convex hull that is only known by its support function, rounded by the
// shape's convex radius.
#pragma once
#include "middleware/havok/hkConvexShape.h"

namespace hk::gsk {

// Only a hit closer than output.hitFraction counts, and none when the ray starts inside.
bool castRayAtHull(const ConvexShape& hull, const Vector4& from, const Vector4& to, ShapeRayCastOutput& output);

// The same against the hull of `count` points, rounded by `radius`.
bool castRayAtPoints(const Vector4* points, int count, float radius, const Vector4& from, const Vector4& to,
                     ShapeRayCastOutput& output);

} // namespace hk::gsk
