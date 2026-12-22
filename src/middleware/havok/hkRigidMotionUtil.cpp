// hkRigidMotionUtil; see hkRigidMotionUtil.h.
#include "middleware/havok/hkRigidMotionUtil.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "middleware/havok/hkSolverInfo.h"
#include "middleware/havok/hkUFloat8.h"
#include "middleware/havok/hkVector4Util.h"
#include "middleware/havok/hkWorldComponents.h"

namespace hk::RigidMotionUtil {

namespace {

using MotionVec = Motion::Vec4;

Vector4 toHk(const MotionVec& v) { return {v.x, v.y, v.z, v.w}; }
MotionVec fromHk(const Vector4& v) { return {v.x, v.y, v.z, v.w}; }
Vector4 direction(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }

// hkHalf: the upper half of a float.
float halfToFloat(std::uint16_t half)
{
    const std::uint32_t bits = std::uint32_t(half) << 16;
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

float dampingFactor(std::uint16_t damping, float deltaTime)
{
    return std::max(1.0f - deltaTime * halfToFloat(damping), 0.0f);
}

Rotation identity()
{
    Rotation r;
    static_cast<Matrix3&>(r) = Matrix3::identity();
    return r;
}

// Where the body's centre of mass is at the start of the step.
Vector4 centerOfMassAt(const Motion& motion, float time)
{
    const Vector4 from = toHk(motion.m_motionState.centerOfMass0_40);
    const Vector4 to = toHk(motion.m_motionState.centerOfMass1_50);
    return direction(from + (to - from) * ((time - from.w) * to.w));
}

void fillFixed(SolverAccumulator& accum)
{
    accum = {};
    accum.type = SolverAccumulator::Keyframed;
    accum.coreFromWorld = identity();
}

void fillKeyframed(const Motion& motion, SolverAccumulator& accum)
{
    fillFixed(accum);
    accum.centerOfMassInWorld = toHk(motion.m_motionState.centerOfMass1_50);
    accum.linearVelocity = toHk(motion.m_linearVelocity);
    accum.angularVelocity = toHk(motion.m_angularVelocity);
    accum.gravityFactor = halfToFloat(motion.m_gravityFactor);
}

bool turnsUniformly(const Motion& motion)
{
    return motion.m_type == Motion::MotionSphereInertia || motion.m_type == Motion::MotionCharacter;
}

// A body the solver moves; its velocities are taken as they are.
void fillDynamic(const StepInfo& stepInfo, const Motion& motion, SolverAccumulator& accum)
{
    accum = {};
    accum.type = motion.m_type == Motion::MotionCharacter ? SolverAccumulator::NoGyroscopicForce
                                                          : SolverAccumulator::RigidBody;
    accum.deactivationClass = motion.m_deactivationClass;
    accum.gravityFactor = halfToFloat(motion.m_gravityFactor);
    accum.linearVelocity = toHk(motion.m_linearVelocity);
    accum.angularVelocity = toHk(motion.m_angularVelocity);
    accum.invMasses = toHk(motion.m_inertiaAndMassInv);
    accum.centerOfMassInWorld = centerOfMassAt(motion, stepInfo.startTime);
    if (turnsUniformly(motion)) {
        accum.coreFromWorld = identity();
        return;
    }
    Matrix3 worldFromCore;
    for (int i = 0; i < 3; ++i)
        worldFromCore.col[i] = direction(toHk(motion.m_motionState.rotation[i]));
    accum.coreFromWorld.setTranspose(worldFromCore);
}

} // namespace

// @func 0x00982DD8 hkRigidMotionUtilBuildAccumulators
void buildAccumulators(const StepInfo& stepInfo, Motion* const* motions, int count, SolverAccumulator* accumulators)
{
    for (int i = 0; i < count; ++i) {
        const Motion& motion = *motions[i];
        SolverAccumulator& accum = accumulators[i];
        switch (motion.m_type) {
        case Motion::MotionFixed:
            fillFixed(accum);
            break;
        case Motion::MotionKeyframed:
            fillKeyframed(motion, accum);
            break;
        case Motion::MotionDynamic:   // never the type of a finished motion
            break;
        default:
            fillDynamic(stepInfo, motion, accum);
            if (turnsUniformly(motion)) {
                accum.linearVelocity = accum.linearVelocity * dampingFactor(motion.m_linearDamping, stepInfo.deltaTime);
                accum.angularVelocity =
                    accum.angularVelocity * dampingFactor(motion.m_angularDamping, stepInfo.deltaTime);
            }
            break;
        }
    }
}

// @func 0x00983A80 hkRigidMotionUtilApplyForcesAndBuildAccumulators
void applyDampingAndBuildAccumulators(const StepInfo& stepInfo, Motion* const* motions, int count,
                                      SolverAccumulator* accumulators)
{
    for (int i = 0; i < count; ++i) {
        Motion& motion = *motions[i];
        SolverAccumulator& accum = accumulators[i];
        switch (motion.m_type) {
        case Motion::MotionFixed:
            fillFixed(accum);
            break;
        case Motion::MotionKeyframed:
            fillKeyframed(motion, accum);
            break;
        case Motion::MotionDynamic:
            break;
        default:
            motion.m_linearVelocity = fromHk(toHk(motion.m_linearVelocity) *
                                             dampingFactor(motion.m_linearDamping, stepInfo.deltaTime));
            motion.m_angularVelocity = fromHk(toHk(motion.m_angularVelocity) *
                                              dampingFactor(motion.m_angularDamping, stepInfo.deltaTime));
            fillDynamic(stepInfo, motion, accum);
            accum.angularVelocity = rotatedDir(accum.coreFromWorld, accum.angularVelocity);
            break;
        }
    }
}

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kMaxHalfTurns = 0.9f;

// Moves the body by the two velocities over the step; the last end pose becomes the start pose.
// The velocities are held to what can be integrated.
void integrate(const StepInfo& stepInfo, Motion& motion, Vector4& linear, Vector4& angular)
{
    constexpr float kHugeVelocity = 1.8446726e19f;
    const float dt = stepInfo.deltaTime * halfToFloat(motion.m_timeFactor);
    auto& state = motion.m_motionState;
    const auto isUsable = [](const Vector4& v) {   // false for infinities and NaNs too
        return std::fabs(v.x) < kHugeVelocity && std::fabs(v.y) < kHugeVelocity && std::fabs(v.z) < kHugeVelocity;
    };
    if (!isUsable(linear) || !isUsable(angular))
        linear = angular = {};

    // --- position
    state.centerOfMass0_40 = state.centerOfMass1_50;
    state.centerOfMass0_40.w = stepInfo.startTime;
    const float maxSpeed = UFloat8{motion.m_maxLinearVelocity}.toFloat();
    const float speedSquared = linear.lengthSquared3();
    if (maxSpeed * maxSpeed < speedSquared)
        linear = linear * (maxSpeed / std::sqrt(speedSquared));
    const Vector4 com = direction(toHk(state.centerOfMass1_50) + linear * dt);
    state.centerOfMass1_50 = fromHk(com);
    state.centerOfMass1_50.w = stepInfo.invDeltaTime;

    // --- rotation: (h, |h| cot |h|) for half the turn h, normalised below, turns by 2|h|.
    state.rotation0_60 = state.rotation1_70;
    Vector4 half = direction(angular) * (0.5f * dt);
    float turnSquared = half.lengthSquared3() * (4.0f / (kPi * kPi));   // of the angle over pi
    const float maxTurn = std::min(UFloat8{motion.m_maxAngularVelocity}.toFloat() * dt / kPi, kMaxHalfTurns);
    if (turnSquared > maxTurn * maxTurn) {
        const float scale = maxTurn / std::sqrt(turnSquared);
        angular = angular * scale;
        half = half * scale;
        turnSquared = maxTurn * maxTurn;
    }
    const float x = turnSquared;
    half.w = 1.0f - 0.822948f * x - 0.130529f * x * x - 0.044408f * x * x * x;
    const Vector4 q0 = toHk(state.rotation0_60);
    Vector4 q = half.cross(q0) + q0 * half.w + half * q0.w;
    q.w = half.w * q0.w - half.dot3(q0);
    q = q * (1.0f / std::sqrt(q.dot4(q)));
    state.rotation1_70 = fromHk(q);
    state.deltaAngle_90 = {2.0f * half.x, 2.0f * half.y, 2.0f * half.z, std::sqrt(x) * kPi};

    // --- the body's transform at the end of the step
    Quaternion rotation;
    rotation.vec = q;
    Rotation matrix;
    matrix.set(rotation);
    for (int column = 0; column < 3; ++column)
        state.rotation[column] = fromHk(matrix.col[column]);
    state.translation_30 = fromHk(com - matrix.multiply(toHk(state.centerOfMassLocal_80)));
}

Matrix3 worldFromBody(const Motion& motion)
{
    Matrix3 m;
    for (int i = 0; i < 3; ++i)
        m.col[i] = direction(toHk(motion.m_motionState.rotation[i]));
    return m;
}

// The angular momentum of a body that turns by `angularInBody` (about its own axes), and the
// other way round. An axis that cannot turn has neither.
Vector4 angularMomentum(const Motion& motion, const Vector4& angularInBody)
{
    const auto over = [](float a, float b) { return b != 0.0f ? a / b : 0.0f; };
    const MotionVec& inv = motion.m_inertiaAndMassInv;
    return rotatedDir(worldFromBody(motion), {over(angularInBody.x, inv.x), over(angularInBody.y, inv.y),
                                              over(angularInBody.z, inv.z), 0.0f});
}
Vector4 angularVelocityOf(const Motion& motion, const Vector4& momentum)
{
    const Matrix3 rotation = worldFromBody(motion);
    const MotionVec& inv = motion.m_inertiaAndMassInv;
    const Vector4 inBody = rotatedInverseDir(rotation, momentum);
    return rotatedDir(rotation, {inBody.x * inv.x, inBody.y * inv.y, inBody.z * inv.z, 0.0f});
}

// Holds the motion's velocities to its limits; one that is not a number becomes zero.
void limitVelocities(Motion& motion)
{
    const auto limit = [](MotionVec& v, UFloat8 maxSpeed) {
        const Vector4 velocity = toHk(v);
        const float squared = velocity.lengthSquared3();
        const float most = maxSpeed.toFloat();
        if (std::isnan(squared))
            v = {};
        else if (squared > most * most)
            v = fromHk(velocity * (most / std::sqrt(squared)));
    };
    limit(motion.m_linearVelocity, UFloat8{motion.m_maxLinearVelocity});
    limit(motion.m_angularVelocity, UFloat8{motion.m_maxAngularVelocity});
}

// A packed reference orientation (see Vector4Util::packQuaternionIntoInt32).
Vector4 unpackOrientation(std::uint32_t packed)
{
    constexpr float kUnit = 1.1f / 128.0f;
    const auto component = [packed](int shift) { return float(int((packed >> shift) & 0xFF) - 0x80) * kUnit; };
    return {component(0), component(8), component(16), component(24)};
}

// Counts how long the body has been near its two reference poses. The first is checked every
// 4th step, the second every 16th; a body further away than its deactivation class allows gets
// a new reference and starts to count again. Returns the higher count (up to 64).
int updateDeactivation(const SolverInfo& solverInfo, Motion& motion)
{
    constexpr int kCountBits = 7, kCountMask = 0x7F, kSelectFlagShift = 14, kSaturated = 64;
    constexpr std::uint8_t kDeactivationOff = 0xFF;
    std::uint8_t& counter = motion.m_deactivationIntegrateCounter;
    if (counter != kDeactivationOff && (++counter & 3) == 0) {
        const bool second = (counter & 0xF) == 0;
        if (second)
            counter = 0;
        const int which = second ? 1 : 0;
        const SolverInfo::DeactivationInfo& limits = solverInfo.deactivationInfo[motion.m_deactivationClass];
        const auto& state = motion.m_motionState;

        // The reference position's w keeps the most movement seen since it was set.
        MotionVec& referencePosition = motion.m_deactivationRefPosition[which];
        const float radius = std::min(motion.m_objectRadius, 1.0f);
        const float energy = toHk(motion.m_linearVelocity).lengthSquared3() +
                             radius * radius * toHk(motion.m_angularVelocity).lengthSquared3();
        referencePosition.w = std::max(referencePosition.w, energy);

        const Vector4 moved = toHk(referencePosition) - toHk(state.centerOfMass1_50);
        std::uint32_t& referenceOrientation = motion.m_deactivationRefOrientation[which];
        const Vector4 turned = unpackOrientation(referenceOrientation) - toHk(state.rotation1_70);
        std::uint16_t& frames = motion.m_deactivationNumInactiveFrames[which];
        const int count = frames & kCountMask;
        // The count it had goes into the next 7 bits, then a switch of the solver's.
        const int history = (count << kCountBits) | (solverInfo.numInactiveFramesSelectFlag[which] << kSelectFlagShift);
        if (moved.lengthSquared3() > limits.maxDistSquared[which] || turned.dot4(turned) > limits.maxRotSquared[which]) {
            frames = std::uint16_t(history);
            referencePosition = {state.centerOfMass1_50.x, state.centerOfMass1_50.y, state.centerOfMass1_50.z, 0.0f};
            referenceOrientation = Vector4Util::packQuaternionIntoInt32(toHk(state.rotation1_70));
        } else {
            frames = std::uint16_t(history | (count >= kSaturated ? count : count + 1));
        }
    }
    return std::max(motion.m_deactivationNumInactiveFrames[0] & kCountMask,
                    motion.m_deactivationNumInactiveFrames[1] & kCountMask);
}

constexpr int kNoBodies = 0x7FFFFFFF;

} // namespace

// @func 0x00983378 hkRigidMotionUtilStep
void step(const StepInfo& stepInfo, Motion* const* motions, int count)
{
    for (int i = 0; i < count; ++i) {
        Motion& motion = *motions[i];
        if (motion.m_type == Motion::MotionFixed)
            continue;
        Vector4 linear = toHk(motion.m_linearVelocity);
        Vector4 angular = toHk(motion.m_angularVelocity);
        integrate(stepInfo, motion, linear, angular);
        motion.m_linearVelocity = fromHk(linear);
        motion.m_angularVelocity = fromHk(angular);
    }
}

// NOTE: name from its role.
// @func 0x00984100 hkRigidMotionUtilApplyAccumulatorsAndStep
int applyAccumulatorsAndStep(const SolverInfo& solverInfo, const StepInfo& stepInfo,
                             const SolverAccumulator* accumulators, Motion* const* motions, int count)
{
    int fewestInactiveFrames = kNoBodies;
    for (int i = 0; i < count; ++i) {
        Motion& motion = *motions[i];
        const SolverAccumulator& accum = accumulators[i];
        // Flat bodies tumble: their angular momentum is kept while they turn, not the velocity.
        const bool keepsMomentum = motion.m_type == Motion::MotionThinBoxInertia;
        Vector4 momentum;
        if (motion.m_type != Motion::MotionFixed && motion.m_type != Motion::MotionDynamic) {
            Vector4 linear = accum.integrationLinearVelocity;
            Vector4 angular = accum.integrationAngularVelocity;
            if (motion.m_type == Motion::MotionKeyframed) {
                linear = toHk(motion.m_linearVelocity);
                angular = toHk(motion.m_angularVelocity);
            } else {
                Vector4 newAngular = accum.angularVelocity;
                if (!turnsUniformly(motion)) {
                    const Matrix3 rotation = worldFromBody(motion);
                    if (keepsMomentum)
                        momentum = angularMomentum(motion, newAngular);
                    newAngular = rotatedDir(rotation, newAngular);
                    angular = rotatedDir(rotation, angular);
                }
                motion.m_linearVelocity = fromHk(accum.linearVelocity);
                motion.m_angularVelocity = fromHk(newAngular);
            }
            integrate(stepInfo, motion, linear, angular);
        }
        if (keepsMomentum)
            motion.m_angularVelocity = fromHk(angularVelocityOf(motion, momentum));
        limitVelocities(motion);
        fewestInactiveFrames = std::min(fewestInactiveFrames, updateDeactivation(solverInfo, motion));
    }
    return fewestInactiveFrames;
}

// NOTE: name from its role.
// @func 0x00984E48 hkRigidMotionUtilApplyForcesAndStep
int applyForcesAndStep(const SolverInfo& solverInfo, const StepInfo& stepInfo, const Vector4& gravityStep,
                       Motion* const* motions, int count)
{
    int fewestInactiveFrames = kNoBodies;
    for (int i = 0; i < count; ++i) {
        Motion& motion = *motions[i];
        if (motion.m_type == Motion::MotionFixed)
            continue;
        Vector4 linear = toHk(motion.m_linearVelocity);
        Vector4 angular = toHk(motion.m_angularVelocity);
        if (motion.m_type != Motion::MotionKeyframed) {
            if (motion.m_type != Motion::MotionCharacter)   // characters fall by their controller
                linear = linear + gravityStep * halfToFloat(motion.m_gravityFactor);
            linear = linear * dampingFactor(motion.m_linearDamping, stepInfo.deltaTime);
            angular = angular * dampingFactor(motion.m_angularDamping, stepInfo.deltaTime);
        }
        const bool keepsMomentum = motion.m_type == Motion::MotionThinBoxInertia;
        Vector4 momentum;
        if (keepsMomentum)
            momentum = angularMomentum(motion, rotatedInverseDir(worldFromBody(motion), angular));

        integrate(stepInfo, motion, linear, angular);
        motion.m_linearVelocity = fromHk(linear);
        motion.m_angularVelocity = fromHk(angular);
        if (keepsMomentum) {
            motion.m_angularVelocity = fromHk(angularVelocityOf(motion, momentum));
            limitVelocities(motion);
        }
        fewestInactiveFrames = std::min(fewestInactiveFrames, updateDeactivation(solverInfo, motion));
    }
    return fewestInactiveFrames;
}

// NOTE: the kinetic energy (per unit of mass, spin counted at no more than a metre from the
// centre) is compared with the w of the reference position the check last used.
// @func 0x00983988 hkRigidMotionUtilCanDeactivateFinal
bool canDeactivateFinal(Motion* const* motions, int count)
{
    for (int i = 0; i < count; ++i) {
        const Motion& motion = *motions[i];
        const float radius = std::min(motion.m_objectRadius, 1.0f);
        const float energy = 0.25f * (toHk(motion.m_linearVelocity).lengthSquared3() +
                                      radius * radius * toHk(motion.m_angularVelocity).lengthSquared3()) - 0.01f;
        constexpr int kCountMask = 0x7F;
        const bool secondIsOlder = (motion.m_deactivationNumInactiveFrames[0] & kCountMask) <=
                                   (motion.m_deactivationNumInactiveFrames[1] & kCountMask);
        if (motion.m_deactivationRefPosition[secondIsOlder ? 1 : 0].w < energy)
            return false;
    }
    return true;
}

} // namespace hk::RigidMotionUtil
