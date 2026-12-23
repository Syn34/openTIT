// openTIT - Camera behaviour trigger volumes: switch the game camera's
// behaviour (follow, orbit, ...) while a player character is inside.
//
// Definition vtable 0x00B19FB0, entity 0x00B19FE0.
#pragma once

#include "ape/core/ApeString.h"
#include "sly/objects/Trigger.h"
#include "sly/camera/CameraModes.h"
#include "sly/camera/CameraSettings.h"
#include "sly/entity/TunableBlocks.h"

#include <cstdint>

namespace sly {
namespace objects {

constexpr uint32_t kDefClass_CameraBehaviorTrigger = 0x01000000;

// Parameters of the "Track" behaviour (0x30-byte block): the track camera's
// target field of view (negative: unchanged), offset position and offset
// rotation (radians; FLT_MAX: unchanged).
struct TrackCameraParams {
    float fov = -1.0f;                                                   // +0x00
    ape::Vec3 offsetPos{3.40282347e+38f, 3.40282347e+38f, 3.40282347e+38f, 0.0f};   // +0x10
    float offsetRot[2] = {3.40282347e+38f, 3.40282347e+38f};            // +0x20
};

// What the parser fills (0x00217470): the trigger settings, the behaviour
// and the parameters of each kind, all starting at the tuning defaults.
struct CameraBehaviorTriggerDefDesc : TriggerDefDesc {
    CameraBehaviorTriggerDefDesc(const EntityDefDesc& loader);

    uint32_t behavior = 0;                          // +0x54
    camera::CameraSettings overrideSettings;        // +0x60 (overrideMask: the attributes given)
    entity::SettingsBlockB14120 follow;             // +0xE0 the Camera.Follow.* values
    camera::VehicleChaseSettings vehicle;           // +0x180 fov..colRetract
    TrackCameraParams track;                        // +0x210
};

class CameraBehaviorTriggerDef : public TriggerDef {
public:
    // Behaviour kinds (name hashes; the names are not recovered). Each
    // changes the deepest camera mode of its kind while a player is inside.
    static constexpr uint32_t kBehavior_Type1Mode = ape::NameHash("follow");  // the Follow mode's settings (characters)
    static constexpr uint32_t kBehavior_Vehicle = ape::NameHash("Vehicle");  // the vehicle camera's target settings (vehicles)
    static constexpr uint32_t kBehavior_Track = ape::NameHash("Track");  // the track camera's offsets (characters)
    static constexpr uint32_t kBehavior_Override = ape::NameHash("Default");  // a default camera settings override

    // 0x00216AB0: the block of the behaviour kind is kept.
    explicit CameraBehaviorTriggerDef(const CameraBehaviorTriggerDefDesc& desc);
    ~CameraBehaviorTriggerDef() override;
    Entity* Spawn(EntityPlacement* placement) override;

    uint32_t behavior = 0;                                // 0xB0
    camera::CameraSettings* overrideSettings = nullptr;   // 0xB4 kBehavior_Override
    entity::SettingsBlockB14120* follow = nullptr;        // 0xB8 kBehavior_Type1Mode
    camera::VehicleChaseSettings* vehicle = nullptr;      // 0xBC kBehavior_Vehicle
    TrackCameraParams* track = nullptr;                   // 0xC0 kBehavior_Track
};

// 0x002183FC
EntityDef* CreateCameraBehaviorTriggerDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                          const EntityDefDesc& loader, const EntityDef* parent);

class CameraBehaviorTrigger : public TriggerBase {
public:
    explicit CameraBehaviorTrigger(const TriggerInstanceDesc& desc) : TriggerBase(desc, 0x20, true) {}
    ~CameraBehaviorTrigger() override;

    bool Update(float dt) override;
    void OnEnter(Entity* entity) override;
    bool IsDebugDisplayed() const override;
    // A player character or vehicle leaving hands the camera to the newest
    // other behaviour volume it is still in (not an override one); without
    // one the camera undoes this volume's behaviour kind.
    void OnExit(Entity* entity) override;

private:
    // Applies the definition's behaviour to the camera (0x00218DD8).
    void ApplyBehavior(Entity* entity);
};

} // namespace objects
} // namespace sly
