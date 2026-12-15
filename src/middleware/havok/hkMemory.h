// Havok 2011.3 memory routing for the PC port.
//
// Havok routes every allocation through a per-thread hkMemoryRouter, which hands out
// four allocators: a LIFO stack allocator, temp, heap and debug. Containers allocate via
// tiny "container allocator" objects (hkContainerTempAllocator / Heap / Debug) whose
// methods simply forward to the corresponding allocator of the calling thread's router.
#pragma once
#include <cstddef>
#include <cstdint>

namespace hk {

struct MemoryStatistics {
    int64_t allocated = 0;
    int64_t inUse = 0;
    int64_t peakInUse = 0;
    int64_t available = 0;
    int64_t totalAvailable = 0;
    int64_t largestBlock = 0;
};

// Abstract allocator interface (hkMemoryAllocator). The virtual order matches the
// original vtable: blockAlloc, blockFree, bufAlloc, bufFree, bufRealloc, blockAllocBatch,
// blockFreeBatch, getMemoryStatistics, getAllocatedSize.
class MemoryAllocator {
public:
    virtual ~MemoryAllocator();
    virtual void* blockAlloc(int numBytes) = 0;
    virtual void blockFree(void* p, int numBytes) = 0;
    // Buffer interface; by default a buffer is a block of exactly the requested size.
    virtual void* bufAlloc(int& reqNumBytesInOut);
    virtual void bufFree(void* p, int numBytes);
    // Default: a new buffer, the common prefix copied, the old one freed.
    virtual void* bufRealloc(void* p, int oldNumBytes, int& reqNumBytesInOut);
    virtual void blockAllocBatch(void** blocksOut, int numBlocks, int blockSize);
    virtual void blockFreeBatch(void** blocks, int numBlocks, int blockSize);
    virtual void getMemoryStatistics(MemoryStatistics& stats) = 0;
    virtual int getAllocatedSize(const void* p, int numBytes) = 0;
};

// Per-thread allocator set (hkMemoryRouter). The original keeps the instance in a TLS slot.
class LifoAllocator;

class MemoryRouter {
public:
    // Creates the router with its own 16 KB-slab stack allocator and no allocators
    // attached yet.
    MemoryRouter();
    ~MemoryRouter();
    MemoryRouter(const MemoryRouter&) = delete;
    MemoryRouter& operator=(const MemoryRouter&) = delete;

    // The per-thread stack (LIFO) allocator owned by the router.
    LifoAllocator& stack() const { return *m_stack; }
    void* userData() const { return m_userData; }
    void setUserData(void* data) { m_userData = data; }

    static MemoryRouter& getInstance();
    static MemoryRouter* getInstancePtr();
    static void replaceInstance(MemoryRouter* router);

    MemoryAllocator& temp() const { return *m_temp; }
    MemoryAllocator& heap() const { return *m_heap; }
    MemoryAllocator& debug() const { return *m_debug; }
    MemoryAllocator& solver() const { return *m_solver; }

    void setTemp(MemoryAllocator* a) { m_temp = a; }
    void setHeap(MemoryAllocator* a) { m_heap = a; }
    void setDebug(MemoryAllocator* a) { m_debug = a; }
    void setSolver(MemoryAllocator* a) { m_solver = a; }

private:
    MemoryAllocator* m_temp = nullptr;
    MemoryAllocator* m_heap = nullptr;
    MemoryAllocator* m_debug = nullptr;
    MemoryAllocator* m_solver = nullptr;
    LifoAllocator* m_stack = nullptr;
    void* m_userData = nullptr;
};

// Forwarding allocator used by hk::Array and friends. Which router allocator it uses
// is selected by the template parameter (one class per original container allocator).
enum class RouterSlot { Temp, Heap, Debug };

template <RouterSlot Slot>
class ContainerAllocator final : public MemoryAllocator {
public:
    ~ContainerAllocator() override;
    // @func 0x007CC4D4 hkContainerTempAllocator::Allocator::blockAlloc
    // @func 0x007CC528 hkContainerHeapAllocator::Allocator::blockAlloc
    // @func 0x007CC954 hkContainerDebugAllocator::Allocator::blockAlloc
    void* blockAlloc(int numBytes) override { return target().blockAlloc(numBytes); }
    // @func 0x007CC76C hkContainerTempAllocator::Allocator::blockFree
    // @func 0x007CCAA0 hkContainerHeapAllocator::Allocator::blockFree
    // @func 0x007CC904 hkContainerDebugAllocator::Allocator::blockFree
    void blockFree(void* p, int numBytes) override { target().blockFree(p, numBytes); }
    // @func 0x007CC718 hkContainerTempAllocator::Allocator::bufAlloc
    // @func 0x007CCA4C hkContainerHeapAllocator::Allocator::bufAlloc
    // @func 0x007CC8B0 hkContainerDebugAllocator::Allocator::bufAlloc
    void* bufAlloc(int& n) override { return target().bufAlloc(n); }
    // @func 0x007CC6C8 hkContainerTempAllocator::Allocator::bufFree
    // @func 0x007CC9FC hkContainerHeapAllocator::Allocator::bufFree
    // @func 0x007CC860 hkContainerDebugAllocator::Allocator::bufFree
    void bufFree(void* p, int numBytes) override { target().bufFree(p, numBytes); }
    // @func 0x007CC674 hkContainerTempAllocator::Allocator::bufRealloc
    // @func 0x007CC9A8 hkContainerHeapAllocator::Allocator::bufRealloc
    // @func 0x007CC57C hkContainerDebugAllocator::Allocator::bufRealloc
    void* bufRealloc(void* p, int oldBytes, int& n) override { return target().bufRealloc(p, oldBytes, n); }
    // @func 0x007CC624 hkContainerTempAllocator::Allocator::getMemoryStatistics
    // @func 0x007CC810 hkContainerHeapAllocator::Allocator::getMemoryStatistics
    // @func 0x007CCB44 hkContainerDebugAllocator::Allocator::getMemoryStatistics
    void getMemoryStatistics(MemoryStatistics& s) override { target().getMemoryStatistics(s); }
    // @func 0x007CC5D0 hkContainerTempAllocator::Allocator::getAllocatedSize
    // @func 0x007CC7BC hkContainerHeapAllocator::Allocator::getAllocatedSize
    // @func 0x007CCAF0 hkContainerDebugAllocator::Allocator::getAllocatedSize
    int getAllocatedSize(const void* p, int numBytes) override { return target().getAllocatedSize(p, numBytes); }

    static ContainerAllocator s_alloc;

private:
    static MemoryAllocator& target();
};

// hkMemoryRouter::easyAlloc / easyFree: allocations that remember their own size and
// allocator in a 16-byte header in front of the returned block.
void* easyAlloc(MemoryAllocator& alloc, int numBytes);
void easyFree(MemoryAllocator& alloc, void* p);
// hkMemoryRouter::alignedAlloc / alignedFree: like easyAlloc, aligned to a power of two.
void* alignedAlloc(MemoryAllocator& alloc, int numBytes, int alignment);
void alignedFree(MemoryAllocator& alloc, void* p);

using ContainerTempAllocator = ContainerAllocator<RouterSlot::Temp>;
using ContainerHeapAllocator = ContainerAllocator<RouterSlot::Heap>;
using ContainerDebugAllocator = ContainerAllocator<RouterSlot::Debug>;

} // namespace hk
