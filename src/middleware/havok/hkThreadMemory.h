// hkThreadMemory: a per-thread cache in front of a shared allocator. Blocks up to 8 KB
// are rounded up to one of 17 size classes ("rows"); freed blocks of a row are kept on
// a short free list and handed out again without going to the parent, which is visited
// in batches of up to four blocks when a list runs empty or grows past its limit.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMemory.h"

namespace hk {

class ThreadMemory : public MemoryAllocator {
public:
    static constexpr int kMaxSmallBlockSize = 0x280;   // rows by 16-byte steps up to here
    static constexpr int kMaxCachedBlockSize = 0x2000; // larger blocks bypass the cache
    static constexpr int kNumRows = 17;
    static constexpr int kBatchSize = 4;

    // No parent yet; the size-class tables are filled with the stock rows.
    ThreadMemory();
    // Same, attached to `parent` (when not null) with a free-list limit of `maxNumElemsOnFreeList`.
    explicit ThreadMemory(MemoryAllocator* parent, int maxNumElemsOnFreeList = 8);
    ~ThreadMemory() override;

    // Attaches the parent allocator and the free-list length limit (0 = no caching).
    // Without a parent only the parent pointer is cleared.
    void setMemory(MemoryAllocator* parent, int maxNumElemsOnFreeList);

    void* blockAlloc(int numBytes) override;
    void blockFree(void* p, int numBytes) override;
    // A new block of the requested size, the common prefix copied, the old one freed
    // (both through the cache).
    void* bufRealloc(void* p, int oldNumBytes, int& reqNumBytesInOut) override;
    void blockAllocBatch(void** blocksOut, int numBlocks, int blockSize) override;
    void blockFreeBatch(void** blocks, int numBlocks, int blockSize) override;
    // Only the bytes held in the free lists are known here; everything else is -1.
    void getMemoryStatistics(MemoryStatistics& stats) override;
    int getAllocatedSize(const void* p, int numBytes) override;
    // Gives every cached block back to the parent.
    virtual void releaseCachedMemory();

    // The size-class tables, filled in by the owner when the cache is set up.
    void setRow(int row, int blockSize) { m_rowToSize[row] = blockSize; }
    void setSmallSizeRow(int sizeIndex, std::int8_t row) { m_smallSizeToRow[sizeIndex] = row; }
    void setLargeSizeRow(int sizeIndex, int row) { m_largeSizeToRow[sizeIndex] = row; }

private:
    struct FreeElem {
        FreeElem* next;
    };
    struct FreeList {
        FreeElem* head = nullptr;
        int size = 0;
        void push(void* p)
        {
            auto* e = static_cast<FreeElem*>(p);
            e->next = head;
            head = e;
            ++size;
        }
        void* pop()
        {
            FreeElem* e = head;
            if (e) {
                head = e->next;
                --size;
            }
            return e;
        }
    };

    int rowOf(int numBytes) const
    {
        return numBytes <= kMaxSmallBlockSize ? m_smallSizeToRow[(numBytes + 15) >> 4]
                                               : m_largeSizeToRow[(numBytes - 1) >> 10];
    }
    // Returns up to kBatchSize blocks of `row` to the parent per call, until the list is
    // down to `keep` blocks.
    void flushRow(int row, int keep);

    MemoryAllocator* m_memory = nullptr;    // +0x04
    int m_maxNumElemsOnFreeList = 0;        // +0x08
    FreeList m_freeList[kNumRows];          // +0x0C
    int m_rowToSize[kNumRows] = {};         // +0x94
    std::int8_t m_smallSizeToRow[kMaxSmallBlockSize / 16 + 1] = {};   // +0xD8
    int m_largeSizeToRow[kMaxCachedBlockSize / 1024] = {};             // +0x104
};

} // namespace hk
