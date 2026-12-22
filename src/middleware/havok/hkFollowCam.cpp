// hkp1dAngularFollowCam; see hkFollowCam.h.
#include "middleware/havok/hkFollowCam.h"

#include <algorithm>
#include <cmath>

#include "middleware/havok/hkFastMath.h"

namespace hk {

// @func 0x009F6BB0 hkp1dAngularFollowCam::hkp1dAngularFollowCam
AngularFollowCam1d::AngularFollowCam1d() = default;

namespace {
constexpr float kHalfPi = 1.57079632f;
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

float AngularFollowCam1d::speedFactor(const Vector4& linearVelocity) const
{
    const float speed = std::sqrt(linearVelocity.lengthSquared3());
    return std::clamp((speed - m_set[0].velocity) / (m_set[1].velocity - m_set[0].velocity), 0.0f, 1.0f);
}

float AngularFollowCam1d::idealYawAngle(const Rotation& chassisRotation, const Vector4& linearVelocity,
                                        float factor) const
{
    const float influence = (1.0f - factor) * m_set[0].speedInfluenceOnCameraDirection +
                            factor * m_set[1].speedInfluenceOnCameraDirection;
    const Vector4 heading = rotatedDir(chassisRotation, m_rigidBodyForwardDir) + linearVelocity * (influence * 0.01f);
    const float angle = fastAtan2(m_backDir.dot3(heading), m_sideDir.dot3(heading));
    return angle * m_yawSignCorrection - m_yawCorrection + kHalfPi;
}

// @func 0x009F6CD4 hkp1dAngularFollowCam::resetCamera
void AngularFollowCam1d::resetCamera(const Rotation& chassisRotation, const Vector4& linearVelocity)
{
    m_cameraYawAngle = idealYawAngle(chassisRotation, linearVelocity, speedFactor(linearVelocity));
}

// NOTE: when the ideal angle is not a number the camera keeps its angle here; the console
// skips only the wrapping and loses the angle.
// @func 0x009F6580 hkp1dAngularFollowCam::calculateCamera
void AngularFollowCam1d::calculateCamera(const CameraInput& input, CameraOutput& output)
{
    constexpr float kPi = 2.0f * kHalfPi;
    const float factor = speedFactor(input.linearVelocity);
    const auto blend = [factor](float slow, float fast) { return (1.0f - factor) * slow + factor * fast; };

    const float ideal = idealYawAngle(input.chassisTransform.rotation, input.linearVelocity, factor);
    if (std::isfinite(ideal)) {
        // Take the short way round.
        while (m_cameraYawAngle > ideal + kPi)
            m_cameraYawAngle -= 2.0f * kPi;
        while (m_cameraYawAngle < ideal - kPi)
            m_cameraYawAngle += 2.0f * kPi;
        const float share =
            std::min(blend(m_set[0].angularRelaxation, m_set[1].angularRelaxation) * input.deltaTime, 1.0f);
        m_cameraYawAngle += share * (ideal - m_cameraYawAngle);
    }

    Quaternion yaw;
    yaw.setAxisAngle(m_upDirWS, m_cameraYawAngle);
    Transform camera;
    camera.rotation.set(yaw);
    camera.translation = input.chassisTransform.translation;
    const auto blendPoint = [factor](const Vector4& slow, const Vector4& fast) { return slow + (fast - slow) * factor; };
    output.positionWS = transformedPos(camera, blendPoint(m_set[0].positionUS, m_set[1].positionUS));
    output.lookAtWS = transformedPos(input.chassisTransform, blendPoint(m_set[0].lookAtUS, m_set[1].lookAtUS));
    output.upWS = m_upDirWS;
    output.fov = blend(m_set[0].fov, m_set[1].fov);
}

} // namespace hk
