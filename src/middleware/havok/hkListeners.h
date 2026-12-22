// The listener interfaces of the physics world. Each has one definition, here: worlds, entities, phantoms
// and constraints keep lists of them, and hkEntityCallbackUtil / hkWorldCallbackUtil call them.
//
// World and Phantom are the port's own (sly::physics); an entity is named by its callback target, which
// knows the body it stands for.
#pragma once

namespace sly::physics {
class Phantom;
class World;
class WorldObject;
} // namespace sly::physics

namespace hk {

class ConstraintInstanceImpl;
class EntityCallbackTarget;
struct CollisionEvent;
struct ConstraintBrokenEvent;
struct ConstraintRepairedEvent;
struct ContactPointAddedEvent;
struct ContactPointEvent;
struct ContactPointRemovedEvent;
struct ContactProcessEvent;

// hkpEntityListener
class EntityListener {
public:
    virtual ~EntityListener() = default;
    virtual void entityAddedCallback(EntityCallbackTarget*) {}
    virtual void entityRemovedCallback(EntityCallbackTarget*) {}
    virtual void entityShapeSetCallback(EntityCallbackTarget*) {}
    virtual void entitySetMotionTypeCallback(EntityCallbackTarget*) {}
    virtual void entityDeletedCallback(EntityCallbackTarget*) {}
};

// hkpContactListener
class ContactListener {
public:
    virtual ~ContactListener() = default;
    virtual void contactPointCallback(const ContactPointEvent&) {}
    virtual void collisionAddedCallback(const CollisionEvent&) {}
    virtual void collisionRemovedCallback(const CollisionEvent&) {}
    virtual void contactPointAddedCallback(ContactPointAddedEvent&) {}
    virtual void contactPointRemovedCallback(ContactPointRemovedEvent&) {}
    virtual void contactProcessCallback(ContactProcessEvent&) {}
};

// hkpConstraintListener
class ConstraintListener {
public:
    virtual ~ConstraintListener() = default;
    virtual void constraintAddedCallback(ConstraintInstanceImpl*) {}
    virtual void constraintRemovedCallback(ConstraintInstanceImpl*) {}
    virtual void constraintDeletedCallback(ConstraintInstanceImpl*) {}
    virtual void constraintViolatedCallback(ConstraintInstanceImpl*) {}
    virtual void constraintBreakingCallback(const ConstraintBrokenEvent&) {}
    virtual void constraintRepairedCallback(const ConstraintRepairedEvent&) {}
};

// hkpPhantomListener
class PhantomListener {
public:
    virtual ~PhantomListener() = default;
    virtual void phantomAddedCallback(sly::physics::Phantom*) {}
    virtual void phantomRemovedCallback(sly::physics::Phantom*) {}
    // By default a new shape is treated as the phantom leaving the world and coming
    // back (only while it is in a world).
    virtual void phantomShapeSetCallback(sly::physics::Phantom* phantom);
};

// hkpPhantomOverlapListener. The port's phantoms report the owning world object rather
// than its collidable.
class PhantomOverlapListener {
public:
    virtual ~PhantomOverlapListener();
    virtual void collidableAddedCallback(sly::physics::WorldObject*) {}
    virtual void collidableRemovedCallback(sly::physics::WorldObject*) {}
};

// hkpWorldDeletionListener
class WorldDeletionListener {
public:
    virtual ~WorldDeletionListener() = default;
    virtual void worldDeletedCallback(sly::physics::World*) {}
    // Every object is about to be taken out of the world.
    virtual void worldRemoveAllCallback(sly::physics::World*) {}
};

// hkpWorldPostSimulationListener
class WorldPostSimulationListener {
public:
    virtual ~WorldPostSimulationListener() = default;
    virtual void postSimulationCallback(sly::physics::World*) {}
    // An entity of a deactivated island was moved by the user.
    virtual void inactiveEntityMovedCallback(EntityCallbackTarget*) {}
};

} // namespace hk
