// Reciprocal velocity obstacles for the walker: the headings it cannot take without
// running into a nearby body (the "hedgehog" of blocked arcs) and a debug self-check of
// those arcs by ray casting.
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavSweepPrune.h"

#include <cfloat>
#include <cmath>

namespace navpower::r23 {

// NOTE: runtime NavPower statistics block 0x011AEE58, word +0x14.
int32_t g_velocityConeTests = 0;

namespace {

constexpr float kPi = 3.14159274f;
constexpr float kTwoPi = 6.28318548f;
constexpr float kTiny = 1.0842022e-19f;  // 2^-63
constexpr float kDegToRad = 0.017453292f;

Vec3 Plus(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Minus(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Times(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross3(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 UnitOrZero(const Vec3& v) {
    const float len = std::sqrt(Dot3(v, v));
    return len - kTiny >= 0.0f ? Times(v, 1.0f / len) : Vec3{0, 0, 0};
}

// Where the ray apex + t * dir (dir unit) is inside the circle of radius sqrt(radiusSq)
// around `centre`: [*enter, *leave]. False when the ray's line misses it.
bool RayThroughCircle(const Vec3& apex, const Vec3& dir, const Vec3& centre, float radiusSq, float* enter,
                      float* leave) {
    const float along = Dot3(dir, Minus(centre, apex));
    const Vec3 offset = Minus(Plus(apex, Times(dir, along)), centre);
    const float offSq = Dot3(offset, offset);
    if (radiusSq < offSq) return false;
    const float half = std::sqrt(radiusSq - offSq);
    *enter = along - half;
    *leave = along + half;
    return true;
}

// Inverse of FastAtan2: the true angle (radians) of a pseudo-angle.
float AngleFromPseudo(float pseudo) {
    constexpr float kFourOverPi = 1.27323954f;
    const float magnitude = std::fabs(pseudo);
    float angle;
    if (magnitude < kPi * 0.5f) {
        const float r = 1.0f - magnitude * kFourOverPi;
        angle = std::atan((1.0f - r) / (1.0f + r));
    } else {
        const float r = 3.0f - magnitude * kFourOverPi;
        angle = std::atan((r + 1.0f) / (r - 1.0f)) + kPi;
    }
    return pseudo >= 0.0f ? angle : -angle;
}

}  // namespace

// @func 0x006CE964 VelocityConeWindows
int32_t VelocityConeWindows(AngleWindow* first, AngleWindow* second, const Vec3& tangentA, const Vec3& tangentB,
                            const Vec3& apex, const Vec3& up, const Vec3& axisA, const Vec3& axisB,
                            const Vec3& origin, float speed, RvoConeRecord* record) {
    if (record) {
        record->flags_70[0] = record->flags_70[1] = record->flags_70[2] = record->flags_70[3] = 0;
        record->tangentA_8 = tangentA;
        record->tangentB_14 = tangentB;
        record->apex_20 = apex;
        record->origin_2C = origin;
        record->windowCount_3C = 0;
        record->speed_38 = speed;
    }
    const float speedSq = speed * speed;
    const Vec3 toA = Minus(tangentA, apex);
    const Vec3 toB = Minus(tangentB, apex);
    const Vec3 toOrigin = Minus(origin, apex);

    // Signed distances of the origin from both edge planes (positive = outside the cone).
    const Vec3 normalA = Cross3(up, toA);
    const Vec3 normalB = Cross3(toB, up);
    const float sideA = Dot3(normalA, toOrigin);
    const float sideB = Dot3(normalB, toOrigin);
    const bool farFromA = sideA * sideA > Dot3(normalA, normalA) * speedSq;
    const bool farFromB = sideB * sideB > Dot3(normalB, normalB) * speedSq;
    if ((sideA > 0.0f && farFromA) || (sideB > 0.0f && farFromB)) return 0;  // cannot reach the cone
    if (sideA < 0.0f && farFromA && sideB < 0.0f && farFromB) {                // deep inside it
        *first = {kPi, -kPi};
        return 1;
    }

    // Where the velocity circle crosses both edges.
    const Vec3 dirA = UnitOrZero(toA);
    const Vec3 dirB = UnitOrZero(toB);
    float a0 = 0, a1 = 0, b0 = 0, b1 = 0;
    const bool hitA = RayThroughCircle(apex, dirA, origin, speedSq, &a0, &a1);
    const bool hitB = RayThroughCircle(apex, dirB, origin, speedSq, &b0, &b1);
    if (!hitA && !hitB) return 0;
    if (hitA && hitB && a1 < 0.0f && b1 < 0.0f) return 0;
    const Vec3 enterA = Plus(apex, Times(dirA, a0)), leaveA = Plus(apex, Times(dirA, a1));
    const Vec3 enterB = Plus(apex, Times(dirB, b0)), leaveB = Plus(apex, Times(dirB, b1));

    auto window = [&](AngleWindow* out, const Vec3& p, const Vec3& q, const Vec3& recordStart,
                      const Vec3& recordEnd) {
        *out = AnglesOfSegment(p, q, origin, axisA, axisB);
        if (!record) return;
        record->hitStart_40 = recordStart;
        record->hitEnd_4C = recordEnd;
        ++record->windowCount_3C;
        record->flags_70[0] = 1;
        record->flags_70[1] = 1;
    };
    auto onlyB = [&]() -> int32_t {
        if (b1 <= 0.0f || b0 <= 0.0f) return 0;
        window(first, enterB, leaveB, leaveB, enterB);
        return 1;
    };

    if (!hitB) {
        if (a1 <= 0.0f || a0 <= 0.0f) return 0;
        window(first, leaveA, enterA, leaveA, enterA);
        return 1;
    }
    if (!hitA || a1 <= 0.0f) return onlyB();
    if (a0 <= 0.0f) {
        if (b1 <= 0.0f) return onlyB();
        window(first, leaveA, leaveB, leaveA, leaveB);
        return 1;
    }
    if (b1 <= 0.0f) {
        window(first, leaveA, enterA, leaveA, enterA);
        return 1;
    }
    if (b0 <= 0.0f) {
        window(first, leaveA, leaveB, leaveA, leaveB);
        return 1;
    }
    // The circle lies beyond the apex across both edges: the part between the edges'
    // far crossings and the part between their near crossings.
    window(first, leaveA, leaveB, leaveA, leaveB);
    window(second, enterB, enterA, enterA, enterB);
    return 2;
}

// @func 0x006CFC98 BuildVelocityObstacles
void BuildVelocityObstacles(const RvoBody& self, const Vec3& up, const Vec3& forward, float range, float maxHeight,
                            const RvoBodyList& others, spatial::PodArray<HeadingArc>& arcs,
                            spatial::PodArray<RvoConeRecord>* records) {
    arcs.count = 0;
    if (arcs.capacity < 32) arcs.Reserve(32);
    if (records) records->Release();

    const Vec3 side = UnitOrZero(Cross3(up, forward));
    g_velocityConeTests = 0;
    const float speed = std::sqrt(Dot3(self.velocity_C, self.velocity_C));
    if (speed < 0.0009765625f) return;  // standing still: nothing is blocked

    RvoConeRecord record;
    for (int32_t i = 0; i < others.count_4; ++i) {
        const RvoBody& other = others.data_0[i];
        const Vec3 offset = Minus(other.position_0, self.position_0);
        const Vec3 vertical = Times(up, Dot3(up, offset));
        const Vec3 across = Minus(offset, vertical);
        const float reach = range - other.radii_18[0];
        if (Dot3(across, across) > reach * reach) continue;
        if (Dot3(vertical, vertical) > maxHeight * maxHeight) continue;

        Vec3 tangentA{}, tangentB{};
        const int32_t tangents = sap::CircleTangentPoints(self.position_0, other.position_0,
                                                          other.Reach() + self.Reach(), up, &tangentA, &tangentB);
        record.moverId_0 = -1;
        record.windowCount_3C = 0;
        record.touched_4 = 0;
        for (uint8_t& flag : record.flags_70) flag = 0;
        AngleWindow windows[2] = {};
        int32_t count;
        if (tangents == 2) {
            // Seen from the other body's frame: the walker's position less the body's ground velocity.
            const Vec3 groundVelocity = Minus(other.velocity_C, Times(up, Dot3(other.velocity_C, up)));
            const Vec3 origin = Minus(self.position_0, groundVelocity);
            count = VelocityConeWindows(&windows[0], &windows[1], tangentA, tangentB, self.position_0, up, forward,
                                        side, origin, speed, records ? &record : nullptr);
            ++g_velocityConeTests;
        } else {
            // Overlapping: the half turn facing the body is blocked.
            if (records) record.touched_4 = 1;
            count = AngleWindowTowards(&windows[0], self.position_0, forward, side, other.position_0, nullptr) ? 1 : 0;
        }
        if (records) {
            record.moverId_0 = other.moverId_24;
            records->PushBack(record);
        }
        if (count > 0) InsertHeadingArc(arcs, windows[0]);
        if (count > 1) InsertHeadingArc(arcs, windows[1]);
    }

    if (arcs.count > 1) MergeHeadingArcs(arcs);
    for (int32_t i = 0; i < arcs.count; ++i) {
        arcs.data[i].to_0 = AngleFromPseudo(arcs.data[i].to_0);
        arcs.data[i].from_4 = AngleFromPseudo(arcs.data[i].from_4);
    }
}

// @func 0x006CDC20 VelocityObstaclesMismatch
bool VelocityObstaclesMismatch(const RvoBody& self, const Vec3& up, const float heading[2], const RvoBodyList& others,
                               const spatial::PodArray<HeadingArc>& arcs, spatial::PodArray<HeadingSample>& samples,
                               spatial::PodArray<RvoProbeRecord>& probes) {
    if (others.count_4 == 0 || arcs.count == 0) return false;
    probes.Release();

    // The probe velocity: the walker's speed along `heading`, turned 5 degrees per probe.
    const float headingLength = std::sqrt(heading[0] * heading[0] + heading[1] * heading[1]);
    float dirX = 0.0f, dirY = 0.0f;
    if (!(headingLength < kTiny)) {
        dirX = heading[0] / headingLength;
        dirY = heading[1] / headingLength;
    }
    const float speed = std::sqrt(Dot3(self.velocity_C, self.velocity_C));
    Vec3 velocity = {dirX * speed, dirY * speed, 0.0f};
    const small3::QuatWxyz step = QuatFromAxisAngle(5.0f * kDegToRad, up);
    const small3::QuatWxyz stepInverse = {step.w, -step.x, -step.y, -step.z};

    const Vec3 selfXY = {self.position_0.x, self.position_0.y, 0.0f};
    Vec3 obstacleXY{0, 0, 0}, direction{0, 0, 0};
    float reach = 0.0f;
    int32_t mismatches = 0;
    bool recorded = false;
    for (int32_t probe = 0; probe < 72; ++probe) {
        const float degrees = 5.0f * static_cast<float>(probe);
        const float radians = degrees * kDegToRad;

        bool blocked = false;
        for (int32_t i = 0; i < others.count_4 && !blocked; ++i) {
            const RvoBody& other = others.data_0[i];
            reach = self.Reach() + other.Reach();
            obstacleXY = {other.position_0.x, other.position_0.y, 0.0f};
            const float rx = velocity.x - other.velocity_C.x;
            const float ry = velocity.y - other.velocity_C.y;
            const float lengthSq = rx * rx + ry * ry;
            if (lengthSq <= 0.0f) continue;
            const float gx = selfXY.x - obstacleXY.x, gy = selfXY.y - obstacleXY.y;
            if (gx * gx + gy * gy < reach * reach) continue;  // already overlapping
            const float length = std::sqrt(lengthSq);
            direction = {rx / length, ry / length, 0.0f};
            const float t = r18::RayCircleEntry(obstacleXY, direction, selfXY, reach);
            // NOTE: the original compares with its own "no hit" constant (0x011AEE58 + 0xC).
            if (t < FLT_MAX && t >= 0.0f) blocked = true;
        }

        bool inArc = false;
        if (arcs.count != 0) {
            float wrapped = radians / kTwoPi;
            wrapped = (wrapped - std::floor(wrapped)) * kTwoPi;
            const float angle = kPi - wrapped >= 0.0f ? wrapped : wrapped - kTwoPi;
            for (int32_t i = 0; i < arcs.count && !inArc; ++i) {
                const HeadingArc& arc = arcs.data[i];
                if (arc.from_4 != arc.to_0 && angle <= arc.to_0 && angle >= arc.from_4) inArc = true;
            }
            const HeadingArc& last = arcs.data[arcs.count - 1];
            const float turned = angle + kTwoPi;
            if (!inArc && last.to_0 > kPi && last.to_0 >= turned && last.from_4 <= turned) inArc = true;
        }

        samples.PushBack({radians, blocked ? 0u : 1u});
        if (blocked != inArc) ++mismatches;
        if (blocked || !recorded) {
            RvoProbeRecord record{};
            record.angleDegrees_0 = degrees;
            record.blocked_4 = blocked;
            record.inArc_5 = inArc;
            record.obstacle_8 = {obstacleXY.x, obstacleXY.y, self.position_0.z};
            record.direction_14 = direction;
            record.origin_20 = {selfXY.x, selfXY.y, self.position_0.z};
            record.reach_2C = reach;
            probes.PushBack(record);
            recorded = true;
        }

        const small3::QuatWxyz pure = {0.0f, velocity.x, velocity.y, 0.0f};
        const small3::QuatWxyz turned = small3::QuatMultiply(small3::QuatMultiply(step, pure), stepInverse);
        velocity = {turned.x, turned.y, 0.0f};
    }
    return mismatches != 0;
}

}  // namespace navpower::r23
