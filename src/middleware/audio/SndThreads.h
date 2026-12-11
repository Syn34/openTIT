// SCREAM (989snd) OS glue: the fixed pool of named mutexes, the signalled worker thread
// used by MultiStream's "snd_stream_parsing_thread", and a microsecond clock read.
// On PS3 these wrap sys_lwmutex_*, sys_lwcond_* and sys_ppu_thread_*; the port uses the
// C++ standard library thread primitives.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

namespace snd {

// ---- Mutex pool (8 slots) ----
constexpr int kMutexPoolSize = 8;
constexpr int32_t kSndErrBusy = static_cast<int32_t>(0x8001000A);  // CELL_EBUSY

int32_t MutexCreate(const char* name);   // slot index, or -1 when full
void MutexDestroy(int32_t slot);
void MutexLock(int32_t slot);
int32_t MutexTryLock(int32_t slot);      // 0, or kSndErrBusy
void MutexUnlock(int32_t slot);

// ---- Signalled worker thread ----
struct WorkerThread {
    using Entry = void (*)(WorkerThread* self);

    int32_t failed = 0;     // set when a wait fails or the thread is being torn down
    int32_t running = 0;
    std::thread thread;
    std::mutex mutex;
    std::condition_variable cond;
    bool signalled = false;  // NOTE: port-only latch so a signal sent before the wait is not lost

    int32_t Start(int32_t priority, uint32_t stackSize, Entry entry);
    int32_t Stop();
    int32_t Signal();
    int32_t Wait(uint64_t timeoutUsec);  // 0 signalled, 1 timed out, -1 error
    void MarkExited();
};

uint32_t GetTimeUsec32();

struct UnimplementedInterface {
    virtual void Slot0();  // pure virtual in the original
};
extern UnimplementedInterface g_unimplementedInterface;
void InitUnimplementedInterface();

// The synth's own lock, one slot of the pool named "synth" (slot index at 0x011D8A94).
void SynthLockCreate();
void SynthLockDestroy();
void SynthLock();
void SynthUnlock();
bool SynthTryLock();

bool IsSoundSystemReady();

}  // namespace snd
