#include "middleware/bink/RadPlatform.h"

#include "middleware/bink/Bink.h"  // Alloc

#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace bink::rad {

// ---- atomics ---------------------------------------------------------------
// NOTE: the volatile integers are reinterpreted as std::atomic of the same size, which is
// lock-free and layout-compatible on every supported PC target.

template <typename T>
static std::atomic<T>* AsAtomic(volatile T* p) {
    return reinterpret_cast<std::atomic<T>*>(const_cast<T*>(p));
}

// @func 0x007C1718 RadMemoryBarrier
void MemoryBarrier() { std::atomic_thread_fence(std::memory_order_seq_cst); }

// @func 0x007C1720 RadAtomicLoad64
uint64_t AtomicLoad64(const volatile uint64_t* value) {
    return AsAtomic(const_cast<volatile uint64_t*>(value))->load();
}

// @func 0x007C1728 RadAtomicCompareExchange32
uint32_t AtomicCompareExchange32(volatile uint32_t* dest, uint32_t exchange, uint32_t comparand) {
    AsAtomic(dest)->compare_exchange_strong(comparand, exchange);
    return comparand;  // holds the previous value either way
}

// @func 0x007C1780 RadAtomicCompareExchange64
uint64_t AtomicCompareExchange64(volatile uint64_t* dest, uint64_t exchange, uint64_t comparand) {
    AsAtomic(dest)->compare_exchange_strong(comparand, exchange);
    return comparand;
}

// @func 0x007C17B0 RadAtomicAdd32
uint32_t AtomicAdd32(volatile uint32_t* dest, uint32_t addend) { return AsAtomic(dest)->fetch_add(addend); }

// @func 0x007C1758 RadAtomicAdd64
uint64_t AtomicAdd64(volatile uint64_t* dest, uint64_t addend) { return AsAtomic(dest)->fetch_add(addend); }

// ---- scheduling ------------------------------------------------------------

// @func 0x007C17D8 RadYieldThread
void YieldThread() { std::this_thread::yield(); }

// Lowers the hardware thread's priority for a moment inside spin loops on the console.
// @func 0x007C17F8 RadSpinPause
void SpinPause() { std::this_thread::yield(); }

