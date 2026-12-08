// openTIT - The "Follow" camera mode (type 1), of which only two methods
// survive in the shipped game.
#pragma once

#include "sly/camera/CameraModes.h"
#include "sly/entity/TunableBlocks.h"

namespace sly {
namespace camera {

// "Follow" (type 1). The class itself was stripped from the shipped game
// (no vtable or constructor survives, so no such mode is ever made), but
// two of its methods are still linked and called: by the game world when
// the player character changes and by the camera behaviour triggers.
// Only the members those two use are modelled.
class FollowCameraMode : public CameraMode {
public:
    explicit FollowCameraMode(GameCamera* owner) : CameraMode(owner) {}
    int32_t GetType() const override { return kCamMode_Follow; }
    const char* GetName() const override { return "Follow"; }
    Entity* GetTarget() const override { return target; }

    // Follows `entity` (counted reference) and takes its settings (0x001088E4).
    void SetTarget(Entity* entity);
    // The target character's Follow camera settings, or the
    // Camera.Follow.* tuning without one; every setting is marked changed
    // (0x00108480).
    void LoadTargetSettings();

    uint32_t changedA = 0;          // 0x0C NOTE: bit per setting, all set on a reload
    uint32_t changedB = 0;          // 0x10 NOTE: bit per setting, all set on a reload
    Entity* target = nullptr;       // 0x14 counted
    bool gimbalReturn = false;      // 0xD0 bit 29 (Camera.Follow.GimbalReturn)
    // 0x168..0x1F8: the settings (the block's values from stepTimeMax to
    // gimbalInterpReturn; gimbalReturn goes into the flag above).
    entity::SettingsBlockB14120 settings;
};

} // namespace camera
} // namespace sly
