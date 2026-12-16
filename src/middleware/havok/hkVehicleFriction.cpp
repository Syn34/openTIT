// Vehicle friction description set-up; see hkVehicleFriction.h.
#include "middleware/havok/hkVehicleFriction.h"

#include <algorithm>
#include <cmath>

namespace hk::vehicle {
namespace {
float dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

ape::Vec3 cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return ape::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}

// m * v for a matrix kept as three rows.
ape::Vec3 mul(const ape::Matrix34& m, const ape::Vec3& v)
{
    return ape::Vec3{dot(m.xAxis, v), dot(m.yAxis, v), dot(m.zAxis, v), 0.0f};
}

// The inverse mass the chassis shows to a sideways push at the axle's contact point
// (the wheel position lowered by the wheel radius along up).
float sidewaysMassInv(const FrictionDescription::Cinfo& ci, int axle)
{
    const ape::Vec3& p = ci.wheelPosition[axle];
    const float r = ci.wheelRadius[axle];
    const ape::Vec3 arm{p.x - ci.chassisCenterOfMass.x - ci.directionUp.x * r,
                        p.y - ci.chassisCenterOfMass.y - ci.directionUp.y * r,
                        p.z - ci.chassisCenterOfMass.z - ci.directionUp.z * r, 0.0f};
    const ape::Vec3 angular = cross(arm, ci.directionRight);
    return ci.chassisMassInv + dot(angular, mul(ci.chassisFrictionInertiaInv, angular));
}
} // namespace

// @func 0x00AB6190 hkVehicleFrictionDescription::init
void FrictionDescription::init(const Cinfo& ci, FrictionDescription& out)
{
    out.chassisMassInv = ci.chassisMassInv;
    for (int i = 0; i < 2; ++i) {
        AxisDescription& axle = out.axleDescr[i];
        axle.wheelRadius = ci.wheelRadius[i];
        axle.wheelRadiusInv = 1.0f / ci.wheelRadius[i];
        axle.wheelSurfaceInertia = ci.wheelAxleAngularInertia[i] * axle.wheelRadiusInv;
        axle.wheelSurfaceInertiaInv = 1.0f / axle.wheelSurfaceInertia;
    }

    // Down force sharing: each axle keeps (1 - equalizer) of its own load and takes the
    // equalizer share of the total in proportion to the other axle's lever.
    const float front0 = dot(ci.wheelPosition[0], ci.directionFront);
    const float front1 = dot(ci.wheelPosition[1], ci.directionFront);
    out.wheelDistance = std::fabs(front0 - front1);
    const float distanceInv = 1.0f / out.wheelDistance;
    out.axleDescr[0].wheelDownForceFactor = 1.0f - ci.frictionEqualizer;
    out.axleDescr[0].wheelDownForceSumFactor = std::fabs(-front1 * distanceInv) * ci.frictionEqualizer;
    out.axleDescr[1].wheelDownForceFactor = 1.0f - ci.frictionEqualizer;
    out.axleDescr[1].wheelDownForceSumFactor = std::fabs(front0 * distanceInv) * ci.frictionEqualizer;

    const float massInv[2] = {sidewaysMassInv(ci, 0), sidewaysMassInv(ci, 1)};
    for (int i = 0; i < 2; ++i) {
        AxisDescription& axle = out.axleDescr[i];
        // The friction circle y = 1 - (1 - x)^(1 / ratio), sampled at 15 points spaced
        // geometrically from ratio / 16 up to 1.
        const float ratio = massInv[i] * axle.wheelSurfaceInertia;
        axle.wheelChassisMassRatio = ratio;
        axle.xStart = ratio * (1.0f / 16.0f);
        axle.xStep = std::pow(1.0f / axle.xStart, 1.0f / 15.0f);
        const float exponent = 1.0f / ratio;
        float x = axle.xStart;
        for (int k = 0; k < 15; ++k) {
            axle.frictionCircleYtab[k] = 1.0f - std::pow(1.0f - x, exponent);
            x *= axle.xStep;
        }
        axle.frictionCircleYtab[15] = 1.0f;
    }
}

} // namespace hk::vehicle

