// hkRigidMotionUtil: the passes the simulation makes over the motions of an island: velocity
// accumulators for the solver, the integration of the solved velocities and the test for
// bodies at rest. Null entries are not allowed; every function takes the motions of `count`
// bodies.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkMotion.h"

namespace hk {

struct StepInfo;

// hkpVelocityAccumulator: a body as the constraint solver works on it. The angular velocity
// is in the core space, in which the inverse inertia is diagonal.
struct SolverAccumulator {
    enum Type : std::uint8_t { RigidBody = 0, Keyframed = 1, NoGyroscopicForce = 2 };
    Type type = RigidBody;                 // +0x00
    std::uint8_t context = 0;              // +0x01
    std::uint32_t deactivationClass = 0;   // +0x04
    float gravityFactor = 0.0f;            // +0x08
    Vector4 linearVelocity;                // +0x10
    Vector4 angularVelocity;               // +0x20
    Vector4 invMasses;                     // +0x30 xyz inverse inertia, w inverse mass
    Rotation coreFromWorld;                // +0x40
    Vector4 centerOfMassInWorld;           // +0x70
};

namespace RigidMotionUtil {

// The accumulators as the bodies are. NOTE: like the console's, this leaves the damping and the
// change to core space to the caller, except that sphere and character motions (whose core
// space is the world) come out damped.
void buildAccumulators(const StepInfo& stepInfo, Motion* const* motions, int count, SolverAccumulator* accumulators);
// Damps the bodies' velocities over the step, then builds accumulators ready for the solver.
void applyDampingAndBuildAccumulators(const StepInfo& stepInfo, Motion* const* motions, int count,
                                      SolverAccumulator* accumulators);

// Moves every body that is not fixed by its velocities over the step: the last end pose becomes
// the start pose. Speeds are held to the motions' limits (and to 0.9 of a half turn a step);
// velocities that are not numbers become zero.
void step(const StepInfo& stepInfo, Motion* const* motions, int count);

// Whether every body has moved so little since its longer standing reference that the island
// may sleep.
bool canDeactivateFinal(Motion* const* motions, int count);

} // namespace RigidMotionUtil

} // namespace hk
