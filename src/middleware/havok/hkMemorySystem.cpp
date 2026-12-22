// hkMemorySystem / hkFreeListMemorySystem forwarders (see hkMemorySystem.h).
#include "middleware/havok/hkMemorySystem.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkOstream.h"
#include "middleware/havok/hkFreeListAllocator.h"
#include "middleware/havok/hkLifoAllocator.h"
#include "middleware/havok/hkSolverAllocator.h"
#include "middleware/havok/hkStatsAllocator.h"
#include "middleware/havok/hkThreadMemory.h"

#include <array>
#include <cstdio>
#include <mutex>

namespace hk {

MemorySystem* MemorySystem::s_instance = nullptr;

// @func 0x007F1A98 hkMemoryAllocator::ExtendedInterface::~ExtendedInterface
// @func 0x007F1A68 hkMemoryAllocator::ExtendedInterface::~ExtendedInterface (deleting)
HeapExtendedInterface::~HeapExtendedInterface() = default;

// @func 0x007D3B80 hkMemorySystem::getInstance
// @func 0x007D3B8C hkMemorySystem::getInstance (second copy)
MemorySystem& MemorySystem::getInstance() { return *s_instance; }

// @func 0x007D3B74 hkMemorySystem::replaceInstance
void MemorySystem::replaceInstance(MemorySystem* system) { s_instance = system; }

MemorySystem* MemoryInitUtil::s_system = nullptr;
void (*MemoryInitUtil::s_onQuit)() = nullptr;

// @func 0x007D3C5C hkMemoryInitUtil::quit
Result MemoryInitUtil::quit()
{
    Result result = kSuccess;
    if (s_system) {
        result = s_system->mainQuit(3);
        delete s_system;
        s_system = nullptr;
        MemorySystem::replaceInstance(nullptr);
    }
    if (s_onQuit) {
        s_onQuit();
        s_onQuit = nullptr;
    }
    return result;
}

// ---------------------------------------------------------------------------
// hkMemoryInitUtil::initDefault

namespace {
// The heaps initDefault builds; the quit hook tears them down after the system.
LargeBlockAllocator* s_largeBlockAllocator = nullptr; // 0x011E1534
FreeListAllocator* s_freeListAllocator = nullptr;     // 0x011E1530

// Runs from MemoryInitUtil::quit once the memory system is gone: the free-list
// heap first, then the large-block heap under it.
// @func 0x007D3D40 hkMemoryInitUtil::quitDefault (onQuit hook)
void quitDefaultHeaps()
{
    delete s_freeListAllocator;
    s_freeListAllocator = nullptr;
    delete s_largeBlockAllocator;
    s_largeBlockAllocator = nullptr;
}
} // namespace

// @func 0x007D3DE4 hkMemoryInitUtil::initDefault
MemoryRouter* MemoryInitUtil::initDefault(MemoryAllocator* system, const MemorySystem::FrameInfo& frameInfo)
{
    s_largeBlockAllocator = new LargeBlockAllocator(system);
    s_freeListAllocator = new FreeListAllocator(s_largeBlockAllocator, s_largeBlockAllocator);
    auto* memorySystem = new FreeListMemorySystem(system, s_freeListAllocator, s_freeListAllocator,
                                                  FreeListMemorySystem::kTempIsStack |
                                                      FreeListMemorySystem::kThreadCaching);
    s_system = memorySystem;
    MemorySystem::replaceInstance(memorySystem);
    s_onQuit = quitDefaultHeaps;
    return memorySystem->mainInit(frameInfo, 3);
}

// @func 0x007D3BAC hkMemorySystem::garbageCollect
void MemorySystem::garbageCollect()
{
    garbageCollectThread(MemoryRouter::getInstance());
    garbageCollectShared();
}

// ---------------------------------------------------------------------------
// hkFreeListMemorySystem set-up

// One per-thread cache slot: the thread memory and the name of the thread using it.
struct FreeListMemorySystem::State {
    struct ThreadSlot {
        ThreadMemory memory;
        const char* name = nullptr;
        bool inUse = false;
    };
    MemorySystem::FrameInfo frameInfo;
    StatsAllocator debugAllocator;     // debug allocations, counted
    MemoryRouter mainRouter;
    SolverAllocator solverAllocator;
    std::array<ThreadSlot, kMaxThreads> threads;
    std::mutex threadLock;

