// openTIT - hkpWorld entry points as thin adapters onto sly::physics::World.
#include "sly/physics/HavokWorldAdapters.h"
#include "middleware/havok/hkCollisionQueryJobs.h"

#include "sly/physics/PhysicsConstraints.h"

#include "middleware/havok/hkEntityCallbackUtil.h"
#include "middleware/havok/hkEntityTargets.h"

#include <algorithm>
#include <utility>

namespace sly {
namespace physics {
namespace havok {

// @func 0x0092F2A8 hkpWorld::addEntity
Body* WorldAddEntity(World& world, Body* body, EntityActivation activation)
{
    if (!body)
        return nullptr;
    world.Add(body, activation == EntityActivation::Activate);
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

namespace {

// Runs `change` on each object now, or queues it per object while the world is locked.
template <class Object, class Change>
void changeEach(World& world, Object* const* objects, int count, Change change)
{
    for (int i = 0; i < count; ++i) {
        Object* object = objects[i];
        if (!object)
            continue;
        if (!world.CriticalOperationsLocked()) {
            change(object);
            continue;
        }
        object->AddReference();
        world.QueueOperation([object, change] {
            change(object);
            object->RemoveReference();
        });
    }
}

// Listeners may take phantoms out of the world while their overlaps change.
void refreshAllPhantoms(World& world)
{
    std::vector<Phantom*> phantoms = world.Phantoms();
    for (Phantom* phantom : phantoms)
        phantom->AddReference();
    for (Phantom* phantom : phantoms) {
        world.RefreshPhantom(phantom);
        phantom->RemoveReference();
    }
}

} // namespace

// @func 0x009301F0 hkpWorld::addEntityBatch
void WorldAddEntityBatch(World& world, Body* const* bodies, int numBodies, EntityActivation activation)
{
    changeEach(world, bodies, numBodies, [&world, activation](Body* body) {
        if (body->InWorld())
            return;
        WorldAddEntity(world, body, activation);
        if (hk::EntityCallbackTarget* target = hk::findCallbackTarget(body))
            hk::EntityCallbackUtil::fireEntityAdded(target);
    });
}

// @func 0x0092F8F0 hkpWorld::removeEntityBatch
void WorldRemoveEntityBatch(World& world, Body* const* bodies, int numBodies)
{
    changeEach(world, bodies, numBodies, [&world](Body* body) {
        if (body->GetWorld() != &world)
            return;
        if (hk::EntityCallbackTarget* target = hk::findCallbackTarget(body))
            hk::EntityCallbackUtil::fireEntityRemoved(target);
        world.Remove(body);
    });
}

// @func 0x009326E0 hkpWorld::addPhantomBatch
void WorldAddPhantomBatch(World& world, Phantom* const* phantoms, int numPhantoms)
{
    changeEach(world, phantoms, numPhantoms, [&world](Phantom* phantom) { world.Add(phantom); });
}

// @func 0x00932118 hkpWorld::removePhantomBatch
void WorldRemovePhantomBatch(World& world, Phantom* const* phantoms, int numPhantoms)
{
    changeEach(world, phantoms, numPhantoms, [&world](Phantom* phantom) { world.Remove(phantom); });
}

// @func 0x00935E08 hkpWorld::addPhysicsSystem
void WorldAddPhysicsSystem(World& world, const PhysicsSystem& system)
{
    WorldAddEntityBatch(world, system.bodies.data(), int(system.bodies.size()),
                        system.isActive ? EntityActivation::Activate : EntityActivation::DoNotActivate);
    for (Constraint* constraint : system.constraints)
        WorldAddConstraint(world, constraint);
    for (std::unique_ptr<Action>& action : system.actions)
        WorldAddAction(world, action.release());
    system.actions.clear();
    WorldAddPhantomBatch(world, system.phantoms.data(), int(system.phantoms.size()));
}

// @func 0x00933938 hkpWorld::addConstraint
Constraint* WorldAddConstraint(World& world, Constraint* constraint)
{
    changeEach(world, &constraint, 1, [&world](Constraint* added) { world.AddConstraint(added); });
    return constraint;
}

// @func 0x00930B70 hkpWorld::updateCollisionFilterOnEntity
void WorldUpdateCollisionFilterOnEntity(World& world, Body* body)
{
    changeEach(world, &body, 1, [&world](Body* changed) {
        if (changed->GetWorld() != &world)
            return;
        world.RefilterContacts(changed);
        refreshAllPhantoms(world);
    });
}

// @func 0x00937A60 hkpWorld::updateCollisionFilterOnWorld
void WorldUpdateCollisionFilterOnWorld(World& world)
{
    const auto refilter = [&world] {
        world.RefilterContacts(nullptr);
        refreshAllPhantoms(world);
    };
    if (world.CriticalOperationsLocked())
        world.QueueOperation(refilter);
    else
        refilter();
}

// @func 0x0093D8E8 hkpWorld::setCollisionFilter
void WorldSetCollisionFilter(World& world, World::PairFilter filter, bool runUpdateFilterOnWorld)
{
    world.SetPairFilter(std::move(filter));
    if (runUpdateFilterOnWorld)
        WorldUpdateCollisionFilterOnWorld(world);
}

// NOTE: the console also hands the queue the functions that take, split and finish the jobs of a step, and the SPU
// programs for them; the port's step has a job list of its own over the same threads (PhysicsStepJobs.h).
// @func 0x0094059C hkpWorld::registerWithJobQueue
void WorldRegisterWithJobQueue(World&, hk::JobQueue& queue)
{
    hk::query_jobs::registerCollisionQueryJobs(queue);
    hk::query_jobs::registerRayCastQueryJobs(queue);
}

} // namespace havok
} // namespace physics
} // namespace sly
