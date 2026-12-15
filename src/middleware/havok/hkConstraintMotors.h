// The constraint motors (hkpConstraintMotor and its limited-force subclasses): each can
// clone itself, which copies its settings into a new motor with one reference.
#pragma once
#include <cstdint>

#include "middleware/havok/hkReferencedObject.h"

namespace hk {

class ConstraintMotor : public ReferencedObject {
public:
    virtual ConstraintMotor* clone() const = 0;

protected:
    ConstraintMotor() = default;
    // A copy is a new object: fresh reference count, same settings.
    ConstraintMotor(const ConstraintMotor& other) : ReferencedObject(), m_type(other.m_type) {}

    std::uint8_t m_type = 0;   // +0x08 MotorType
};

class LimitedForceConstraintMotor : public ConstraintMotor {
protected:
    static constexpr std::uint8_t kTypeSpringDamper = 3;
    float m_minForce = 0.0f;   // +0x0C
    float m_maxForce = 0.0f;   // +0x10
};

// Drives towards the target position with a damped velocity, recovering at
// proportional and constant speeds.
class PositionConstraintMotor : public LimitedForceConstraintMotor {
public:
    PositionConstraintMotor* clone() const override;

private:
    float m_tau = 0.0f;
    float m_damping = 0.0f;
    float m_proportionalRecoveryVelocity = 0.0f;
    float m_constantRecoveryVelocity = 0.0f;
};

class SpringDamperConstraintMotor : public LimitedForceConstraintMotor {
public:
    // A spring with the given stiffness and damping whose force is limited to
    // [-maxForce, maxForce].
    SpringDamperConstraintMotor(float springConstant, float springDamping, float maxForce);
    SpringDamperConstraintMotor* clone() const override;

private:
    float m_springConstant = 0.0f;
    float m_springDamping = 0.0f;
};

class VelocityConstraintMotor : public LimitedForceConstraintMotor {
public:
    VelocityConstraintMotor* clone() const override;

private:
    float m_tau = 0.0f;
    float m_velocityTarget = 0.0f;
    bool m_useVelocityTargetFromConstraintTargets = false;
};

// Calls back into user code; the clone shares the callback and its user data.
class CallbackConstraintMotor : public LimitedForceConstraintMotor {
public:
    CallbackConstraintMotor* clone() const override;

private:
    std::uint32_t m_callbackType = 0;
    void* m_callbackFunc = nullptr;
    std::uint32_t m_userData0 = 0;
    std::uint32_t m_userData1 = 0;
    std::uint32_t m_userData2 = 0;
};

} // namespace hk
