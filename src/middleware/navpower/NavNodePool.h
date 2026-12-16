// NavPower fixed-size node pool (chunked free list), shared by the spatial structures.
#pragma once

#include <cstddef>
#include <cstdint>

namespace navpower::spatial {

// Pool of fixed-size nodes (element size, chunk length, category, chunks, free list).
// Chunks are raw heap blocks: a ChunkHeader linking them, then `perChunk_4` elements. A free
// element keeps the free-list link in its first pointer-sized word, so `elementSize_0` must
// be at least sizeof(void*) and is rounded up to pointer alignment (PC: 8 bytes, where the
// PS3 used 4-byte links).
struct NodePool {
    // Header in front of each chunk's elements, padded so elements stay max-aligned.
    struct alignas(alignof(std::max_align_t)) ChunkHeader {
        ChunkHeader* next;
    };

    uint32_t elementSize_0;
    uint32_t perChunk_4;
    uint32_t category_8;
    ChunkHeader* chunks_C;
    void* freeList_10;
    uint32_t chunkCount_14;

    // Sets the element size, chunk length and category of an empty pool.
    void Init(uint32_t elementSize, uint32_t perChunk, uint32_t category);
    void* Take();
    // Returns `node` to the free list (its first word becomes the link).
    void Give(void* node) {
        *static_cast<void**>(node) = freeList_10;
        freeList_10 = node;
    }
    // Frees every chunk (all elements become invalid).
    void FreeChunks();
    // Appends raw chunks until the pool owns `chunks` of them.
    // NOTE: as in the original, the new chunks' elements are not put on the free list.
    void ReserveChunks(int32_t chunks);
    // Element stride actually used (at least a pointer, pointer-aligned).
    uint32_t Stride() const;
};
// One chunk: a header followed by `count` elements threaded into a free list.
NodePool::ChunkHeader* AllocatePoolChunk(uint32_t elementSize, uint32_t count, uint32_t category);

}  // namespace navpower::spatial
