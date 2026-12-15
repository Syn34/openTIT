// Sony audio (989snd / brb) helpers ported in round 22.
#pragma once

#include <cstdint>

#include "middleware/audio/SndRound16.h"
#include "middleware/audio/SndRound8.h"
#include "middleware/audio/SndThreads.h"

namespace snd::r13 { struct StreamHandler; }

namespace snd::r22 {

// Module hosts registered by index (NOTE: table at 0x00F8E8B8, filled at run time).
constexpr int kHostTableSize = 64;  // NOTE: size not known; large enough for the indices used
extern mod::ModuleHost* g_hostTable[kHostTableSize];

// Routes output port 2 of host `from` into the input of host `to` (both by table index).
int32_t ConnectHostsByIndex(int32_t from, int32_t to);

// MultiStream thread settings (the fields StartStreamThreads reads).
struct StreamThreadConfig {
    uint32_t field_0;
    int32_t priority_4;
    int32_t field_8;        // NOTE: second thread parameter (core / flags); not used on PC
    uint8_t pad_C[0x14];
    uint32_t stackSize_20;  // 0 selects 16 KB
};
// Starts the two MultiStream worker threads (A: file streaming, B: stream voices).
// Returns 0, or the error of the thread that failed (B is only started when A started).
int32_t StartStreamThreads(const StreamThreadConfig* config);
// One step of the stream request queue; non-zero while more requests are pending.
int32_t ServiceStreamRequest();
// Feeds one root stream handler; negative on error.
int32_t UpdateStreamHandler(r13::StreamHandler* handler);
void StreamThreadAProc(WorkerThread* self);
void StreamThreadBProc(WorkerThread* self);

// The audio library's own float math copies (989snd links its own libm build).
// Infinities and NaN give NaN, as in the original's domain-error path.
float TanF(float x);
float CosF(float x);

}  // namespace snd::r22