// ---------------------------------------------------------------------------------
// The friction solver
// ---------------------------------------------------------------------------------
namespace hk::vehicle {
namespace {
constexpr float kMassEpsilon = 1.1920929e-7f;      // keeps the effective masses finite
constexpr float kImpulseEpsilon = 1.4e-14f;
constexpr float kHugeInverse = 8388608.0f;          // stands in for 1/0
constexpr float kPositionalGain = 0.25f;            // share of the position error fed back
constexpr float kCircleOvershoot = 1.1f;            // clipped impulses may exceed the circle by this

ape::Vec3 sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }

// Rotates a world direction into a body's core frame.
ape::Vec3 toCore(const ape::Matrix34& m, const ape::Vec3& v)
{
    return {v.x * m.xAxis.x + v.y * m.yAxis.x + v.z * m.zAxis.x,
            v.x * m.xAxis.y + v.y * m.yAxis.y + v.z * m.zAxis.y,
            v.x * m.xAxis.z + v.y * m.yAxis.z + v.z * m.zAxis.z, 0.0f};
}

float weightedDot(const ape::Vec4& w, const ape::Vec3& a, const ape::Vec3& b)
{
    return w.x * a.x * b.x + w.y * a.y * b.y + w.z * a.z * b.z;
}

// One friction direction between the chassis and the ground at a contact point.
struct Jacobian {
    ape::Vec3 linear;          // the direction itself (chassis +, ground -)
    ape::Vec3 angularChassis;  // core frame of the chassis
    ape::Vec3 angularGround;   // core frame of the ground

    void build(const ape::Vec3& dir, const ape::Vec3& point, const VelocityAccumulator& chassis,
               const VelocityAccumulator& ground)
    {
        linear = dir;
        angularChassis = toCore(chassis.coreFromWorld, cross(sub(point, chassis.centerOfMassInWorld), dir));
        angularGround = toCore(ground.coreFromWorld, cross(dir, sub(point, ground.centerOfMassInWorld)));
    }

    float invEffectiveMass(const VelocityAccumulator& chassis, const VelocityAccumulator& ground) const
    {
        return weightedDot(chassis.invMasses, angularChassis, angularChassis) +
               weightedDot(ground.invMasses, angularGround, angularGround) + chassis.invMasses.w +
               ground.invMasses.w;
    }

    // Relative velocity along the direction for the given chassis / ground velocities.
    float velocity(const VelocityAccumulator& chassis, const VelocityAccumulator& ground) const
    {
        return dot(linear, sub(chassis.linearVelocity, ground.linearVelocity)) +
               dot(angularChassis, chassis.angularVelocity) + dot(angularGround, ground.angularVelocity);
    }

    void applyImpulse(float impulse, VelocityAccumulator& chassis, VelocityAccumulator& ground) const
    {
        const float lc = chassis.invMasses.w * impulse;
        const float lg = ground.invMasses.w * impulse;
        chassis.linearVelocity = {chassis.linearVelocity.x + linear.x * lc, chassis.linearVelocity.y + linear.y * lc,
                                  chassis.linearVelocity.z + linear.z * lc, chassis.linearVelocity.pad};
        ground.linearVelocity = {ground.linearVelocity.x - linear.x * lg, ground.linearVelocity.y - linear.y * lg,
                                 ground.linearVelocity.z - linear.z * lg, ground.linearVelocity.pad};
        const ape::Vec4& ic = chassis.invMasses;
        const ape::Vec4& ig = ground.invMasses;
        chassis.angularVelocity.x += angularChassis.x * ic.x * impulse;
        chassis.angularVelocity.y += angularChassis.y * ic.y * impulse;
        chassis.angularVelocity.z += angularChassis.z * ic.z * impulse;
        ground.angularVelocity.x += angularGround.x * ig.x * impulse;
        ground.angularVelocity.y += angularGround.y * ig.y * impulse;
        ground.angularVelocity.z += angularGround.z * ig.z * impulse;
    }
};

// The solver's working state for one axle.
struct AxleWork {
    Jacobian forward;
    Jacobian side;
    float forwardVelocity = 0.0f;
    float forwardSlip = 0.0f;         // forward velocity the wheel has to absorb
    float sideVelocity = 0.0f;        // including the positional correction
    float downForce = 0.0f;           // after equalising between the axles
    float sideMass = 0.0f;
    float sideInvMass = 0.0f;
    float forwardMass = 0.0f;         // chassis plus wheel spin
    float forwardInvMass = 0.0f;
    float forwardImpulse = 0.0f;
    float sideImpulse = 0.0f;
    float maxImpulse = 0.0f;          // radius of the friction circle
    float maxImpulseInv = 0.0f;
    float lostForwardImpulse = 0.0f;  // cut away by the friction circle
};

// Finds where the ray from the origin through (relForward, relSide) leaves the
// friction circle of `axle` (sampled in its table) and returns that point.
void clipToFrictionCircle(const FrictionDescription::AxisDescription& axle, float relForward, float relSide,
                          float& forwardOut, float& sideOut)
{
    float prevForward = 0.0f, prevSide = 0.0f, prevLengthSq = 0.0f;
    float curForward = 0.0f, curSide = 0.0f, curLengthSq = 0.0f;
    float x = axle.xStart;
    for (int i = 0; i < 16; ++i) {
        curForward = relForward * axle.frictionCircleYtab[i];
        curSide = relSide * x;
        curLengthSq = curForward * curForward + curSide * curSide;
        if (curLengthSq > 1.0f || i == 15)
            break;
        prevForward = curForward;
        prevSide = curSide;
        prevLengthSq = curLengthSq;
        x *= axle.xStep;
    }
    // Interpolate between the last sample inside and the first outside, by length.
    const float curOver = std::sqrt(curLengthSq) - 1.0f;
    const float prevOver = std::sqrt(prevLengthSq) - 1.0f;
    const float span = curOver - prevOver;
    const float spanInv = std::fabs(span) < kMassEpsilon ? kHugeInverse : 1.0f / span;
    const float wPrev = curOver * spanInv;
    const float wCur = -prevOver * spanInv;
    forwardOut = wPrev * prevForward + wCur * curForward;
    sideOut = wCur * curSide + wPrev * prevSide;
}

float clampOvershoot(float v)
{
    return std::min(std::max(v, -kCircleOvershoot), kCircleOvershoot);
}
} // namespace

