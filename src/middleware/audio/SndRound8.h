// Sony audio round 8: api.cpp table lookup, signed-parameter resolution, the stream
// interleave-size check, and the voice-state block wrapper.
#pragma once

#include <cstdint>

#include "middleware/audio/MsRing.h"
#include "middleware/audio/SndBank.h"
#include "middleware/audio/SndSmall.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndThreads.h"

namespace snd::r8 {

// api.cpp: 16 registered handlers; index 16 means "none".
extern void* g_apiHandlers[16];  // 0x00F8DA84
void* GetApiHandler(uint32_t index);

// A sound parameter byte: >= 0 is a literal; -1..-4 read one of the owner's four
// registers, -6..-69 read a global register, and -5 or below -69 picks a random 0..127.
// Negative results clamp to 0.
struct ParamOwner {
    uint8_t pad[0x163];
    int8_t registers_163[5];  // index 1..4 used
};
extern int8_t g_globalRegisters[0x46];  // 0x011B1452
int32_t ResolveParam(const ParamOwner* owner, int8_t value);

// Stream interleave check: block size * block count must fit the configured maximum.
extern uint32_t g_maxInterleaveSize;  // stream config +0xA4
extern const char* g_streamName;
struct StreamLayout {
    uint8_t pad[0x5C];
    uint32_t blockSize_5C;
    uint32_t blockCount_60;
};
int32_t CheckInterleaveSize(const StreamLayout* layout);  // 0 or -0x6D

// Voice record: state block at +0 plus the owner word at +0x1290.
extern bool g_voiceStateDirty;  // 0x00F8EDE0
struct VoiceRecord {
    small2::StateBlock40C state;
    uint8_t pad[0x1290 - sizeof(small2::StateBlock40C)];
    uint32_t owner_1290;
    int Init(uint32_t owner, uint32_t a, uint32_t b);
};


// Public API forwards.
uint32_t GetGlobalWord();      // NOTE: purpose of the word unknown
bool ApiSynthTryLock();
void ApiSynthLock();
void ApiSynthUnlock();

// True when `bank` is in the loaded-bank chain starting at g_firstLoadedBank.
extern SoundBank* g_firstLoadedBank;  // 0x00F8E330
bool IsBankLoaded(const SoundBank* bank);

// snd_synth_interface.cpp voice pause / unpause.
struct VoiceContext {
    uint8_t pad[0x6C];
    union {
        small::FlagOwner* flags;
        small2::AtomicFlags10* ack;
    } voice_6C;
};
void SynthPauseVoice(VoiceContext* ctx);
void SynthUnpauseVoice(VoiceContext* ctx);

// MultiStream reader: idle when its request ring is empty, in state 11, with nothing pending.
struct StreamReader {
    ms::RingIndex requests;
    uint8_t pad[0x17AC - sizeof(ms::RingIndex)];
    uint32_t pending_17AC;
    int32_t state_17B0;
    bool IsIdle() const;
};


// Grain trace (enabled by g_traceGrains): "<tick>: handle <h>, grain <i>: <kind>".
extern bool g_traceGrains;  // 0x011D73C4
struct GrainState {
    uint32_t handle_0;
    uint8_t pad[0x232];
    int16_t grain_236;
};
int32_t TraceNullGrain(const GrainState* s);
int32_t TraceXrefGrain(const GrainState* s);

// The two MultiStream worker threads (stream state +0x1D0 and +0x200).
extern WorkerThread g_streamThreadA;  // +0x1D0
extern WorkerThread g_streamThreadB;  // +0x200
void StopStreamThreads();

void* GetVoiceOwnerChecked(int32_t voice);  // voices 0..31

}  // namespace snd::r8
