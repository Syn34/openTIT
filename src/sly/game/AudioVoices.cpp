// openTIT - Voice start-up and mix (see AudioVoices.h).
#include "sly/game/AudioVoices.h"

#include "sly/game/AudioTuning.h"
#include "sly/game/SoundZones.h"

#include "ape/math/ApeMatrixOps.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace sly {
namespace audio {

namespace {

constexpr float kEpsilon = 1e-5f;
constexpr float kNoLowPass = 23999.0f;     // cut-off that leaves the sound unfiltered
constexpr float kSpeedOfSound = 340.2f;    // m/s
constexpr SoundCategory kSpeakerGroup = static_cast<SoundCategory>(0x1E);
constexpr int kMaxUpdateGroups = 8;

ape::Matrix34 g_listener = {
    { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f },
    { 0.0f, 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f } };

// x^e evaluated the way the console does it: by interpolating the bit
// patterns of the doubles x and 1.0 (exact for e = 0 and 1, a cheap
// approximation in between).
float FastPow(float x, float e)
{
    const double one = 1.0;
    const double base = x;
    int64_t oneBits, baseBits;
    std::memcpy(&oneBits, &one, sizeof(one));
    std::memcpy(&baseBits, &base, sizeof(base));
    const int64_t bits = static_cast<int64_t>(static_cast<float>(baseBits) * e +
                                              (1.0f - e) * static_cast<float>(oneBits));
    double result;
    std::memcpy(&result, &bits, sizeof(result));
    return static_cast<float>(result);
}

// 1 at t <= 0, 0 at t >= 1 and 1 - t^exponent in between.
float Falloff(float t, float exponent)
{
    if (t <= 0.0f)
        return 1.0f;
    if (t >= 1.0f)
        return 0.0f;
    float power;
    if (std::fabs(t - 1.0f) < kEpsilon)
        power = t;
    else if (exponent == 0.0f)
        power = 1.0f;
    else
        power = FastPow(t, exponent);
    return 1.0f - power;
}

// Pitch shift of a source approaching at 'speed' m/s, in 1/128 semitones
// (the library's 989snd helper).
int32_t DopplerPitch(float speed)
{
    if (speed >= kSpeedOfSound)
        speed = kSpeedOfSound - 1.0f;
    return static_cast<int32_t>(std::log2(kSpeedOfSound / (kSpeedOfSound - speed)) * 1536.0f);
}

// Register 1 of sounds with a distance step: distance / step, at most 127.
bool DistanceRegister(const SoundDef& def, float distance, int8_t* value)
{
    if (def.distanceStep <= 0.0f)
        return false;
    int steps = 127;
    if (distance < def.distanceStep * 127.0f) {
        steps = std::min(static_cast<int>(distance / def.distanceStep), 127);
        if (steps < 0)
            return false;
    }
    *value = static_cast<int8_t>(steps);
    return true;
}

// Spread derived from the elevation: 360 degrees straight above or below
// the listener, none otherwise.
int32_t SpreadFromElevation(int32_t elevation)
{
    return (std::abs(elevation) / 90) * 360;
}

void SetLowPass(LibraryFilter& filter, float cutoff)
{
    filter.type = kLibFilter_LowPass;
    filter.cutoff = cutoff;
    filter.resonance = g_audioGlobalLpfResonance;
}

// Occlusion of a sound at 'position' by the listener's sound zone: sounds
// outside the zone get the zone's outside volume and low-pass.
void ZoneOcclusion(const float position[3], float* volume, float* lowPass)
{
    *volume = 1.0f;
    *lowPass = kNoLowPass;
    const SoundZone* zone = ActiveSoundZones();
    if (zone && zone->activeTriggers && (zone->field_08 < 1.0f || zone->field_0C < kNoLowPass)) {
        const float outside = ZoneExclusion(zone, position);
        *volume = (zone->field_08 - 1.0f) * outside + 1.0f;
        *lowPass = (zone->field_0C - kNoLowPass) * outside + kNoLowPass;
    }
}

// Moves 'value' towards 'target' by at most 'step'.
float Approach(float value, float target, float step)
{
    if (value < target)
        return std::min(value + step, target);
    if (value > target)
        return std::max(value - step, target);
    return value;
}

int32_t DopplerFor(const ape::Vec3& ear, const float position[3], const float velocity[3])
{
    const float rel[3] = { ear.x - position[0], ear.y - position[1], ear.z - position[2] };
    const float length = std::sqrt(rel[0] * rel[0] + rel[1] * rel[1] + rel[2] * rel[2]);
    const float approach = (rel[0] * velocity[0] + rel[1] * velocity[1] + rel[2] * velocity[2]) / length;
    return DopplerPitch(approach * g_audioDopplerSpeedExaggeration);
}

float DistanceSq(const float a[3], const ape::Vec3& b)
{
    const float dx = a[0] - b.x, dy = a[1] - b.y, dz = a[2] - b.z;
    return dx * dx + dy * dy + dz * dz;
}

} // namespace

const ape::Matrix34& ListenerTransform()
{
    return g_listener;
}

void SetListenerTransform(const ape::Matrix34& transform)
{
    g_listener = transform;
}

// @func 0x00440B48 Voice::Reset
void Voice::Reset()
{
    *this = Voice();
    // NOTE: the console marks a free record's handle with -1 and leaves the
    // two mix copies uninitialised; the port's records start from the
    // default mix.
    handle = 0;
}

// @func 0x00442478 ComputeVoiceMix
void ComputeVoiceMix(VoiceMix& mix, const ape::Matrix34& listener, const float position[3],
                     const float velocity[3], const SoundDef& def, AudioBus* emitter,
                     AudioBus* attenuator, bool zoneFilter, bool doppler)
{
    const ape::Vec3& ear = listener.translation;
    mix.distance = std::sqrt(DistanceSq(position, ear));

    // Normalised distance: 0 up to the minimum distance, 1 at the maximum.
    float t = 0.0f;
    if (!attenuator || !AttenuatorFalloff(attenuator, position, &t)) {
        if (mix.distance > def.minDistance)
            t = (mix.distance - def.minDistance) / (def.maxDistance - def.minDistance);
    }
    const float dry = Falloff(t, def.dryExponent);
    float wet = 1.0f;
    if (t > 0.0f)
        wet = t < def.wetRange ? Falloff(t / def.wetRange, def.wetExponent) : 0.0f;

    if (emitter && def.zoned) {
        mix.emitterVolume = SoundVolumeWeight(emitter);
        mix.volume = mix.requestedVolume * mix.emitterVolume * mix.zoneVolume;
    }

    mix.dopplerPitch = 0;
    if (std::max(dry, wet) <= 0.0f) {
        mix.azimuth = 0;
        mix.elevation = 0;
    } else {
        mix.distanceLowPass = Falloff(t, def.lowPassExponent) *
                                  (g_audioGlobalLpfMaxFrequency - def.minLowPass) + def.minLowPass;
        mix.lowPass = std::min(mix.zoneLowPass, mix.distanceLowPass);

        if (zoneFilter) {
            // Sounds outside the zone the listener is in are muffled by it.
            float zoneVolume, zoneLowPass;
            ZoneOcclusion(position, &zoneVolume, &zoneLowPass);
            mix.zoneVolume = zoneVolume;
            mix.zoneLowPass = zoneLowPass;
            mix.lowPass = std::min(zoneLowPass, mix.distanceLowPass);
            mix.volume = mix.requestedVolume * mix.emitterVolume * zoneVolume;
        }

        if (!attenuator) {
            ape::Vec3 local;
            ape::Matrix34InvTransformPoint(local, { position[0], position[1], position[2], 0.0f }, listener);
            float azimuth = std::atan2(local.x, -local.z) * 57.2957763671875f;
            if (azimuth < 0.0f)
                azimuth += 360.0f;
            if (azimuth >= 360.0f)
                azimuth -= 360.0f;
            azimuth = std::clamp(azimuth, 0.0f, 359.9f);
            mix.azimuth = static_cast<int32_t>(static_cast<int64_t>(azimuth));
            const float length = std::sqrt(local.x * local.x + local.y * local.y + local.z * local.z);
            mix.elevation = length > 0.0f ? static_cast<int32_t>(local.y / length * 90.0f) : 0;
        }

        if (doppler)
            mix.dopplerPitch = DopplerFor(ear, position, velocity);
    }

    mix.dryGain = std::clamp(dry, 0.0f, 1.0f);
    mix.wetGain = std::clamp(wet, 0.0f, 1.0f);
}

// @func 0x00441D68 BuildLibraryParams
void BuildLibraryParams(LibraryVoiceParams& out, VoiceMix& mix, const SoundDef& def,
                        const VoiceMix* next)
{
    if (!next) {
        out.volume = mix.volume;
        out.azimuth = mix.azimuth;
        if (!mix.spreadOverride)
            mix.spread = SpreadFromElevation(mix.elevation);
        out.spread = mix.spread;
        out.dryLevelA = mix.dryGain;
        out.dryLevelB = mix.dryGain;
        uint32_t mixBits = kLibMix_DryA | kLibMix_DryB;
        if (!g_audioDisableReverb) {
            for (int i = 0; i < 3; ++i) {
                out.sendLevel[i] = mix.wetGain;
                out.sendBus[i] = i;
            }
            mixBits |= kLibMix_SendLevels | kLibMix_SendBuses;
        }
        out.mixChanged = mixBits | kLibMix_Filter0;
        SetLowPass(out.filters[0], mix.lowPass);
        if (def.category == kSpeakerGroup) {
            // Dialogue played through a speaker: band-limited.
            out.filters[1] = { kLibFilter_LowPass, 1.0f, g_audioSpeakerLpfCutoff, g_audioSpeakerLpfResonance };
            out.filters[2] = { kLibFilter_HighPass, 1.0f, g_audioSpeakerHpfCutoff, g_audioSpeakerHpfResonance };
            out.mixChanged = mixBits | kLibMix_Filter0 | kLibMix_Filter1 | kLibMix_Filter2;
        }
        out.changed |= kLib_Volume | kLib_Azimuth | kLib_Spread | kLib_Mix;
        int8_t steps;
        if (DistanceRegister(def, mix.distance, &steps)) {
            out.registers[1] = steps;
            out.changed |= kLib_Register0 << 1;
        }
        out.changed |= kLib_Pitch;
        out.pitch = mix.dopplerPitch;
        return;
    }

    if (std::fabs(mix.volume - next->volume) >= kEpsilon) {
        out.volume = next->volume;
        out.changed |= kLib_Volume;
    }
    if (std::fabs(mix.dryGain - next->dryGain) >= kEpsilon) {
        out.dryLevelA = next->dryGain;
        out.dryLevelB = next->dryGain;
        out.mixChanged |= kLibMix_DryA | kLibMix_DryB;
        out.changed |= kLib_Mix;
    }
    if (!g_audioDisableReverb && std::fabs(mix.wetGain - next->wetGain) >= kEpsilon) {
        for (float& level : out.sendLevel)
            level = next->wetGain;
        out.mixChanged |= kLibMix_SendLevels;
        out.changed |= kLib_Mix;
    }
    if (mix.azimuth != next->azimuth) {
        mix.azimuth = next->azimuth;
        out.azimuth = next->azimuth;
        out.changed |= kLib_Azimuth;
    }
    mix.spreadOverride = next->spreadOverride;
    int32_t spread = mix.spread;
    if (next->spreadOverride) {
        spread = next->spread;
    } else if (mix.elevation != next->elevation) {
        mix.elevation = next->elevation;
        spread = SpreadFromElevation(next->elevation);
    }
    if (mix.spread != spread) {
        mix.spread = spread;
        out.spread = spread;
        out.changed |= kLib_Spread;
    }
    if (std::fabs(mix.lowPass - next->lowPass) >= kEpsilon) {
        SetLowPass(out.filters[0], next->lowPass);
        out.changed |= kLib_Mix;
        out.mixChanged |= kLibMix_Filter0;
    }
    if (std::fabs(mix.distance - next->distance) >= kEpsilon) {
        int8_t steps;
        if (DistanceRegister(def, next->distance, &steps)) {
            out.registers[1] = steps;
            out.changed |= kLib_Register0 << 1;
        }
    }
    if (mix.dopplerPitch != next->dopplerPitch) {
        out.pitch = next->dopplerPitch;
        out.changed |= kLib_Pitch;
    }
}

// @func 0x0044385C TrackExclusiveVoice
bool TrackExclusiveVoice(VoiceId id, uint32_t key, int32_t priority)
{
    if (!IsVoiceValid(id))
        return false;
    VoiceId current;
    int32_t currentPriority;
    FindTrackedVoice(key, &current, &currentPriority);
    if (IsVoiceValid(current) && currentPriority >= priority)
        return false;
    StopVoice(current, false);
    TrackVoice(key, id, priority);
    return true;
}

namespace {
// Whether a silenced voice of the sound waits at this place for the listener to come near.
bool WaitsSilenced(const SoundDef* def, const float* position)
{
    constexpr float kSamePlace = 1.0f;   // metres
    for (VoiceId id : Voices().Ids()) {
        const Voice* voice = Voices().Find(id);
        if (voice && voice->culled && voice->def == def &&
            DistanceSq(position, {voice->position[0], voice->position[1], voice->position[2], 0.0f}) <
                kSamePlace * kSamePlace)
            return true;
    }
    return false;
}
} // namespace

// @func 0x00444610 StartVoice
VoiceId StartVoice(SoundDef* def, const SoundParams* params)
{
    if (!def || !params)
        return 0;
    const uint32_t flags = params->flags;
    const bool hold = (flags & kPlay_Hold) != 0;
    if (g_audioDisablePlayingAllSounds)
        return 0;
    if (g_audioDisablePlayingStreamedSounds && def->variantCount != 0)
        return 0;

    // The exclusivity group must be free or held by a lower priority.
    const uint32_t group = params->exclusiveGroup;
    if (!hold && group != 0) {
        VoiceId holder;
        int32_t holderPriority;
        FindTrackedVoice(group, &holder, &holderPriority);
        if (IsVoiceValid(holder) && params->exclusivePriority <= holderPriority)
            return 0;
    }
    if (Voices().Full())
        return 0;

    VoiceMix mix;
    if (flags & kPlay_Volume) {
        mix.requestedVolume = params->volume >= 0.0f ? params->volume : 1.0f;
        mix.volume = mix.requestedVolume;
    }

    const bool positional = (flags & kPlay_Positional) && params->field_24 == 0;
    bool doppler = false;
    AudioBus* emitter = params->busA;
    if (positional) {
        doppler = (flags & kPlay_Doppler) != 0;
        const bool tooFar =
            def->cullDistance * def->cullDistance < DistanceSq(params->position, g_listener.translation);
        if (!def->persistent && tooFar)
            return 0;
        // NOTE: PC guard. An animation starts its looping sound anew on every pass; out of
        // hearing the console silences each of them and keeps it, and they all sound at once
        // when the player comes near (the torture racks of Japan's prison).
        if (def->persistent && tooFar && group == 0 && WaitsSilenced(def, params->position))
            return 0;
        if (!emitter && def->zoned)
            emitter = FindSoundVolumeAt(params->position);
        ComputeVoiceMix(mix, g_listener, params->position, params->velocity, *def, emitter,
                        params->busB, true, doppler);
        if (!def->persistent && mix.dryGain < g_audioMinDryVolumeToPlayOneShot &&
            mix.wetGain < g_audioMinWetVolumeToPlayOneShot)
            return 0;
    } else {
        mix.azimuth = 0;
        mix.elevation = 0;
    }

    LibraryVoiceParams library;
    BuildLibraryParams(library, mix, *def, nullptr);
    if (params->pitch != 0) {
        library.changed |= kLib_Pitch;
        library.pitch = params->pitch;
    }
    if (hold) {
        library.options |= kLibOption_Hold;
        library.changed |= kLib_Options;
    }
    for (int i = 0; i < 4; ++i) {
        const uint32_t bit = kPlay_Register0 << i;
        if (flags & bit) {
            library.registers[i] = params->registers[i];
            library.changed |= bit;
        }
    }

    const uint32_t bank = def->bank ? def->bank->libraryBank : 0;
    const SoundHandle handle = Backend().PlaySound(bank, def->soundIndex, library);
    if (!Backend().IsPlaying(handle))
        return 0;   // the console reads the library's last error and drops it

    Voice voice;
    voice.Reset();
    voice.handle = handle;
    voice.def = def;
    voice.emitter = emitter;
    voice.countedInCategory = positional;
    voice.doppler = doppler;
    voice.held = hold;
    if (positional) {
        const int groups = std::min(1 << (g_audioSoundParamsLoadBalanceFactor.Get() & 31), kMaxUpdateGroups);
        voice.counterIndex = JoinLeastBusyCounter(groups);
        voice.zoneVolume[0] = voice.zoneVolume[1] = mix.zoneVolume;
        voice.zoneLowPass[0] = voice.zoneLowPass[1] = mix.zoneLowPass;
        for (int i = 0; i < 3; ++i) {
            if (std::fabs(voice.position[i] - params->position[i]) >= kEpsilon)
                voice.positionDirty = true;
            if (std::fabs(voice.velocity[i] - params->velocity[i]) >= kEpsilon)
                voice.velocityDirty = true;
        }
        if (voice.positionDirty)
            std::copy(params->position, params->position + 3, voice.position);
        if (voice.velocityDirty)
            std::copy(params->velocity, params->velocity + 3, voice.velocity);
    }
    voice.wanted = mix;
    voice.sent = mix;
    voice.attenuator = params->busB;
    voice.trackKey = group;
    voice.trackPriority = params->exclusivePriority;
    voice.group = def->category;

    const VoiceId id = Voices().Add(voice);
    if (!hold && group != 0)
        TrackExclusiveVoice(id, group, params->exclusivePriority);
    return id;
}

// @func 0x0044A374 PlaySoundWithParams
VoiceId PlaySoundWithParams(const SoundName* name, const SoundParams* params)
{
    if (!name || !name->def)
        return 0;
    return StartVoice(name->def, params);
}

// @func 0x0044C474 PlaySound
VoiceId PlaySound(const SoundName* name, const float* position, const float* volume,
                  uint32_t field24, bool hold, int32_t pitch, AudioBus* soundVolume,
                  AudioBus* attenuator, const int8_t* register0, const int8_t* register3)
{
    SoundParams params;
    if (position) {
        std::copy(position, position + 3, params.position);
        params.flags |= kPlay_Positional;
    }
    if (volume) {
        params.volume = *volume;
        params.flags |= kPlay_Volume;
    }
    params.field_24 = field24;
    if (hold)
        params.flags |= kPlay_Hold;
    params.pitch = pitch;
    SetRequestBusA(params, soundVolume);
    SetRequestBusB(params, attenuator);
    if (register0) {
        params.registers[0] = *register0;
        params.flags |= kPlay_Register0;
    }
    if (register3) {
        params.registers[3] = *register3;
        params.flags |= kPlay_Register0 << 3;
    }
    const VoiceId id = (name && name->def) ? StartVoice(name->def, &params) : 0;
    SetRequestBusA(params, nullptr);
    SetRequestBusB(params, nullptr);
    return id;
}

// @func 0x00443A78 SetVoiceHeld
bool SetVoiceHeld(VoiceId id, bool held)
{
    Voice* voice = AudioEnabled() ? Voices().Find(id) : nullptr;
    if (!voice)
        return false;
    if (held) {
        if (voice->trackKey != 0)
            ForgetTrackedVoice(voice->trackKey, id);
        Backend().SetHold(voice->handle, true);
    } else {
        if (voice->trackKey != 0 && !TrackExclusiveVoice(id, voice->trackKey, voice->trackPriority)) {
            StopVoice(id, true);
            return true;
        }
        Backend().SetHold(voice->handle, false);
    }
    voice->held = held;
    return true;
}

// @func 0x00443CE0 UpdateVoiceParams
bool UpdateVoiceParams(VoiceId id, const SoundParams* params)
{
    Voice* voice = AudioEnabled() ? Voices().Find(id) : nullptr;
    if (!voice || !params)
        return false;
    bool positional = voice->countedInCategory;
    if (params->flags & kPlay_Positional) {
        voice->countedInCategory = true;
        positional = true;
        if (std::fabs(voice->position[0] - params->position[0]) >= kEpsilon ||
            std::fabs(voice->position[1] - params->position[1]) >= kEpsilon ||
            std::fabs(voice->position[2] - params->position[2]) >= kEpsilon) {
            std::copy(params->position, params->position + 3, voice->position);
            voice->positionDirty = true;
        }
    }
    // NOTE: the console tests the whole flag word (read as a float) before
    // taking the velocity.
    if (positional && params->flags != 0 &&
        (std::fabs(voice->velocity[0] - params->velocity[0]) >= kEpsilon ||
         std::fabs(voice->velocity[1] - params->velocity[1]) >= kEpsilon ||
         std::fabs(voice->velocity[2] - params->velocity[2]) >= kEpsilon)) {
        std::copy(params->velocity, params->velocity + 3, voice->velocity);
        voice->velocityDirty = true;
    }
    if (params->exclusiveGroup != 0 && voice->held) {
        voice->trackKey = params->exclusiveGroup;
        voice->trackPriority = params->exclusivePriority;
    }
    return true;
}

// @func 0x00443EC0 ReleaseRequestVoice
VoiceId ReleaseRequestVoice(SoundRequest* request, const SoundParams* params)
{
    if (!request->hasVoice || !IsVoiceValid(request->voice))
        return 0;
    const SoundParams defaults;
    if (!params)
        params = &defaults;
    if (!PauseJustChanged() && !request->startedThisUpdate) {
        UpdateVoiceParams(request->voice, params);
        SetVoiceHeld(request->voice, false);
        request->detached = true;
    } else {
        request->field_64 = true;
    }
    return request->voice;
}

// @func 0x00449478 StopForeignSounds
void StopForeignSounds()
{
    Requests().RetireForeignRequests();
    const SoundBankDefs* keep = DefaultSoundBank();
    for (VoiceId id : Voices().Ids()) {
        const Voice* voice = Voices().Find(id);
        if (voice && voice->def && voice->def->bank != keep)
            StopVoice(id, false);
    }
}

// @func 0x00442C10 UpdateVoicePosition
// The zone occlusion of a positional voice is smoothed: the current values
// move towards the zone's at "Audio.DeltaOcclusionGain" per second and
// "Audio.DeltaOcclusionFrequency" Hz per second.
void UpdateVoicePosition(Voice& voice, const ape::Matrix34& listener, bool listenerStill, float dt)
{
    VoiceMix& mix = voice.wanted;
    ComputeVoiceMix(mix, listener, voice.position, voice.velocity, *voice.def, voice.emitter,
                    voice.attenuator, false, false);
    if (voice.doppler && (voice.positionDirty || voice.velocityDirty || listenerStill))
        mix.dopplerPitch = DopplerFor(listener.translation, voice.position, voice.velocity);
    if (voice.positionDirty || SoundZonesDirty())
        ZoneOcclusion(voice.position, &voice.zoneVolume[1], &voice.zoneLowPass[1]);

    voice.zoneVolume[0] = Approach(voice.zoneVolume[0], voice.zoneVolume[1], g_audioDeltaOcclusionGain * dt);
    voice.zoneLowPass[0] = Approach(voice.zoneLowPass[0], voice.zoneLowPass[1],
                                    g_audioDeltaOcclusionFrequency * dt);
    mix.zoneVolume = voice.zoneVolume[0];
    mix.zoneLowPass = voice.zoneLowPass[0];
    mix.lowPass = std::min(mix.distanceLowPass, voice.zoneLowPass[0]);
    mix.volume = mix.requestedVolume * mix.emitterVolume * voice.zoneVolume[0];
}

// @func 0x00442250 ApplyVoiceMix
// NOTE: a change of the low-pass cut-off alone is not sent (the console
// does not compare it).
void ApplyVoiceMix(Voice& voice)
{
    const VoiceMix& sent = voice.sent;
    const VoiceMix& wanted = voice.wanted;
    const bool changed =
        std::fabs(sent.volume - wanted.volume) >= kEpsilon ||
        std::fabs(sent.dryGain - wanted.dryGain) >= kEpsilon ||
        std::fabs(sent.wetGain - wanted.wetGain) >= kEpsilon ||
        sent.azimuth != wanted.azimuth || sent.elevation != wanted.elevation ||
        sent.dopplerPitch != wanted.dopplerPitch || sent.spreadOverride != wanted.spreadOverride ||
        (voice.def->distanceStep > 0.0f && std::fabs(sent.distance - wanted.distance) >= kEpsilon);
    if (!voice.culled && changed && Backend().IsPlaying(voice.handle)) {
        LibraryVoiceParams library;
        BuildLibraryParams(library, voice.sent, *voice.def, &voice.wanted);
        voice.sent = voice.wanted;
        Backend().UpdateSound(voice.handle, library);
    }
    voice.positionDirty = false;
}

// @func 0x0044448C ResumeCulledVoice
bool ResumeCulledVoice(VoiceId id)
{
    Voice* voice = AudioEnabled() ? Voices().Find(id) : nullptr;
    if (!voice || !voice->culled)
        return false;
    LibraryVoiceParams library;
    // NOTE: like the console, the restart is built from the mix last sent.
    BuildLibraryParams(library, voice->sent, *voice->def, nullptr);
    voice->sent = voice->wanted;
    const SoundDef& def = *voice->def;
    voice->handle = Backend().PlaySound(def.bank ? def.bank->libraryBank : 0, def.soundIndex, library);
    if (!Backend().IsPlaying(voice->handle))
        return false;
    voice->culled = false;
    return true;
}

} // namespace audio
} // namespace sly

