// hkMath's approximate functions, as the constraint and camera code uses them.
#pragma once
#include <cmath>

namespace hk {

// hkMath::atan2fApproximation: the arc tangent of y / x over the whole circle, within 0.006
// radians.
inline float fastAtan2(float y, float x)
{
    constexpr float kHalfPi = 1.57079632f;
    constexpr float kTiny = 1.19209e-7f;   // keeps 0 / 0 at zero
    const float ax = std::fabs(x);
    const float ay = std::fabs(y);
    const auto arcTan = [](float r) { return r + r * r * (-0.121079f - 0.0935228f * r); };
    float angle = ax >= ay ? arcTan(ay / (ax + kTiny)) : kHalfPi - arcTan(ax / (ay + kTiny));
    if (x < 0.0f)
        angle = 2.0f * kHalfPi - angle;
    return y < 0.0f ? -angle : angle;
}

} // namespace hk
