// Havok's general-purpose heap for the PC port: hkFreeList, hkFixedSizeAllocator,
// hkFreeListAllocator, hkLargeBlockAllocator and its FixedMemoryBlockServer.
//
// Small requests (up to 640 bytes) are served from a set of free lists, one per size class;
// each free list carves fixed-size elements out of blocks it gets from a block allocator.
// Bigger requests go to the large-block allocator, a boundary-tag heap that takes whole
// segments from a "server" allocator and returns empty segments to it on garbage collection.
//
// These are fresh implementations of the same jobs; the original 2011.3 data structures
// (dlmalloc-style tree bins in the large-block heap) are not reproduced.
#pragma once
#include <cstddef>
#include <cstdint>

#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkMemorySystem.h"
#include "platform/Platform.h"

namespace hk {

// ---------------------------------------------------------------------------
// hkFreeList: a pool of equally sized elements.

class FreeList {
public:
    struct Element { Element* next; };

    // One chunk of memory obtained from the element allocator. The header is allocated
    // separately (from the header allocator) or, without one, at the start of the chunk.
    struct Block {
        Block* next;
        void* memory;          // what the element allocator returned
        std::uint8_t* elements;
        int numElements;
    };

    struct Stats {
        std::int64_t allocated = 0;   // bytes taken from the allocators
        std::int64_t inUse = 0;       // bytes in handed-out elements
        std::int64_t available = 0;   // bytes in free elements
        std::int64_t totalAvailable = 0;
        std::int64_t largestBlock = 0;
    };

    using WalkCallback = HeapExtendedInterface::MemoryWalkCallback;

    FreeList();
    FreeList(int elementSize, int align, int blockSize, MemoryAllocator* elementAllocator,
             MemoryAllocator* headerAllocator);
    ~FreeList() { freeAllMemory(); }
    FreeList(const FreeList&) = delete;
    FreeList& operator=(const FreeList&) = delete;

    // Releases everything, then re-configures the list.
    void init(int elementSize, int align, int blockSize, MemoryAllocator* elementAllocator,
              MemoryAllocator* headerAllocator);

    void* alloc()
    {
        if (Element* e = m_free) {
            m_free = e->next;
            --m_numFreeElements;
            return e;
        }
        if (m_top < m_blockEnd) {
            void* e = m_top;
            m_top += m_elementSize;
            --m_numFreeElements;
            return e;
        }
        return addSpace();
    }

    void free(void* p)
    {
        auto* e = static_cast<Element*>(p);
        e->next = m_free;
        m_free = e;
        ++m_numFreeElements;
    }

    // Pushes a batch of elements back (null entries are skipped).
    void freeBatch(void* const* elements, int numElements);
    // Fills `out` with `numElements` fresh elements.
    void allocBatch(void** out, int numElements);

    // Slow path of alloc(): takes a cached empty block or a new one.
    void* addSpace();

    // Returns every block to its allocator.
    void freeAllMemory();
    // Returns the cached empty blocks to the allocator; result = number of blocks freed.
    int freeAllFreeBlocks();
    // Finds blocks whose elements are all free and moves them to the empty-block cache.
    int findGarbage();
    // Bounded version of findGarbage for the incremental collector.
    struct IncrementalResult { bool finished; int blocksProcessed; };
    IncrementalResult incrementalFindGarbage(int maxBlocks);

    void calculateStatistics(Stats& stats) const;
    bool isOk() const;
    // Reports each element (allocated or free) to the callback.
    void walkMemory(WalkCallback callback, int pool, void* param);

    int getElementSize() const { return m_elementSize; }
    int getNumFreeElements() const { return m_numFreeElements; }
    bool hasFreeBlocks() const { return m_freeBlocks != nullptr; }
    bool hasFreeElements() const { return m_free != nullptr || m_top < m_blockEnd; }

    // Lists of blocks (for the allocator's memory walk, which must skip them).
    const Block* activeBlocks() const { return m_activeBlocks; }
    const Block* emptyBlocks() const { return m_freeBlocks; }

