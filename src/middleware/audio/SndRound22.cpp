#include "middleware/audio/SndRound22.h"

#include <cmath>

namespace snd::r22 {

mod::ModuleHost* g_hostTable[kHostTableSize] = {};

// @func 0x006F4634 ConnectHostsByIndex
int32_t ConnectHostsByIndex(int32_t from, int32_t to) {
    return r16::ConnectPort(g_hostTable[from], 2, reinterpret_cast<uintptr_t>(g_hostTable[to]));
}

// TODO(0x00703460 StreamThreadAProc)
void StreamThreadAProc(WorkerThread* self) { self->running = 0; }
// TODO(0x00703540 StreamThreadBProc)
void StreamThreadBProc(WorkerThread* self) { self->running = 0; }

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
