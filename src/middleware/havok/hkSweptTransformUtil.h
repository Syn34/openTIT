// hkSweptTransform / hkMotionState as the collision agents see them, and the
// hkSweptTransformUtil helpers that evaluate a body's pose inside the current step.
#pragma once

#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace hk {

// hkSweptTransform: the centre of mass and orientation at the start and end of the step.
struct SweptTransform {
    Vector4 centerOfMass0;      // w: time at the start of the step
    Vector4 centerOfMass1;      // w: 1 / step length
    Quaternion rotation0;
    Quaternion rotation1;
    Vector4 centerOfMassLocal;  // centre of mass in body space

    float startTime() const { return centerOfMass0.w; }
    float invDeltaTime() const { return centerOfMass1.w; }
    // Fraction of the step at `time` (0 = start, 1 = end).
    float interpolationValue(float time) const { return (time - startTime()) * invDeltaTime(); }
};

// hkMotionState: the current transform followed by the swept transform. A root
// collidable's motion points at one of these (the transform comes first, so the agents'
// bodyTransform() view stays valid).
struct MotionState {
    Transform transform;
    SweptTransform sweptTransform;
    Vector4 deltaAngle;
    float objectRadius = 0.0f;
    std::uint8_t tail[0xB0 - 0xA4];   // packed dampings, max velocities, deactivation class
};
static_assert(sizeof(MotionState) == 0xB0);

// hkSweptTransformUtil::approxTransformAt: the body's transform at `time`, from a cheap
// two-segment quaternion blend through the normalised mid rotation (no slerp).
void approxTransformAt(const SweptTransform& swept, float time, Transform& out);
// As above at `time + deltaTimeAddOn`, with the offset added after the start time is
// taken off (keeps precision for a small offset to a large absolute time).
void approxTransformAt(const SweptTransform& swept, float time, float deltaTimeAddOn, Transform& out);

// Stops the body where it is at `time` (no earlier than the start of its step): both ends of
// the step become that pose, and the step has no length. Used for bodies that cannot go on.
void freezeMotionState(float time, MotionState& state);
// Ends the body's step at `time` instead: the motion up to there stays the same.
void backStepMotionState(float time, MotionState& state);

// The poses a body passes through during the step, spaced so that consecutive samples are
// no more than pi/4 apart in rotation; a box built around each sample's pose and grown by
// its radius scale (1 / cos of the half-angle it stands for) covers the rotating body.
// Used to build swept bounding boxes of shape-collection children.
struct SweptTransformSamples {
    struct Sample {
        Transform transform;
        float radiusScale = 1.0f;
    };
    static constexpr int kMaxSamples = 4;

    const MotionState* motionState = nullptr;
    Sample samples[kMaxSamples];
    int numSamples = 0;
    Transform startTransform;     // the pose at the start of the step
    Transform inverseTransform;   // the inverse of the motion state's current transform

    void compute(const MotionState& motionState);
};

} // namespace hk
