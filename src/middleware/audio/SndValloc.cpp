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
using VoiceCallback = void (*)(VoiceSlot* slot, SoundInstance* owner, int32_t reason);
struct VoiceSlot {
    VoiceSlot* next_0;       // active-voice list link
    uint8_t pad_4[4];
    int8_t field_8;
    int8_t field_9;
    int8_t group_A;          // playing group, -1/out of range = none
    int8_t dataType_B;       // 0..4
    int32_t field_C;
    int32_t inUse_10;
    uint8_t pad_14[4];
    int32_t field_18;
    int32_t field_1C;
    int32_t field_20;
    int32_t field_24;
    SoundInstance* owner_28;
    VoiceCallback callback_2C;
    int32_t field_30;
    uint8_t pad_34[4];
    int32_t field_38;
    uint8_t pad_3C[4];
    int32_t field_40;
    uint8_t pad_44[4];
    int32_t field_48;
    uint8_t pad_4C[4];
    float gain_50[3];        // reset to 1.0
    int32_t field_5C;
    SynthVoiceContext* context_60;
    int32_t field_64;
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

// @func 0x0070DFA4 StopRack
void StopRack(void*, HwVoiceRack* rack, bool flag, uint32_t a, uint32_t b, uint32_t c) {
    for (uint32_t i = 0; i < rack->count_98; ++i) {
        if (!(rack->inUse_A4[i / 32] & (1u << (i % 32)))) continue;
        HwVoice* v = &rack->voices_90[i].voice;
        const bool playing = v->play_14->flags_0.load(std::memory_order_acquire) & 1;
        const float level = v->control_10->level_C;
        if ((playing || level < 0.2f) && level != 1.0e6f) HwVoiceRequestStop(v, true);
    }
    rack->field_44 = a;
    rack->field_4C = c;
    rack->field_48 = b;
    rack->flags_80.fetch_or(flag ? 6u : 2u);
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
    const auto address = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(buffer));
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

    ContextPool& pool = g_contextPools[ctx->pool_68];
    if (pool.count != pool.capacity) pool.items[pool.count++] = ctx;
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

}  // namespace snd::valloc
