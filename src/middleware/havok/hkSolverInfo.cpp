// hkpSolverInfo; see hkSolverInfo.h.
#include "middleware/havok/hkSolverInfo.h"

#include "middleware/havok/hkWorldCinfo.h"
#include "middleware/havok/hkWorldComponents.h"

#include <cmath>

namespace hk {

// NOTE: part of the hkpWorld constructor (0x00933DF8) on the console.
SolverInfo::SolverInfo(const WorldCinfo& info)
    : tau(info.m_solverTau),
      damping(info.m_solverDamp),
      frictionTau(info.m_solverTau * 0.5f),
      integrateVelocityFactor(tau / damping),
      invIntegrateVelocityFactor(damping / tau),
      dampDivTau(damping / tau),
      tauDivDamp(tau / damping),
      dampDivFrictionTau(damping / frictionTau),
      frictionTauDivDamp(frictionTau / damping),
      contactRestingVelocity(info.m_contactRestingVelocity),
      numSteps(info.m_solverIterations),
      numMicroSteps(info.m_solverMicrosteps),
      invNumMicroSteps(1.0f / float(info.m_solverMicrosteps)),
      invNumSteps(1.0f / float(info.m_solverIterations)),
      forceCoherentConstraintOrdering(info.m_forceCoherentConstraintOrderingInSolver),
      numInactiveFramesSelectFlag{info.m_deactivationNumInactiveFramesSelectFlag[0],
                                  info.m_deactivationNumInactiveFramesSelectFlag[1]},
      deactivationIntegrateCounter(info.m_deactivationIntegrateCounter),
      maxConstraintViolationSquared(info.m_maxConstraintViolation * info.m_maxConstraintViolation)
{
    // How fast a slow body is and how much of its velocity counts, in terms of what gravity
    // gives it, from "never" to "soon".
    struct Threshold {
        float velocity;
        float sleepVelocity;
    };
    static constexpr float kNever = 1.1920929e-7f;
    static constexpr Threshold kThresholds[kNumDeactivationClasses] = {
        {kNever, 0.0f}, {kNever, 0.0f}, {0.01f, 0.08f}, {0.017f, 0.2f}, {0.02f, 0.3f}, {0.025f, 0.4f}};
    constexpr float kStep = 0.016f;

    float gravity = info.m_gravity.dot3(info.m_gravity);
    gravity = gravity > 0.0f ? std::sqrt(gravity) : 9.81f;
    const float distance = info.m_deactivationReferenceDistance;
    const auto square = [](float x) { return x * x; };
    for (int i = 0; i < kNumDeactivationClasses; ++i) {
        DeactivationInfo& out = deactivationInfo[i];
        const auto [velocity, sleepVelocity] = kThresholds[i];
        out.linearVelocityThresholdInv = 1.0f / (gravity * velocity);
        out.angularVelocityThresholdInv = 1.0f / (gravity * velocity * gravity * 0.1f);
        out.slowObjectVelocityMultiplier = 1.0f - sleepVelocity / velocity * kStep * invNumSteps;
        out.relativeSleepVelocityThreshold = sleepVelocity > 0.0f ? kStep * invNumSteps / sleepVelocity : 2.1267e37f;
        out.maxDistSquared[0] = square(distance);
        out.maxDistSquared[1] = square(4.0f * distance);
        out.maxRotSquared[0] = square(2.0f * distance);
        out.maxRotSquared[1] = square(8.0f * distance);
    }
}

void SolverInfo::setStep(const StepInfo& stepInfo, const Vector4& gravity)
{
    deltaTime = stepInfo.deltaTime * invNumSteps;
    invDeltaTime = stepInfo.invDeltaTime * float(numSteps);
    gravitySubStep = gravity * deltaTime;
    gravityStep = gravity * stepInfo.deltaTime;
}

} // namespace hk
