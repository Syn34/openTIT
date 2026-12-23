#include "middleware/audio/SndThreads.h"

#include <chrono>
#include <cstring>
#include <new>
#include <string>

#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndSmall2.h"
#include "crt/libc/Libc.h"
#include "platform/Platform.h"

namespace snd {

namespace {
struct PooledMutex {
    bool inUse = false;
    char name[8] = {};
    std::recursive_mutex mutex;
};
PooledMutex g_mutexPool[kMutexPoolSize];
bool g_mutexPoolReady = false;
}  // namespace

// @func 0x006F5DB8 MutexCreate
int32_t MutexCreate(const char* name) {
    if (!g_mutexPoolReady) {
        for (PooledMutex& m : g_mutexPool) m.inUse = false;
        g_mutexPoolReady = true;
    }
    for (int32_t i = 0; i < kMutexPoolSize; ++i) {
        PooledMutex& m = g_mutexPool[i];
        if (m.inUse) continue;
        std::strncpy(m.name, name ? name : "", sizeof m.name - 1);
        m.name[sizeof m.name - 1] = '\0';
        m.inUse = true;
        return i;
    }
    ErrorPrintf("SCREAM: couldn't create mutex %s\n", name);
    return -1;
}

// @func 0x006F5F18 MutexDestroy
void MutexDestroy(int32_t slot) {
    // The OS call can refuse while the mutex is held ("couldn't destroy mutex!"); a
    // std::recursive_mutex has no such check, so the slot is simply released.
    g_mutexPool[slot].inUse = false;
}

// @func 0x006F5FE0 MutexLock
// NOTE: the game installs its file callbacks before the sound system has made its
// mutexes; the OS call then fails without effect, so an unset slot is ignored.
void MutexLock(int32_t slot) {
    if (slot >= 0) g_mutexPool[slot].mutex.lock();
}

// @func 0x006F5F98 MutexTryLock
int32_t MutexTryLock(int32_t slot) { return slot >= 0 && g_mutexPool[slot].mutex.try_lock() ? 0 : kSndErrBusy; }

// @func 0x006F6038 MutexUnlock
void MutexUnlock(int32_t slot) {
    if (slot >= 0) g_mutexPool[slot].mutex.unlock();
}

// Creates the wake-up mutex/condition and a joinable thread ("snd_stream_parsing_thread")
// that runs `entry(this)`. On failure everything is torn down again and -1 is returned.
// @func 0x00703F10 WorkerThread::Start
int32_t WorkerThread::Start(int32_t priority, uint32_t stackSize, Entry entry) {
    (void)priority;    // the stream threads always run ahead of the game's
    (void)stackSize;
    failed = 0;
    signalled = false;
    try {
        thread = std::thread([this, entry] {
            plat::RaiseThreadPriority();
            entry(this);
        });
    } catch (...) {
        return -1;
    }
    running = 1;
    return 0;
}

// Asks the thread to finish (failed = 1 doubles as the quit flag), wakes it and joins it.
// @func 0x00703E5C WorkerThread::Stop
int32_t WorkerThread::Stop() {
    int32_t result = 0;
    if (running) {
        failed = 1;
        running = 0;
        Signal();
        if (thread.joinable()) {
            if (thread.get_id() == std::this_thread::get_id())
                result = -1;
            else
                thread.join();
        }
    }
    if (thread.joinable()) thread.detach();
    return result;
}

// @func 0x00703D20 WorkerThread::Signal
int32_t WorkerThread::Signal() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        signalled = true;
    }
    cond.notify_one();
    return 0;
}

// Sleeps until signalled or until `timeoutUsec` passes (0 = forever, as on the PS3).
// @func 0x00703D60 WorkerThread::Wait
int32_t WorkerThread::Wait(uint64_t timeoutUsec) {
    std::unique_lock<std::mutex> lock(mutex);
    if (timeoutUsec == 0) {
        cond.wait(lock, [this] { return signalled; });
    } else if (!cond.wait_for(lock, std::chrono::microseconds(timeoutUsec), [this] { return signalled; })) {
        return 1;
    }
    signalled = false;
    return 0;
}

// Called by the thread body just before it ends. NOTE: the original also exits the PPU
// thread here; on PC the entry function returns afterwards instead.
// @func 0x00703E2C WorkerThread::MarkExited
void WorkerThread::MarkExited() { running = 0; }

// TU static initializer: constructs the static interface object at 0x011D885C, whose
// only vtable slot (vtable 0x00B6B738) is the pure-virtual trap.
void UnimplementedInterface::Slot0() { crt::PureVirtualCalled(); }
UnimplementedInterface g_unimplementedInterface;
// @func 0x006F5AD4 InitUnimplementedInterface
void InitUnimplementedInterface() { new (&g_unimplementedInterface) UnimplementedInterface(); }

// @func 0x00704198 GetTimeUsec32
uint32_t GetTimeUsec32() { return static_cast<uint32_t>(plat::GetSystemTimeUsec()); }

static int32_t g_synthMutex = -1;

// @func 0x006F64C0 SynthLockCreate
void SynthLockCreate() { g_synthMutex = MutexCreate("synth"); }
// @func 0x006F64F8 SynthLockDestroy
void SynthLockDestroy() { MutexDestroy(g_synthMutex); }
// @func 0x006F6528 SynthLock
void SynthLock() { MutexLock(g_synthMutex); }
// @func 0x006F6558 SynthUnlock
void SynthUnlock() { MutexUnlock(g_synthMutex); }
// @func 0x006F6588 SynthTryLock
bool SynthTryLock() { return MutexTryLock(g_synthMutex) == 0; }

// @func 0x006ECDA0 IsSoundSystemReady
bool IsSoundSystemReady() { return small2::IsReadyAndNotBusy(); }

}  // namespace snd
