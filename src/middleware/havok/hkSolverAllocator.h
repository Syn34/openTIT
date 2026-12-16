// hkSolverAllocator for the PC port: the solver's scratch heap. One fixed buffer
// handed out from the front (a bump pointer); freed ranges that are not at the
// end go into a sorted free-range table and are reused best-fit. Blocks are
// 128-byte granular. All operations take the allocator's recursive lock, since
// solver jobs on several threads share it.
#pragma once
#include "hkMemory.h"

#include <cstdint>
#include <mutex>
#include <vector>

namespace hk {

class SolverAllocator : public MemoryAllocator {
public:
    // Ranges the free table can hold; an allocation is refused when the table
    // could not take the range it might leave behind.
    static constexpr int kMaxFreeRanges = 64;

    // Empty, with room for the whole free-range table and its recursive lock.
    // @func 0x007FD750 hkSolverAllocator::hkSolverAllocator
    SolverAllocator() { m_freeRanges.reserve(kMaxFreeRanges); }
    ~SolverAllocator() override;

    void setBuffer(void* buffer, int numBytes);
    void* bufferStart() const { return m_bufferStart; }
    // Whether the buffer could hold one block of numBytes at all.
    bool canAllocSingleBlock(int numBytes) const { return m_bufferEnd - m_bufferStart >= numBytes; }

    void* blockAlloc(int numBytes) override;
    void blockFree(void* p, int numBytes) override;
    void* bufAlloc(int& reqNumBytesInOut) override;
    void bufFree(void* p, int numBytes) override;
    void getMemoryStatistics(MemoryStatistics& stats) override;
    int getAllocatedSize(const void*, int numBytes) override { return numBytes; }

private:
    struct FreeRange {
        std::uint8_t* start;
        int size;
    };
    static constexpr int kBlockAlign = 128;
    // Below this, a best-fit buffer takes its whole range rather than splitting it.
    static constexpr int kMinSplitSize = 1024;

    bool hasRoomForAnotherRange() const;
    // Index of the smallest free range of at least numBytes, or -1.
    int findBestFit(int numBytes) const;
    void noteAllocation();

    std::uint8_t* m_bufferStart = nullptr;
    std::uint8_t* m_bufferEnd = nullptr;
    std::uint8_t* m_currentEnd = nullptr;
    int m_numAllocated = 0;
    int m_peakUse = 0;
    std::vector<FreeRange> m_freeRanges;   // sorted by start, never adjacent
    std::recursive_mutex m_lock;
};

} // namespace hk
