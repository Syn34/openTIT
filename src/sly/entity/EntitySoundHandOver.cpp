// openTIT - Entity: sounds played on an entity (0x000DB348, 0x000DB94C) and
// sounds handed over from the sound queue (0x000DBA84; see Entity.h).
#include "sly/entity/Entity.h"
#include "ape/core/ApeString.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/EntityTuning.h"

#include "sly/components/AnimComponent.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kSoundKind_Slot = 0x7641A763u;     // NOTE: kind names unknown
constexpr uint32_t kSoundKind_AsGiven = ape::NameHash("Ambient");
constexpr uint32_t kSoundKind_None = ape::NameHash("AttachToAnim");  // as an entity sound: kept by the anim component

constexpr ape::Vec3 kNoOffset = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x01164B40
constexpr ape::Vec4 kNoRotation = {0.0f, 0.0f, 0.0f, 1.0f};    // 0x01164C90

// Sound register 3 of a listener whose slot 46 answers (the definition's
// field_78 otherwise). NOTE: meaning of the value unknown.
constexpr int8_t kListenerSoundRegister = 9;

void SetSoundPosition(audio::SoundParams& params, const ape::Vec3& position)
{
    params.position[0] = position.x;
    params.position[1] = position.y;
    params.position[2] = position.z;
    params.flags |= audio::kPlay_Positional;
}
} // namespace

// @func 0x000DB348 Entity::PlaySound
// Plays `sound` for the entity (nothing while entity sounds are disabled by
// tuning or muted on the entity). `useSurface` puts the surface the entity
// stands on into sound register 0, `useListenerRegister` the listener's (or
// the definition's) value into register 3. The kind picks where it plays:
//   * kSoundKind_AsGiven: with the parameters as they are;
//   * kSoundKind_None: through the anim component, which keeps the voice
//     under `tag`;
//   * kSoundKind_Slot: at attach part `part` (bone or object, the entity
//     itself for 0), kept in the next free sound slot so it follows the
//     part (nothing when the four slots are taken);
//   * anything else: once at the attach part's position.
uint32_t Entity::PlaySound(audio::SoundName* sound, audio::SoundParams* params, uint32_t kind, uint32_t part,
                           bool useSurface, bool useListenerRegister, uint32_t tag)
{
    if (g_audioDisableEntitySounds.Get())
        return 0;
    if ((flags2 & kEnt2_SoundsMuted) || !sound || !params)
        return 0;

    if (useSurface) {
        EntityComponent* physics = GetComponent00();
        uint8_t surface = physics ? PhysicsCompSurface(physics) : 0;
        if (HasTypeBit(3) && GetState(0) == 3)
            CharacterGroundSurface(this, &surface);
        params->registers[0] = int8_t(surface);
        params->flags |= audio::kPlay_Register0;
    }
    if (useListenerRegister) {
        int8_t value = 0;
        if (listener && ListenerSlot46(listener))
            value = kListenerSoundRegister;
        else if (def)
            value = int8_t(def->field_78);
        params->registers[3] = value;
        params->flags |= audio::kPlay_Register0 << 3;
    }

    if (kind == kSoundKind_AsGiven)
        return audio::PlaySoundWithParams(sound, params);

    if (kind == kSoundKind_None) {
        auto* anim = static_cast<components::AnimComponent*>(GetCharacterComponent());
        return anim ? anim->AttachSound(sound, params, tag) : 0;
    }

    if (kind == kSoundKind_Slot) {
        const uint32_t used = SoundSlotCount();
        if (used >= 4)
            return 0;
        EntitySoundSlot& slot = sounds[used];
        slot = EntitySoundSlot{};
        if (part != 0) {
            slot.id = FindBone(part);
            if (slot.id == -1)
                slot.attachObject = EntityFindObject(this, part);
        }
        const auto* attachObject = static_cast<const ape::world::ApeObj*>(slot.attachObject);
        SetSoundPosition(*params, AttachTransform(slot.id, attachObject, kNoRotation, kNoOffset).translation);
        slot.voice = audio::PlaySoundWithParams(sound, params);
        flags = (flags & ~kEnt_SoundCountMask) | (((used + 1) << kEnt_SoundCountShift) & kEnt_SoundCountMask);
        return slot.voice;
    }

    ape::Vec3 position = transform.translation;
    if (part != 0) {
        const int bone = FindBone(part);
        const ape::world::ApeObj* attachObject = bone == -1 ? EntityFindObject(this, part) : nullptr;
        position = AttachTransform(bone, attachObject, kNoRotation, kNoOffset).translation;
    }
    SetSoundPosition(*params, position);
    return audio::PlaySoundWithParams(sound, params);
}

// @func 0x000DB94C Entity::PlaySound
// The same with default parameters (no position, full volume) and the
// given pitch; the parameters' buses are let go afterwards.
uint32_t Entity::PlaySound(audio::SoundName* sound, uint32_t kind, uint32_t part, bool useSurface,
                           bool useListenerRegister, int32_t pitch, uint32_t tag)
{
    audio::SoundParams params;
    params.pitch = pitch;
    const uint32_t voice = PlaySound(sound, &params, kind, part, useSurface, useListenerRegister, tag);
    audio::SetRequestBusA(params, nullptr);
    audio::SetRequestBusB(params, nullptr);
    return voice;
}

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
