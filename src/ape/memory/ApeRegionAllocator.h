// openTIT - Allocator managing a caller-supplied memory region.
//
// The console links dlmalloc 2.8 and builds an "mspace" inside a region for
// each engine heap that has its own memory (the audio banks, the heaps of
// memory classes 4/5). This is the PC replacement: a boundary-tag allocator
// whose blocks are carved out of the region itself, with coalescing on free
// and aligned allocation. NOTE: dlmalloc keeps size-binned free lists and a
// tree of large chunks; here one address-ordered free list with first fit is
// used, which gives the same results for these few long-lived heaps.
#pragma once

#include <cstddef>
#include <cstdint>

namespace ape {

class RegionAllocator {
public:
    // Granularity of every block (header included).
    static constexpr size_t kAlign = 16;

    // System parameters shared by all allocators (dlmalloc's mparams).
    struct Params {
        size_t pageSize = 0x1000;
        size_t granularity = 0x1000;
        size_t trimThreshold = size_t(2) << 20;
    };
    static const Params& GetParams();

    // Takes over [base, base + size). Fails (returns false) when the region
    // cannot even hold the bookkeeping of one block.
    bool Create(void* base, size_t size);
    void Reset();
    bool IsValid() const { return m_first != nullptr; }

    // Allocates 'size' bytes (aligned to kAlign, or to 'align', rounded up
    // to a power of two). Null when no free block can hold the request.
    void* Allocate(size_t size);
    void* AllocateAligned(size_t size, size_t align);
    // Returns a block; neighbouring free blocks merge with it.
    void Free(void* ptr);
    // Bytes taken by a live block (header included), 0 for null.
    static size_t BlockSize(const void* ptr);

    size_t RegionSize() const { return m_regionSize; }

private:
    struct Chunk;
    void* AllocateChunk(size_t need, size_t align);
    Chunk* FindFreeChunk(size_t need, size_t align, uintptr_t* payload) const;
    void Unlink(Chunk* chunk);
    void InsertFree(Chunk* chunk);
    Chunk* SplitFront(Chunk* chunk, size_t frontSize);
    void SplitBack(Chunk* chunk, size_t keep);

    Chunk* m_first = nullptr;      // first chunk of the region
    Chunk* m_end = nullptr;        // zero-size sentinel after the last chunk
    Chunk* m_freeList = nullptr;   // free chunks in address order
    size_t m_regionSize = 0;
};

} // namespace ape
