// The solver records of constraint atoms; see hkConstraintJacobians.h.
#include "middleware/havok/hkConstraintJacobians.h"

#include <algorithm>
#include <cmath>

#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkContactAtomUtil.h"
#include "middleware/havok/hkFastMath.h"
#include "middleware/havok/hkParametricCurve.h"
#include "middleware/havok/hkWorldCallbackUtil.h"

namespace hk::solver {

using namespace constraint;

namespace {

constexpr float kTwoPi = 6.28318531f;
constexpr float kTiny = 1.1920929e-7f;
// Stands for an initial angle of zero, which would mean "not set yet".
constexpr float kAlmostZeroAngle = 1.1920929e-8f;
constexpr std::uint8_t kResultStride = sizeof(SolverResult);

const Vector4 kAxisX{1.0f, 0.0f, 0.0f, 0.0f};

float length(const Vector4& v) { return std::sqrt(v.lengthSquared3()); }

Vector4 negated(const Vector4& v) { return {-v.x, -v.y, -v.z, 0.0f}; }

Vector4 toWorld(const Transform& transform, const Vector4& local)
{
    return transform.rotation.multiply(local) + transform.translation;
}

float largestInverseInertia(const SchemaMotion& motion)
{
    const Vector4& i = motion.invInertiaAndMass;
    return std::max({i.x, i.y, i.z});
}

Vector4 toInertiaFrame(const SchemaMotion& motion, const Vector4& world)
{
    const Matrix3& m = motion.rotation;
    return m.col[0] * world.x + m.col[1] * world.y + m.col[2] * world.z;
}

Vector4 worldAngularVelocity(const SchemaMotion& motion)
{
    const Vector4& v = motion.angularVelocity;
    const Matrix3& m = motion.rotation;
    return {m.col[0].dot3(v), m.col[1].dot3(v), m.col[2].dot3(v), 0.0f};
}

// The turn of `angle` that lies within half a revolution of `reference`.
float unwrapped(float angle, float reference)
{
    while (reference - angle > kPi)
        angle += kTwoPi;
    while (angle - reference > kPi)
        angle -= kTwoPi;
    return angle;
}

// How far a wheel has turned since the beginning. The runtime keeps its first angle, the last
// one and the number of whole turns between them.
float totalTurn(float angle, float initialAngle, float& previousAngle, std::int32_t& revolutions)
{
    if (angle - previousAngle > kPi)
        --revolutions;
    if (angle - previousAngle < -kPi)
        ++revolutions;
    previousAngle = angle;
    return float(revolutions) * kTwoPi + angle - initialAngle;
}

} // namespace

ConstraintJacobianBuilder::ConstraintJacobianBuilder(const SchemaBuildInfo& info, void* runtime, SchemaStream& stream)
    : m_info(info), m_runtime(static_cast<std::uint8_t*>(runtime)), m_stream(stream),
      m_stabilizationLimit(kRealMax)
{
    writeHeaderSchema(info, runtime, kResultStride, stream);
}

void ConstraintJacobianBuilder::skip(int numResults)
{
    m_stream.append(SchemaType::Skip, SkipRecord{std::uint8_t(numResults)});
    consumeResults(numResults);
}

// --- pivot frames ----------------------------------------------------------------------

void ConstraintJacobianBuilder::add(const SetLocalTransformsAtom& atom)
{
    for (int i = 0; i < 3; ++i) {
        m_a.axis[i] = m_info.transformA->rotation.multiply(atom.transformA.rotation.col[i]);
        m_b.axis[i] = m_info.transformB->rotation.multiply(atom.transformB.rotation.col[i]);
    }
    m_a.pivot = toWorld(*m_info.transformA, atom.transformA.translation);
    m_b.pivot = toWorld(*m_info.transformB, atom.transformB.translation);
}

void ConstraintJacobianBuilder::add(const SetLocalTranslationsAtom& atom)
{
    m_a.pivot = toWorld(*m_info.transformA, atom.translationA);
    m_b.pivot = toWorld(*m_info.transformB, atom.translationB);
}

// NOTE: the console leaves garbage in the pivots here; no constraint uses them afterwards.
void ConstraintJacobianBuilder::add(const SetLocalRotationsAtom& atom)
{
    for (int i = 0; i < 3; ++i) {
        m_a.axis[i] = m_info.transformA->rotation.multiply(atom.rotationA.col[i]);
        m_b.axis[i] = m_info.transformB->rotation.multiply(atom.rotationB.col[i]);
    }
}

// --- linear atoms ----------------------------------------------------------------------

void ConstraintJacobianBuilder::add(const SetupStabilizationAtom& atom)
{
    if (!atom.enabled)
        return;
    const SchemaMotion& a = *m_info.bodyA;
    const SchemaMotion& b = *m_info.bodyB;
    m_armA = toInertiaFrame(a, m_a.pivot - a.centerOfMass);
    m_armB = toInertiaFrame(b, m_b.pivot - b.centerOfMass);
    const auto pull = [](const SchemaMotion& motion, const Vector4& arm) {
        const float size = length(arm);
        return size > 0.0f ? largestInverseInertia(motion) / size : 0.0f;
    };
    const float strongest = std::max({pull(a, m_armA), pull(b, m_armB), kTiny});
    m_stabilizationLimit = atom.maxAngle * m_info.errorFactor / strongest;
}

void ConstraintJacobianBuilder::add(const BallSocketAtom& atom)
{
    constexpr std::uint8_t kMethodOld = 1;
    if (atom.solvingMethod == kMethodOld)
        addOldBallSocket(atom);
    else
        addStabilizedBallSocket(atom);
    consumeResults(3);
}

void ConstraintJacobianBuilder::noteViolation()
{
    if (m_info.violatedConstraints && m_info.violatedConstraints->size() < SchemaBuildInfo::kMaxViolatedConstraints)
        m_info.violatedConstraints->push_back(m_info.constraintInstance);
}

void ConstraintJacobianBuilder::addOldBallSocket(const BallSocketAtom& atom)
{
    const SchemaMotion& a = *m_info.bodyA;
    const SchemaMotion& b = *m_info.bodyB;
    // The error, less what the pivots' own turning about the bodies adds to it.
    const float stabilization = atom.velocityStabilizationFactor.toFloat() / m_info.rhsFactor;
    const Vector4 turningA = (m_a.pivot - a.centerOfMass).cross(worldAngularVelocity(a));
    const Vector4 turningB = (m_b.pivot - b.centerOfMass).cross(worldAngularVelocity(b));
    const Vector4 error = m_b.pivot - m_a.pivot + (turningB - turningA) * stabilization;
    if (error.lengthSquared3() > m_info.maxConstraintErrorSquared)
        noteViolation();

    LinearJacobian rows[3];
    buildBallSocketJacobian(m_a.pivot, m_b.pivot, m_info, rows);
    rows[0].linear.w = error.x * m_info.rhsFactor;
    rows[1].linear.w = error.y * m_info.rhsFactor;
    rows[2].linear.w = error.z * m_info.rhsFactor;
    const bool limited = atom.maxImpulse != kRealMax;
    for (LinearJacobian& row : rows) {
        if (limited)
            row.angularB.w = atom.maxImpulse;
        m_stream.append(limited ? SchemaType::LinearLimited1D : SchemaType::Linear1D, row);
    }
}

void ConstraintJacobianBuilder::addStabilizedBallSocket(const BallSocketAtom& atom)
{
    const auto lengthAndDirection = [](const Vector4& arm) {
        const float size = length(arm);
        Vector4 out = size > kTiny ? arm * (1.0f / size) : kAxisX;
        out.w = size;
        return out;
    };
    const auto weightedLength = [&](const SchemaMotion& motion, float size) {
        const float spin = largestInverseInertia(motion) * size * atom.inertiaStabilizationFactor;
        return spin > kTiny ? size * std::min(1.0f, motion.invInertiaAndMass.w / spin) : size;
    };
    constexpr float kUnlimited = 1.8446726e19f;   // the square of anything above overflows
    const SchemaMotion& a = *m_info.bodyA;
    const SchemaMotion& b = *m_info.bodyB;

    StabilizedBallSocketRecord record;
    const float limit = atom.maxImpulse >= kUnlimited ? atom.maxImpulse : atom.maxImpulse * atom.maxImpulse;
    record.maxImpulseSquared = {limit, limit, limit, limit};
    record.armA = lengthAndDirection(m_armA);
    record.armB = lengthAndDirection(m_armB);
    record.rhsFactor = m_info.errorFactor * m_info.tau;
    record.stabilizationLimit = m_stabilizationLimit;
    record.weightedArmA = weightedLength(a, record.armA.w);
    record.weightedArmB = weightedLength(b, record.armB.w);
    m_stream.append(SchemaType::StabilizedBallSocket, record);
    if ((m_a.pivot - m_b.pivot).lengthSquared3() > m_info.maxConstraintErrorSquared)
        noteViolation();
}

void ConstraintJacobianBuilder::add(const StiffSpringAtom& atom)
{
    const Vector4 between = m_a.pivot - m_b.pivot;
    const float distance = length(between);
    const Vector4 direction = distance * distance > 1.42109e-14f ? between * (1.0f / distance) : kAxisX;
    writeLinearSchemaWithRhs(m_a.pivot, direction, atom.length - distance, m_info, m_stream);
    consumeResults(1);
}

void ConstraintJacobianBuilder::add(const LinAtom& atom)
{
    writeLinearSchema(m_a.pivot, m_b.pivot, m_b.axis[atom.axisIndex], m_info, m_stream);
    consumeResults(1);
}

void ConstraintJacobianBuilder::add(const LinSoftAtom& atom)
{
    LinearSoftParams params;
    params.pivotA = m_a.pivot;
    params.pivotB = m_b.pivot;
    params.direction = m_b.axis[atom.axisIndex];
    params.tau = atom.tau;
    params.damping = atom.damping;
    writeLinearSoftSchema(params, m_info, m_stream);
    consumeResults(1);
}

void ConstraintJacobianBuilder::add(const LinLimitAtom& atom)
{
    writeLinearLimitSchema(m_a.pivot, m_b.pivot, m_b.axis[atom.axisIndex], atom.min, atom.max, m_info, m_stream);
    consumeResults(1);
}

void ConstraintJacobianBuilder::add(const LinFrictionAtom& atom)
{
    if (!atom.isEnabled || atom.maxFrictionForce <= 0.0f)
        return skip(1);
    writeLinearFrictionSchema(m_a.pivot, m_b.axis[atom.frictionAxis], results()->internalSolverData,
                              atom.maxFrictionForce, m_info, m_stream);
    consumeResults(1);
}

namespace {

MotorSolverInput motorInput(const SchemaBuildInfo& info, float effectiveMass, const SolverResult& result)
{
    MotorSolverInput input;
    input.effectiveMass = effectiveMass;
    input.subStepDeltaTime = info.subStepDeltaTime;
    input.frameDeltaTime = info.frameDeltaTime;
    input.frameInvDeltaTime = info.frameInvDeltaTime;
    input.previousError = result.internalSolverData;
    return input;
}

} // namespace

void ConstraintJacobianBuilder::add(const LinMotorAtom& atom)
{
    if (!atom.isEnabled || !atom.motor)
        return skip(1);
    auto& initialized = runtimeAt<std::uint8_t>(atom.initializedOffset);
    auto& previousTarget = runtimeAt<float>(atom.previousTargetPositionOffset);
    if (!initialized)
        previousTarget = atom.targetPosition;

    const Vector4& axis = m_b.axis[atom.motorAxis];
    LinearJacobian row;
    const float effectiveMass = buildLinearJacobianWithEffectiveMass(axis, m_a.pivot, m_info, row);
    MotorSolverInput input = motorInput(m_info, effectiveMass, *results());
    input.deltaTarget = atom.targetPosition - previousTarget;
    input.positionError = previousTarget - axis.dot3(m_a.pivot - m_b.pivot);
    MotorSolverParams params;
    convertMotorToSolverParams(*atom.motor, input, params);
    writeLinearMotorSchema(params, m_info, row, m_stream);
    previousTarget = atom.targetPosition;
    initialized = 1;
    consumeResults(1);
}

// --- angular atoms ---------------------------------------------------------------------

void ConstraintJacobianBuilder::addAxisAlignment(int freeAxis)
{
    const Vector4& axisA = m_a.axis[freeAxis];
    const Vector4& perpendicularB1 = m_b.axis[(freeAxis + 1) % 3];
    const Vector4& perpendicularB2 = m_b.axis[(freeAxis + 2) % 3];
    writeAngularSchema(axisA, perpendicularB2, perpendicularB1, m_info, m_stream);
    writeAngularSchema(axisA, negated(perpendicularB1), perpendicularB2, m_info, m_stream);
}

void ConstraintJacobianBuilder::add(const Ang2dAtom& atom)
{
    addAxisAlignment(atom.freeRotationAxis);
    consumeResults(2);
}

void ConstraintJacobianBuilder::add(const AngAtom& atom)
{
    if (atom.numConstrainedAxes == 2) {
        addAxisAlignment((atom.firstConstrainedAxis + 2) % 3);
    } else {
        for (int i = 0; i < atom.numConstrainedAxes; ++i) {
            const int axis = (atom.firstConstrainedAxis + i) % 3;
            writeAngularSchema(m_a.axis[(axis + 1) % 3], m_a.axis[axis], m_b.axis[(axis + 2) % 3], m_info, m_stream);
        }
    }
    consumeResults(atom.numConstrainedAxes);
}

float ConstraintJacobianBuilder::hingeAngle(int axis) const
{
    const Vector4& zeroA = m_a.axis[(axis + 1) % 3];
    const Vector4& sideB = m_b.axis[(axis + 2) % 3];
    return fastAtan2(sideB.dot3(zeroA), sideB.cross(m_b.axis[axis]).dot3(zeroA));
}

void ConstraintJacobianBuilder::add(const AngLimitAtom& atom)
{
    if (!atom.isEnabled)
        return skip(1);
    // The angle goes on counting past half a turn, from where the solver left it.
    const float angle = unwrapped(hingeAngle(atom.limitAxis), -results()->internalSolverData);
    writeAngularLimitSchema(m_a.axis[atom.limitAxis], atom.minAngle, atom.maxAngle, angle,
                            m_info.tau * atom.angularLimitsTauFactor, m_info, m_stream);
    consumeResults(1);
}

// The console does not look at isEnabled of the twist and cone limits.
void ConstraintJacobianBuilder::add(const TwistLimitAtom& atom)
{
    const Vector4& twistA = m_a.axis[atom.twistAxis];
    const Vector4& twistB = m_b.axis[atom.twistAxis];
    Vector4 axis;
    const float angle = calcRelativeAngle(twistA, twistB, m_a.axis[atom.refAxis], m_b.axis[atom.refAxis], axis);
    // The twist loses its meaning as the axes swing apart: 1 when they agree, 0 when opposed.
    const float agreement = 0.5f * length(twistA + twistB);
    writeAngularLimitSchema(axis, atom.minAngle, atom.maxAngle, angle,
                            m_info.tau * atom.angularLimitsTauFactor * agreement * agreement, m_info, m_stream);
    consumeResults(1);
}

void ConstraintJacobianBuilder::add(const ConeLimitAtom& atom)
{
    const Vector4& twistA = m_a.axis[atom.twistAxisInA];
    const Vector4& refB = m_b.axis[atom.refAxisInB];
    const Vector4 normal = twistA.cross(refB);
    const float lengthSquared = normal.lengthSquared3();
    if (lengthSquared < kTiny)
        return skip(1);

    const float sine = std::sqrt(lengthSquared);
    float angle = fastAtan2(sine, twistA.dot3(refB));
    const bool planeAngle = atom.angleMeasurementMode != 0;   // from the plane instead of from the axis
    if (planeAngle)
        angle = 0.5f * kPi - angle;
    const Vector4 axis = normal * ((planeAngle ? 1.0f : -1.0f) / sine);

    // With stabilization the limit works on an angle that trails behind the real one, so that
    // a joint starting outside its limits is not thrown back at once.
    if (atom.memOffsetToAngleOffset > 1) {
        float& offset = runtimeAt<float>(atom.memOffsetToAngleOffset);
        const float step = std::max(0.05f * offset, 0.5f * m_info.frameDeltaTime);
        const float solverAngle = -results()->internalSolverData;
        const float gained = solverAngle - (angle - offset);
        float newOffset = offset - step;
        angle = angle - offset + step;
        if (-gained > 0.5f * (0.5f * m_info.frameDeltaTime + 2.0f * step) && solverAngle != 0.0f) {
            newOffset -= gained;
            angle += gained;
        }
        offset = std::max(newOffset, kTiny);
    }
    writeAngularLimitSchema(axis, atom.minAngle, atom.maxAngle, angle, m_info.tau * atom.angularLimitsTauFactor, m_info,
                            m_stream);
    consumeResults(1);
}

void ConstraintJacobianBuilder::add(const AngFrictionAtom& atom)
{
    if (!atom.isEnabled || atom.maxFrictionTorque == 0.0f)
        return skip(atom.numFrictionAxes);
    float targets[3] = {};
    const int numAxes = std::min<int>(atom.numFrictionAxes, 3 - atom.firstFrictionAxis);
    for (int i = 0; i < numAxes; ++i)
        targets[i] = results()[i].internalSolverData;
    writeAngularFrictionSchemas(&m_a.axis[atom.firstFrictionAxis], targets, numAxes, atom.maxFrictionTorque, m_info,
                                m_stream);
    consumeResults(numAxes);
}

void ConstraintJacobianBuilder::addMotorRow(const ConstraintMotor& motor, const Vector4& axis, float target,
                                            float current, float& previousTarget, const SolverResult& result)
{
    AngularJacobian row;
    MotorSolverInput input = motorInput(m_info, buildAngularJacobian(axis, m_info, row), result);
    input.deltaTarget = target - previousTarget;
    input.positionError = previousTarget - current;
    MotorSolverParams params;
    convertMotorToSolverParams(motor, input, params);
    writeAngularMotorSchema(params, m_info, row, m_stream);
    previousTarget = target;
}

void ConstraintJacobianBuilder::add(const AngMotorAtom& atom)
{
    if (!atom.isEnabled || !atom.motor)
        return skip(1);
    float angle = hingeAngle(atom.motorAxis);
    // The limit beside the motor knows how many turns the hinge has made.
    if (const int offset = std::int16_t(atom.correspondingAngLimitSolverResultOffset))
        angle = unwrapped(angle, -runtimeAt<SolverResult>(offset).internalSolverData);
    auto& initialized = runtimeAt<std::uint8_t>(std::int16_t(atom.initializedOffset));
    auto& previousTarget = runtimeAt<float>(std::int16_t(atom.previousTargetAngleOffset));
    if (!initialized)
        previousTarget = angle;
    addMotorRow(*atom.motor, m_a.axis[atom.motorAxis], atom.targetAngle, angle, previousTarget, *results());
    initialized = 1;
    consumeResults(1);
}

void ConstraintJacobianBuilder::add(const RagdollMotorAtom& atom)
{
    if (!atom.isEnabled)
        return skip(3);
    // Where A's frame should be, as seen from B.
    Vector4 targetAxis[3];
    for (int i = 0; i < 3; ++i)
        targetAxis[i] = m_info.transformB->rotation.multiply(atom.targetBRca.col[i]);

    auto* initialized = &runtimeAt<std::uint8_t>(std::int16_t(atom.initializedOffset));
    auto* previousTargets = &runtimeAt<float>(std::int16_t(atom.previousTargetAnglesOffset));
    static constexpr int kReferenceAxis[3] = {1, 0, 0};
    for (int i = 0; i < 3; ++i) {
        if (!atom.motors[i]) {
            m_stream.append(SchemaType::Skip, SkipRecord{});
            continue;
        }
        const int ref = kReferenceAxis[i];
        Vector4 axis;
        const float current = calcRelativeAngle(m_a.axis[i], m_b.axis[i], m_a.axis[ref], m_b.axis[ref], axis);
        const float target = calcRelativeAngle(targetAxis[i], m_b.axis[i], targetAxis[ref], m_b.axis[ref], axis);
        if (!initialized[i]) {
            previousTargets[i] = current;
            initialized[i] = 1;
        }
        addMotorRow(*atom.motors[i], axis, target, current, previousTargets[i], results()[i]);
    }
    consumeResults(3);
}

// --- ropes and gears -------------------------------------------------------------------

void ConstraintJacobianBuilder::add(const PulleyAtom& atom)
{
    const auto split = [](const Vector4& rope, Vector4& direction) {
        const float size = length(rope);
        direction = size * size > kTiny ? rope * (1.0f / size) : kAxisX;
        return size;
    };
    const SchemaMotion& a = *m_info.bodyA;
    const SchemaMotion& b = *m_info.bodyB;
    const float leverage = atom.leverageOnBodyB;
    PulleyRecord record;
    Vector4 directionB;
    const float ropeA = split(atom.fixedPivotAinWorld - m_a.pivot, record.linearA);
    const float ropeB = split(m_b.pivot - atom.fixedPivotBinWorld, directionB);
    record.linearB = directionB * leverage;
    record.angularA = toInertiaFrame(a, (m_a.pivot - a.centerOfMass).cross(record.linearA));
    record.angularB = toInertiaFrame(b, record.linearB.cross(m_b.pivot - b.centerOfMass));
    const auto angularMass = [](const Vector4& arm, const Vector4& inverse) {
        return arm.x * arm.x * inverse.x + arm.y * arm.y * inverse.y + arm.z * arm.z * inverse.z;
    };
    const float inverseMass = leverage * leverage * b.invInertiaAndMass.w + a.invInertiaAndMass.w + kTiny +
                              angularMass(record.angularA, a.invInertiaAndMass) +
                              angularMass(record.angularB, b.invInertiaAndMass);
    record.linearA.w = (ropeA + leverage * ropeB - atom.ropeLength) * m_info.errorFactor;
    record.angularB.w = 0.0f;
    record.angularA.w = m_info.virtMassFactor / inverseMass;
    m_stream.append(SchemaType::Pulley, record);
    consumeResults(1);
}

void ConstraintJacobianBuilder::add(const RackAndPinionAtom& atom)
{
    const Vector4& pinionAxis = m_a.axis[0];
    const Vector4& rackAxis = m_b.axis[0];
    Vector4 pivotA = m_a.pivot;
    Vector4 pivotB = m_b.pivot;
    Vector4 reference;   // what the pinion's angle is measured against
    if (atom.isScrew) {
        if (std::fabs(rackAxis.dot3(pinionAxis)) < 0.1f)
            return consumeResults(1);
        reference = m_b.axis[1];
    } else {
        // The pinion touches the rack to the side of both axes.
        reference = rackAxis.cross(pinionAxis);
        const float size = length(reference);
        if (size < kTiny)
            return consumeResults(1);
        reference = reference * (1.0f / size);
        pivotA = pivotA + reference * atom.pinionRadiusOrScrewPitch;
        pivotB = pivotB + reference * atom.pinionRadiusOrScrewPitch;
    }
    const float angle = fastAtan2(m_a.axis[1].dot3(reference), m_a.axis[2].dot3(reference));
    const float travel = (pivotB - pivotA).dot3(rackAxis);

    float& initialAngle = runtimeAt<float>(atom.initialAngleOffset);
    float& previousAngle = runtimeAt<float>(atom.previousAngleOffset);
    if (initialAngle == 0.0f) {
        initialAngle = angle - travel / atom.pinionRadiusOrScrewPitch;
        if (initialAngle == 0.0f)
            initialAngle = kAlmostZeroAngle;
        previousAngle = angle;
    }
    const float turn =
        totalTurn(angle, initialAngle, previousAngle, runtimeAt<std::int32_t>(atom.revolutionCounterOffset));

    LinearSoftRecord record;
    LinearJacobian& row = record.jacobian;
    float wantedTravel = turn * atom.pinionRadiusOrScrewPitch;
    if (atom.isScrew) {
        // Turning about the axis counts along with moving along it. NOTE: by the pitch as it
        // stands; only the wanted travel below is per radian. The console does the same.
        const SchemaMotion& a = *m_info.bodyA;
        const SchemaMotion& b = *m_info.bodyB;
        const Vector4 turning = rackAxis * atom.pinionRadiusOrScrewPitch;
        const Vector4 armA = (pivotA - a.centerOfMass).cross(rackAxis) + turning;
        const Vector4 armB = rackAxis.cross(pivotB - b.centerOfMass) - turning;
        row.linear = rackAxis;
        row.angularA = toInertiaFrame(a, armA);
        row.angularB = toInertiaFrame(b, armB);
        const auto angularMass = [](const Vector4& arm, const Vector4& inverse) {
            return arm.x * arm.x * inverse.x + arm.y * arm.y * inverse.y + arm.z * arm.z * inverse.z;
        };
        const float diagonal = angularMass(row.angularA, a.invInertiaAndMass) +
                               angularMass(row.angularB, b.invInertiaAndMass) + a.invInertiaAndMass.w +
                               b.invInertiaAndMass.w + kTiny;
        row.angularA.w = m_info.virtMassFactor / diagonal;
        row.angularB.w = diagonal;
        wantedTravel /= kTwoPi;
    } else {
        buildLinearJacobianAtPivots(pivotA, pivotB, rackAxis, m_info, m_info.virtMassFactor, row);
        wantedTravel *= pinionAxis.cross(reference).dot3(rackAxis);
    }
    row.linear.w = (travel - wantedTravel) * m_info.rhsFactor;
    record.tau = m_info.tau;
    record.damping = m_info.damping;
    m_stream.append(SchemaType::LinearSoft1D, record);
    consumeResults(1);
}

void ConstraintJacobianBuilder::add(const CogWheelAtom& atom)
{
    // Each wheel's contact point lies towards the other wheel, square to its own axis.
    const Vector4 between = m_b.pivot - m_a.pivot;
    const auto towards = [](const Vector4& axis, const Vector4& v, Vector4& out) {
        const Vector4 square = axis.cross(v.cross(axis));
        const float size = length(square);
        if (size < kTiny)
            return false;
        out = square * (1.0f / size);
        return true;
    };
    const Vector4& axisA = m_a.axis[0];
    const Vector4& axisB = m_b.axis[0];
    Vector4 spokeA, spokeB;
    if (between.lengthSquared3() < 1.42109e-14f || !towards(axisA, between, spokeA) ||
        !towards(axisB, negated(between), spokeB))
        return consumeResults(1);
    const Vector4 rimA = m_a.pivot + spokeA * atom.cogWheelRadiusA;
    const Vector4 rimB = m_b.pivot + spokeB * atom.cogWheelRadiusB;
    const float angleA = fastAtan2(m_a.axis[1].dot3(spokeA), m_a.axis[2].dot3(spokeA));
    const float angleB = fastAtan2(m_b.axis[1].dot3(spokeB), m_b.axis[2].dot3(spokeB));

    float* initial = &runtimeAt<float>(atom.initialAnglesOffset);
    float* previous = &runtimeAt<float>(atom.previousAnglesOffset);
    auto* revolutions = &runtimeAt<std::int32_t>(atom.revolutionCountersOffset);
    if (initial[0] == 0.0f) {
        initial[0] = angleA != 0.0f ? angleA : kAlmostZeroAngle;
        initial[1] = angleB != 0.0f ? angleB : kAlmostZeroAngle;
        previous[0] = angleA;
        previous[1] = angleB;
    }
    const float travelA = totalTurn(angleA, initial[0], previous[0], revolutions[0]) * atom.cogWheelRadiusA;
    const float travelB = totalTurn(angleB, initial[1], previous[1], revolutions[1]) * atom.cogWheelRadiusB;

    // Both rims move along the mean of their tangents.
    const Vector4 tangentA = axisA.cross(spokeA);
    const Vector4 tangentB = axisB.cross(spokeB);
    const bool sameWay = tangentA.dot3(tangentB) > 0.0f;
    const Vector4 sum = sameWay ? tangentA + tangentB : tangentA - tangentB;
    const Vector4 direction = sum * (1.0f / length(sum));

    LinearSoftRecord record;
    buildLinearJacobianAtPivots(rimA, rimB, direction, m_info, m_info.virtMassFactor, record.jacobian);
    record.jacobian.linear.w = -(travelA + (sameWay ? -travelB : travelB)) * m_info.rhsFactor;
    record.tau = m_info.tau;
    record.damping = m_info.damping;
    m_stream.append(SchemaType::LinearSoft1D, record);
    consumeResults(1);
}

// --- whole constraints -----------------------------------------------------------------

namespace {

void buildUnmodified(const ConstraintSource& source, const SchemaBuildInfo& info, void* runtime, SchemaStream& stream)
{
    if (source.contact)
        return buildContactJacobian(*source.contact, info, stream);

    using Type = ConstraintDataBase::Type;
    const ConstraintDataBase& data = *source.data;
    if (data.getType() == Type::Malleable)
        return buildMalleableJacobian(static_cast<const MalleableData&>(data), info, runtime, stream);
    if (data.getType() == Type::Breakable) {
        const auto& breakable = static_cast<const BreakableData&>(data);
        auto* own = static_cast<std::uint8_t*>(runtime) + breakable.m_childRuntimeSize;
        buildBreakableJacobian(breakable, info, runtime, *reinterpret_cast<BreakableRuntime*>(own), stream);
        return;
    }

    ConstraintJacobianBuilder builder(info, runtime, stream);
    const auto add = [&](const auto&... atoms) { (builder.add(atoms), ...); };
    switch (data.getType()) {
    case Type::BallAndSocket: {
        const auto& a = static_cast<const BallAndSocketData&>(data).m_atoms;
        return add(a.pivots, a.setupStabilization, a.ballSocket);
    }
    case Type::Hinge: {
        const auto& a = static_cast<const HingeData&>(data).m_atoms;
        return add(a.transforms, a.setupStabilization, a.twoDofAngular, a.ballSocket);
    }
    case Type::LimitedHinge: {
        const auto& a = static_cast<const LimitedHingeData&>(data).m_atoms;
        return add(a.transforms, a.setupStabilization, a.angMotor, a.angFriction, a.angLimit, a.twoDofAngular,
                   a.ballSocket);
    }
    case Type::PointToPlane: {
        const auto& a = static_cast<const PointToPlaneData&>(data).m_atoms;
        return add(a.transforms, a.lin);
    }
    case Type::Prismatic: {
        const auto& a = static_cast<const PrismaticData&>(data).m_atoms;
        return add(a.transforms, a.motor, a.friction, a.ang, a.lin0, a.lin1, a.linLimit);
    }
    case Type::Ragdoll: {
        const auto& a = static_cast<const RagdollData&>(data).m_atoms;
        return add(a.transforms, a.setupStabilization, a.ragdollMotors, a.angFriction, a.twistLimit, a.coneLimit,
                   a.planesLimit, a.ballSocket);
    }
    case Type::StiffSpring: {
        const auto& a = static_cast<const StiffSpringData&>(data).m_atoms;
        return add(a.pivots, a.spring);
    }
    case Type::Wheel: {
        const auto& a = static_cast<const WheelData&>(data).m_atoms;
        return add(a.suspensionBase, a.lin0Limit, a.lin0Soft, a.lin1, a.lin2, a.steeringBase, a.twoDofAngular);
    }
    case Type::Pulley: {
        const auto& a = static_cast<const PulleyData&>(data).m_atoms;
        return add(a.translations, a.pulley);
    }
    case Type::Rotational: {
        const auto& a = static_cast<const RotationalData&>(data).m_atoms;
        return add(a.rotations, a.ang);
    }
    case Type::RackAndPinion: {
        const auto& a = static_cast<const RackAndPinionData&>(data).m_atoms;
        return add(a.transforms, a.rackAndPinion);
    }
    case Type::CogWheel: {
        const auto& a = static_cast<const CogWheelData&>(data).m_atoms;
        return add(a.transforms, a.cogWheels);
    }
    case Type::HingeLimits: {
        const auto& a = static_cast<const HingeLimitsData&>(data).m_atoms;
        return add(a.rotations, a.angLimit, a.twoDofAngular);
    }
    case Type::RagdollLimits: {
        const auto& a = static_cast<const RagdollLimitsData&>(data).m_atoms;
        return add(a.rotations, a.twistLimit, a.coneLimit, a.planesLimit);
    }
    default:
        return;   // bridged datas and chains
    }
}

// Under a soft contact the solver works with less stiffness, and a deep point is taken for an
// old penetration down to the depth the greatest acceleration can deal with.
void applySoftContact(const ConstraintModifier& modifier, SimpleContactConstraintAtom* contact, SchemaBuildInfo& info)
{
    const float tau = modifier.first.x;
    const float maxAcceleration = modifier.first.y;
    info.tau *= tau;
    info.damping *= tau;
    info.virtMassFactor *= tau;
    if (!contact)
        return;
    const float solvable = maxAcceleration * info.deltaTime * info.subStepDeltaTime / tau;
    for (int i = 0; i < contact->numContactPoints; ++i) {
        float& tolerated = contact->pointProperties(i).m_internalDataA;
        tolerated = std::min(tolerated, contact->point(i).separatingNormal.w + solvable);
    }
}

Vector4 scaled(const Vector4& a, const Vector4& b) { return {a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w}; }

// Angular velocity (inertia frame) to the velocity of a point displaced by `offset`.
Matrix3 velocityOfOffset(const Vector4& offset, const SchemaMotion& motion, float sign)
{
    Matrix3 cross;
    cross.setCrossSkewSymmetric(offset);
    Matrix3 result;
    result.setMulTransposed(cross, motion.rotation);
    result.mul(sign);
    return result;
}

} // namespace

// The atoms are walked in the order the data holds them; on the console they are one block of
// memory and the modifiers' own atoms point at it.
// @func 0x00A89588 hkpJacobianSchemaBuilder::buildJacobian (NOTE: name not recovered)
void buildConstraintJacobian(const ConstraintSource& source, const ConstraintModifier* modifiers,
                             const SchemaBuildInfo& info, void* runtime, SchemaStream& stream)
{
    if (!modifiers)
        return buildUnmodified(source, info, runtime, stream);

    const auto* child = static_cast<const atoms::ModifierAtomView*>(modifiers->child);
    const bool childIsModifier = child && child->type >= atoms::kModifierSoftContact;
    const auto buildChild = [&](const SchemaBuildInfo& childInfo) {
        buildConstraintJacobian(source, childIsModifier ? static_cast<const ConstraintModifier*>(child) : nullptr,
                                childInfo, runtime, stream);
    };
    // Modifiers that change the bodies tell the solver before and after the rows they affect;
    // it needs to know the bodies by then.
    const auto openConstraint = [&] { writeHeaderSchema(info, runtime, kResultStride, stream); };
    SchemaBuildInfo changed = info;
    SchemaMotion a = *info.bodyA;
    SchemaMotion b = *info.bodyB;
    changed.bodyA = &a;
    changed.bodyB = &b;

    switch (modifiers->type) {
    case atoms::kModifierIgnoreConstraint:
        return;
    case atoms::kModifierSoftContact:
        applySoftContact(*modifiers, source.contact, changed);
        return buildChild(changed);
    case atoms::kModifierViscousSurface:
        if (source.contact)
            resetContactFriction(source.contact->info);
        return buildChild(info);
    case atoms::kModifierMassChanger:
        openConstraint();
        a.invInertiaAndMass = scaled(a.invInertiaAndMass, modifiers->first);
        b.invInertiaAndMass = scaled(b.invInertiaAndMass, modifiers->second);
        writeVectorPairSchema(a.invInertiaAndMass, b.invInertiaAndMass, stream);
        buildChild(changed);
        writeVectorPairSchema(info.bodyA->invInertiaAndMass, info.bodyB->invInertiaAndMass, stream);
        return;
    case atoms::kModifierMovingSurface: {
        // The surface runs along the contact plane: one of the bodies takes on its velocity
        // for as long as the contact is solved. Always directly above a contact atom.
        SimpleContactConstraintAtom& contact = *source.contact;
        writeHeaderSchema(info, contact.properties(0), contact.contactPointPropertiesStriding, stream);
        const bool surfaceOnB = info.bodyAOffset == 0;   // A is the fixed body
        const Vector4 wanted = surfaceOnB ? negated(modifiers->first) : modifiers->first;
        const Vector4& normal = contact.point(0).separatingNormal;
        const Vector4 velocity = negated(wanted - normal * normal.dot3(wanted));
        SchemaMotion& body = surfaceOnB ? b : a;
        body.linearVelocity = body.linearVelocity + velocity;
        writeVectorAndIndexSchema(velocity, surfaceOnB ? 1 : 0, stream);
        buildContactJacobian(contact, changed, stream, false);
        writeVectorAndIndexSchema(negated(velocity), surfaceOnB ? 1 : 0, stream);
        return;
    }
    case atoms::kModifierCenterOfMassChanger: {
        openConstraint();
        const Vector4 offsetA = info.transformA->rotation.multiply(modifiers->first);
        const Vector4 offsetB = info.transformB->rotation.multiply(modifiers->second);
        a.centerOfMass = a.centerOfMass + offsetA;
        b.centerOfMass = b.centerOfMass + offsetB;
        const Matrix3 toOffsetA = velocityOfOffset(offsetA, a, -1.0f);
        const Matrix3 toOffsetB = velocityOfOffset(offsetB, b, -1.0f);
        const auto times = [](const Matrix3& m, const Vector4& v) {
            return m.col[0] * v.x + m.col[1] * v.y + m.col[2] * v.z;
        };
        a.linearVelocity = a.linearVelocity + times(toOffsetA, a.angularVelocity);
        b.linearVelocity = b.linearVelocity + times(toOffsetB, b.angularVelocity);
        writeMatrixPairSchema(toOffsetA, toOffsetB, stream);
        buildChild(changed);
        writeMatrixPairSchema(velocityOfOffset(offsetA, a, 1.0f), velocityOfOffset(offsetB, b, 1.0f), stream);
        return;
    }
    default:
        return;
    }
}

// --- constraints behind a bridge atom --------------------------------------------------

// NOTE: the console calls the path through its virtual interface; the polyline is the only
// kind of curve there is.
// @func 0x0090ECD0 hkpPointToPathConstraintData::buildJacobian
void buildPointToPathJacobian(const PointToPathData& data, const LinearParametricCurve& path,
                              const SchemaBuildInfo& info, PointToPathRuntime& runtime, SchemaStream& stream)
{
    using Orientation = PointToPathData::OrientationType;
    writeHeaderSchema(info, &runtime, kResultStride, stream);

    const auto compose = [](const Transform& parent, const Transform& local) {
        Transform world;
        for (int i = 0; i < 3; ++i)
            world.rotation.col[i] = parent.rotation.multiply(local.rotation.col[i]);
        world.translation = toWorld(parent, local.translation);
        return world;
    };
    const Transform pathFrame = compose(*info.transformB, data.m_transformB);
    const Transform pivotFrame = compose(*info.transformA, data.m_transformOSA);
    const Vector4& pivot = pivotFrame.translation;

    Vector4 point, tangent;
    const Vector4 pivotOnPath = pathFrame.rotation.multiplyTransposed(pivot - pathFrame.translation);
    runtime.parameter = path.getNearestPoint(runtime.parameter, pivotOnPath, point);
    point = toWorld(pathFrame, point);
    path.getTangent(runtime.parameter, tangent);
    tangent = pathFrame.rotation.multiply(tangent);
    // A direction square to the path, from whichever of two fixed vectors is further from it.
    const Vector4 fromDiagonal = tangent.cross({1.0f, 1.0f, 1.0f, 0.0f});
    const Vector4 fromX = tangent.cross(kAxisX);
    Vector4 side = fromX.lengthSquared3() > fromDiagonal.lengthSquared3() ? fromX : fromDiagonal;
    side = side * (1.0f / length(side));
    const Vector4 otherSide = tangent.cross(side);
    // A point behind the pivot by the way it has come: distances to it are path lengths.
    const Vector4 start = pivot - tangent * path.getLengthFromStart(runtime.parameter);

    if (data.m_maxFrictionForce > 0.0f)
        writeLinearFrictionSchema(start, tangent, runtime.results[0].internalSolverData, data.m_maxFrictionForce, info,
                                  stream);
    writeLinearSchema(pivot, point, side, info, stream);
    writeLinearSchema(pivot, point, otherSide, info, stream);

    if (data.m_angularConstrainedDOF >= Orientation::AllowSpin) {
        const Vector4* axis = pivotFrame.rotation.col;   // the pivot's x axis follows the tangent
        writeAngularSchema(tangent, axis[1], axis[2], info, stream);
        writeAngularSchema(tangent, negated(axis[2]), axis[1], info, stream);
        if (data.m_angularConstrainedDOF == Orientation::ToPath) {
            Vector4 binormal;
            path.getBinormal(runtime.parameter, binormal);
            binormal = pathFrame.rotation.multiply(binormal);
            writeAngularSchema(axis[2], axis[0], negated(binormal), info, stream);
        }
    }
    if (!path.isClosedLoop())
        writeLinearLimitSchema(pivot, start, tangent, path.getLengthFromStart(path.getStart()),
                               path.getLengthFromStart(path.getEnd()), info, stream);
}

// NOTE: the console also takes the constraint out of the world from here; the port leaves
// that to the caller.
// @func 0x00910ACC hkpBreakableConstraintData::buildJacobian
bool buildBreakableJacobian(const BreakableData& data, const SchemaBuildInfo& info, void* childRuntime,
                            BreakableRuntime& runtime, SchemaStream& stream)
{
    if (runtime.isBroken) {
        writeHeaderSchema(info, childRuntime, kResultStride, stream);
        return data.m_removeWhenBroken;
    }
    const auto store = [](const Vector4& v, float (&out)[3]) {
        out[0] = v.x;
        out[1] = v.y;
        out[2] = v.z;
    };
    store(info.bodyA->linearVelocity, runtime.linearVelocityA);
    store(info.bodyB->linearVelocity, runtime.linearVelocityB);
    store(info.bodyA->angularVelocity, runtime.angularVelocityA);
    store(info.bodyB->angularVelocity, runtime.angularVelocityB);
    buildUnmodified({nullptr, data.m_constraintData}, info, childRuntime, stream);
    return false;
}

// @func 0x00910D90 hkpBreakableConstraintData exit-solver callback (NOTE: name not recovered)
void checkBreakableResults(const BreakableData& data, ConstraintInstanceImpl& instance, SchemaMotion& bodyA,
                           SchemaMotion& bodyB, void* childRuntime, BreakableRuntime& runtime)
{
    constexpr std::uint8_t kCallAfterSolver = 0x4;   // NOTE: name a guess
    auto* results = static_cast<SolverResult*>(childRuntime);
    const int numResults = data.m_childNumSolverResults;
    const float limit = data.m_solverResultLimit;
    float impulseSquared = 0.0f;
    for (int i = 0; i < numResults; ++i)
        impulseSquared += results[i].impulseApplied * results[i].impulseApplied;

    if (!runtime.isBroken && impulseSquared > limit * limit) {
        const float impulse = std::sqrt(impulseSquared);
        runtime.isBroken = true;
        instance.getInternal()->callbackRequest &= std::uint8_t(~kCallAfterSolver);
        WorldLink* world = instance.entityA()->world;
        const ConstraintBrokenEvent event{world, &instance, impulse, limit};
        fireConstraintBroken(event);
        if (world && world->listeners)
            WorldCallbackUtil::fireConstraintBroken(*world->listeners, event);

        if (data.m_revertBackVelocityOnBreak) {
            const float kept = limit / impulse;
            const auto revert = [kept](Vector4& velocity, const float (&before)[3]) {
                velocity.x = before[0] + (velocity.x - before[0]) * kept;
                velocity.y = before[1] + (velocity.y - before[1]) * kept;
                velocity.z = before[2] + (velocity.z - before[2]) * kept;
            };
            revert(bodyA.linearVelocity, runtime.linearVelocityA);
            revert(bodyB.linearVelocity, runtime.linearVelocityB);
            revert(bodyA.angularVelocity, runtime.angularVelocityA);
            revert(bodyB.angularVelocity, runtime.angularVelocityB);
        }
    }
    for (int i = 0; i < numResults; ++i)
        results[i].impulseApplied = 0.0f;
}

// @func 0x009157DC hkpMalleableConstraintData::buildJacobian
void buildMalleableJacobian(const MalleableData& data, const SchemaBuildInfo& info, void* runtime,
                            SchemaStream& stream)
{
    SchemaBuildInfo softened = info;
    softened.virtMassFactor *= data.m_strength;
    buildUnmodified({nullptr, data.m_constraintData}, softened, runtime, stream);
}

} // namespace hk::solver
