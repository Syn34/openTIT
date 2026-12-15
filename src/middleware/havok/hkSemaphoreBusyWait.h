// hkSemaphoreBusyWait (Thread/Semaphore/Ps3/hkPs3SemaphoreBusyWait.cpp): a counting
// semaphore whose count lives in a 16-byte word shared with the SPUs. Acquire first
// takes a free unit from the word without blocking (spinning briefly when the "busy
// wait on PPU" flag is set) and only falls back to sleeping on the kernel semaphore
// when none is free. On the PC the kernel part is a mutex + condition variable.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace hk {

// Hands out the shared count words from a fixed pool (hkSemaphoreBusyAllocator).
class SemaphoreBusyAllocator {
public:
    static constexpr int kNumSlots = 32;
    struct alignas(16) Slot {
        std::atomic<std::uint32_t> word{ 0 };
        Slot* next = nullptr;
    };

    // Builds the free list over the pool (the singleton's factory).
    SemaphoreBusyAllocator();
    static SemaphoreBusyAllocator& instance();

    Slot* allocate();
    void free(Slot* slot);

private:
    Slot m_pool[kNumSlots];
    Slot* m_freeList = nullptr;
    std::mutex m_lock;
};

class SemaphoreBusyWait {
public:
    // Count word layout: available units (bits 0-15), sleeping waiters (bits 16-22),
    // busy-wait-on-PPU flag (bit 23).
    static constexpr std::uint32_t kCountMask = 0xFFFF;
    static constexpr std::uint32_t kWaiterUnit = 0x10000;
    static constexpr std::uint32_t kWaiterMask = 0x7F0000;
    static constexpr std::uint32_t kBusyWaitFlag = 0x800000;

    SemaphoreBusyWait(int initialCount, int maxCount);
    ~SemaphoreBusyWait();

    void acquire();
    static void acquire(SemaphoreBusyWait* semaphore) { semaphore->acquire(); }
    // Makes `count` units available, waking as many sleeping waiters.
    void release(int count = 1);
    // Only allowed while nobody sleeps on the semaphore.
    void setBusyWaitOnPpu(bool enabled);

private:
    bool tryTakeUnit();

    SemaphoreBusyAllocator::Slot* m_slot = nullptr;
    int m_maxCount = 0;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    int m_wakeups = 0;
};

} // namespace hk
