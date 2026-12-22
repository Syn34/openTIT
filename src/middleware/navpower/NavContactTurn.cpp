// NavPower surface contact: choosing the facing direction and turning the heading towards
// it with a rate-limited, acceleration-limited controller.
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavMoverTypes.h"

#include <algorithm>
#include <cmath>

namespace navpower::r23 {
namespace {

constexpr float kPi = 3.1415927f;
constexpr float kTwoPi = 6.2831855f;
constexpr float kDegToRad = 0.017453292f;
constexpr float kTiny = 1.0842022e-19f;        // values below this count as zero
constexpr float kMinMoveSq = 0.0009765625f;    // squared speed below which there is no travel direction

float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Scale(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
Vec3 NormalizedOrZero(const Vec3& v) {
    const float len = std::sqrt(Dot(v, v));
    return len >= kTiny ? Scale(v, 1.0f / len) : Vec3{};
}
float WrapAngle(float a) {  // into (-pi, pi]
    float t = a / kTwoPi;
    t = (t - std::floor(t)) * kTwoPi;
    return t <= kPi ? t : t - kTwoPi;
}
const replay::MoverTune& TuneOf(const SurfaceContact& c) {
    return *reinterpret_cast<const replay::MoverTune*>(c.settings_4);
}
float Sign(float v) { return v >= 0.0f ? 1.0f : -1.0f; }

// NavPower constants (0x011AE348 +0xC, +0xC4, +0xC8): turning always counts as slow; without
// an acceleration angle in the tune the turn rate builds up over 15 degrees when settled and
// 45 degrees while moving.
constexpr float g_slowTurnSpeedSq = 3.4028235e38f;
constexpr float g_turnAccelAngleSettled = 0.2617994f;
constexpr float g_turnAccelAngleMoving = 0.7853982f;

}  // namespace

// @func 0x0066E83C SolveTurnAcceleration
float SolveTurnAcceleration(float current, float target, float rate, float maxAccel, float dt) {
    const float error = current - target;
    const float stopMargin = maxAccel * 0.8f;
    // Turning away from the target, or too fast to stop in the remaining angle?
    const auto mustBrake = [&](float v, float x) {
        if (Sign(v) == Sign(x) && std::fabs(v) >= kTiny) return true;
        if (std::fabs(x) > kTiny) return v * v / (2.0f * std::fabs(x)) >= stopMargin;
        return std::fabs(v) > kTiny;
    };
    if (mustBrake(rate, error)) return std::clamp(-rate / dt, -maxAccel, maxAccel);

    const float towards = Sign(error);
    if (mustBrake(rate, error + rate * dt)) {
        // The current rate would overshoot: bisect the smallest braking acceleration that
        // still lets the turn stop on the target.
        const float limit = dt > kTiny ? std::fabs(rate) / dt : 3.4028235e38f;
        float lo = 0.0f, hi = std::min(limit, maxAccel);
        for (int i = 0; i < 4; ++i) {
            const float mid = (lo + hi) * 0.5f;
            const float v = rate + towards * mid * dt;
            if (mustBrake(v, error + v * dt)) lo = mid;
            else hi = mid;
        }
        return towards * hi;
    }
    // Accelerate towards the target, halving the acceleration until the next step can still stop.
    float accel = -towards * maxAccel;
    for (int i = 0; i < 12; ++i) {
        const float v = rate + accel * dt;
        if (!mustBrake(v, error + v * dt)) return accel;
        accel *= 0.5f;
    }
    return 0.0f;
}

// @func 0x0068AEB0 SurfaceContact::FacingTarget
Vec3 SurfaceContact::FacingTarget(const Vec3& pos, const Vec3& velocity, const Vec3& goal) const {
    switch (facingMode_8) {
    case kFaceDirectionOfTravel: break;
    case kFaceStrictlyDirectionOfTravel:
        return Dot(velocity, velocity) < kMinMoveSq ? DirectionAtAngle() : NormalizedOrZero(velocity);
    case kFaceTargetPos: return NormalizedOrZero(Sub(facingPoint_5C, pos));
    case kFaceDirection: return facingDir_68;
    default: return small::g_defaultVector;
    }

    const replay::MoverTune& tune = TuneOf(*this);
    const Vec3 toGoal = Sub(goal, pos);
    const float velocityAngle = std::atan2(Dot(Row(1), velocity), Dot(Row(0), velocity));
    const float goalAngle = std::atan2(Dot(Row(1), toGoal), Dot(Row(0), toGoal));
    const float offset = std::fabs(WrapAngle(velocityAngle - goalAngle));  // travel vs goal direction
    const float speed = std::sqrt(Dot(velocity, velocity));

    if (tune.enableUTurn_D8) {
        // Face the travel direction unless it is well off the heading at sidestep speed.
        const Vec3 travel = NormalizedOrZero(velocity);
        const Vec3 heading = DirectionAtAngle();
        if (Dot(travel, heading) > 0.985f || speed >= tune.speed_0 * tune.sidestepFraction_F4) return travel;
        return heading;
    }
    // Face the travel direction when moving at a real speed, unless the agent is
    // sidestepping (> 45 degrees off the goal direction) or backpedalling (> 150 degrees)
    // slowly enough to keep facing the goal.
    bool faceTravel = speed >= tune.speed_0 / 100.0f && speed >= kMinMoveSq;
    if (offset > kPi / 4.0f && tune.speed_0 * tune.sidestepFraction_F4 > speed) faceTravel = false;
    const bool backpedal = offset > 2.6179938f && tune.speed_0 * tune.backpedalFraction_38 > speed;
    if (faceTravel && !backpedal) return NormalizedOrZero(velocity);
    // Face the goal, or keep the heading when practically there.
    const float dist = std::sqrt(Dot(toGoal, toGoal));
    if (small2::GetCurrentContextValue() * 0.05f > dist) return DirectionAtAngle();
    return NormalizedOrZero(toGoal);
}

// @func 0x0068B7E8 SurfaceContact::AngleToFacingTarget
float SurfaceContact::AngleToFacingTarget(const Vec3& pos, const Vec3& velocity, const Vec3& goal) const {
    return HeadingAngleFrom(FacingTarget(pos, velocity, goal));
}

// @func 0x0068BBD4 SurfaceContact::TurnTowardsFacing
void SurfaceContact::TurnTowardsFacing(const Vec3& pos, const Vec3& velocity, float dt, const Vec3& goal,
                                       bool clientMotion) {
    const float error = HeadingAngleFrom(FacingTarget(pos, velocity, goal));
    if (blending_8C) {
        blendTime_84 += dt;
        if (blendDuration_88 < blendTime_84) blending_8C = false;
    }
    const replay::MoverTune& tune = TuneOf(*this);

    // Slow agents turn at the tune's turn speed, fast ones at least four turns per second.
    const float slowSpeed = tune.slideSpinThreshold_D4 >= 1.0f ? g_slowTurnSpeedSq
                                                               : std::pow(tune.slideSpinThreshold_D4 * tune.speed_0, 2.0f);
    const bool slow = Dot(velocity, velocity) <= slowSpeed;
    const float maxRate = (slow ? tune.turnSpeed_CC : std::max(2.0f * tune.turnSpeed_CC, 1440.0f)) * kDegToRad;
    const float target = angle_C - error;
    // Acceleration that reaches maxRate over the acceleration angle.
    const float accelAngle = tune.accelAngle_D0 != 0.0f ? tune.accelAngle_D0 * kDegToRad
                             : settled_14 != 0         ? g_turnAccelAngleMoving
                                                       : g_turnAccelAngleSettled;
    const float maxAccel = maxRate * maxRate / (2.0f * accelAngle);

    // With client motion the client's own turn rate is used when forced, or when the
    // heading is clearly off and the client is already turning the right way.
    bool useClientRate = false;
    if (tune.clientMotion_FC) {
        if (clientMotion) {
            useClientRate = true;
        } else {
            const auto* movers = static_cast<const MoverRegistry*>(space_0->Module(kMoverModule));
            const float stepDt = movers->lastDt_18;
            if (stepDt < 0.1f) {
                const float threshold = stepDt < 0.05f ? 5.0f * kDegToRad : 15.0f * kDegToRad;
                if (std::fabs(error) > threshold && Sign(stepDt * targetTurnRate_18 + error) == Sign(error))
                    useClientRate = true;
            }
        }
    }
    const float accel = SolveTurnAcceleration(angle_C, target, useClientRate ? targetTurnRate_18 : scale_10, maxAccel, dt);
    if (tune.clientMotion_FC && clientMotion) scale_10 = targetTurnRate_18;
    scale_10 = std::clamp(scale_10 + accel * dt, -maxRate, maxRate);
    angle_C += (useClientRate ? targetTurnRate_18 : scale_10) * dt;

    // Once lined up and nearly still, the contact counts as settled.
    if (settled_14 == 0 && static_cast<uint32_t>(facingMode_8) <= kFaceStrictlyDirectionOfTravel &&
        std::fabs(error) < kDegToRad && std::fabs(scale_10) < tune.turnSpeed_CC * kDegToRad / 100.0f)
        settled_14 = 1;
    UpdateOrientation();
}

}  // namespace navpower::r23
