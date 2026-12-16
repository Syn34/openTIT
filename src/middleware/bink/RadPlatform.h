// RAD Game Tools platform layer used by Bink (atomics, semaphores, mutexes, threads,
// I/O buffer lists). The PS3 build wraps lv2 syscalls; this port uses the C++ runtime.
#pragma once

#include <cstdint>
#include <memory>

namespace bink::rad {

// ---- atomics ---------------------------------------------------------------
void MemoryBarrier();
uint64_t AtomicLoad64(const volatile uint64_t* value);
uint32_t AtomicCompareExchange32(volatile uint32_t* dest, uint32_t exchange, uint32_t comparand);
uint64_t AtomicCompareExchange64(volatile uint64_t* dest, uint64_t exchange, uint64_t comparand);
uint32_t AtomicAdd32(volatile uint32_t* dest, uint32_t addend);  // returns the old value
uint64_t AtomicAdd64(volatile uint64_t* dest, uint64_t addend);  // returns the old value

// ---- scheduling ------------------------------------------------------------
void YieldThread();
void SleepMs(int32_t ms);  // 0 yields

// ---- semaphores and mutexes ------------------------------------------------
// Timeouts are in milliseconds: -1 waits forever, 0 only polls.
struct SemaphoreImpl;
struct MutexImpl;

struct Semaphore {
    Semaphore();
    ~Semaphore();
    std::unique_ptr<SemaphoreImpl> impl;
};

struct Mutex {
    Mutex();
    ~Mutex();
    std::unique_ptr<MutexImpl> impl;
};

bool SemaphoreCreate(Semaphore* sem, int32_t initialCount, int32_t maxCount);
void SemaphoreDestroy(Semaphore* sem);
bool SemaphoreWait(Semaphore* sem, int32_t timeoutMs);
void SemaphorePost(Semaphore* sem, int32_t count);

bool MutexCreate(Mutex* mutex);
void MutexDestroy(Mutex* mutex);
void MutexLock(Mutex* mutex);
bool MutexLockTimeout(Mutex* mutex, int32_t timeoutMs);
void MutexUnlock(Mutex* mutex);

// ---- threads -----------------------------------------------------------------
struct ThreadImpl;
struct Thread {
    Thread();
    ~Thread();
    std::unique_ptr<ThreadImpl> impl;
};

using ThreadFn = int32_t (*)(void* arg);
// Starts `fn(arg)` on a new thread. `priority` is relative to normal (-2 lowest .. +20
// highest); `name` is for debuggers.
bool ThreadCreate(Thread* thread, ThreadFn fn, void* arg, int32_t priority, const char* name);
// Changes a running thread's priority (same scale as ThreadCreate).
bool ThreadSetPriority(Thread* thread, int32_t priority);

// Waits for the thread to finish. Returns false on timeout; on success stores the thread's
// exit code (when exitCode is non-null). The exit code is cached so it can be queried again.
bool ThreadWaitDone(Thread* thread, int32_t timeoutMs, int32_t* exitCode);
// Releases the thread handle (a thread still running is detached).
void ThreadClose(Thread* thread);

// Spin-wait hint for busy loops.
void SpinPause();

// ---- I/O buffer list ---------------------------------------------------------
// Collects (buffer, size) pairs for one batched read. Sizes are rounded to 32 bytes and padded
// so consecutive buffers start in different 32-byte slots of a 1 KB window (cache staggering).
struct IoBufferList {
    void** buffers = nullptr;
    void** buffersBegin = nullptr;
    uint32_t* sizes = nullptr;
    uint32_t* sizesBegin = nullptr;
    uint32_t totalBytes = 0;
    int32_t count = 0;
    int32_t capacity = 0;
};

// `storage` must hold 2 * capacity pointer-sized slots.
void IoBufferListInit(IoBufferList* list, void** storage, int32_t capacity);
void IoBufferListAdd(IoBufferList* list, void* buffer, uint32_t size);
uint32_t IoBufferListTotal(const IoBufferList* list);
// Makes one allocation of `baseBytes` (rounded to 32) plus every buffer listed, stores each
// buffer's address through its slot (the list holds void** slots) and empties the list.
// Returns the block (its first baseBytes belong to the caller); null when out of memory.
void* IoBufferListAllocate(IoBufferList* list, uint32_t baseBytes);

}  // namespace bink::rad
