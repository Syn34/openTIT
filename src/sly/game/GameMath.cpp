// openTIT - Small math helpers of the game layer.
#include "sly/game/GameMath.h"
#include "ape/sys/ApeFrameClock.h"
#include "agl/gpu/GpuTypes.h"
#include "agl/AglDrawList.h"

#include "agl/AglDisplay.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeDrawObject.h"
#include "ape/world/ApeWorldHooks.h"
#include "ape/sys/ApeCallBuffer.h"
#include "ape/core/ApeSystem.h"
#include "agl/AglResources.h"
#include "sly/frame/FrameServices.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudHooks.h"
#include "sly/entity/Entity.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsWorld.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sly {

// @func 0x004A2560 NewRenderId
uint32_t NewCollisionSystemGroup()
{
    physics::World* world = physics::CurrentWorld();
    return world ? world->NewCollisionGroup() : 0;
}

// @func 0x004A25B0 SolveQuadratic
int SolveQuadratic(float a, float b, float c, float roots[2])
{
    const float discriminant = b * b - 4.0f * a * c;
    if (discriminant < 0.0f)
        return 0;
    const float center = b / (2.0f * a);
    const float spread = std::sqrt(discriminant) / (2.0f * a);
    if (std::fabs(spread) < 0.0001f) {
        roots[0] = -center;
        return 1;
    }
    roots[0] = spread - center;
    roots[1] = -center - spread;
    if (roots[1] < roots[0])
        std::swap(roots[0], roots[1]);
    return 2;
}

// @func 0x004A2690 LaunchAtSpeed
bool LaunchAtSpeed(const LaunchAtSpeedQuery& q, ape::Vec3& direction, float& flightTime)
{
    constexpr float kEpsilon = 1e-05f;
    auto nearlyZero = [](const ape::Vec3& v) {
        return std::fabs(v.x) < kEpsilon && std::fabs(v.y) < kEpsilon && std::fabs(v.z) < kEpsilon;
    };
    const bool resting = nearlyZero(q.targetVelocity) && nearlyZero(q.shooterVelocity);
    ape::Vec3 dir = {0.0f, 1.0f, 0.0f, 0.0f};   // console global 0x01164B60
    flightTime = 0.0f;
    float angle = 0.0f;   // elevation of the gravity passes

    for (uint32_t pass = 0; pass < q.passes; ++pass) {
        const float t = flightTime;
        const float dx = q.target.x + q.targetVelocity.x * t - q.shooterVelocity.x * t - q.from.x;
        const float dy = q.target.y + q.targetVelocity.y * t - q.shooterVelocity.y * t - q.from.y;
        const float dz = q.target.z + q.targetVelocity.z * t - q.shooterVelocity.z * t - q.from.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);

        if (q.gravity == 0.0f) {
            // Straight at the aimed point.
            flightTime = distance / q.speed;
            if (distance >= kEpsilon)
                dir = {dx / distance, dy / distance, dz / distance, 0.0f};
            if (resting) {
                direction = dir;
                return distance >= kEpsilon;
            }
            continue;
        }

        float hx = dx, hz = dz;
        const float horizontal = std::sqrt(dx * dx + dz * dz);
        if (horizontal >= kEpsilon) {
            hx /= horizontal;
            hz /= horizontal;
        }

        if (resting) {
            // tan(elevation) = (v^2 -+ sqrt(v^4 - g (g x^2 + 2 y v^2))) / (g x), g the drop.
            const float drop = -q.gravity;
            const float v2 = q.speed * q.speed;
            const float discriminant = v2 * v2 - drop * (drop * horizontal * horizontal + 2.0f * dy * v2);
            if (discriminant < 0.0f)
                return false;
            const float root = std::sqrt(discriminant);
            const float elevation = std::atan2(q.highArc ? v2 + root : v2 - root, drop * horizontal);
            const float c = ape::FastCos(elevation);
            const float s = ape::FastSin(elevation);
            if (std::fabs(c) >= kEpsilon) {
                flightTime = horizontal / (q.speed * c);
            } else {
                // Straight up or down: the time from the vertical motion alone.
                float roots[2] = {0.0f, 0.0f};
                const int count = SolveQuadratic(0.5f * q.gravity, s * q.speed, -dy, roots);
                // NOTE: the console reads a root even when there is none.
                flightTime = count > 0 ? roots[q.highArc ? count - 1 : 0] : 0.0f;
            }
            direction = {c * hx, s, c * hz, 0.0f};
            return true;
        }

        if (!q.highArc) {
            if (pass == 0) {
                flightTime = distance / q.speed;
                angle = distance >= kEpsilon ? std::asin(dy / distance) : 0.0f;
            }
            if (horizontal >= kEpsilon) {
                // The vertical speed this flight time needs, as an elevation.
                const float vertical = dy / flightTime - 0.5f * q.gravity * flightTime;
                if (std::fabs(vertical) <= q.speed) {
                    angle = std::asin(vertical / q.speed);
                } else {
                    if (pass >= q.passes - 1)
                        return false;
                    angle = std::asin(std::clamp(vertical / q.speed, -1.0f, 1.0f));
                }
                // The time to cover the horizontal distance at that elevation.
                const float across = std::max(flightTime * q.speed * ape::FastCos(angle), 0.01f);
                flightTime *= horizontal / across;
            }
        } else {
            if (pass == 0)
                angle = 1.5708f;
            const float vertical = q.speed * ape::FastSin(angle);
            const float discriminant = 2.0f * q.gravity * dy + vertical * vertical;
            if (discriminant < 0.0f)
                return false;
            const float apex = -vertical / q.gravity;
            const float spread = std::sqrt(discriminant) / q.gravity;
            const float t = std::max(apex - spread, apex + spread);
            const float across = horizontal / t;
            flightTime = t;
            angle = std::atan2(vertical, across);
            // The last pass rejects a shot that needs much more than the speed.
            if (pass >= q.passes - 1 && std::sqrt(across * across + vertical * vertical) / q.speed > 1.05f)
                return false;
        }
        const float c = ape::FastCos(angle);
        dir = {c * hx, ape::FastSin(angle), c * hz, 0.0f};
    }
    direction = dir;
    return true;
}

