// hkStatsAllocator; see hkStatsAllocator.h.
#include "middleware/havok/hkStatsAllocator.h"

namespace hk {

namespace {
// Holds the allocator's lock for a scope.
class SectionLock {
public:
    explicit SectionLock(CriticalSection& section) : m_section(section) { m_section.enter(); }
    ~SectionLock() { m_section.leave(); }
    SectionLock(const SectionLock&) = delete;
    SectionLock& operator=(const SectionLock&) = delete;

private:
    CriticalSection& m_section;
};
} // namespace

// @func 0x007FE21C hkStatsAllocator::hkStatsAllocator
StatsAllocator::StatsAllocator(MemoryAllocator* alloc) : m_alloc(alloc) {}

// The lock goes with the object; the allocator forwarded to is not owned.
// @func 0x007FDF0C hkStatsAllocator::~hkStatsAllocator
// @func 0x007FDF5C hkStatsAllocator::~hkStatsAllocator (base-object copy)
StatsAllocator::~StatsAllocator() = default;

// NOTE: the peak is taken from the in-use figure of the last statistics query, as on
// the console, not from the running total.
// @func 0x007FE2F0 hkStatsAllocator::blockAlloc
void* StatsAllocator::blockAlloc(int numBytes)
{
    SectionLock lock(m_criticalSection);
    m_allocated += numBytes;
    if (m_peakInUse < m_inUse)
        m_peakInUse = m_inUse;
    return m_alloc->blockAlloc(numBytes);
}

// @func 0x007FDFAC hkStatsAllocator::blockFree
void StatsAllocator::blockFree(void* p, int numBytes)
{
    SectionLock lock(m_criticalSection);
    m_allocated -= numBytes;
    m_alloc->blockFree(p, numBytes);
}

// @func 0x007FE0F0 hkStatsAllocator::getMemoryStatistics
void StatsAllocator::getMemoryStatistics(MemoryStatistics& stats)
{
    SectionLock lock(m_criticalSection);
    m_inUse = m_allocated;
    stats.allocated = m_allocated;
    stats.inUse = m_allocated;
    stats.peakInUse = m_peakInUse;
    stats.available = m_available;
    stats.totalAvailable = m_totalAvailable;
    stats.largestBlock = m_largestBlock;
}

} // namespace hk
