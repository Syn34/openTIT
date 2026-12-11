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

}  // namespace snd::synth
