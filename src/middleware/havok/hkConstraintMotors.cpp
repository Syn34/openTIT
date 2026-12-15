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

} // namespace hk
