// hkSemaphoreBusyWait; see hkSemaphoreBusyWait.h.
#include "middleware/havok/hkSemaphoreBusyWait.h"

#include <cassert>
#include <thread>

namespace hk {

// --- hkSemaphoreBusyAllocator ----------------------------------------------------

// @func 0x007ED6D8 hkSemaphoreBusyAllocator::create
SemaphoreBusyAllocator::SemaphoreBusyAllocator()
{
    for (int i = kNumSlots - 1; i >= 0; --i) {
        m_pool[i].next = m_freeList;
        m_freeList = &m_pool[i];
    }
}

SemaphoreBusyAllocator& SemaphoreBusyAllocator::instance()
{
    static SemaphoreBusyAllocator allocator;
    return allocator;
}

// @func 0x007ED888 hkSemaphoreBusyAllocator::allocate
SemaphoreBusyAllocator::Slot* SemaphoreBusyAllocator::allocate()
{
    std::lock_guard<std::mutex> guard(m_lock);
    Slot* slot = m_freeList;
    if (slot)
        m_freeList = slot->next;
    return slot;
}

// @func 0x007ED810 hkSemaphoreBusyAllocator::free
void SemaphoreBusyAllocator::free(Slot* slot)
{
    if (!slot)
        return;
    std::lock_guard<std::mutex> guard(m_lock);
    slot->next = m_freeList;
    m_freeList = slot;
}

// --- hkSemaphoreBusyWait ---------------------------------------------------------

// @func 0x007EDE10 hkSemaphoreBusyWait::hkSemaphoreBusyWait
SemaphoreBusyWait::SemaphoreBusyWait(int initialCount, int maxCount)
    : m_slot(SemaphoreBusyAllocator::instance().allocate()), m_maxCount(maxCount)
{
    assert(m_slot && "hkSemaphoreBusyAllocator pool exhausted");
    m_slot->word.store(static_cast<std::uint32_t>(initialCount) & kCountMask);
}

// @func 0x007EDC90 hkSemaphoreBusyWait::~hkSemaphoreBusyWait
SemaphoreBusyWait::~SemaphoreBusyWait()
{
    SemaphoreBusyAllocator::instance().free(m_slot);
}

bool SemaphoreBusyWait::tryTakeUnit()
{
    std::uint32_t word = m_slot->word.load();
    while (word & kCountMask) {
        if (m_slot->word.compare_exchange_weak(word, word - 1))
            return true;
    }
    return false;
}

// Takes a unit without sleeping when one is free; with the busy-wait flag set, spins
// up to 100 polls first. Otherwise registers as a waiter and sleeps until released.
// @func 0x007ED5B8 hkSemaphoreBusyWait::acquire
// @func 0x007ED9E0 hkSemaphoreBusyWait::acquire (static)
void SemaphoreBusyWait::acquire()
{
    for (;;) {
        if (tryTakeUnit())
            return;
        if (m_slot->word.load() & kBusyWaitFlag) {
            for (int i = 0; i < 101 && !(m_slot->word.load() & kCountMask); ++i)
                std::this_thread::yield();
            if (tryTakeUnit())
                return;
        }
        // Register as a sleeping waiter unless a unit turned up meanwhile.
        std::uint32_t word = m_slot->word.load();
        bool registered = false;
        while (!(word & kCountMask)) {
            if (m_slot->word.compare_exchange_weak(word, word + kWaiterUnit)) {
                registered = true;
                break;
            }
        }
        if (!registered)
            continue;
        std::unique_lock<std::mutex> lock(m_mutex);
        m_wake.wait(lock, [this] { return m_wakeups > 0; });
        --m_wakeups;
        return;   // the releaser handed its unit straight to this waiter
    }
}

// Units go to sleeping waiters first (they are woken), the rest to the free count.
// @func 0x007ED920 hkSemaphoreBusyWait::release
void SemaphoreBusyWait::release(int count)
{
    std::uint32_t word = m_slot->word.load();
    int woken;
    for (;;) {
        const int waiters = static_cast<int>((word & kWaiterMask) / kWaiterUnit);
        woken = count < waiters ? count : waiters;
        const std::uint32_t next = word + static_cast<std::uint32_t>(count - woken)
                                   - static_cast<std::uint32_t>(woken) * kWaiterUnit;
        assert(int((next & kCountMask)) <= m_maxCount);
        if (m_slot->word.compare_exchange_weak(word, next))
            break;
    }
    if (woken > 0) {
        std::lock_guard<std::mutex> guard(m_mutex);
        m_wakeups += woken;
        m_wake.notify_all();
    }
}

// @func 0x007EDAF8 hkSemaphoreBusyWait::setBusyWaitOnPpu
void SemaphoreBusyWait::setBusyWaitOnPpu(bool enabled)
{
    std::uint32_t word = m_slot->word.load();
    for (;;) {
        assert(!(word & kWaiterMask) && "The busy wait on PPU flag cannot be set while the semaphore has waiters");
        const std::uint32_t next = enabled ? (word | kBusyWaitFlag) : (word & ~kBusyWaitFlag);
        if (m_slot->word.compare_exchange_weak(word, next))
            return;
    }
}

} // namespace hk