// @func 0x004A3068 LaunchVelocity
void LaunchVelocity(float time, ape::Vec3& out, const ape::Vec3& from, const ape::Vec3& to,
                    const ape::Vec3& gravity)
{
    if (!(time > 0.0f)) {
        out = ape::world::kWorldZero;
        return;
    }
    const float inv = 1.0f / time;
    const float halfT2 = 0.5f * time * time;
    out.x = ((to.x - from.x) - halfT2 * gravity.x) * inv;
    out.y = ((to.y - from.y) - halfT2 * gravity.y) * inv;
    out.z = ((to.z - from.z) - halfT2 * gravity.z) * inv;
}

// @func 0x004A2D78 LaunchAtAngle
bool LaunchAtAngle(const LaunchAtAngleQuery& query, ape::Vec3& direction, float& speed, ape::Vec3& aimPoint)
{
    if (query.passes == 0)
        return false;
    const float sinA = ape::FastSin(query.angle);
    const float cosA = ape::FastCos(query.angle);
    if (cosA == 0.0f)
        return false;
    const ape::Vec3& lead = query.targetVelocity;
    const bool targetMoves = std::fabs(lead.x) >= 1e-05f || std::fabs(lead.y) >= 1e-05f || std::fabs(lead.z) >= 1e-05f;
    const uint32_t passes = targetMoves ? query.passes : 1u;
    const float tanA = sinA / cosA;
    float flightTime = 0.0f;
    for (uint32_t pass = 0; pass < passes; ++pass) {
        aimPoint = {query.to.x + lead.x * flightTime, query.to.y + lead.y * flightTime,
                    query.to.z + lead.z * flightTime, 0.0f};
        const float rise = aimPoint.y - query.from.y;
        float dx = aimPoint.x - query.from.x;
        float dz = aimPoint.z - query.from.z;
        float distance = std::sqrt(dx * dx + dz * dz);
        if (query.maxRange > 0.0f && distance > query.maxRange) {
            const float inv = 1.0f / distance;
            aimPoint = {query.from.x + query.maxRange * dx * inv, query.from.y,
                        query.from.z + query.maxRange * dz * inv, 0.0f};
            distance = query.maxRange;
        }
        if (distance >= 1e-05f) {
            dx /= distance;
            dz /= distance;
        }
        // v^2 = g d^2 / (2 cos^2 (d tan - rise)).
        const float drop = distance * tanA - rise;
        const float denominator = cosA * cosA * drop * 2.0f;
        const float speedSq = denominator != 0.0f ? std::fabs(query.gravity) * distance * distance / denominator : -1.0f;
        speed = std::sqrt(std::fabs(speedSq));
        if (speed > 0.0f)
            flightTime = distance / (cosA * speed);
        direction = {cosA * dx, sinA, cosA * dz, 0.0f};
        // NOTE: the console clears the aimed point's height after every pass.
        aimPoint.y = 0.0f;
    }
    return true;
}

// @func 0x00106770 ClampHeadingToward
ape::Vec3 ClampHeadingToward(float maxAngle, const ape::Vec3& reference, const ape::Vec3& wanted)
{
    auto lengthSq = [](const ape::Vec3& v) { return v.z * v.z + v.x * v.x + v.y * v.y; };
    auto scaled = [](const ape::Vec3& v, float s) { return ape::Vec3{v.x * s, v.y * s, v.z * s, 0.0f}; };
    const float refLenSq = lengthSq(reference);
    const float wantLenSq = lengthSq(wanted);
    if (std::fabs(refLenSq) < 1e-05f) {
        if (std::fabs(wantLenSq) < 1e-05f)
            return {0.0f, 0.0f, 1.0f, 0.0f};
        return scaled(wanted, 1.0f / std::sqrt(wantLenSq));
    }
    const ape::Vec3 ref = scaled(reference, 1.0f / std::sqrt(refLenSq));
    if (std::fabs(wantLenSq) < 1e-05f)
        return ref;
    const float angle = std::max(std::min(maxAngle, 3.1415927f), 0.0f);
    const ape::Vec3 want = scaled(wanted, 1.0f / std::sqrt(wantLenSq));

    // Headings (horizontal unit directions).
    const float refFlatSq = ref.z * ref.z + ref.x * ref.x;
    if (std::fabs(refFlatSq) < 1e-05f)
        return want;
    const float refFlatInv = 1.0f / std::sqrt(refFlatSq);
    const ape::Vec3 refHeading{ref.x * refFlatInv, 0.0f, ref.z * refFlatInv, 0.0f};
    const float wantFlatSq = want.z * want.z + want.x * want.x;
    if (std::fabs(wantFlatSq) < 1e-05f)
        return want;
    const float wantFlatInv = 1.0f / std::sqrt(wantFlatSq);
    const ape::Vec3 wantHeading{want.x * wantFlatInv, 0.0f, want.z * wantFlatInv, 0.0f};

    // The wanted direction with the reference heading.
    const float flatLength = std::sqrt(want.x * want.x + want.z * want.z);
    const ape::Vec3 onReference{refHeading.x * flatLength, want.y, refHeading.z * flatLength, 0.0f};
    if (std::fabs(angle) < 1e-05f)
        return onReference;
    const float cosHeading =
        refHeading.z * wantHeading.z + refHeading.x * wantHeading.x + refHeading.y * wantHeading.y;
    if (cosHeading >= ape::FastCos(angle) || angle >= 3.1415927f)
        return want;
    // Turn the reference heading by the largest angle allowed, towards the wanted one.
    ape::Vec3 axis{refHeading.y * wantHeading.z - refHeading.z * wantHeading.y,
                   refHeading.z * wantHeading.x - refHeading.x * wantHeading.z,
                   refHeading.x * wantHeading.y - refHeading.y * wantHeading.x, 0.0f};
    axis = scaled(axis, 1.0f / std::sqrt(lengthSq(axis)));
    ape::Matrix34 turn;
    ape::MatrixAxisAngle(angle, turn, axis);
    const ape::Vec3& v = onReference;
    return {turn.xAxis.x * v.x + turn.yAxis.x * v.y + turn.zAxis.x * v.z,
            turn.xAxis.y * v.x + turn.yAxis.y * v.y + turn.zAxis.y * v.z,
            turn.xAxis.z * v.x + turn.yAxis.z * v.y + turn.zAxis.z * v.z, 0.0f};
}

