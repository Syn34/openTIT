// hkStatsAllocator: forwards block allocations to another allocator and keeps running
// totals (bytes allocated, peak) under its own lock, for the memory statistics.
#pragma once
#include <cstdint>

#include "middleware/havok/hkCriticalSection.h"
#include "middleware/havok/hkMemory.h"

namespace hk {

class StatsAllocator : public MemoryAllocator {
public:
    // Starts with nothing counted and the remaining figures unknown (-1).
    explicit StatsAllocator(MemoryAllocator* alloc = nullptr);
    ~StatsAllocator() override;

    void* blockAlloc(int numBytes) override;
    void blockFree(void* p, int numBytes) override;
    void getMemoryStatistics(MemoryStatistics& stats) override;
    int getAllocatedSize(const void*, int numBytes) override { return numBytes; }

private:
    CriticalSection m_criticalSection;   // +0x08
    MemoryAllocator* m_alloc = nullptr;  // +0x38
    std::int32_t m_allocated = 0;        // +0x3C
    std::int32_t m_inUse = 0;            // +0x40 refreshed from m_allocated by getMemoryStatistics
    std::int32_t m_peakInUse = 0;        // +0x44
    std::int32_t m_available = -1;       // +0x48
    std::int32_t m_totalAvailable = -1;  // +0x4C
    std::int32_t m_largestBlock = -1;    // +0x50
};

} // namespace hk
