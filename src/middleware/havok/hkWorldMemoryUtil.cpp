// hkpWorldMemoryUtil; see hkWorldMemoryUtil.h.
#include "middleware/havok/hkWorldMemoryUtil.h"

#include "middleware/havok/hkFreeListAllocator.h"
#include "middleware/havok/hkMemorySystem.h"
#include "sly/physics/PhysicsIslands.h"
#include "sly/physics/PhysicsWorld.h"

namespace hk::WorldMemoryUtil {

namespace {

// Memory systems other than the free-list one have no solver buffer that could be full.
bool solverCanHold(int numBytes)
{
    const auto* memory = dynamic_cast<const FreeListMemorySystem*>(&MemorySystem::getInstance());
    return !memory || memory->solverCanAllocSingleBlock(numBytes);
}

} // namespace

// NOTE: on the console hkpWorld::stepMultithreaded calls this. Name from its role.
// @func 0x00967608 hkpWorldMemoryUtil::checkMemoryForIntegration
void checkHeapBeforeStep(sly::physics::World& world, const sly::physics::WorldMemoryWatchDog& watchDog)
{
    if (!MemorySystem::getInstance().heapCanAllocTotal(watchDog.GetAmountOfFreeHeapMemoryRequested()))
        watchDog.FreeHeapMemoryTillRequestedAmountIsAvailable(world);
    if (FreeListAllocator::getOutOfMemoryState() != 0)
        FreeListAllocator::setOutOfMemoryState(0);
}

// NOTE: name from its role. The console keeps small groups of an island together
// (hkpWorldCinfo::m_minDesiredIslandSize) and lowers that size step by step here; the port
// always splits an island into all its parts.
// @func 0x009673A8 hkpWorldMemoryUtil::watchSolverBufferSize
void watchSolverMemory(sly::physics::World& world, const sly::physics::WorldMemoryWatchDog& watchDog)
{
    using sly::physics::WorldMemoryWatchDog;
    world.Lock();
    sly::physics::IslandManager& islands = sly::physics::IslandsOf(world);
    int numReductions = 0;
    for (;;) {
        WorldMemoryWatchDog::MemUsageInfo usage;
        WorldMemoryWatchDog::CalcRequiredSolverBufferSize(world, usage);
        if (!usage.largestSimulationIsland || solverCanHold(usage.maxRuntimeBlockSize))
            break;
        if (!islands.SplitIfApart(usage.largestSimulationIsland, world.IslandEdges()))
            watchDog.ReduceConstraintsInIsland(usage, numReductions++);
    }
    world.Unlock();
}

} // namespace hk::WorldMemoryUtil
