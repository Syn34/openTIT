// hkpSolverInfo: the settings of the constraint solver and of the deactivation of bodies,
// worked out from the world's description.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace hk {

struct StepInfo;
struct WorldCinfo;

struct SolverInfo {
    // hkpMotion's deactivation classes.
    enum DeactivationClass : int {
        kDeactivationInvalid = 0,
        kDeactivationOff,
        kDeactivationLow,
        kDeactivationMedium,
        kDeactivationHigh,
        kDeactivationAggressive,
        kNumDeactivationClasses,
    };
    struct DeactivationInfo {
        float linearVelocityThresholdInv = 0.0f;       // +0x00
        float angularVelocityThresholdInv = 0.0f;      // +0x04
        float slowObjectVelocityMultiplier = 1.0f;     // +0x08
        float relativeSleepVelocityThreshold = 0.0f;   // +0x0C
        // How far a body may get from its short and its long standing reference pose and still
        // count as resting.
        float maxDistSquared[2] = {};                  // +0x10
        float maxRotSquared[2] = {};                   // +0x18 difference of the quaternions
    };

    SolverInfo() = default;
    // What the hkpWorld constructor makes of its description.
    explicit SolverInfo(const WorldCinfo& info);

    // The values that change with every step: `gravity` is the world's acceleration.
    // NOTE: part of hkpSimulation's integration (0x00945AD0) on the console.
    void setStep(const StepInfo& stepInfo, const Vector4& gravity);

    float tau = 0.6f;                            // +0x04
    float damping = 1.0f;                        // +0x08
    float frictionTau = 0.3f;                    // +0x0C
    Vector4 gravitySubStep;                      // +0x10 the velocity gravity gives in a sub step
    Vector4 gravityStep;                         // +0x20 ... and in the whole step
    // How the mean velocity over the sub steps, which moves the bodies, follows the solved one.
    float integrateVelocityFactor = 0.6f;        // +0x30 tau / damping
    float invIntegrateVelocityFactor = 1.0f / 0.6f;   // +0x40
    float dampDivTau = 1.0f / 0.6f;              // +0x50
    float tauDivDamp = 0.6f;                     // +0x54
    float dampDivFrictionTau = 1.0f / 0.3f;      // +0x58
    float frictionTauDivDamp = 0.3f;             // +0x5C
    float contactRestingVelocity = 1.0f;         // +0x60
    DeactivationInfo deactivationInfo[kNumDeactivationClasses];   // +0x64
    float deltaTime = 0.0f;                      // +0x124 length of one of the solver's sub steps
    float invDeltaTime = 0.0f;                   // +0x128
    int numSteps = 4;                            // +0x12C
    int numMicroSteps = 1;                       // +0x130
    float invNumMicroSteps = 1.0f;               // +0x134
    float invNumSteps = 0.25f;                   // +0x138
    bool forceCoherentConstraintOrdering = false;            // +0x13C
    std::uint8_t numInactiveFramesSelectFlag[2] = {0, 0};    // +0x13D
    std::uint8_t deactivationIntegrateCounter = 0;           // +0x13F
    float maxConstraintViolationSquared = 0.0f;  // +0x140
};

} // namespace hk
