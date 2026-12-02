// openTIT - Placed sound emitters (see SoundEntity.h).
#include "sly/entity/SoundEntity.h"
#include "sly/game/AudioVoices.h"

#include "sly/entity/GameEntityHooks.h"

namespace sly {
namespace entity {

// @func 0x000F5EFC SoundEntity::~SoundEntity
// @func 0x000F5F68 SoundEntity::~SoundEntity (deleting)
SoundEntity::~SoundEntity()
{
    audio::StopVoice(voice, true);
    audio::SoundNameRelease(sound);
}

// @func 0x000F5FFC SoundEntity::Play
audio::VoiceId SoundEntity::Play()
{
    audio::StopVoice(voice, true);
    voice = PlayEntitySound(sound, nonPositional ? nullptr : &transform.translation, nonPositional ? &volume : nullptr);
    return voice;
}

// @func 0x000F60DC SoundEntity::IsPlaying
bool SoundEntity::IsPlaying() const
{
    return audio::IsVoicePlaying(voice);
}

// @func 0x000F6208 SoundEntity::OnMessage
bool SoundEntity::OnMessage(const Message& message)
{
    switch (message.type) {
    case kMsg_Enter:
        if (autoPlay && audio::SoundNameHasDef(sound))
            voice = PlayEntitySound(sound, nonPositional ? nullptr : &transform.translation,
                                    nonPositional ? &volume : nullptr);
        break;
    case kMsg_Exit:
        if (message.layer == 0 && EntityGetState(this, 0) == 0)
            audio::SetVoiceHeld(voice, true);
        break;
    case kMsg_Update:
        if (EntityGetState(this, 0) == 0 && audio::IsVoiceValid(voice)) {
            audio::SoundParams params;
            if (!audio::UpdateVoiceParams(voice, &params))
                message.abort = true;   // the sound is over: no more updates
            audio::SetRequestBusA(params, nullptr);
            audio::SetRequestBusB(params, nullptr);
        }
        break;
    default:
        break;
    }
    return true;
}

// @func 0x000F6118 FindSoundEntity
SoundEntity* FindSoundEntity(uint32_t nameHash)
{
    if (nameHash == 0)
        return nullptr;
    ape::ApeTArray<Entity*> found;
    CollectEntitiesOfType(SoundEntity::kTypeBit, found);
    for (uint32_t i = 0; i < found.Count(); ++i) {
        if (found[i]->nameHash == nameHash)
            return static_cast<SoundEntity*>(found[i]);
    }
    return nullptr;
}

} // namespace entity
} // namespace sly
