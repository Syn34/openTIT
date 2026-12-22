// openTIT - Simulation islands of the physics world (hkpSimulationIsland and the
// island parts of hkpWorldOperationUtil).
//
// Havok groups the moving bodies that touch or are linked by constraints into
// islands. An island is simulated, put to sleep and woken as a whole: one awake body
// keeps its whole island awake, and an island only deactivates once every body in it
// has come to rest. Islands merge when a contact or constraint joins them and split
// again when the joint goes away (checked for active islands only, since sleeping
// bodies generate no contacts).
//
// The PC world keeps its islands beside it (one IslandManager per World). A body gets its
// island when it enters the world, a constraint joins two at once, and the contacts of a
// step join (or no longer hold together) islands at its end.
// Fixed and keyframed bodies never join an island (they do not carry motion across).
#pragma once
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace sly::physics {

class Action;
class Body;
class World;

// Disjoint sets over [0, count) with union by size (the role of hkUnionFind here).
class IslandUnionFind {
public:
    explicit IslandUnionFind(int count);
    int Find(int index);
    void Union(int a, int b);
    // Size of the group holding `index`.
    int GroupSize(int index) { return -m_parent[Find(index)]; }
    int Count() const { return int(m_parent.size()); }

private:
    std::vector<int> m_parent;  // root: -size
};

// A joint between two bodies for island purposes (a contact or a constraint).
using IslandEdge = std::pair<const Body*, const Body*>;

class SimulationIsland {
public:
    explicit SimulationIsland(World* world);
    ~SimulationIsland();
    SimulationIsland(const SimulationIsland&) = delete;
    SimulationIsland& operator=(const SimulationIsland&) = delete;

    World* GetWorld() const { return m_world; }
    const std::vector<Body*>& Entities() const { return m_entities; }
    bool IsActive() const { return m_active; }
    void SetActive(bool active) { m_active = active; }
    // Multithreading access check before the island is changed; compiled out (empty)
    // in the shipped build. NOTE: name inferred: called on the island at the start of
    // merges, entity moves and splits.
    // @func 0x00986548 hkpSimulationIsland::markForWrite
    void MarkForWrite() const {}
    // Bytes the solver needs to step the island: a fixed header plus 128 bytes per
    // entity. NOTE: the console adds the island's constraint schema / Jacobian sizes
    // and solver results; the PC island keeps no constraint info, so those are absent.
    int RequiredSolverBufferSize() const;
    // -1 when the body is not in here.
    int IndexOf(const Body* body) const;
    // Island order used when islands are sorted for determinism: by the uid of their
    // first entity, with missing islands first.
    static bool UidLess(const SimulationIsland* a, const SimulationIsland* b);
    void AddEntity(Body* body);
    // Takes `body` out (the last entity fills its slot).
    void RemoveEntity(Body* body);

    // Actions whose bodies live in this island. Removing an action only clears its
    // slot (an action may be removed while the list is being walked); the list is
    // compacted later by CleanUpActionList().
    const std::vector<Action*>& Actions() const { return m_actions; }
    void AddAction(Action* action);
    void RemoveAction(Action* action);
    bool ActionListCleanupNeeded() const { return m_actionListCleanupNeeded; }
    void CleanUpActionList();

    // Joins the island's entities that `edges` connect in `groups` (indexed like
    // Entities()). Returns true as soon as they form one group.
    bool IsFullyConnected(IslandUnionFind& groups, const std::vector<IslandEdge>& edges) const;
    bool IsFullyConnected(const std::vector<IslandEdge>& edges) const;

private:
    friend class IslandManager;

    World* m_world;
    std::vector<Body*> m_entities;
    std::vector<Action*> m_actions;           // +0x3C
    bool m_active = true;
    bool m_shouldBeActive = true;             // what the island is to be after the next clean-up
    bool m_actionListCleanupNeeded = false;
    bool m_splitCheckRequested = false;
    int m_dirtyListIndex = -1;                // +0x22: slot in the manager's dirty list
};

class IslandManager {
public:
    explicit IslandManager(World* world) : m_world(world) {}

    // Gives a body that enters the world an island of its own, awake or asleep; bodies that
    // nothing can push get none (null). In a world without separate islands all bodies share one.
    SimulationIsland* AddEntityToIsland(Body* body, bool active);
    // Two bodies act on each other from now on: their islands become one. When just one of
    // them was awake, the other wakes up.
    void MergeIslands(Body* a, Body* b);

    // The end of a step: merges the islands that its joints connect and splits the active ones
    // that they no longer hold together.
    void Update(const std::vector<IslandEdge>& edges);
    // Asks for the island to be woken or put to sleep at the next clean-up.
    void RequestActivity(SimulationIsland* island, bool active);
    // Goes through the dirty list, in the order of the islands' first bodies: tidies the action
    // lists and carries out the requests above.
    void CleanUpDirtyIslands();

    // The island of `body` (null for fixed / keyframed bodies and bodies outside the world).
    SimulationIsland* IslandOf(const Body* body) const;

    // Takes `body` out of its island; an island left empty is destroyed (and dropped
    // from the dirty list), another one is checked for falling apart.
    void RemoveEntityFromIsland(Body* body);

    // Queues `island` for the end-of-step clean-up, once.
    void PutIslandOnDirtyList(SimulationIsland* island);
    // The same from a worker thread (under the manager's lock).
    void PutIslandOnDirtyListLocked(SimulationIsland* island);
    // Drops `island` from the dirty list (its slot is left empty).
    void RemoveIslandFromDirtyList(SimulationIsland* island);
    // Asks for `island` to be checked for falling apart at the end of the step.
    void RequestSplitCheck(SimulationIsland* island);
    // Splits `island` into the groups its joints leave; whether there was more than one.
    bool SplitIfApart(SimulationIsland* island, const std::vector<IslandEdge>& edges);
    // Splits it into these groups, which are more than one.
    void SplitInto(SimulationIsland* island, IslandUnionFind& groups);
    const std::vector<SimulationIsland*>& DirtyIslands() const { return m_dirtyIslands; }
    const std::vector<std::unique_ptr<SimulationIsland>>& Islands() const { return m_islands; }

private:
    SimulationIsland* NewIsland(bool active);
    void Destroy(SimulationIsland* island);
    void MergeInto(SimulationIsland* target, SimulationIsland* source);
    void Activate(SimulationIsland* island);
    void Deactivate(SimulationIsland* island);

    World* m_world;
    std::vector<std::unique_ptr<SimulationIsland>> m_islands;
    std::vector<SimulationIsland*> m_dirtyIslands;   // world +0x40
    std::mutex m_dirtyListLock;                      // world +0xBC
};

// hkpDefaultWorldMemoryWatchDog: frees heap for the world when an allocation would
// fail, by taking bodies out of it (those with the highest autoRemoveLevel first).
class WorldMemoryWatchDog {
public:
    // hkpWorldMemoryAvailableWatchDog::MemUsageInfo
    struct MemUsageInfo {
        int maxRuntimeBlockSize = 0;
        int sumRuntimeBlockSize = 0;
        SimulationIsland* largestSimulationIsland = nullptr;
    };

    explicit WorldMemoryWatchDog(int minHeapMemoryRequired) : m_minHeapMemoryRequired(minHeapMemoryRequired) {}

    int GetAmountOfFreeHeapMemoryRequested() const { return m_minHeapMemoryRequired; }
    // Removes bodies from `world` until the heap can hand out the requested amount.
    void FreeHeapMemoryTillRequestedAmountIsAvailable(World& world) const;
    // Shrinks the constraint count of the largest island; the default simply takes the
    // island's first body out of its world.
    void ReduceConstraintsInIsland(const MemUsageInfo& info, int numIterations) const;
    // The solver memory the world's active islands need: the largest single island's
    // and the sum over all of them, and which island is the largest.
    static void CalcRequiredSolverBufferSize(World& world, MemUsageInfo& infoOut);

private:
    int m_minHeapMemoryRequired;   // +0x08
};

// The islands of `world` (created on first use) and their release when the world goes.
IslandManager& IslandsOf(World& world);
void ReleaseIslands(World& world);

} // namespace sly::physics
