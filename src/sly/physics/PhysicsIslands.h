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
// The PC world keeps its islands beside it (one IslandManager per World) and rebuilds
// membership at the end of each step from the step's contacts and constraints.
// Fixed and keyframed bodies never join an island (they do not carry motion across).
#pragma once
#include <memory>
#include <utility>
#include <vector>

namespace sly::physics {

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

    World* GetWorld() const { return m_world; }
    const std::vector<Body*>& Entities() const { return m_entities; }
    bool IsActive() const { return m_active; }
    void SetActive(bool active) { m_active = active; }
    int IndexOf(const Body* body) const;
    void AddEntity(Body* body);
    // Takes `body` out (the last entity fills its slot).
    void RemoveEntity(Body* body);

    // Joins the island's entities that `edges` connect in `groups` (indexed like
    // Entities()). Returns true as soon as they form one group.
    bool IsFullyConnected(IslandUnionFind& groups, const std::vector<IslandEdge>& edges) const;
    bool IsFullyConnected(const std::vector<IslandEdge>& edges) const;

private:
    friend class IslandManager;

    World* m_world;
    std::vector<Body*> m_entities;
    bool m_active = true;
};

class IslandManager {
public:
    explicit IslandManager(World* world) : m_world(world) {}

    // Brings membership up to date with the world's bodies and this step's joints:
    // bodies that left the world drop out, new dynamic bodies get an island, joined
    // islands merge (an active and a sleeping island merge into an active one) and
    // active islands that fell apart split.
    void Update(const std::vector<Body*>& bodies, const std::vector<IslandEdge>& edges);

    // The island of `body` (null for fixed / keyframed bodies and bodies not seen yet).
    SimulationIsland* IslandOf(const Body* body) const;
    const std::vector<std::unique_ptr<SimulationIsland>>& Islands() const { return m_islands; }

private:
    SimulationIsland* NewIsland();
    void MergeInto(SimulationIsland* target, SimulationIsland* source);
    void SplitIsland(SimulationIsland* island, const std::vector<IslandEdge>& edges);
    void RemoveEmptyIslands();

    World* m_world;
    std::vector<std::unique_ptr<SimulationIsland>> m_islands;
};

// The islands of `world` (created on first use) and their release when the world goes.
IslandManager& IslandsOf(World& world);
void ReleaseIslands(World& world);

} // namespace sly::physics
