// openTIT - Small math helpers of the game layer: quadratic roots, ballistic
// launch velocity, motion profiles, frame-rate independent smoothing,
// segment/plane intersection, polygon area and a spline search.
#pragma once

#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cmath>
#include <cstdint>

namespace ape::world { class ApeObj; class ApeSplineInstance; }
namespace agl { class AglMaterial; }

namespace sly {
namespace entity { class Entity; }
namespace physics { class Body; }

// 0x004A67E8: the world point under the normalised screen position
// `screen` (x, y in -1..1) of a camera at `camera` (looking down its -z
// axis, x axis mirrored as the renderer's view does) with vertical field
// of view `fovY` (radians), taken at the clip depth `depth` (the point
// (x * depth, y * depth, 0, depth) of the camera's clip space, no divide).
ape::Vec3 ScreenPointToWorld(const ape::Matrix34& camera, float fovY, float depth, const float screen[2]);

// Real roots of a*x^2 + b*x + c in ascending order; returns their count
// (0, 1 for a double root, or 2).
int SolveQuadratic(float a, float b, float c, float roots[2]);

// Initial velocity that carries a body from `from` to `to` in `time`
// seconds under the constant acceleration `gravity` (zero for time <= 0).
void LaunchVelocity(float time, ape::Vec3& out, const ape::Vec3& from, const ape::Vec3& to,
                    const ape::Vec3& gravity);

// Launch at a fixed elevation angle that lands on a (possibly moving)
// target. The flight time of each pass leads the target's position by its
// velocity for the next pass (one pass for a resting target).
struct LaunchAtAngleQuery {
    ape::Vec3 from{};            // +0x00
    ape::Vec3 to{};              // +0x10
    ape::Vec3 targetVelocity{};  // +0x20
    float angle = 0.0f;          // +0x30 elevation, radians
    float maxRange = 0.0f;       // +0x34 horizontal reach (0: unlimited)
    float gravity = 0.0f;        // +0x38 (its magnitude is used)
    uint32_t passes = 0;         // +0x3C

    LaunchAtAngleQuery() = default;
    // @func 0x0074CD20 LaunchAtAngleQuery::LaunchAtAngleQuery
    LaunchAtAngleQuery(const ape::Vec3& from_, const ape::Vec3& to_, const ape::Vec3& targetVelocity_,
                       float angle_, float maxRange_, float gravity_, uint32_t passes_)
        : from(from_), to(to_), targetVelocity(targetVelocity_), angle(angle_), maxRange(maxRange_),
          gravity(gravity_), passes(passes_) {}
};
// Direction of the launch (cos(angle) times the horizontal unit direction,
// sin(angle) up; multiply by `speed` for the velocity), its speed and the
// aimed point (clamped to the reach). False when the query has no passes or
// the angle is vertical.
bool LaunchAtAngle(const LaunchAtAngleQuery& query, ape::Vec3& direction, float& speed, ape::Vec3& aimPoint);

// Launch at a fixed speed at a target, both possibly moving: each pass aims
// at where the target will be (relative to the shooter's own motion) after
// the previous pass's flight time. Without gravity the shot flies straight;
// with gravity the low arc refines its elevation from the vertical speed
// the flight time needs, the high arc starts straight up and refines it from
// the higher root of the flight equation. A resting target and shooter get
// the closed-form arc in one pass.
struct LaunchAtSpeedQuery {
    ape::Vec3 from{};             // +0x00
    ape::Vec3 shooterVelocity{};  // +0x10
    ape::Vec3 target{};           // +0x20
    ape::Vec3 targetVelocity{};   // +0x30
    float speed = 0.0f;           // +0x40
    float gravity = 0.0f;         // +0x44 vertical acceleration (negative downwards, 0: none)
    uint32_t passes = 0;          // +0x48
    bool highArc = false;         // +0x4C

