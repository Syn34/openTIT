// openTIT - FIOS scheduler cache: block index arithmetic.
//
// On the console FIOS can put a block cache ("HDD cache" on /dev_hdd1 or a
// "RAM cache") between the scheduler and the disc media (the cache media
// layer, vtable 0x00F17690). A cached file is split into fixed-size blocks;
// each request is served block by block, and the index records for every
// block slot which file / offset it holds and when it was last used. The
// PC scheduler reads the host file system directly and needs no cache, so
// only the index bookkeeping is kept here, as plain functions over the
// layer's state.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

namespace ape::fios::cache {

// The part of an I/O request the cache looks at (FIOS mediaioprequest).
struct IoRequest {
    uint32_t fileId = 0;     // +0x08 identifies the open file
    int64_t offset = 0;      // +0x30
    int64_t length = 0;      // +0x40
    uint16_t opFlags = 0;    // +0x54
};
// Op flag: do not cache this request (FIOS kOPF_NOCACHE).
constexpr uint16_t kOpFlag_NoCache = 0x0008;

// One request's share of one cache block.
struct BlockSpan {
    uint32_t fileId = 0;
    int64_t blockOffset = 0;      // file offset of the block
    uint32_t offsetInBlock = 0;   // where the request starts inside it
    uint32_t length = 0;          // bytes of the request inside it
};

// Block slot states kept in the slot's use stamp; any other value is the
// last-use time of a valid block.
constexpr uint64_t kSlot_Free = 2;
constexpr uint64_t kSlot_Filling = 3;

struct BlockSlot {                // 0x38 bytes on the console
    uint64_t useStamp = kSlot_Free;   // +0x00
    // Stamps of the file when the block was filled, checked on open to
    // auto-flush blocks of files that changed.
    // NOTE: modification time and size by the "auto-flushed ... because %s"
    // messages; the exact stat fields are not confirmed.
    int64_t fileModTime = 0;          // +0x08
    int64_t fileSize = 0;             // +0x10
    int64_t fileOffset = 0;           // +0x18
    uint64_t flags = 0;               // +0x20 bit 63: kOPF_CACHEPERSIST block
    uint8_t digest[16] = {};          // +0x28 path digest of the owning file
};
constexpr uint64_t kSlotFlag_Persist = 1ull << 63;

struct CacheState {
    uint32_t blockSize = 0;       // +0xDC
    int32_t blockCount = 0;       // +0xE0
    BlockSlot* slots = nullptr;   // +0xE4
    uint32_t victimCursor = 0;    // +0xEC advanced atomically on the console
};

// An open cached file's descriptor, as sorted for the index file.
struct FileDescriptor {
    int64_t offset = 0;           // +0x18
    uint8_t digest[16] = {};      // +0x28
};

// Span of request `iop` inside its `index`-th block (counted from the block
// holding the first byte).
void GetBlockSpan(const CacheState& cache, const IoRequest& iop, int index, BlockSpan& out);
// Number of blocks the request touches (0 for an empty request, INT32_MAX
// when the count would not fit).
int CountBlocks(const CacheState& cache, const IoRequest& iop);
// Whether the request may go through the cache.
bool IsCacheable(const CacheState& cache, const IoRequest& iop);
// Picks the slot to refill: the least recently used block that is not
// persistent and not being filled, searching round robin from the cursor.
// With `takeFree`, a free slot is taken as soon as one is seen; otherwise
// free slots are skipped. Warns when only persistent blocks were left.
int SelectVictim(CacheState& cache, bool takeFree);
// bsearch ordering of a descriptor key against an entry of a table of
// descriptor pointers: by path digest, then by offset.
int CompareFileDescriptors(const void* a, const void* b);
// The cache layer's per-request notification hook; the cache needs nothing.
void OnRequestUpdated(CacheState& cache, IoRequest& iop);
// The cache layer's other notification hooks (virtual slots 12, 13 and
// 15-17 of fios::cache, all empty: the RAM cache keeps no per-file or
// per-block bookkeeping beyond its slots). NOTE: the event names are inferred
// from their vtable positions (next to updateFileDescriptor and evictBlock).
void OnFileDescriptorOpened(CacheState& cache);
void OnFileDescriptorClosed(CacheState& cache);
void OnBlockFilled(CacheState& cache, int block);
void OnBlockReleased(CacheState& cache, int block);
void OnBlockRangeRead(CacheState& cache, int block, int64_t offset);
// The oldest stamps recorded by the valid blocks of `path` (each at least
// 1); both 0 when no block of the file is cached.
void GetCachedFileStamps(const CacheState& cache, const char* path, int64_t* modTime, int64_t* size);

// A RAM block cache in front of the scheduler's reads (the console's
// "RAM cache" configuration of the cache layer). Blocks are keyed by the
// file's path digest and block offset and replaced least recently used.
class BlockCache {
public:
    // Reads `length` bytes at `offset` from the file into `dst`; returns the
    // bytes read.
    using FillFunction = std::function<size_t(uint64_t offset, void* dst, size_t length)>;

    BlockCache(uint32_t blockSize, int blockCount);
    ~BlockCache();

    // Serves a read through the cache. `modTime` / `fileSize` identify the
    // file's current contents: blocks recorded with other stamps are flushed
    // first. Returns the bytes copied to `dst`.
    size_t Read(const char* path, int64_t modTime, int64_t fileSize, uint64_t offset, void* dst,
                uint64_t length, uint16_t opFlags, const FillFunction& fill);
    // Drops every block of `path`.
    void Flush(const char* path);
    // Drops the blocks of `path` that overlap [offset, offset + length).
    void Flush(const char* path, int64_t offset, int64_t length);
    // Drops every block.
    void FlushAll();
    // Logs "<name> statistics:" with hits, misses and fills.
    void PrintStatistics(const char* name) const;

    uint64_t Hits() const { return m_hits; }
    uint64_t Misses() const { return m_misses; }
    uint64_t Fills() const { return m_fills; }

private:
    // Frees slot `index` (lock held); traced as an eviction for `reason`.
    void EvictSlot(int index, const char* reason);
    int FindBlock(const uint8_t digest[16], int64_t blockOffset) const;

    CacheState m_state;
    std::vector<BlockSlot> m_slots;
    std::vector<uint8_t> m_data;      // blockCount x blockSize
    std::vector<uint32_t> m_valid;    // bytes held by each slot
    uint64_t m_clock = kSlot_Filling; // use stamps start above the state values
    uint64_t m_hits = 0;
    uint64_t m_misses = 0;
    uint64_t m_fills = 0;
    uint64_t m_hitBytes = 0;
    uint64_t m_fillBytes = 0;
    mutable std::mutex m_lock;
};

} // namespace ape::fios::cache