// @func 0x007C20F0 RadSleep
void SleepMs(int32_t ms) {
    if (ms == 0)
        std::this_thread::yield();
    else
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

// ---- semaphores ------------------------------------------------------------

struct SemaphoreImpl {
    std::mutex lock;
    std::condition_variable signal;
    int32_t count = 0;
    int32_t maxCount = 0;
};

// @func 0x007C1804 RadSemaphoreCreate
bool SemaphoreCreate(Semaphore* sem, int32_t initialCount, int32_t maxCount) {
    sem->impl = std::make_unique<SemaphoreImpl>();
    sem->impl->count = initialCount;
    sem->impl->maxCount = maxCount;
    return true;
}

// @func 0x007C18BC RadSemaphoreDestroy
void SemaphoreDestroy(Semaphore* sem) {
    if (sem)
        sem->impl.reset();
}

// @func 0x007C191C RadSemaphoreWait
bool SemaphoreWait(Semaphore* sem, int32_t timeoutMs) {
    if (!sem || !sem->impl)
        return false;
    SemaphoreImpl& s = *sem->impl;
    std::unique_lock<std::mutex> guard(s.lock);
    auto ready = [&] { return s.count > 0; };
    if (timeoutMs == 0) {
        if (!ready())
            return false;
    } else if (timeoutMs < 0) {
        s.signal.wait(guard, ready);
    } else if (!s.signal.wait_for(guard, std::chrono::milliseconds(timeoutMs), ready)) {
        return false;
    }
    --s.count;
    return true;
}

// @func 0x007C19D8 RadSemaphorePost
void SemaphorePost(Semaphore* sem, int32_t count) {
    if (!sem || !sem->impl)
        return;
    SemaphoreImpl& s = *sem->impl;
    {
        std::lock_guard<std::mutex> guard(s.lock);
        s.count += count;
        if (s.maxCount > 0 && s.count > s.maxCount)
            s.count = s.maxCount;
    }
    s.signal.notify_all();
}

// ---- mutexes -----------------------------------------------------------------

struct MutexImpl {
    std::recursive_timed_mutex lock;
};

// @func 0x007C1D50 RadMutexCreate
bool MutexCreate(Mutex* mutex) {
    mutex->impl = std::make_unique<MutexImpl>();
    MemoryBarrier();
    return true;
}

// @func 0x007C1CD8 RadMutexDestroy
void MutexDestroy(Mutex* mutex) {
    if (mutex)
        mutex->impl.reset();
}

// @func 0x007C1A20 RadMutexLock
void MutexLock(Mutex* mutex) {
    if (mutex && mutex->impl)
        mutex->impl->lock.lock();
}

// @func 0x007C1A54 RadMutexLockTimeout
bool MutexLockTimeout(Mutex* mutex, int32_t timeoutMs) {
    if (!mutex || !mutex->impl)
        return false;
    if (timeoutMs < 0) {
        mutex->impl->lock.lock();
        return true;
    }
    if (timeoutMs == 0)
        return mutex->impl->lock.try_lock();
    return mutex->impl->lock.try_lock_for(std::chrono::milliseconds(timeoutMs));
}

// @func 0x007C1B04 RadMutexUnlock
void MutexUnlock(Mutex* mutex) {
    if (mutex && mutex->impl)
        mutex->impl->lock.unlock();
}

// ---- threads -----------------------------------------------------------------

struct ThreadImpl {
    std::thread thread;
    std::timed_mutex joinLock;   // serialises joiners (the original guards the join with a mutex)
    std::atomic<bool> finished{false};
    int32_t exitCode = 0;
    bool joined = false;
    int32_t priority = 0;
};

namespace {

// Body of every RAD thread: runs the user function and publishes its exit code.
// @func 0x007C2900 RadThreadEntry
void ThreadEntry(ThreadImpl* t, ThreadFn fn, void* arg) {
    t->exitCode = fn(arg);
    t->finished.store(true);
}

// Gives up the OS side of a thread record: the console atomically takes the record's
// thread id, clears its priority-slot bit, drops the id from the running-thread hash and
// detaches the lv2 thread unless it was already joined. On PC the record owns a
// std::thread, so releasing it means detaching it when nobody joined it.
// @func 0x007C24B0 RadThreadReleaseHandle
void ThreadReleaseHandle(ThreadImpl* t) {
    std::lock_guard<std::timed_mutex> guard(t->joinLock);
    if (!t->joined && t->thread.joinable())
        t->thread.detach();
}

}  // namespace

// @func 0x007C1DF0 RadThreadCreate
bool ThreadCreate(Thread* thread, ThreadFn fn, void* arg, int32_t priority, const char* /*name*/) {
    if (!thread || !fn)
        return false;
    ThreadClose(thread);
    thread->impl = std::make_unique<ThreadImpl>();
    thread->impl->priority = priority;
    try {
        thread->impl->thread = std::thread(ThreadEntry, thread->impl.get(), fn, arg);
    } catch (...) {
        thread->impl.reset();
        return false;
    }
    return true;
}

// NOTE: std::thread has no portable priority control; the port only records the value
// (the console maps -2..+20 onto lv2 PPU thread priorities).
// @func 0x007C2138 RadThreadSetPriority
bool ThreadSetPriority(Thread* thread, int32_t priority) {
    if (!thread || !thread->impl || priority < -2 || priority > 20)
        return false;
    thread->impl->priority = priority;
    return true;
}

// @func 0x007C1B34 RadThreadWaitDone
bool ThreadWaitDone(Thread* thread, int32_t timeoutMs, int32_t* exitCode) {
    if (!thread || !thread->impl)
        return false;
    ThreadImpl& t = *thread->impl;
    if (t.joined) {
        if (exitCode)
            *exitCode = t.exitCode;
        return true;
    }
    if (timeoutMs >= 0) {
        // Bounded wait: poll for completion until the deadline passes.
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (!t.finished.load()) {
            if (std::chrono::steady_clock::now() >= deadline)
                return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    {
        std::lock_guard<std::timed_mutex> guard(t.joinLock);
        if (!t.joined) {
            if (t.thread.joinable())
                t.thread.join();
            t.joined = true;
        }
    }
    if (exitCode)
        *exitCode = t.exitCode;
    return true;
}

// @func 0x007C27B8 RadThreadClose
void ThreadClose(Thread* thread) {
    if (!thread || !thread->impl)
        return;
    ThreadReleaseHandle(thread->impl.get());
    thread->impl.reset();
}

Semaphore::Semaphore() = default;
Semaphore::~Semaphore() = default;
Mutex::Mutex() = default;
Mutex::~Mutex() = default;
Thread::Thread() = default;
Thread::~Thread() { ThreadClose(this); }

// ---- I/O buffer list ---------------------------------------------------------

// @func 0x007C2CE8 RadIoBufferListInit
void IoBufferListInit(IoBufferList* list, void** storage, int32_t capacity) {
    list->buffers = list->buffersBegin = storage;
    list->sizes = list->sizesBegin = reinterpret_cast<uint32_t*>(storage + capacity);
    list->capacity = capacity;
    list->count = 0;
    list->totalBytes = 0;
}

// @func 0x007C2D18 RadIoBufferListAdd
void IoBufferListAdd(IoBufferList* list, void* buffer, uint32_t size) {
    assert(list->count != list->capacity && "IoBufferList full");
    uint32_t rounded = (size + 31u) & ~31u;
    // Pick padding so this block's 32-byte slot (mod 1 KB) follows on from the running total.
    uint32_t slot = (list->totalBytes >> 5) & 31u;
    uint32_t sizeSlot = (rounded >> 5) & 31u;
    uint32_t padding = ((slot - sizeSlot + 33u) & 31u) << 5;
    uint32_t padded = rounded + padding;
    list->totalBytes += padded;
    list->sizesBegin[list->count] = padded;
    list->buffersBegin[list->count] = buffer;
    ++list->count;
}

// @func 0x007C2D90 RadIoBufferListTotal
uint32_t IoBufferListTotal(const IoBufferList* list) { return list ? list->totalBytes : 0; }

// @func 0x007C2DA8 RadIoBufferListAllocate
void* IoBufferListAllocate(IoBufferList* list, uint32_t baseBytes) {
    const uint32_t base = (baseBytes + 31u) & ~31u;
    if (!list)
        return Alloc(base);
    uint8_t* block = static_cast<uint8_t*>(Alloc(base + list->totalBytes));
    list->totalBytes = 0;
    if (block) {
        uint8_t* cursor = block + base;
        for (int32_t i = 0; i < list->count; ++i) {
            *static_cast<void**>(list->buffersBegin[i]) = cursor;
            cursor += list->sizesBegin[i];
        }
    }
    list->count = 0;
    return block;
}

}  // namespace bink::rad
