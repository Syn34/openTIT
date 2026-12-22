// hkpWorldCallbackUtil; see hkWorldCallbackUtil.h.
#include "middleware/havok/hkWorldCallbackUtil.h"

#include "sly/physics/PhysicsWorld.h"

namespace hk::WorldCallbackUtil {

namespace {
template <class L, class F>
void fire(std::vector<L*>& listeners, F call)
{
    fireReverse(listeners, call);
    removeNullListeners(listeners);
}
} // namespace

// @func 0x00962CC8 hkpWorldCallbackUtil::fireActionAdded
void fireActionAdded(WorldListenerLists& world, void* action)
{
    fire(world.actionListeners, [&](auto* l) { l->actionAddedCallback(action); });
}

// @func 0x00962AE8 hkpWorldCallbackUtil::fireActionRemoved
void fireActionRemoved(WorldListenerLists& world, void* action)
{
    fire(world.actionListeners, [&](auto* l) { l->actionRemovedCallback(action); });
}

// @func 0x00963448 hkpWorldCallbackUtil::fireEntityAdded
void fireEntityAdded(WorldListenerLists& world, EntityCallbackTarget* entity)
{
    fire(world.entityListeners, [&](auto* l) { l->entityAddedCallback(entity); });
}

// @func 0x00963268 hkpWorldCallbackUtil::fireEntityRemoved
void fireEntityRemoved(WorldListenerLists& world, EntityCallbackTarget* entity)
{
    fire(world.entityListeners, [&](auto* l) { l->entityRemovedCallback(entity); });
}

// @func 0x00963088 hkpWorldCallbackUtil::fireEntityShapeSet
void fireEntityShapeSet(WorldListenerLists& world, EntityCallbackTarget* entity)
{
    fire(world.entityListeners, [&](auto* l) { l->entityShapeSetCallback(entity); });
}

// @func 0x00962EA8 hkpWorldCallbackUtil::fireEntitySetMotionType
void fireEntitySetMotionType(WorldListenerLists& world, EntityCallbackTarget* entity)
{
    fire(world.entityListeners, [&](auto* l) { l->entitySetMotionTypeCallback(entity); });
}

// @func 0x00964160 hkpWorldCallbackUtil::firePhantomAdded
void firePhantomAdded(WorldListenerLists& world, sly::physics::Phantom* phantom)
{
    fire(world.phantomListeners, [&](auto* l) { l->phantomAddedCallback(phantom); });
}

// @func 0x00963F80 hkpWorldCallbackUtil::firePhantomRemoved
void firePhantomRemoved(WorldListenerLists& world, sly::physics::Phantom* phantom)
{
    fire(world.phantomListeners, [&](auto* l) { l->phantomRemovedCallback(phantom); });
}

// @func 0x00963DA0 hkpWorldCallbackUtil::firePhantomShapeSet
void firePhantomShapeSet(WorldListenerLists& world, sly::physics::Phantom* phantom)
{
    fire(world.phantomListeners, [&](auto* l) { l->phantomShapeSetCallback(phantom); });
}

// @func 0x00929468 hkpWorldCallbackUtil::firePhantomAdded (phantom's own listeners)
void firePhantomAdded(std::vector<PhantomListener*>& phantomListeners, sly::physics::Phantom* phantom)
{
    fire(phantomListeners, [&](auto* l) { l->phantomAddedCallback(phantom); });
}

// @func 0x009295B0 hkpWorldCallbackUtil::firePhantomRemoved (phantom's own listeners)
void firePhantomRemoved(std::vector<PhantomListener*>& phantomListeners, sly::physics::Phantom* phantom)
{
    fire(phantomListeners, [&](auto* l) { l->phantomRemovedCallback(phantom); });
}

// @func 0x00929320 hkpWorldCallbackUtil::firePhantomShapeSet (phantom's own listeners)
void firePhantomShapeSet(std::vector<PhantomListener*>& phantomListeners, sly::physics::Phantom* phantom)
{
    fire(phantomListeners, [&](auto* l) { l->phantomShapeSetCallback(phantom); });
}

// @func 0x00963BC0 hkpWorldCallbackUtil::fireConstraintAdded
void fireConstraintAdded(WorldListenerLists& world, ConstraintInstanceImpl* constraint)
{
    fire(world.constraintListeners, [&](auto* l) { l->constraintAddedCallback(constraint); });
}

// @func 0x009639E0 hkpWorldCallbackUtil::fireConstraintRemoved
void fireConstraintRemoved(WorldListenerLists& world, ConstraintInstanceImpl* constraint)
{
    fire(world.constraintListeners, [&](auto* l) { l->constraintRemovedCallback(constraint); });
}

// @func 0x00963800 hkpWorldCallbackUtil::fireConstraintViolated
void fireConstraintViolated(WorldListenerLists& world, ConstraintInstanceImpl* constraint)
{
    fire(world.constraintListeners, [&](auto* l) { l->constraintViolatedCallback(constraint); });
}

// @func 0x00963630 hkpWorldCallbackUtil::fireConstraintBroken
void fireConstraintBroken(WorldListenerLists& world, const ConstraintBrokenEvent& event)
{
    fire(world.constraintListeners, [&](auto* l) { l->constraintBreakingCallback(event); });
}

// @func 0x00965EF0 hkpWorldCallbackUtil::fireWorldDeleted
void fireWorldDeleted(WorldListenerLists& world)
{
    fire(world.worldDeletionListeners, [&](auto* l) { l->worldDeletedCallback(world.world); });
}

// @func 0x00965D10 hkpWorldCallbackUtil::fireWorldRemoveAll
void fireWorldRemoveAll(WorldListenerLists& world)
{
    fire(world.worldDeletionListeners, [&](auto* l) { l->worldRemoveAllCallback(world.world); });
}

// @func 0x00965278 hkpWorldCallbackUtil::fireWorldPostSimulationCallback
void fireWorldPostSimulationCallback(WorldListenerLists& world)
{
    fire(world.worldPostSimulationListeners, [&](auto* l) { l->postSimulationCallback(world.world); });
}

// @func 0x00964710 hkpWorldCallbackUtil::fireInactiveEntityMoved
void fireInactiveEntityMoved(WorldListenerLists& world, EntityCallbackTarget* entity)
{
    fire(world.worldPostSimulationListeners, [&](auto* l) { l->inactiveEntityMovedCallback(entity); });
}

// @func 0x00965090 hkpWorldCallbackUtil::fireWorldPostIntegrateCallback
void fireWorldPostIntegrateCallback(WorldListenerLists& world, const StepInfo& stepInfo)
{
    fire(world.worldPostIntegrateListeners, [&](auto* l) { l->stepCallback(&world, stepInfo); });
}

// @func 0x00964EA8 hkpWorldCallbackUtil::fireWorldPostCollideCallback
void fireWorldPostCollideCallback(WorldListenerLists& world, const StepInfo& stepInfo)
{
    fire(world.worldPostCollideListeners, [&](auto* l) { l->stepCallback(&world, stepInfo); });
}

// @func 0x00964CC0 hkpWorldCallbackUtil::fireIslandPostIntegrateCallback
void fireIslandPostIntegrateCallback(WorldListenerLists& world, SimulationIsland* island, const StepInfo& stepInfo)
{
    fire(world.islandPostIntegrateListeners, [&](auto* l) { l->stepCallback(island, stepInfo); });
}

// @func 0x00964AD8 hkpWorldCallbackUtil::fireIslandPostCollideCallback
void fireIslandPostCollideCallback(WorldListenerLists& world, SimulationIsland* island, const StepInfo& stepInfo)
{
    fire(world.islandPostCollideListeners, [&](auto* l) { l->stepCallback(island, stepInfo); });
}

// NOTE (both): the console holds the world's critical-operations lock across the calls
// and runs the operations the listeners queued afterwards; the port's world applies
// changes directly.
// @func 0x009658B8 hkpWorldCallbackUtil::fireIslandActivated
void fireIslandActivated(WorldListenerLists& world, SimulationIsland* island,
                         const std::vector<EntityCallbackTarget*>& islandEntities)
{
    fire(world.islandActivationListeners, [&](auto* l) { l->islandActivatedCallback(island); });
    for (EntityCallbackTarget* entity : islandEntities) {
        if (entity->m_extendedListeners)
            fire(entity->m_extendedListeners->activationListeners,
                 [&](auto* l) { l->entityActivatedCallback(entity); });
    }
}

// @func 0x00965460 hkpWorldCallbackUtil::fireIslandDeactivated
void fireIslandDeactivated(WorldListenerLists& world, SimulationIsland* island,
                           const std::vector<EntityCallbackTarget*>& islandEntities)
{
    fire(world.islandActivationListeners, [&](auto* l) { l->islandDeactivatedCallback(island); });
    for (EntityCallbackTarget* entity : islandEntities) {
        if (entity->m_extendedListeners)
            fire(entity->m_extendedListeners->activationListeners,
                 [&](auto* l) { l->entityDeactivatedCallback(entity); });
    }
}

// @func 0x00962720 hkpWorldCallbackUtil::fireContactPointCallback
void fireContactPointCallback(WorldListenerLists& world, const ContactPointEvent& event)
{
    fire(world.contactListeners, [&](auto* l) { l->contactPointCallback(event); });
}

// @func 0x009662B0 hkpWorldCallbackUtil::fireCollisionAdded
void fireCollisionAdded(WorldListenerLists& world, const CollisionEvent& event)
{
    fire(world.contactListeners, [&](auto* l) { l->collisionAddedCallback(event); });
}

// @func 0x009660D0 hkpWorldCallbackUtil::fireCollisionRemoved
void fireCollisionRemoved(WorldListenerLists& world, const CollisionEvent& event)
{
    fire(world.contactListeners, [&](auto* l) { l->collisionRemovedCallback(event); });
}

// @func 0x00964528 hkpWorldCallbackUtil::fireContactPointAdded
void fireContactPointAdded(WorldListenerLists& world, ContactPointAddedEvent& event)
{
    fire(world.contactListeners, [&](auto* l) { l->contactPointAddedCallback(event); });
}

// @func 0x00964340 hkpWorldCallbackUtil::fireContactPointRemoved
void fireContactPointRemoved(WorldListenerLists& world, ContactPointRemovedEvent& event)
{
    fire(world.contactListeners, [&](auto* l) { l->contactPointRemovedCallback(event); });
}

// @func 0x00962900 hkpWorldCallbackUtil::fireContactProcess
void fireContactProcess(WorldListenerLists& world, ContactProcessEvent& event)
{
    fire(world.contactListeners, [&](auto* l) { l->contactProcessCallback(event); });
}

// @func 0x009648F0 hkpWorldCallbackUtil::fireContactImpulseLimitBreached
void fireContactImpulseLimitBreached(WorldListenerLists& world, const ContactImpulseLimitBreachedEvent* breached, int numBreached)
{
    fire(world.contactImpulseLimitBreachedListeners, [&](auto* l) { l->contactImpulseLimitBreachedCallback(breached, numBreached); });
}

} // namespace hk::WorldCallbackUtil

namespace hk {

// The deleting one returns the interface's 4 bytes to the thread heap.
// @func 0x00759C3C hkpPhantomOverlapListener::~hkpPhantomOverlapListener
// @func 0x00759C4C hkpPhantomOverlapListener::~hkpPhantomOverlapListener (deleting)
PhantomOverlapListener::~PhantomOverlapListener() = default;

// @func 0x009CEFD0 hkpPhantomListener::phantomShapeSetCallback
void PhantomListener::phantomShapeSetCallback(sly::physics::Phantom* phantom)
{
    if (!phantom->GetWorld())
        return;
    phantomRemovedCallback(phantom);
    phantomAddedCallback(phantom);
}

// @func 0x0092D60C hkpWorld::checkConstraintsViolated
void checkConstraintsViolated(WorldListenerLists& world, ViolatedConstraintArray& violated)
{
    const int count = violated.numConstraints < ViolatedConstraintArray::kCapacity ? violated.numConstraints
                                                                                    : ViolatedConstraintArray::kCapacity;
    for (int i = 0; i < count; ++i)
        WorldCallbackUtil::fireConstraintViolated(world, violated.constraints[i]);
    violated.numConstraints = 0;
}

} // namespace hk
