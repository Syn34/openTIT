// hkMemorySystem / hkFreeListMemorySystem: the process-wide memory set-up that creates
// the per-thread routers. The port's allocators live in hkMemory.h; these classes only
// model the query and maintenance entry points that forward to the heap allocator.
#pragma once
#include <cstdint>
#include <memory>

#include "middleware/havok/hkSmallVirtuals.h"

namespace hk {

class MemoryRouter;

using Result = int; // hkResult: 0 = success, 1 = failure
constexpr Result kSuccess = 0;
constexpr Result kFailure = 1;

// hkMemoryAllocator::ExtendedInterface: optional maintenance interface of a heap.
class HeapExtendedInterface {
public:
    using MemoryWalkCallback = void (*)(void* start, std::uint32_t size, bool allocated, int pool, void* param);

    virtual ~HeapExtendedInterface();
    virtual void garbageCollect() = 0;
    virtual void incrementalGarbageCollect(int numBlocks) = 0;
    virtual Result setMemorySoftLimit(std::uint32_t maxMemory) = 0;
    virtual std::uint32_t getMemorySoftLimit() const = 0;
    virtual bool canAllocTotal(int numBytes) = 0;
    virtual Result walkMemory(MemoryWalkCallback callback, void* param) = 0;
    // Bytes currently taken from the system (used + cached free memory).
    virtual std::uint32_t getApproxTotalAllocated() const = 0;
};

// Heap allocators that keep per-thread caches (hkThreadMemory) implement this so a
// garbage collection can hand the cached blocks back to the shared heap.
class ThreadCachingAllocator {
public:
    virtual ~ThreadCachingAllocator() = default;
    virtual void releaseCachedMemory() = 0;
};

class MemorySystem {
public:
    // hkMemorySystem::FrameInfo: per-frame memory settings; the solver buffer is the
    // one block the constraint solver works in.
    struct FrameInfo {
        // @func 0x007D3B6C hkMemorySystem::FrameInfo::FrameInfo
        explicit FrameInfo(int solverBufferSize = 0) : m_solverBufferSize(solverBufferSize) {}
        int m_solverBufferSize;
    };

    virtual ~MemorySystem() = default;
    // Sets up the main thread: its router (flags bit 0) and the frame's solver buffer
    // (bit 1). Returns the main thread's router.
    virtual MemoryRouter* mainInit(const FrameInfo& info, int flags = 3) { (void)info; (void)flags; return nullptr; }
    // Collects the calling thread's caches, then the shared heap.
    virtual void garbageCollectThread(MemoryRouter& router) {}
    virtual void garbageCollectShared() {}
    virtual void garbageCollect();
    // Releases the main thread's router and every heap; returns failure when memory
    // was still in use. `flags` selects which parts to quit (3 = everything).
    virtual Result mainQuit(int flags = 3) { (void)flags; return kSuccess; }
    // Whether the heap could hand out `numBytes` more in total (a system without a soft
    // limit always can).
    virtual bool heapCanAllocTotal(int numBytes) { (void)numBytes; return true; }

    // The process-wide memory system (hkMemorySystem::s_instance).
    static MemorySystem& getInstance();
    static void replaceInstance(MemorySystem* system);

private:
    static MemorySystem* s_instance;
};

class FreeListMemorySystem : public MemorySystem {
public:
    // m_flags bits.
    static constexpr std::uint32_t kTempIsStack = 1;     // temp allocations come from the thread's stack
    static constexpr std::uint32_t kStackUsesSolver = 2; // the stack's slabs come from the solver buffer
    static constexpr std::uint32_t kThreadCaching = 4;   // each thread's heap is a caching thread memory
    static constexpr int kMaxThreads = 16;

    // `system` supplies large raw blocks (the solver buffer); `heap` is the shared
    // heap, `heapExtended` its maintenance interface (may be null).
    FreeListMemorySystem(MemoryAllocator* system, MemoryAllocator* heap, HeapExtendedInterface* heapExtended,
                         std::uint32_t flags);
    ~FreeListMemorySystem() override;

    MemoryRouter* mainInit(const FrameInfo& info, int flags = 3) override;
    Result mainQuit(int flags = 3) override;
    // Per-thread set-up: bit 0 attaches a thread-memory slot and the router's
    // allocators, bit 1 initialises the router's stack allocator.
    void threadInit(MemoryRouter& router, const char* name, int flags = 3);
    void threadQuit(MemoryRouter& router, int flags = 3);

    Result setHeapSoftLimit(int numBytes);
    int getHeapSoftLimit() const;
    bool heapCanAllocTotal(int numBytes) override;
    Result walkMemory(HeapExtendedInterface::MemoryWalkCallback callback, void* param);
    void garbageCollectThread(MemoryRouter& router) override;
    void garbageCollectShared() override;
    bool solverCanAllocSingleBlock(int numBytes) const;

private:
    struct State;
    MemoryAllocator* m_system = nullptr;
    MemoryAllocator* m_heap = nullptr;
    HeapExtendedInterface* m_heapExtended = nullptr;
    std::uint32_t m_flags = 0;
    std::unique_ptr<State> m_state;
};

// hkMemoryInitUtil: start-up / shut-down helpers for the memory system.
namespace MemoryInitUtil {
// The memory system created at start-up (owned) and an optional callback that runs
// after it has been torn down.
extern MemorySystem* s_system;
extern void (*s_onQuit)();
Result quit();
// The stock set-up: a large-block heap on `system`, a free-list allocator on top of it
// and a free-list memory system with per-thread caches; returns the main thread's
// router. The free-list allocator uses its default size classes (the console's
// optional cinfo argument is always null in the game).
MemoryRouter* initDefault(MemoryAllocator* system, const MemorySystem::FrameInfo& frameInfo);
} // namespace MemoryInitUtil

} // namespace hk
