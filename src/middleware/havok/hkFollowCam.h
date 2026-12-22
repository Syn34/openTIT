// hkp1dAngularFollowCam: a vehicle follow camera that turns about the up axis only,
// blending between a slow and a fast camera set by speed.
#pragma once
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

// hkp1dAngularFollowCamCinfo::CameraSet
struct FollowCamCameraSet {
    Vector4 positionUS{0.0f, 12.0f, 5.5f, 0.0f};   // camera position in the target's frame (up = z by default)
    Vector4 lookAtUS{0.0f, 0.0f, 0.0f, 0.0f};
    float fov = 1.0f;
    float velocity = 0.0f;
    float speedInfluenceOnCameraDirection = 0.01f;
    float angularRelaxation = 4.0f;
};

// hkp1dAngularFollowCamCinfo
struct FollowCamCinfo {
    // Default sets for both speeds, up = z, forward = y.
    // @func 0x009F6A74 hkp1dAngularFollowCamCinfo::hkp1dAngularFollowCamCinfo
    FollowCamCinfo() = default;

    float yawCorrection = 0.0f;                          // +0x00
    float yawSignCorrection = 1.0f;                      // +0x04
    Vector4 upDirWS{0.0f, 0.0f, 1.0f, 0.0f};             // +0x10
    Vector4 rigidBodyForwardDir{0.0f, 1.0f, 0.0f, 0.0f}; // +0x20
    FollowCamCameraSet set[2];                           // +0x30 slow, +0x60 fast
};

class AngularFollowCam1d : public ReferencedObject {
public:
    // Default sets for both speeds; the frame and state vectors start at zero.
    AngularFollowCam1d();
    // Takes the camera's settings and works out the two horizontal axes it measures the
    // yaw angle against.
    void initialize(const FollowCamCinfo& info);
    // Points the camera behind the vehicle at once: the yaw angle of its forward direction,
    // turned towards the velocity by the speed-blended influence.
    void resetCamera(const Rotation& chassisRotation, const Vector4& linearVelocity);

    float m_cameraYawAngle = 0.0f;        // +0x08
    float m_yawCorrection = 0.0f;         // +0x0C
    float m_yawSignCorrection = 0.0f;     // +0x10
    Vector4 m_upDirWS{};                  // +0x20
    Vector4 m_rigidBodyForwardDir{};      // +0x30
    Vector4 m_sideDir{};                  // +0x40 up x forward, unit length
    Vector4 m_backDir{};                  // +0x50 up x side: horizontal, away from forward
    FollowCamCameraSet m_set[2];          // +0x60 slow, +0x90 fast
};

} // namespace hk