    template <class Node> static int countList(const Node* head);

private:
    Element* m_free = nullptr;
    int m_elementSize = 0;
    Block* m_activeBlocks = nullptr;
    Block* m_freeBlocks = nullptr;   // empty blocks kept for reuse
    int m_blockSize = 0;
    int m_align = 0;
    int m_maxElementsPerBlock = 0;
    std::uint8_t* m_top = nullptr;   // untouched tail of the newest block
    std::uint8_t* m_blockEnd = nullptr;
    MemoryAllocator* m_elementAllocator = nullptr;
    MemoryAllocator* m_headerAllocator = nullptr;
    int m_numElements = 0;           // in all blocks
    int m_numFreeElements = 0;       // free list + tail + empty blocks

    void pushTailToFreeList();
    void releaseBlock(Block* block);
    void useBlock(Block* block);
};

// hkFixedSizeAllocator: a MemoryAllocator that serves one element size from a FreeList.
class FixedSizeAllocator : public MemoryAllocator {
public:
    FixedSizeAllocator() = default;
    ~FixedSizeAllocator() override;
    void init(int elementSize, int align, int blockSize, MemoryAllocator* blockAllocator);

    void* blockAlloc(int numBytes) override;
    void blockFree(void* p, int numBytes) override;
    void* bufAlloc(int& reqNumBytesInOut) override;
    void bufFree(void* p, int numBytes) override;
    void* bufRealloc(void* p, int oldNumBytes, int& reqNumBytesInOut) override;
    void blockAllocBatch(void** blocksOut, int numBlocks, int blockSize) override;
    void blockFreeBatch(void** blocks, int numBlocks, int blockSize) override;
    void getMemoryStatistics(MemoryStatistics& stats) override;
    int getAllocatedSize(const void* p, int numBytes) override;

    FreeList& freeList() { return m_freeList; }

private:
    FreeList m_freeList;
};

// ---------------------------------------------------------------------------
// hkLargeBlockAllocator

// hkLargeBlockAllocator::FixedMemoryBlockServer: hands out one fixed memory range, once.
class FixedMemoryBlockServer : public MemoryAllocator {
public:
    FixedMemoryBlockServer() = default;
    FixedMemoryBlockServer(void* start, int size);
    ~FixedMemoryBlockServer() override;

    void* blockAlloc(int numBytes) override;
    void blockFree(void* p, int numBytes) override;
    void* bufAlloc(int& reqNumBytesInOut) override;
    void bufFree(void* p, int numBytes) override;
    void* bufRealloc(void* p, int oldNumBytes, int& reqNumBytesInOut) override;
    void getMemoryStatistics(MemoryStatistics& stats) override;
    int getAllocatedSize(const void* p, int numBytes) override;

private:
    std::uint8_t* m_start = nullptr;
    std::uint8_t* m_end = nullptr;
    std::uint8_t* m_limit = nullptr;
    std::uint8_t* m_break = nullptr;  // end of the handed-out part (== m_start when free)
};

class LargeBlockAllocator : public MemoryAllocator, public HeapExtendedInterface {
public:
    // Requests below this size are rounded up; each segment from the server is at least this big.
    static constexpr int kMinSegmentSize = 64 * 1024;

    explicit LargeBlockAllocator(MemoryAllocator* server);
    ~LargeBlockAllocator() override;

    void* blockAlloc(int numBytes) override;
    void blockFree(void* p, int numBytes) override;
    void getMemoryStatistics(MemoryStatistics& stats) override;
    int getAllocatedSize(const void* p, int numBytes) override;

    // ExtendedInterface
    void garbageCollect() override;
    void incrementalGarbageCollect(int) override {}
    Result setMemorySoftLimit(std::uint32_t) override { return kFailure; }
    std::uint32_t getMemorySoftLimit() const override { return 0; }
    bool canAllocTotal(int numBytes) override;
    Result walkMemory(MemoryWalkCallback callback, void* param) override;
    std::uint32_t getApproxTotalAllocated() const override { return m_inUse; }

private:
    struct Chunk;
    struct Segment;
    Segment* m_segments = nullptr;
    Chunk* m_freeChunks = nullptr;
    MemoryAllocator* m_server;
    std::uint32_t m_inUse = 0;