// ---------------------------------------------------------------------------
// Sound request queue update
// ---------------------------------------------------------------------------
namespace sly {
namespace audio {

namespace {
// Streams the queue may keep buffered at once, and the most held
// (immediate) requests among them.
constexpr int kStreamBudget = 18;
constexpr int kMaxHeldStreams = 4;

Voice* PlayingVoice(VoiceId id)
{
    Voice* voice = AudioEnabled() ? Voices().Find(id) : nullptr;
    return (voice && Backend().IsPlaying(voice->handle)) ? voice : nullptr;
}
} // namespace

void SoundQueue::Retire(SoundRequest* request)
{
    Unlink(request);
    request->hasVoice = false;
    request->queued = false;
    if (request->refCount == 0) {
        Recycle(request);
        return;
    }
    request->next = m_pending;
    if (m_pending)
        m_pending->prev = request;
    request->prev = nullptr;
    m_pending = request;
}

// @func 0x004451EC SoundQueue::StartRequest
// Held (immediate) requests start their voice with kPlay_Hold and keep it;
// the voices of waiting requests are detached once started.
bool SoundQueue::StartRequest(SoundRequest* request)
{
    if (request->resumeVoice == 0) {
        if (request->immediate)
            request->params.flags |= kPlay_Hold;
        else
            request->params.flags &= ~kPlay_Hold;
        request->voice = StartVoice(request->name ? request->name->def : nullptr, &request->params);
        request->startedThisUpdate = true;
        if (PlayingVoice(request->voice)) {
            request->detached = !request->immediate;
            request->hasVoice = true;
            return true;
        }
    } else if (ResumeCulledVoice(request->resumeVoice)) {
        request->voice = request->resumeVoice;
        request->detached = true;
        request->hasVoice = true;
        return true;
    }
    return false;
}

// @func 0x004454B4 SoundQueue::UpdateList
// Walks one list in priority order. Each request uses up its sound's stream
// count from the budget whether or not it gets to play: requests without a
// voice are marked to start if they fit, playing ones that no longer fit
// lose their voice (persistent sounds are only silenced). Requests whose
// sound or voice has gone are retired.
void SoundQueue::UpdateList(float dt, SoundRequest* head, int* streamBudget)
{
    int heldStreams = 0;
    SoundRequest* next = nullptr;
    for (SoundRequest* request = head; request; request = next) {
        next = request->next;
        int cost = 0;
        request->startedThisUpdate = false;
        if (request->hasVoice)
            request->elapsed += dt;

        const SoundDef* def = SoundNameDef(request->name);
        if (!def) {
            StopVoice(request->voice, false);
            Retire(request);
        } else if (!request->hasVoice) {
            cost = def->variantCount;
            request->startable = false;
            if (!request->immediate || heldStreams < kMaxHeldStreams) {
                if (cost < *streamBudget) {
                    request->startable = true;
                    if (request->immediate)
                        ++heldStreams;
                }
            } else {
                cost = 0;
            }
        } else {
            cost = def->variantCount;
            request->startable = false;
            if (Voice* voice = PlayingVoice(request->voice)) {
                if (*streamBudget < cost) {
                    // NOTE: the console formats a warning here for held
                    // requests ("Stopping buffered queued sound ...").
                    if (!def->persistent) {
                        StopVoice(request->voice, false);
                    } else {
                        if (voice->def->persistent)
                            voice->culled = true;
                        Backend().Stop(voice->handle, true);
                    }
                    Retire(request);
                } else {
                    if (request->immediate)
                        ++heldStreams;
                    if (request->field_64) {
                        ReleaseRequestVoice(request, nullptr);
                        request->field_64 = PauseJustChanged();
                    }
                }
            } else {
                // NOTE: a voice lost while still held makes the console format
                // a warning ("Buffered stream got stolen ...").
                Retire(request);
            }
        }
        *streamBudget -= cost;
    }
}

// @func 0x00445C94 SoundQueue::RetireForeignRequests
void SoundQueue::RetireForeignRequests()
{
    const SoundBankDefs* keep = DefaultSoundBank();
    auto retireForeign = [this, keep](SoundRequest* head) {
        SoundRequest* next = nullptr;
        for (SoundRequest* request = head; request; request = next) {
            next = request->next;
            const SoundDef* def = SoundNameDef(request->name);
            if (def && def->bank == keep)
                continue;
            StopVoice(request->voice, false);
            Retire(request);
        }
    };
    retireForeign(m_playingHead);
    retireForeign(m_waiting);
}

// @func 0x00445A40 SoundQueue::Update
void SoundQueue::Update(float dt)
{
    int streamBudget = kStreamBudget;
    UpdateList(dt, m_playingHead, &streamBudget);
    UpdateList(dt, m_waiting, &streamBudget);
    auto startMarked = [this](SoundRequest* head) {
        SoundRequest* next = nullptr;
        for (SoundRequest* request = head; request; request = next) {
            next = request->next;
            if (request->startable && !StartRequest(request))
                Retire(request);
        }
    };
    startMarked(m_playingHead);
    startMarked(m_waiting);
}

} // namespace audio
} // namespace sly

