// 989snd voice allocator (src/common/valloc.cpp): releasing voices, and the key-off /
// silence requests issued for every voice an instance owns.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "middleware/audio/SndParams.h"
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndAdsr.h"

namespace snd { struct GrainList; }

namespace snd::hand { struct SoundInstance; }
namespace snd::r16 { struct SamplerEnvelope; struct VoiceEffectRecord; struct BrbSource; struct PoolVoice; }

namespace snd::valloc {

// Hardware (SPU) voice as seen from the PPU: a control block shared with the mixer.
struct HwVoiceControl;
struct HwVoice {
    uint8_t pad_0[0x10];
    HwVoiceControl* control_10;
    struct HwVoicePlay* play_14;
};

// Synth voice context: up to two hardware voices plus the free-pool it returns to.
struct SynthVoiceContext {
    // Output taps: the main one and up to three extra (pan code, elevation in degrees,
    // level, spread).
    float level_0;
    float spread_4;
    float sendLevel_8[3];   // default aux send levels and destinations (aux bus index)
    uint32_t sendDest_14[3];
    uint32_t pan_20;
    uint32_t elevationDeg_24;
    uint32_t pad_28;
    uint32_t extraTaps_2C;
    uint32_t tapPan_30[3];
    uint32_t tapElevationDeg_3C[3];
    float tapLevel_48[3];
    float tapSpread_54[3];
    int32_t bufferId_60;    // buffer the voice was last fed
    uint32_t submitFrame_64;
    uint8_t pool_68;        // index of the free-context pool this context belongs to
    uint8_t pad_69;
    uint8_t mixDirty_6A;    // set when the mix changed
    uint8_t pad_6B;
    HwVoice* primary_6C;
    HwVoice* secondary_70;  // optional (stereo pair)
};

// Requests a hardware voice to stop. `immediate` cuts it at once, otherwise it is keyed off
// and allowed to release.
void HwVoiceRequestStop(HwVoice* voice, bool immediate);
// snd_SynthKeyOffVoice: keys off both hardware voices; voices that already finished
// (or were already keyed off) are cut immediately.
void SynthKeyOffVoice(SynthVoiceContext* ctx);
// snd_SynthSilenceVoice: cuts both hardware voices immediately.
void SynthSilenceVoice(SynthVoiceContext* ctx);
// Stops the context's hardware voices and returns the context to its free pool.
void ReleaseVoiceContext(SynthVoiceContext* ctx);
// Puts a context into its free pool.
void AddFreeVoiceContext(SynthVoiceContext* ctx);
// snd_SynthKeyOnVoice: sends the context's output taps (azimuth from the pan code,
// elevation, level, spread) to its submix voice when it has one, otherwise to the synth
// voice's own panner (layout by sampler type), then keys the synth voice on.
void SynthKeyOnVoice(SynthVoiceContext* ctx);
// Mix settings a sound can carry for its voices (only the fields read here).
struct VoiceMixParams {
    uint32_t flags_0;          // 0x20: own send levels, 0x40: own send destinations
    uint8_t pad_4[0x50 - 0x4];
    float sendLevel_50[3];
    uint32_t sendDest_5C[3];
    float level_68;
    uint8_t pad_6C[0x7C - 0x6C];
    float spread_7C;
    uint8_t pad_80[0x9C - 0x80];
    float tapLevel_9C[3];
    float tapSpread_A8[3];
};
// snd_SynthSetVoiceMix (NOTE: name inferred): routes the three aux sends (to aux buses
// 0..7) and sets their levels, then the dry level and spread of every output tap, all
// scaled by `volume` (sends by `sendScale`, levels by `levelScale`, spreads by
// `spreadScale`, each 0..1). `mix` (optional) overrides the context's defaults; `flags`:
// 4 mutes the dry taps, 8 mutes the sends, 0x10 enables the mix's spreads.
void SynthSetVoiceMix(SynthVoiceContext* ctx, float volume, float spreadScale, float levelScale, float sendScale,
                      const VoiceMixParams* mix, uint32_t flags);
// Applies a sound's parameter block (filters, distortion, mix) to the voice; null clears
// the filters and the distortion.
void SynthSetVoiceParams(SynthVoiceContext* ctx, float volume, float spreadScale, float levelScale, float sendScale,
                         const VoiceMixParams* params, uint32_t flags);

// ---- snd_SynthSetVoiceData ----------------------------------------------------------------
// Voice data types: 0 SPU ADPCM, 1 PCM16, 2..4 MP3 (the plugin class is picked by the
// header's format word: 1 -> 2, 2 -> 3, else 4).
enum VoiceDataType : uint32_t { kVoiceAdpcm = 0, kVoicePcm16 = 1, kVoiceMp3First = 2, kVoiceMp3Last = 4 };
// Header of MP3 voice data (0x80 bytes, embedded in front of the data when not given).
struct CompressedVoiceHeader {
    uint8_t pad_0[0x14];
    uint32_t channels_14;
    uint32_t format_18;      // also copied to the plugin block (+0x20)
    uint32_t field_1C, field_20, field_24;
    uint32_t pad_28;
    uint32_t field_2C;
    uint32_t dataOffset_30;  // from the header to the first frame
    uint32_t loopWord_34;    // NOTE: copied to +8 and, for looping voices, +0x10
};
// Optional tap source: with flag 0x400 its tapCount_80 extra output taps are used.
struct VoiceTapSource {
    uint32_t flags_0;
    uint8_t pad_4[0x80 - 4];
    uint32_t tapCount_80;
};
struct AngleRange {
    float min_0, max_4;
    uint32_t pad_8[2];
};
// Output stage shared by the voice plugin blocks (sampler +0x70, MP3 +0x7C, separate
// filter host +0): gains, five filter stages, distortion, tap count, routing flags, four
// angle ranges and the speaker angles of surround voices.
struct VoiceOutputParams {
    uint32_t field_0;
    float gainA_4, gainB_8;
    r16::FilterParams filters_C[5];
    int32_t distortionMode_5C;
    float distortionA_60, distortionB_64;
    uint32_t field_68;
    uint32_t tapCount_6C;
    uint32_t field_70;
    uint32_t routing_74;  // bit 0x2, 0x30 (global mode), 0x40 (mono), 0x1000 speaker angles, 0x10000 no surround
    AngleRange ranges_78[4];
    uint32_t flag80_B8;   // voice flag 0x80
    uint32_t field_BC;
    uint32_t field_C0;
    float speakerAngles_C4[7];
};
// Sampler plugin block (ADPCM / PCM16), 0x12C bytes.
struct SamplerVoiceParams {
    int32_t format_0;        // 0 ADPCM, 1 PCM16
    uint32_t sampleCount_4;
    int32_t loopStart_8;     // sample index, -1 without loop
    uint32_t loopEnd_C;
    uint32_t field_10;
    uint32_t data_14;        // sound RAM address
    uint32_t field_18;
    uint32_t loopData_1C;    // loop address (the data start without a loop)
    uint32_t size_20;
    uint32_t field_24;
    float pitch_28;
    adsr::Envelope envelope_2C;
    VoiceOutputParams output_70;  // used up to flag80_B8
};
// MP3 plugin block.
struct Mp3VoiceParams {
    uint32_t field_0;
    uint32_t frames_4;       // data address + header data offset
    uint32_t loopWord_8;
    uint32_t field_C;
    uint32_t loopWord_10;    // header loop word for looping voices, else 0
    uint32_t field_14, field_18, field_1C;
    uint32_t format_20;
    uint32_t outputMode_24;  // 6 with pan routing >= 11, else 2
    uint32_t field_28;
    uint32_t field_2C;
    float quality_30;        // 0..1 (from 0..99)
    float pitch_34;
    adsr::Envelope envelope_38;
    VoiceOutputParams output_7C;  // used when the voice has no separate filter host
};
extern uint32_t g_voiceDataBase;               // NOTE: 0x011D8910, base of voice data offsets
// The synth's rack units (s_rackUnits, NOTE: 0x00F8E890): the sampler units by voice type
// (0..4), then the bus/master units; index 9 is the primary mastering unit.
extern r16::BrbSource* g_rackUnits[10];
extern uint8_t g_voiceRoutingMode;             // NOTE: 0x011D8864, sets routing bits 0x30
// snd_SynthSetVoiceData: points a voice at its data (`dataOffset`/`size` in voice data
// memory, `loopAddress` absolute or 0) and fills the plugin parameter blocks for its type:
// sample counts and loop for ADPCM/PCM16, header words for MP3 (header read from the data
// when null), default envelope, filters and routing (`voiceFlags` 0x20/0x40/0x80,
// `surround` with optional `speakerCodes` for multichannel MP3), and connects the voice
// output to `outputDest` (-1: the master voice). Returns 1, or 0 on bad arguments.
int32_t SynthSetVoiceData(SynthVoiceContext* ctx, uint32_t dataOffset, uint32_t size, uint32_t type,
                          const CompressedVoiceHeader* header, uint32_t loopAddress, int8_t quality,
                          uint32_t voiceFlags, int8_t outputDest, const VoiceTapSource* taps, bool surround,
                          const uint32_t* speakerCodes);

// Voice event callback (event 1 stolen, 2 released, 3 keyed off, ...).
using VoiceEventCallback = void (*)(void* voiceSlot, hand::SoundInstance* owner, int32_t event);
// Arguments of a voice allocation request (snd_AllocateVoice).
struct VoiceRequest {
    int32_t group = 0;           // voice group 0..30
    int8_t priority = 0;
    float weight = 0.0f;         // how much a quiet request loses priority (0..1)
    float level = 0.0f;          // request volume (0..1)
    int32_t pan = 0, width = 0;
    bool surround = false;
    const uint32_t* speakerCodes = nullptr;
    uint32_t bendUp = 0, bendDown = 0;  // 1/128 semitones
    uint32_t flags = 0;          // bit 0: never stolen
    int32_t outputDest = -1;     // -2: the group's default output
    uint32_t dataOffset = 0, loopAddress = 0;
    int8_t quality = 0;
    uint32_t size = 0;
    int32_t dataType = 0;
    const CompressedVoiceHeader* header = nullptr;
    hand::SoundInstance* owner = nullptr;
    VoiceEventCallback callback = nullptr;
};
int32_t AllocateVoice(const VoiceRequest& request);
// Records the bank and grain that started a tone voice, and its three output gains.
void SetVoiceSource(int32_t voice, void* bank, const uint8_t* grain);
void SetVoiceGains(int32_t voice, float a, float b, float c);

// snd_SynthGetVoicePlaybackLength: length reported by the voice's sampler module (MP3,
// MP3 stream or ADPCM by pool type); 0 when the voice was reused or has finished.
uint32_t SynthGetVoicePlaybackLength(SynthVoiceContext* ctx);

// snd_SynthGetFreeVoiceBufferId: the voice's buffer id once its sampler no longer uses it
// (at least 3 mixer frames after submission), otherwise -1.
int32_t SynthGetFreeVoiceBufferId(SynthVoiceContext* ctx);
// snd_SynthQueueVoiceBuffer: queues the next data buffer on the voice's sampler.
int32_t SynthQueueVoiceBuffer(SynthVoiceContext* ctx, const void* buffer, uint32_t size, uint32_t mp3A, uint32_t mp3B);


// Stops a rack unit: every voice in use that is playing, or whose release has not yet
// reached 0.2, is cut (voices already stopping are left alone); then records the removal
// callback, its argument and the time the stop began, and raises the unit's stop request
// (with `waiting`: also the "stopping" bit).
// brbRackUnit::AllocVoice: takes a free voice of the rack unit at `priority` (clamped to
// 100); a full unit created stealable (tag bit 0) gives up its lowest-priority voice that is
// neither paused nor sync-starting if it ranks below. Unless `untracked`, a later steal sets
// *out back to null. 0, or -1 when no voice could be had.
// Whether the hardware voice still produces sound: playing, or releasing below the 0.2 level.
bool HwVoiceIsSounding(const HwVoice* voice);
// Whether it has played out: stopped, or keyed on but silenced before the mixer took it.
bool HwVoiceFinished(const HwVoice* voice);
// Asks the mixer to start the voice (control bit 0x40).
void HwVoiceRequestStart(HwVoice* voice);
// Whether the mixer has taken the voice's current start (play and control generations match).
bool HwVoiceStarted(const HwVoice* voice);
// Port: the mixer's side of a voice's control block (the SPU kernel's job on the console).
struct VoiceCommands {
    bool start = false, stop = false, keyOff = false, pause = false, resume = false;
    uint32_t changedModules = 0;  // bit n: parameter module n was written
};
// Takes the pending commands. When there are any, the voice's parameter block (`params`,
// `bytes` long) is copied to `copy` in the same step. False while a writer holds the block:
// everything then stays pending for the next pass.
bool TakeVoiceCommands(HwVoice* voice, VoiceCommands* commands, void* copy, const void* params, size_t bytes);
// Reports a voice as started (its play block takes the control's generation), as paused or
// running, and as finished.
void ReportVoiceStarted(HwVoice* voice);
void ReportVoicePaused(HwVoice* voice, bool paused);
void ReportVoiceFinished(HwVoice* voice);
int32_t AllocRackVoice(r16::BrbSource* unit, uint8_t priority, r16::PoolVoice** out, bool untracked);
void StopRack(void* rack, r16::BrbSource* unit, bool waiting, void (*onRemoved)(void*), void* arg, uint32_t now);

// Empties the free synth-context pools (static initialisation).
void InitVoiceContextPools();
// Frees the free-context pools' item arrays (through the external free hook) and empties them.
void FreeVoiceContextPools();
// Gives each of the five free-context pools room for `counts[type]` contexts (empty).
// false when an allocation fails.
bool CreateVoiceContextPools(const uint32_t counts[5]);
// Mutex pool slot guarding the context pools (NOTE: 0x011D890C, created by the synth init).
extern int32_t g_contextPoolMutex;

// Puts a voice slot back into its idle state and clears every pending request bit.
void ResetVoice(int32_t voice);
// Voice allocator part of the synth init configuration.
struct VoiceAllocatorConfig {
    uint8_t pad_0[0x34];
    int32_t perTypeVoices_34[5];
    uint8_t pad_48[0x60 - 0x48];
    uint32_t voiceCount_60;  // polyphony (at most 512 is used)
};
int32_t InitVoiceAllocator(const VoiceAllocatorConfig& config);

// The 0x304-byte play request a Stream grain builds for MultiStream (0x006DFC80).
struct StreamSoundRecord {  // the sound's bank record (layout of a BankItem10 at +0)
    int8_t priority_0;
    int8_t volume_1;              // 0..127 or a register / random selector
    uint8_t pad_2[2];
    int16_t pan_4;                // see r26::PanSource
    uint8_t pad_6[2];
    int8_t bendDown_8, bendUp_9;  // pitch-bend ranges, semitones
    uint16_t field_A, field_C;
    // 0x1: no stream mode 8, 0x6: volume curve (0 none, 1 0.2, 2 0.5, 3 full), 0x10: mode 4,
    // 0x20: play flag 2, 0x100: effect records follow, 0x200: mode 0x10, 0x4000: own level
    // 24, 0x8000: own levels 28/2C
    uint16_t flags_E;
    uint32_t nameOffset_10;       // file name (BankSection24ItemB)
    uint32_t streamFlags_14;      // 0x10 deferred, 0x20 ..., 0x40: 0x24-byte extra block follows
    uint32_t field_18, field_1C;
    uint32_t rootIndex_20;        // file root (g_streamRoots), default "/app_home"
    float level_24, level_28, level_2C;
};
struct StreamPlayParams {
    hand::SoundInstance* owner_0;
    const uint8_t* grain_4;
    const char* path_8;           // points at path_204
    uint32_t field_C;
    uint32_t deferred_10;         // sound stream flag 0x10
    uint32_t field_14;
    uint64_t field_18;
    uint8_t pad_20[4];
    uint32_t ownerField8_24;
    uint32_t flags_28;            // 1: start paused, 2: stream mode bit 0, 8: start parameter flag 8, 0x10, 0x20
    int8_t group_2C;
    int8_t priority_2D;
    uint8_t pad_2E[2];
    float volume_30;
    uint16_t field_34, field_36;
    // Per-channel stream parameters: flags 0x4 | 0x8 (volume and azimuth); volumes are 1.0
    // unless the sound carries a level record (type 3 or 9); azimuths from the instance's
    // +0x130 word.
    r16::ChannelParamSource channels_38;
    uint32_t field_FC;            // 0xDC
    uint32_t field_100;           // 0x3C
    uint8_t pad_104[0x10C - 0x104];
    float ownerVolume_10C;
    int32_t ownerField12C_110;
    int32_t ownerField13C_114;
    uint8_t pad_118[0x124 - 0x118];
    PositionalParams positional_124;
    uint32_t streamMode_1D8;      // ORed into Stream::mode_1ED0
    uint32_t field_1DC;           // the sound's stream flags (bits 1..3 cleared without a child stream)
    float pitch_1E0;
    int32_t pan_1E4;
    float volume_1E8;             // stream handler base volume (StartGrainStream)
    int32_t azimuth_1EC;          // stream handler userData_130 (StartGrainStream)
    uint32_t userData_1F0;        // the owner's streamUserData_21C
    const StreamSoundRecord* sound_1F4;
    const uint8_t* extra_1F8;  // words +4..+0xF and +0x10..+0x23 go to the stream
    const r16::VoiceEffectRecord* effects_1FC;
    void* const* streamChild_200;
    char path_204[0x100];
};
static_assert(sizeof(PositionalParams) == 0xB4, "positional block copied whole");
struct StreamHandlerView;
// Applies a play request to the stream behind `handler` (a stream handler's instance):
// voice pitch, pan, priority, levels and bend ranges, stream mode bits, the envelope and
// the effect records, then queues the instance's parameter refreshes.
void ApplyStreamPlayParams(hand::SoundInstance* handler, const StreamPlayParams& params,
                           const r16::SamplerEnvelope& envelope);
void ApplyStreamPlayParamsToChildren(hand::SoundInstance* handler, const StreamPlayParams& params,
                                     const r16::SamplerEnvelope& envelope);
// Rebuilds the play request of the running root stream `handle` from its stream grain (for
// instance `owner` of grain list `list`) and re-applies it: channel params, then the play
// params on the stream handler and all its sub-handlers. Ignored for unknown, non-root or
// stream-less handles.
void ReapplyStreamGrain(uint32_t handle, hand::SoundInstance* owner, const snd::GrainList* list);
// Starts the file of a Stream grain as a new stream sound (SndStreamExPlayFile) and binds
// it to the grain: voice settings from the effect records, the sound's bend ranges and
// volume curve, the owner's tree values, and the owner learns its stream root. The handle,
// or 0.
uint32_t StartGrainStreamFile(hand::SoundInstance* owner, const uint8_t* grain, const StreamPlayParams& params);
// MultiStream plugin entry for Stream grains: by the sound's stream flags (bits 1..3) the
// request starts a new stream (0), queues the file after the running child stream (2, or 6
// with up to 7 waiting) or queues a synced transition to it (8). The new handle, or 0.
uint32_t StartGrainStream(StreamPlayParams* params);
// Starts the synth voice of a stream channel on its first ready buffer; 0 or a negative
// error (see SndValloc.cpp).
int32_t PlayStreamVoice(r13::StreamHandler* handler, r13::Stream* channel, int32_t channelIndex);
extern int32_t g_streamVoicesStarted;
// snd_ProcessStreamTick: the stream handler type's poll (root stream state machine).
int32_t ProcessStreamTick(hand::SoundInstance* instance);
extern uint32_t g_maxStreamTickUsec;
extern int32_t g_streamsStoppedByTick;
extern uint8_t g_streamRebuffering;
// Unlinks a voice from the active list, updates group/type counters, releases its synth
// context (unless `keepContext`) and resets the slot.
void FreeVoice(int32_t voice, bool keepContext);
// Puts an allocated voice on the playing list: marks it in use (with its start tick),
// counts it in its group and flags it for the synth to start (paused when its group is).
void StartVoice(int32_t voice);
// Sets the voice's base pitch and sampler envelope and starts it (owner must match).
void StartVoiceWithEnvelope(int32_t voice, const r16::SamplerEnvelope* envelope, float pitch,
                            hand::SoundInstance* owner);
// Applies a sound's effect records to a voice owned by `owner` (owner's overrides apply).
void ApplyVoiceEffectsApi(int32_t voice, const r16::VoiceEffectRecord* records, hand::SoundInstance* owner);
// Synth tick: voices of `finished` (one bit per voice) that were started or playing are
// handed back: their owner loses them, their callback hears "released" and they are freed
// (except voices kept by their owner, mode 3).
void ReleaseFinishedVoices(const uint32_t* finished);
// Per-group volume levels of the pan focus: at or below "none" an instance plays centred,
// at "full" and above it keeps its whole pan (linear in between).
extern float g_panFocusFull[32];
extern float g_panFocusNone[32];
// Final pan (degrees 0..359, or a speaker code with bit 31 set) and spread (0..360) of a
// voice: its own pan plus its owner's pan offsets (unless an override or speaker code
// applies), narrowed by the owner's volume focus, mirrored for mirrored groups.
void ResolveVoicePan(int32_t voice, int32_t* pan, int32_t* width);
// Playback rate of a voice: its base pitch shifted by its owner's pitch bend (scaled by the
// voice's bend range) and pitch offsets (1/128 semitones, clamped to +-5 octaves), times
// the master and group pitch when those are enabled.
float VoicePitchRatio(int32_t voice);
extern float g_groupPitch[32];  // NOTE: 0x00F8E568, per-group pitch (also scales grain timing)

// Key-off every voice of the instance: voices still waiting to start are freed at once,
// playing ones get a key-off request.
void KeyOffInstanceVoices(hand::SoundInstance* instance);
// Silence every voice of the instance: waiting voices are freed, playing ones are cut.
void SilenceInstanceVoices(hand::SoundInstance* instance);
// Moves every voice the instance owns to playing group `group`, keeping the per-group
// playing counts in step.
void MoveInstanceVoicesToGroup(hand::SoundInstance* instance, int8_t group);

// Per-tick refresh of the voices with pending volume/pan/pitch/parameter requests.
void UpdateVoiceOutputs();
extern uint32_t g_pitchUpdateAll;  // NOTE: 0x011D86A0
extern uint32_t g_minStealAgeTicks;  // NOTE: 0x00F8E888, playing voices younger than this are never stolen
extern uint32_t g_masterPitchFlags;     // NOTE: 0x011D7D48
extern uint32_t g_groupPitchFlags[32];  // NOTE: 0x011D7CC8
extern float g_masterPitch;        // NOTE: 0x00F8E5EC

// Runs the queued per-voice requests (pause/unpause, key-on, silence, key-off) and clears
// the request bitmaps (valloc tick).
void FlushVoiceRequests();

}  // namespace snd::valloc
