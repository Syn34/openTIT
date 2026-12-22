// openTIT - Simulation islands; see PhysicsIslands.h.
#include "sly/physics/PhysicsIslands.h"
#include "sly/physics/PhysicsStepJobs.h"

#include <algorithm>
#include <map>
#include <unordered_map>

#include "sly/physics/PhysicsWorld.h"
#include "middleware/havok/hkMemorySystem.h"
#include "middleware/havok/hkWorldCinfo.h"

namespace sly::physics {

namespace {

bool JoinsIslands(const Body* body) { return body && body->IsDynamic(); }

} // namespace

// ---------------------------------------------------------------------------
// IslandUnionFind

IslandUnionFind::IslandUnionFind(int count)
    : m_parent(size_t(count), -1)
{
}

int IslandUnionFind::Find(int index)
{
    int root = index;
    while (m_parent[root] >= 0)
        root = m_parent[root];
    while (m_parent[index] >= 0) {   // path compression
        const int next = m_parent[index];
        m_parent[index] = root;
        index = next;
    }
    return root;
}

void IslandUnionFind::Union(int a, int b)
{
    int rootA = Find(a);
    int rootB = Find(b);
    if (rootA == rootB)
        return;
    if (m_parent[rootA] > m_parent[rootB])   // attach the smaller group
        std::swap(rootA, rootB);
    m_parent[rootA] += m_parent[rootB];
    m_parent[rootB] = rootA;
}

// ---------------------------------------------------------------------------
// SimulationIsland

// @func 0x00986F28 hkpSimulationIsland::hkpSimulationIsland
SimulationIsland::SimulationIsland(World* world)
    : m_world(world)
{
    m_entities.reserve(4);
}

// The console frees its entity, action and constraint arrays here; the vectors do it.
// @func 0x009868FC hkpSimulationIsland::~hkpSimulationIsland
// @func 0x00987164 hkpSimulationIsland::~hkpSimulationIsland (deleting; the PC build deletes through unique_ptr)
SimulationIsland::~SimulationIsland()
{
    for (Body* body : m_entities) {
        body->m_island = nullptr;
        body->m_islandIndex = -1;
    }
    m_actions.clear();
    m_entities.clear();
}

// @func 0x00986614 hkpSimulationIsland::addAction
void SimulationIsland::AddAction(Action* action)
{
    // NOTE: the console also stores the island in the action; the port's actions
    // carry no island pointer.
    m_actions.push_back(action);
}

// @func 0x0098682C hkpSimulationIsland::removeAction
void SimulationIsland::RemoveAction(Action* action)
{
    const auto it = std::find(m_actions.begin(), m_actions.end(), action);
    if (it != m_actions.end())
        *it = nullptr;
    m_actionListCleanupNeeded = true;
}

void SimulationIsland::CleanUpActionList()
{
    m_actions.erase(std::remove(m_actions.begin(), m_actions.end(), nullptr), m_actions.end());
    m_actionListCleanupNeeded = false;
}

int SimulationIsland::IndexOf(const Body* body) const
{
    return body && body->m_island == this ? body->m_islandIndex : -1;
}

// @func 0x009866E4 hkpSimulationIsland::internalAddEntity
void SimulationIsland::AddEntity(Body* body)
{
    body->m_island = this;
    body->m_islandIndex = int(m_entities.size());
    m_entities.push_back(body);
}

// @func 0x009867A8 hkpSimulationIsland::internalRemoveEntity
void SimulationIsland::RemoveEntity(Body* body)
{
    const int index = IndexOf(body);
    if (index < 0)
        return;
    m_entities.back()->m_islandIndex = index;
    m_entities[size_t(index)] = m_entities.back();
    m_entities.pop_back();
    body->m_island = nullptr;
    body->m_islandIndex = -1;
}

// The console walks each entity's constraints, then its collision agents (contacts),
// then the island's actions, joining the non-fixed bodies of each and stopping as
// soon as one group holds everything. Here contacts, constraints and action links
// all arrive as edges.
// @func 0x00986AC0 hkpSimulationIsland::isFullyConnected(hkUnionFind&)
bool SimulationIsland::IsFullyConnected(IslandUnionFind& groups, const std::vector<IslandEdge>& edges) const
{
    const int count = int(m_entities.size());
    if (count <= 1)
        return true;
    for (const IslandEdge& edge : edges) {
        if (!JoinsIslands(edge.first) || !JoinsIslands(edge.second))
            continue;
        const int a = IndexOf(edge.first);
        const int b = IndexOf(edge.second);
        if (a < 0 || b < 0)
            continue;
        groups.Union(a, b);
        if (groups.GroupSize(a) == count)
            return true;
    }
    return false;
}

// @func 0x00987364 hkpSimulationIsland::isFullyConnected
bool SimulationIsland::IsFullyConnected(const std::vector<IslandEdge>& edges) const
{
    IslandUnionFind groups(int(m_entities.size()));
    return IsFullyConnected(groups, edges);
}

// ---------------------------------------------------------------------------
// IslandManager

SimulationIsland* IslandManager::NewIsland(bool active)
{
    m_islands.push_back(std::make_unique<SimulationIsland>(m_world));
    m_islands.back()->m_active = m_islands.back()->m_shouldBeActive = active;
    return m_islands.back().get();
}

void IslandManager::Destroy(SimulationIsland* island)
{
    RemoveIslandFromDirtyList(island);
    const auto it = std::find_if(m_islands.begin(), m_islands.end(),
                                 [island](const auto& owned) { return owned.get() == island; });
    if (it != m_islands.end()) {
        std::swap(*it, m_islands.back());
        m_islands.pop_back();
    }
}

// NOTE: the console also puts single bodies together in "sparse" islands of up to the world's desired size,
// to give its solver jobs enough work each, and has islands for keyframed and fixed bodies; neither would do
// anything here.
// @func 0x0096A870 hkpWorldOperationUtil::addEntityToIsland (NOTE: name from its role)
SimulationIsland* IslandManager::AddEntityToIsland(Body* body, bool active)
{
    if (!JoinsIslands(body))
        return nullptr;
    const bool shared = !m_world->CreationInfo().m_enableSimulationIslands && !m_islands.empty();
    SimulationIsland* island = shared ? m_islands.front().get() : NewIsland(active);
    island->AddEntity(body);
    return island;
}

// The slot is cleared rather than erased so indices of the other islands stay valid.
// @func 0x0096A7B8 hkpWorldOperationUtil::removeIslandFromDirtyList
void IslandManager::RemoveIslandFromDirtyList(SimulationIsland* island)
{
    if (island->m_dirtyListIndex == -1)
        return;
    m_dirtyIslands[size_t(island->m_dirtyListIndex)] = nullptr;
    island->m_dirtyListIndex = -1;
}

// @func 0x0096B338 hkpWorldOperationUtil::removeEntityFromIsland
void IslandManager::RemoveEntityFromIsland(Body* body)
{
    SimulationIsland* island = IslandOf(body);
    if (!island)
        return;
    island->RemoveEntity(body);
    if (island->m_entities.empty())
        Destroy(island);
    else
        RequestSplitCheck(island);
}

// NOTE: the console also clears one of the island's flag bits here.
// @func 0x0096AED8 hkpWorldOperationUtil::putIslandOnDirtyList
void IslandManager::PutIslandOnDirtyList(SimulationIsland* island)
{
    if (island->m_dirtyListIndex != -1)
        return;
    island->m_dirtyListIndex = int(m_dirtyIslands.size());
    m_dirtyIslands.push_back(island);
}

// @func 0x0096AC00 hkpWorldOperationUtil::putIslandOnDirtyList (locked)
void IslandManager::PutIslandOnDirtyListLocked(SimulationIsland* island)
{
    std::lock_guard<std::mutex> lock(m_dirtyListLock);
    PutIslandOnDirtyList(island);
}

// NOTE: name guessed; the console sets the island's split-check bits and queues it.
// @func 0x0096ADB8 hkpWorldOperationUtil::markIslandForSplitCheck
void IslandManager::RequestSplitCheck(SimulationIsland* island)
{
    island->m_splitCheckRequested = true;
    PutIslandOnDirtyList(island);
}

SimulationIsland* IslandManager::IslandOf(const Body* body) const { return body ? body->m_island : nullptr; }

// @func 0x0096DF18 hkpWorldOperationUtil::internalMergeTwoIslands
void IslandManager::MergeInto(SimulationIsland* target, SimulationIsland* source)
{
    if (target == source)
        return;
    target->MarkForWrite();
    source->MarkForWrite();
    for (Body* body : source->m_entities)
        target->AddEntity(body);
    source->m_entities.clear();
    for (Action* action : source->m_actions) {
        if (action)
            target->AddAction(action);
    }
    source->m_actions.clear();
    // Whatever was asked of the source still has to be done.
    if (source->m_dirtyListIndex != -1)
        PutIslandOnDirtyList(target);
    target->m_actionListCleanupNeeded |= source->m_actionListCleanupNeeded;
    target->m_splitCheckRequested |= source->m_splitCheckRequested;
    target->m_shouldBeActive |= source->m_shouldBeActive;
    Destroy(source);
}

// The bigger island takes the other one in.
// NOTE: the console adds the merge to its queue when the world is locked; World::JoinIslands does so.
// @func 0x00970988 hkpWorldOperationUtil::mergeIslands (NOTE: name from its role)
void IslandManager::MergeIslands(Body* a, Body* b)
{
    SimulationIsland* target = IslandOf(a);
    SimulationIsland* source = IslandOf(b);
    if (!target || !source || target == source)
        return;
    if (target->m_entities.size() < source->m_entities.size())
        std::swap(target, source);
    if (target->m_active != source->m_active)
        Activate(target->m_active ? source : target);
    MergeInto(target, source);
}

void IslandManager::RequestActivity(SimulationIsland* island, bool active)
{
    island->m_shouldBeActive = active;
    if (island->m_active != active)
        PutIslandOnDirtyList(island);
}

// NOTE: on the console these also move the bodies' collision data to the present time and tell the world's
// island listeners, which the game has none of.
void IslandManager::Activate(SimulationIsland* island)
{
    island->m_active = island->m_shouldBeActive = true;
    for (Body* body : island->m_entities)
        if (!body->m_active)
            body->Activate();
}

void IslandManager::Deactivate(SimulationIsland* island)
{
    island->m_active = island->m_shouldBeActive = false;
    for (Body* body : island->m_entities) {
        body->m_active = false;
        body->m_linearVelocity = {};
        body->m_angularVelocity = {};
    }
}

// NOTE: here the console makes sure once more that every body of an island is at rest before it puts it to
// sleep (the port's rest times say so already), and merges what is left of small islands.
// @func 0x00957840 hkAlgorithm::quickSortRecursive<hkpSimulationIsland*> (by first entity uid)
// @func 0x00976DB0 hkpWorldOperationUtil::cleanupDirtyIslands (NOTE: name from its role)
void IslandManager::CleanUpDirtyIslands()
{
    std::vector<SimulationIsland*> islands;
    islands.swap(m_dirtyIslands);
    islands.erase(std::remove(islands.begin(), islands.end(), nullptr), islands.end());   // destroyed since
    std::sort(islands.begin(), islands.end(), SimulationIsland::UidLess);
    for (SimulationIsland* island : islands)
        island->m_dirtyListIndex = -1;
    for (SimulationIsland* island : islands) {
        if (island->m_actionListCleanupNeeded)
            island->CleanUpActionList();
        if (island->m_shouldBeActive == island->m_active)
            continue;
        if (island->m_shouldBeActive)
            Activate(island);
        else
            Deactivate(island);
    }
}

// Splits an island whose entities no longer form one connected group: the biggest
// group stays in the island (hkUnionFind::moveBiggestGroupToIndexZero), every other
// group becomes a new island with the activation state of the original.
// NOTE: the console also moves each group's agent entries into the new island's track
// (the PC world keeps one track) and its actions and constraints (the PC actions are
// not tied to islands for stepping); entity order inside a group is kept.
// @func 0x00971608 hkpWorldOperationUtil::splitSimulationIsland
// @func 0x0096B5E8 hkpWorldOperationUtil::splitSimulationIsland (the multithreaded simulation's copy)
// @func 0x0096EB18 hkpWorldOperationUtil::splitSimulationIsland (copy that also takes the island off the check list)
bool IslandManager::SplitIfApart(SimulationIsland* island, const std::vector<IslandEdge>& edges)
{
    IslandUnionFind groups(int(island->m_entities.size()));
    if (island->IsFullyConnected(groups, edges))
        return false;
    SplitInto(island, groups);
    return true;
}

// The biggest group stays; every other one moves to an island of its own.
// @func 0x00961A90 hkpMultiThreadedSimulation, splitting an island at once (NOTE: name from its use)
void IslandManager::SplitInto(SimulationIsland* island, IslandUnionFind& groups)
{
    island->MarkForWrite();
    int biggest = groups.Find(0);
    for (int i = 1; i < groups.Count(); ++i) {
        if (groups.GroupSize(i) > groups.GroupSize(biggest))
            biggest = groups.Find(i);
    }
    std::map<int, SimulationIsland*> islandOfGroup;
    std::vector<Body*> entities;
    entities.swap(island->m_entities);
    for (size_t i = 0; i < entities.size(); ++i) {
        const int group = groups.Find(int(i));
        SimulationIsland*& part = islandOfGroup[group];
        if (!part)
            part = group == biggest ? island : NewIsland(island->m_active);
        part->AddEntity(entities[i]);
    }
}

void IslandManager::Update(const std::vector<IslandEdge>& edges)
{
    for (const IslandEdge& edge : edges)
        MergeIslands(const_cast<Body*>(edge.first), const_cast<Body*>(edge.second));

    // Active islands may have fallen apart; sleeping ones keep their shape.
    if (!m_world->CreationInfo().m_enableSimulationIslands)
        return;
    std::unordered_map<const SimulationIsland*, std::vector<IslandEdge>> edgesOf;
    for (const IslandEdge& edge : edges)
        if (const SimulationIsland* island = IslandOf(edge.first); island && island == IslandOf(edge.second))
            edgesOf[island].push_back(edge);
    struct Check {
        SimulationIsland* island;
        const std::vector<IslandEdge>* edges;
        IslandUnionFind groups;
        bool isConnected = true;
    };
    std::vector<Check> checks;
    for (const auto& island : m_islands) {
        if (!island->m_active)
            continue;
        island->m_splitCheckRequested = false;
        if (island->m_entities.size() > 1)
            checks.push_back({ island.get(), &edgesOf[island.get()], IslandUnionFind(int(island->m_entities.size())) });
    }
    // Looking whether they hold together is spread over the threads; the splitting changes the world's lists.
    // @func 0x00961B18 hkpMultiThreadedSimulation split island job (NOTE: name from its timer, "TtSplitIsle")
    constexpr int kIslandsPerJob = 16;
    StepJobs jobs;
    jobs.AddRange(int(checks.size()), kIslandsPerJob, [&checks](int first, int last) {
        for (int i = first; i < last; ++i) {
            Check& check = checks[size_t(i)];
            check.isConnected = check.island->IsFullyConnected(check.groups, *check.edges);
        }
    });
    jobs.Run();
    for (Check& check : checks)
        if (!check.isConnected)
            SplitInto(check.island, check.groups);
}

// ---------------------------------------------------------------------------

namespace {
std::unordered_map<const World*, std::unique_ptr<IslandManager>>& Registry()
{
    static std::unordered_map<const World*, std::unique_ptr<IslandManager>> registry;
    return registry;
}
} // namespace

// @func 0x0096AB18 hkpWorldOperationUtil island sort predicate (first entity uid less)
// @func 0x00956018 hkpMultiThreadedSimulation island sort predicate (same comparison, hkBool result; that copy skips the null checks)
bool SimulationIsland::UidLess(const SimulationIsland* a, const SimulationIsland* b)
{
    if (!b)
        return false;
    if (!a)
        return true;
    return a->m_entities.front()->uid < b->m_entities.front()->uid;
}

// @func 0x009432C0 hkpDefaultWorldMemoryWatchDog::freeHeapMemoryTillRequestedAmountIsAvailable
void WorldMemoryWatchDog::FreeHeapMemoryTillRequestedAmountIsAvailable(World& world) const
{
    auto& memory = hk::MemorySystem::getInstance();
    IslandManager& islands = IslandsOf(world);

    // Active islands are visited before sleeping ones, both from the back.
    // NOTE: the console walks its active and inactive island arrays; the PC manager
    // keeps one list, so it is split by state here.
    std::vector<SimulationIsland*> order;
    for (bool active : {true, false})
        for (auto it = islands.Islands().rbegin(); it != islands.Islands().rend(); ++it)
            if ((*it)->IsActive() == active)
                order.push_back(it->get());

    // Pass by pass, remove every body at or above the current level, then drop to
    // the highest level that was left behind.
    int level = 127;
    while (level > 0) {
        int nextLevel = 0;
        for (SimulationIsland* island : order) {
            const std::vector<Body*> entities = island->Entities();   // removal edits the island
            for (auto it = entities.rbegin(); it != entities.rend(); ++it) {
                Body* body = *it;
                if (body->GetWorld() != &world)
                    continue;   // already taken out; islands catch up at the end of the step
                if (body->autoRemoveLevel < level) {
                    nextLevel = std::max<int>(nextLevel, body->autoRemoveLevel);
                    continue;
                }
                world.Remove(body);
                if (memory.heapCanAllocTotal(m_minHeapMemoryRequired))
                    return;
            }
            if (memory.heapCanAllocTotal(m_minHeapMemoryRequired))
                return;
        }
        // Islands emptied by the removals are gone; collect the order again.
        order.clear();
        for (bool active : {true, false})
            for (auto it = islands.Islands().rbegin(); it != islands.Islands().rend(); ++it)
                if ((*it)->IsActive() == active)
                    order.push_back(it->get());
        level = nextLevel;
    }
}

// @func 0x00982C38 hkpSimulationIsland::getRequiredSolverBufferSize
int SimulationIsland::RequiredSolverBufferSize() const
{
    constexpr int kHeaderBytes = 0x90;
    constexpr int kBytesPerEntity = 128;
    return kHeaderBytes + kBytesPerEntity * int(m_entities.size());
}

// NOTE: on a multithreaded world the console also takes the broad phase's own buffer
// need as a lower bound for the maximum.
// @func 0x0092E168 hkpWorld::calcRequiredSolverBufferSize
void WorldMemoryWatchDog::CalcRequiredSolverBufferSize(World& world, MemUsageInfo& infoOut)
{
    infoOut = MemUsageInfo{};
    const auto& islands = IslandsOf(world).Islands();
    for (auto it = islands.rbegin(); it != islands.rend(); ++it) {
        SimulationIsland* island = it->get();
        if (!island->IsActive())
            continue;
        const int size = island->RequiredSolverBufferSize();
        infoOut.sumRuntimeBlockSize += size;
        if (infoOut.maxRuntimeBlockSize < size) {
            infoOut.maxRuntimeBlockSize = size;
            infoOut.largestSimulationIsland = island;
        }
    }
}

// @func 0x009431EC hkpDefaultWorldMemoryWatchDog::reduceConstraintsInIsland
void WorldMemoryWatchDog::ReduceConstraintsInIsland(const MemUsageInfo& info, int /*numIterations*/) const
{
    SimulationIsland* island = info.largestSimulationIsland;
    if (!island || island->Entities().empty())
        return;
    Body* body = island->Entities().front();
    if (World* world = island->GetWorld()) {
        IslandsOf(*world).RemoveEntityFromIsland(body);
        world->Remove(body);
    }
}

IslandManager& IslandsOf(World& world)
{
    auto& slot = Registry()[&world];
    if (!slot)
        slot = std::make_unique<IslandManager>(&world);
    return *slot;
}

void ReleaseIslands(World& world)
{
    Registry().erase(&world);
}

} // namespace sly::physics