// @func 0x004A57E8 RampedMoveFraction
float RampedMoveFraction(float t, float ramp)
{
    const float cruise = 1.0f - ramp;
    if (t < ramp)
        return (0.5f * t * t) / (ramp * cruise);
    if (t > cruise) {
        const float rest = 1.0f - t;
        return 1.0f - (rest * 0.5f * rest) / (ramp * cruise);
    }
    return (t - 0.5f * ramp) / cruise;
}

// The console reads a 400 x 6 table holding (i / 400)^frames; the power is
// computed directly here.
// @func 0x004A8320 DampFactor
float DampFactor(float factor, float dt)
{
    if (factor < 0.0025f || factor > 0.9975f)
        return factor;
    const float quantised = float(int(factor * 400.0f)) / 400.0f;
    // PC: above 60 frames a second a frame is a part of one of the console's.
    if (const float share = ape::FrameShare(); share < 1.0f)
        return std::pow(quantised, std::min(std::max(dt * 60.0f, share), 6.0f));
    const int frames = std::min(std::max(int(dt * 60.0f + 0.5f), 1), 6);
    return std::pow(quantised, float(frames));
}

// @func 0x004A83D8 ApproachExp
float ApproachExp(float from, float to, float rate, float dt)
{
    const float keep = DampFactor(1.0f - rate, dt);
    return (to - from) * (1.0f - keep) + from;
}

// @func 0x004A84A8 ApproachExp2
void ApproachExp2(float out[2], float rate, float dt, const float from[2], const float to[2])
{
    const float move = 1.0f - DampFactor(1.0f - rate, dt);
    out[0] = (to[0] - from[0]) * move + from[0];
    out[1] = (to[1] - from[1]) * move + from[1];
}

// @func 0x004A8598 ApproachExp3
void ApproachExp3(ape::Vec3& out, float rate, float dt, const ape::Vec3& from, const ape::Vec3& to)
{
    const float move = 1.0f - DampFactor(1.0f - rate, dt);
    out.x = (to.x - from.x) * move + from.x;
    out.y = (to.y - from.y) * move + from.y;
    out.z = (to.z - from.z) * move + from.z;
}

// @func 0x004A86A0 BlendKeep
float BlendKeep(float from, float to, float keep, float dt)
{
    return (to - from) * (1.0f - DampFactor(keep, dt)) + from;
}

// @func 0x004A6C50 SegmentPlaneIntersection
bool SegmentPlaneIntersection(const ape::Vec4& plane, const ape::Vec3& a, const ape::Vec3& b, ape::Vec3& out)
{
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    const float denom = plane.x * dx + plane.y * dy + plane.z * dz;
    if (std::fabs(denom) < 1e-5f)
        return false;
    const float s = (plane.x * a.x + plane.y * a.y + plane.z * a.z + plane.w) / denom;
    out.x = a.x - s * dx;
    out.y = a.y - s * dy;
    out.z = a.z - s * dz;
    return true;
}

