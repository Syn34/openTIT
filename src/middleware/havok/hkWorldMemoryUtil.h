// hkpWorldMemoryUtil: checks the world makes before a step, so that it does not run out of
// memory half way: bodies are given up (by the world's memory watchdog) until there is enough.
#pragma once

namespace sly::physics {
class World;
class WorldMemoryWatchDog;
} // namespace sly::physics

namespace hk::WorldMemoryUtil {

// Has the watchdog free heap when less than it asks for is left, and forgets an earlier
// out-of-memory state.
void checkHeapBeforeStep(sly::physics::World& world, const sly::physics::WorldMemoryWatchDog& watchDog);
// Makes sure that the solver buffer can hold what the largest island needs: the island is
// split if it can be, otherwise the watchdog has to make it smaller.
void watchSolverMemory(sly::physics::World& world, const sly::physics::WorldMemoryWatchDog& watchDog);

} // namespace hk::WorldMemoryUtil
