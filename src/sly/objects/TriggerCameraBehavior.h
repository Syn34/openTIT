// openTIT - Camera behaviour trigger volumes: switch the game camera's
// behaviour (follow, orbit, ...) while a player character is inside.
//
// Definition vtable 0x00B19FB0, entity 0x00B19FE0.
#pragma once

#include "sly/objects/Trigger.h"

#include <cstdint>

namespace sly {
namespace objects {

constexpr uint32_t kDefClass_CameraBehaviorTrigger = 0x01000000;

// TODO(0x002183FC CreateCameraBehaviorTriggerDef, 0x00217470 parser,
// 0x00216AB0 definition constructor): the behaviour parameters are camera
// module blocks (0x000FD7AC) that are not ported.
class CameraBehaviorTriggerDef : public TriggerDef {
public:
    // Behaviour kinds (name hashes; the names are not recovered).
    static constexpr uint32_t kBehavior_Type1Mode = 0x7BF02FB1u;    // resets the type 1 camera mode on leaving
    static constexpr uint32_t kBehavior_Vehicle = 0x3F2F1B0Cu;      // the vehicle camera takes its target settings again
    static constexpr uint32_t kBehavior_Override = 0x86DF6221u;     // a default camera settings override (block 0)

    using TriggerDef::TriggerDef;
    ~CameraBehaviorTriggerDef() override;
    Entity* Spawn(EntityPlacement* placement) override;

    uint32_t behavior = 0;                // 0xB0 NOTE: set by the parser (not ported)
    // Camera module parameter blocks the parser allocates (0xB4..0xC0).
    // NOTE: which camera behaviour each slot holds is not known beyond the
    // first being the settings override of kBehavior_Override.
    void* m_behaviorBlocks[4] = {};
};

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
    // TODO(0x00218DD8): applies the definition's behaviour to the camera.
    void ApplyBehavior(Entity* entity) { (void)entity; }
};

} // namespace objects
} // namespace sly
