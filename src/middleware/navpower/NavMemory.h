// NavPower (bfx) memory manager. Every NavPower allocation goes through one manager that
// either forwards to an allocator supplied by the game or uses its own heap, optionally
// adding debug headers (guard word, allocation serial, category), fill patterns and a
// trailing guard, and keeping per-category statistics.
// NOTE: the original's own heap is a dlmalloc-style allocator; the port backs it with the
// host heap (a hidden size prefix stands in for the dlmalloc block header).
#pragma once

#include <cstdint>

namespace navpower::mem {

// Allocator interface the game can install (slot 0 allocate, slot 2 free).
struct UserAllocator {
    virtual void* Allocate(uint32_t size, uint32_t category, uint32_t alignment) = 0;
    // NOTE: the original passes (alignment, size, alignment); the category is not forwarded.
    virtual void* AllocateAligned(uint32_t alignment, uint32_t size) { return Allocate(size, 0, alignment); }
    virtual void Free(void* block) = 0;
};

struct CategoryStats {      // 0x18 bytes each, 255 categories
    uint32_t allocs;        // total allocations
    uint32_t live;          // outstanding blocks
    uint32_t bytes;         // requested bytes outstanding
    uint32_t usableBytes;   // usable bytes outstanding
    uint32_t peakBytes;
    uint32_t peakUsableBytes;
};

struct MemoryManager {
    enum Flags : uint32_t {
        kSerialHeader = 1u << 0,    // 4-byte allocation serial before the block
        kDebugFill = 1u << 1,       // guard word, 0xCD on alloc, 0xDD on free, 0xFDFDFDFD trailer
        kCategoryHeader = 1u << 2,  // 4-byte category before the block + statistics
    };
    using OutOfMemoryHandler = void (*)();

    uint8_t name_0[16] = {};
    void* heap_10 = nullptr;  // own heap region (NOTE: unused by the port's host-backed heap)
    UserAllocator* userAllocator_14 = nullptr;
    OutOfMemoryHandler outOfMemory_18 = nullptr;
    uint32_t field_1C = 0;
    int32_t field_20 = -1;
    int8_t field_24 = -1;
    uint32_t flags_28 = 0;
    uint32_t headerBytes_2C = 0;   // total debug header size (0 = none)
    uint32_t trailerBytes_30 = 0;
    uint32_t allocCount_34 = 0;
    uint32_t freeCount_38 = 0;
    CategoryStats stats_3C[255] = {};

    // Resets the manager for a heap region and/or a game allocator; `trackCategories` adds
    // the category header and clears the statistics.
    void Init(void* heap, UserAllocator* user, bool trackCategories);
    void* Allocate(uint32_t size, uint32_t category);
    // Allocation with an explicit alignment; a misaligned block from the game allocator is
    // reported (the original then crashes on purpose).
    void* AllocateAligned(uint32_t alignment, uint32_t size, uint32_t category);
    void Free(void* block);
    // End of the system: with allocation serials on, reports every block still allocated on the
    // own heap. NOTE: the original also destroys the manager's own mutex (field_1C); the
    // port's heap needs none.
    void Shutdown();
    // Reports a still-allocated own-heap block (raw start, header included) when it carries
    // an allocation serial: "BFX LEAK: {serial} at <user pointer>, <size> bytes long."
    void ReportLeak(const void* rawBlock) const;

private:
    void* HeapAllocate(uint32_t size, uint32_t category, uint32_t alignment);
    void HeapFree(void* block);
};

// Calls `visit` for every block allocated on the own heap (newest first).
void VisitHeapBlocks(void (*visit)(const void* rawBlock, void* user), void* user);

[[noreturn]] void DefaultOutOfMemory();

}  // namespace navpower::mem