    LaunchAtSpeedQuery() = default;
    // @func 0x0074CCA8 LaunchAtSpeedQuery::LaunchAtSpeedQuery
    LaunchAtSpeedQuery(const ape::Vec3& from_, const ape::Vec3& shooterVelocity_, const ape::Vec3& target_,
                       const ape::Vec3& targetVelocity_, float speed_, float gravity_, uint32_t passes_,
                       bool highArc_)
        : from(from_), shooterVelocity(shooterVelocity_), target(target_), targetVelocity(targetVelocity_),
          speed(speed_), gravity(gravity_), passes(passes_), highArc(highArc_) {}
};
// The launch direction (unit; times `speed` gives the velocity) and the
// flight time. False when the target is out of reach (straight up when the
// query has no passes) (0x004A2690).
bool LaunchAtSpeed(const LaunchAtSpeedQuery& query, ape::Vec3& direction, float& flightTime);

// Euler angles (radians) of a unit quaternion: `z` from the asin of
// 2(xy + zw), `x` and `y` from atan2 (0x00757EC0). NOTE: the console's
// gimbal-lock branch compares |z| with pi, so it never runs; kept as is.
void QuatToEuler(const ape::Vec4& q, float& x, float& y, float& z);

// Steps a ballistic flight through the physics world (0x004A3190) and,
// optionally, lays a skinned preview object (an aim arc) along it.
struct TrajectoryQuery {
    ape::Vec3 from{};                       // +0x00 launch point
    ape::Vec3 velocity{};                   // +0x10 launch velocity
    ape::Vec3 gravity{};                    // +0x20 constant acceleration
    float maxTime = 0.0f;                   // +0x30 flight time to follow
    float timeStep = 0.1f;                  // +0x34 time covered by each ray
    uint32_t filterInfo = 0;                // +0x38 collision filter of the rays
    ape::world::ApeObj* preview = nullptr;  // +0x3C arc object to bend along the path (optional)
    bool skipCast = false;                  // +0x40 no rays: the flight runs to maxTime
    float capLength = 0.0f;                 // +0x44 path length kept in front of the arc's root
    uint32_t pad[2] = {};

