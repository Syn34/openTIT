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
    virtual void Slot1() {}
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

    UserAllocator* userAllocator_14 = nullptr;
    OutOfMemoryHandler outOfMemory_18 = nullptr;
    uint32_t flags_28 = 0;
    uint32_t headerBytes_2C = 0;   // total debug header size (0 = none)
    uint32_t trailerBytes_30 = 0;
    uint32_t allocCount_34 = 0;
    uint32_t freeCount_38 = 0;
    CategoryStats stats_3C[255] = {};

    void* Allocate(uint32_t size, uint32_t category);
    void Free(void* block);

private:
    void* HeapAllocate(uint32_t size, uint32_t category, uint32_t alignment);
    void HeapFree(void* block);
};

[[noreturn]] void DefaultOutOfMemory();

}  // namespace navpower::mem
