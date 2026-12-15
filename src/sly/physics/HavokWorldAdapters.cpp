// openTIT - hkpWorld entry points as thin adapters onto sly::physics::World.
#include "sly/physics/HavokWorldAdapters.h"

#include "sly/physics/PhysicsConstraints.h"

#include <algorithm>

namespace sly {
namespace physics {
namespace havok {

// @func 0x0092F2A8 hkpWorld::addEntity
Body* WorldAddEntity(World& world, Body* body, EntityActivation activation)
{
    if (!body)
        return nullptr;
    world.Add(body);
    // World::Add wakes the body; an entity added inactive keeps sleeping as Havok
    // leaves it in an inactive island.
    // NOTE: the PC Body has no public way to put a body to sleep, so DoNotActivate
    // bodies start awake and fall asleep through the normal sleep timer.
    (void)activation;
    return body;
}

// @func 0x0092FFC8 hkpWorld::removeEntity
bool WorldRemoveEntity(World& world, Body* body)
{
    if (!body || body->GetWorld() != &world)
        return false;
    world.Remove(body); // also takes the body's constraints out of the world
    return true;
}

// @func 0x00931D10 hkpWorld::addPhantom
Phantom* WorldAddPhantom(World& world, Phantom* phantom)
{
    world.Add(phantom);
    return phantom;
}

// @func 0x00931F00 hkpWorld::removePhantom
void WorldRemovePhantom(World& world, Phantom* phantom)
{
    world.Remove(phantom);
}

// @func 0x009315F0 hkpWorld::updateCollisionFilterOnPhantom
void WorldUpdateCollisionFilterOnPhantom(World& world, Phantom* phantom)
{
    // The console removes and re-adds the phantom's broadphase pairs; the PC
    // phantom simply re-queries its overlaps with the current filter.
    world.RefreshPhantom(phantom);
}

// @func 0x0092E9D8 hkpWorld::addAction
Action* WorldAddAction(World& world, Action* action)
{
    world.AddAction(action);
    return action;
}

// @func 0x00933120 hkpWorld::removeAction
void WorldRemoveAction(World& world, Action* action)
{
    world.RemoveAction(action);
}

// @func 0x009334A0 hkpWorld::removeConstraint
bool WorldRemoveConstraint(World& world, Constraint* constraint)
{
    const auto& constraints = world.Constraints();
    if (std::find(constraints.begin(), constraints.end(), constraint) == constraints.end())
        return false;
    world.RemoveConstraint(constraint);
    return true;
}

// hkpWorld::castRay with a closest-hit output on port vectors; the Havok-typed entry
// points (hk::worldCastRay, middleware/havok/hkWorldQueries.h) carry the tags.
bool WorldCastRay(const World& world, const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo,
                  RayResult& out)
{
    return world.CastRayClosest(from, to, filterInfo, out);
}

} // namespace havok
} // namespace physics
} // namespace sly
