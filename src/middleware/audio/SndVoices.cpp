// 989snd voice allocator state and request queues (src/common/valloc.cpp).
#include "middleware/audio/SndVoices.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

#include "middleware/audio/SndDucker.h"
#include "middleware/audio/SndBank.h"
#include "middleware/audio/SndLfo.h"
#include "middleware/audio/SndRound26.h"
#include "middleware/audio/SndSynth.h"
#include "middleware/audio/SndValloc.h"
#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndRound16.h"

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
uint32_t g_groupVolumeDirty = 0;     // 0x011D86D0

namespace {

int32_t g_groupParams[32] = {};      // 0x00F8E678
float g_masterVolume = 1.0f;         // 0x00F8E5F4
float g_groupVolumes[31] = {};       // 0x00F8E5F8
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

// ---- group mixer (snd_gmx*): mix snapshots that set group volumes ----------------------
// A snapshot definition gives the master level and, per group, a level in dB and an
// optional group parameter. Active snapshots are weighted; "set" entries win over later
// snapshots, "add" entries accumulate. Levels fade to their new values over a time.
namespace {

struct GmxGroupEntry {
    uint8_t mode_0;   // 0 unused, 1 set, 2 add
    int8_t param_1;   // group parameter (-1 none)
    int16_t pad_2;
    float levelDb_4;
};
struct GmxSnapshotDef {  // 0x110 bytes
    float masterDb_0;
    int32_t masterMode_4;  // as GmxGroupEntry::mode_0
    uint32_t field_8, field_C;
    GmxGroupEntry groups_10[32];
};
struct GmxActiveSnapshot {  // 16-byte slot of the active list
    uint32_t field_0;
    float weight_4;
    const GmxSnapshotDef* def_8;
    GmxActiveSnapshot* next_C;
};
struct GmxFileHeader {  // "GMXF" file
    char magic_0[4];
    uint32_t field_4;
    float defaultDb_8;
    uint32_t field_C;
    uint32_t section10_10;   // offset (from +0x10) of the first section
    uint32_t field_14;
    uint32_t snapshots_18;   // offset (from +0x18) of the snapshot definitions
};
constexpr int kBuiltinSnapshots = 64;
constexpr uint32_t kGmxBuiltin = 1;  // init flag: no file, a blank built-in table

GmxActiveSnapshot* g_gmxActive = nullptr;     // 0x00F8DE54
GmxActiveSnapshot* g_gmxSlots = nullptr;      // 0x00F8DE58
int32_t g_gmxActiveCount = 0;                 // 0x00F8DE5C
uint32_t g_gmxSlotCount = 0;                  // 0x011D71AC
const void* g_gmxSection = nullptr;           // 0x00F8DE4C
float g_gmxDefaultDb = 0.0f;                  // 0x00F8DEF0
uint32_t g_gmxTickDivisor = 4;                // 0x00F8DEF4: 240 / this = fade steps per second
// Notified (-1, user, 2) when every snapshot is deactivated.
void (*g_gmxNotify)(int32_t, void*, int32_t) = nullptr;  // 0x00F8DEF8
void* g_gmxNotifyUser = nullptr;                          // 0x00F8DEFC

float DbToGain(float db) {
    float gain = r16::PowF(10.0f, db / 20.0f);
    if (static_cast<int32_t>(gain) < 0) gain = 0.0f;
    return std::min(gain, 1.0f);
}

void ClearActiveSnapshots() {
    g_gmxActive = nullptr;
    std::fill(g_gmxSlots, g_gmxSlots + g_gmxSlotCount, GmxActiveSnapshot{});
    g_gmxActiveCount = 0;
    if (g_gmxNotify) g_gmxNotify(-1, g_gmxNotifyUser, 2);
}

}  // namespace

void SetGmxTickDivisor(uint32_t divisor) { g_gmxTickDivisor = divisor; }

// @func 0x006E1AD8 GmxApplySnapshots
// Recomputes the group levels from the active snapshots and starts fades to them that take
// `fadeTime` seconds.
void GmxApplySnapshots(float fadeTime) {
    if (!g_fadesEnabled) return;
    fadeTime = std::max(fadeTime, 0.0f);
    r8::ApiSynthLock();
    float levelDb[32];
    int8_t param[32];
    bool levelSet[32] = {}, paramSet[32] = {};
    for (int g = 0; g < 32; ++g) {
        levelDb[g] = g_gmxDefaultDb;
        param[g] = static_cast<int8_t>(g_groupParams[g]);
    }
    float masterDb = 0.0f;
    bool masterSet = false;
    for (const GmxActiveSnapshot* s = g_gmxActive; s; s = s->next_C) {
        const GmxSnapshotDef* def = s->def_8;
        if (!masterSet && def->masterMode_4 == 1) {
            masterDb = def->masterDb_0 * s->weight_4;
            masterSet = true;
        } else if (!masterSet && def->masterMode_4 != 0) {
            masterDb += def->masterDb_0 * s->weight_4;
        }
        for (int g = 0; g < 32; ++g) {
            if (levelSet[g]) continue;
            const GmxGroupEntry& e = def->groups_10[g];
            if (e.mode_0 == 0) continue;
            if (e.mode_0 == 1) {
                levelDb[g] = g_gmxDefaultDb + e.levelDb_4 * s->weight_4;
                levelSet[g] = true;
            } else {
                levelDb[g] += e.levelDb_4 * s->weight_4;
            }
            if (!paramSet[g]) {
                param[g] = e.param_1;
                paramSet[g] = true;
            }
        }
    }
    if (fadeTime <= 0.0f) fadeTime = 0.001f;
    const float steps = fadeTime * static_cast<float>(240 / g_gmxTickDivisor);
    g_masterFadeTarget = DbToGain(masterDb);
    g_masterFadeStep = std::fabs(g_masterFadeTarget - g_masterFadeCurrent) / steps;
    for (int g = 0; g < 32; ++g) {
        g_groupFadeTarget[g] = DbToGain(levelDb[g]);
        g_groupFadeStep[g] = std::fabs(g_groupFadeTarget[g] - g_groupFadeCurrent[g]) / steps;
        if (param[g] < static_cast<int8_t>(r16::g_outputBusCount) && g < 31) SetGroupParam(g, param[g]);
    }
    r8::ApiSynthUnlock();
}

// @func 0x006E1F88 snd_InitGroupMixer
// Sets up `maxActive` snapshot slots and loads the GMXF data (snd_gmxLoadFileFromMem), or
// with the built-in flag a blank table of 64 snapshots. 1 on success.
int32_t InitGroupMixer(const void* file, uint32_t maxActive, uint32_t flags) {
    g_fadeSuspendFlags = flags;
    g_masterFadeCurrent = g_masterFadeTarget = 1.0f;
    std::fill(std::begin(g_groupFadeCurrent), std::end(g_groupFadeCurrent), 1.0f);
    std::fill(std::begin(g_groupFadeTarget), std::end(g_groupFadeTarget), 1.0f);
    if (maxActive == 0 || g_gmxTickDivisor == 0) return 0;
    const bool builtin = flags & kGmxBuiltin;
    if (!builtin && !file) return 0;
    const uint32_t bytes = maxActive * sizeof(GmxActiveSnapshot);
    g_gmxSlots = static_cast<GmxActiveSnapshot*>(g_externalAlloc(bytes));
    if (!g_gmxSlots) {
        ErrorPrintf("snd_InitGroupMixer(): Unable to allocate %d bytes for %d max active snapshots!\n", bytes,
                    maxActive);
        return 0;
    }
    g_gmxSlotCount = maxActive;
    std::fill(g_gmxSlots, g_gmxSlots + maxActive, GmxActiveSnapshot{});
    g_masterFadeStep = 0.0f;
    std::fill(std::begin(g_groupFadeStep), std::end(g_groupFadeStep), 0.0f);
    g_fadesEnabled = true;

    if (!builtin) {
        r8::ApiSynthLock();
        ClearActiveSnapshots();
        GmxApplySnapshots(0.0f);
        r8::ApiSynthUnlock();
        const auto* header = static_cast<const GmxFileHeader*>(file);
        const auto* bytesIn = static_cast<const uint8_t*>(file);
        if (std::memcmp(header->magic_0, "GMXF", 4) != 0) {
            ErrorPrintf("snd_gmxLoadFileFromMem(): Invalid GMX file. Fourcc = '%02X''%02X''%02X''%02X'\n",
                        int8_t(bytesIn[0]), int8_t(bytesIn[1]), int8_t(bytesIn[2]), int8_t(bytesIn[3]));
            return 0;
        }
        r8::ApiSynthLock();
        g_pendingFadeTarget = reinterpret_cast<FadeTarget*>(const_cast<void*>(file));
        g_gmxSection = bytesIn + 0x10 + header->section10_10;
        g_pendingFadeRequest = const_cast<uint8_t*>(bytesIn + 0x18 + header->snapshots_18);
        g_gmxDefaultDb = header->defaultDb_8;
        GmxApplySnapshots(0.0f);
        r8::ApiSynthUnlock();
        return 1;
    }

    r8::ApiSynthLock();
    ClearActiveSnapshots();
    GmxApplySnapshots(0.0f);
    r8::ApiSynthUnlock();
    r8::ApiSynthLock();
    g_pendingFadeTarget = nullptr;
    g_gmxSection = nullptr;
    auto* table = static_cast<GmxSnapshotDef*>(g_externalAlloc(kBuiltinSnapshots * sizeof(GmxSnapshotDef)));
    g_pendingFadeRequest = table;
    if (!table) {
        r8::ApiSynthUnlock();
        return 0;
    }
    for (int i = 0; i < kBuiltinSnapshots; ++i) {
        table[i] = GmxSnapshotDef{};
        for (GmxGroupEntry& e : table[i].groups_10) e = {0, -1, -1, 0.0f};
    }
    g_gmxDefaultDb = 0.0f;
    GmxApplySnapshots(0.0f);
    r8::ApiSynthUnlock();
    return 1;
}

// @func 0x006E24F8 snd_ShutdownGroupMixer
void ShutdownGroupMixer() {
    if (g_fadesEnabled) {
        r8::ApiSynthLock();  // snd_gmxDeactivateAllSnapshots
        ClearActiveSnapshots();
        GmxApplySnapshots(0.0f);
        r8::ApiSynthUnlock();
    } else {
        ErrorPrintf("snd_gmxDeactivateAllSnapshots(): Group mixer is not initialized!\n");
    }
    if (g_gmxSlots) g_externalFree(g_gmxSlots);
    g_gmxSlots = nullptr;
    g_gmxActive = nullptr;
    g_pendingFadeTarget = nullptr;
    g_gmxSection = nullptr;
    // NOTE: the original clears the snapshot table pointer before its built-in branch
    // checks it, so a built-in table is never freed (and the message below is logged).
    g_pendingFadeRequest = nullptr;
    g_fadesEnabled = false;
    if (g_fadeSuspendFlags & kGmxBuiltin)
        ErrorPrintf("snd_gmxDeactivateAllSnapshots(): Group mixer is not initialized!\n");
    g_fadeSuspendFlags = 0;
}

// Takes the group volumes, group parameters and master volume from the first snapshot
// definition of the group mixer, when there is one (part of the voice allocator init).
void ApplyDefaultSnapshotToGroups() {
    const auto* def = static_cast<const GmxSnapshotDef*>(GetPendingFadeRequest());
    if (!def) return;
    for (int g = 0; g < 32; ++g) {
        // NOTE: the original fills all 32 entries; the table has room for 31 groups + master.
        if (g < 31) g_groupVolumes[g] = r16::PowF(10.0f, def->groups_10[g].levelDb_4 / 20.0f);
        g_groupParams[g] = def->groups_10[g].param_1;
    }
    g_masterVolume = r16::PowF(10.0f, def->masterDb_0 / 20.0f);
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

float GroupVolume(int32_t group) { return g_groupVolumes[group]; }
int32_t GroupParam(int32_t group) { return g_groupParams[group]; }

uint32_t g_silenceFlaggedSounds = 0;
uint32_t g_onlyFlaggedSounds = 0;

// @func 0x006EAF50 VoiceEffectiveVolume
float VoiceEffectiveVolume(int32_t voice) {
    constexpr uint32_t kSilencedFlag = 0x100000, kAudibleFlag = 0x80000;
    constexpr uint32_t kGroupSolo = 0x10, kGroupMute = 0x20;
    if (voice < 0 || voice >= static_cast<int32_t>(g_voiceCount)) {
        InvalidParameter(0x891);
        return 0.0f;
    }
    VoiceAlloc& slot = g_voiceAllocs[voice];
    auto chainHas = [](const hand::SoundInstance* s, uint32_t flag) {
        for (; s; s = s->parent_228)
            if (s->flags_4 & flag) return true;
        return false;
    };
    if (g_silenceFlaggedSounds && chainHas(slot.owner_28, kSilencedFlag)) return 0.0f;
    if (g_onlyFlaggedSounds && !chainHas(slot.owner_28, kAudibleFlag)) return 0.0f;

    hand::SoundInstance* owner = slot.owner_28;
    if (owner) {
        int32_t priority = slot.priority_8;
        float volume = slot.volume_30;
        const float velocity = slot.velocity_C;
        if (priority < 0 || volume < 0.0f || volume > 1.0f || velocity < 0.0f || velocity > 1.0f) {
            InvalidParameter(0x807);
            priority = 0;
        } else if (priority < 0x7E && velocity != 0.0f) {
            constexpr float kFullLevel = 0.9f;
            const float level = volume * g_groupVolumes[owner->group_10] *
                                (owner->baseVolume_11C * owner->volume_120 * owner->field_128);
            if (level < kFullLevel)
                priority -= static_cast<int32_t>(static_cast<float>(priority) * ((kFullLevel - level / kFullLevel) * velocity));
        }
        slot.livePriority_9 = static_cast<int8_t>(priority);
    }

    const int32_t group = slot.group_A;
    bool anySolo = false;
    for (uint32_t flags : g_groupFlags)
        if (flags & kGroupSolo) anySolo = true;
    float gain = g_groupVolumes[group];
    if ((g_groupFlags[group] & kGroupMute) || anySolo) gain = 0.0f;
    if ((g_groupFlags[group] & kGroupSolo) && !(g_groupFlags[group] & kGroupMute)) gain = g_groupVolumes[group];

    float result = slot.volume_30 * gain * duck::g_groupDuckLevels[group] * g_groupFadeCurrent[group] * g_masterVolume *
                   g_masterFadeCurrent;
    if (owner) result *= owner->baseVolume_11C * owner->volume_120 * owner->lfoVolume_124 * owner->field_128;
    return result;
}

uint32_t g_pendingSynthTicks = 0;
uint32_t g_synthTickCount = 0;
void (*g_synthTickHook)(uint32_t tickBase, int32_t step) = nullptr;

// @func 0x006E7B00 SynthTick
int32_t SynthTick(uint32_t ticks) {
    g_pendingSynthTicks += ticks;
    if (!r8::ApiSynthTryLock()) return 0;

    uint32_t finished[8] = {};
    for (uint32_t v = 0; v < g_voiceCount; ++v) {
        void* ctx = g_voiceAllocs[v].context_60;
        if (ctx && synth::IsVoiceContextFinished(static_cast<r8::VoiceContext*>(ctx))) finished[v / 32] |= 1u << (v % 32);
    }
    valloc::ReleaseFinishedVoices(finished);
    r26::StopFinishedInstances();

    auto step = [] { return static_cast<float>(r26::g_tickBase) / (valloc::g_masterPitch * 240.0f); };
    while (static_cast<float>(g_pendingSynthTicks) > step()) {
        ++g_synthTickCount;
        if (g_synthTickHook) g_synthTickHook(r26::g_tickBase, static_cast<int32_t>(step()));
        r26::TickInstances(g_pendingSynthTicks);
        if (lfo::g_lfoTickScale && g_synthTickCount % static_cast<uint32_t>(lfo::g_lfoTickScale) == 0) lfo::UpdateLfos();
        if (duck::g_duckerTickDivisor && g_synthTickCount % duck::g_duckerTickDivisor == 0) duck::UpdateDuckers();
        if (g_gmxTickDivisor && g_synthTickCount % g_gmxTickDivisor == 0) UpdateVolumeFades();
        g_pendingSynthTicks -= static_cast<uint32_t>(static_cast<int64_t>(step()));
    }
    valloc::UpdateVoiceOutputs();
    valloc::FlushVoiceRequests();
    FreeUnloadedBanks();
    r8::ApiSynthUnlock();
    return 0;
}

}  // namespace snd::voice
