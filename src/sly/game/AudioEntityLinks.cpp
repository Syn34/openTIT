// openTIT - The audio front end's view of entities: the sound volumes and
// attenuators a sound can be bound to (SoundParams::busA / busB) and the
// listener's sound zone. On the console these are plain entity pointers; the
// audio code holds them as opaque AudioBus handles.
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/SoundZones.h"

#include "sly/entity/Entity.h"
#include "sly/objects/TriggerSound.h"

#include <cfloat>

namespace sly {
namespace audio {

namespace {

entity::Entity* AsEntity(AudioBus* bus)
{
    return reinterpret_cast<entity::Entity*>(bus);
}

// Entity type bit of the polled sound volumes.
constexpr uint32_t kSoundVolumeTypeBit = 0x1A;

} // namespace

AudioBus* EntityAudioBus(entity::Entity* entity)
{
    return reinterpret_cast<AudioBus*>(entity);
}

void BusAddRef(AudioBus* bus)
{
    if (bus)
        AsEntity(bus)->AddRef();
}

void BusRelease(AudioBus* bus)
{
    if (bus)
        AsEntity(bus)->Release(false);
}

float SoundVolumeWeight(AudioBus* volume)
{
    auto* zone = dynamic_cast<objects::SoundZoneTrigger*>(AsEntity(volume));
    return zone ? zone->Weight() : 1.0f;
}

AudioBus* FindSoundVolumeAt(const float point[3])
{
    ape::ApeTArray<entity::Entity*> volumes;
    entity::CollectEntitiesOfType(kSoundVolumeTypeBit, volumes);
    const ape::Vec3 p = { point[0], point[1], point[2], 0.0f };
    objects::PolledTrigger* best = nullptr;
    float bestSize = FLT_MAX;
    for (uint32_t i = 0; i < volumes.Count(); ++i) {
        auto* volume = dynamic_cast<objects::PolledTrigger*>(volumes[i]);
        if (!volume || !volume->IsInside(p))
            continue;
        if (volume->RadiusSq() < bestSize) {
            bestSize = volume->RadiusSq();
            best = volume;
        }
    }
    return reinterpret_cast<AudioBus*>(static_cast<entity::Entity*>(best));
}

// Attenuators answer through their virtual slot 80 (+0x140) with the
// falloff fraction at a point; the ambient sound triggers are the only
// class known to be used as one. NOTE: for other entities the console would
// call their slot 80; the port falls back to the sound's distance model.
bool AttenuatorFalloff(AudioBus* attenuator, const float point[3], float* fraction)
{
    auto* ambient = dynamic_cast<objects::AmbientSoundTrigger*>(AsEntity(attenuator));
    if (!ambient)
        return false;
    *fraction = ambient->AttenuationAt({ point[0], point[1], point[2], 0.0f });
    return true;
}

float ZoneExclusion(const SoundZone* zone, const float point[3])
{
    const auto* trigger = static_cast<const objects::SoundZoneTrigger*>(zone->activeTriggers);
    if (!trigger)
        return 0.0f;
    return trigger->Exclusion({ point[0], point[1], point[2], 0.0f });
}

} // namespace audio
} // namespace sly
