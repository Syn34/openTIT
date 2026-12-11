// 989snd voice allocator state and request queues (src/common/valloc.cpp).
#include "middleware/audio/SndVoices.h"

#include <algorithm>

#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndSmall2.h"

namespace snd::voice {

VoiceAlloc* g_voiceAllocs = nullptr;
uint32_t& g_voiceCount = small2::g_voiceBitCount;
uint32_t g_resumeVoiceMask[8] = {};
uint32_t g_pauseVoiceMask[8] = {};
uint32_t g_updateMaskA[8] = {};
uint32_t g_updateMaskB[8] = {};
uint32_t g_pitchUpdateMask[8] = {};
uint32_t g_updateMaskD[8] = {};
uint32_t g_groupFlags[32] = {};

namespace {

int32_t g_groupParams[32] = {};      // 0x00F8E678
float g_masterVolume = 1.0f;         // 0x00F8E5F4
float g_groupVolumes[31] = {};       // 0x00F8E5F8
uint32_t g_groupVolumeDirty = 0;     // 0x011D86D0
// Volume fades stepped by UpdateVolumeFades.
bool g_fadesEnabled = false;         // NOTE: 0x00F8DE60 (non-zero once the synth runs)
float g_masterFadeCurrent = 0.0f;    // 0x011D7128 (BSS; set up by the synth init)
float g_masterFadeTarget = 1.0f;     // 0x00F8DEEC
float g_masterFadeStep = 0.0f;       // 0x00F8DE68
float g_groupFadeCurrent[32] = {};   // 0x011D712C
float g_groupFadeTarget[32] = {};    // 0x011D70A8
float g_groupFadeStep[32] = {};      // 0x00F8DE6C


void InvalidParameter(int line) { ErrorPrintf("%s(%d) : Invalid parameter.\n", "src/common/valloc.cpp", line); }

void QueueInstance(uint32_t* mask, hand::SoundInstance* instance) {
    if (!instance) {
        InvalidParameter(0x5D3);
        return;
    }
    r8::ApiSynthLock();
    for (int i = 0; i < VoiceMaskWords(); ++i) mask[i] |= instance->voiceBits_14[i];
    r8::ApiSynthUnlock();
}

}  // namespace

int VoiceMaskWords() { return static_cast<int>(g_voiceCount + 31) / 32; }

namespace {
// One fade step; returns true when the value moved.
bool StepFade(float& current, float target, float step) {
    if (current == target) return false;
    if (current < target) current = std::min(current + step, target);
    else current = std::max(current - step, target);
    return true;
}
}  // namespace

// Pending fade request: returned only while fades run, no fade is suspended (bit 0 of
// the suspend word) and the request's target is either unset or has a positive count.
// NOTE: role of the three globals inferred from this check.
struct FadeTarget {
    uint8_t pad_0[0x1C];
    int32_t count_1C;
};
void* g_pendingFadeRequest = nullptr;    // 0x00F8DE50
FadeTarget* g_pendingFadeTarget = nullptr;  // 0x00F8DE48
uint32_t g_fadeSuspendFlags = 0;          // 0x00F8DE64

// @func 0x006E26A8 GetPendingFadeRequest
void* GetPendingFadeRequest() {
    if (!g_fadesEnabled || (g_fadeSuspendFlags & 1) || !g_pendingFadeRequest) return nullptr;
    if (g_pendingFadeTarget && g_pendingFadeTarget->count_1C <= 0) return nullptr;
    return g_pendingFadeRequest;
}

// @func 0x006E2710 UpdateVolumeFades
void UpdateVolumeFades() {
    if (!g_fadesEnabled) return;
    if (StepFade(g_masterFadeCurrent, g_masterFadeTarget, g_masterFadeStep)) g_groupVolumeDirty = ~0u;
    for (int i = 0; i < 32; ++i)
        if (StepFade(g_groupFadeCurrent[i], g_groupFadeTarget[i], g_groupFadeStep[i])) g_groupVolumeDirty |= 1u << i;
}

// @func 0x006EA474 QueueUpdateA
void QueueUpdateA(hand::SoundInstance* instance) { QueueInstance(g_updateMaskA, instance); }
// @func 0x006EA5B4 QueueUpdateB
void QueueUpdateB(hand::SoundInstance* instance) { QueueInstance(g_updateMaskB, instance); }
// @func 0x006EA69C QueuePitchUpdate
void QueuePitchUpdate(hand::SoundInstance* instance) { QueueInstance(g_pitchUpdateMask, instance); }
// @func 0x006EA784 QueueUpdateD
void QueueUpdateD(hand::SoundInstance* instance) { QueueInstance(g_updateMaskD, instance); }

// @func 0x006EA55C QueueUpdateAAll
void QueueUpdateAAll() {
    for (int i = 0; i < VoiceMaskWords(); ++i) g_updateMaskA[i] = ~0u;
}

uint32_t g_voiceTableState = 0;  // 0x011D7D54  NOTE: cleared with the table

// @func 0x006E8A00 FreeVoiceTable
void FreeVoiceTable() {
    if (g_voiceAllocs) {
        g_externalFree(g_voiceAllocs);
        g_voiceAllocs = nullptr;
    }
    g_voiceTableState = 0;
}

// @func 0x006EA86C SetGroupParam
// NOTE: per-group word whose consumer is not ported yet.
void SetGroupParam(int32_t group, int32_t value) {
    r8::ApiSynthLock();
    g_groupParams[group] = value;
    r8::ApiSynthUnlock();
}

// @func 0x006EA8D0 SetGroupVolume
void SetGroupVolume(int32_t group, float volume) {
    if (group < 0 || group > 32 || volume < 0.0f || volume > 1.0f) {
        InvalidParameter(0x639);
        return;
    }
    r8::ApiSynthLock();
    if (group == 32) {
        g_masterVolume = volume;
        g_groupVolumeDirty = ~0u;
    } else if (group < 31) {
        g_groupVolumes[group] = volume;
        g_groupVolumeDirty |= 1u << group;
    }
    r8::ApiSynthUnlock();
}

// @func 0x006EA9E0 PauseGroups
void PauseGroups(uint32_t groupMask) {
    if (!groupMask) {
        InvalidParameter(0x6AE);
        return;
    }
    r8::ApiSynthLock();
    for (int g = 0; g < 32; ++g)
        if (groupMask & (1u << g)) g_groupFlags[g] |= 2;
    r8::ApiSynthUnlock();
}

// @func 0x006EAAA0 UnpauseGroups
void UnpauseGroups(uint32_t groupMask) {
    if (!groupMask) {
        InvalidParameter(0x6C8);
        return;
    }
    r8::ApiSynthLock();
    for (int g = 0; g < 32; ++g)
        if (groupMask & (1u << g)) g_groupFlags[g] &= ~2u;
    r8::ApiSynthUnlock();
}

}  // namespace snd::voice
