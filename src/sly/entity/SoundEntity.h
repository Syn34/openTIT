// openTIT - Placed sound emitters (entity type bit 0x49, console vtable
// 0x00B13718, 0x170 bytes; constructed by 0x000D3BB4 in the entity module).
#pragma once

#include "sly/entity/Entity.h"
#include "sly/game/AudioSystem.h"

namespace sly {
namespace entity {

// Script state event handed to entity virtual slot 9.
struct EntityStateEvent {
    int32_t state = 0;      // 0x00 0: entered, 1: changed, 2: polled while active
    int32_t arg = 0;        // 0x04
    bool finished = false;  // 0x08 set by the entity when the state is done
};

// Instance description of sound emitters (base description + 8 bytes).
struct SoundEntityInstanceDesc : EntityInstanceDesc {
    using EntityInstanceDesc::EntityInstanceDesc;
    uint32_t soundName = 0;              // 0x90
    float volume = -1.0f;                // 0x94
};

class SoundEntity : public Entity {
public:
    static constexpr uint32_t kTypeBit = 0x49;

    // The description's sound and volume, overridden by the sound tag set
    // (0x04B6D0EF) of a sound instance object: name (0x0024728B), volume
    // (0x4D421650), 2D (0xC33D2173) and auto play (0x1EF59619, on by
    // default) (0x000D3BB4).
    explicit SoundEntity(const SoundEntityInstanceDesc& desc);
    ~SoundEntity() override;
    // Restarts the sound; returns the new voice (0x000F5FFC).
    audio::VoiceId Play();
    // 0x000F60DC
    bool IsPlaying() const;
    // Entity virtual slot 9: plays on entry when set to, lets a loop finish when
    // the state changes, reports completion while polled (0x000F6208).
    // NOTE: the slot is not declared on Entity yet.
    bool OnStateEvent(EntityStateEvent& event);

    uint32_t soundName = 0;              // 0x158
    audio::VoiceId voice = 0;            // 0x15C
    float volume = 1.0f;                 // 0x160 volume of a non-positional sound
    audio::SoundName* sound = nullptr;   // 0x164
    bool nonPositional = false;          // 0x16C bit 31: play as a 2D sound at `volume`
    bool autoPlay = false;               // 0x16C bit 30
};

// One sound emitter for every point instance named "Sound_..." (0x000D3EF0).
void SpawnSoundEntities();
// Sound emitter registered under `nameHash`, or null (0x000F6118).
SoundEntity* FindSoundEntity(uint32_t nameHash);

} // namespace entity
} // namespace sly
