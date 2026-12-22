// hkp1dAngularFollowCam; see hkFollowCam.h.
#include "middleware/havok/hkFollowCam.h"

#include <algorithm>
#include <cmath>

namespace hk {

// @func 0x009F6BB0 hkp1dAngularFollowCam::hkp1dAngularFollowCam
AngularFollowCam1d::AngularFollowCam1d() = default;

namespace {
constexpr float kHalfPi = 1.57079632f;

// The library's fast arc tangent of y / x over the whole circle (within 0.006 rad).
float fastAtan2(float y, float x)
{
    constexpr float kTiny = 1.19209e-7f;   // keeps 0 / 0 at zero
    const float ax = std::fabs(x);
    const float ay = std::fabs(y);
    auto arcTan = [](float r) { return r + r * r * (-0.121079f - 0.0935228f * r); };
    float angle = ax >= ay ? arcTan(ay / (ax + kTiny)) : kHalfPi - arcTan(ax / (ay + kTiny));
    if (x < 0.0f)
        angle = 2.0f * kHalfPi - angle;
    return y < 0.0f ? -angle : angle;
}
} // namespace

// @func 0x009F63EC hkp1dAngularFollowCam::reinitialize (settings to camera)
void AngularFollowCam1d::initialize(const FollowCamCinfo& info)
{
    m_yawCorrection = info.yawCorrection;
    m_yawSignCorrection = info.yawSignCorrection;
    m_upDirWS = info.upDirWS;
    m_rigidBodyForwardDir = info.rigidBodyForwardDir;
    m_cameraYawAngle = 0.0f;
    const Vector4 side = m_upDirWS.cross(m_rigidBodyForwardDir);
    const float lengthSquared = side.lengthSquared3();
    m_sideDir = lengthSquared > 0.0f ? side * (1.0f / std::sqrt(lengthSquared)) : Vector4{};
    m_backDir = m_upDirWS.cross(m_sideDir);
    m_set[0] = info.set[0];
    m_set[1] = info.set[1];
}

// @func 0x009F6CD4 hkp1dAngularFollowCam::resetCamera
void AngularFollowCam1d::resetCamera(const Rotation& chassisRotation, const Vector4& linearVelocity)
{
    const float speed = std::sqrt(linearVelocity.lengthSquared3());
    const float factor = std::clamp((speed - m_set[0].velocity) / (m_set[1].velocity - m_set[0].velocity), 0.0f, 1.0f);
    const float influence = (1.0f - factor) * m_set[0].speedInfluenceOnCameraDirection +
                            factor * m_set[1].speedInfluenceOnCameraDirection;
    const Vector4 heading = rotatedDir(chassisRotation, m_rigidBodyForwardDir) + linearVelocity * (influence * 0.01f);
    const float angle = fastAtan2(m_backDir.dot3(heading), m_sideDir.dot3(heading));
    m_cameraYawAngle = angle * m_yawSignCorrection - m_yawCorrection + kHalfPi;
}

} // namespace hk
