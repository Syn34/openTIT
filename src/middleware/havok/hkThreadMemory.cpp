// hkThreadMemory (see hkThreadMemory.h).
#include "middleware/havok/hkThreadMemory.h"

#include <cstring>

namespace hk {

namespace {
// Upper bound of each row (row 0 is unused).
constexpr int kRowBounds[ThreadMemory::kNumRows] = {0,   16,  32,  48,  64,   96,   128,  160, 192,
                                                    256, 320, 512, 640, 1024, 2048, 4096, 8192};

int rowForSize(int numBytes)
{
    for (int row = 1; row < ThreadMemory::kNumRows; ++row)
        if (numBytes <= kRowBounds[row])
            return row;
    return -1;
}
} // namespace

// Every size up to 640 bytes (in 16-byte steps) and up to 8 KB (in 1 KB steps) maps
// to the smallest row that holds it.
// @func 0x007F85A0 hkThreadMemory::hkThreadMemory
ThreadMemory::ThreadMemory()
{
    m_smallSizeToRow[0] = 1;
    for (int i = 1; i <= kMaxSmallBlockSize / 16; ++i) {
        const int row = rowForSize(i * 16);
        m_smallSizeToRow[i] = std::int8_t(row);
        m_rowToSize[row] = i * 16;
    }
    for (int i = 1; i <= kMaxCachedBlockSize / 1024; ++i) {
        const int row = rowForSize(i * 1024);
        m_largeSizeToRow[i - 1] = row;
        m_rowToSize[row] = i * 1024;
    }
}

// @func 0x007F89B0 hkThreadMemory::hkThreadMemory(hkMemoryAllocator*)
ThreadMemory::ThreadMemory(MemoryAllocator* parent, int maxNumElemsOnFreeList) : ThreadMemory()
{
    setMemory(parent, maxNumElemsOnFreeList);
}

// @func 0x007F77F8 hkThreadMemory::~hkThreadMemory
// @func 0x007F7BD8 hkThreadMemory::~hkThreadMemory (second copy)
ThreadMemory::~ThreadMemory()
{
    releaseCachedMemory();
}

// @func 0x007F7574 hkThreadMemory::setMemory
void ThreadMemory::setMemory(MemoryAllocator* parent, int maxNumElemsOnFreeList)
{
    if (parent)
        m_maxNumElemsOnFreeList = maxNumElemsOnFreeList;
    m_memory = parent;
}

void ThreadMemory::flushRow(int row, int keep)
{
    FreeList& list = m_freeList[row];
    void* batch[kBatchSize];
    while (list.size > keep) {
        int n = list.size - keep;
        if (n > kBatchSize)
            n = kBatchSize;
        for (int i = 0; i < n; ++i)
            batch[i] = list.pop();
        m_memory->blockFreeBatch(batch, n, m_rowToSize[row]);
    }
}

// A cached block of the row if there is one; otherwise the parent is asked for one
// block (no caching) or a batch, of which the first is returned and the rest cached.
// @func 0x007F79B0 hkThreadMemory::blockAlloc
void* ThreadMemory::blockAlloc(int numBytes)
{
    if (numBytes > kMaxCachedBlockSize)
        return m_memory->blockAlloc(numBytes);
    const int row = rowOf(numBytes);
    FreeList& list = m_freeList[row];
    if (void* p = list.pop())
        return p;
    if (m_maxNumElemsOnFreeList == 0)
        return m_memory->blockAlloc(m_rowToSize[row]);

    const int n = m_maxNumElemsOnFreeList < kBatchSize ? m_maxNumElemsOnFreeList : kBatchSize;
    void* batch[kBatchSize];
    m_memory->blockAllocBatch(batch, n, m_rowToSize[row]);
    for (int i = 1; i < n; ++i)
        list.push(batch[i]);
    return batch[0];
}

// A full list is first trimmed to half its limit (in batches to the parent).
// @func 0x007F7D90 hkThreadMemory::blockFree
void ThreadMemory::blockFree(void* p, int numBytes)
{
    if (!p)
        return;
    if (numBytes > kMaxCachedBlockSize) {
        m_memory->blockFree(p, numBytes);
        return;
    }
    const int row = rowOf(numBytes);
    FreeList& list = m_freeList[row];
    if (list.size >= m_maxNumElemsOnFreeList) {
        if (m_maxNumElemsOnFreeList == 0) {
            m_memory->blockFree(p, m_rowToSize[row]);
            return;
        }
        flushRow(row, m_maxNumElemsOnFreeList / 2);
    }
    list.push(p);
}

// @func 0x007F8080 hkThreadMemory::bufRealloc
void* ThreadMemory::bufRealloc(void* p, int oldNumBytes, int& reqNumBytesInOut)
{
    void* fresh = blockAlloc(reqNumBytesInOut);
    std::memcpy(fresh, p, std::size_t(oldNumBytes < reqNumBytesInOut ? oldNumBytes : reqNumBytesInOut));
    blockFree(p, oldNumBytes);
    return fresh;
}

// @func 0x007F71B0 hkThreadMemory::blockAllocBatch
void ThreadMemory::blockAllocBatch(void** blocksOut, int numBlocks, int blockSize)
{
    if (blockSize > kMaxCachedBlockSize) {
        m_memory->blockAllocBatch(blocksOut, numBlocks, blockSize);
        return;
    }
    for (int i = 0; i < numBlocks; ++i)
        blocksOut[i] = blockAlloc(blockSize);
}

// @func 0x007F72C8 hkThreadMemory::blockFreeBatch
void ThreadMemory::blockFreeBatch(void** blocks, int numBlocks, int blockSize)
{
    if (blockSize > kMaxCachedBlockSize) {
        m_memory->blockFreeBatch(blocks, numBlocks, blockSize);
        return;
    }
    for (int i = 0; i < numBlocks; ++i)
        blockFree(blocks[i], blockSize);
}

// @func 0x007F73E0 hkThreadMemory::getMemoryStatistics
void ThreadMemory::getMemoryStatistics(MemoryStatistics& stats)
{
    stats.allocated = stats.inUse = stats.peakInUse = -1;
    std::int64_t cached = 0;
    for (int row = 0; row < kNumRows; ++row)
        cached += std::int64_t(m_freeList[row].size) * m_rowToSize[row];
    stats.available = cached;
    stats.totalAvailable = stats.largestBlock = -1;
}

// Cached blocks were handed out at their row's size.
// @func 0x007F75A0 hkThreadMemory::getAllocatedSize
int ThreadMemory::getAllocatedSize(const void* p, int numBytes)
{
    if (numBytes <= kMaxCachedBlockSize)
        numBytes = m_rowToSize[rowOf(numBytes)];
    return m_memory->getAllocatedSize(p, numBytes);
}

// @func 0x007F7658 hkThreadMemory::releaseCachedMemory
void ThreadMemory::releaseCachedMemory()
{
    for (int row = kNumRows - 1; row >= 0; --row)
        flushRow(row, 0);
}

} // namespace hk
