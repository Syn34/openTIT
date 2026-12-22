// NavPower's own heap: used when the game hands NavPower a block of memory (or nothing)
// instead of an allocator. The heap works inside that block, grows by mapping further
// segments when it is full, gives grown segments back once enough of them stand empty, and
// returns everything at once when it is destroyed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>

namespace navpower::mem {

class Heap {
public:
    static constexpr size_t kAlignment = 16;            // every block (SIMD copies need it)
    static constexpr size_t kGranularity = 0x100000;    // segments are mapped in whole MiB
    static constexpr size_t kTrimThreshold = 0x200000;  // empty grown memory kept for reuse

    // A heap of its own memory with room for at least `capacity` bytes. Null when the memory
    // cannot be had.
    static Heap* Create(size_t capacity);
    // A heap inside [base, base + size): the heap object itself lives at the front. Null when
    // the block is too small to be a heap. `locked` serialises every call.
    static Heap* CreateOnBuffer(void* base, size_t size, bool locked);

    void* Allocate(size_t size);
    void* AllocateAligned(size_t alignment, size_t size);
    void Free(void* block);
    // Bytes usable in an allocated block (at least the size asked for).
    static size_t UsableSize(const void* block);
    // Returns the grown segments and the heap itself; blocks still allocated go with them.
    // Reports the number of bytes given back to the system.
    size_t Destroy();

    // Calls `visit` for every block still allocated, segment by segment.
    void VisitBlocks(void (*visit)(const void* block, void* user), void* user);
    size_t Footprint() const { return m_footprint; }

private:
    struct Chunk;
    struct FreeChunk;
    struct Segment;
    static constexpr int kBinCount = 48;

    Heap() = default;
    static void* MapSegment(size_t bytes);
    static void UnmapSegment(void* memory, size_t bytes);
    static int BinOf(size_t size);

    void AddSegment(void* memory, size_t bytes, bool owned);
    void Insert(Chunk* chunk);
    void Remove(FreeChunk* chunk);
    Chunk* Take(size_t chunkSize);
    void SplitTail(Chunk* chunk, size_t chunkSize);
    Chunk* Coalesce(Chunk* chunk);
    void Trim(Chunk* chunk);
    void* AllocateUnlocked(size_t size);
    void FreeUnlocked(void* block);
    std::unique_lock<std::mutex> Guard();

    FreeChunk* m_bins[kBinCount] = {};
    Segment* m_segments = nullptr;
    size_t m_footprint = 0;
    size_t m_emptyGrown = 0;    // bytes of grown segments without any block
    void* m_ownMemory = nullptr;  // the mapped block holding the heap object, if it is ours
    size_t m_ownBytes = 0;
    bool m_locked = false;
    std::mutex m_mutex;
};

// The heap of a memory manager: on the game's block, or on its own memory of `size` bytes.
Heap* OpenHeap(void* base, size_t size);
void CloseHeap(Heap* heap);

}  // namespace navpower::mem
