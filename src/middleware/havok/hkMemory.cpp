#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkLifoAllocator.h"

#include <cstring>

namespace hk {

// ---------------------------------------------------------------------------
// MemoryAllocator

// @func 0x007D1CE4 hkMemoryAllocator::~hkMemoryAllocator
MemoryAllocator::~MemoryAllocator() = default;

// @func 0x007D19E4 hkMemoryAllocator::bufAlloc
// @func 0x007F7120 hkMemoryAllocator::bufAlloc (identical copy)
void* MemoryAllocator::bufAlloc(int& reqNumBytesInOut) { return blockAlloc(reqNumBytesInOut); }

// @func 0x007D1A30 hkMemoryAllocator::bufFree
// @func 0x007F716C hkMemoryAllocator::bufFree (identical copy)
void MemoryAllocator::bufFree(void* p, int numBytes) { blockFree(p, numBytes); }

// @func 0x007D1BE0 hkMemoryAllocator::bufRealloc
void* MemoryAllocator::bufRealloc(void* p, int oldNumBytes, int& reqNumBytesInOut)
{
    const int oldSize = oldNumBytes;
    void* q = bufAlloc(reqNumBytesInOut);
    if (q)
        std::memcpy(q, p, std::size_t(oldSize < reqNumBytesInOut ? oldSize : reqNumBytesInOut));
    bufFree(p, oldSize);
    return q;
}

// Default batch allocation: one blockAlloc per block.
// @func 0x007D1A70 hkMemoryAllocator::blockAllocBatch
void MemoryAllocator::blockAllocBatch(void** blocksOut, int numBlocks, int blockSize)
{
    for (int i = 0; i < numBlocks; ++i)
        blocksOut[i] = blockAlloc(blockSize);
}

// Default batch free: one blockFree per non-null block.
// @func 0x007D1B20 hkMemoryAllocator::blockFreeBatch
void MemoryAllocator::blockFreeBatch(void** blocks, int numBlocks, int blockSize)
{
    for (int i = 0; i < numBlocks; ++i)
        if (blocks[i])
            blockFree(blocks[i], blockSize);
}

// ---------------------------------------------------------------------------
// MemoryRouter

namespace {
thread_local MemoryRouter* t_router = nullptr;
}

MemoryRouter* MemoryRouter::getInstancePtr() { return t_router; }
MemoryRouter& MemoryRouter::getInstance() { return *t_router; }
// @func 0x007D3AF0 hkMemoryRouter::hkMemoryRouter
MemoryRouter::MemoryRouter() : m_stack(new LifoAllocator(16 * 1024)) {}

MemoryRouter::~MemoryRouter() { delete m_stack; }

// @func 0x007D38F8 hkMemoryRouter::replaceInstance
void MemoryRouter::replaceInstance(MemoryRouter* router) { t_router = router; }

// ---------------------------------------------------------------------------
// Container allocators. The original has three separate classes; each method is a
// one-line forward to the thread's router. The deleting destructors (0x007CC3BC,
// 0x007CC430, 0x007CCBF4) free the 4-byte object through the router heap; here the
// compiler-generated deleting destructor does the same through operator delete.

template <> MemoryAllocator& ContainerTempAllocator::target() { return MemoryRouter::getInstance().temp(); }
template <> MemoryAllocator& ContainerHeapAllocator::target() { return MemoryRouter::getInstance().heap(); }
template <> MemoryAllocator& ContainerDebugAllocator::target() { return MemoryRouter::getInstance().debug(); }

// @func 0x007CCBC4 hkContainerTempAllocator::Allocator::~Allocator
// @func 0x007CC3BC hkContainerTempAllocator::Allocator::~Allocator (deleting)
// @func 0x007CC4A4 hkContainerHeapAllocator::Allocator::~Allocator
// @func 0x007CCBF4 hkContainerHeapAllocator::Allocator::~Allocator (deleting)
// @func 0x007CCB94 hkContainerDebugAllocator::Allocator::~Allocator
// @func 0x007CC430 hkContainerDebugAllocator::Allocator::~Allocator (deleting)
template <RouterSlot Slot> ContainerAllocator<Slot>::~ContainerAllocator() = default;
// The three container allocator singletons; the original's start-up entry installed
// their vtables and its shutdown entry ran their destructors (C++ static storage here).
// @func 0x007CCD50 _GLOBAL__I_hkContainerAllocators (static init: temp/heap/debug s_alloc)
// @func 0x007CCD40 _GLOBAL__D_hkContainerAllocators (static destruction: temp/heap/debug s_alloc)
template <RouterSlot Slot> ContainerAllocator<Slot> ContainerAllocator<Slot>::s_alloc;

template class ContainerAllocator<RouterSlot::Temp>;
template class ContainerAllocator<RouterSlot::Heap>;
template class ContainerAllocator<RouterSlot::Debug>;

namespace {
struct EasyHeader {
    MemoryAllocator* allocator;
    int numBytes;
};
static_assert(sizeof(EasyHeader) <= 16, "header must fit the 16-byte prefix");
constexpr int kEasyHeaderBytes = 16;
} // namespace

// @func 0x007D3A14 hkMemoryRouter::easyAlloc
void* easyAlloc(MemoryAllocator& alloc, int numBytes)
{
    auto* block = static_cast<unsigned char*>(alloc.blockAlloc(numBytes + kEasyHeaderBytes));
    auto* header = reinterpret_cast<EasyHeader*>(block);
    header->allocator = &alloc;
    header->numBytes = numBytes;
    return block + kEasyHeaderBytes;
}

// @func 0x007D3A84 hkMemoryRouter::easyFree
void easyFree(MemoryAllocator& alloc, void* p)
{
    if (!p)
        return;
    auto* block = static_cast<unsigned char*>(p) - kEasyHeaderBytes;
    auto* header = reinterpret_cast<EasyHeader*>(block);
    header->allocator = nullptr;
    alloc.blockFree(block, header->numBytes + kEasyHeaderBytes);
}

namespace {
// What an aligned allocation keeps in the 16 bytes in front of the pointer it
// hands out: the allocator, the size asked of it (minus this header) and how far
// the aligned pointer sits from the start of the block.
struct AlignedHeader {
    MemoryAllocator* allocator;
    int numBytes;
    int offset;
};
static_assert(sizeof(AlignedHeader) <= 16, "header must fit the 16-byte prefix");
} // namespace

// @func 0x007D3908 hkMemoryRouter::alignedAlloc
void* alignedAlloc(MemoryAllocator& alloc, int numBytes, int alignment)
{
    const int total = numBytes + alignment;
    auto* block = static_cast<unsigned char*>(alloc.blockAlloc(total + 16));
    const std::uintptr_t aligned =
        (reinterpret_cast<std::uintptr_t>(block) + alignment + 15) & ~std::uintptr_t(alignment - 1);
    auto* p = reinterpret_cast<unsigned char*>(aligned);
    auto* header = reinterpret_cast<AlignedHeader*>(p - 16);
    header->allocator = &alloc;
    header->numBytes = total;
    header->offset = int(p - block);
    return p;
}

// @func 0x007D39A0 hkMemoryRouter::alignedFree
void alignedFree(MemoryAllocator& alloc, void* p)
{
    if (!p)
        return;
    auto* header = reinterpret_cast<AlignedHeader*>(static_cast<unsigned char*>(p) - 16);
    header->allocator = nullptr;
    alloc.blockFree(static_cast<unsigned char*>(p) - header->offset, header->numBytes + 16);
}

} // namespace hk
