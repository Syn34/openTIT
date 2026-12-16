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

// The pose at step fraction t.
void transformAtFraction(const SweptTransform& swept, float t, Transform& out)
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
    out.rotation.set(q);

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

} // namespace hk
