// hkMemorySystem / hkFreeListMemorySystem forwarders (see hkMemorySystem.h).
#include "middleware/havok/hkMemorySystem.h"
#include "middleware/havok/hkMemory.h"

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

// @func 0x007D3BAC hkMemorySystem::garbageCollect
void MemorySystem::garbageCollect()
{
    garbageCollectThread(MemoryRouter::getInstance());
    garbageCollectShared();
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
    if (auto* caching = dynamic_cast<ThreadCachingAllocator*>(&router.heap()))
        caching->releaseCachedMemory();
}

// @func 0x007F904C hkFreeListMemorySystem::solverCanAllocSingleBlock
bool FreeListMemorySystem::solverCanAllocSingleBlock(int numBytes) const
{
    return m_solverAllocator.canAllocSingleBlock(numBytes);
}

// @func 0x007F8ED0 hkFreeListMemorySystem::garbageCollectShared
void FreeListMemorySystem::garbageCollectShared()
{
    if (m_heapExtended)
        m_heapExtended->garbageCollect();
}

} // namespace hk
