// hkpEntityCallbackUtil: delivers entity and contact events to the listeners registered
// on one entity. Listeners are called last-registered first; a listener may remove
// itself while being called (its slot becomes null), and the contact lists are
// compacted afterwards.
#pragma once
#include <cstdint>
#include <vector>

namespace sly::physics {
class Body;
} // namespace sly::physics

namespace hk {

class EntityCallbackTarget;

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

struct ContactPointEvent;
struct CollisionEvent;
struct ContactPointAddedEvent;
struct ContactPointRemovedEvent;
struct ContactProcessEvent;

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

// The listener lists an entity carries.
// hkpEntityActivationListener
class EntityActivationListener {
public:
    virtual ~EntityActivationListener() = default;
    virtual void entityActivatedCallback(EntityCallbackTarget*) {}
    virtual void entityDeactivatedCallback(EntityCallbackTarget*) {}
};

class EntityCallbackTarget {
public:
    struct ExtendedListeners {
        std::vector<EntityActivationListener*> activationListeners;   // +0x00
        std::vector<EntityListener*> entityListeners;        // +0x08
    };
    // Contact callbacks for this entity's pairs are skipped this many steps after each
    // one delivered (hkpEntity::m_processContactCallbackDelay).
    std::uint16_t m_processContactCallbackDelay = 0;          // +0xA6
    std::vector<ContactListener*> m_contactListeners;        // +0x200
    ExtendedListeners* m_extendedListeners = nullptr;        // +0x214 (only when used)
    // The port's body this entity stands for (see hkEntityTargets.h); not on the console.
    sly::physics::Body* m_body = nullptr;
};

namespace EntityCallbackUtil {
void fireEntityAdded(EntityCallbackTarget* entity);
// Also takes the entity's constraints out of its world, as each constraint does when it is
// told that one of its entities leaves.
void fireEntityRemoved(EntityCallbackTarget* entity);
void fireEntityDeleted(EntityCallbackTarget* entity);
void fireEntitySetMotionType(EntityCallbackTarget* entity);
void fireEntityShapeSet(EntityCallbackTarget* entity);

void fireContactPointCallback(EntityCallbackTarget* entity, const ContactPointEvent& event);
void fireCollisionAdded(EntityCallbackTarget* entity, const CollisionEvent& event);
void fireCollisionRemoved(EntityCallbackTarget* entity, const CollisionEvent& event);
void fireContactPointAdded(EntityCallbackTarget* entity, ContactPointAddedEvent& event);
void fireContactPointRemoved(EntityCallbackTarget* entity, ContactPointRemovedEvent& event);
void fireContactProcess(EntityCallbackTarget* entity, ContactProcessEvent& event);
} // namespace EntityCallbackUtil

// Calls `call` on every non-null listener, last first. NOTE: the console wraps each
// call in a monitor timer named after the callback ("TtentAddCb", "TtcpCb", ...).
template <class L, class F>
void fireReverse(const std::vector<L*>& listeners, F call)
{
    for (int i = int(listeners.size()) - 1; i >= 0; --i)
        if (listeners[i])
            call(listeners[i]);
}

// Drops the slots of listeners that removed themselves during a callback.
template <class L>
void removeNullListeners(std::vector<L*>& listeners)
{
    for (int i = int(listeners.size()) - 1; i >= 0; --i)
        if (!listeners[i])
            listeners.erase(listeners.begin() + i);
}

} // namespace hk
