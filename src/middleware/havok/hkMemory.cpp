#include "middleware/havok/hkMemory.h"

namespace hk {

// ---------------------------------------------------------------------------
// MemoryAllocator

// @func 0x007D1CE4 hkMemoryAllocator::~hkMemoryAllocator
MemoryAllocator::~MemoryAllocator() = default;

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
template <RouterSlot Slot> ContainerAllocator<Slot> ContainerAllocator<Slot>::s_alloc;

template class ContainerAllocator<RouterSlot::Temp>;
template class ContainerAllocator<RouterSlot::Heap>;
template class ContainerAllocator<RouterSlot::Debug>;

} // namespace hk
