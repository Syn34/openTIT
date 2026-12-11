// hkMemorySystem / hkFreeListMemorySystem: the process-wide memory set-up that creates
// the per-thread routers. The port's allocators live in hkMemory.h; these classes only
// model the query and maintenance entry points that forward to the heap allocator.
#pragma once
#include <cstdint>

namespace hk {

class MemoryRouter;

using Result = int; // hkResult: 0 = success, 1 = failure
constexpr Result kSuccess = 0;
constexpr Result kFailure = 1;

// hkMemoryAllocator::ExtendedInterface: optional maintenance interface of a heap.
class HeapExtendedInterface {
public:
    using MemoryWalkCallback = void (*)(void* start, std::uint32_t size, bool allocated, int pool, void* param);

    virtual ~HeapExtendedInterface() = default;
    virtual void garbageCollect() = 0;
    virtual void incrementalGarbageCollect(int numBlocks) = 0;
    virtual Result setMemorySoftLimit(std::uint32_t maxMemory) = 0;
    virtual std::uint32_t getMemorySoftLimit() const = 0;
    virtual bool canAllocTotal(int numBytes) = 0;
    virtual Result walkMemory(MemoryWalkCallback callback, void* param) = 0;
};

class MemorySystem {
public:
    virtual ~MemorySystem() = default;
    // Collects the calling thread's caches, then the shared heap.
    virtual void garbageCollectThread(MemoryRouter& router) {}
    virtual void garbageCollectShared() {}
    virtual void garbageCollect();
};

class FreeListMemorySystem : public MemorySystem {
public:
    Result setHeapSoftLimit(int numBytes);
    int getHeapSoftLimit() const;
    bool heapCanAllocTotal(int numBytes);
    Result walkMemory(HeapExtendedInterface::MemoryWalkCallback callback, void* param);
    void garbageCollectShared() override;

private:
    HeapExtendedInterface* m_heapExtended = nullptr;
};

} // namespace hk