    Segment* addSegment(int minPayload);
    void unlinkFree(Chunk* c);
    void pushFree(Chunk* c);
};

// ---------------------------------------------------------------------------
// hkFreeListAllocator

class FreeListAllocator : public MemoryAllocator, public HeapExtendedInterface {
public:
    static constexpr int kMaxFreeListSize = 640;   // larger requests go to the large allocator
    static constexpr int kMaxFreeLists = 41;

    struct SizeClass { int elementSize; int alignment; int blockSize; };
    struct Cinfo {
        int preferredBlockSize = 0;
        int numSizeClasses = 0;
        SizeClass sizeClasses[kMaxFreeLists] = {};
        // The stock layout: every 16-byte multiple up to 640 bytes in 8 KB blocks.
        void setDefault();
    };

    FreeListAllocator(MemoryAllocator* largeAllocator, HeapExtendedInterface* largeExtended,
                      const Cinfo* info = nullptr);
    ~FreeListAllocator() override;

    void* blockAlloc(int numBytes) override;
    void blockFree(void* p, int numBytes) override;
    void* bufAlloc(int& reqNumBytesInOut) override;
    void blockAllocBatch(void** blocksOut, int numBlocks, int blockSize) override;
    void blockFreeBatch(void** blocks, int numBlocks, int blockSize) override;
    void getMemoryStatistics(MemoryStatistics& stats) override;
    int getAllocatedSize(const void* p, int numBytes) override;
    void resetPeakMemoryStatistics();

    // ExtendedInterface
    void garbageCollect() override;
    void incrementalGarbageCollect(int numBlocks) override;
    Result setMemorySoftLimit(std::uint32_t maxMemory) override;
    std::uint32_t getMemorySoftLimit() const override { return m_softLimit; }
    bool canAllocTotal(int numBytes) override;
    Result walkMemory(MemoryWalkCallback callback, void* param) override;
    std::uint32_t getApproxTotalAllocated() const override;

    bool isOk();

    // Called when an allocation pushes the heap past its soft limit (hkMemorySystem's
    // "memory state" hook in the original).
    using SoftLimitListener = void (*)(bool exceeded);
    static void setSoftLimitListener(SoftLimitListener listener) { s_softLimitListener = listener; }
    // hkSetOutOfMemoryState: records whether the heap is past its limit (0 = fine) and tells
    // the listener.
    static void setOutOfMemoryState(int state);
    static int getOutOfMemoryState() { return s_outOfMemoryState; }

private:
    plat::Mutex m_lock;
    MemoryAllocator* m_large;
    HeapExtendedInterface* m_largeExtended;
    std::uint32_t m_totalBytesInFreeLists = 0;  // free bytes cached inside the lists
    std::uint32_t m_peakInUse = 0;
    FixedSizeAllocator m_headerAllocator;        // 16-byte block headers of all free lists
    FreeList* m_sizeToFreeList[kMaxFreeListSize / 16 + 1] = {};
    FreeList* m_freeLists[kMaxFreeLists] = {};
    int m_numFreeLists = 0;
    FreeList m_storage[kMaxFreeLists];
    std::uint32_t m_softLimit = 0x7fffffff;
    int m_incrementalIndex = 0;

    static SoftLimitListener s_softLimitListener;
    static int s_outOfMemoryState;

    FreeList* freeListFor(int numBytes) const { return m_sizeToFreeList[(numBytes + 15) >> 4]; }
    void updateUsage();
    void accountFreeElementsChange(const FreeList& list, int freeBefore);
};

// The free-list allocator's memory walk skips large-allocator chunks that are free-list
// blocks: they are reported element by element instead.
struct FreeListBlockFilter {
    const void* const* sortedBlocks;
    int numBlocks;
    HeapExtendedInterface::MemoryWalkCallback callback;
    void* param;
    static void filter(void* start, std::uint32_t size, bool allocated, int pool, void* self);
};

// In-place quick sort of an array of addresses (hkAlgorithm::quickSort for void*).
void quickSortAddresses(void** items, int lo, int hi);

} // namespace hk
