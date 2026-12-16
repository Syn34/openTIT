// openTIT - Simulation islands; see PhysicsIslands.h.
#include "sly/physics/PhysicsIslands.h"

#include <algorithm>
#include <map>
#include <unordered_map>
#include <unordered_set>

#include "sly/physics/PhysicsWorld.h"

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

int SimulationIsland::IndexOf(const Body* body) const
{
    const auto it = std::find(m_entities.begin(), m_entities.end(), body);
    return it == m_entities.end() ? -1 : int(it - m_entities.begin());
}

// @func 0x009866E4 hkpSimulationIsland::internalAddEntity
void SimulationIsland::AddEntity(Body* body)
{
    m_entities.push_back(body);
}

// @func 0x009867A8 hkpSimulationIsland::internalRemoveEntity
void SimulationIsland::RemoveEntity(Body* body)
{
    const int index = IndexOf(body);
    if (index < 0)
        return;
    m_entities[size_t(index)] = m_entities.back();
    m_entities.pop_back();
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

SimulationIsland* IslandManager::NewIsland()
{
    m_islands.push_back(std::make_unique<SimulationIsland>(m_world));
    return m_islands.back().get();
}

SimulationIsland* IslandManager::IslandOf(const Body* body) const
{
    for (const auto& island : m_islands) {
        if (island->IndexOf(body) >= 0)
            return island.get();
    }
    return nullptr;
}

// Moves every entity of `source` into `target`. A sleeping island that merges with
// an awake one wakes up (the console fires islandActivated for it).
// @func 0x0096DF18 hkpWorldOperationUtil::internalMergeTwoIslands
void IslandManager::MergeInto(SimulationIsland* target, SimulationIsland* source)
{
    if (target == source)
        return;
    target->m_entities.insert(target->m_entities.end(), source->m_entities.begin(), source->m_entities.end());
    source->m_entities.clear();
    target->m_active = target->m_active || source->m_active;
}

// Splits an island whose entities no longer form one connected group: each group
// becomes its own island with the activation state of the original.
void IslandManager::SplitIsland(SimulationIsland* island, const std::vector<IslandEdge>& edges)
{
    IslandUnionFind groups(int(island->m_entities.size()));
    if (island->IsFullyConnected(groups, edges))
        return;

    std::map<int, SimulationIsland*> islandOfGroup;
    std::vector<Body*> keep;
    const int first = groups.Find(0);
    for (size_t i = 0; i < island->m_entities.size(); ++i) {
        Body* body = island->m_entities[i];
        const int group = groups.Find(int(i));
        if (group == first) {
            keep.push_back(body);
            continue;
        }
        SimulationIsland*& part = islandOfGroup[group];
        if (!part) {
            part = NewIsland();
            part->m_active = island->m_active;
        }
        part->m_entities.push_back(body);
    }
    island->m_entities = std::move(keep);
}

void IslandManager::RemoveEmptyIslands()
{
    m_islands.erase(std::remove_if(m_islands.begin(), m_islands.end(),
                                   [](const auto& island) { return island->m_entities.empty(); }),
                    m_islands.end());
}

void IslandManager::Update(const std::vector<Body*>& bodies, const std::vector<IslandEdge>& edges)
{
    // Membership follows the world: departed or no-longer-dynamic bodies drop out.
    std::unordered_set<const Body*> inWorld;
    for (const Body* body : bodies) {
        if (JoinsIslands(body))
            inWorld.insert(body);
    }
    std::unordered_map<const Body*, SimulationIsland*> islandOf;
    for (const auto& island : m_islands) {
        const std::vector<Body*> members = island->m_entities;
        for (Body* body : members) {
            if (inWorld.count(body) == 0 || islandOf.count(body) != 0)
                island->RemoveEntity(body);
            else
                islandOf[body] = island.get();
        }
    }
    // New dynamic bodies start in their own island, awake like the body.
    for (Body* body : bodies) {
        if (!JoinsIslands(body) || islandOf.count(body))
            continue;
        SimulationIsland* island = NewIsland();
        island->AddEntity(body);
        island->m_active = body->IsActive();
        islandOf[body] = island;
    }

    // Merge the islands that a joint connects (bigger island absorbs the smaller).
    for (const IslandEdge& edge : edges) {
        if (!JoinsIslands(edge.first) || !JoinsIslands(edge.second))
            continue;
        auto itA = islandOf.find(edge.first);
        auto itB = islandOf.find(edge.second);
        if (itA == islandOf.end() || itB == islandOf.end() || itA->second == itB->second)
            continue;
        SimulationIsland* target = itA->second;
        SimulationIsland* source = itB->second;
        if (target->m_entities.size() < source->m_entities.size())
            std::swap(target, source);
        for (Body* body : source->m_entities)
            islandOf[body] = target;
        MergeInto(target, source);
    }
    RemoveEmptyIslands();

    // Active islands may have fallen apart; sleeping ones keep their shape.
    const size_t count = m_islands.size();
    for (size_t i = 0; i < count; ++i) {
        SimulationIsland* island = m_islands[i].get();
        if (island->m_active && island->m_entities.size() > 1)
            SplitIsland(island, edges);
    }
}

// ---------------------------------------------------------------------------

namespace {
std::unordered_map<const World*, std::unique_ptr<IslandManager>>& Registry()
{
    static std::unordered_map<const World*, std::unique_ptr<IslandManager>> registry;
    return registry;
}
} // namespace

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
