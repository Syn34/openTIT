// openTIT - Default camera mode: aiming helpers that keep a direction inside
// the current pitch limits (0x00101A60, 0x00106FB8).
#include "sly/camera/CameraModes.h"

#include "sly/tuning/CameraTuning.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace camera {

namespace {
constexpr float kDegToRad = 0.017453292f;
constexpr float kPi = 3.1415927f;
// NOTE: the console scales the turn angle by this constant; its origin
// (about the square root of two) is not known.
constexpr float kTurnAngleScale = 1.414f;
} // namespace

// @func 0x00101A60 DefaultCameraMode::ClampedLookAt
float DefaultCameraMode::ClampedLookAt(const ape::Vec3& eye, const ape::Vec3& focus, ape::Matrix34& out) const
{
    const ape::Vec3 toFocus{focus.x - eye.x, focus.y - eye.y, focus.z - eye.z, 0.0f};
    const float distance = std::sqrt(toFocus.x * toFocus.x + toFocus.y * toFocus.y + toFocus.z * toFocus.z);
    if (std::fabs(distance) < 1e-05f)
        return 0.0f;
    // The direction back toward the eye is the one the limits apply to.
    const ape::Vec3 back{-toFocus.x, -toFocus.y, -toFocus.z, 0.0f};
    ape::Vec3 limited;
    ClampDirectionPitch(current.angleMin * kDegToRad, current.angleMax * kDegToRad, limited, back);
    const ape::Vec3 forward{-limited.x, -limited.y, -limited.z, 0.0f};
    LookAlong(forward, out);
    out.translation.x = focus.x - forward.x * distance;
    out.translation.y = focus.y - forward.y * distance;
    out.translation.z = focus.z - forward.z * distance;
    return distance;
}

// @func 0x00106FB8 DefaultCameraMode::TurnToward
void DefaultCameraMode::TurnToward(const ape::Vec3& direction)
{
    const float lengthSq = direction.x * direction.x + direction.y * direction.y + direction.z * direction.z;
    if (std::fabs(lengthSq) < 1e-05f)
        return;
    ClampDirectionPitch(current.angleMin * kDegToRad, current.angleMax * kDegToRad, wantedDirection, direction);
    const float cosine = viewFrame.zAxis.x * wantedDirection.x + viewFrame.zAxis.y * wantedDirection.y +
                         viewFrame.zAxis.z * wantedDirection.z;
    const float angle = std::acos(std::clamp(cosine, -1.0f, 1.0f));
    const float speed = std::clamp(float(g_cameraDefaultColMaxAngularVelocity), 0.5f, 10.0f) * kPi;
    turnTime = angle * kTurnAngleScale / std::max(1.0f, speed);
}

} // namespace camera
} // namespace sly
