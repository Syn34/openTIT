// Boomrang synth interface helpers.
#include "middleware/audio/SndSynth.h"

#include <atomic>

#include "middleware/audio/SndLog.h"

namespace snd::synth {

namespace {

// Voice playback views used by the finished check.
struct VoicePlayState {
    std::atomic<uint32_t> flags_0;  // bit 0: playing
    uint8_t pad_4[0x24 - 4];
    int32_t position_24;
};
struct VoiceSource {
    uint8_t pad_0[0xC];
    float level_C;
    int32_t endPosition_10;
};
struct SynthVoice {
    uint8_t pad_0[0x10];
    VoiceSource* source_10;
    VoicePlayState* play_14;
};

struct LockCounters {
    int32_t locks_54 = 0;
    int32_t unlocks_58 = 0;
};
LockCounters g_lockCounters;  // members of the synth state at 0x00F8E958

}  // namespace

// @func 0x006EFD58 IsVoiceContextFinished
bool IsVoiceContextFinished(r8::VoiceContext* ctx) {
    if (!ctx) {
        ErrorPrintf("snd_SynthIsVoiceContextFinished(): %s(%d) : Invalid voice context!\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0x884);
        return false;
    }
    auto* voice = reinterpret_cast<SynthVoice*>(ctx->voice_6C.flags);
    if (!voice) return false;
    const bool playing = voice->play_14->flags_0.load(std::memory_order_acquire) & 1;
    if (voice->play_14->position_24 == voice->source_10->endPosition_10) return !playing;
    return !playing && voice->source_10->level_C >= 0.2f;
}

// @func 0x006EFF74 GetVoiceType
int32_t GetVoiceType(int32_t dataType) {
    switch (static_cast<uint32_t>(dataType)) {
        case 4: return 4;
        case 3: return 3;
        case 2:
        case 0x80000002u: return 2;
        case 0:
        case 0x80000001u: return 0;
        case 1:
        case 0x80000000u: return 1;
        default:
            ErrorPrintf("snd_SynthGetVoiceType(): Data type %d is not recognized by this synthesizer (BRB)!\n",
                        dataType);
            return -1;
    }
}

// @func 0x006F65C0 MySynthLock
void MySynthLock() {
    r8::ApiSynthLock();
    ++g_lockCounters.locks_54;
}

// @func 0x006F65F8 MySynthUnlock
void MySynthUnlock() {
    if (g_lockCounters.locks_54 - g_lockCounters.unlocks_58 <= 0)
        ErrorPrintf("ERROR: sndi_MySynthUnlock: Attempt to unlock when not locked!");
    ++g_lockCounters.unlocks_58;
    r8::ApiSynthUnlock();
}

// @func 0x006F2644 InitPositionalParams
void InitPositionalParams(PositionalParams* params) {
    if (!params) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src\\common\\boomrang\\snd_synth_interface.cpp", 0xE56);
        return;
    }
    *params = PositionalParams{};
    params->gain_68 = 1.0f;
    params->field_7C = 1.0f;
    for (float& f : params->floats_A8) f = 1.0f;
}

// @func 0x006F2814 MergePositionalParams
void MergePositionalParams(PositionalParams* dst, const PositionalParams* src) {
    if (!dst || !src) {
        ErrorPrintf("%s(%d) : Invalid parameter.\n", "src\\common\\boomrang\\snd_synth_interface.cpp", 0xE85);
        return;
    }
    const uint32_t mask = src->mask;
    dst->mask |= mask;
    auto take = [mask](uint32_t bit, auto& to, const auto& from) {
        if (mask & bit) to = from;
    };
    using P = PositionalParams;
    take(P::kVec0, dst->vec_4, src->vec_4);
    take(P::kVec1, dst->vec_14, src->vec_14);
    take(P::kVec2, dst->vec_24, src->vec_24);
    take(P::kVec3, dst->vec_34, src->vec_34);
    take(P::kPair, dst->pair_44, src->pair_44);
    take(P::kGain, dst->gain_68, src->gain_68);
    take(P::kVec4, dst->vec_6C, src->vec_6C);
    take(P::kFloat7C, dst->field_7C, src->field_7C);
    take(P::kTables, dst->field_80, src->field_80);
    for (int i = 0; i < 3; ++i) {
        take(P::kTables, dst->floats_9C[i], src->floats_9C[i]);
        take(P::kTables, dst->ints_84[i], src->ints_84[i]);
        take(P::kTables, dst->ints_90[i], src->ints_90[i]);
        take(P::kTables, dst->floats_A8[i], src->floats_A8[i]);
    }
    for (int i = 0; i < 3; ++i) {
        take(P::kFloats50, dst->floats_50[i], src->floats_50[i]);
        take(P::kInts5C, dst->ints_5C[i], src->ints_5C[i]);
    }
}

}  // namespace snd::synth
