#include "middleware/audio/SndRound22.h"

#include <cmath>

#include "middleware/audio/SndRound13.h"
#include "middleware/audio/SndSynth.h"

namespace snd::r22 {

using synth::MySynthLock;
using synth::MySynthUnlock;

mod::ModuleHost* g_hostTable[kHostTableSize] = {};

// @func 0x006F4634 ConnectHostsByIndex
int32_t ConnectHostsByIndex(int32_t from, int32_t to) {
    return r16::ConnectPort(g_hostTable[from], 2, reinterpret_cast<uintptr_t>(g_hostTable[to]));
}

// Highest times (usec) one pass of each stream thread has taken, and the number of passes
// in which a stream handler update reported an error.
// NOTE: synth state (0x00F8E958) +0x64 / +0x68 / +0x70.
uint32_t g_maxStreamRequestPassUsec = 0;
uint32_t g_maxHandlerPassUsec = 0;
int32_t g_handlerPassErrors = 0;

// TODO(0x007030B0 ServiceStreamRequest)
int32_t ServiceStreamRequest() { return 0; }
// TODO(0x00701E28 UpdateStreamHandler)
int32_t UpdateStreamHandler(r13::StreamHandler*) { return 0; }

// Thread A: services queued stream requests under the synth lock until the queue is
// drained, then sleeps up to 50 ms (or until signalled).
// @func 0x00703460 StreamThreadAProc
void StreamThreadAProc(WorkerThread* self) {
    MySynthLock();
    while (self->failed == 0) {
        const uint32_t start = GetTimeUsec32();
        const int32_t more = ServiceStreamRequest();
        const uint32_t elapsed = GetTimeUsec32() - start;
        if (elapsed > g_maxStreamRequestPassUsec) g_maxStreamRequestPassUsec = elapsed;
        if (more == 0) {
            MySynthUnlock();
            self->Wait(50000);
            MySynthLock();
        }
    }
    MySynthUnlock();
    self->MarkExited();
}

// Thread B: every 5 ms, updates each root stream handler that is busy. The synth lock is
// briefly released after each update so other threads can get in.
// @func 0x00703540 StreamThreadBProc
void StreamThreadBProc(WorkerThread* self) {
    while (self->failed == 0) {
        MySynthLock();
        const uint32_t start = GetTimeUsec32();
        int32_t result = 0;
        for (uint32_t i = 0; i < r13::g_streamHandlerCount; ++i) {
            r13::StreamHandler* handler = &r13::g_streamHandlers[i];
            if (!handler->topOfTree_245) continue;
            if (handler->busy_240 == 0) continue;
            if (int32_t r = UpdateStreamHandler(handler)) result = r;
            MySynthUnlock();
            MySynthLock();
        }
        if (result < 0) ++g_handlerPassErrors;
        const uint32_t elapsed = GetTimeUsec32() - start;
        if (elapsed > g_maxHandlerPassUsec) g_maxHandlerPassUsec = elapsed;
        MySynthUnlock();
        self->Wait(5000);
    }
    self->MarkExited();
}

// @func 0x00701124 StartStreamThreads
int32_t StartStreamThreads(const StreamThreadConfig* config) {
    const uint32_t stackSize = config->stackSize_20 ? config->stackSize_20 : 0x4000;
    const int32_t err = r8::g_streamThreadA.Start(config->priority_4, stackSize, StreamThreadAProc);
    if (err != 0) return err;
    return r8::g_streamThreadB.Start(config->priority_4, stackSize, StreamThreadBProc);
}

// @func 0x00705F24 TanF
float TanF(float x) { return std::tan(x); }

// @func 0x007064C4 CosF
float CosF(float x) { return std::cos(x); }

}  // namespace snd::r22
