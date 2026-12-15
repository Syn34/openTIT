// Constraint motor cloning; see hkConstraintMotors.h. A copy starts with one reference
// (the ReferencedObject copy constructor resets the count).
#include "middleware/havok/hkConstraintMotors.h"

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

} // namespace hk
