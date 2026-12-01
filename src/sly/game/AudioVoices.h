// openTIT - Starting voices and keeping their mix up to date: the distance
// model, the listener's sound zone occlusion, doppler and the parameter
// blocks handed to the sound library (0x00440B48-0x0044C474).
#pragma once

#include "sly/game/AudioSystem.h"

#include "ape/math/ApeMath.h"

namespace sly { namespace entity { class Entity; } }

namespace sly {
namespace audio {

struct SoundZone;

// Listener transform of the positional voices (0x010B0230, translation at
// 0x010B0260); the audio update copies the camera's transform into it.
const ape::Matrix34& ListenerTransform();
void SetListenerTransform(const ape::Matrix34& transform);

// Computes the mix of a positional sound at 'position' moving with
// 'velocity' for the listener. With 'zoneFilter' the listener's sound zone
// occludes sounds outside it; with 'doppler' the pitch follows the speed
// towards the listener. 'emitter' scales the volume of zoned sounds and
// 'attenuator' replaces the distance falloff.
void ComputeVoiceMix(VoiceMix& mix, const ape::Matrix34& listener, const float position[3],
                     const float velocity[3], const SoundDef& def, AudioBus* emitter,
                     AudioBus* attenuator, bool zoneFilter, bool doppler);
// Library parameters for a mix: all of them for a new voice (next == null;
// 'mix' gets its derived spread) or the ones that differ between 'mix' and
// 'next'.
void BuildLibraryParams(LibraryVoiceParams& out, VoiceMix& mix, const SoundDef& def,
                        const VoiceMix* next);
// Makes 'id' the voice of exclusivity group 'key' if the group is free or
// its voice has a lower priority (that voice is stopped). False otherwise.
bool TrackExclusiveVoice(VoiceId id, uint32_t key, int32_t priority);
// Starts a voice of 'def'; 0 when nothing was played (sounds disabled,
// group taken, out of range or too quiet, pool full, library failure).
VoiceId StartVoice(SoundDef* def, const SoundParams* params);
// Plays a sound with a parameter block / with the common parameters.
VoiceId PlaySoundWithParams(const SoundName* name, const SoundParams* params);
VoiceId PlaySound(const SoundName* name, const float* position, const float* volume,
                  uint32_t field24, bool hold, int32_t pitch, AudioBus* soundVolume,
                  AudioBus* attenuator, const int8_t* register0, const int8_t* register3);
// Holds a voice out of its exclusivity group (library option 2 set) or
// releases it into the group again; a released voice that loses its group
// is stopped. False without such a voice.
bool SetVoiceHeld(VoiceId id, bool held);
// Moves a voice to the parameters' position / velocity (and exclusivity
// group for held voices). False without such a voice.
bool UpdateVoiceParams(VoiceId id, const SoundParams* params);
// Hands a request's voice over to the caller: the voice takes 'params'
// (defaults when null) and joins its exclusivity group. Right after a pause
// change or in the update that started the voice the hand-over is only
// recorded (the queue update retries it). Returns the voice, 0
// without one.
VoiceId ReleaseRequestVoice(SoundRequest* request, const SoundParams* params);
// Stops every request and voice whose sound is not from the level's default
// bank (before the other banks are unloaded).
void StopForeignSounds();
// Recomputes the wanted mix of a positional voice for the listener.
void UpdateVoicePosition(Voice& voice, const ape::Matrix34& listener, bool listenerStill, float dt);
// Picks the reverb of the three strongest active sound zones and fades the
// reverb sends (one slot per call with "Audio.Optimization.LoadBalanceReverbGains").
void UpdateReverbZones(float dt);
// Per-frame audio update: request queue, mix, reverb, listener, voice
// clean-up and the positional voices of this frame's update group.
void UpdateAudio(float dt, const ape::Matrix34& camera);
void ResetReverbSlots();
// Multistate music (AudioMusic.cpp).
void ResetMusicSwitch();
void StartPendingMusic();
void UpdateMusic(float dt);
// Level transitions: reset (0x0044A0C0) and unload (0x004495D8).
void ResetLevelAudio();
void ShutdownLevelAudio();
// Heading of the listener in degrees (0x00F65B84).
float ListenerHeading();
// Sends the wanted mix of a voice to the library when it changed.
void ApplyVoiceMix(Voice& voice);
// Restarts a persistent voice that was silenced out of range.
bool ResumeCulledVoice(VoiceId id);

// Entity side (AudioEntityLinks.cpp).
AudioBus* EntityAudioBus(entity::Entity* entity);
float SoundVolumeWeight(AudioBus* volume);
// Smallest polled sound volume containing a point, or null.
AudioBus* FindSoundVolumeAt(const float point[3]);
bool AttenuatorFalloff(AudioBus* attenuator, const float point[3], float* fraction);
// 0 for points inside the zone's active volume, up to 1 outside it.
float ZoneExclusion(const SoundZone* zone, const float point[3]);

} // namespace audio
} // namespace sly