// Closest points of two segments with the parameters clamped to [0, 1].
// @func 0x004A44C8 SegmentSegmentDistanceSq
float SegmentSegmentDistanceSq(const ape::Vec3& a0, const ape::Vec3& a1, const ape::Vec3& b0, const ape::Vec3& b1)
{
    constexpr float kSmall = 1e-5f;
    const float ux = a1.x - a0.x, uy = a1.y - a0.y, uz = a1.z - a0.z;
    const float vx = b1.x - b0.x, vy = b1.y - b0.y, vz = b1.z - b0.z;
    const float wx = a0.x - b0.x, wy = a0.y - b0.y, wz = a0.z - b0.z;
    const float a = ux * ux + uy * uy + uz * uz;
    const float b = ux * vx + uy * vy + uz * vz;
    const float c = vx * vx + vy * vy + vz * vz;
    const float d = ux * wx + uy * wy + uz * wz;
    const float e = vx * wx + vy * wy + vz * wz;
    const float denom = a * c - b * b;

    float sN, sD = denom, tN, tD = c;
    if (denom < kSmall) {
        // Parallel: take the start of the first segment.
        sN = 0.0f;
        sD = 1.0f;
        tN = e;
    } else {
        sN = b * e - c * d;
        tN = a * e - b * d;
        if (sN < 0.0f) {
            sN = 0.0f;
            tN = e;
        } else if (sN > sD) {
            sN = sD;
            tN = e + b;
        } else {
            tD = denom;
        }
    }
    if (tN < 0.0f) {
        tN = 0.0f;
        if (-d < 0.0f) {
            sN = 0.0f;
        } else if (-d > a) {
            sN = sD;
        } else {
            sN = -d;
            sD = a;
        }
    } else if (tN > tD) {
        tN = tD;
        if (b - d < 0.0f) {
            sN = 0.0f;
        } else if (b - d > a) {
            sN = sD;
        } else {
            sN = b - d;
            sD = a;
        }
    }
    const float sc = std::fabs(sN) < kSmall ? 0.0f : sN / sD;
    const float tc = std::fabs(tN) < kSmall ? 0.0f : tN / tD;
    const float dx = wx + sc * ux - tc * vx;
    const float dy = wy + sc * uy - tc * vy;
    const float dz = wz + sc * uz - tc * vz;
    return dx * dx + dy * dy + dz * dz;
}

// @func 0x004A4704 SegmentsWithin
bool SegmentsWithin(float radius, const ape::Vec3& a0, const ape::Vec3& a1, const ape::Vec3& b0, const ape::Vec3& b1)
{
    return SegmentSegmentDistanceSq(a0, a1, b0, b1) <= radius * radius;
}

// @func 0x004A4780 HasLineOfSight
bool HasLineOfSight(entity::Entity* from, entity::Entity* to, bool (*seeThrough)(entity::Entity*))
{
    // NOTE: the console collects up to eight hits in no particular order
    // and stops at the first one that is not ignored.
    physics::RayHit hits[8];
    const int count = physics::CastRayAll(from->transform.translation, to->transform.translation, hits, 8);
    for (int i = 0; i < count; ++i) {
        const uint32_t layer = hits[i].collisionLayer;
        if (layer >= 16 || layer == 5 || layer == 6)
            continue;
        entity::Entity* hitEntity = hits[i].entity;
        if (hitEntity == from || hitEntity == to)
            continue;
        if (!hitEntity)
            return false;
        return seeThrough ? seeThrough(hitEntity) : false;
    }
    return true;
}

// @func 0x004A41C0 SweepBodyTo
bool SweepBodyTo(const physics::Body& body, const ape::Matrix34& from, const ape::Vec3& to, ape::Matrix34& reached)
{
    reached = from;
    reached.translation = {to.x, to.y, to.z, from.translation.pad};
    if (ape::Matrix34Equal(1e-05f, from, reached))
        return false;
    // NOTE: the console casts in the body's own world; the port has one.
    physics::World* world = physics::CurrentWorld();
    const float fraction = world ? world->LinearCast(body, from, to) : 1.0f;
    if (fraction >= 1.0f)
        return false;
    reached.translation.x = from.translation.x + (to.x - from.translation.x) * fraction;
    reached.translation.y = from.translation.y + (to.y - from.translation.y) * fraction;
    reached.translation.z = from.translation.z + (to.z - from.translation.z) * fraction;
    return true;
}

namespace {
ape::Vec3 RayEnd(const ape::Vec3& origin, const ape::Vec3& dir, float t)
{
    return {origin.x + dir.x * t, origin.y + dir.y * t, origin.z + dir.z * t, 0.0f};
}
} // namespace

// @func 0x004A4CA0 CastRayFrom
bool CastRayFrom(const ape::Vec3& dir, const ape::Vec3& origin, float length, uint32_t filterInfo, ape::Vec3* hitPoint)
{
    // NOTE: the console takes an optional physics world (default: the
    // game's); the port has a single world.
    physics::RayHit hit;
    if (!physics::CastRayClosest(origin, RayEnd(origin, dir, length), filterInfo, hit))
        return false;
    if (hitPoint)
        *hitPoint = RayEnd(origin, dir, hit.fraction);
    return true;
}

// @func 0x004A5000 CastRayFromIgnoring
bool CastRayFromIgnoring(const ape::Vec3& dir, const ape::Vec3& origin, float length, ape::Vec3* hitPoint,
                         const entity::Entity* ignore)
{
    physics::RayHit hits[8];
    const int count = physics::CastRayAll(origin, RayEnd(origin, dir, length), hits, 8);
    for (int i = 0; i < count; ++i) {
        const uint32_t layer = hits[i].collisionLayer;
        if (layer == 0 || layer > 3)
            continue;
        if (ignore && hits[i].entity == ignore)
            continue;
        if (hitPoint)
            *hitPoint = RayEnd(origin, dir, hits[i].fraction);
        return true;
    }
    return false;
}

namespace {
ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x * inv, v.y * inv, v.z * inv, 0.0f};
}
bool IsFiniteVec(const ape::Vec3& v)
{
    return std::fabs(v.x - v.x) < 1e-5f && std::fabs(v.y - v.y) < 1e-5f && std::fabs(v.z - v.z) < 1e-5f;
}
} // namespace

