// hkSweptTransformUtil; see hkSweptTransformUtil.h.
#include "middleware/havok/hkSweptTransformUtil.h"

#include <cmath>

namespace hk {

namespace {

// 1/sqrt(x) for x close to 4 (|q0 + q1|^2 of two nearby unit quaternions), from a
// second-order guess refined by one Newton step, as the console does it.
float approxInvSqrtNear4(float x)
{
    const float guess = 0.75f - 0.125f * x;
    return guess * (1.5f - 0.5f * x * guess * guess);
}

Vector4 lerp(const Vector4& a, const Vector4& b, float t) { return a + (b - a) * t; }

// The rotation at step fraction t.
Quaternion rotationAtFraction(const SweptTransform& swept, float t)
{
    // The mid rotation, then a linear blend over whichever half of the step t falls in.
    const Vector4 sum = swept.rotation0.vec + swept.rotation1.vec;
    const Vector4 mid = sum * approxInvSqrtNear4(sum.dot4(sum));
    Quaternion q;
    if (t < 0.5f)
        q.vec = lerp(swept.rotation0.vec, mid, 2.0f * t);
    else
        q.vec = lerp(mid, swept.rotation1.vec, 2.0f * t - 1.0f);
    const float len2 = q.vec.dot4(q.vec);
    q.vec = q.vec * (1.0f / std::sqrt(len2));
    return q;
}

// The pose at step fraction t.
void transformAtFraction(const SweptTransform& swept, float t, Transform& out)
{
    out.rotation.set(rotationAtFraction(swept, t));

    // Interpolated centre of mass, moved back to the body origin.
    out.translation = lerp(swept.centerOfMass0, swept.centerOfMass1, t);
    out.translation = out.translation - out.rotation.multiply(swept.centerOfMassLocal);
}

} // namespace

// @func 0x00A7BF30 hkSweptTransformUtil::approxTransformAt
void approxTransformAt(const SweptTransform& swept, float time, Transform& out)
{
    transformAtFraction(swept, swept.interpolationValue(time), out);
}

// @func 0x00A7C5C8 hkSweptTransformUtil::approxTransformAt (with deltaTimeAddOn)
void approxTransformAt(const SweptTransform& swept, float time, float deltaTimeAddOn, Transform& out)
{
    transformAtFraction(swept, (deltaTimeAddOn + (time - swept.startTime())) * swept.invDeltaTime(), out);
}

namespace {

// The body's transform from the end of its swept transform.
void updateTransform(MotionState& state)
{
    const SweptTransform& swept = state.sweptTransform;
    state.transform.rotation.set(swept.rotation1);
    state.transform.translation =
        swept.centerOfMass1 - state.transform.rotation.multiply(swept.centerOfMassLocal);
    state.transform.translation.w = 0.0f;
}

} // namespace

// @func 0x00A7C140 hkSweptTransformUtil::freezeMotionState
void freezeMotionState(float time, MotionState& state)
{
    SweptTransform& swept = state.sweptTransform;
    const float freezeTime = std::fmax(time, swept.startTime());
    const float t = swept.interpolationValue(freezeTime);
    swept.rotation0 = swept.rotation1 = rotationAtFraction(swept, t);
    Vector4 centerOfMass = lerp(swept.centerOfMass0, swept.centerOfMass1, t);
    centerOfMass.w = 0.0f;   // no step length: the body does not move any more
    swept.centerOfMass1 = centerOfMass;
    centerOfMass.w = freezeTime;
    swept.centerOfMass0 = centerOfMass;
    updateTransform(state);
}

// @func 0x00A7C388 hkSweptTransformUtil::backStepMotionState
void backStepMotionState(float time, MotionState& state)
{
    constexpr float kSmallestFraction = 1.1920929e-7f;
    SweptTransform& swept = state.sweptTransform;
    const float t = std::fmax(swept.interpolationValue(time), kSmallestFraction);
    const float invDeltaTime = swept.invDeltaTime() / t;
    swept.rotation1 = rotationAtFraction(swept, t);
    swept.centerOfMass1 = lerp(swept.centerOfMass0, swept.centerOfMass1, t);
    swept.centerOfMass1.w = invDeltaTime;
    state.deltaAngle = state.deltaAngle * t;
    updateTransform(state);
}

namespace {

// The pose at step fraction t from a plain normalised blend of the two rotations.
void lerpTransformAtFraction(const SweptTransform& swept, float t, Transform& out)
{
    Quaternion q;
    q.vec = lerp(swept.rotation0.vec, swept.rotation1.vec, t);
    q.vec = q.vec * (1.0f / std::sqrt(q.vec.dot4(q.vec)));
    out.rotation.set(q);
    out.translation = lerp(swept.centerOfMass0, swept.centerOfMass1, t);
    out.translation = out.translation - out.rotation.multiply(swept.centerOfMassLocal);
}

} // namespace

// The rotation over the step is motionState.deltaAngle.w. Up to pi/8 one sample at the
// start pose covers it, up to pi/4 one sample half-way; beyond, samples at the odd
// multiples of the step fraction 1/n (n = angle/(pi/8) + 1), each standing for pi/8.
// NOTE: the console has room for four samples and does not check the count; the port
// stops at four.
// @func 0x00A7F1C0 hkSweptTransformSamples::compute
void SweptTransformSamples::compute(const MotionState& state)
{
    constexpr float kEighthPi = 0.392699093f;
    constexpr float kQuarterPi = 0.785398185f;
    constexpr float kInvCosEighthPi = 1.08239222f;

    motionState = &state;
    inverseTransform.setInverse(state.transform);
    const SweptTransform& swept = state.sweptTransform;
    lerpTransformAtFraction(swept, 0.0f, startTransform);

    numSamples = 0;
    if (swept.invDeltaTime() == 0.0f)
        return;

    const float angle = state.deltaAngle.w;
    if (angle <= kEighthPi) {
        samples[0].transform = startTransform;
        samples[0].radiusScale = 1.0f / (1.0f - 0.5f * angle * angle);
        numSamples = 1;
        return;
    }
    if (angle <= kQuarterPi) {
        const float half = 0.5f * angle;
        lerpTransformAtFraction(swept, 0.5f, samples[0].transform);
        samples[0].radiusScale = 1.0f / (1.0f - 0.5f * half * half);
        numSamples = 1;
        return;
    }
    const float segments = (angle + kEighthPi) / kEighthPi;
    const float step = 1.0f / segments;
    for (float i = 1.0f; i < segments && numSamples < kMaxSamples; i += 2.0f) {
        Sample& sample = samples[numSamples++];
        lerpTransformAtFraction(swept, step * i, sample.transform);
        sample.radiusScale = kInvCosEighthPi;
    }
}

} // namespace hk
