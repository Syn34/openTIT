// openTIT - Entity: sounds handed over from the sound queue (0x000DBA84;
// see Entity.h).
#include "sly/entity/Entity.h"

#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kSoundKind_Slot = 0x7641A763u;     // NOTE: kind names unknown
constexpr uint32_t kSoundKind_AsGiven = 0xF59E7E78u;
constexpr uint32_t kSoundKind_None = 0x411D6991u;
} // namespace

// @func 0x000DBA84 Entity::HandOverSound
uint32_t Entity::HandOverSound(audio::SoundRequest* request, audio::SoundParams* params, uint32_t kind)
{
    if ((flags2 & kEnt2_SoundsMuted) || !request || kind == kSoundKind_None)
        return 0;
    auto atEntity = [this, params]() {
        params->position[0] = transform.translation.x;
        params->position[1] = transform.translation.y;
        params->position[2] = transform.translation.z;
        params->flags |= audio::kPlay_Positional;
    };
    if (kind == kSoundKind_AsGiven)
        return audio::ReleaseRequestVoice(request, params);
    if (kind != kSoundKind_Slot) {
        atEntity();
        return audio::ReleaseRequestVoice(request, params);
    }
    const uint32_t used = SoundSlotCount();
    if (used >= 4)
        return 0;
    atEntity();
    const uint32_t voice = audio::ReleaseRequestVoice(request, params);
    sounds[used].voice = voice;
    sounds[used].id = -1;
    sounds[used].attachObject = nullptr;
    flags = (flags & ~kEnt_SoundCountMask) | (((used + 1) << kEnt_SoundCountShift) & kEnt_SoundCountMask);
    return voice;
}

} // namespace entity
} // namespace sly