// @func 0x004A54F8 OrientAlong
void OrientAlong(const ape::Vec3& forward, ape::Matrix34& m)
{
    static const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};
    // NOTE: the console falls back to a global (0x01164B50) assumed to be
    // the unit x axis.
    static const ape::Vec3 kUnitX = {1.0f, 0.0f, 0.0f, 0.0f};
    const float upDot = forward.x * kUp.x + forward.y * kUp.y + forward.z * kUp.z;
    const ape::Vec3 dir = {forward.x, forward.y, forward.z, 0.0f};
    if (std::fabs(std::fabs(upDot) - 1.0f) < 1e-5f || std::fabs(upDot + 1.0f) < 1e-5f) {
        const ape::Vec3 reference = IsFiniteVec(m.xAxis) ? m.xAxis : kUnitX;
        m.yAxis = Normalized(Cross(dir, reference));
        m.zAxis = dir;
        m.xAxis = Normalized(Cross(m.yAxis, m.zAxis));
    } else {
        m.xAxis = Normalized(Cross(kUp, dir));
        m.yAxis = Normalized(Cross(dir, m.xAxis));
        m.zAxis = dir;
    }
}

// @func 0x004A69C0 PushAndAverage
void PushAndAverage(ape::Vec3& average, Vec3History& history, const ape::Vec3& sample)
{
    auto advance = [&history](ape::Vec3* p) { return p + 1 < history.end ? p + 1 : history.begin; };
    if (history.count == history.capacity) {
        --history.count;
        history.oldest = advance(history.oldest);
    }
    if (history.count != history.capacity) {
        ++history.count;
        ape::Vec3* slot = history.write;
        history.write = advance(slot);
        if (slot)
            *slot = {sample.x, sample.y, sample.z, slot->pad};
    }
    average = ape::world::kWorldZero;
    float samples = 0.0f;
    if (history.count) {
        ape::Vec3* p = history.oldest;
        do {
            average.x += p->x;
            average.y += p->y;
            average.z += p->z;
            samples += 1.0f;
            p = advance(p);
        } while (p != history.write);
    }
    if (samples > 1.0f) {
        const float inv = 1.0f / samples;
        average.x *= inv;
        average.y *= inv;
        average.z *= inv;
    }
}

// @func 0x004A7130 PolygonAreaXZ
float PolygonAreaXZ(const ape::Vec3* points, uint32_t count)
{
    float sum = 0.0f;
    uint32_t previous = count - 1;
    for (uint32_t i = 0; i < count; ++i) {
        sum += points[previous].x * points[i].z - points[i].x * points[previous].z;
        previous = i;
    }
    return sum * 0.5f;
}

namespace {

// Whether corner (u, v, w) of the remaining polygon can be cut off: it is
// convex (counter-clockwise in XZ) and no other remaining point lies inside.
// @func 0x004A6F40 IsPolygonEar
bool IsPolygonEar(const ape::Vec3* points, int u, int v, int w, int count, const int* order)
{
    const ape::Vec3& a = points[order[u]];
    const ape::Vec3& b = points[order[v]];
    const ape::Vec3& c = points[order[w]];
    if ((b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x) < 1e-6f)
        return false;
    for (int i = 0; i < count; ++i) {
        if (i == u || i == v || i == w)
            continue;
        const ape::Vec3& p = points[order[i]];
        if ((c.x - b.x) * (p.z - b.z) - (c.z - b.z) * (p.x - b.x) >= 0.0f &&
            (a.x - c.x) * (p.z - c.z) - (a.z - c.z) * (p.x - c.x) >= 0.0f &&
            (p.z - a.z) * (b.x - a.x) - (p.x - a.x) * (b.z - a.z) >= 0.0f)
            return false;
    }
    return true;
}

} // namespace

// @func 0x004A71D0 TriangulatePolygonXZ
void TriangulatePolygonXZ(const ape::ApeTArray<ape::Vec3>& polygon, ape::ApeTArray<ape::Vec3>& triangles)
{
    int remaining = int(polygon.Count()) - 1;   // the closing point is not used
    if (remaining <= 2)
        return;
    const ape::Vec3* points = polygon.Data();
    std::vector<int> order(static_cast<size_t>(remaining));
    // Walk the points counter-clockwise.
    if (PolygonAreaXZ(points, polygon.Count()) > 0.0f) {
        for (int i = 0; i < remaining; ++i)
            order[size_t(i)] = i;
    } else {
        for (int i = 0; i < remaining; ++i)
            order[size_t(i)] = remaining - 1 - i;
    }

    int attempts = 2 * remaining;   // guards against bad (self-intersecting) input
    int v = remaining - 1;
    while (remaining > 2) {
        if (attempts-- <= 0)
            return;
        int u = v;
        if (u >= remaining)
            u = 0;
        v = u + 1;
        if (v >= remaining)
            v = 0;
        int w = v + 1;
        if (w >= remaining)
            w = 0;
        if (IsPolygonEar(points, u, v, w, remaining, order.data())) {
            triangles.PushBack(points[order[size_t(u)]]);
            triangles.PushBack(points[order[size_t(v)]]);
            triangles.PushBack(points[order[size_t(w)]]);
            order.erase(order.begin() + v);
            --remaining;
            attempts = 2 * remaining;
        }
    }
}

