// Boomrang synth interface helpers.
#include "middleware/audio/SndSynth.h"

#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndValloc.h"

namespace snd::synth {

namespace {

struct LockCounters {
    int32_t locks_54 = 0;
    int32_t unlocks_58 = 0;
};
LockCounters g_lockCounters;  // members of the synth state at 0x00F8E958

}  // namespace

// @func 0x006EFD58 IsVoiceContextFinished
bool IsVoiceContextFinished(valloc::SynthVoiceContext* ctx) {
    if (!ctx) {
        ErrorPrintf("snd_SynthIsVoiceContextFinished(): %s(%d) : Invalid voice context!\n",
                    "src\\common\\boomrang\\snd_synth_interface.cpp", 0x884);
        return false;
    }
    return ctx->primary_6C && valloc::HwVoiceFinished(ctx->primary_6C);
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
