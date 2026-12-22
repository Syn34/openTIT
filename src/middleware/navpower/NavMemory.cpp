#include "middleware/navpower/NavMemory.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower::mem {

namespace {
constexpr uint32_t kGuardWord = 0x03291975;
constexpr uint32_t kTrailerWord = 0xFDFDFDFD;
// Every block is at least aligned for any standard type (PC pointers and SIMD copies).
constexpr uint32_t kMinAlignment = Heap::kAlignment;

uint32_t UsableBytes(const void* raw) { return static_cast<uint32_t>(Heap::UsableSize(raw)); }
}  // namespace

// @func 0x0066FC00 MemoryManager::Shutdown
void MemoryManager::Shutdown() {
    userAllocator_14 = nullptr;
    if (!heap_10 || freeCount_38 >= allocCount_34 || !(flags_28 & kSerialHeader)) return;
    heap_10->VisitBlocks([](const void* raw, void* self) { static_cast<const MemoryManager*>(self)->ReportLeak(raw); }, this);
}

// @func 0x0066F8F4 MemoryManager::Init
void MemoryManager::Init(Heap* heap, UserAllocator* user, bool trackCategories) {
    heap_10 = heap;
    userAllocator_14 = user;
    outOfMemory_18 = nullptr;
    field_1C = 0;
    field_20 = -1;
    field_24 = -1;
    flags_28 = trackCategories ? kCategoryHeader : 0;
    headerBytes_2C = trackCategories ? 4 : 0;
    trailerBytes_30 = 0;
    allocCount_34 = 1;
    freeCount_38 = 0;
    std::memset(name_0, 0, sizeof(name_0));
    if (!heap) return;
    trailerBytes_30 = (flags_28 & kDebugFill) ? 4 : 0;
    allocCount_34 = 0;
    freeCount_38 = 0;
    if (flags_28 & kCategoryHeader) std::memset(stats_3C, 0, sizeof(stats_3C));
}

// @func 0x0066F7F4 MemoryManager::Allocate
void* MemoryManager::Allocate(uint32_t size, uint32_t category) {
    void* block = userAllocator_14 ? userAllocator_14->Allocate(size, category, 4)
                                   : HeapAllocate(size, category, 4);
    if (size != 0 && !block) {
        if (outOfMemory_18)
            outOfMemory_18();
        else
            DefaultOutOfMemory();
    }
    return block;
}

// @func 0x0066FA04 MemoryManager::AllocateAligned
void* MemoryManager::AllocateAligned(uint32_t alignment, uint32_t size, uint32_t category) {
    void* block = userAllocator_14 ? userAllocator_14->AllocateAligned(alignment, size)
                                   : HeapAllocate(size, category, alignment);
    if (reinterpret_cast<uintptr_t>(block) % alignment != 0)
        async::ReportError("CustomAlignedMalloc returned an improperly aligned block of memory and will crash\n");
    if (size != 0 && !block) {
        if (outOfMemory_18)
            outOfMemory_18();
        else
            DefaultOutOfMemory();
    }
    return block;
}

// @func 0x0066F46C MemoryManager::Free
void MemoryManager::Free(void* block) {
    if (userAllocator_14)
        userAllocator_14->Free(block);
    else
        HeapFree(block);
}

// Header layout, front to back: [guard][serial][category] then the user block, then the
// trailer guard. The user block is aligned to `alignment`; an aligned block whose header
// leaves a gap records the distance back to the raw block (high bit set) just before it.
// @func 0x0066FB40 MemoryManager::ReportLeak
void MemoryManager::ReportLeak(const void* rawBlock) const {
    // The serial follows the guard word when debug fill is on.
    const auto* words = static_cast<const uint32_t*>(rawBlock);
    const uint32_t serial = words[(flags_28 & kDebugFill) ? 1 : 0];
    if (serial == 0) return;
    const uint32_t usable = UsableBytes(rawBlock);
    async::ReportError("BFX LEAK: {%d} at %p, %d bytes long.\n", static_cast<int32_t>(serial),
                       static_cast<const uint8_t*>(rawBlock) + headerBytes_2C,
                       static_cast<int32_t>(usable - headerBytes_2C - trailerBytes_30));
}