    // @func 0x0074CDE0 TrajectoryQuery::TrajectoryQuery
    TrajectoryQuery() = default;
};
struct TrajectoryResult {
    enum : uint32_t { kFlag_Hit = 0x80000000u };
    uint32_t flags = 0;                     // +0x00
    ape::Vec3 hitNormal{};                  // +0x10 surface normal at the hit (the hit point is endPoint)
    void* hitBody = nullptr;                // +0x20 the physics::WorldObject hit
    ape::Vec3 endPoint{};                   // +0x30 where the flight stops
    float endTime = 0.0f;                   // +0x40 flight time to endPoint
};
// Casts one ray per timeStep along from + v t + g t^2 / 2 until something
// with a body (not on collision layer 16) is hit or maxTime is reached.
// With a preview object whose skeleton has at least three bones, bone 0
// (the object) is put on the path where capLength of flight is left behind
// it and the other bones follow the path back from the end point in equal
// time steps, each scaled by its segment length.
void TraceTrajectory(TrajectoryResult& out, const TrajectoryQuery& query);

// Direction `wanted` turned about the up axis so that its heading is at most
// `maxAngle` radians (clamped to [0, pi]) from the heading of `reference`;
// its pitch is kept. A zero angle takes the reference heading; degenerate
// (zero or vertical) inputs fall back to the other direction, or (0, 0, 1)
// when both are zero.
ape::Vec3 ClampHeadingToward(float maxAngle, const ape::Vec3& reference, const ape::Vec3& wanted);

// Distance fraction covered at time fraction t by a move that accelerates
// during the first `ramp` of the time, cruises, and decelerates during the
// last `ramp`.
float RampedMoveFraction(float t, float ramp);

// Smoothing factor `factor` (per 60 Hz frame) raised to the number of frames
// in dt (1..6), quantised to 1/400 steps. Factors outside (0.0025, 0.9975)
// are returned unchanged.
float DampFactor(float factor, float dt);
// Moves `from` towards `to` by `rate` per 60 Hz frame (dt aware).
float ApproachExp(float from, float to, float rate, float dt);
void ApproachExp2(float out[2], float rate, float dt, const float from[2], const float to[2]);
void ApproachExp3(ape::Vec3& out, float rate, float dt, const ape::Vec3& from, const ape::Vec3& to);
// Blend that keeps (1 - damped) of the way: from + (to - from) * (1 - DampFactor(keep, dt)).
float BlendKeep(float from, float to, float keep, float dt);

// Speed profile of a damped approach: top speed, speed on arrival and the
// time spent changing between them.
struct ApproachProfile {
    float maxSpeed = 0.0f;      // +0x00 0: no movement
    float arrivalSpeed = 0.0f;  // +0x04
    float rampTime = 0.0f;      // +0x08
};
// Moves `value` towards `target` for dt seconds: at top speed while far,
// then slowing down linearly to the arrival speed over the last rampTime
// seconds. Returns the new value; `velocity` (optional) gets the speed with
// its sign.
float ApproachWithProfile(float value, float target, float dt, const ApproachProfile& profile,
                          float* velocity);
// The same along the straight line from `from` to `to` (velocity is a
// vector, zero when there).
void ApproachWithProfile3(float dt, ape::Vec3& out, const ape::Vec3& from, const ape::Vec3& to,
                          const ApproachProfile& profile, ape::Vec3* velocity);

// Point where the segment a-b crosses the plane (n.p + w = 0); false when the
// segment is parallel to the plane.
bool SegmentPlaneIntersection(const ape::Vec4& plane, const ape::Vec3& a, const ape::Vec3& b, ape::Vec3& out);

// Orientation whose z axis is `forward`: the x axis is up x forward and the
// y axis completes the frame (translation untouched). When forward is
// vertical, the matrix's current x axis (or the unit x axis) is used as the
// reference instead of the world up.
void OrientAlong(const ape::Vec3& forward, ape::Matrix34& m);

// Fixed capacity ring of recent positions (storage owned by the caller).
struct Vec3History {
    ape::Vec3* begin = nullptr;
    ape::Vec3* end = nullptr;      // one past the storage
    ape::Vec3* write = nullptr;    // next slot to fill
    ape::Vec3* oldest = nullptr;
    uint32_t capacity = 0;
    uint32_t count = 0;
};
// Adds a sample (dropping the oldest when full) and returns the average.
void PushAndAverage(ape::Vec3& average, Vec3History& history, const ape::Vec3& sample);

// Squared distance between the segments a0-a1 and b0-b1.
float SegmentSegmentDistanceSq(const ape::Vec3& a0, const ape::Vec3& a1, const ape::Vec3& b0, const ape::Vec3& b1);
// True when the two segments come within `radius` of each other.
bool SegmentsWithin(float radius, const ape::Vec3& a0, const ape::Vec3& a1, const ape::Vec3& b0, const ape::Vec3& b1);

// Whether `from` can see `to`: a ray between their positions is cast and
// the first hit that matters decides. Hits on either entity and on
// collision layers 5, 6 and 16+ are ignored; level geometry blocks the
// view; another entity blocks it unless `seeThrough` accepts it. True
// when nothing is hit.
bool HasLineOfSight(entity::Entity* from, entity::Entity* to, bool (*seeThrough)(entity::Entity*));

// Sweeps `body` from the frame `from` towards `to` through the physics
// world: `reached` gets `from` moved as far as the body gets (all the way
// when free). True when something is in the way; false too when there is
// no motion (0x004A41C0).
bool SweepBodyTo(const physics::Body& body, const ape::Matrix34& from, const ape::Vec3& to, ape::Matrix34& reached);
// Casts the ray origin + dir * length against everything accepted by
// `filterInfo` (0: everything). True on a hit; `hitPoint` (optional) gets
// origin + dir * hit fraction (0x004A4CA0).
// NOTE: the console scales the unscaled direction by the fraction, so the
// point is only on the ray for unit lengths; kept as is.
bool CastRayFrom(const ape::Vec3& dir, const ape::Vec3& origin, float length, uint32_t filterInfo, ape::Vec3* hitPoint);
// The same, taking the nearest hit on collision layers 1-3 that does not
// belong to `ignore` (0x004A5000).
bool CastRayFromIgnoring(const ape::Vec3& dir, const ape::Vec3& origin, float length, ape::Vec3* hitPoint,
                         const entity::Entity* ignore);

// Signed area of a polygon in the XZ plane.
float PolygonAreaXZ(const ape::Vec3* points, uint32_t count);

// Triangulates a simple polygon in the XZ plane by ear clipping. The
// polygon repeats its first point at the end; three points per triangle
// are appended to `triangles`.
void TriangulatePolygonXZ(const ape::ApeTArray<ape::Vec3>& polygon, ape::ApeTArray<ape::Vec3>& triangles);
// Draws such triangles in world space with `material` in one colour,
// their texture mapped flat over the triangles' XZ bounds, into the
// frame's draw list (0x004A75A8). NOTE: the caller is not known.
void DrawTrianglesXZ(const ape::ApeTArray<ape::Vec3>& triangles, const uint8_t color[4], agl::AglMaterial* material);

// Spline instance named `nameHash` among `first`, its following siblings and
// all their descendants (depth first).
ape::world::ApeSplineInstance* FindSplineInHierarchy(ape::world::ApeObj* first, uint32_t nameHash);

// A fresh collision system group of the level's physics world, 0 without
// one (0x004A2560). Entities keep theirs as their "render id" (slots 25/26);
// the bodies of one group do not collide with each other.
uint32_t NewCollisionSystemGroup();

// Queues the draws of a fading geometry instance (0x004A783C): the object
// and its children as usual, and unless `alpha` is 255 a second pass in
// bucket 6 with `materials` (one per mesh part) at 255 - alpha, or without
// materials the built-in vertex colour materials (single or double sided
// like each part) tinted white with that alpha.
void QueueObjectFadeDraw(ape::world::ApeObj* object, agl::AglMaterial* const* materials, uint8_t alpha);

// Copies all four components of a vector (the w lane included); the
// out-of-line copy of the 16-byte vector assignment the character code uses.
// Works for ape::Vec3 (w = pad) and ape::Vec4 / ape::Quat alike.
// @func 0x0074BCD4 CopyVec4
template <typename V>
inline void CopyVec4(V& dst, const V& src)
{
    dst = src;
}

// Copies the rotation part of a transform (the three axes, xyz only); the
// translation and the w lanes of `dst` stay as they are.
// @func 0x0074BC88 CopyRotation
inline void CopyRotation(ape::Matrix34& dst, const ape::Matrix34& src)
{
    dst.xAxis.x = src.xAxis.x; dst.xAxis.y = src.xAxis.y; dst.xAxis.z = src.xAxis.z;
    dst.yAxis.x = src.yAxis.x; dst.yAxis.y = src.yAxis.y; dst.yAxis.z = src.yAxis.z;
    dst.zAxis.x = src.zAxis.x; dst.zAxis.y = src.zAxis.y; dst.zAxis.z = src.zAxis.z;
}

// Length of the xyz part of `v` in every lane (0 for a zero vector); the
// vector-register form of a length used by the movement code.
// @func 0x0074D828 LengthSplat
inline ape::Vec3 LengthSplat(const ape::Vec3& v)
{
    const float lengthSq = v.x * v.x + v.y * v.y + v.z * v.z;
    const float length = lengthSq > 0.0f ? std::sqrt(lengthSq) : 0.0f;
    return {length, length, length, length};
}

// Copies a 4-byte RGBA colour.
// @func 0x0074E218 CopyColor
inline void CopyColor(uint8_t dst[4], const uint8_t src[4])
{
    dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2]; dst[3] = src[3];
}

} // namespace sly
