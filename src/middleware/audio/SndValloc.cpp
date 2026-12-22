// 989snd voice release paths (src/common/valloc.cpp, snd_synth_interface.cpp).
#include "middleware/audio/SndValloc.h"

#include <cstdio>

#include <atomic>
#include <initializer_list>

#include "middleware/audio/SndHandles.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndModules.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndVoices.h"
#include "middleware/audio/SndVoiceMemory.h"
#include "middleware/audio/SndGlobals.h"
#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndRound26.h"
#include "middleware/audio/SndDucker.h"
#include "middleware/audio/SndGrains.h"
#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndStreamInst.h"
#include "middleware/audio/SndSynth.h"
#include "middleware/audio/SndSmall3.h"
#include "middleware/audio/SndSmall.h"
#include "middleware/audio/SndTrivial.h"
#include "middleware/audio/SndMisc.h"
#include "middleware/audio/SndThreads.h"
#include "middleware/audio/SndStreamEx.h"
#include <cstring>

#include <algorithm>

namespace snd::voice { extern uint32_t g_voiceTableState; }

namespace snd::valloc {

struct HwVoiceControl {
    std::atomic<uint64_t> state_0;
    uint8_t pad_8[4];
    float level_C;  // release level/rate; finished once >= 0.2 after a key-off
    int32_t generation_10;
};
struct HwVoicePlay {
    std::atomic<uint32_t> flags_0;  // bit 0: playing
    uint8_t pad_4[0x20];
    int32_t generation_24;          // equals the control's generation while the voice is ours
};

namespace {

using hand::SoundInstance;

// Allocation callback reasons.
constexpr int32_t kVoiceReleased = 2;
constexpr int32_t kVoiceKeyedOff = 3;

// Full voice slot (0x68 bytes on PS3).
struct VoiceSlot;
using VoiceCallback = VoiceEventCallback;
struct VoiceSlot {
    VoiceSlot* next_0;       // active-voice list link
    int32_t index_4;         // own index in the table
    int8_t field_8;          // NOTE: priority (set from the play request)
    int8_t field_9;
    int8_t group_A;          // playing group, -1/out of range = none
    int8_t dataType_B;       // 0..4
    float volume_C;
    int32_t inUse_10;
    uint32_t startTick_14;   // tick the voice was started
    int32_t field_18;
    int32_t field_1C;
    uint32_t bendUpRange_20;    // pitch bend range up / down (1/128 semitones)
    uint32_t bendDownRange_24;
    SoundInstance* owner_28;
    VoiceCallback callback_2C;
    float pitchBase_30;      // NOTE: set from the play request (+0x1E0)
    float mixVolume_34;      // last effective volume sent to the mixer
    int32_t pan_38;          // degrees, or a speaker code (bit 31 set)
    int32_t panFlags_3C;     // resolved pan sent to the mixer (ResolveVoicePan)
    int32_t width_40;        // pan spread (degrees)
    int32_t panParam_44;
    float pitch_48;          // base pitch ratio
    float pitchRatio_4C;     // last pitch sent to the sampler
    float gain_50[3];        // reset to 1.0
    void* bank_5C;           // bank of the tone that started the voice
    SynthVoiceContext* context_60;
    const uint8_t* grain_64; // the tone grain
};
static_assert(sizeof(void*) != 4 || sizeof(VoiceSlot) == 0x68, "PS3 layout");

VoiceSlot* Slots() { return reinterpret_cast<VoiceSlot*>(voice::g_voiceAllocs); }

VoiceSlot* g_activeVoices = nullptr;       // 0x00F8E884
int32_t g_freeVoicesByType[5] = {};        // 0x011D86BC
int32_t g_playingPerGroup[32] = {};        // 0x011D86D4

// Request bitmaps consumed by the synth tick (one bit per voice).
uint32_t g_playingMask[8] = {};            // 0x011D83E0
uint32_t g_startedMask[8] = {};            // 0x011D8420  NOTE: started but not yet confirmed
uint32_t g_waitingMask[8] = {};            // 0x011D8460: allocated, waiting to start
uint32_t g_keyOffMask[8] = {};             // 0x011D84A0
uint32_t g_silenceMask[8] = {};            // 0x011D84E0  NOTE: also set when a slot is reset

// Free synth contexts, one fixed-capacity stack per pool.
struct ContextPool {
    SynthVoiceContext** items;
    int32_t count;
    int32_t capacity;
};
ContextPool g_contextPools[8] = {};        // 0x011D8914

constexpr const char* kFile = "src/common/valloc.cpp";
void Report(const char* fmt, int line) { ErrorPrintf(fmt, kFile, line); }

bool ValidVoice(int32_t v) { return v >= 0 && v < static_cast<int32_t>(voice::g_voiceCount); }

// Visits each voice in the instance's bitmap. Reports (but still visits) voices whose slot
// does not agree that the instance owns them.
template <typename Fn>
void ForEachInstanceVoice(SoundInstance* instance, int line, Fn fn) {
    const int words = voice::VoiceMaskWords();
    for (int w = 0; w < words; ++w) {
        for (int v = w * 32; v < w * 32 + 32 && ValidVoice(v); ++v) {
            const uint32_t bit = 1u << (v & 31);
            if (!(instance->voiceBits_14[w] & bit)) continue;
            VoiceSlot& slot = Slots()[v];
            if (!slot.inUse_10 || slot.owner_28 != instance || !slot.callback_2C) {
                Report("%s(%d) : Bad voice channel.\n", line);
                Report("%s(%d) : Invalid parameter.\n", line + 1);
            }
            if (slot.owner_28 == instance) fn(v, w, bit, slot);
        }
    }
}

// A voice that never got to start is dropped immediately.
void DropWaitingVoice(SoundInstance* instance, int v, int w, uint32_t bit, VoiceSlot& slot) {
    g_waitingMask[w] &= ~bit;
    instance->voiceBits_14[w] &= ~bit;
    if (slot.callback_2C) slot.callback_2C(&slot, slot.owner_28, kVoiceReleased);
    FreeVoice(v, false);
}

}  // namespace

// @func 0x006F5D54 InitVoiceContextPools
// TU static initializer: empties the free-context pools. NOTE: the original also finishes
// constructing the interface object at 0x011D885C (vtable 0x00B6B754); see SndThreads.cpp.
void InitVoiceContextPools() {
    for (int i = 0; i < 5; ++i) g_contextPools[i] = ContextPool{};
}

int32_t g_contextPoolMutex = -1;

bool CreateVoiceContextPools(const uint32_t counts[5]) {
    for (int i = 0; i < 5; ++i) {
        if (counts[i] == 0) continue;
        ContextPool& pool = g_contextPools[i];
        pool.capacity = static_cast<int32_t>(counts[i]);
        pool.count = 0;
        pool.items = static_cast<SynthVoiceContext**>(g_externalAlloc(counts[i] * sizeof(SynthVoiceContext*)));
        if (!pool.items) return false;
    }
    return true;
}

void FreeVoiceContextPools() {
    for (int i = 0; i < 5; ++i) {
        ContextPool& pool = g_contextPools[i];
        if (pool.items) g_externalFree(pool.items);
        // NOTE: the original leaves the freed pointer in place.
        pool = ContextPool{};
    }
}

// @func 0x007106BC HwVoiceRequestStop
void HwVoiceRequestStop(HwVoice* voice, bool immediate) {
    constexpr uint64_t kKeyOff = 0x4;
    constexpr uint64_t kStop = 0x20;
    constexpr uint64_t kKeepOnStop = 0xFC0000C0u;
    HwVoiceControl* control = voice->control_10;
    control->level_C = 1.0e6f;
    uint64_t old = control->state_0.load();
    uint64_t next;
    do {
        if (immediate) {
            next = old & kKeepOnStop;
            if (old & kStop) next |= old & 0xFFFFFFFF00000000ull;  // already stopping: keep its upper state
            next |= kStop;
        } else {
            next = old | kKeyOff;
        }
    } while (!control->state_0.compare_exchange_weak(old, next));
}

bool HwVoiceIsSounding(const HwVoice* voice) {
    return (voice->play_14->flags_0.load(std::memory_order_acquire) & 1) || voice->control_10->level_C < 0.2f;
}

namespace {
constexpr uint64_t kCtrlStartRequest = 0x40;
}  // namespace

void HwVoiceRequestStart(HwVoice* voice) { voice->control_10->state_0.fetch_or(kCtrlStartRequest); }

bool HwVoiceStarted(const HwVoice* voice) { return voice->play_14->generation_24 == voice->control_10->generation_10; }

bool TakeVoiceCommands(HwVoice* voice, VoiceCommands* commands, void* copy, const void* params, size_t bytes) {
    constexpr uint64_t kBusy = 0xFC000000u, kAllBusy = 0x80000000u;
    constexpr uint64_t kStart = 0x1, kStartSynced = 0x2, kKeyOff = 0x4, kPause = 0x8, kResume = 0x10, kStop = 0x20;
    std::atomic<uint64_t>& state = voice->control_10->state_0;
    *commands = {};
    uint64_t cur = state.load();
    do {
        if (cur == 0) return true;
        if (cur & kBusy) return false;
    } while (!state.compare_exchange_weak(cur, kAllBusy));
    std::memcpy(copy, params, bytes);
    state.fetch_and(~kBusy);
    // NOTE: synced starts (two voices keyed on in the same block) begin at once: every voice
    // is looked at once per block anyway.
    commands->start = (cur & (kStart | kStartSynced | kCtrlStartRequest)) != 0;
    commands->stop = (cur & kStop) != 0;
    commands->keyOff = (cur & kKeyOff) != 0;
    commands->pause = (cur & kPause) != 0;
    commands->resume = (cur & kResume) != 0;
    commands->changedModules = static_cast<uint32_t>(cur >> 32);
    return true;
}

void ReportVoiceStarted(HwVoice* voice) {
    voice->play_14->generation_24 = voice->control_10->generation_10;
    voice->play_14->flags_0.store(1, std::memory_order_release);
}

void ReportVoicePaused(HwVoice* voice, bool paused) {
    if (paused) voice->play_14->flags_0.fetch_or(4, std::memory_order_release);
    else voice->play_14->flags_0.fetch_and(~4u, std::memory_order_release);
}

void ReportVoiceFinished(HwVoice* voice) {
    // Past the 0.2 level the library treats the voice as silent; it frees the voice itself.
    if (voice->play_14->generation_24 == voice->control_10->generation_10) voice->control_10->level_C = 1.0e6f;
    voice->play_14->flags_0.store(0, std::memory_order_release);
}

// @func 0x0070DFA4 StopRack
void StopRack(void*, r16::BrbSource* unit, bool waiting, void (*onRemoved)(void*), void* arg, uint32_t now) {
    for (uint32_t i = 0; i < unit->count_98; ++i) {
        if (!(unit->inUse_A4[i / 32] & (1u << (i % 32)))) continue;
        // NOTE: a pool voice slot starts with the hardware voice (control / play blocks).
        HwVoice* v = reinterpret_cast<HwVoice*>(&unit->voices_90[i]);
        const bool playing = v->play_14->flags_0.load(std::memory_order_acquire) & 1;
        const float level = v->control_10->level_C;
        if ((playing || level < 0.2f) && level != 1.0e6f) HwVoiceRequestStop(v, true);
    }
    unit->onRemoved_44 = onRemoved;
    unit->onRemovedArg_48 = arg;
    unit->timeout_4C.start_4C = static_cast<int32_t>(now);
    unit->state_80.fetch_or(waiting ? 6u : 2u);
}

namespace {
// Voice state bits the allocator looks at.
constexpr uint32_t kPlayPlaying = 0x1, kPlayPaused = 0x4;          // play (states) word
constexpr uint64_t kCtrlSyncStart = 0x2, kCtrlPauseRequest = 0x8;   // control (params) word
constexpr uint8_t kMaxVoicePriority = 100;

HwVoice* AsHwVoice(r16::PoolVoice& voice) { return reinterpret_cast<HwVoice*>(&voice); }
bool IsPaused(HwVoice* v) {
    return (v->play_14->flags_0.load(std::memory_order_acquire) & kPlayPaused) ||
           (v->control_10->state_0.load(std::memory_order_acquire) & kCtrlPauseRequest);
}
// A voice that may be taken from its owner: neither paused nor waiting for a synced start.
bool IsStealable(HwVoice* v) {
    return !IsPaused(v) && !(v->control_10->state_0.load(std::memory_order_acquire) & kCtrlSyncStart);
}
// Claims a free voice of the unit; -1 when every voice is in use.
int32_t ClaimFreeVoice(r16::BrbSource* unit) {
    for (uint32_t i = 0; i < unit->count_98; ++i) {
        uint32_t& word = unit->inUse_A4[i / 32];
        const uint32_t bit = 1u << (i % 32);
        if (!(word & bit)) {
            word |= bit;
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}
}  // namespace

// @func 0x0070E788 brbRackUnit::AllocVoice
int32_t AllocRackVoice(r16::BrbSource* unit, uint8_t priority, r16::PoolVoice** out, bool untracked) {
    if (priority > kMaxVoicePriority) {
        mod::BrbLog(2, "brbRackUnit::AllocVoice(): Attempting to allocate a voice with priority %d. Clamping to max "
                       "priority (%d)!", priority, kMaxVoicePriority);
        priority = kMaxVoicePriority;
    }
    *out = nullptr;
    int32_t index = ClaimFreeVoice(unit);
    if (index < 0) {
        // Units created with tag bit 0 may steal: the lowest-priority voice that is neither
        // paused nor sync-starting, if it ranks below the request.
        if (!(unit->tag_74 & 1)) return -1;
        int32_t victim = -1;
        for (uint32_t i = 0; i < unit->count_98; ++i) {
            if (!IsStealable(AsHwVoice(unit->voices_90[i]))) continue;
            if (victim < 0 || unit->voiceBytes_94[i] < unit->voiceBytes_94[victim]) victim = static_cast<int32_t>(i);
        }
        const char* className = unit->layout_18->name_8;
        if (victim < 0) {
            mod::BrbLog(2, "AllocVoice()[%s (%s)]: WARNING: No non-paused or non-sync-start voices available!",
                        className, unit->moduleVoice.name_1C);
            return -1;
        }
        const uint8_t lowest = unit->voiceBytes_94[victim];
        if (lowest >= priority) {
            mod::BrbLog(2, "AllocVoice()[%s (%s)]: WARNING: No non-paused voices available with priority < %d. Lowest "
                           "available prio = %d (voice %d which %s paused).",
                        className, unit->moduleVoice.name_1C, priority, lowest, victim,
                        IsPaused(AsHwVoice(unit->voices_90[victim])) ? "is" : "is NOT");
            return -1;
        }
        // Take it: the previous owner's handle is cleared, the voice cut and unlinked.
        r16::PoolVoice& stolen = unit->voices_90[victim];
        if (stolen.owner) {
            *stolen.owner = nullptr;
            stolen.owner = nullptr;
        }
        HwVoice* v = AsHwVoice(stolen);
        const bool playing = v->play_14->flags_0.load(std::memory_order_acquire) & kPlayPlaying;
        const float level = v->control_10->level_C;
        if ((playing || level < 0.2f) && level != 1.0e6f) HwVoiceRequestStop(v, true);
        r16::UnlinkAllInstances(reinterpret_cast<mod::ModuleHost*>(&stolen));
        index = victim;
    }
    r16::PoolVoice& voice = unit->voices_90[index];
    // Unless told otherwise the voice remembers the caller's handle so a steal can clear it.
    voice.owner = untracked ? nullptr : out;
    unit->voiceBytes_94[index] = priority;  // SetVoicePriority
    *out = &voice;
    return 0;
}

// @func 0x006F1BD0 SynthGetVoicePlaybackLength
uint32_t SynthGetVoicePlaybackLength(SynthVoiceContext* ctx) {
    if (!ctx) {
        ErrorPrintf("snd_SynthGetVoicePlaybackLength(): %s(%d) : Invalid voice context!\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0xCB3);
        return 0;
    }
    HwVoice* voice = ctx->primary_6C;
    if (voice->play_14->generation_24 != voice->control_10->generation_10) return 0;
    const bool playing = voice->play_14->flags_0.load(std::memory_order_acquire) & 1;
    if (!playing && voice->control_10->level_C >= 0.2f) return 0;
    // A hardware voice is a brbVoice module host (control = params block, play = states).
    auto* host = reinterpret_cast<mod::ModuleHost*>(voice);
    struct Sampler {
        uint32_t id;
        uint32_t lengthWord;
        const char* error;
    };
    const Sampler mp3{0x0001FCB0, 0x18 / 4, "voice->GetModuleStates( SamplerMP3::kMID_SAMPLER, &pStates ) failed (returned %i)\n"};
    const Sampler mp3s{0x00010001, 0x18 / 4, "voice->GetModuleStates( SamplerMP3s::kMID_SAMPLER, &pStates ) failed (returned %i)\n"};
    const Sampler adpcm{0x00011C4F, 0x3C / 4, "voice->GetModuleStates( SamplerADPCM::kMID_SAMPLER, &pStates ) failed (returned %i)\n"};
    const Sampler& s = (ctx->pool_68 == 2 || ctx->pool_68 == 3) ? mp3 : ctx->pool_68 == 4 ? mp3s : adpcm;
    void* states = nullptr;
    const int32_t rc = mod::GetModuleStates(host, &s.id, &states);
    if (rc != 0) std::printf(s.error, rc);
    if (!states) return 0;  // NOTE: the original reads through the null pointer here
    return static_cast<const uint32_t*>(states)[s.lengthWord];
}

// @func 0x006F1750 SynthGetFreeVoiceBufferId
int32_t SynthGetFreeVoiceBufferId(SynthVoiceContext* ctx) {
    if (!ctx) {
        ErrorPrintf("snd_SynthGetFreeVoiceBufferId(): %s(%d) : Invalid voice context!\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0xC2D);
        return -1;
    }
    HwVoice* voice = ctx->primary_6C;
    if (voice->play_14->generation_24 != voice->control_10->generation_10) return -1;
    // The buffer is only handed back once the mixer has run a few frames past its submission.
    if (static_cast<int32_t>(small2::GetGlobal11D8D54() - ctx->submitFrame_64) < 3) return -1;
    auto* host = reinterpret_cast<mod::ModuleHost*>(voice);
    struct Sampler {
        uint32_t id;
        uint32_t busyWord;
        const char* error;
    };
    const Sampler mp3{0x0001FCB0, 0x1C4 / 4, "pv->GetModuleStates( SamplerMP3::kMID_SAMPLER, &pStates ) failed (returned %i)\n"};
    const Sampler mp3s{0x00010001, 0x1C4 / 4, "pv->GetModuleStates( SamplerMP3s::kMID_SAMPLER, &pStates ) failed (returned %i)\n"};
    const Sampler adpcm{0x00011C4F, 0x5C / 4, "pv->GetModuleStates( SamplerADPCM::kMID_SAMPLER, &pStates ) failed (returned %i)\n"};
    const Sampler& s = (ctx->pool_68 == 2 || ctx->pool_68 == 3) ? mp3 : ctx->pool_68 == 4 ? mp3s : adpcm;
    void* states = nullptr;
    const int32_t rc = mod::GetModuleStates(host, &s.id, &states);
    if (rc != 0) std::printf(s.error, rc);
    if (!states) return -1;
    return static_cast<const uint32_t*>(states)[s.busyWord] == 0 ? ctx->bufferId_60 : -1;
}

// @func 0x006F1920 SynthQueueVoiceBuffer
// snd_SynthQueueVoiceBuffer: hands the voice's sampler its next data buffer. MP3 pools
// (types 2..4) take the buffer as is with the two caller values; PCM (type 1, 16-bit
// samples) and ADPCM (16-byte blocks of 28 samples) samplers get it as a one-shot region.
// The context then flips to its other buffer id. 1 when queued, 0 otherwise.
int32_t SynthQueueVoiceBuffer(SynthVoiceContext* ctx, const void* buffer, uint32_t size, uint32_t mp3A, uint32_t mp3B) {
    const char* const kFile = "src\\common\\boomrang\\snd_synth_interface.cpp";
    if (!ctx) {
        ErrorPrintf("snd_SynthQueueVoiceBuffer(): %s(%d) : Invalid voice context!\n", kFile, 0xBBE);
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kFile, 0xBBF);
        return 0;
    }
    if (!buffer) {
        ErrorPrintf("snd_SynthQueueVoiceBuffer(): %s(%d) : Invalid buffer!\n", kFile, 0xBC2);
        ErrorPrintf("%s(%d) : Invalid parameter.\n", kFile, 0xBC3);
        return 0;
    }
    if (SynthGetFreeVoiceBufferId(ctx) < 0) {
        ErrorPrintf("snd_SynthQueueVoiceBuffer(): No available buffer!\n");
        return 0;
    }
    // NOTE: the context's +0x6C pointer is the sampler's module host.
    auto* host = reinterpret_cast<mod::ModuleHost*>(ctx->primary_6C);
    const auto address = voicemem::AddressOf(buffer);
    void* data = nullptr;
    if (ctx->pool_68 >= 2 && ctx->pool_68 <= 4) {
        const uint32_t id = 0x0001CB8F;  // MP3 sampler buffer queue
        mod::ReserveModuleParams(host, &id, &data);
        if (!data) return 0;
        auto* p = static_cast<uint32_t*>(data);
        p[0] = 0;
        p[1] = address;
        p[2] = size;
        p[6] = mp3A;
        p[7] = mp3B;
        p[11] = 2;  // command: queue
        mod::MarkModuleChanged(host, id);
    } else {
        const uint32_t samples = ctx->pool_68 == 1 ? size / 2 : size / 16 * 28;
        const uint32_t id = 0x000149E0;  // ADPCM/PCM sampler region
        mod::ReserveModuleParams(host, &id, &data);
        if (!data) return 0;
        auto* p = static_cast<uint32_t*>(data);
        p[1] = samples;     // length
        p[2] = 0xFFFFFFFF;  // no loop
        p[3] = samples;
        p[4] = 0;
        p[5] = address;
        p[6] = 0;
        p[7] = address;
        p[8] = size;
        p[9] = 2;
        mod::MarkModuleChanged(host, id);
    }
    ctx->bufferId_60 ^= 1;
    ctx->submitFrame_64 = small2::GetGlobal11D8D54();
    return 1;
}

// @func 0x006F1DF4 SynthKeyOffVoice
void SynthKeyOffVoice(SynthVoiceContext* ctx) {
    if (!ctx) {
        ErrorPrintf("snd_SynthKeyOffVoice(): %s(%d) : Invalid voice context.\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0xD0A);
        return;
    }
    HwVoice* primary = ctx->primary_6C;
    const bool ended = (primary->play_14->flags_0.load(std::memory_order_acquire) & 0x4) ||
                       (primary->control_10->state_0.load(std::memory_order_acquire) & 0x8);
    HwVoiceRequestStop(primary, ended);
    if (ctx->secondary_70) HwVoiceRequestStop(ctx->secondary_70, ended);
}

// @func 0x006F1D78 SynthSilenceVoice
void SynthSilenceVoice(SynthVoiceContext* ctx) {
    if (!ctx) {
        ErrorPrintf("snd_SynthSilenceVoice(): %s(%d) : Invalid voice context.\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0xCEB);
        return;
    }
    HwVoiceRequestStop(ctx->primary_6C, true);
    if (ctx->secondary_70) HwVoiceRequestStop(ctx->secondary_70, true);
}

// @func 0x006EFE90 ReleaseVoiceContext
void ReleaseVoiceContext(SynthVoiceContext* ctx) {
    HwVoice* primary = ctx->primary_6C;
    const bool playing = primary->play_14->flags_0.load(std::memory_order_acquire) & 1;
    const bool faded = primary->control_10->level_C >= 0.2f;
    if (playing || !faded) HwVoiceRequestStop(primary, true);
    if (ctx->secondary_70) HwVoiceRequestStop(ctx->secondary_70, true);

    AddFreeVoiceContext(ctx);
}

void AddFreeVoiceContext(SynthVoiceContext* ctx) {
    ContextPool& pool = g_contextPools[ctx->pool_68];
    if (pool.count != pool.capacity) pool.items[pool.count++] = ctx;
}

// @func 0x006F1EB8 SynthKeyOnVoice
void SynthKeyOnVoice(SynthVoiceContext* ctx) {
    if (!ctx) {
        ErrorPrintf("snd_SynthKeyOnVoice(): %s(%d) : Invalid voice context.\n", kFile, 0xD32);
        return;
    }
    struct Tap {
        float level, azimuth, elevation, spread;
    } taps[4];
    constexpr float kDegToRad = 0.0174533f;
    const uint32_t count = ctx->extraTaps_2C + 1;
    taps[0] = {ctx->level_0, r26::PanPositionAngle(ctx->pan_20), float(ctx->elevationDeg_24) * kDegToRad, ctx->spread_4};
    for (uint32_t i = 0; i < ctx->extraTaps_2C && i < 3; ++i)
        taps[i + 1] = {ctx->tapLevel_48[i], r26::PanPositionAngle(ctx->tapPan_30[i]),
                       float(ctx->tapElevationDeg_3C[i]) * kDegToRad, ctx->tapSpread_54[i]};

    // NOTE: the context's +0x6C / +0x70 pointers are the module hosts of the synth voice and
    // of its optional submix voice.
    auto* synth = reinterpret_cast<mod::ModuleHost*>(ctx->primary_6C);
    auto* submix = reinterpret_cast<mod::ModuleHost*>(ctx->secondary_70);
    if (submix) {
        void* data = nullptr;
        if (const int32_t rc = r16::ReserveAllModuleParams(submix, &data))
            std::printf("psubv->LockPluginParams(&pParams) failed (returned %i)\n", rc);
        if (data) {
            // iSubmixFatMultiMulti out-mixer pan: {azimuth, elevation, level, level} per tap.
            auto* pan = reinterpret_cast<float*>(static_cast<uint8_t*>(data) + 0x78);
            for (uint32_t i = 0; i < count; ++i, pan += 4) {
                pan[0] = taps[i].azimuth;
                pan[1] = taps[i].elevation;
                pan[2] = taps[i].level;
                pan[3] = taps[i].level;  // NOTE: the original writes the level twice
            }
            small2::AtomicFlags10 flags{submix->params_10};
            if (const int32_t rc = flags.MarkChannels(0x2000))
                std::printf("psubv->UnlockPluginParams(1L << iSubmixFatMultiMulti::kIndex_outMixer_pan) failed "
                            "(returned %i)\n", rc);
        }
    }

    void* data = nullptr;
    if (const int32_t rc = r16::ReserveAllModuleParams(synth, &data))
        std::printf("psynv->LockPluginParams(&pparams) failed (returned %i)\n", rc);
    if (!data) return;
    if (!submix) {
        uint8_t* params = static_cast<uint8_t*>(data);
        auto write = [&](uint32_t countOffset, uint32_t tapOffset, uint32_t n) {
            *reinterpret_cast<uint32_t*>(params + countOffset) = n;
            auto* out = reinterpret_cast<float*>(params + tapOffset);
            for (uint32_t i = 0; i < n; ++i, out += 4) {
                out[0] = taps[i].azimuth;
                out[1] = taps[i].elevation;
                out[2] = taps[i].level;
                out[3] = taps[i].spread;
            }
        };
        if (ctx->pool_68 == 2) {
            write(0xE8, 0xF4, count);
        } else if (ctx->pool_68 == 3) {
            // NOTE: this sampler takes one tap and a fixed count of 2.
            *reinterpret_cast<uint32_t*>(params + 0xE8) = 2;
            auto* out = reinterpret_cast<float*>(params + 0xF4);
            out[0] = taps[0].azimuth;
            out[1] = taps[0].elevation;
            out[2] = taps[0].level;
            out[3] = taps[0].spread;
        } else {
            write(0xDC, 0xE8, count);
        }
    }
    if (const int32_t rc = r16::CommitModuleParams(synth, false, 0))
        std::printf("psynv->UnlockPluginParamsAndKeyOn( false ) failed (returned %i)\n", rc);
}

// @func 0x006F0048 SynthSetVoiceMix
void SynthSetVoiceMix(SynthVoiceContext* ctx, float volume, float spreadScale, float levelScale, float sendScale,
                      const VoiceMixParams* mix, uint32_t flags) {
    auto unit = [](float v) { return v >= 0.0f && v <= 1.0f; };
    if (!ctx || !unit(volume) || !unit(spreadScale) || !unit(levelScale) || !unit(sendScale)) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src\\common\\boomrang\\snd_synth_interface.cpp", 0xF47);
        return;
    }
    // NOTE: the context's +0x70 (else +0x6C) pointer is the module host the sends live on.
    auto* host = reinterpret_cast<mod::ModuleHost*>(ctx->secondary_70 ? ctx->secondary_70 : ctx->primary_6C);
    for (uint32_t send = 0; send < 3; ++send) {
        const uint32_t dest = mix && (mix->flags_0 & 0x40) ? mix->sendDest_5C[send] : ctx->sendDest_14[send];
        float level;
        if (mix && (flags & 8))
            level = 0.0f;
        else if (mix && (mix->flags_0 & 0x20))
            level = mix->sendLevel_50[send] * volume * sendScale;
        else
            level = ctx->sendLevel_8[send] * volume * sendScale;

        if (dest < 8) {
            if (const int32_t rc = r16::ConnectPort(host, send + 2, reinterpret_cast<uintptr_t>(r16::g_lr1BusHosts[dest])))
                std::printf("voice->ConnectPort(brbPluginClass::SidePort0 + sendIndex, s_auxBussVoices[dest]) failed "
                            "(returned %i)\n", rc);
        } else {
            ErrorPrintf("ERROR: illegal aux send destination: %i\n", dest);
        }
        const uint32_t id = host->voice_18->layout_18->paramIds_128[send + 9];
        void* data = nullptr;
        if (const int32_t rc = mod::ReserveModuleParams(host, &id, &data))
            std::printf("voice->LockModuleParams(modID, &pparams) failed (returned %i)\n", rc);
        if (data) {
            *static_cast<float*>(data) = level;
            mod::MarkModuleChanged(host, id);
        }
    }

    auto tapLevel = [&](float own) { return !mix ? levelScale * volume : (flags & 4) ? 0.0f : own * volume * levelScale; };
    auto tapSpread = [&](float own) { return mix && (flags & 0x10) ? own * volume * spreadScale : 0.0f; };
    ctx->level_0 = tapLevel(mix ? mix->level_68 : 0.0f);
    ctx->spread_4 = tapSpread(mix ? mix->spread_7C : 0.0f);
    for (uint32_t t = 0; t < ctx->extraTaps_2C && t < 3; ++t) {
        ctx->tapLevel_48[t] = tapLevel(mix ? mix->tapLevel_9C[t] : 0.0f);
        ctx->tapSpread_54[t] = tapSpread(mix ? mix->tapSpread_A8[t] : 0.0f);
    }
    ctx->mixDirty_6A = 1;
}

// @func 0x006E7EC0 ResetVoice
void ResetVoice(int32_t v) {
    if (!ValidVoice(v)) Report("%s(%d) : Invalid parameter.\n", 0xB1);
    VoiceSlot& slot = Slots()[v];
    slot = VoiceSlot{};
    slot.field_8 = slot.field_9 = slot.dataType_B = -1;
    slot.field_1C = -1;
    slot.gain_50[0] = slot.gain_50[1] = slot.gain_50[2] = 1.0f;

    const int w = v / 32;
    const uint32_t bit = 1u << (v & 31);
    g_silenceMask[w] |= bit;
    for (uint32_t* mask : {g_waitingMask, g_keyOffMask, g_playingMask, g_startedMask,
                           voice::g_pauseVoiceMask, voice::g_resumeVoiceMask, voice::g_updateMaskA,
                           voice::g_updateMaskB, voice::g_pitchUpdateMask, voice::g_updateMaskD})
        mask[w] &= ~bit;
}

// @func 0x006E8368 StartVoice
void StartVoice(int32_t v) {
    if (!ValidVoice(v)) {
        Report("%s(%d) : Invalid parameter.\n", 0x164);
        return;
    }
    VoiceSlot* slot = &Slots()[v];
    if (slot->inUse_10 == 1) {
        ErrorPrintf("%s(%d) : Voice index %d is already playing.\n", kFile, 0x16F, v);
        Report("%s(%d) : Invalid parameter.\n", 0x170);
    }
    slot->inUse_10 = 1;
    slot->startTick_14 = GetTick();
    slot->next_0 = nullptr;

    // Append to the active list (reporting a voice that is on it already).
    if (!g_activeVoices) {
        g_activeVoices = slot;
    } else if (g_activeVoices == slot) {
        ErrorPrintf("%s(%d) : Voice index %d was already on the playing list.\n", kFile, 0x181, v);
    } else {
        VoiceSlot* p = g_activeVoices;
        while (p->next_0 && p->next_0 != slot) p = p->next_0;
        if (p->next_0 == slot)
            ErrorPrintf("%s(%d) : Voice index %d was already on the playing list.\n", kFile, 0x18A, v);
        else
            p->next_0 = slot;
    }

    const int group = slot->group_A;
    if (group > -1 && group < 32)
        ++g_playingPerGroup[group];
    else
        ErrorPrintf("%s(%d) : Voice index %d has an invalid voice group.\n", kFile, 0x198, v);

    // Wait for the synth to start it, with fresh parameters; paused groups start paused.
    const int w = v / 32;
    const uint32_t bit = 1u << (v & 31);
    for (uint32_t* mask : {g_waitingMask, voice::g_updateMaskA, voice::g_pitchUpdateMask, voice::g_updateMaskB,
                           voice::g_updateMaskD})
        mask[w] |= bit;
    for (uint32_t* mask : {g_keyOffMask, g_playingMask, g_startedMask}) mask[w] &= ~bit;
    if (voice::g_groupFlags[slot->group_A] & 2)
        voice::g_pauseVoiceMask[w] |= bit;
    else
        voice::g_pauseVoiceMask[w] &= ~bit;
    voice::g_resumeVoiceMask[w] &= ~bit;
}

// @func 0x006EBA20 ReleaseFinishedVoices
void ReleaseFinishedVoices(const uint32_t* finished) {
    const int words = voice::VoiceMaskWords();
    for (int w = 0; w < words; ++w) {
        if (g_startedMask[w] & g_playingMask[w]) {
            Report("%s(%d) : Invalid keyed states.\n", 0x998);
            Report("%s(%d) : Invalid parameter.\n", 0x999);
        }
        const uint32_t live = g_startedMask[w] | g_playingMask[w];
        if (!(finished[w] & live)) continue;
        for (int v = w * 32; v < w * 32 + 32 && ValidVoice(v); ++v) {
            const uint32_t bit = 1u << (v & 31);
            if (!(finished[w] & live & bit)) continue;
            VoiceSlot& slot = Slots()[v];
            if (!slot.inUse_10) continue;
            // NOTE: mode 3 (field_18 low bits) voices stay allocated to their owner.
            const bool keep = (slot.field_18 & 3) == 3;
            if (slot.owner_28 && !keep) slot.owner_28->voiceBits_14[w] &= ~bit;
            if (slot.callback_2C) slot.callback_2C(&slot, slot.owner_28, kVoiceReleased);
            if (!keep) FreeVoice(v, false);
        }
    }
}

float g_panFocusFull[32] = {};  // NOTE: 0x00F8E780
uint32_t g_masterPitchFlags = 0;  // NOTE: 0x011D7D48, bit 0: master pitch applies
float g_masterPitch = 1.0f;       // NOTE: 0x00F8E5EC
uint32_t g_groupPitchFlags[32] = {};  // NOTE: 0x011D7CC8, bit 0: group pitch applies
float g_groupPitch[32] = {};          // NOTE: 0x00F8E568

// @func 0x006EB7A8 VoicePitchRatio
float VoicePitchRatio(int32_t v) {
    if (!ValidVoice(v)) {
        Report("%s(%d) : Invalid parameter.\n", 0x949);
        return 0.0f;
    }
    const VoiceSlot& slot = Slots()[v];
    const SoundInstance* owner = slot.owner_28;
    float bend = 0.0f;
    if (owner) {
        bend = owner->pitchBend_158 + owner->field_154 + owner->lfoFilter_15C + owner->field_160;
        bend = std::clamp(bend, -1.0f, 1.0f);
    }
    const uint32_t range = bend < 0.0f ? slot.bendDownRange_24 : slot.bendUpRange_20;
    int32_t cents = int32_t(float(range) * bend);
    if (owner) cents += owner->field_144 + owner->lfoPitch_14C + owner->pitchOffset_148 + owner->field_150;
    cents = std::clamp(cents, -0x1E00, 0x1E00);  // +-5 octaves
    float ratio = slot.pitch_48 * r16::PowF(2.0f, float(cents) / 1536.0f);
    if (g_masterPitchFlags & 1) ratio *= g_masterPitch;
    if (owner && (g_groupPitchFlags[owner->group_10] & 1)) ratio *= g_groupPitch[owner->group_10];
    return ratio;
}

float g_panFocusNone[32] = {};  // NOTE: 0x00F8E800

namespace {
bool IsSpeakerCode(int32_t pan) { return pan < 0; }
// Speaker codes of a mirrored group: left and right speakers swap.
int32_t MirrorSpeaker(int32_t code) {
    switch (uint32_t(code)) {
        case 0x80000001u: return int32_t(0x80000002u);
        case 0x80000002u: return int32_t(0x80000001u);
        case 0x80000003u: return int32_t(0x80000004u);
        case 0x80000004u: return int32_t(0x80000003u);
        case 0x80000007u: return int32_t(0x80000008u);
        case 0x80000008u: return int32_t(0x80000007u);
        case 0x80000009u: return int32_t(0x8000000Au);
        case 0x8000000Au: return int32_t(0x80000009u);
        default: return code;
    }
}
}  // namespace

// @func 0x006EB3F8 ResolveVoicePan
void ResolveVoicePan(int32_t v, int32_t* outPan, int32_t* outWidth) {
    if (!ValidVoice(v) || !outPan || !outWidth) {
        Report("%s(%d) : Invalid parameter.\n", 0x8DA);
        return;
    }
    const VoiceSlot& slot = Slots()[v];
    int32_t width = slot.width_40;
    int32_t pan = slot.pan_38;
    if (SoundInstance* owner = slot.owner_28) {
        const int32_t override1 = owner->field_12C;
        const int32_t override2 = int32_t(owner->userData_130);
        if (IsSpeakerCode(override1)) {
            pan = override1;
        } else if (IsSpeakerCode(override2)) {
            pan = override2;
        } else if (!IsSpeakerCode(pan)) {
            uint32_t angle = uint32_t(override2 + owner->lfoPan_134 + owner->field_138 + pan);
            if (owner->flags_4 & 0x10000) {
                // Volume focus: quiet sounds pull towards the centre, loud ones keep their pan.
                const int g = slot.group_A;
                const float level = owner->volume_120 * owner->positional_168.gain_68;
                const float full = g_panFocusFull[g];
                if (full > level) {
                    const float none = g_panFocusNone[g];
                    if (none >= level) {
                        angle = 0;
                    } else {
                        const float t = (level - none) / (full - none);
                        angle = angle > 180 ? uint32_t(int64_t(360.0f - float(360 - angle) * t))
                                            : uint32_t(int64_t(float(angle) * t));
                    }
                }
            }
            pan = int32_t(angle % 360);
        }
        if (voice::g_groupFlags[owner->group_10] & 8)  // mirrored group
            pan = IsSpeakerCode(pan) ? MirrorSpeaker(pan) : 360 - pan;
        width += owner->field_13C;
        if (width < 0) width = 0;
        else if (uint32_t(width) > 360) width = 360;
    }
    *outPan = pan;
    *outWidth = width;
}

// @func 0x006E80CC FreeVoice
void FreeVoice(int32_t v, bool keepContext) {
    if (!ValidVoice(v)) Report("%s(%d) : Invalid parameter.\n", 0x101);
    VoiceSlot* slot = &Slots()[v];

    // Unlink from the active list.
    if (g_activeVoices == slot) {
        g_activeVoices = slot->next_0;
    } else {
        for (VoiceSlot* p = g_activeVoices; p; p = p->next_0)
            if (p->next_0 == slot) { p->next_0 = slot->next_0; break; }
    }

    const int group = slot->group_A;
    if (group >= 0 && group < 32 && slot->inUse_10 == 1) {
        if (voice::g_voiceTableState && g_playingPerGroup[group] == 0)
            Report("%s(%d) : Invalid playing group count.\n", 0x123);
        if (g_playingPerGroup[group]) --g_playingPerGroup[group];
    }

    const int type = slot->dataType_B;
    if (type < 0 || type >= 5) {
        Report("%s(%d) : Invalid data type.\n", 0x135);
        Report("%s(%d) : Invalid parameter.\n", 0x136);
    } else {
        ++g_freeVoicesByType[type];
    }

    if (!keepContext) ReleaseVoiceContext(slot->context_60);
    ResetVoice(v);
}

// @func 0x006E9780 KeyOffInstanceVoices
void KeyOffInstanceVoices(SoundInstance* instance) {
    if (!instance) {
        Report("%s(%d) : Invalid parameter.\n", 0x4A8);
        return;
    }
    r8::ApiSynthLock();
    ForEachInstanceVoice(instance, 0x4BE, [instance](int v, int w, uint32_t bit, VoiceSlot& slot) {
        if (g_waitingMask[w] & bit) {
            DropWaitingVoice(instance, v, w, bit, slot);
        } else if (g_playingMask[w] & bit) {
            g_keyOffMask[w] |= bit;
            if (slot.callback_2C) slot.callback_2C(&slot, slot.owner_28, kVoiceKeyedOff);
        }
    });
    r8::ApiSynthUnlock();
}

void MoveInstanceVoicesToGroup(SoundInstance* instance, int8_t group) {
    for (int32_t v = hand::FindNextOwnedVoice(instance, 0); v >= 0; v = hand::FindNextOwnedVoice(instance, v + 1)) {
        VoiceSlot& slot = Slots()[v];
        if (g_playingPerGroup[slot.group_A]) --g_playingPerGroup[slot.group_A];
        slot.group_A = group;
        ++g_playingPerGroup[slot.group_A];
    }
}

// @func 0x006EA104 SilenceInstanceVoices
void SilenceInstanceVoices(SoundInstance* instance) {
    r8::ApiSynthLock();
    ForEachInstanceVoice(instance, 0x564, [instance](int v, int w, uint32_t bit, VoiceSlot& slot) {
        if (g_waitingMask[w] & bit)
            DropWaitingVoice(instance, v, w, bit, slot);
        else if ((g_playingMask[w] | g_startedMask[w]) & bit)
            g_silenceMask[w] |= bit;
    });
    r8::ApiSynthUnlock();
}

// @func 0x006E9628 StartVoiceWithEnvelope
// snd_SynthStartVoiceWithEnvelope-style entry: sets the voice's base pitch and sampler
// envelope, then starts it. The caller must own the voice.
void StartVoiceWithEnvelope(int32_t v, const r16::SamplerEnvelope* envelope, float pitch, SoundInstance* owner) {
    if (!ValidVoice(v) || pitch < 0.0f) {
        Report("%s(%d) : Invalid parameter.\n", 0x3FB);
        return;
    }
    r8::ApiSynthLock();
    VoiceSlot& slot = Slots()[v];
    if (slot.owner_28 != owner) {
        Report("%s(%d) : Invlaid voice owner.\n", 0x403);
        r8::ApiSynthUnlock();
        return;
    }
    slot.pitch_48 = pitch;
    // NOTE: the synth context doubles as the sampler voice (SamplerVoice view, host at +0x6C).
    r16::SetSamplerEnvelope(reinterpret_cast<r16::SamplerVoice*>(slot.context_60), *envelope);
    StartVoice(v);
    r8::ApiSynthUnlock();
}

// @func 0x006E9500 ApplyVoiceEffectsApi
// Applies a sound's effect records to a voice the caller owns, with the owner's
// per-instance parameter block as overrides.
void ApplyVoiceEffectsApi(int32_t v, const r16::VoiceEffectRecord* records, SoundInstance* owner) {
    if (!ValidVoice(v) || !records) {
        Report("%s(%d) : Invalid parameter.\n", 0x3D9);
        return;
    }
    r8::ApiSynthLock();
    VoiceSlot& slot = Slots()[v];
    if (slot.owner_28 != owner) {
        Report("%s(%d) : Invlaid voice owner.\n", 0x3E1);
    } else {
        // NOTE: the instance's parameter block (+0x168) has the override layout: mask, four
        // filters, distortion.
        r16::ApplyVoiceEffects(reinterpret_cast<r16::SamplerVoice*>(slot.context_60),
                               reinterpret_cast<const r16::VoiceEffectOverrides*>(&slot.owner_28->positional_168),
                               records);
    }
    r8::ApiSynthUnlock();
}

namespace {
int32_t g_voiceTypeLimits[5] = {};  // 0x011D86A8: per data type voice limit (config +0x34)
struct GroupVoiceRange {
    uint16_t first, last;
};
GroupVoiceRange g_groupVoiceRanges[32] = {};  // 0x011D7D58
}  // namespace

// @func 0x006E86B8 snd_InitVoiceAllocator
// Allocates the voice table for the configured polyphony (at most 512), resets every voice,
// the per-group state and the duckers, and takes the group volumes from the default mix
// snapshot. 0 when the table cannot be allocated.
int32_t InitVoiceAllocator(const VoiceAllocatorConfig& config) {
    for (int t = 0; t < 5; ++t) g_voiceTypeLimits[t] = g_freeVoicesByType[t] = config.perTypeVoices_34[t];
    const uint32_t count = std::min<uint32_t>(config.voiceCount_60, 512);
    voice::g_voiceCount = count;
    const uint32_t bytes = count * 0x68;  // PS3 slot size
    voice::g_voiceAllocs = static_cast<voice::VoiceAlloc*>(g_externalAlloc(count * sizeof(VoiceSlot)));
    if (!voice::g_voiceAllocs) {
        ErrorPrintf("snd_InitVoiceAllocator(): Unable to allocate %d bytes required for a polyphony of %d!\n", bytes,
                    count);
        return 0;
    }
    std::memset(static_cast<void*>(voice::g_voiceAllocs), 0, count * sizeof(VoiceSlot));
    for (int32_t v = 0; v < static_cast<int32_t>(count); ++v) {
        ResetVoice(v);
        Slots()[v].index_4 = v;
    }
    g_activeVoices = nullptr;
    for (int32_t g = 0; g < 32; ++g) {
        duck::g_duckers[g].id_0 = g;
        duck::g_duckers[g].next_28 = nullptr;
        g_groupVoiceRanges[g] = {0, static_cast<uint16_t>(count - 1)};
        g_playingPerGroup[g] = 0;
        hand::g_groupActiveCounts[g] = 0;
        duck::g_groupNonDuckingCounts[g] = 0;
    }
    voice::ApplyDefaultSnapshotToGroups();
    voice::g_voiceTableState = 1;
    return 1;
}

uint32_t g_minStealAgeTicks = 0xF0;  // 0x00F8E888: younger playing voices are never stolen
namespace {
constexpr int32_t kVoiceStolen = 1;
constexpr uint32_t kVoiceUnstealable = 1;     // allocation flag bit 0

// Pops a free synth context of the pool (0x006EFE44 does the same on its own copy).
SynthVoiceContext* PopFreeContext(int32_t pool) {
    ContextPool& p = g_contextPools[pool];
    return p.count ? p.items[--p.count] : nullptr;
}

// Priority used when competing for a voice: unless the request is near the top priority
// (126+), a quiet request loses up to `weight` of its priority as its effective volume
// (group, owner and request volume) falls below 0.9.
int8_t EffectivePriority(int8_t priority, float weight, float level, const SoundInstance* owner) {
    if (priority >= 0x7E || weight == 0.0f) return priority;
    const float loudness = level * voice::GroupVolume(owner->group_10) *
                           (owner->baseVolume_11C * owner->volume_120 * owner->field_128);
    constexpr float kFull = 0.9f;
    if (loudness >= kFull) return priority;
    const float cut = (kFull - loudness / kFull) * weight * static_cast<float>(priority);
    return static_cast<int8_t>(priority - static_cast<int32_t>(cut));
}
}  // namespace

// @func 0x006E8A78 AllocateVoice
// Finds a voice for a new sound in the group's voice range and sets it up. A free slot is
// used when a free synth context of the data type exists; otherwise (for owned requests)
// the weakest stealable voice is taken: lowest priority, then oldest, never one of the same
// owner, an unstealable one or one younger than the minimum age, and only of the same data
// type when its context must be reused. The stolen voice's owner hears "stolen". The new
// voice records the request and gets its data through SynthSetVoiceData. Returns the voice
// index or -1.
// NOTE: the slot fields set from `weight` / `level` are named volume_C / pitchBase_30.
int32_t AllocateVoice(const VoiceRequest& req) {
    if (req.group < 0 || req.group >= 31 || req.priority < 0) {
        Report("%s(%d) : Invalid parameter.\n", 0x297);
        return -1;
    }
    r8::ApiSynthLock();
    const int32_t first = g_groupVoiceRanges[req.group].first;
    const int32_t end = g_groupVoiceRanges[req.group].last + 1;
    const uint32_t now = GetTick();

    int8_t priority = req.priority;
    if (req.owner) {
        const bool valid = req.level >= 0.0f && req.level <= 1.0f && req.weight >= 0.0f && req.weight <= 1.0f;
        if (!valid) Report("%s(%d) : Invalid parameter.\n", 0x807);
        priority = valid ? EffectivePriority(req.priority, req.weight, req.level, req.owner) : 0;
    }

    const int32_t type = synth::GetVoiceType(req.dataType);
    if (type == -1) {
        r8::ApiSynthUnlock();
        return -1;
    }
    SynthVoiceContext* ctx = g_freeVoicesByType[type] ? PopFreeContext(type) : nullptr;

    // A free slot can only be used with a free context.
    int32_t voice = -1;
    for (int32_t v = first; ctx && v < end && voice < 0; ++v)
        if (Slots()[v].inUse_10 == 0) voice = v;
    if (voice < 0) {
        // Look for a victim.
        int32_t victim = -1;
        for (int32_t v = first; v < end; ++v) {
            const VoiceSlot& slot = Slots()[v];
            if (slot.inUse_10 == 0) continue;
            if (slot.inUse_10 == 1 && now - slot.startTick_14 < g_minStealAgeTicks) continue;
            if (!req.owner || slot.owner_28 == req.owner || (slot.field_18 & kVoiceUnstealable)) continue;
            if (!ctx && slot.dataType_B != type) continue;  // its context will be reused
            if (victim < 0) {
                if (slot.field_9 <= priority) victim = v;
                continue;
            }
            const VoiceSlot& best = Slots()[victim];
            if (slot.field_9 < best.field_9 || (slot.field_9 == best.field_9 && slot.startTick_14 < best.startTick_14))
                victim = v;
        }
        if (victim < 0) {
            if (ctx) ReleaseVoiceContext(ctx);
            r8::ApiSynthUnlock();
            return -1;
        }
        VoiceSlot& slot = Slots()[victim];
        if (!slot.owner_28 || !slot.callback_2C) {
            Report("%s(%d) : Stealing unowned voice channel.\n", 0x303);
            Report("%s(%d) : Invalid parameter.\n", 0x304);
        }
        if (slot.owner_28) slot.owner_28->voiceBits_14[victim / 32] &= ~(1u << (victim & 31));
        if (slot.callback_2C) slot.callback_2C(&slot, slot.owner_28, kVoiceStolen);
        const bool keepContext = !ctx;
        if (!ctx) ctx = slot.context_60;
        FreeVoice(victim, keepContext);
        voice = victim;
    }

    if (g_freeVoicesByType[type] == 0) {
        Report("%s(%d) : Mismanaged voice type count.\n", 0x32F);
        Report("%s(%d) : Invalid parameter.\n", 0x330);
    }
    --g_freeVoicesByType[type];

    VoiceSlot& slot = Slots()[voice];
    slot.inUse_10 = 2;  // allocated, not started
    slot.startTick_14 = GetTick();
    slot.field_8 = req.priority;
    slot.field_9 = priority;
    slot.volume_C = req.weight;
    slot.group_A = static_cast<int8_t>(req.group);
    slot.owner_28 = req.owner;
    slot.callback_2C = req.callback;
    slot.dataType_B = static_cast<int8_t>(type);
    const uint32_t groupFlags = voice::g_groupFlags[req.group];
    slot.field_18 = static_cast<int32_t>(req.flags | ((groupFlags & 1) ? 0x20 : 0) | ((groupFlags & 4) ? 0x40 : 0));
    slot.field_1C = req.outputDest == -2 ? voice::GroupParam(req.group) : req.outputDest;
    slot.pitchBase_30 = req.level;
    slot.pan_38 = req.pan;
    slot.width_40 = req.width;
    slot.gain_50[0] = slot.gain_50[1] = slot.gain_50[2] = 1.0f;
    slot.bendUpRange_20 = req.bendUp;
    slot.bendDownRange_24 = req.bendDown;
    slot.context_60 = ctx;
    if (req.owner) req.owner->voiceBits_14[voice / 32] |= 1u << (voice & 31);

    const auto* taps = req.owner ? reinterpret_cast<const VoiceTapSource*>(&req.owner->positional_168) : nullptr;
    SynthSetVoiceData(ctx, req.dataOffset, req.size, static_cast<uint32_t>(type), req.header, req.loopAddress,
                      req.quality, static_cast<uint32_t>(slot.field_18), static_cast<int8_t>(slot.field_1C), taps,
                      req.surround, req.speakerCodes);
    r8::ApiSynthUnlock();
    return voice;
}

void SetVoiceSource(int32_t voice, void* bank, const uint8_t* grain) {
    Slots()[voice].bank_5C = bank;
    Slots()[voice].grain_64 = grain;
}
void SetVoiceGains(int32_t voice, float a, float b, float c) {
    float* g = Slots()[voice].gain_50;
    g[0] = a;
    g[1] = b;
    g[2] = c;
}

// @func 0x006F0598 SynthSetVoiceParams
// Applies a sound's parameter block to a voice: the filters and distortion it carries
// (mask bits 0-3 and 8 filters, bit 4 distortion) and, when it carries sends or levels
// (bits 5, 7, 9), the mix through SynthSetVoiceMix. Without a block every filter and the
// distortion are cleared.
void SynthSetVoiceParams(SynthVoiceContext* ctx, float volume, float spreadScale, float levelScale, float sendScale,
                         const VoiceMixParams* params, uint32_t flags) {
    if (!ctx) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src\\common\\boomrang\\snd_synth_interface.cpp", 0xFBF);
        return;
    }
    // NOTE: the synth context doubles as the sampler voice; the parameter block is read
    // through its effect-override view.
    auto* voice = reinterpret_cast<r16::SamplerVoice*>(ctx);
    auto writeDistortion = [voice](int32_t mode, float a, float b) {
        static constexpr uint32_t kDistortionId = 0x03011E0D;  // iSampler::kMID_DISTORTION
        mod::ModuleHost* host = voice->filterHost_70 ? voice->filterHost_70 : voice->host_6C;
        void* data = nullptr;
        const int32_t rc = mod::ReserveModuleParams(host, &kDistortionId, &data);
        if (rc != 0)
            std::printf("voice->LockModuleParams(iSampler::kMID_DISTORTION, &pparams) failed (returned %i)\n", rc);
        if (!data) return;
        struct Distortion { int32_t mode; float a, b; };
        *static_cast<Distortion*>(data) = {mode, a, b};
        mod::MarkModuleChanged(host, kDistortionId);
    };
    if (!params) {
        for (uint32_t i = 0; i < 5; ++i) {
            r16::FilterParams off{};
            r16::SetVoiceFilter(voice, i, &off);
        }
        writeDistortion(0, 0.0f, 0.0f);
        return;
    }
    const auto* fx = reinterpret_cast<const r16::VoiceEffectOverrides*>(params);
    const uint32_t mask = fx->mask_0;
    for (uint32_t i = 0; i < 4; ++i)
        if (mask & (1u << i)) r16::SetVoiceFilter(voice, i, const_cast<r16::FilterParams*>(&fx->filters_4[i]));
    if (mask & 0x10) writeDistortion(fx->distortionMode_4C, fx->distortionA_44, fx->distortionB_48);
    if (mask & 0x100) r16::SetVoiceFilter(voice, 4, const_cast<r16::FilterParams*>(&fx->filter4_6C));
    if (mask & 0x2A0) SynthSetVoiceMix(ctx, volume, spreadScale, levelScale, sendScale, params, flags);
}

// @func 0x006FE4F0 ApplyStreamPlayParams
void ApplyStreamPlayParams(SoundInstance* handlerInstance, const StreamPlayParams& params,
                           const r16::SamplerEnvelope& envelope) {
    auto* handler = reinterpret_cast<r13::StreamHandler*>(handlerInstance);
    r13::Stream* stream = handler->ownerStream_23C;
    if (!stream || stream->field_1E94 < 0) return;
    SoundInstance* streamInstance = &stream->handlers_6A8->instance_0;
    stream->mode_1ED0 |= params.streamMode_1D8;
    stream->effects_1EE0 = params.effects_1FC;
    stream->bank_1EE4 = params.owner_0->bank_240;
    streamInstance->group_10 = params.group_2C;
    stream->owner_1ED8 = params.owner_0;

    for (int32_t v = hand::FindNextOwnedVoice(handlerInstance, 0); v >= 0;
         v = hand::FindNextOwnedVoice(handlerInstance, v + 1)) {
        VoiceSlot& slot = Slots()[v];
        slot.pitchBase_30 = params.pitch_1E0;
        slot.pan_38 = params.pan_1E4;
        slot.field_8 = params.priority_2D;
        slot.volume_C = params.volume_30;
        if (const StreamSoundRecord* sound = params.sound_1F4) {
            slot.gain_50[0] = (sound->flags_E & 0x4000) ? sound->level_24 : 1.0f;
            slot.gain_50[1] = (sound->flags_E & 0x8000) ? sound->level_28 : 1.0f;
            slot.gain_50[2] = (sound->flags_E & 0x8000) ? sound->level_2C : 1.0f;
            slot.bendDownRange_24 = static_cast<uint32_t>(sound->bendDown_8 * 128);
            slot.bendUpRange_20 = static_cast<uint32_t>(sound->bendUp_9 * 128);
        }
    }

    stream->priority_6B3 = params.priority_2D;
    stream->volume_1ED4 = params.volume_30;
    stream->paramFlag8_6B5 = (params.flags_28 & 8) != 0;
    if (params.flags_28 & 2) stream->mode_1ED0 |= 1;
    if (params.flags_28 & 8) streamInstance->flags_4 |= 0x40000;
    std::memcpy(&stream->transitionMode_1EAC, params.extra_1F8 + 0x10, 5 * sizeof(uint32_t));
    std::memcpy(&stream->transitionFlags_1EA0, params.extra_1F8 + 4, 3 * sizeof(uint32_t));
    if (stream->transitionPeriod_1EA8 == 0) stream->transitionPeriod_1EA8 = 1;

    r16::SetSamplerEnvelope(reinterpret_cast<r16::SamplerVoice*>(Slots()[stream->field_1E94].context_60), envelope);
    if (params.effects_1FC) ApplyVoiceEffectsApi(stream->field_1E94, params.effects_1FC, streamInstance);
    voice::QueueUpdateA(streamInstance);
    voice::QueueUpdateB(streamInstance);
    voice::QueuePitchUpdate(streamInstance);
}

// @func 0x006FE86C ApplyStreamPlayParamsToChildren
// ApplyStreamPlayParams on every descendant of `handler` (depth first).
void ApplyStreamPlayParamsToChildren(SoundInstance* handler, const StreamPlayParams& params,
                                     const r16::SamplerEnvelope& envelope) {
    for (SoundInstance* child = handler->firstChild_22C; child; child = child->nextSibling_230) {
        ApplyStreamPlayParams(child, params, envelope);
        if (child->firstChild_22C) ApplyStreamPlayParamsToChildren(child, params, envelope);
    }
}

// @func 0x006FE8F0 ReapplyStreamGrain
void ReapplyStreamGrain(uint32_t handle, SoundInstance* owner, const snd::GrainList* list) {
    r13::StreamHandler* handler = r13::StreamHandlerFromHandle(handle);
    if (!handler || !handler->topOfTree_245 || !handler->stream_57C) return;
    r13::Stream* stream = handler->stream_57C;
    const uint8_t* grain = stream->grain_1EDC;
    const auto& envelope = reinterpret_cast<const r16::SamplerEnvelope&>(stream->settings_1E20);
    StreamPlayParams params;
    grain::BuildStreamPlayParams(owner, list, grain, &params);
    // NOTE: the handler is the same object streaminst::StreamInstance views.
    streaminst::ApplyChannelParamsToStream(reinterpret_cast<streaminst::StreamInstance*>(handler),
                                           &params.channels_38, stream->numChannels_1E79);
    ApplyStreamPlayParams(&handler->instance_0, params, envelope);
    ApplyStreamPlayParamsToChildren(&handler->instance_0, params, envelope);
}

namespace {

const char* const kScreamFile = "src/common/snd_stream_scream.cpp";

// The request's file token and start parameters (the PS3 request holds them inline at +8
// and +0x28; the port builds them from the named fields).
r26::FileToken GrainFileToken(const StreamPlayParams& p) {
    r26::FileToken token{};
    token.path_0 = p.path_8;
    token.fileOps_4 = nullptr;  // field_C: always the current file interface
    token.flags_8 = p.deferred_10;
    token.field_C = p.field_14;
    token.timeOffset_18 = 0.0f;  // cleared by the plugin entry before any start
    token.context_1C = static_cast<int32_t>(p.ownerField8_24);
    return token;
}
r26::StreamStartParams GrainStartParams(const StreamPlayParams& p) {
    r26::StreamStartParams start{};
    start.stream.flags_0 = p.flags_28;
    start.stream.group_4 = p.group_2C;
    start.stream.priority_5 = p.priority_2D;
    start.stream.volume_8 = p.volume_30;
    start.stream.mixFlags_10 = p.channels_38.flags_0;
    for (int i = 0; i < 16; ++i) {
        start.stream.trackVolumes_14[i] = p.channels_38.volume_4[i];
        start.stream.trackPans_54[i] = static_cast<int32_t>(p.channels_38.azimuth_44[i]);
        start.stream.trackSends_94[i] = static_cast<int32_t>(p.channels_38.elevation_84[i]);
    }
    start.sound.field_0 = p.field_FC;
    start.sound.mask = p.field_100;
    start.sound.volume = p.ownerVolume_10C;
    start.sound.field_14 = p.ownerField12C_110;
    start.sound.field_18 = p.ownerField13C_114;
    start.sound.positional = p.positional_124;
    return start;
}

// Binds a stream sound to the grain that started it: effect block, stream mode bits, the
// owner's bank and the owner's tree values on the stream handler.
void BindStreamToGrain(r13::Stream* stream, const StreamPlayParams& p) {
    SoundInstance* owner = p.owner_0;
    SoundInstance* handler = &stream->handlers_6A8->instance_0;
    stream->effects_1EE0 = p.effects_1FC;
    stream->mode_1ED0 |= p.streamMode_1D8;
    stream->bank_1EE4 = owner ? owner->bank_240 : nullptr;
    handler->baseVolume_11C = p.volume_1E8;
    handler->userData_130 = static_cast<uint32_t>(p.azimuth_1EC);
    handler->field_128 = owner ? owner->field_128 : 1.0f;
    handler->field_138 = owner ? owner->field_138 : 0;
    handler->field_160 = owner ? owner->field_160 : 0.0f;
    handler->field_150 = owner ? owner->field_150 : 0;
    stream->owner_1ED8 = owner;
    stream->grain_1EDC = p.grain_4;
}

void SetOwnerStreamRoot(SoundInstance* owner, SoundInstance* root) {
    // NOTE: streamChild_248's first word is the root's handle, which the multitrack grains read.
    if (owner) owner->streamChild_248 = reinterpret_cast<void* const*>(root);
}

// The running child stream of the grain's owner; logs and returns null when the request
// does not belong to it (other owner or bank).
r13::Stream* MatchingChildStream(const StreamPlayParams& p, const char* differentParent, int parentLine,
                                 const char* differentBank, int bankLine) {
    r13::Stream* stream = r13::StreamFromHandle(*reinterpret_cast<const uint32_t*>(p.streamChild_200));
    if (!stream) return nullptr;
    if (stream->owner_1ED8 != p.owner_0) {
        ErrorPrintf(differentParent, kScreamFile, parentLine);
        return nullptr;
    }
    if (stream->bank_1EE4 != p.owner_0->bank_240) {
        ErrorPrintf(differentBank, kScreamFile, bankLine);
        return nullptr;
    }
    return stream;
}

}  // namespace

// @func 0x006FDB38 StartGrainStreamFile
uint32_t StartGrainStreamFile(SoundInstance* owner, const uint8_t* grain, const StreamPlayParams& p) {
    const r26::FileToken token = GrainFileToken(p);
    const r26::StreamStartParams start = GrainStartParams(p);
    const uint32_t handle = r26::StreamPlayFile(&token, &start, p.userData_1F0);

    // Voice settings for the stream: record 10 (direct) or record 4 (checked copy).
    if (const auto* effects = reinterpret_cast<const small2::Chunk*>(p.effects_1FC)) {
        const small2::Chunk* direct = small2::FindChunk(effects, 10);
        const small2::Chunk* checked = small2::FindChunk(effects, 4);
        small3::VoiceStatus status{};
        if (direct) {
            small3::CopyVoiceStatus(*reinterpret_cast<const small3::VoiceSettings*>(direct), status);
            streamex::SetSettings(handle, reinterpret_cast<const r13::StreamSettings*>(&status));
        } else if (checked) {
            small3::CopyVoiceStatusChecked(*reinterpret_cast<const small3::VoiceParams*>(checked), status);
            streamex::SetSettings(handle, reinterpret_cast<const r13::StreamSettings*>(&status));
        }
    }
    r13::Stream* stream = r13::StreamFromHandle(handle);
    if (!stream) return handle;
    if (const StreamSoundRecord* sound = p.sound_1F4) {
        stream->bendUp_1E51 = static_cast<uint8_t>(sound->bendUp_9 << 7);
        stream->bendDown_1E50 = static_cast<uint8_t>(sound->bendDown_8 << 7);
        const int32_t level = r8::ResolveParam(reinterpret_cast<const r8::ParamOwner*>(owner), sound->volume_1);
        stream->field_1E4C = small3::ControllerCurve(static_cast<int8_t>(level), 0);
    }
    StreamPlayParams bound = p;
    bound.owner_0 = owner;
    bound.grain_4 = grain;
    BindStreamToGrain(stream, bound);
    SetOwnerStreamRoot(owner, hand::GetSoundInstance(handle));
    return handle;
}

// @func 0x006FDD8C StartGrainStream
uint32_t StartGrainStream(StreamPlayParams* params) {
    StreamPlayParams& p = *params;
    p.field_18 &= 0xFFFFFFFF00000000ull;  // NOTE: the token's time offset word (+0x20) is cleared
    const r26::FileToken token = GrainFileToken(p);
    const r26::StreamStartParams start = GrainStartParams(p);
    const uint32_t childHandle = p.streamChild_200 ? *reinterpret_cast<const uint32_t*>(p.streamChild_200) : 0;

    switch (p.field_1DC & 0xE) {
    case 2:
    case 6: {  // queue the file after the running child stream
        r13::Stream* stream = r13::StreamFromHandle(childHandle);
        if (!stream) {
            ErrorPrintf("%s(%d) : Stream grain no longer active for queueing.\n", kScreamFile, 0x68C);
            return 0;
        }
        stream = MatchingChildStream(p, "%s(%d) : Attempt to queue to streaming grain with different parent.\n",
                                     0x692, "%s(%d) : Attempt to queue to streaming grain with different blockID.\n",
                                     0x698);
        if (!stream) return 0;
        const uint32_t maxQueued = (p.field_1DC & 0xE) == 6 ? 7 : 0;
        if (r26::StreamQueueFileApi(childHandle, maxQueued, &token, &start) == childHandle) return 0;
        // The child had ended in the meantime and the queue call started a fresh stream.
        ErrorPrintf("%s(%d) : Queued stream grain started new stream.\n", kScreamFile, 0x6A0);
        BindStreamToGrain(stream, p);
        SetOwnerStreamRoot(p.owner_0, &stream->handlers_6A8->instance_0);
        return 0;
    }
    case 8: {  // synced transition to a new stream sound
        r26::StreamSyncParams sync{3, 0, 1};
        r26::StreamFadeParams fades{2, 0.0f, 1.0f, 0.25f, 0.0f};
        if (p.extra_1F8) {
            std::memcpy(&sync, p.extra_1F8 + 4, sizeof(sync));
            std::memcpy(&fades, p.extra_1F8 + 0x10, sizeof(fades));
        }
        uint32_t handle = 0;
        if (r13::StreamFromHandle(childHandle)) {
            r13::Stream* stream =
                MatchingChildStream(p, "%s(%d) : Attempt to transition to streaming grain with different parent.\n",
                                    0x6DE, "%s(%d) : Attempt to transition to streaming grain with different blockID.\n",
                                    0x6E4);
            if (!stream) return 0;
            if (stream->grain_1EDC == p.grain_4) {
                // Same grain again: drop a transition queued before.
                if (stream->queuedHandle_1E9C) {
                    r26::StopSoundHandle(stream->queuedHandle_1E9C, 1);
                    stream->queuedHandle_1E9C = 0;
                }
                return 0;
            }
            handle = r26::StreamQueueTransition(childHandle, &sync, &fades, &token, &start);
        } else {
            if (!(sync.flags_0 & 1)) return 0;
            handle = r26::StreamPlayFile(&token, &start, 0xFFFFFFFFu);
            if (r13::Stream* started = r13::StreamFromHandle(handle))
                SetOwnerStreamRoot(p.owner_0, &started->handlers_6A8->instance_0);
        }
        if (handle)
            if (r13::Stream* stream = r13::StreamFromHandle(handle)) BindStreamToGrain(stream, p);
        return handle;
    }
    default:
        return StartGrainStreamFile(p.owner_0, p.grain_4, p);
    }
}

int32_t g_streamVoicesStarted = 0;  // NOTE: synth state (0x00F8E958) +0x2C

namespace {

// The channel's buffer ring at Stream+8 in its three views.
small3::ClaimRing& ChannelClaims(r13::Stream* s) { return *reinterpret_cast<small3::ClaimRing*>(&s->channelTable_8); }
ms::LapCursors& ChannelLaps(r13::Stream* s) { return *reinterpret_cast<ms::LapCursors*>(&s->channelTable_8); }

// A speaker map word of an XVAG "cpan" entry: 0x8000 | code is a speaker code (kept with the
// high bits set), otherwise a pan angle.
uint32_t SpeakerWord(uint16_t v) { return (v & 0x8000) ? (0xFFFF0000u | v) : (v & 0x7FFFu); }

}  // namespace

// @func 0x006FEFD0 PlayStreamVoice
// Starts the synth voice of channel stream `channel` (index `channelIndex` of its root's
// file) on the first ready buffer of its ring: the stream's file record gives the codec,
// channels per sub-stream and speaker map; the voice takes the channel's priority, volume,
// mode, effects and the root's bend ranges and envelope. 0, or -0x6B (no data / no file
// record), -0x69 (unknown format), -0x71 (no voice).
int32_t PlayStreamVoice(r13::StreamHandler* handler, r13::Stream* channel, int32_t channelIndex) {
    r13::Stream* root = handler->stream_57C;
    small3::ClaimRing& claims = ChannelClaims(channel);
    ms::StreamManager& buffers = channel->manager_8;
    small2::FlagEntryTable& flags = channel->channelTable_8.flags;

    const int32_t slot = claims.TryClaimRead();
    if (slot < 0) {
        ErrorPrintf("%s(%d) ERROR No audio data available to start scream voice!\n", kScreamFile, 0x1F6);
        return -0x6B;
    }
    r13::StreamDesc* desc = root->desc_1E58;
    if (!desc || desc->magic_0 != r13::kStreamDescMagic) {
        ErrorPrintf("%s(%d) : ERROR sndsi_PlayStreamVoice failed! FileToken not allocated.\n", kScreamFile, 0x201);
        return -0x6B;
    }
    uint8_t* data = buffers.EntryData(slot);
    uint32_t size = static_cast<uint32_t>(buffers.EntryField04(slot));
    const int32_t channelsPerSub = desc->numChannels_17 / desc->field_16;
    const bool surround = channelsPerSub > 1 && !(handler->params_248.flags_0 & 0x20);

    // Speaker placement from the XVAG channel map (mono: pan word; 2 / 6 channels: the
    // speaker slots of the multichannel layout).
    uint32_t speakers[8] = {};
    if (desc->field_7C) {
        const uint16_t* map = &desc->channelMap_90[channelIndex * channelsPerSub];
        static constexpr int kStereoSlots[2] = {1, 6};
        static constexpr int kSurroundSlots[6] = {1, 6, 0, 7, 2, 5};
        if (channelsPerSub == 1) {
            speakers[0] = SpeakerWord(map[0]);
        } else if (channelsPerSub == 2) {
            for (int i = 0; i < 2; ++i) speakers[kStereoSlots[i]] = SpeakerWord(map[i]);
        } else if (channelsPerSub == 6) {
            for (int i = 0; i < 6; ++i) speakers[kSurroundSlots[i]] = SpeakerWord(map[i]);
        }
    }

    // Decoder format; XVAG MP3 also needs its "mpin" header (with this buffer's size).
    const uint8_t codec = desc->dataType_14;
    int32_t format = -1;
    uint32_t mpin[15] = {};
    const CompressedVoiceHeader* header = nullptr;
    if (codec >= 1 && codec <= 4) {
        format = small3::StreamFormatFor(codec, channelsPerSub);
    } else if (codec == 6) {
        std::memcpy(mpin, desc->mpin_18, sizeof(mpin));
        format = small3::StreamFormatFor(codec, static_cast<int32_t>(mpin[6]));
        if (size < mpin[13]) mpin[9] = 0;
        mpin[13] = size;
        header = reinterpret_cast<const CompressedVoiceHeader*>(mpin);
    } else {
        flags.ClearFlagB(slot);
        return -0x69;
    }
    if (format < 0) {
        ErrorPrintf("%s(%d) : ERROR sndsi_PlayStreamVoice failed! Unrecognized file type!\n", kScreamFile, 0x23D);
        return -0x69;
    }

    VoiceRequest req;
    req.group = channel->handlers_6A8->instance_0.group_10;
    req.priority = channel->priority_6B3;
    req.weight = channel->volume_1ED4;
    req.level = root->field_1E4C;
    req.pan = channelsPerSub == 1 ? static_cast<int32_t>(speakers[0]) : 0;
    req.width = channelsPerSub > 1 ? 360 : 0;
    req.surround = surround;
    req.speakerCodes = desc->field_7C ? speakers : nullptr;
    req.bendUp = uint32_t(int8_t(root->bendUp_1E51)) << 7;
    req.bendDown = uint32_t(int8_t(root->bendDown_1E50)) << 7;
    req.flags = channel->mode_1ED0;
    req.outputDest = static_cast<int32_t>(handler->instance_0.streamUserData_21C);
    req.dataOffset = voicemem::AddressOf(data);
    req.size = size;
    req.dataType = format;
    req.header = header;
    req.owner = &channel->handlers_6A8->instance_0;
    req.callback = reinterpret_cast<VoiceEventCallback>(&r13::StreamVoiceCallback);
    const int32_t voice = AllocateVoice(req);
    if (voice == -1) {
        if (reinterpret_cast<const small2::VoiceBitmap*>(&channel->handlers_6A8->instance_0.voiceBits_14)->Any())
            SilenceInstanceVoices(&channel->handlers_6A8->instance_0);
        flags.ClearFlagB(slot);
        ErrorPrintf("%s(%d) : ERROR sndsi_PlayStreamVoice failed! Could not allocate voice for type %d\n",
                    kScreamFile, 0x265, format);
        return -0x71;
    }
    ++g_streamVoicesStarted;

    if (handler->stream_57C == channel) {
        // The root tracks which file record is playing and where its buffers start.
        if (root->desc_1E58 != desc) {
            desc->samplesPlayed_2C8 = 0;
            desc->startPosition_2C0 = root->bufferPosition_1E18;
            root->desc_1E58 = desc;
        }
        root->bufferPosition_1E18 = static_cast<uint64_t>(buffers.GetSlot48(slot));
    }
    buffers.SetPerStream(0, slot);
    ChannelLaps(channel).AdvanceRead();

    // Output gains from the stream grain's sound record (unit gains without one).
    float gains[3] = {1.0f, 1.0f, 1.0f};
    if (channel->owner_1ED8 && channel->grain_1EDC) {
        const uint32_t offset = (uint32_t(channel->grain_1EDC[1]) << 16) | (uint32_t(channel->grain_1EDC[2]) << 8) |
                                channel->grain_1EDC[3];
        const auto* sound = reinterpret_cast<const StreamSoundRecord*>(
            static_cast<const uint8_t*>(BankSection34(static_cast<SoundBank*>(channel->owner_1ED8->bank_240))) +
            offset);
        if (sound->flags_E & 0x4000) gains[0] = sound->level_24;
        if (sound->flags_E & 0x8000) {
            gains[1] = sound->level_28;
            gains[2] = sound->level_2C;
        }
    }
    SetVoiceGains(voice, gains[0], gains[1], gains[2]);
    SetVoiceSource(voice, channel->bank_1EE4, channel->grain_1EDC);
    if (channel->effects_1EE0) ApplyVoiceEffectsApi(voice, channel->effects_1EE0, &channel->handlers_6A8->instance_0);
    StartVoiceWithEnvelope(voice, reinterpret_cast<const r16::SamplerEnvelope*>(&root->settings_1E20),
                           static_cast<float>(desc->sampleRate_58), &channel->handlers_6A8->instance_0);
    channel->field_1E94 = voice;
    channel->field_1E90 = 0;
    return 0;
}

uint32_t g_maxStreamTickUsec = 0;   // NOTE: synth state (0x00F8E958) +0x6C
int32_t g_streamsStoppedByTick = 0;  // NOTE: synth state +0x70
uint8_t g_streamRebuffering = 1;     // NOTE: synth state +0x239, rebuffer on underflow

namespace {

enum StreamTickState : uint8_t {
    kStreamStarting = 1,     // waiting for every channel's first buffer
    kStreamPlaying = 2,
    kStreamRebuffering = 3,  // paused until the rings refill
    kStreamStopping = 4,
    kStreamStopped = 5,
};

uint32_t TailHandle(r13::Stream* stream) {
    return small2::FindTerminatorOrTail(&stream->handlers_6A8->instance_0)->handle_0;
}
uint32_t MidiOwnerHandle(r13::Stream* stream) {
    return stream->owner_1ED8 ? stream->owner_1ED8->handle_0 : TailHandle(stream);
}
r8::StreamReader& Reader(r13::Stream* root) { return *reinterpret_cast<r8::StreamReader*>(&root->subStreamSet_6B8); }

// Buffers of the root's ring that are filled and not being written.
int32_t ReadyBuffers(r13::Stream* root) {
    return int32_t(ChannelLaps(root).LapsAhead()) - int32_t(ChannelClaims(root).CountWriteClaimedPending());
}

// Moves every finished synth buffer of the channel voices back to their rings and queues
// the next ready buffers. 0, or the error that stops the stream.
int32_t FeedStreamVoices(r13::Stream* root) {
    for (uint32_t ch = 0; ch < root->numChannels_1E79; ++ch) {
        r13::Stream* channel = root->channels_1DC8[ch];
        if (hand::FindNextOwnedVoice(&channel->handlers_6A8->instance_0, 0) < 0) return 1;  // voice ended
        const bool isRoot = channel == root;
        ms::StreamManager& buffers = channel->manager_8;
        if (channel->field_1E94 == -1) return -0x6B;
        SynthVoiceContext* ctx = Slots()[channel->field_1E94].context_60;
        if (!ctx) return -0x71;
        // Give back the buffers the sampler is done with.
        for (int32_t id; (id = SynthGetFreeVoiceBufferId(ctx)) >= 0;) {
            const int32_t slot = buffers.GetPerStream(id);
            if (slot >= 0) {
                buffers.SetPerStream(id, -1);
                if (channel->channelTable_8.flags.ClearFlagB(slot) == 0) {
                    channel->flag_6B1 = 0;
                    if (isRoot) {
                        // A file record whose buffers are all consumed is released.
                        r13::StreamDesc* desc = buffers.GetSlot40(slot);
                        if (root->desc_1E60 != desc) {
                            if (root->desc_1E60) {
                                root->subStreamSet_6B8.ring_0.AdvanceReserve();
                                root->desc_1E60->valid_12 = 0;
                                if (const int32_t error =
                                        r13::FreeMidiBuffer(reinterpret_cast<r13::MidiBufferUser*>(root->desc_1E60)))
                                    return error;
                            }
                            root->desc_1E60 = desc;
                        }
                    }
                }
            }
            // Queue the next ready buffer in its place.
            const int32_t next = ChannelClaims(channel).TryClaimRead();
            if (next < 0) break;
            const r13::StreamDesc* desc = buffers.GetSlot40(next);
            const uint32_t extra = desc->dataType_14 == 7 ? uint32_t(buffers.GetSlot4C(next))
                                                          : uint32_t(buffers.GetSlot48(next));
            if (!SynthQueueVoiceBuffer(ctx, buffers.EntryData(next), uint32_t(buffers.EntryField04(next)),
                                       uint32_t(buffers.GetSlot44(next)), extra)) {
                ErrorPrintf("%s(%d) : Failed to queue buffer to synth.\n", kScreamFile, 0x3DD);
                break;
            }
            if (isRoot) {
                r13::StreamDesc* queued = buffers.GetSlot40(next);
                if (root->desc_1E58 != queued) {
                    queued->samplesPlayed_2C8 = 0;
                    queued->startPosition_2C0 = root->bufferPosition_1E18;
                    root->desc_1E58 = queued;
                }
                root->bufferPosition_1E18 += uint64_t(uint32_t(buffers.GetSlot48(next)));
            }
            buffers.SetPerStream(id, next);
            ChannelLaps(channel).AdvanceRead();
        }
    }
    return 0;
}

// Advances the MIDI player by the samples played since the last update (sample rate of the
// handler) and fires the MIDI-synced actions.
void AdvanceStreamMidi(r13::StreamHandler* top, r13::StreamDesc* desc, int64_t played) {
    r13::Stream* stream = top->stream_57C;
    if (!(desc->flags_11 & 1)) {
        r26::RunQueuedTransition(stream, false);
        return;
    }
    const int64_t delta = played - int64_t(int32_t(desc->samplesPlayed_2C8));
    if (delta > 0) {
        stream->midiClock_1EE8.AddTime(uint64_t(delta) * 1000000000ull / top->field_580);
        stream->midiClock_1EE8.flags_54 |= stream->pendingEvents_1F50;
        stream->pendingEvents_1F50 = 0;
        r26::ApplyMidiSyncedAction(stream);
        r26::RunQueuedTransition(stream, true);
    } else {
        stream->midiClock_1EE8.AddTime(0);
    }
}

// Playing: feeds the voices, tracks the play position across file records and loops,
// drives the MIDI player and starts rebuffering on underflow. The next state.
uint8_t TickPlayingStream(r13::StreamHandler* handler, uint8_t state, int32_t* result) {
    r13::Stream* root = handler->stream_57C;
    if (root->numChannels_1E79 != 0) {
        const int32_t error = FeedStreamVoices(root);
        if (error != 0) {
            *result = 1;
            if (error < 0) ++g_streamsStoppedByTick;
            return kStreamStopping;
        }
    }
    r13::StreamDesc* playing = root->desc_1E5C;
    r13::StreamDesc* queued = root->desc_1E58;
    auto* top = reinterpret_cast<r13::StreamHandler*>(small2::FindLastBeforeTerminator(&root->handlers_6A8->instance_0));
    SynthVoiceContext* ctx = root->field_1E94 != -1 ? Slots()[root->field_1E94].context_60 : nullptr;
    if (!ctx) {
        if (r13::SubStreamOf(playing)->state_2DC == 0x1F) {
            misc::DispatchSynthEvent(int32_t(top->instance_0.handle_0), 6, playing->userContext_C, 0);
            r13::SubStreamOf(playing)->state_2DC = 0x20;
        }
    } else {
        const uint32_t length = SynthGetVoicePlaybackLength(ctx);
        root->field_1E88 += uint64_t(int64_t(int32_t(length - root->field_1E90)));
        root->field_1E90 = length;
        const uint64_t total = root->field_1E88;
        // The next file record takes over once its first sample has played.
        if (queued != playing && total >= queued->startPosition_2C0) {
            playing = queued;
            root->desc_1E5C = queued;
        }
        int64_t position = int64_t(total - playing->startPosition_2C0);
        if (position < 0) {
            position = 0;
        } else if (position >= int64_t(playing->totalSamples_68)) {
            const int32_t loops = int32_t(playing->field_2CC);
            if (loops >= 0 && int32_t(playing->field_2D4) >= loops) {
                // Played out: report the end once.
                position = playing->totalSamples_68;
                if (r13::SubStreamOf(playing)->state_2DC == 0x1F) {
                    misc::DispatchSynthEvent(int32_t(top->instance_0.handle_0), 6, playing->userContext_C, 0);
                    r13::SubStreamOf(playing)->state_2DC = 0x20;
                }
            } else {
                // Loop: the file starts again; the MIDI player finishes the old pass first.
                playing->startPosition_2C0 += playing->totalSamples_68;
                position -= playing->totalSamples_68;
                ++playing->field_2D4;
                r13::Stream* midiStream = top->stream_57C;
                if (playing->flags_11 & 1) {
                    r13::Stream* s = midiStream;
                    const int64_t rest = int64_t(playing->totalSamples_68) - int64_t(int32_t(playing->samplesPlayed_2C8));
                    if (rest > 0) {
                        s->midiClock_1EE8.AddTime(uint64_t(rest) * 1000000000ull / top->field_580);
                        s->pendingEvents_1F50 = s->midiClock_1EE8.flags_54 & ~0x40u;
                    } else {
                        s->midiClock_1EE8.AddTime(0);
                    }
                    s->midiClock_1EE8.Open(playing->midiBuffer_78, MidiOwnerHandle(s));
                    s->pendingEvents_1F50 |= s->midiClock_1EE8.flags_54;
                }
                misc::DispatchSynthEvent(int32_t(top->instance_0.handle_0), 5, playing->userContext_C, 0);
            }
        }
        AdvanceStreamMidi(top, playing, position);
        if (position > 0 && r13::SubStreamOf(playing)->state_2DC == 0x1E) {
            misc::DispatchSynthEvent(int32_t(top->instance_0.handle_0), 4, playing->userContext_C, 0);
            r13::SubStreamOf(playing)->state_2DC = 0x1F;
        }
        playing->samplesPlayed_2C8 = uint32_t(position);
    }

    // Underflow: pause the sound until the reader has refilled the ring.
    if (g_streamRebuffering && ReadyBuffers(root) <= 0 && !Reader(root).IsIdle()) {
        r13::StreamPauseSound(TailHandle(root));
        root->rebufferTicks_1E70 = 0;
        ErrorPrintf("[%d]: SndStreamEx: File I/O traffic causing underflow. Rebuffering...\n", GetTick());
        return kStreamRebuffering;
    }
    return state;
}

// Starting: once every channel has data, starts their voices, the MIDI player and a queued
// transition. The next state.
uint8_t TickStartingStream(r13::StreamHandler* handler, uint8_t state, int32_t* result) {
    r13::Stream* root = handler->stream_57C;
    if (!handler->flag_589) return state;
    for (uint32_t ch = 0; ch < root->numChannels_1E79; ++ch)
        if (!root->channels_1DC8[ch]->flag_6B1) return state;
    r13::StreamDesc* desc = root->desc_1E5C;
    misc::DispatchSynthEvent(int32_t(handler->instance_0.handle_0), 2, desc->userContext_C, 0);
    for (uint32_t ch = 0; ch < root->numChannels_1E79; ++ch) {
        r13::Stream* channel = root->channels_1DC8[ch];
        const int32_t error = PlayStreamVoice(handler, channel, int32_t(ch));
        if (error < 0) {
            ErrorPrintf("%s(%d) ERROR Could not start Scream voice, STOPPING, err = %d\n", kScreamFile, 0x41D, error);
            ++g_streamsStoppedByTick;
            *result = 1;
            return kStreamStopping;
        }
        channel->field_1E98 = GetTick();
    }
    if (root->paramFlag8_6B5) {
        small2::SetContext(root);
        root->paramFlag8_6B5 = 0;
    }
    if (desc->flags_11 & 1) {
        root->midiClock_1EE8.Open(desc->midiBuffer_78, MidiOwnerHandle(root));
        r26::ApplyMidiSyncedAction(root);
        r26::RunQueuedTransition(root, true);
    } else {
        r26::RunQueuedTransition(root, false);
    }
    return kStreamPlaying;
}

}  // namespace

// @func 0x006FF984 ProcessStreamTick
// snd_ProcessStreamTick, the stream handler type's poll: runs the stream state machine of
// a root stream handler (starting, playing, rebuffering, stopping). Non-zero once the sound
// has finished and should be stopped.
int32_t ProcessStreamTick(SoundInstance* instance) {
    auto* handler = reinterpret_cast<r13::StreamHandler*>(instance);
    const uint32_t start = GetTimeUsec32();
    if (!handler->topOfTree_245) return 0;
    if (!reinterpret_cast<const small::BusyWord240*>(&handler->busy_240)->IsBusy()) {
        ErrorPrintf("snd_ProcessStreamTick: topTreeNode not allocated!\n");
        return 1;
    }
    r13::Stream* root = handler->stream_57C;
    uint8_t state = handler->flag_584;
    int32_t result = 0;

    if (instance->flags_4 & 0xE) {
        // Paused (by the app or for rebuffering).
        if (state == kStreamRebuffering) {
            const bool idle = Reader(root).IsIdle();
            bool full = false;
            if (!idle) {
                const int32_t ready = ReadyBuffers(root);
                const auto count = int32_t(reinterpret_cast<const trivial::DirectCalls*>(&root->channelTable_8)->Fn00705258());
                full = ready > 0 && count == ready + int32_t(ChannelClaims(root).CountReadClaimedFree());
            }
            if (idle || full) {
                r13::StreamUnpauseSound(TailHandle(root));
                ErrorPrintf("[%d]: SndStreamEx: Rebuffering stopped. Continuing.\n", GetTick());
                state = kStreamPlaying;
            } else if (++root->rebufferTicks_1E70 > 0x960) {
                ErrorPrintf("[%d]: SndStreamEx: Gave up rebuffering. Just stop the sound.\n", GetTick());
                r26::StopSoundHandle(TailHandle(root), 1);
            } else if ((GetTick() & 0x3F) == 0) {
                ErrorPrintf("[%d]: SndStreamEx: Rebuffering....\n", GetTick());
            }
        }
    } else {
        switch (state) {
        case kStreamStopped:
            result = 1;
            break;
        case kStreamStopping:
            if (reinterpret_cast<const small::BusyWord240*>(&handler->busy_240)->IsBusy()) instance->flags_4 &= ~0xEu;
            state = kStreamStopped;
            result = 1;
            break;
        case kStreamRebuffering:
            ErrorPrintf("[%d]: snd_ProcessStreamTick: App unpaused while rebuffering!\n", GetTick());
            state = kStreamPlaying;
            break;
        case kStreamPlaying:
            state = TickPlayingStream(handler, state, &result);
            break;
        case kStreamStarting:
            state = TickStartingStream(handler, state, &result);
            break;
        default:
            ErrorPrintf("%s(%d) ERROR AUDIO snd_ProcessStreamTick unrecognized state = %d!\n", kScreamFile, 0x57A, state);
            ++g_streamsStoppedByTick;
            state = kStreamStopping;
            result = 1;
            break;
        }
    }
    g_maxStreamTickUsec = std::max(g_maxStreamTickUsec, GetTimeUsec32() - start);
    handler->flag_584 = state;
    return result;
}

uint32_t g_pitchUpdateAll = 0;  // NOTE: 0x011D86A0, refresh every voice's pitch once

// Per-tick voice refresh: marks the voices of sounds in groups whose volume changed, then
// for every in-use voice with a pending request re-sends its volume/mix, pan, pitch and
// parameter block, and clears the request bitmaps.
// @func 0x006EBFD8 UpdateVoiceOutputs
void UpdateVoiceOutputs() {
    r8::ApiSynthLock();
    const int words = voice::VoiceMaskWords();
    if (voice::g_groupVolumeDirty) {
        for (auto* s = reinterpret_cast<hand::SoundInstance*>(GetFirstHandler()); s; s = s->nextActive_224) {
            if (!(voice::g_groupVolumeDirty & ((1u << s->group_10) | 0x80000000u))) continue;
            r8::ApiSynthLock();
            for (int w = 0; w < words; ++w) voice::g_updateMaskA[w] |= s->voiceBits_14[w];
            r8::ApiSynthUnlock();
        }
        voice::g_groupVolumeDirty = 0;
    }
    VoiceSlot* slots = Slots();
    auto mixOf = [](const VoiceSlot& slot) {
        return slot.owner_28 ? reinterpret_cast<const VoiceMixParams*>(&slot.owner_28->positional_168) : nullptr;
    };
    for (int w = 0; w < words; ++w) {
        const int first = w * 32;
        const int last = std::min(first + 32, static_cast<int>(voice::g_voiceCount));
        auto pending = [&](const uint32_t* mask, int v) {
            return slots[v].inUse_10 && (mask[w] & (1u << (v - first)));
        };
        if (voice::g_updateMaskA[w]) {
            for (int v = first; v < last; ++v) {
                if (!pending(voice::g_updateMaskA, v)) continue;
                VoiceSlot& slot = slots[v];
                slot.mixVolume_34 = voice::VoiceEffectiveVolume(v);
                SynthSetVoiceMix(slot.context_60, slot.mixVolume_34, slot.gain_50[0], slot.gain_50[1], slot.gain_50[2],
                                 mixOf(slot), static_cast<uint32_t>(slot.field_18));
            }
        }
        if (voice::g_updateMaskB[w]) {
            for (int v = first; v < last; ++v) {
                if (!pending(voice::g_updateMaskB, v)) continue;
                VoiceSlot& slot = slots[v];
                ResolveVoicePan(v, &slot.panFlags_3C, &slot.panParam_44);
                const auto* source =
                    slot.owner_28 ? reinterpret_cast<const r16::PanSource*>(&slot.owner_28->positional_168) : nullptr;
                r16::SetVoicePan(reinterpret_cast<r16::PanVoice*>(slot.context_60),
                                 static_cast<uint32_t>(slot.panFlags_3C), static_cast<uint32_t>(slot.panParam_44),
                                 source);
            }
        }
        if (voice::g_pitchUpdateMask[w] || g_pitchUpdateAll) {
            for (int v = first; v < last; ++v) {
                if (!slots[v].inUse_10) continue;
                if (!(voice::g_pitchUpdateMask[w] & (1u << (v - first))) && !g_pitchUpdateAll) continue;
                VoiceSlot& slot = slots[v];
                slot.pitchRatio_4C = VoicePitchRatio(v);
                r16::SetSamplerPitch(reinterpret_cast<r16::SamplerVoice*>(slot.context_60), slot.pitchRatio_4C);
            }
        }
        if (voice::g_updateMaskD[w]) {
            for (int v = first; v < last; ++v) {
                if (!pending(voice::g_updateMaskD, v)) continue;
                VoiceSlot& slot = slots[v];
                SynthSetVoiceParams(slot.context_60, slot.mixVolume_34, slot.gain_50[0], slot.gain_50[1],
                                    slot.gain_50[2], mixOf(slot), static_cast<uint32_t>(slot.field_18));
            }
        }
        voice::g_updateMaskA[w] = voice::g_updateMaskB[w] = voice::g_pitchUpdateMask[w] = voice::g_updateMaskD[w] = 0;
    }
    g_pitchUpdateAll = 0;
    r8::ApiSynthUnlock();
}

// Runs the voice requests queued since the last tick: pause/unpause, then key-on,
// silence and key-off per voice, and clears the request bitmaps. Conflicting requests
// (pause + unpause, or key-on + silence + key-off) are reported first.
// @func 0x006EC6B4 FlushVoiceRequests
void FlushVoiceRequests() {
    r8::ApiSynthLock();
    const int words = voice::VoiceMaskWords();
    for (int w = 0; w < words; ++w) {
        if (voice::g_pauseVoiceMask[w] & voice::g_resumeVoiceMask[w]) {
            Report("%s(%d) : Invalid voice channel pending pause states.\n", 0xADF);
            Report("%s(%d) : Invalid parameter.\n", 0xAE0);
        }
        if (g_silenceMask[w] & g_waitingMask[w] & g_keyOffMask[w]) {
            Report("%s(%d) : Invalid voice channel pending key states.\n", 0xAE5);
            Report("%s(%d) : Invalid parameter.\n", 0xAE6);
        }
    }
    // NOTE: the synth contexts double as the r8 pause/unpause view.
    auto pauseView = [](SynthVoiceContext* ctx) { return reinterpret_cast<r8::VoiceContext*>(ctx); };
    VoiceSlot* slots = Slots();
    for (int w = 0; w < words; ++w) {
        const int first = w * 32;
        const int last = std::min(first + 32, static_cast<int>(voice::g_voiceCount));
        if (voice::g_pauseVoiceMask[w] || voice::g_resumeVoiceMask[w]) {
            for (int v = first; v < last; ++v) {
                const uint32_t bit = 1u << (v - first);
                if (voice::g_pauseVoiceMask[w] & bit) r8::SynthPauseVoice(pauseView(slots[v].context_60));
                else if (voice::g_resumeVoiceMask[w] & bit) r8::SynthUnpauseVoice(pauseView(slots[v].context_60));
            }
        }
        if (g_silenceMask[w] || g_waitingMask[w] || g_keyOffMask[w]) {
            for (int v = first; v < last; ++v) {
                const uint32_t bit = 1u << (v - first);
                VoiceSlot& slot = slots[v];
                if (g_waitingMask[w] & bit) {
                    if (!slot.inUse_10) {
                        Report("%s(%d) : Invalid voice channel.\n", 0xB0E);
                        Report("%s(%d) : Invalid parameter.\n", 0xB0F);
                    }
                    SynthKeyOnVoice(slot.context_60);
                    g_startedMask[w] &= ~bit;
                    g_playingMask[w] |= bit;
                } else if (g_silenceMask[w] & bit) {
                    if (slot.context_60) SynthSilenceVoice(slot.context_60);
                } else if (g_keyOffMask[w] & bit) {
                    if (!slot.inUse_10) {
                        Report("%s(%d) : Invalid voice channel.\n", 0xB20);
                        Report("%s(%d) : Invalid parameter.\n", 0xB21);
                    }
                    SynthKeyOffVoice(slot.context_60);
                    g_playingMask[w] &= ~bit;
                    g_startedMask[w] |= bit;
                }
            }
        }
        voice::g_pauseVoiceMask[w] = voice::g_resumeVoiceMask[w] = 0;
        g_silenceMask[w] = g_waitingMask[w] = g_keyOffMask[w] = 0;
    }
    r8::ApiSynthUnlock();
}

}  // namespace snd::valloc

namespace snd::valloc {

uint32_t g_voiceDataBase = 0;
r16::BrbSource* g_rackUnits[10] = {};
uint8_t g_voiceRoutingMode = 0;

namespace {

constexpr float kTwoPi = 6.2831855f;

// Defaults of an output stage: gains 1, every filter off ({0, 1, 300 Hz, 2}).
void ResetOutputStage(VoiceOutputParams& out) {
    out.field_0 = 0;
    out.gainA_4 = 1.0f;
    out.gainB_8 = 1.0f;
    for (r16::FilterParams& f : out.filters_C) f = {0, 1.0f, 300.0f, 2.0f};
}

// Routing bits from the voice flags: 0x20 sets bit 2; mono voices get bit 0x40 unless the
// flags carry 0x40; bits 0x30 follow the global routing mode.
uint32_t RoutingBits(uint32_t word, uint32_t voiceFlags, bool mono) {
    word = (voiceFlags & 0x20) ? (word | 2u) : (word & ~2u);
    word = (mono && !(voiceFlags & 0x40)) ? (word | 0x40u) : (word & ~0x40u);
    return (word & ~0x30u) | (g_voiceRoutingMode ? 0x30u : 0u);
}

void ClearRanges(AngleRange (&ranges)[4], float max) {
    for (AngleRange& r : ranges) r = {0.0f, max, {0, 0}};
}

mod::ModuleHost* HostOf(HwVoice* voice) { return reinterpret_cast<mod::ModuleHost*>(voice); }

int32_t MarkAllChanged(mod::ModuleHost* host) {
    small2::AtomicFlags10 flags{host->params_10};
    return flags.MarkChannels(0);
}

void* ReserveParams(mod::ModuleHost* host) {
    void* params = nullptr;
    if (const int32_t rc = r16::ReserveAllModuleParams(host, &params))
        std::printf("pv->LockPluginParams(&pparams) failed (returned %i)\n", rc);
    return params;
}

void FillSamplerParams(SamplerVoiceParams& p, uint32_t format, uint32_t samples, int32_t loopStart, uint32_t data,
                       uint32_t loopAddress, uint32_t size, uint32_t tapCount, uint32_t voiceFlags) {
    p.format_0 = static_cast<int32_t>(format);
    p.sampleCount_4 = samples;
    p.loopStart_8 = loopStart;
    p.loopEnd_C = samples;
    p.data_14 = data;
    p.field_10 = 0;
    p.loopData_1C = loopAddress ? loopAddress : data;
    p.field_18 = 0;
    p.size_20 = size;
    p.field_24 = 0;
    p.pitch_28 = 1.0f;
    p.envelope_2C.count_0 = 4;
    adsr::BuildEnvelopeFromSpu(0x80FF, 0xDFE0, &p.envelope_2C);

    VoiceOutputParams& out = p.output_70;
    ResetOutputStage(out);
    out.distortionMode_5C = 0;
    out.distortionA_60 = 0.0f;
    out.distortionB_64 = 0.0f;
    out.tapCount_6C = tapCount;
    out.field_68 = 0;
    out.field_70 = 0;
    out.routing_74 = RoutingBits(0, voiceFlags, true);
    ClearRanges(out.ranges_78, 0.0f);
    out.flag80_B8 = (voiceFlags & 0x80) ? 1 : 0;
}

}  // namespace

// @func 0x006F08F0 snd_SynthSetVoiceData
int32_t SynthSetVoiceData(SynthVoiceContext* ctx, uint32_t dataOffset, uint32_t size, uint32_t type,
                          const CompressedVoiceHeader* header, uint32_t loopAddress, int8_t quality,
                          uint32_t voiceFlags, int8_t outputDest, const VoiceTapSource* taps, bool surround,
                          const uint32_t* speakerCodes) {
    if (!ctx || !dataOffset || !size) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src\\common\\boomrang\\snd_synth_interface.cpp", 0x997);
        return 0;
    }
    uint32_t data = g_voiceDataBase + dataOffset;

    // Plugin class, sample count and loop start (in samples) by data type.
    uint32_t pluginType = type;
    uint32_t samples = 0;
    int32_t loopStart = -1;
    if (type == kVoicePcm16) {
        samples = size / 2;
        if (loopAddress) loopStart = static_cast<int32_t>(loopAddress - data) / 2;
    } else if (type == kVoiceAdpcm) {
        samples = (size >> 4) * 28;  // 16-byte frames of 28 samples
        if (loopAddress) loopStart = static_cast<int32_t>(loopAddress - data) / 16 * 28;
    } else if (type >= kVoiceMp3First && type <= kVoiceMp3Last) {
        if (!header) {
            // NOTE: the header leads the data in voice data memory.
            header = reinterpret_cast<const CompressedVoiceHeader*>(voicemem::Resolve(data).data);
            if (!header) return 0;
            size -= 0x80;
            data += 0x80;
        }
        pluginType = header->format_18 == 1 ? 2 : header->format_18 == 2 ? 3 : 4;
    } else {
        ErrorPrintf("SCREAM ERROR: THIS SYSTEM ONLY SUPPORTS ADPCM, MP3, AND PCMI16 VOICE DATA! (NOT %d)\n", type);
        return 0;
    }
    if (!g_rackUnits[pluginType]) {
        ErrorPrintf("snd_SynthSetVoiceData(): Synth not initialized to play voices of type %d!\n", pluginType);
        return 0;
    }

    mod::ModuleHost* host = HostOf(ctx->primary_6C);
    mod::ModuleHost* filterHost = ctx->secondary_70 ? HostOf(ctx->secondary_70) : nullptr;
    ctx->pad_28 = voiceFlags;

    // Route the voice output (through its filter host when it has one).
    if (static_cast<int8_t>(ctx->pad_69) != outputDest) {
        mod::ModuleHost* out = filterHost ? filterHost : host;
        if (outputDest == -1) {
            if (const int32_t rc = r16::ConnectPort(out, 1, reinterpret_cast<uintptr_t>(mod::g_masterHost)))
                std::printf("pcv->ConnectPort( brbPluginClass::OutputPort, s_masterVoicePrimary ) failed (returned %i)\n", rc);
        } else if (const int32_t rc = r16::ConnectPort(out, 1, reinterpret_cast<uintptr_t>(mod::g_busHosts[outputDest]))) {
            std::printf("pcv->ConnectPort( brbPluginClass::OutputPort, s_premasterVoices[voiceOutputDest] ) failed (returned %i)\n", rc);
        }
        ctx->pad_69 = static_cast<uint8_t>(outputDest);
    }

    for (int i = 0; i < 3; ++i) {
        ctx->sendDest_14[i] = 0;
        ctx->sendLevel_8[i] = 0.0f;
    }
    ctx->extraTaps_2C = (taps && (taps->flags_0 & 0x400)) ? taps->tapCount_80 : 0;
    const uint32_t tapCount = ctx->extraTaps_2C + 1;
    for (int i = 0; i < 3; ++i) {
        ctx->tapPan_30[i] = 0;
        ctx->tapElevationDeg_3C[i] = 0;
        ctx->tapLevel_48[i] = 0.0f;
        ctx->tapSpread_54[i] = 0.0f;
    }

    if (type < kVoiceMp3First) {
        auto* p = static_cast<SamplerVoiceParams*>(ReserveParams(host));
        FillSamplerParams(*p, type, samples, loopStart, data, loopAddress, size, tapCount, voiceFlags);
        if (const int32_t rc = MarkAllChanged(host))
            std::printf("pv->UnlockPluginParams( 0L ) failed (returned %i)\n", rc);
    } else {
        // Speaker angles of a surround voice, each in [0, 2pi).
        float angles[8] = {};
        const float* speakerAngles = nullptr;
        if (speakerCodes) {
            for (int i = 0; i < 8; ++i) {
                float a = r26::PanPositionAngle(speakerCodes[i]);
                while (a >= kTwoPi) a -= kTwoPi;
                angles[i] = a;
            }
            speakerAngles = angles;
        }

        auto* p = static_cast<Mp3VoiceParams*>(ReserveParams(host));
        p->frames_4 = data + header->dataOffset_30;
        p->field_0 = 0;
        p->field_C = 0;
        p->loopWord_8 = header->loopWord_34;
        p->loopWord_10 = loopAddress ? header->loopWord_34 : 0;
        p->field_14 = header->field_1C;
        p->field_18 = header->field_20;
        p->field_1C = header->field_24;
        p->field_28 = header->field_2C;
        p->format_20 = header->format_18;
        p->outputMode_24 = r26::g_currentPanRouting >= 11 ? 6 : 2;
        p->field_2C = 0;
        p->quality_30 = static_cast<float>(std::clamp<int32_t>(quality, 0, 99)) / 100.0f;
        p->pitch_34 = 1.0f;
        p->envelope_38.count_0 = 4;
        adsr::BuildEnvelopeFromSpu(0x80FF, 0xDFE0, &p->envelope_38);

        if (filterHost) {
            // The output stage lives in the separate filter host.
            if (const int32_t rc = MarkAllChanged(host))
                std::printf("pv->UnlockPluginParams( 0L ) failed (returned %i)\n", rc);
            if (auto* out = static_cast<VoiceOutputParams*>(ReserveParams(filterHost))) {
                ResetOutputStage(*out);
                out->field_BC = 0;
                out->field_C0 = 0xFF;
                out->distortionMode_5C = 0;
                out->distortionA_60 = 0.0f;
                out->distortionB_64 = 0.0f;
                out->tapCount_6C = 5;
                out->field_68 = 0;
                out->field_70 = 1;
                uint32_t routing = RoutingBits(0, voiceFlags, false);
                if (!surround) {
                    routing |= 0x10000;
                } else {
                    routing &= ~0x10000u;
                    if (speakerAngles) {
                        routing |= 0x1000;
                        std::copy(speakerAngles, speakerAngles + 7, out->speakerAngles_C4);
                    }
                }
                out->routing_74 = routing;
                ClearRanges(out->ranges_78, kTwoPi);
                out->flag80_B8 = (voiceFlags & 0x80) ? 1 : 0;
                if (const int32_t rc = r16::CommitModuleParams(filterHost, false, 0))
                    std::printf("psv->UnlockPluginParamsAndKeyOn( false ) failed (returned %i)\n", rc);
            }
        } else {
            VoiceOutputParams& out = p->output_7C;
            ResetOutputStage(out);
            const bool multichannel = header->channels_14 > 1;
            if (multichannel) out.field_C0 = 0xFF;
            out.field_BC = multichannel ? 0 : 2;
            out.distortionMode_5C = 0;
            out.distortionA_60 = 0.0f;
            out.distortionB_64 = 0.0f;
            out.field_68 = 0;
            out.tapCount_6C = multichannel ? header->channels_14 : tapCount;
            out.field_70 = 0;
            uint32_t routing = out.routing_74;
            if (surround && multichannel) {
                routing = (routing & ~0x10000u) | 0x1000u;
                if (speakerAngles) {
                    std::copy(speakerAngles, speakerAngles + 7, out.speakerAngles_C4);
                } else {
                    // Default stereo placement: left and right speaker angles only.
                    for (float& a : out.speakerAngles_C4) a = 0.0f;
                    out.speakerAngles_C4[1] = r26::PanPositionAngle(0x80000001u);
                    out.speakerAngles_C4[6] = r26::PanPositionAngle(0x80000002u);
                }
            } else {
                routing = (routing | 0x10000u) & ~0x1000u;
            }
            out.routing_74 = RoutingBits(routing, voiceFlags, header->channels_14 == 1);
            ClearRanges(out.ranges_78, 0.0f);
            out.flag80_B8 = (voiceFlags & 0x80) ? 1 : 0;
            if (const int32_t rc = MarkAllChanged(host))
                std::printf("pv->UnlockPluginParams( 0L ) failed (returned %i)\n", rc);
        }
    }

    ctx->submitFrame_64 = small2::GetGlobal11D8D54();
    SynthSetVoiceParams(ctx, 1.0f, 1.0f, 1.0f, 1.0f, nullptr, voiceFlags);
    ctx->bufferId_60 = 1;
    return 1;
}

}  // namespace snd::valloc