// @func 0x004A21F8 FindSplineInHierarchy
ape::world::ApeSplineInstance* FindSplineInHierarchy(ape::world::ApeObj* first, uint32_t nameHash)
{
    if (!first || !nameHash)
        return nullptr;
    for (ape::world::ApeObj* obj = first; obj; obj = obj->GetNextSibling()) {
        if (obj->GetType() == ape::world::kObjType_SplineInstance && obj->GetNameHash() == nameHash)
            return static_cast<ape::world::ApeSplineInstance*>(obj);
        if (auto* found = FindSplineInHierarchy(obj->GetFirstChild(), nameHash))
            return found;
    }
    return nullptr;
}

// @func 0x004A8778 ApproachWithProfile
// Works backwards from the arrival: the distance left decides how long the
// rest of the move takes, dt is taken off that time and the distance left
// at the new time is the result.
float ApproachWithProfile(float value, float target, float dt, const ApproachProfile& profile,
                          float* velocity)
{
    const float vmax = profile.maxSpeed;
    if (vmax == 0.0f) {
        if (velocity)
            *velocity = 0.0f;
        return value;
    }
    const bool below = value - target < 0.0f;
    float distance = std::fabs(value - target);
    const float v0 = profile.arrivalSpeed;
    const float ramp = profile.rampTime;

    float left = 0.0f;
    float speed = v0;
    const float rampDistance = (v0 + vmax) * ramp * 0.5f;
    bool cruising = false;
    if (distance >= rampDistance) {
        const float cruiseTime = (distance - rampDistance) / vmax;
        if (dt <= cruiseTime) {
            left = distance - vmax * dt;
            speed = vmax;
            cruising = true;
        } else {
            dt -= cruiseTime;
            distance = rampDistance;
        }
    }
    if (!cruising) {
        // Time t before arrival with v0*t + k*t^2 = distance, k = (vmax - v0) / (2 ramp).
        const float k = (vmax - v0) / (ramp * 2.0f);
        const float disc = v0 * v0 - k * 4.0f * -distance;
        float timeLeft = 0.0f;   // NOTE: uninitialised on the console without a root
        if (disc >= 0.0f) {
            const float half = std::sqrt(disc) / (k * 2.0f);
            const float centre = v0 / (k * 2.0f);
            if (std::fabs(half) < 1e-4f)
                timeLeft = -centre;
            else
                timeLeft = std::max(half - centre, -centre - half);
        }
        const float remaining = timeLeft - dt;
        if (remaining > 0.0f) {
            const float gained = (vmax - v0) * remaining;
            left = v0 * remaining + (gained * remaining) / (ramp * 2.0f);
            speed = v0 + gained / ramp;
        }
    }
    if (below) {
        if (velocity)
            *velocity = speed;
        return target - left;
    }
    if (velocity)
        *velocity = -speed;
    return target + left;
}

// @func 0x004A8950 ApproachWithProfile3
void ApproachWithProfile3(float dt, ape::Vec3& out, const ape::Vec3& from, const ape::Vec3& to,
                          const ApproachProfile& profile, ape::Vec3* velocity)
{
    const float dx = to.x - from.x, dy = to.y - from.y, dz = to.z - from.z;
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (distance > 1e-5f) {
        float speed = 0.0f;
        const float covered = ApproachWithProfile(0.0f, distance, dt, profile, &speed);
        if (velocity) {
            const float s = speed / distance;
            *velocity = {dx * s, dy * s, dz * s, velocity->pad};
        }
        const float f = covered / distance;
        out.x = dx * f + from.x;
        out.y = dy * f + from.y;
        out.z = dz * f + from.z;
    } else {
        if (velocity)
            *velocity = {0.0f, 0.0f, 0.0f, velocity->pad};
        out.x = to.x;
        out.y = to.y;
        out.z = to.z;
    }
}

// @func 0x004A67E8 ScreenPointToWorld
ape::Vec3 ScreenPointToWorld(const ape::Matrix34& camera, float fovY, float depth, const float screen[2])
{
    ape::Matrix44 projection;
    ape::MatrixPerspectiveFov(fovY, agl::GetDisplaySettings().aspect, depth, depth + 1000.0f, projection);
    // The camera frame as a 4x4 matrix, x and z axes flipped.
    ape::Matrix44 frame;
    frame.rows[0] = {-camera.xAxis.x, -camera.xAxis.y, -camera.xAxis.z, -0.0f};
    frame.rows[1] = {camera.yAxis.x, camera.yAxis.y, camera.yAxis.z, 0.0f};
    frame.rows[2] = {-camera.zAxis.x, -camera.zAxis.y, -camera.zAxis.z, -0.0f};
    frame.rows[3] = {camera.translation.x, camera.translation.y, camera.translation.z, 1.0f};
    ape::Matrix44 view;
    ape::Matrix44SetInverse(view, frame);
    ape::Matrix44 viewProjection;
    ape::Matrix44Mul(viewProjection, view, projection);
    ape::Matrix44 unproject;
    ape::Matrix44SetInverse(unproject, viewProjection);
    const ape::Vec4 clip = {screen[0] * depth, screen[1] * depth, 0.0f, depth};
    ape::Vec4 world;
    ape::Vec4MulMatrix44(world, clip, unproject);
    return {world.x, world.y, world.z, 0.0f};
}

