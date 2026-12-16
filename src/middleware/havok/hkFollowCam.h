// hkp1dAngularFollowCam: a vehicle follow camera that turns about the up axis only,
// blending between a slow and a fast camera set by speed.
#pragma once
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

// hkp1dAngularFollowCamCinfo::CameraSet
struct FollowCamCameraSet {
    Vector4 positionUS{0.0f, 12.0f, 5.5f, 0.0f};   // camera position in the target's frame (up = y)
    Vector4 lookAtUS{0.0f, 0.0f, 0.0f, 0.0f};
    float fov = 1.0f;
    float velocity = 0.0f;
    float speedInfluenceOnCameraDirection = 0.01f;
    float angularRelaxation = 4.0f;
};

class AngularFollowCam1d : public ReferencedObject {
public:
    // Default sets for both speeds; the frame and state vectors start at zero.
    AngularFollowCam1d();

    float m_cameraYawAngle = 0.0f;        // +0x08
    float m_yawCorrection = 0.0f;         // +0x0C
    float m_yawSignCorrection = 0.0f;     // +0x10
    Vector4 m_upDirWS{};                  // +0x20
    Vector4 m_rigidBodyForwardDir{};      // +0x30
    Vector4 m_flatForwardDir{};           // +0x40
    Vector4 m_currentPosition{};          // +0x50 (and the look-at after it on the console)
    FollowCamCameraSet m_set[2];          // +0x60 slow, +0x90 fast
};

} // namespace hk
