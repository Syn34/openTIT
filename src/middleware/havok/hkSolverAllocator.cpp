#include "hkSolverAllocator.h"

#include <algorithm>

namespace hk {

// Both destructor entries only tear down the lock and the allocator base: the
// solver allocator lives inside the memory system and is never heap-deleted.
// @func 0x007FD308 hkSolverAllocator::~hkSolverAllocator
// @func 0x007FD358 hkSolverAllocator::~hkSolverAllocator (deleting entry, no delete)
SolverAllocator::~SolverAllocator() = default;

// @func 0x007FD808 hkSolverAllocator::setBuffer
void SolverAllocator::setBuffer(void* buffer, int numBytes)
{
    std::lock_guard<std::recursive_mutex> guard(m_lock);
    m_bufferStart = static_cast<std::uint8_t*>(buffer);
    m_bufferEnd = m_bufferStart + numBytes;
    m_currentEnd = m_bufferStart;
    m_numAllocated = 0;
    m_peakUse = 0;
    m_freeRanges.clear();
}

bool SolverAllocator::hasRoomForAnotherRange() const
{
    // Every live allocation can leave at most one hole behind it.
    return m_numAllocated + 1 < 2 * kMaxFreeRanges - static_cast<int>(m_freeRanges.size());
}

int SolverAllocator::findBestFit(int numBytes) const
{
    int best = -1;
    int bestSize = 0x7FFFFFFF;
    for (int i = static_cast<int>(m_freeRanges.size()) - 1; i >= 0; --i) {
        int size = m_freeRanges[i].size;
        if (size >= numBytes && size < bestSize) {
            bestSize = size;
            best = i;
        }
    }
    return best;
}

void SolverAllocator::noteAllocation()
{
    ++m_numAllocated;
    int used = static_cast<int>(m_currentEnd - m_bufferStart);
    if (used > m_peakUse)
        m_peakUse = used;
}

// @func 0x007FDC20 hkSolverAllocator::blockAlloc
void* SolverAllocator::blockAlloc(int numBytes)
{
    if (numBytes == 0)
        return nullptr;
    std::lock_guard<std::recursive_mutex> guard(m_lock);
    if (!hasRoomForAnotherRange())
        return nullptr;
    int size = (numBytes + kBlockAlign - 1) & ~(kBlockAlign - 1);

    int best = findBestFit(size);
    if (best >= 0) {
        FreeRange& range = m_freeRanges[best];
        std::uint8_t* p = range.start;
        if (range.size == size) {
            m_freeRanges.erase(m_freeRanges.begin() + best);
        } else {
            range.start += size;
            range.size -= size;
        }
        noteAllocation();
        return p;
    }
    if (m_bufferEnd - m_currentEnd < size)
        return nullptr;
    std::uint8_t* p = m_currentEnd;
    m_currentEnd += size;
    noteAllocation();
    return p;
}

// @func 0x007FD220 hkSolverAllocator::blockFree
void SolverAllocator::blockFree(void* p, int numBytes)
{
    if (p && numBytes)
        bufFree(p, (numBytes + kBlockAlign - 1) & ~(kBlockAlign - 1));
}

// Best fit like blockAlloc, but a buffer may get more than it asked for: a range
// is only split when it is over 1.5x the request and the request is large.
// @func 0x007FD960 hkSolverAllocator::bufAlloc
void* SolverAllocator::bufAlloc(int& reqNumBytesInOut)
{
    std::lock_guard<std::recursive_mutex> guard(m_lock);
    if (!hasRoomForAnotherRange())
        return nullptr;
    int size = reqNumBytesInOut;

    int best = findBestFit(size);
    if (best >= 0) {
        FreeRange& range = m_freeRanges[best];
        std::uint8_t* p = range.start;
        if (2 * range.size > 3 * size && size > kMinSplitSize) {
            range.start += size;
            range.size -= size;
        } else {
            reqNumBytesInOut = range.size;
            m_freeRanges.erase(m_freeRanges.begin() + best);
        }
        noteAllocation();
        return p;
    }
    if (m_bufferEnd - m_currentEnd < size)
        return nullptr;
    std::uint8_t* p = m_currentEnd;
    m_currentEnd += size;
    noteAllocation();
    return p;
}

// A range ending at the bump pointer lowers it (and swallows free ranges that
// now end there); anything else is merged into the sorted free table.
// @func 0x007FD3A8 hkSolverAllocator::bufFree
void SolverAllocator::bufFree(void* ptr, int numBytes)
{
    std::lock_guard<std::recursive_mutex> guard(m_lock);
    auto* p = static_cast<std::uint8_t*>(ptr);
    std::uint8_t* end = p + numBytes;
    --m_numAllocated;

    if (end == m_currentEnd) {
        m_currentEnd = p;
        while (!m_freeRanges.empty() && m_freeRanges.back().start + m_freeRanges.back().size == m_currentEnd) {
            m_currentEnd = m_freeRanges.back().start;
            m_freeRanges.pop_back();
        }
        return;
    }

    auto next = std::lower_bound(m_freeRanges.begin(), m_freeRanges.end(), p,
                                 [](const FreeRange& r, std::uint8_t* q) { return r.start < q; });
    if (next != m_freeRanges.begin()) {
        auto prev = next - 1;
        if (prev->start + prev->size == p) {
            prev->size += numBytes;
            if (next != m_freeRanges.end() && next->start == end) {
                prev->size += next->size;
                m_freeRanges.erase(next);
            }
            return;
        }
    }
    if (next != m_freeRanges.end() && next->start == end) {
        next->start = p;
        next->size += numBytes;
        return;
    }
    m_freeRanges.insert(next, FreeRange{p, numBytes});
}

void SolverAllocator::getMemoryStatistics(MemoryStatistics& stats)
{
    stats.allocated = m_bufferEnd - m_bufferStart;
    stats.inUse = m_currentEnd - m_bufferStart;
    stats.peakInUse = m_peakUse;
    stats.available = m_bufferEnd - m_currentEnd;
}

} // namespace hk