// @func 0x004A783C QueueObjectFadeDraw
void QueueObjectFadeDraw(ape::world::ApeObj* object, agl::AglMaterial* const* materials, uint8_t alpha)
{
    hud::HudQueueObjectDraw2(object, true);
    if (alpha == 0xFF)
        return;
    FrameBufferPair* buffers = g_game ? g_game->openPassBuffers : nullptr;
    if (!buffers || !buffers->current)
        return;
    ape::ApeCallBuffer* calls = buffers->current;
    auto* renderObj = static_cast<ape::world::ApeRenderObj*>(object);
    auto* def = static_cast<ape::world::ApeGeomDef*>(object->GetDef());
    if (!def || !def->m_lods[0].mesh)
        return;
    // In stereo the second LOD of a skinned object gives the part layout.
    // NOTE: the draw itself still asks for LOD 0.
    int lodIndex = 0;
    if (ape::g_engineConfig.field_022 && object->GetSkeleton() && def->m_lodCount > 1)
        lodIndex = 1;
    ape::world::AglMesh* mesh = def->m_lods[lodIndex].mesh;
    const auto& hooks = ape::world::g_worldRenderHooks;
    const uint8_t partCount = uint8_t(hooks.getMeshPartCount(mesh));

    ape::world::ApeDrawRequest request;
    request.obj = renderObj;
    request.bucket = 6;
    request.flags = 0xFFFFFFFFu;
    request.lod = 0;
    request.alpha = 0xFF;
    request.materialMode = partCount;
    request.extraSize = 0;
    auto** parts = static_cast<agl::AglMaterial**>(calls->AllocData(partCount * sizeof(agl::AglMaterial*)));
    request.materials = parts;
    if (materials) {
        request.alpha = uint8_t(0xFF - alpha);
        for (uint8_t i = 0; i < partCount; ++i)
            parts[i] = materials[i];
    } else {
        agl::AglMaterial* singleSided = agl::GetBuiltinMaterial(0);
        agl::AglMaterial* doubleSided = agl::GetBuiltinMaterial(1);
        auto* topology = reinterpret_cast<agl::AglTopology*>(mesh);
        for (uint8_t i = 0; i < partCount; ++i) {
            const agl::AglMaterial* own = topology->meshes[i].material;
            agl::AglMaterial* replacement = nullptr;
            if (singleSided && own->cullFrontFace == singleSided->cullFrontFace)
                replacement = singleSided;
            if (doubleSided && own->cullFrontFace == doubleSided->cullFrontFace)
                replacement = doubleSided;
            parts[i] = replacement;
        }
        const uint8_t* white = ape::world::g_defaultObjectColor;
        request.extraData[0] = white[0];
        request.extraData[1] = white[1];
        request.extraData[2] = white[2];
        request.extraData[3] = uint8_t(0xFF - alpha);
        request.extraSize = 4;
    }
    calls->PushWithData(&ape::world::DrawRequestCallback, &request, sizeof(request));
}

// @func 0x004A75A8 DrawTrianglesXZ
void DrawTrianglesXZ(const ape::ApeTArray<ape::Vec3>& triangles, const uint8_t color[4], agl::AglMaterial* material)
{
    const uint16_t count = triangles.Count();
    if (!material || count == 0)
        return;
    float minX = triangles[0].x, maxX = minX, minZ = triangles[0].z, maxZ = minZ;
    for (const ape::Vec3& p : triangles) {
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
        minZ = std::min(minZ, p.z);
        maxZ = std::max(maxZ, p.z);
    }
    if (!g_game || !g_game->frameRing || !g_game->frameRing->current)
        return;
    agl::AglDrawList& list = *g_game->frameRing->current;
    list.SetMaterial(material, 0);
    list.SetWorldMatrix(ape::world::kWorldIdentity, 0);   // console global 0x01164BD0
    agl::AglDrawPrimitive primitive;
    list.AllocPrimitive(&primitive, uint8_t(agl::gpu::PrimitiveType::Triangles), count, 0);
    const float width = maxX - minX, depth = maxZ - minZ;
    agl::AglDrawVertex* out = primitive.vertices;
    for (const ape::Vec3& p : triangles) {
        out->position[0] = p.x;
        out->position[1] = p.y;
        out->position[2] = p.z;
        out->uv[0] = (p.x - minX) / width;
        out->uv[1] = (p.z - minZ) / depth;
        for (int c = 0; c < 4; ++c)
            out->color[c] = color[c];
        ++out;
    }
    list.EndPrimitive();
}

