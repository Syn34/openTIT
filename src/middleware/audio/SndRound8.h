// Sony audio round 8: api.cpp table lookup, signed-parameter resolution, the stream
// interleave-size check, and the voice-state block wrapper.
#pragma once

#include <cstdint>

#include "middleware/audio/MsRing.h"
#include "middleware/audio/SndBank.h"
#include "middleware/audio/SndSmall.h"
#include "middleware/audio/SndSmall2.h"
#include "middleware/audio/SndThreads.h"

namespace snd::valloc { struct SynthVoiceContext; }
namespace snd::hand { struct SoundInstance; }
namespace snd::r13 { struct Stream; struct StreamDesc; }

namespace snd::r8 {

// api.cpp: 16 registered handlers; index 16 means "none".
extern void* g_apiHandlers[16];  // 0x00F8DA84
void* GetApiHandler(uint32_t index);

// A sound parameter byte: >= 0 is a literal; -1..-4 read one of the owner's four
// registers, -6..-69 read a global register, and -5 or below -69 picks a random 0..127.
// Negative results clamp to 0.
int32_t ResolveParam(const hand::SoundInstance* owner, int8_t value);

// Stream interleave check: block size * block count must fit the configured maximum.
extern uint32_t g_maxInterleaveSize;  // stream config +0xA4
extern const char* g_streamName;
int32_t CheckInterleaveSize(const r13::StreamDesc& file);  // 0 or -0x6D



// Public API forwards.
uint32_t GetGlobalWord();      // NOTE: purpose of the word unknown
bool ApiSynthTryLock();
void ApiSynthLock();
void ApiSynthUnlock();

// True when `bank` is in the loaded-bank chain starting at g_firstLoadedBank.
extern SoundBank* g_firstLoadedBank;  // 0x00F8E330
bool IsBankLoaded(const SoundBank* bank);

// snd_synth_interface.cpp voice pause / unpause.
void SynthPauseVoice(valloc::SynthVoiceContext* ctx);
void SynthUnpauseVoice(valloc::SynthVoiceContext* ctx);

// MultiStream reader: idle when its request ring is empty, in state 11, with nothing pending.
bool IsFilePlayerIdle(const r13::Stream& root);


// Grain trace (enabled by g_traceGrains): "<tick>: handle <h>, grain <i>: <kind>".
extern bool g_traceGrains;  // 0x011D73C4
int32_t TraceNullGrain(const hand::SoundInstance* s);
int32_t TraceXrefGrain(const hand::SoundInstance* s);

// The two MultiStream worker threads (stream state +0x1D0 and +0x200).
extern WorkerThread g_streamThreadA;  // +0x1D0
extern WorkerThread g_streamThreadB;  // +0x200
void StopStreamThreads();

int32_t GetGroupActiveCountChecked(int32_t group);  // groups 0..31

}  // namespace snd::r8
