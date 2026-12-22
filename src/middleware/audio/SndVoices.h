// 989snd voice allocator state (src/common/valloc.cpp): the voice table, the per-voice
// request bitmaps the synth tick consumes, and voice group pause/volume controls.
// Bitmaps hold one bit per voice, (voice count + 31) / 32 words.
#pragma once

#include <cstdint>

namespace snd::hand { struct SoundInstance; }

namespace snd::voice {

// Per-voice allocation record (0x68 bytes on PS3).
struct VoiceAlloc {
    uint8_t pad_0[8];
    int8_t priority_8;       // requested priority
    int8_t livePriority_9;   // priority lowered as the voice gets quieter
    int8_t group_A;
    int8_t pad_B;
    float velocity_C;        // 0..1
    int32_t inUse_10;
    uint8_t pad_14[0x28 - 0x14];
    hand::SoundInstance* owner_28;
    uint8_t pad_2C[4];
    float volume_30;         // 0..1
    uint8_t pad_34[0x60 - 0x34];
    void* context_60;        // the voice's synth context (valloc::SynthVoiceContext)
    uint8_t pad_64[4];
};
extern VoiceAlloc* g_voiceAllocs;      // 0x00F8E880
extern uint32_t& g_voiceCount;         // 0x011D86A4 (same variable as small2::g_voiceBitCount)
extern uint32_t g_resumeVoiceMask[8];  // 0x011D8520: voices to unpause next tick
extern uint32_t g_pauseVoiceMask[8];   // 0x011D8560: voices to pause next tick
extern uint32_t g_updateMaskA[8];      // 0x011D85A0  NOTE: parameter refresh request (volume?)
extern uint32_t g_updateMaskB[8];      // 0x011D85E0  NOTE: parameter refresh request
extern uint32_t g_pitchUpdateMask[8];  // 0x011D8620: pitch (pitchbend) refresh request
extern uint32_t g_updateMaskD[8];      // 0x011D8660  NOTE: parameter refresh request
extern uint32_t g_groupVolumeDirty;  // 0x011D86D0: groups whose output volume must be re-sent
extern uint32_t g_groupFlags[32];      // 0x011D7DE0: bit 1 = group paused

int VoiceMaskWords();

// Debug filters on the instance pause/solo flags (NOTE: 0x011D7DDC / 0x011D7DD8): silence
// voices whose sound chain carries flag 0x100000, or every voice whose chain lacks 0x80000.
extern uint32_t g_silenceFlaggedSounds;
extern uint32_t g_onlyFlaggedSounds;
// Effective output volume of voice `voice`: its volume times its group's volume (with
// group mute/solo), duck level and fade, the master volume and fade, and its sound's
// volume factors. Also lowers the voice's live priority as it gets quieter than 0.9.
float VoiceEffectiveVolume(int32_t voice);

// snd synth tick: releases voices whose context finished, then runs one engine step
// (instances, LFOs, duckers, fades) per tick period of accumulated time (`ticks` in the
// tick base's unit; period = tick base / (master pitch * 240)), and flushes the voice
// requests. When the synth lock is busy the ticks are kept for the next call. Returns 0.
int32_t SynthTick(uint32_t ticks);
extern uint32_t g_pendingSynthTicks;  // NOTE: 0x011D7D4C
extern uint32_t g_synthTickCount;     // NOTE: 0x011D7D50
// Optional per-step hook (NOTE: 0x00F8E5E8): tick base and step length.
extern void (*g_synthTickHook)(uint32_t tickBase, int32_t step);

// OR the instance's voices into a request bitmap.
void QueueUpdateA(hand::SoundInstance* instance);
void QueueUpdateB(hand::SoundInstance* instance);
void QueuePitchUpdate(hand::SoundInstance* instance);
void QueueUpdateD(hand::SoundInstance* instance);
void QueueUpdateAAll();

// Moves the master fade and every group fade one step towards its target and marks the
// changed groups (all of them for the master) dirty.
void UpdateVolumeFades();
// Pending fade request while fades run and none is suspended, otherwise null.
void* GetPendingFadeRequest();
// Releases the voice table through the external free function.
void FreeVoiceTable();

void SetGroupParam(int32_t group, int32_t value);
// Current volume (0..1) of group 0..30 and its parameter (default output of its voices).
float GroupVolume(int32_t group);
int32_t GroupParam(int32_t group);
// Group volume 0..1 for groups 0..30, or the master volume for group 32.
void SetGroupVolume(int32_t group, float volume);
void PauseGroups(uint32_t groupMask);
void UnpauseGroups(uint32_t groupMask);

// Group mixer (GMXF mix snapshots).
void GmxApplySnapshots(float fadeTime);
int32_t InitGroupMixer(const void* file, uint32_t maxActive, uint32_t flags);
void ShutdownGroupMixer();
// Group mixer fade resolution (NOTE: 0x00F8DEF4; 240 / divisor = fade steps per second).
void SetGmxTickDivisor(uint32_t divisor);
void ApplyDefaultSnapshotToGroups();

}  // namespace snd::voice