namespace {
ape::Vec3 FlightPoint(const TrajectoryQuery& q, float t)
{
    const float h = 0.5f * t * t;
    return {q.from.x + q.velocity.x * t + q.gravity.x * h, q.from.y + q.velocity.y * t + q.gravity.y * h,
            q.from.z + q.velocity.z * t + q.gravity.z * h, 0.0f};
}
ape::Vec3 TrajSub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
float TrajLength(const ape::Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
ape::Vec3 TrajCross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
ape::Vec3 TrajScale(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
float TrajDot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// `frame` expressed in the rigid frame `parent`.
ape::Matrix34 RelativeTo(const ape::Matrix34& parent, const ape::Matrix34& frame)
{
    auto toLocal = [&](const ape::Vec3& v) {
        return ape::Vec3{TrajDot(v, parent.xAxis), TrajDot(v, parent.yAxis), TrajDot(v, parent.zAxis), 0.0f};
    };
    ape::Matrix34 out;
    out.xAxis = toLocal(frame.xAxis);
    out.yAxis = toLocal(frame.yAxis);
    out.zAxis = toLocal(frame.zAxis);
    out.translation = toLocal(TrajSub(frame.translation, parent.translation));
    return out;
}

void BendPreviewAlong(const TrajectoryResult& out, const TrajectoryQuery& q)
{
    ape::world::ApeSkeleton* skeleton = q.preview->GetSkeleton();
    if (!skeleton)
        return;
    const uint32_t boneCount = skeleton->numBones;
    if (boneCount < 3)
        return;
    constexpr float kEpsilon = 1e-05f;
    // NOTE: the two reference axes are runtime-initialised constants on the
    // console; world up and world z are assumed.
    const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};
    const ape::Vec3 kFallback = {0.0f, 0.0f, 1.0f, 0.0f};

    // Default frame: across and along the chord of the flight.
    ape::Vec3 side, along;
    const ape::Vec3 chord = TrajSub(out.endPoint, q.from);
    const float chordLength = TrajLength(chord);
    if (chordLength >= kEpsilon) {
        along = TrajScale(chord, 1.0f / chordLength);
        ape::Vec3 c = TrajCross(kUp, along);
        float l = TrajLength(c);
        if (l < kEpsilon) {
            c = TrajCross(TrajCross(along, kFallback), along);
            l = TrajLength(c);
        }
        side = TrajScale(c, 1.0f / l);
    } else {
        const ape::Matrix34& world = q.preview->GetWorld();
        side = world.xAxis;
        along = world.zAxis;
    }

    // The root stays capLength (of flight) behind the end of the arc.
    const float speed = TrajLength(q.velocity);
    float rootTime = out.endTime;
    if (speed * out.endTime > q.capLength)
        rootTime = q.capLength / speed;
    const uint32_t segments = boneCount - 1;
    const float step = (out.endTime - rootTime) / static_cast<float>(segments);

    std::vector<ape::Matrix34> frames(segments);
    std::vector<float> lengths(segments);
    ape::Vec3 previous = out.endPoint;
    float t = out.endTime;
    for (uint32_t i = 0; i < segments; ++i) {
        t -= step;
        const ape::Vec3 point = FlightPoint(q, t);
        const ape::Vec3 toPrevious = TrajSub(previous, point);
        const float length = TrajLength(toPrevious);
        ape::Vec3 z = along;
        if (length >= kEpsilon)
            z = TrajScale(toPrevious, 1.0f / length);
        // Walking back from the end: the last bone, the arrow's head, comes first.
        const uint32_t bone = segments - 1 - i;
        ape::Matrix34& f = frames[bone];
        f.xAxis = side;
        f.zAxis = z;
        f.yAxis = TrajCross(z, side);
        f.translation = previous;
        lengths[bone] = length;
        previous = point;
    }

    ape::Matrix34 root;
    ape::Matrix34FromRotationTranslation(root, frames[0], FlightPoint(q, rootTime));
    q.preview->SetLocal(root);
    q.preview->MarkDirty();

    // Bones 1.. take the frames, each relative to the one before.
    ape::Matrix34 parent = root;
    for (uint32_t i = 0; i < segments; ++i) {
        ape::world::ApeSkeletonBone& bone = skeleton->bones[i + 1];
        *bone.local = RelativeTo(parent, frames[i]);
        *bone.scale = {lengths[i], lengths[i], lengths[i], 0.0f};
        parent = frames[i];
    }
    skeleton->flags |= ape::world::kSkelFlag_Dirty;
    q.preview->MarkDirty();
}
} // namespace

// @func 0x004A3190 TraceTrajectory
void TraceTrajectory(TrajectoryResult& out, const TrajectoryQuery& q)
{
    out.flags &= ~TrajectoryResult::kFlag_Hit;
    out.hitNormal = ape::world::kWorldZero;
    float endTime = q.maxTime;
    if (!q.skipCast) {
        out.endTime = 0.0f;
        float t = 0.0f;
        while (!(out.flags & TrajectoryResult::kFlag_Hit) && t < q.maxTime) {
            const float next = std::min(t + q.timeStep, q.maxTime);
            const ape::Vec3 a = FlightPoint(q, t);
            const ape::Vec3 b = FlightPoint(q, next);
            physics::RayHit hits[4];
            const int count = physics::CastRayAll(a, b, hits, 4, q.filterInfo);
            float reached = next;
            for (int i = 0; i < count; ++i) {
                if (!hits[i].body || hits[i].collisionLayer == 16)
                    continue;
                out.flags |= TrajectoryResult::kFlag_Hit;
                out.hitNormal = hits[i].normal;
                out.hitBody = hits[i].body;
                reached = t + q.timeStep * hits[i].fraction;
                break;
            }
            t = reached;
        }
        endTime = t;
    }
    out.endTime = endTime;
    out.endPoint = FlightPoint(q, endTime);
    if (q.preview)
        BendPreviewAlong(out, q);
}

// @func 0x00757EC0 QuatToEuler
void QuatToEuler(const ape::Vec4& q, float& x, float& y, float& z)
{
    z = std::asin(2.0f * (q.x * q.y + q.z * q.w));
    if (std::fabs(z) >= 3.1415927f) {
        x = 0.0f;
        const float a = std::atan2(q.x, q.w);
        y = z >= 0.0f ? a : -a;
        return;
    }
    y = std::atan2(2.0f * (q.y * q.w - q.x * q.z), 1.0f - 2.0f * q.y * q.y - 2.0f * q.z * q.z);
    x = std::atan2(2.0f * (q.x * q.w - q.y * q.z), 1.0f - 2.0f * q.x * q.x - 2.0f * q.z * q.z);
}

} // namespace sly
