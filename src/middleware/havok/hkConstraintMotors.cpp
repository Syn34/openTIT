// Constraint motor cloning; see hkConstraintMotors.h. A copy starts with one reference
// (the ReferencedObject copy constructor resets the count).
#include "middleware/havok/hkConstraintMotors.h"

#include <algorithm>
#include <cmath>

#include "middleware/havok/hkJacobianSchemaWriter.h"

namespace hk {

// @func 0x00915C48 hkpPositionConstraintMotor::clone
PositionConstraintMotor* PositionConstraintMotor::clone() const { return new PositionConstraintMotor(*this); }

// @func 0x00915DA4 hkpSpringDamperConstraintMotor::clone
SpringDamperConstraintMotor* SpringDamperConstraintMotor::clone() const
{
    return new SpringDamperConstraintMotor(*this);
}

// @func 0x00915F3C hkpVelocityConstraintMotor::clone
VelocityConstraintMotor* VelocityConstraintMotor::clone() const { return new VelocityConstraintMotor(*this); }

// @func 0x00915AE4 hkpCallbackConstraintMotor::clone
CallbackConstraintMotor* CallbackConstraintMotor::clone() const { return new CallbackConstraintMotor(*this); }

// @func 0x00915E60 hkpSpringDamperConstraintMotor::hkpSpringDamperConstraintMotor
SpringDamperConstraintMotor::SpringDamperConstraintMotor(float springConstant, float springDamping,
                                                         float maxForce)
    : m_springConstant(springConstant), m_springDamping(springDamping)
{
    m_type = kTypeSpringDamper;
    m_minForce = -maxForce;
    m_maxForce = maxForce;
}

PositionConstraintMotor::PositionConstraintMotor(const Settings& settings)
    : m_tau(settings.tau), m_damping(settings.damping),
      m_proportionalRecoveryVelocity(settings.proportionalRecoveryVelocity),
      m_constantRecoveryVelocity(settings.constantRecoveryVelocity)
{
    m_type = kTypePosition;
    m_minForce = settings.minForce;
    m_maxForce = settings.maxForce;
}

VelocityConstraintMotor::VelocityConstraintMotor(const Settings& settings)
    : m_tau(settings.tau), m_velocityTarget(settings.velocityTarget),
      m_useVelocityTargetFromConstraintTargets(settings.useVelocityTargetFromConstraintTargets)
{
    m_type = kTypeVelocity;
    m_minForce = settings.minForce;
    m_maxForce = settings.maxForce;
}

// The motor recovers a share of the position error per second plus a constant speed; what
// would go beyond that budget is left for later. It never overshoots the target.
void PositionConstraintMotor::toSolverParams(const solver::MotorSolverInput& input,
                                             solver::MotorSolverParams& out) const
{
    const float error = input.positionError;
    const float proportional = error * m_proportionalRecoveryVelocity * input.frameDeltaTime;
    const float constant = m_constantRecoveryVelocity * input.frameDeltaTime;
    const float rest = error - proportional;
    float recovery = error;
    if (std::fabs(rest) > constant)
        recovery = proportional + (rest > 0.0f ? constant : -constant);
    const float lowest = -std::fabs(error) - input.previousError;
    const float highest = std::fabs(error) - input.previousError;
    recovery = std::min(std::max(recovery, lowest), highest);

    out.error = input.previousError;
    out.targetVelocity = (input.deltaTarget + recovery) * input.frameInvDeltaTime;
    out.maxForce = m_maxForce;
    out.minForce = -m_maxForce;
    out.tau = m_tau;
    out.damping = m_damping;
}

void VelocityConstraintMotor::toSolverParams(const solver::MotorSolverInput& input,
                                             solver::MotorSolverParams& out) const
{
    out.error = input.previousError;
    out.targetVelocity = m_useVelocityTargetFromConstraintTargets
                             ? (input.deltaTarget + input.positionError) * input.frameInvDeltaTime
                             : m_velocityTarget;
    out.maxForce = m_maxForce;
    out.minForce = m_minForce;
    out.tau = m_tau;
    out.damping = m_tau;
}

// An implicit spring: over one step the row gives in by k dt^2 / m and c dt / m.
void SpringDamperConstraintMotor::toSolverParams(const solver::MotorSolverInput& input,
                                                 solver::MotorSolverParams& out) const
{
    const float dt = input.subStepDeltaTime;
    const float inverseMass = 1.0f / input.effectiveMass;
    out.error = input.deltaTarget + input.positionError;
    out.targetVelocity = 0.0f;
    out.maxForce = m_maxForce;
    out.minForce = m_minForce;
    out.tau = std::clamp(m_springConstant * dt * dt * inverseMass, 0.0f, 1.0f);
    out.damping = std::clamp(m_springDamping * dt * inverseMass, 0.0f, 1.0f);
}

void CallbackConstraintMotor::toSolverParams(const solver::MotorSolverInput& input,
                                             solver::MotorSolverParams& out) const
{
    m_callbackFunc(this, &input, &out);
}

} // namespace hk