    explicit State(MemoryAllocator* system) : debugAllocator(system) {}
};

// @func 0x007F94D0 hkFreeListMemorySystem::hkFreeListMemorySystem
FreeListMemorySystem::FreeListMemorySystem(MemoryAllocator* system, MemoryAllocator* heap,
                                           HeapExtendedInterface* heapExtended, std::uint32_t flags)
    : m_system(system), m_heap(heap), m_heapExtended(heapExtended), m_flags(flags),
      m_state(std::make_unique<State>(system))
{
}

// Each thread cache gives its blocks back as it is destroyed.
// @func 0x007F93C8 hkFreeListMemorySystem::~hkFreeListMemorySystem
// @func 0x007F97A0 hkFreeListMemorySystem::~hkFreeListMemorySystem (deleting)
FreeListMemorySystem::~FreeListMemorySystem() = default;

// The main thread gets the system's own router; the solver buffer is one block of
// the frame's size from the system allocator.
// @func 0x007F907C hkFreeListMemorySystem::mainInit
MemoryRouter* FreeListMemorySystem::mainInit(const FrameInfo& info, int flags)
{
    m_state->frameInfo = info;
    if (flags & 1)
        threadInit(m_state->mainRouter, "main", flags);
    if ((flags & 2) && info.m_solverBufferSize != 0) {
        void* buffer = m_system->blockAlloc(info.m_solverBufferSize);
        m_state->solverAllocator.setBuffer(buffer, info.m_solverBufferSize);
    }
    return &m_state->mainRouter;
}

// @func 0x007F91A8 hkFreeListMemorySystem::mainQuit
Result FreeListMemorySystem::mainQuit(int flags)
{
    if (flags & 2) {
        const int size = m_state->frameInfo.m_solverBufferSize;
        if (size != 0) {
            // The buffer start is the block mainInit allocated.
            void* buffer = m_state->solverAllocator.bufferStart();
            m_system->blockFree(buffer, size);
        }
    }
    if (flags & 1) {
        threadQuit(m_state->mainRouter, flags);
        m_state->solverAllocator.setBuffer(nullptr, 0);
        if (m_heapExtended)
            m_heapExtended->garbageCollect();
    }
    m_system = nullptr;
    return kSuccess;
}

// Bit 0 takes the first free thread slot (up to 16 threads), caches the heap
// through it and points the router's heap / debug allocators at it; bit 1 sets up
// the router's stack, whose slabs come from the solver buffer or the heap, and
// selects where temp allocations go.
// @func 0x007F98A8 hkFreeListMemorySystem::threadInit
void FreeListMemorySystem::threadInit(MemoryRouter& router, const char* name, int flags)
{
    State& state = *m_state;
    if (flags & 1) {
        State::ThreadSlot* slot = nullptr;
        {
            std::lock_guard<std::mutex> guard(state.threadLock);
            for (State::ThreadSlot& candidate : state.threads)
                if (!candidate.inUse) {
                    slot = &candidate;
                    break;
                }
            if (slot)
                slot->inUse = true;
        }
        if (!slot) {
            std::fprintf(stderr, "hkFreeListMemorySystem: Too many threads\n");
            return;
        }
        slot->name = name;
        slot->memory.setMemory(m_heap, 8);
        router.setTemp(nullptr);
        router.setHeap((m_flags & kThreadCaching) ? static_cast<MemoryAllocator*>(&slot->memory) : m_heap);
        router.setDebug(&state.debugAllocator);
        router.setSolver(nullptr);
        router.setUserData(slot);
    }
    if (flags & 2) {
        MemoryAllocator& heap = router.heap();
        MemoryAllocator* slabs = (m_flags & kStackUsesSolver) ? static_cast<MemoryAllocator*>(&state.solverAllocator) : &heap;
        router.stack().init(slabs, &heap, &heap);
        router.setTemp((m_flags & kTempIsStack) ? static_cast<MemoryAllocator*>(&router.stack()) : &heap);
        router.setSolver(&state.solverAllocator);
    }
}

// @func 0x007F92FC hkFreeListMemorySystem::threadQuit
void FreeListMemorySystem::threadQuit(MemoryRouter& router, int flags)
{
    auto* slot = static_cast<State::ThreadSlot*>(router.userData());
    if (flags & 2) {
        router.stack().quit();
        if (slot)
            slot->memory.releaseCachedMemory();
        router.setSolver(nullptr);
        router.setTemp(nullptr);
    }
    if ((flags & 1) && slot) {
        slot->memory.releaseCachedMemory();
        {
            std::lock_guard<std::mutex> guard(m_state->threadLock);
            slot->inUse = false;
            slot->name = nullptr;
        }
        router.setTemp(nullptr);
        router.setHeap(nullptr);
        router.setDebug(nullptr);
        router.setSolver(nullptr);
        router.setUserData(nullptr);
    }
}

// Each query goes to the heap's extended interface; without one the heap cannot be
// limited or walked and is assumed to have room.

// @func 0x007F8F28 hkFreeListMemorySystem::setHeapSoftLimit
Result FreeListMemorySystem::setHeapSoftLimit(int numBytes)
{
    return m_heapExtended ? m_heapExtended->setMemorySoftLimit(std::uint32_t(numBytes)) : kSuccess;
}

// @func 0x007F8F88 hkFreeListMemorySystem::getHeapSoftLimit
int FreeListMemorySystem::getHeapSoftLimit() const
{
    return m_heapExtended ? int(m_heapExtended->getMemorySoftLimit()) : 0;
}

// @func 0x007F8FE4 hkFreeListMemorySystem::heapCanAllocTotal
bool FreeListMemorySystem::heapCanAllocTotal(int numBytes)
{
    return m_heapExtended ? m_heapExtended->canAllocTotal(numBytes) : true;
}

// @func 0x007F8E18 hkFreeListMemorySystem::walkMemory
Result FreeListMemorySystem::walkMemory(HeapExtendedInterface::MemoryWalkCallback callback, void* param)
{
    return m_heapExtended ? m_heapExtended->walkMemory(callback, param) : kFailure;
}

// With per-thread caching, the calling thread's cached blocks go back to the heap.
// @func 0x007F8E7C hkFreeListMemorySystem::garbageCollectThread
void FreeListMemorySystem::garbageCollectThread(MemoryRouter& router)
{
    if (!(m_flags & kThreadCaching))
        return;
    if (auto* caching = dynamic_cast<ThreadMemory*>(&router.heap()))
        caching->releaseCachedMemory();
}

std::int64_t FreeListMemorySystem::threadCachedBytes() const
{
    if (!(m_flags & kThreadCaching))
        return 0;
    std::lock_guard<std::mutex> guard(m_state->threadLock);
    std::int64_t cached = 0;
    for (State::ThreadSlot& slot : m_state->threads) {
        if (!slot.inUse)
            continue;
        MemoryStatistics stats;
        slot.memory.getMemoryStatistics(stats);
        cached += stats.available;
    }
    return cached;
}

// @func 0x007F9CE8 hkFreeListMemorySystem::getMemoryStatistics
void FreeListMemorySystem::getMemoryStatistics(MemoryStatistics& stats)
{
    m_heap->getMemoryStatistics(stats);
    stats.inUse -= threadCachedBytes();
}

// @func 0x007F9F00 hkFreeListMemorySystem::printStatistics
void FreeListMemorySystem::printStatistics(Ostream& out) const
{
    const auto percent = [](std::int64_t part, std::int64_t whole) {
        return whole != 0 ? int(part * 100 / whole) : 0;
    };
    out.printf("hkFreeListMemorySystem memory overview:\n=======================================");
    MemoryStatistics system, heap, debug, solver;
    m_system->getMemoryStatistics(system);
    m_heap->getMemoryStatistics(heap);
    m_state->debugAllocator.getMemoryStatistics(debug);
    m_state->solverAllocator.getMemoryStatistics(solver);
    // NOTE: the console prints a memory system field here (+0x08), the size of the solver
    // buffer; the port reads it from the frame settings.
    const int solverSize = m_state->frameInfo.m_solverBufferSize;

    out.printf("\n    Allocation totals:\n\n");
    out.printf("%20i allocated by heap\n", int(heap.allocated));
    out.printf("%20i allocated by debug\n", int(debug.allocated));
    out.printf("%20i allocated by solver\n", solverSize);
    out.printf("%20s\n", "-------");
    out.printf("%20i total allocated\n", int(system.allocated));

    out.printf("\n    Heap usage:\n\n");
    const std::int64_t cached = threadCachedBytes();
    if (m_flags & kThreadCaching)
        out.printf("%20i (%2i%%) unused in thread local freelists\n", int(cached), percent(cached, heap.allocated));
    const std::int64_t unused = heap.available == -1 ? 0 : heap.available;
    out.printf("%20i (%2i%%) unused in main heap\n", int(unused), percent(unused, heap.allocated));
    const std::int64_t used = heap.allocated - unused - cached;
    out.printf("%20i (%2i%%) used in main heap\n", int(used), percent(used, heap.allocated));
    out.printf("%20s\n", "-------");
    out.printf("%20i allocated by heap\n", int(heap.allocated));

    out.printf("\n    Peak usage:\n\n");
    const std::int64_t peak = heap.peakInUse;
    if (peak != -1)
        out.printf("%20i (%2i%%) peak heap used (versus current)\n", int(peak), percent(used, peak));
    out.printf("%20i (%2i%%) peak solver used (versus available)\n", int(solver.peakInUse),
               percent(solver.peakInUse, solverSize));
}

// @func 0x007F904C hkFreeListMemorySystem::solverCanAllocSingleBlock
bool FreeListMemorySystem::solverCanAllocSingleBlock(int numBytes) const
{
    return m_state->solverAllocator.canAllocSingleBlock(numBytes);
}

// @func 0x007F8ED0 hkFreeListMemorySystem::garbageCollectShared
void FreeListMemorySystem::garbageCollectShared()
{
    if (m_heapExtended)
        m_heapExtended->garbageCollect();
}

} // namespace hk