// @func 0x00AB66A0 hkVehicleStepFriction
// NOTE: the console first runs the Havok key-code licence check and returns without
// solving if it fails; the port has no licence check.
void stepFriction(const StepInfo& stepInfo, const FrictionDescription& descr, FrictionSolverParams& params,
                  FrictionStatus& status)
{
    VelocityAccumulator& chassis = params.chassis;
    AxleWork work[2];

    // Jacobians and effective masses; the motion since the last integration feeds the
    // positional error.
    for (int i = 0; i < 2; ++i) {
        const FrictionSolverAxleParams& ap = params.axleParams[i];
        AxleWork& w = work[i];
        const VelocityAccumulator& ground = *ap.groundObject;
        w.forward.build(ap.forwardDirWs, ap.contactPointWs, chassis, ground);
        w.side.build(ap.constraintNormalWs, ap.contactPointWs, chassis, ground);
        const float forwardInv = w.forward.invEffectiveMass(chassis, ground) + kMassEpsilon;
        w.forwardInvMass = forwardInv + descr.axleDescr[i].wheelSurfaceInertiaInv;
        w.forwardMass = 1.0f / w.forwardInvMass;
        w.sideInvMass = w.side.invEffectiveMass(chassis, ground) + kMassEpsilon;
        w.sideMass = 1.0f / w.sideInvMass;

        const VelocityAccumulator& lastGround = *ap.groundObjectAtLastIntegration;
        status.axis[i].forwardRhs += w.forward.velocity(params.chassisAtLastIntegration, lastGround);
        status.axis[i].sideRhs += w.side.velocity(params.chassisAtLastIntegration, lastGround);
    }

    // How a sideways impulse at one axle moves the other axle sideways.
    const Jacobian& s0 = work[0].side;
    const Jacobian& s1 = work[1].side;
    float coupling = chassis.invMasses.w * dot(s0.linear, s1.linear) +
                     weightedDot(chassis.invMasses, s0.angularChassis, s1.angularChassis);
    if (params.axleParams[0].groundObject == params.axleParams[1].groundObject) {
        const VelocityAccumulator& ground = *params.axleParams[0].groundObject;
        coupling += ground.invMasses.w * dot(s0.linear, s1.linear) +
                    weightedDot(ground.invMasses, s0.angularGround, s1.angularGround);
    }

    // Last step's forward impulses.
    for (int i = 0; i < 2; ++i) {
        const float delayed = status.axis[i].delayedForwardImpulse;
        if (delayed != 0.0f)
            work[i].forward.applyImpulse(delayed, chassis, *params.axleParams[i].groundObject);
    }

    // Share the down force between the axles.
    const float down0 = params.axleParams[0].wheelDownForce;
    const float down1 = params.axleParams[1].wheelDownForce;
    const float downSum = down0 + down1;
    work[0].downForce = down0 * descr.axleDescr[0].wheelDownForceFactor + downSum * descr.axleDescr[0].wheelDownForceSumFactor;
    work[1].downForce = down1 * descr.axleDescr[1].wheelDownForceFactor + downSum * descr.axleDescr[1].wheelDownForceSumFactor;
    status.axis[0].skidEnergyDensity = 0.0f;
    status.axis[1].skidEnergyDensity = 0.0f;

    // Velocities, friction coefficient and the impulse each axle wants.
    for (int i = 0; i < 2; ++i) {
        const FrictionSolverAxleParams& ap = params.axleParams[i];
        FrictionStatus::AxisStatus& st = status.axis[i];
        AxleWork& w = work[i];
        const VelocityAccumulator& ground = *ap.groundObject;
        w.forwardVelocity = w.forward.velocity(chassis, ground);
        w.sideVelocity = w.side.velocity(chassis, ground) + kPositionalGain * st.sideRhs;
        const float maxDownImpulse = std::fabs(w.downForce) * stepInfo.deltaTime;

        float forwardForce = ap.forwardForce;
        if (ap.wheelFixed) {
            // A blocked wheel: the forward slip is the whole forward velocity, less a
            // positional correction limited by static friction.
            // NOTE: the console scales the correction by the side mass over the forward
            // (wheel) mass; kept as found.
            float correction = w.sideMass * w.forwardInvMass * (w.forwardVelocity + 0.5f * st.forwardRhs) * 0.5f;
            const float limit = maxDownImpulse * ap.frictionCoefficient * w.forwardInvMass;
            if (std::fabs(correction) > limit)
                correction = correction > 0.0f ? limit : -limit;
            w.forwardSlip = -w.forwardVelocity - correction;
            forwardForce = 0.0f;
        } else {
            st.forwardRhs = 0.0f;
            w.forwardSlip = st.forwardSlipVelocity;
        }

        float mu = ap.frictionCoefficient;
        if (ap.viscosityFrictionCoefficient != 0.0f) {
            const float slipSpeed = std::sqrt(w.forwardSlip * w.forwardSlip + w.sideVelocity * w.sideVelocity);
            mu = std::max(std::min(mu + ap.viscosityFrictionCoefficient * slipSpeed, ap.maxFrictionCoefficient), 0.0f);
        }
        w.maxImpulse = mu * maxDownImpulse;
        w.maxImpulseInv = 1.0f / (w.maxImpulse + kImpulseEpsilon);
        w.forwardImpulse = w.forwardSlip * w.forwardMass + forwardForce * stepInfo.deltaTime;
    }

    // The sideways system [a b; c d] x = -v; with slip factors the side masses are
    // softened so the down force can actually deliver the change.
    float a = work[0].sideInvMass, d = work[1].sideInvMass;
    float b = coupling, c = coupling;
    const float slip0 = params.axleParams[0].slipVelocityFactor;
    const float slip1 = params.axleParams[1].slipVelocityFactor;
    if (slip0 + slip1 > 0.0f) {
        const float reachable = (std::fabs(down0) + std::fabs(down1)) * descr.chassisMassInv * stepInfo.deltaTime;
        auto softening = [reachable](float factor) {
            factor = std::max(factor, 0.0f);
            return reachable >= factor ? 1.0f : std::max(reachable / factor, 1e-4f);
        };
        const float k0 = softening(slip0);
        const float k1 = softening(slip1);
        const float k01 = std::sqrt(k0 * k1);
        work[1].sideInvMass /= k1;
        work[0].sideMass *= k0;
        work[1].sideMass *= k1;
        work[0].sideInvMass /= k0;
        // NOTE: the console multiplies (not divides) the system's own diagonal; kept.
        a *= k0;
        d *= k01;
        c = coupling * k01;
        b = coupling * k1;
    }

    const float relForward0 = work[0].forwardImpulse * work[0].maxImpulseInv;
    const float relForward1 = work[1].forwardImpulse * work[1].maxImpulseInv;
    if (params.maxVelocityForPositionalFriction <= std::fabs(work[0].forwardVelocity)) {
        for (auto& st : status.axis) {
            st.sideRhs = 0.0f;
            st.forwardRhs = 0.0f;
        }
    }

    const float detInv = 1.0f / (d * a - b * c);
    const float v0 = work[0].sideVelocity, v1 = work[1].sideVelocity;
    work[0].sideImpulse = -(d * v0 - b * v1) * detInv;
    work[1].sideImpulse = -(a * v1 - c * v0) * detInv;
    const float relSide0 = work[0].sideImpulse * work[0].maxImpulseInv;
    const float relSide1 = work[1].sideImpulse * work[1].maxImpulseInv;
    const float lengthSq[2] = {relForward0 * relForward0 + relSide0 * relSide0,
                               relForward1 * relForward1 + relSide1 * relSide1};

    if (lengthSq[0] <= 1.0f && lengthSq[1] <= 1.0f) {
        // Both axles grip.
        for (int i = 0; i < 2; ++i) {
            FrictionStatus::AxisStatus& st = status.axis[i];
            st.forwardSlipVelocity = 0.0f;
            st.sideSlipVelocity = 0.0f;
            st.relativeSideForce = work[i].sideImpulse * work[i].maxImpulseInv;
            st.relativeForwardForce = work[i].forwardImpulse * work[i].maxImpulseInv;
        }
    } else {
        // At least one axle slides: forget part of the position error, then clip the
        // axles one after the other, the worse one first, each seeing the other's
        // sideways velocity change.
        for (int i = 0; i < 2; ++i) {
            if (lengthSq[i] > 1.0f) {
                status.axis[i].sideRhs *= 1.0f / lengthSq[i];
                status.axis[i].forwardRhs *= 1.0f / lengthSq[i];
            }
        }
        const int first = lengthSq[0] > lengthSq[1] ? 0 : 1;
        const int second = 1 - first;
        for (int axleIndex : {first, second}) {
            AxleWork& w = work[axleIndex];
            FrictionStatus::AxisStatus& st = status.axis[axleIndex];
            const float wantedSide = -w.sideVelocity * w.sideMass;
            w.sideImpulse = wantedSide;
            const float relForward = w.forwardImpulse * w.maxImpulseInv;
            const float relSide = wantedSide * w.maxImpulseInv;
            st.relativeForwardForce = relForward;
            st.relativeSideForce = relSide;
            if (relForward * relForward + relSide * relSide < 1.0f) {
                w.lostForwardImpulse = 0.0f;
            } else {
                float circleForward = 0.0f, circleSide = 0.0f;
                clipToFrictionCircle(descr.axleDescr[axleIndex], relForward, relSide, circleForward, circleSide);
                const float oldForward = w.forwardImpulse;
                w.forwardImpulse = clampOvershoot(circleForward) * w.maxImpulse;
                w.sideImpulse = clampOvershoot(circleSide) * w.maxImpulse;
                w.lostForwardImpulse = oldForward - w.forwardImpulse;

                const float speedSq = w.forwardVelocity * w.forwardVelocity + w.sideVelocity * w.sideVelocity;
                const float speedSqInv = std::fabs(speedSq) < kMassEpsilon ? kHugeInverse : 1.0f / speedSq;
                const float lostForward = w.lostForwardImpulse * w.forwardInvMass * w.maxImpulse;
                const float lostSide = (wantedSide - w.sideImpulse) * w.sideInvMass * w.maxImpulse;
                st.skidEnergyDensity = std::sqrt(speedSqInv * (lostForward * lostForward + lostSide * lostSide));
            }
            work[second].sideVelocity += c * w.sideImpulse;
        }
        for (int i = 0; i < 2; ++i) {
            status.axis[i].forwardSlipVelocity = work[i].lostForwardImpulse * work[i].forwardInvMass;
            status.axis[i].sideSlipVelocity = work[i].sideVelocity;
        }
    }

    // Forward impulses wait for the next step; sideways ones act now.
    for (int i = 0; i < 2; ++i) {
        status.axis[i].delayedForwardImpulse = work[i].forwardImpulse;
        status.axis[i].sideForce = work[i].sideImpulse * stepInfo.invDeltaTime;
        work[i].side.applyImpulse(work[i].sideImpulse, chassis, *params.axleParams[i].groundObject);
    }
}

} // namespace hk::vehicle
