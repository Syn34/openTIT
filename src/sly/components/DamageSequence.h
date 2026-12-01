// openTIT - <DamageSequence> component (type 0x2F, vtable 0x00B1D268, 0x60
// bytes): the owner must be damaged through its parts in a given order. Each
// "damaged" listener message from the expected part advances the sequence;
// a hit on another attached part fails it.
#pragma once

#include "ape/memory/ApeTArray.h"
#include "sly/components/ComponentHooks.h"
#include "sly/components/Components.h"
#include "sly/game/GameMessages.h"

namespace ape { class ApeAnimScriptInstance; }

namespace sly {
namespace components {

class DamageSequenceComponent : public EntityComponent {
public:
    explicit DamageSequenceComponent(const DamageSequenceComponentDesc* desc);
    ~DamageSequenceComponent() override;
    // Slot 6: a new random order of the owner's parts, then each part is
    // highlighted in turn (enabled/disabled times); a failed sequence resets,
    // a completed one is reported. Paused while the player's component 0x25
    // is in state 2 (unless flag29).
    void Update(float dt) override;
    void SetOption(bool on) override;
    // Slot 16 (listener interface slot 2).
    virtual void OnListenerMessage(const ListenerMessage& msg);

    // One step of the sequence (0x100 bytes on the console): which of the
    // owner's children and a copy of its link record.
    struct Step {
        int32_t childIndex = 0;                   // +0x00
        entity::EntityChildLink link;             // +0x10 (child at +0xD0)
        entity::Entity* Part() const { return link.child; }
    };

    // Listener interface at +0x18 (group 0xBD27942D while a sequence runs).
    struct Listener : GameEventListener {
        void OnGameMessage(const entity::EntityMessage& msg) override;
        DamageSequenceComponent* outer = nullptr;
    } listener;                                   // 0x18
    ape::ApeAnimScriptInstance* script = nullptr; // 0x20
    int32_t stepCount = -1;                       // 0x24
    float initTime = 1.0f;                        // 0x28
    float enabledTime = 1.0f;                     // 0x2C
    float disabledTime = 1.0f;                    // 0x30
    float timer = 0.0f;                           // 0x34
    int32_t phase = 3;                            // 0x38 0 running, 1 shown, 2 completed (wrong hits ignored), 3 reset
    int32_t field_3C = 2;                         // 0x3C 0 between steps, 1 a part highlighted
    int32_t nextStep = 0;                         // 0x40
    ape::ApeTArray<Step> steps;                   // 0x44
    uint32_t flag29 = 0;                          // 0x58 the player's state does not pause it
    bool completed = false;                       // 0x5C bit 31
    bool failed = false;                          // 0x5C bit 30

private:
    // The script's part variable (0x03D1FCFC) points at child `index`, then
    // the part state (0x002D35A8) / highlight state (0x002D33F8) is set.
    void SetPartState(bool on, uint32_t index);
    void SetPartHighlight(bool on, uint32_t index);
    void BindPart(uint32_t index);
    // No step uses child `index` yet (0x002D375C).
    bool ChildUnused(uint32_t index) const;
};

} // namespace components
} // namespace sly
