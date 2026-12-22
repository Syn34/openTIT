// hkSimplexSolver: moves a point through a set of moving planes. The point keeps to its velocity until it
// meets a plane; from then on it slides along the planes that hold it, slowed by their friction. Character
// controllers use it with the surfaces around the character.
#pragma once
#include <vector>

#include "middleware/havok/hkMath.h"

namespace hk {

// hkSurfaceConstraintInfo: one plane the point must not go behind.
struct SurfaceConstraintInfo {
    Vector4 plane;                         // normal, w = distance
    Vector4 velocity;                      // of the surface
    float staticFriction = 0.0f;           // +0x20
    float extraUpStaticFriction = 0.0f;    // +0x24
    float extraDownStaticFriction = 0.0f;  // +0x28
    float dynamicFriction = 0.0f;          // +0x2C 1: none; 0: the point keeps its speed along the plane
    int priority = 0;                      // +0x30: 0 dynamic, 1 keyframed, 2 fixed
};

struct SimplexSolverInput {
    Vector4 position;                      // +0x00
    Vector4 velocity;                      // +0x10
    Vector4 maxSurfaceVelocity;            // +0x20 corners and edges moving faster (per axis) are not followed
    Vector4 upVector;                      // +0x30
    float deltaTime = 0.0f;                // +0x40
    float minDeltaTime = 0.0f;             // +0x44 once this much time is used up, the solver may stop early
    const SurfaceConstraintInfo* constraints = nullptr;   // +0x48
    int numConstraints = 0;                // +0x4C
};

// What a plane did to the point (hkSurfaceConstraintInteraction).
struct SurfaceConstraintInteraction {
    // Why a plane is left alone from now on.
    enum Status { Unused = 0, Unsolved = 1, NearlyParallel = 2 };   // NOTE: names guessed
    bool touched = false;                  // +0x00
    float surfaceTime = 0.0f;              // +0x04 how long the point was held by it
    float penaltyDistance = 0.0f;          // +0x08 the plane is moved back by this, more for every hit
    int status = Unused;                   // +0x0C
};

struct SimplexSolverOutput {
    Vector4 position;                      // +0x00
    Vector4 velocity;                      // +0x10
    float deltaTime = 0.0f;                // +0x20 the time covered
    std::vector<SurfaceConstraintInteraction> planeInteractions;   // +0x24 one per constraint
};

void simplexSolverSolve(const SimplexSolverInput& input, SimplexSolverOutput& output);

} // namespace hk