// @func 0x0066F4DC MemoryManager::HeapAllocate
void* MemoryManager::HeapAllocate(uint32_t size, uint32_t category, uint32_t alignment) {
    if (!heap_10) heap_10 = OpenHeap(nullptr, 0);  // used before (or without) a system
    alignment = std::max(alignment, kMinAlignment);
    uint32_t pad = (headerBytes_2C != 0 && alignment > 4) ? alignment - 4 : 0;
    uint8_t* raw = static_cast<uint8_t*>(
        headerBytes_2C != 0 || alignment <= kMinAlignment
            ? heap_10->Allocate(size_t(headerBytes_2C) + size + trailerBytes_30 + pad)
            : heap_10->AllocateAligned(alignment, size_t(size) + trailerBytes_30));
    if (!raw) return nullptr;
    uintptr_t userAddr = reinterpret_cast<uintptr_t>(raw) + headerBytes_2C;
    userAddr = (userAddr + alignment - 1) & ~uintptr_t(alignment - 1);
    uint8_t* user = reinterpret_cast<uint8_t*>(userAddr);

    uint32_t* header = reinterpret_cast<uint32_t*>(raw);
    if (flags_28 & kDebugFill) *header++ = kGuardWord;
    if (flags_28 & kSerialHeader) *header++ = allocCount_34 & 0x7FFFFFFF;
    if (flags_28 & kCategoryHeader) {
        *header++ = category & 0x7FFFFFFF;
        CategoryStats& s = stats_3C[category > 0xFE ? 0xFE : category];
        uint32_t usable = UsableBytes(raw);
        ++s.allocs;
        ++s.live;
        s.bytes += usable - headerBytes_2C - trailerBytes_30;
        s.usableBytes += usable;
        if (s.peakBytes < s.bytes) s.peakBytes = s.bytes;
        if (s.peakUsableBytes < s.usableBytes) s.peakUsableBytes = s.usableBytes;
    }
    if (flags_28 & kDebugFill) {
        uint32_t usable = UsableBytes(raw);
        std::memset(raw + headerBytes_2C, 0xCD, usable - headerBytes_2C - trailerBytes_30);
        uint32_t trailer = kTrailerWord;
        std::memcpy(raw + usable - 4, &trailer, 4);
    }
    if (headerBytes_2C != 0 && user > raw + headerBytes_2C) {
        uint32_t gap = 0x80000000u | static_cast<uint32_t>(user - raw);
        std::memcpy(user - 4, &gap, 4);
    }
    ++allocCount_34;
    return user;
}

// @func 0x0066F2F0 MemoryManager::HeapFree
void MemoryManager::HeapFree(void* block) {
    if (!block) return;
    uint8_t* user = static_cast<uint8_t*>(block);
    uint8_t* raw = user;
    if (headerBytes_2C != 0) {
        uint32_t before;
        std::memcpy(&before, user - 4, 4);
        raw = (before & 0x80000000u) ? user - (before & 0x7FFFFFFF) : user - headerBytes_2C;
    }
    if (flags_28 & kCategoryHeader) {
        uint32_t category;
        std::memcpy(&category, raw + headerBytes_2C - 4, 4);
        CategoryStats& s = stats_3C[category > 0xFE ? 0xFE : category];
        uint32_t usable = UsableBytes(raw);
        --s.live;
        s.bytes -= usable - headerBytes_2C - trailerBytes_30;
        s.usableBytes -= usable;
    }
    if (flags_28 & kDebugFill) std::memset(raw, 0xDD, UsableBytes(raw));
    heap_10->Free(raw);
    ++freeCount_38;
}

// @func 0x0067B460 DefaultOutOfMemory
void DefaultOutOfMemory() {
    async::ReportError("System ran out of available heap memory and will crash\n");
    std::abort();  // the original deliberately writes through a null pointer
}

}  // namespace navpower::mem
