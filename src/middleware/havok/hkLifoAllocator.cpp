#include "hkLifoAllocator.h"

#include <algorithm>
#include <cstring>

namespace hk {

// @func 0x007D23CC hkLifoAllocator::hkLifoAllocator
LifoAllocator::LifoAllocator(int slabSize) : m_slabSize(slabSize) {}

// @func 0x007D1F98 hkLifoAllocator::~hkLifoAllocator
// @func 0x007D239C hkLifoAllocator::~hkLifoAllocator (identical copy)
LifoAllocator::~LifoAllocator() = default;

// @func 0x007D1D08 hkLifoAllocator::init
void LifoAllocator::init(MemoryAllocator* slabAllocator, MemoryAllocator* largeAllocator,
                         MemoryAllocator* internalAllocator)
{
    m_impl = new Implementation();
    m_internalAllocator = internalAllocator;
    m_slabAllocator = slabAllocator;
    m_largeAllocator = largeAllocator;
    m_cur = m_end = m_firstNonLifoEnd = nullptr;
    m_cachedEmptySlab = nullptr;
}

// @func 0x007D1DD8 hkLifoAllocator::quit
void LifoAllocator::quit()
{
    if (!m_impl)
        return;
    if (m_cur && !m_impl->slabs.empty())
        m_internalAllocator->blockFree(m_impl->slabs.front(), m_slabSize);
    if (m_cachedEmptySlab)
        m_internalAllocator->blockFree(m_cachedEmptySlab, m_slabSize);
    m_cachedEmptySlab = nullptr;
    delete m_impl;
    m_impl = nullptr;
    m_cur = m_end = m_firstNonLifoEnd = nullptr;
}

// @func 0x007D2E68 hkLifoAllocator::blockAlloc
void* LifoAllocator::blockAlloc(int numBytes)
{
    const int size = roundUp(numBytes);
    if (m_cur && m_cur + size <= m_end) {
        void* p = m_cur;
        m_cur += size;
        return p;
    }
    return allocateFromNewSlab(size);
}

// Oversized blocks bypass the slabs. Otherwise a slab is taken (the cached empty
// one when there is one); the first slab simply becomes the current one, later
// ones remember where the previous slab stood so freeing can return to it.
// @func 0x007D1FC8 hkLifoAllocator::allocateFromNewSlab
void* LifoAllocator::allocateFromNewSlab(int numBytes)
{
    if (numBytes > m_slabSize) {
        ++m_impl->numExternalAllocations;
        return m_largeAllocator->blockAlloc(numBytes);
    }
    std::uint8_t* slab = m_cachedEmptySlab;
    if (slab) {
        m_cachedEmptySlab = nullptr;
    } else if (m_impl->slabs.size() > 1) {
        ++m_impl->numExternalAllocations;
        slab = static_cast<std::uint8_t*>(m_slabAllocator->blockAlloc(m_slabSize));
    } else {
        slab = static_cast<std::uint8_t*>(m_internalAllocator->blockAlloc(m_slabSize));
    }

    if (!m_impl->slabs.empty()) {
        m_impl->slabEntries.push_back(SlabEntry{m_cur, slab, int(m_impl->slabs.size()) - 1});
        m_firstNonLifoEnd = slab;
    }
    m_cur = slab + numBytes;
    m_end = slab + m_slabSize;
    m_impl->slabs.push_back(slab);
    return slab;
}

void LifoAllocator::popToPreviousSlab()
{
    std::uint8_t* slab = m_impl->slabs.back();
    m_impl->slabs.pop_back();
    if (m_cachedEmptySlab)
        m_slabAllocator->blockFree(m_cachedEmptySlab, m_slabSize);
    m_cachedEmptySlab = slab;
    const SlabEntry entry = m_impl->slabEntries.back();
    m_impl->slabEntries.pop_back();
    m_cur = entry.previousCur;
    m_end = m_impl->slabs.back() + m_slabSize;
    m_firstNonLifoEnd = m_impl->slabEntries.empty() ? nullptr : m_impl->slabs.back();
}

// 0x007D23E8 is the out-of-line slow path of the same operation (a free that is not a
// plain pop of the current slab); the port keeps both in one function.
// @func 0x007D23E8 hkLifoAllocator::slowBlockFree
// @func 0x007D2910 hkLifoAllocator::blockFree
// NOTE: the original keeps the out-of-order frees sorted with their slab index and merges
// neighbouring ranges in place; the port keeps an unsorted list and merges on the way down.
void LifoAllocator::blockFree(void* ptr, int numBytes)
{
    if (!ptr)
        return;
    const int size = roundUp(numBytes);
    if (size > m_slabSize) {
        --m_impl->numExternalAllocations;
        m_largeAllocator->blockFree(ptr, size);
        return;
    }
    auto* p = static_cast<std::uint8_t*>(ptr);
    if (p + size != m_cur) {
        m_impl->nonLifoFrees.push_back(NonLifoFree{p, p + size});
        return;
    }
    m_cur = p;
    // Swallow out-of-order frees that now sit at the top, and step back over slabs
    // that became empty.
    for (bool progress = true; progress;) {
        progress = false;
        if (m_impl->slabs.size() > 1 && m_cur == m_impl->slabs.back()) {
            popToPreviousSlab();
            progress = true;
        }
        for (std::size_t i = 0; i < m_impl->nonLifoFrees.size(); ++i) {
            if (m_impl->nonLifoFrees[i].end == m_cur) {
                m_cur = m_impl->nonLifoFrees[i].start;
                m_impl->nonLifoFrees.erase(m_impl->nonLifoFrees.begin() + std::ptrdiff_t(i));
                progress = true;
                break;
            }
        }
    }
}

// @func 0x007D3658 hkLifoAllocator::bufAlloc
void* LifoAllocator::bufAlloc(int& reqNumBytesInOut)
{
    reqNumBytesInOut = roundUp(reqNumBytesInOut);
    return blockAlloc(reqNumBytesInOut);
}

// @func 0x007D3100 hkLifoAllocator::bufFree
void LifoAllocator::bufFree(void* p, int numBytes) { blockFree(p, numBytes); }

// @func 0x007D224C hkLifoAllocator::bufRealloc
void* LifoAllocator::bufRealloc(void* p, int oldNumBytes, int& reqNumBytesInOut)
{
    const int oldSize = roundUp(oldNumBytes);
    reqNumBytesInOut = roundUp(reqNumBytesInOut);
    auto* bytes = static_cast<std::uint8_t*>(p);
    if (bytes + oldSize == m_cur && bytes + reqNumBytesInOut <= m_end) {
        m_cur = bytes + reqNumBytesInOut;
        return p;
    }
    void* fresh = blockAlloc(reqNumBytesInOut);
    std::memcpy(fresh, p, std::size_t(std::min(oldSize, reqNumBytesInOut)));
    blockFree(p, oldSize);
    return fresh;
}

void LifoAllocator::getMemoryStatistics(MemoryStatistics& stats)
{
    stats.allocated = std::int64_t(m_impl ? m_impl->slabs.size() : 0) * m_slabSize;
    stats.inUse = m_cur && m_impl && !m_impl->slabs.empty() ? m_cur - m_impl->slabs.back() : 0;
    stats.available = m_end - m_cur;
}

} // namespace hk
