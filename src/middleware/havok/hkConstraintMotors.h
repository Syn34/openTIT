// The constraint motors (hkpConstraintMotor and its limited-force subclasses): each can
// clone itself, which copies its settings into a new motor with one reference.
#pragma once
#include <cstdint>

#include "middleware/havok/hkReferencedObject.h"

namespace hk {

namespace solver {
struct MotorSolverInput;
struct MotorSolverParams;
} // namespace solver

class ConstraintMotor : public ReferencedObject {
public:
    virtual ConstraintMotor* clone() const = 0;
    // The motor's part of its solver row for this step (hkJacobianSchemaWriter.h).
    // NOTE: the console switches on the motor type in one function (0x00A94E50).
    virtual void toSolverParams(const solver::MotorSolverInput& input, solver::MotorSolverParams& out) const = 0;

protected:
    ConstraintMotor() = default;
    // A copy is a new object: fresh reference count, same settings.
    ConstraintMotor(const ConstraintMotor& other) : ReferencedObject(), m_type(other.m_type) {}

    std::uint8_t m_type = 0;   // +0x08 MotorType
};

class LimitedForceConstraintMotor : public ConstraintMotor {
protected:
    static constexpr std::uint8_t kTypePosition = 1, kTypeVelocity = 2, kTypeSpringDamper = 3;
    float m_minForce = 0.0f;   // +0x0C
    float m_maxForce = 0.0f;   // +0x10
};

// Drives towards the target position with a damped velocity, recovering at
// proportional and constant speeds.
class PositionConstraintMotor : public LimitedForceConstraintMotor {
public:
    struct Settings {
        float minForce, maxForce, tau, damping, proportionalRecoveryVelocity, constantRecoveryVelocity;
    };
    explicit PositionConstraintMotor(const Settings& settings);
    PositionConstraintMotor* clone() const override;
    void toSolverParams(const solver::MotorSolverInput& input, solver::MotorSolverParams& out) const override;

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
    void toSolverParams(const solver::MotorSolverInput& input, solver::MotorSolverParams& out) const override;

private:
    float m_springConstant = 0.0f;
    float m_springDamping = 0.0f;
};

class VelocityConstraintMotor : public LimitedForceConstraintMotor {
public:
    struct Settings {
        float minForce, maxForce, tau, velocityTarget;
        bool useVelocityTargetFromConstraintTargets;
    };
    explicit VelocityConstraintMotor(const Settings& settings);
    VelocityConstraintMotor* clone() const override;
    void toSolverParams(const solver::MotorSolverInput& input, solver::MotorSolverParams& out) const override;

private:
    float m_tau = 0.0f;   // +0x14
    float m_velocityTarget = 0.0f;
    bool m_useVelocityTargetFromConstraintTargets = false;
};

// Calls back into user code; the clone shares the callback and its user data.
class CallbackConstraintMotor : public LimitedForceConstraintMotor {
public:
    CallbackConstraintMotor* clone() const override;
    void toSolverParams(const solver::MotorSolverInput& input, solver::MotorSolverParams& out) const override;

    // Fills in the solver terms for one step.
    using CallbackFunc = void (*)(const CallbackConstraintMotor* motor, const solver::MotorSolverInput* input,
                                  solver::MotorSolverParams* out);

private:
    std::uint32_t m_callbackType = 0;
    CallbackFunc m_callbackFunc = nullptr;
    std::uint32_t m_userData0 = 0;
    std::uint32_t m_userData1 = 0;
    std::uint32_t m_userData2 = 0;
};

} // namespace hk
