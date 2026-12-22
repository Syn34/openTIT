// openTIT - Broad phase of the physics world: which objects are near which.
//
// Every body and phantom of a world has its bounding box in Havok's dynamic tree
// (middleware/havok/hkTreeBroadPhase.h). Box and ray queries only look at what the tree
// finds near them, and for every object the broad phase remembers which others its box
// touches ("partners"; hkpTypedBroadPhaseDispatcher's collision pairs on the console).
//
// The boxes in the tree are a little larger than the objects, so answers may name objects
// that are only close: callers test what they need exactly.
#pragma once

#include "ape/math/ApeBounds.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace hk {
struct Aabb;
} // namespace hk

namespace sly {
namespace physics {

class WorldObject;

class WorldBroadPhase {
public:
    WorldBroadPhase();
    ~WorldBroadPhase();
    WorldBroadPhase(const WorldBroadPhase&) = delete;
    WorldBroadPhase& operator=(const WorldBroadPhase&) = delete;

    void Add(WorldObject& object);
    void Remove(WorldObject& object);
    // The object's box is another one now.
    void Update(WorldObject& object);
    // Several at once, with the boxes to use for them (a moving body's covers its way).
    void Update(const std::vector<WorldObject*>& objects, const std::vector<ape::Aabb>& boxes);
    // The object is of another kind now (a body's motion type changed): it is paired anew.
    void Reinsert(WorldObject& object);
    // Once per step: keeps the tree in good shape.
    void Optimize(float dt);

    // Objects are numbered in the order in which they were added.
    std::uint64_t OrderOf(const WorldObject& object) const;
    // The first partner of `object` that is numbered above `last`, which becomes its number; null at
    // the end. Partners may come and go between the calls. Bodies that nothing can push are not
    // partners of each other, nor are two phantoms.
    WorldObject* NextPartner(const WorldObject& object, std::uint64_t& last) const;
    std::vector<WorldObject*> Partners(const WorldObject& object) const;

    // Everything near the box / the segment, in the order it was added.
    std::vector<WorldObject*> NearBox(const ape::Aabb& box) const;
    std::vector<WorldObject*> NearSegment(const ape::Vec3& from, const ape::Vec3& to) const;

    std::size_t NumObjects() const;

private:
    struct Entry;
    class Tree;
    class Collector;
    struct ChangedPairs;

    Entry* Find(const WorldObject& object) const;
    void Apply(const ChangedPairs& changes);
    bool StillFits(const Entry& entry, const hk::Aabb& box) const;
    static std::vector<WorldObject*> InOrder(std::vector<Entry*>& entries);

    std::unique_ptr<Tree> m_tree;
    std::vector<std::unique_ptr<Entry>> m_entries;   // by their index
    std::uint64_t m_lastOrder = 0;
};

} // namespace physics
} // namespace sly