// ---------------------------------------------------------------------------
// Reverb zones and the audio update
// ---------------------------------------------------------------------------
namespace sly {
namespace audio {

namespace {

constexpr int kReverbSlots = 3;

// Reverb slots (0x010AFB40..0x010AFB7C).
struct ReverbSlot {
    const SoundZone* applied = nullptr;  // zone whose preset the library has
    const SoundZone* zone = nullptr;     // zone assigned to the slot
    float sentLevel = -1.0f;             // send level last given to the library
    float fade = 0.0f;                   // 0..1 fade-in after a preset change
    float delay = 1.0f;                  // seconds before the fade starts
};
ReverbSlot g_reverb[kReverbSlots];
int g_reverbNextSlot = 0;                // 0x010AFB7C round robin of the load balanced update

float g_listenerHeading = 0.0f;          // 0x00F65B84
// Listener position of the "listener still" test (0x010B1600, set once).
ape::Vec3 g_stillListener = { 0.0f, 0.0f, 0.0f, 0.0f };

bool InSlots(const SoundZone* zone)
{
    for (const ReverbSlot& slot : g_reverb)
        if (slot.zone == zone)
            return true;
    return false;
}

void SendReverb(int index)
{
    ReverbSlot& slot = g_reverb[index];
    float level = 0.0f;
    if (slot.zone) {
        if (slot.applied != slot.zone) {
            Backend().SetReverbPreset(index, slot.zone->mixName);
            slot.fade = 0.0f;
            slot.applied = slot.zone;
        }
        level = slot.zone->weight * slot.fade;
    }
    if (std::fabs(slot.sentLevel - level) >= kEpsilon) {
        // NOTE: the console also passes a constant 1.0 (likely a ramp time).
        Backend().SetReverbLevel(index, level);
        slot.sentLevel = level;
    }
}

} // namespace

void ResetReverbSlots()
{
    for (ReverbSlot& slot : g_reverb)
        slot = ReverbSlot();
    g_reverbNextSlot = 0;
}

float ListenerHeading()
{
    return g_listenerHeading;
}

// @func 0x004473C0 UpdateReverbZones
// NOTE: the zone's name field (+0x1C) is what the library gets as the
// reverb preset name.
void UpdateReverbZones(float dt)
{
    if (g_audioDisableReverb)
        return;
    if (SoundZonesDirty()) {
        // The three strongest active zones, weakest first.
        float weights[kReverbSlots] = {};
        const SoundZone* strongest[kReverbSlots] = {};
        for (const SoundZone* zone = ActiveSoundZones(); zone; zone = zone->older) {
            if (zone->weight <= weights[0])
                continue;
            int at = 1;
            for (; at < kReverbSlots && zone->weight >= weights[at]; ++at) {
                weights[at - 1] = weights[at];
                strongest[at - 1] = strongest[at];
            }
            weights[at - 1] = zone->weight;
            strongest[at - 1] = zone;
        }
        // Slots keep their zone while it stays among them; a freed slot takes
        // the strongest zone that has none.
        for (ReverbSlot& slot : g_reverb) {
            if (slot.zone && std::find(strongest, strongest + kReverbSlots, slot.zone) != strongest + kReverbSlots)
                continue;
            const SoundZone* pick = nullptr;
            for (int i = kReverbSlots - 1; i >= 0 && strongest[i]; --i) {
                if (!InSlots(strongest[i])) {
                    pick = strongest[i];
                    break;
                }
            }
            slot.zone = pick;
        }
    }

    for (ReverbSlot& slot : g_reverb) {
        if (!slot.zone)
            continue;
        if (slot.delay > 0.0f)
            slot.delay -= dt;
        else if (slot.fade < 1.0f)
            slot.fade = std::min(slot.fade + dt, 1.0f);
    }

    if (!g_audioLoadBalanceReverbGains) {
        for (int i = 0; i < kReverbSlots; ++i)
            SendReverb(i);
    } else {
        SendReverb(g_reverbNextSlot);
        g_reverbNextSlot = (g_reverbNextSlot + 1) % kReverbSlots;
    }
}

// @func 0x0044B310 UpdateAudio
void UpdateAudio(float dt, const ape::Matrix34& camera)
{
    const ape::Vec3& ear = camera.translation;
    if (!AudioEnabled())
        return;
    // NOTE: the console only refreshes its reference position while the
    // listener stays at it, so after the first move the flag (which makes
    // the doppler pitch of unmoved voices be recomputed) stays clear.
    const bool listenerStill = std::fabs(g_stillListener.x - ear.x) < kEpsilon &&
                               std::fabs(g_stillListener.y - ear.y) < kEpsilon &&
                               std::fabs(g_stillListener.z - ear.z) < kEpsilon;
    if (listenerStill)
        g_stillListener = ear;

    Requests().Update(dt);
    ApplyMix(dt);
    UpdateReverbZones(dt);

    const float fx = -camera.zAxis.x, fz = -camera.zAxis.z;
    const float inv = 1.0f / std::sqrt(fz * fz + fx * fx + 0.0f);
    g_listenerHeading = std::atan2(fz * inv, fx * inv) * 57.2957763671875f;
    SetListenerTransform(camera);

    const int groups = std::min(1 << (g_audioSoundParamsLoadBalanceFactor.Get() & 31), kMaxUpdateGroups);
    const int group = static_cast<int>(AudioFrame() & static_cast<uint32_t>(groups - 1));
    for (VoiceId id : Voices().Ids()) {
        Voice* voice = Voices().Find(id);
        if (!voice)
            continue;
        SoundDef* def = voice->def;
        if (voice->culled) {
            if (DistanceSq(voice->position, ear) >= def->cullDistance * def->cullDistance)
                continue;
            ResumeCulledVoice(id);
        } else if (Backend().IsPlaying(voice->handle)) {
            def->variantCount = std::max(def->variantCount, Backend().SubVoiceCount(voice->handle));
        } else {
            // Finished: the voice gives up its slot.
            if (voice->countedInCategory)
                LeaveCounter(voice->counterIndex);
            if (voice->trackKey != 0)
                ForgetTrackedVoice(voice->trackKey, id);
            if (id == MusicVoice())
                SetMusicVoice(0, nullptr);
            Voices().Remove(id);
            continue;
        }

        if (voice->countedInCategory && voice->counterIndex == group) {
            UpdateVoicePosition(*voice, camera, listenerStill, dt);
            ApplyVoiceMix(*voice);
        }
        if (def->cullDistance < voice->wanted.distance && IsVoiceValid(id)) {
            if (def->persistent)
                voice->culled = true;
            Backend().Stop(voice->handle, true);
        }
    }

    UpdateMusic(dt);
    ClearSoundZonesDirty();
    AdvanceAudioFrame();
    ClearPauseChanged();
}

} // namespace audio
} // namespace sly
