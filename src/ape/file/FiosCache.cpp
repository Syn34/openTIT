// openTIT - FIOS scheduler cache: block index arithmetic.
#include <cstdint>
#include "ape/file/FiosCache.h"

#include "ape/file/FiosPlatform.h"
#include "ape/file/FiosTrace.h"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstring>

namespace ape::fios::cache {

// @func 0x005E7EB0 fios::cache::GetBlockSpan
void GetBlockSpan(const CacheState& cache, const IoRequest& iop, int index, BlockSpan& out)
{
    const int64_t blockSize = cache.blockSize;
    out = BlockSpan();
    out.fileId = iop.fileId;
    out.blockOffset = (iop.offset / blockSize + index) * blockSize;
    // Only the first block starts part way in.
    if (index == 0)
        out.offsetInBlock = uint32_t(iop.offset - (iop.offset / blockSize) * blockSize);
    const int64_t room = blockSize - out.offsetInBlock;
    const int64_t remaining = iop.offset + iop.length - (out.blockOffset + out.offsetInBlock);
    out.length = uint32_t(std::min(room, remaining));
}

// @func 0x005E7FC0 fios::cache::CountBlocks
int CountBlocks(const CacheState& cache, const IoRequest& iop)
{
    if (iop.length <= 0)
        return 0;
    const int64_t blockSize = cache.blockSize;
    // Requests of (2^31 - 2) blocks or more would overflow the count.
    if (blockSize * (int64_t(INT32_MAX) - 1) <= iop.length)
        return INT32_MAX;
    const int64_t first = iop.offset / blockSize;
    const int64_t last = (iop.offset + iop.length - 1) / blockSize;
    return int(last - first + 1);
}

// @func 0x005E7FB0 fios::cache::IsCacheable
bool IsCacheable(const CacheState&, const IoRequest& iop)
{
    return (iop.opFlags & kOpFlag_NoCache) == 0;
}

// @func 0x005E7FAC fios::cache::OnRequestUpdated
void OnRequestUpdated(CacheState&, IoRequest&)
{
}

// @func 0x007B04C0 fios::cache::OnFileDescriptorOpened
void OnFileDescriptorOpened(CacheState&)
{
}

// @func 0x007B04C4 fios::cache::OnFileDescriptorClosed
void OnFileDescriptorClosed(CacheState&)
{
}

// @func 0x007B04C8 fios::cache::OnBlockFilled
void OnBlockFilled(CacheState&, int)
{
}

// @func 0x007B04D0 fios::cache::OnBlockReleased
void OnBlockReleased(CacheState&, int)
{
}

// @func 0x007B04D8 fios::cache::OnBlockRangeRead
void OnBlockRangeRead(CacheState&, int, int64_t)
{
}

// @func 0x005E8018 fios::cache::SelectVictim
int SelectVictim(CacheState& cache, bool takeFree)
{
    const uint32_t start = ++cache.victimCursor;
    int chosen = 0;
    if (cache.blockCount > 0) {
        uint64_t best = UINT64_MAX >> 1;
        for (int i = 0; i < cache.blockCount; ++i) {
            const int slot = int((start + uint32_t(i)) % uint32_t(cache.blockCount));
            const BlockSlot& block = cache.slots[slot];
            if (block.flags & kSlotFlag_Persist)
                continue;
            if (block.useStamp >= best || block.useStamp == kSlot_Filling)
                continue;
            if (block.useStamp == kSlot_Free && !takeFree)
                continue;
            chosen = slot;
            best = block.useStamp;
            if (block.useStamp == kSlot_Free)
                break;
        }
    }
    if (cache.slots && (cache.slots[chosen].flags & kSlotFlag_Persist))
        platform::Log("warning: cache persistence overflow (cache has filled with kOPF_CACHEPERSIST blocks)\n");
    cache.victimCursor = uint32_t(chosen);
    return chosen;
}

// @func 0x005E8394 fios::cache::CompareFileDescriptors
int CompareFileDescriptors(const void* a, const void* b)
{
    const FileDescriptor* left = static_cast<const FileDescriptor*>(a);
    const FileDescriptor* right = *static_cast<const FileDescriptor* const*>(b);
    if (const int byDigest = platform::CompareDigest(left->digest, right->digest))
        return byDigest;
    if (left->offset < right->offset)
        return -1;
    return left->offset > right->offset ? 1 : 0;
}

// @func 0x005E81C8 fios::cache::getCachedFileStamps
void GetCachedFileStamps(const CacheState& cache, const char* path, int64_t* modTime, int64_t* size)
{
    const platform::Digest digest = platform::PathDigest(path);
    *modTime = 0;
    *size = 0;
    int64_t oldestTime = INT64_MAX;
    int64_t oldestSize = INT64_MAX;
    for (int i = 0; i < cache.blockCount; ++i) {
        const BlockSlot& block = cache.slots[i];
        if (block.useStamp == kSlot_Free || block.useStamp == kSlot_Filling)
            continue;
        if (std::memcmp(block.digest, digest.bytes, 16) != 0)
            continue;
        oldestTime = std::min(oldestTime, block.fileModTime);
        oldestSize = std::min(oldestSize, block.fileSize);
    }
    if (oldestTime == INT64_MAX && oldestSize == INT64_MAX)
        return;
    *modTime = std::max<int64_t>(oldestTime, 1);
    *size = std::max<int64_t>(oldestSize, 1);
}

// ---------------------------------------------------------------------------
// BlockCache
// ---------------------------------------------------------------------------

BlockCache::BlockCache(uint32_t blockSize, int blockCount)
    : m_slots(size_t(std::max(blockCount, 0))), m_data(size_t(blockSize) * m_slots.size()),
      m_valid(m_slots.size(), 0)
{
    m_state.blockSize = blockSize;
    m_state.blockCount = int32_t(m_slots.size());
    m_state.slots = m_slots.data();
}

BlockCache::~BlockCache() = default;

int BlockCache::FindBlock(const uint8_t digest[16], int64_t blockOffset) const
{
    for (int i = 0; i < m_state.blockCount; ++i) {
        const BlockSlot& block = m_slots[size_t(i)];
        if (block.useStamp == kSlot_Free || block.useStamp == kSlot_Filling)
            continue;
        if (block.fileOffset == blockOffset && std::memcmp(block.digest, digest, 16) == 0)
            return i;
    }
    return -1;
}

// @func 0x005E8E60 fios::cache::evictBlock
void BlockCache::EvictSlot(int index, const char* reason)
{
    BlockSlot& block = m_slots[size_t(index)];
    if (trace::IsEnabled())
        trace::CacheEvict(-1, uint64_t(block.fileOffset), m_valid[size_t(index)], "RAM cache", index);
    (void)reason;
    block = BlockSlot();
    m_valid[size_t(index)] = 0;
}

// @func 0x007B0474 fios::cache::flush(file)
void BlockCache::Flush(const char* path)
{
    Flush(path, 0, INT64_MAX);
}

// @func 0x005E95E0 fios::cache::flushFile
void BlockCache::Flush(const char* path, int64_t offset, int64_t length)
{
    std::lock_guard<std::mutex> guard(m_lock);
    const platform::Digest digest = platform::PathDigest(path);
    const int64_t end = length > INT64_MAX - offset ? INT64_MAX : offset + length;
    const int64_t blockSize = int64_t(m_state.blockSize);
    for (size_t i = 0; i < m_slots.size(); ++i) {
        const BlockSlot& block = m_slots[i];
        if (block.useStamp == kSlot_Free || std::memcmp(block.digest, digest.bytes, 16) != 0)
            continue;
        if (block.fileOffset < end && block.fileOffset + blockSize > offset)
            EvictSlot(int(i), "cache-flushfil");
    }
}

// @func 0x005E99C0 fios::cache::flush
// Every block that holds data (free and filling ones are left alone).
void BlockCache::FlushAll()
{
    std::lock_guard<std::mutex> guard(m_lock);
    for (size_t i = 0; i < m_slots.size(); ++i) {
        if (m_slots[i].useStamp != kSlot_Free && m_slots[i].useStamp != kSlot_Filling)
            EvictSlot(int(i), "cache-flush");
    }
}

// @func 0x005E9E1C fios::cache::printStatistics
void BlockCache::PrintStatistics(const char* name) const
{
    std::lock_guard<std::mutex> guard(m_lock);
    char hitText[100];
    char fillText[100];
    float value = 0.0f;
    const char* unit = "";
    platform::ScaleByteCount(int64_t(m_hitBytes), &value, &unit);
    std::snprintf(hitText, sizeof(hitText), "%0.1f%s", double(value), unit);
    platform::ScaleByteCount(int64_t(m_fillBytes), &value, &unit);
    std::snprintf(fillText, sizeof(fillText), "%0.1f%s", double(value), unit);
    platform::Log("%s statistics:\n  Cache hits:   %-8lu (%s)\n  Cache misses: %-8lu\n  Cache fills:  %-8lu (%s)\n",
                  name, (unsigned long)m_hits, hitText, (unsigned long)m_misses, (unsigned long)m_fills, fillText);
}

size_t BlockCache::Read(const char* path, int64_t modTime, int64_t fileSize, uint64_t offset, void* dst,
                        uint64_t length, uint16_t opFlags, const FillFunction& fill)
{
    IoRequest iop;
    iop.offset = int64_t(offset);
    iop.length = int64_t(length);
    iop.opFlags = opFlags;
    if (m_state.blockCount == 0 || m_state.blockSize == 0 || !IsCacheable(m_state, iop))
        return fill(offset, dst, size_t(length));

    // Blocks recorded for an older version of the file are stale.
    {
        int64_t cachedTime = 0, cachedSize = 0;
        {
            std::lock_guard<std::mutex> guard(m_lock);
            GetCachedFileStamps(m_state, path, &cachedTime, &cachedSize);
        }
        if ((cachedTime || cachedSize) && (cachedTime != std::max<int64_t>(modTime, 1) ||
                                           cachedSize != std::max<int64_t>(fileSize, 1))) {
            platform::Log("FIOS cache auto-flushed '%s' because %s at read\n", path,
                          cachedSize != std::max<int64_t>(fileSize, 1) ? "size changed" : "date changed");
            Flush(path);
        }
    }

    const platform::Digest digest = platform::PathDigest(path);
    uint8_t* out = static_cast<uint8_t*>(dst);
    size_t copied = 0;
    const int count = CountBlocks(m_state, iop);
    std::lock_guard<std::mutex> guard(m_lock);
    for (int i = 0; i < count; ++i) {
        BlockSpan span;
        GetBlockSpan(m_state, iop, i, span);
        int slot = FindBlock(digest.bytes, span.blockOffset);
        const bool hit = slot >= 0;
        if (hit) {
            ++m_hits;
        } else {
            ++m_misses;
            slot = SelectVictim(m_state, true);
            BlockSlot& block = m_slots[size_t(slot)];
            block.useStamp = kSlot_Filling;
            uint8_t* storage = m_data.data() + size_t(slot) * m_state.blockSize;
            const size_t got = fill(uint64_t(span.blockOffset), storage, m_state.blockSize);
            if (got == 0) {
                block = BlockSlot();
                m_valid[size_t(slot)] = 0;
                break;
            }
            block.fileOffset = span.blockOffset;
            block.fileModTime = std::max<int64_t>(modTime, 1);
            block.fileSize = std::max<int64_t>(fileSize, 1);
            std::memcpy(block.digest, digest.bytes, 16);
            m_valid[size_t(slot)] = uint32_t(got);
            ++m_fills;
            m_fillBytes += got;
        }
        m_slots[size_t(slot)].useStamp = ++m_clock;
        const uint32_t held = m_valid[size_t(slot)];
        if (span.offsetInBlock >= held)
            break;
        const uint32_t n = std::min(span.length, held - span.offsetInBlock);
        std::memcpy(out + copied, m_data.data() + size_t(slot) * m_state.blockSize + span.offsetInBlock, n);
        if (hit)
            m_hitBytes += n;
        copied += n;
        if (n < span.length)
            break;   // end of file inside this block
    }
    return copied;
}

} // namespace ape::fios::cache
