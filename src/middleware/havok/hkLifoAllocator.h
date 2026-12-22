// hkLifoAllocator for the PC port: the per-thread stack allocator. Memory comes in
// fixed-size slabs; allocations bump a pointer within the current slab and are
// expected back in reverse order. Allocations larger than a slab go straight to the
// large-block allocator. A block freed out of order is remembered until the blocks
// above it are gone.
#pragma once
#include "hkMemory.h"

#include <cstdint>
#include <vector>

namespace hk {

class LifoAllocator : public MemoryAllocator {
public:
    explicit LifoAllocator(int slabSize = 32 * 1024);
    ~LifoAllocator() override;

    // Slabs after the first come from `slabAllocator`, oversized blocks from
    // `largeAllocator`; the bookkeeping and the first slab from `internalAllocator`.
    void init(MemoryAllocator* slabAllocator, MemoryAllocator* largeAllocator, MemoryAllocator* internalAllocator);
    // Returns every slab and the bookkeeping.
    void quit();

    void* blockAlloc(int numBytes) override;
    void blockFree(void* p, int numBytes) override;
    // Buffers are blocks; the caller learns that sizes are rounded up to 16 bytes.
    void* bufAlloc(int& reqNumBytesInOut) override;
    void bufFree(void* p, int numBytes) override;
    // Growing the topmost block extends it in place when the slab has room.
    void* bufRealloc(void* p, int oldNumBytes, int& reqNumBytesInOut) override;
    void getMemoryStatistics(MemoryStatistics& stats) override;
    int getAllocatedSize(const void*, int numBytes) override { return numBytes; }

private:
    // An out-of-order free waiting for the blocks above it.
    struct NonLifoFree {
        std::uint8_t* start;
        std::uint8_t* end;
    };
    // Where the previous slab stood when a new one was started.
    struct SlabEntry {
        std::uint8_t* previousCur;
        std::uint8_t* slab;
        int previousSlabIndex;
    };
    struct Implementation {
        std::vector<SlabEntry> slabEntries;
        std::vector<std::uint8_t*> slabs;
        int numExternalAllocations = 0;
        std::vector<NonLifoFree> nonLifoFrees;
    };

    static int roundUp(int n) { return (n + 15) & ~15; }
    void* allocateFromNewSlab(int numBytes);
    void popToPreviousSlab();

    Implementation* m_impl = nullptr;
    int m_slabSize;
    std::uint8_t* m_cur = nullptr;
    std::uint8_t* m_end = nullptr;
    std::uint8_t* m_firstNonLifoEnd = nullptr;
    std::uint8_t* m_cachedEmptySlab = nullptr;
    MemoryAllocator* m_slabAllocator = nullptr;
    MemoryAllocator* m_largeAllocator = nullptr;
    MemoryAllocator* m_internalAllocator = nullptr;
};

} // namespace hk
