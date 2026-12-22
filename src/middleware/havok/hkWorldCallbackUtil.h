// hkpWorldCallbackUtil: delivers world-level events to the listeners registered on a
// world (entity, phantom, action, constraint, contact, step and deletion listeners).
// As for the per-entity lists, listeners are called last-registered first, and slots
// emptied by listeners that removed themselves during the call are dropped afterwards.
#pragma once
#include <vector>

#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkEntityCallbackUtil.h"

namespace hk {

struct StepInfo;
struct SimulationIsland;
struct ContactImpulseLimitBreachedEvent;

class ActionListener {
public:
    virtual ~ActionListener() = default;
    virtual void actionAddedCallback(void* action) {}
    virtual void actionRemovedCallback(void* action) {}
};
// hkpIslandActivationListener
class IslandActivationListener {
public:
    virtual ~IslandActivationListener() = default;
    virtual void islandActivatedCallback(SimulationIsland* island) {}
    virtual void islandDeactivatedCallback(SimulationIsland* island) {}
};
class WorldStepListener {   // hkpWorldPostIntegrateListener / hkpWorldPostCollideListener
public:
    virtual ~WorldStepListener() = default;
    virtual void stepCallback(void* world, const StepInfo& stepInfo) {}
};
class IslandStepListener {  // hkpIslandPostIntegrateListener / hkpIslandPostCollideListener
public:
    virtual ~IslandStepListener() = default;
    virtual void stepCallback(SimulationIsland* island, const StepInfo& stepInfo) {}
};
class ContactImpulseLimitBreachedListener {
public:
    virtual ~ContactImpulseLimitBreachedListener() = default;
    virtual void contactImpulseLimitBreachedCallback(const ContactImpulseLimitBreachedEvent* breached,
                                                     int numBreached) {}
};

// The listener lists of hkpWorld (console offsets in comments).
struct WorldListenerLists {
    sly::physics::World* world = nullptr;                                 // the world they belong to
    std::vector<ActionListener*> actionListeners;                         // +0x120
    std::vector<EntityListener*> entityListeners;                         // +0x12C
    std::vector<PhantomListener*> phantomListeners;                       // +0x138
    std::vector<ConstraintListener*> constraintListeners;                 // +0x144
    std::vector<WorldDeletionListener*> worldDeletionListeners;           // +0x150
    std::vector<IslandActivationListener*> islandActivationListeners;     // +0x15C
    std::vector<WorldPostSimulationListener*> worldPostSimulationListeners; // +0x168
    std::vector<WorldStepListener*> worldPostIntegrateListeners;          // +0x174
    std::vector<WorldStepListener*> worldPostCollideListeners;            // +0x180
    std::vector<IslandStepListener*> islandPostIntegrateListeners;        // +0x18C
    std::vector<IslandStepListener*> islandPostCollideListeners;          // +0x198
    std::vector<ContactListener*> contactListeners;                       // +0x1A4
    std::vector<ContactImpulseLimitBreachedListener*> contactImpulseLimitBreachedListeners; // +0x1B0
};

// hkpViolatedConstraintArray: constraints the solver found violated this step (at
// most 128 are remembered; the count keeps going).
struct ViolatedConstraintArray {
    static constexpr int kCapacity = 128;
    int numConstraints = 0;
    ConstraintInstanceImpl* constraints[kCapacity] = {};
};

// hkpWorld::checkConstraintsViolated: tells the world's constraint listeners about
// each remembered violated constraint, then empties the array.
void checkConstraintsViolated(WorldListenerLists& world, ViolatedConstraintArray& violated);

namespace WorldCallbackUtil {
void fireActionAdded(WorldListenerLists& world, void* action);
void fireActionRemoved(WorldListenerLists& world, void* action);
void fireEntityAdded(WorldListenerLists& world, EntityCallbackTarget* entity);
void fireEntityRemoved(WorldListenerLists& world, EntityCallbackTarget* entity);
void fireEntityShapeSet(WorldListenerLists& world, EntityCallbackTarget* entity);
void fireEntitySetMotionType(WorldListenerLists& world, EntityCallbackTarget* entity);
void firePhantomAdded(WorldListenerLists& world, sly::physics::Phantom* phantom);
void firePhantomRemoved(WorldListenerLists& world, sly::physics::Phantom* phantom);
void firePhantomShapeSet(WorldListenerLists& world, sly::physics::Phantom* phantom);
// hkpPhantom's own listener list (newest first, cleared slots dropped afterwards).
void firePhantomAdded(std::vector<PhantomListener*>& phantomListeners, sly::physics::Phantom* phantom);
void firePhantomRemoved(std::vector<PhantomListener*>& phantomListeners, sly::physics::Phantom* phantom);
void firePhantomShapeSet(std::vector<PhantomListener*>& phantomListeners, sly::physics::Phantom* phantom);
void fireConstraintAdded(WorldListenerLists& world, ConstraintInstanceImpl* constraint);
void fireConstraintRemoved(WorldListenerLists& world, ConstraintInstanceImpl* constraint);
void fireConstraintViolated(WorldListenerLists& world, ConstraintInstanceImpl* constraint);
void fireConstraintBroken(WorldListenerLists& world, const ConstraintBrokenEvent& event);
void fireWorldDeleted(WorldListenerLists& world);
void fireWorldRemoveAll(WorldListenerLists& world);
void fireWorldPostSimulationCallback(WorldListenerLists& world);
void fireInactiveEntityMoved(WorldListenerLists& world, EntityCallbackTarget* entity);
void fireWorldPostIntegrateCallback(WorldListenerLists& world, const StepInfo& stepInfo);
void fireWorldPostCollideCallback(WorldListenerLists& world, const StepInfo& stepInfo);
void fireIslandPostIntegrateCallback(WorldListenerLists& world, SimulationIsland* island, const StepInfo& stepInfo);
void fireIslandPostCollideCallback(WorldListenerLists& world, SimulationIsland* island, const StepInfo& stepInfo);
// The island's listeners on the world first, then each of its entities' activation
// listeners.
void fireIslandActivated(WorldListenerLists& world, SimulationIsland* island,
                         const std::vector<EntityCallbackTarget*>& islandEntities);
void fireIslandDeactivated(WorldListenerLists& world, SimulationIsland* island,
                           const std::vector<EntityCallbackTarget*>& islandEntities);
void fireContactPointCallback(WorldListenerLists& world, const ContactPointEvent& event);
void fireCollisionAdded(WorldListenerLists& world, const CollisionEvent& event);
void fireCollisionRemoved(WorldListenerLists& world, const CollisionEvent& event);
void fireContactPointAdded(WorldListenerLists& world, ContactPointAddedEvent& event);
void fireContactPointRemoved(WorldListenerLists& world, ContactPointRemovedEvent& event);
void fireContactProcess(WorldListenerLists& world, ContactProcessEvent& event);
void fireContactImpulseLimitBreached(WorldListenerLists& world, const ContactImpulseLimitBreachedEvent* breached,
                                     int numBreached);
} // namespace WorldCallbackUtil

} // namespace hk
