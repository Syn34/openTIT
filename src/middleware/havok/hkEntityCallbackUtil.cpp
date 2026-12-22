// hkpEntityCallbackUtil; see hkEntityCallbackUtil.h.
#include "middleware/havok/hkEntityCallbackUtil.h"

#include "sly/physics/PhysicsWorld.h"

namespace hk::EntityCallbackUtil {

namespace {
template <class F>
void fireEntityEvent(EntityCallbackTarget* entity, F call)
{
    if (!entity->m_extendedListeners)
        return;
    fireReverse(entity->m_extendedListeners->entityListeners, call);
}

template <class F>
void fireContactEvent(EntityCallbackTarget* entity, F call)
{
    fireReverse(entity->m_contactListeners, call);
    removeNullListeners(entity->m_contactListeners);
}
} // namespace

// @func 0x00921420 hkpEntityCallbackUtil::fireEntityAdded
void fireEntityAdded(EntityCallbackTarget* entity)
{
    fireEntityEvent(entity, [&](EntityListener* l) { l->entityAddedCallback(entity); });
}

// NOTE: the console goes on with the entity's actions; the port's bodies do not know their
// actions (the action's owner removes it).
// @func 0x00921B48 hkpEntityCallbackUtil::fireEntityRemoved
void fireEntityRemoved(EntityCallbackTarget* entity)
{
    fireEntityEvent(entity, [&](EntityListener* l) { l->entityRemovedCallback(entity); });
    sly::physics::Body* const body = entity->m_body;
    if (!body || !body->GetWorld())
        return;
    while (body->NumConstraints() > 0)
        body->GetWorld()->RemoveConstraint(body->GetConstraint(body->NumConstraints() - 1));
}

// @func 0x00921758 hkpEntityCallbackUtil::fireEntityDeleted
void fireEntityDeleted(EntityCallbackTarget* entity)
{
    fireEntityEvent(entity, [&](EntityListener* l) { l->entityDeletedCallback(entity); });
}

// @func 0x009218A8 hkpEntityCallbackUtil::fireEntitySetMotionType
void fireEntitySetMotionType(EntityCallbackTarget* entity)
{
    fireEntityEvent(entity, [&](EntityListener* l) { l->entitySetMotionTypeCallback(entity); });
}

// @func 0x009219F8 hkpEntityCallbackUtil::fireEntityShapeSet
void fireEntityShapeSet(EntityCallbackTarget* entity)
{
    fireEntityEvent(entity, [&](EntityListener* l) { l->entityShapeSetCallback(entity); });
}

// @func 0x00921570 hkpEntityCallbackUtil::fireContactPointCallback
void fireContactPointCallback(EntityCallbackTarget* entity, const ContactPointEvent& event)
{
    fireContactEvent(entity, [&](ContactListener* l) { l->contactPointCallback(event); });
}

// @func 0x009226A0 hkpEntityCallbackUtil::fireCollisionAdded
void fireCollisionAdded(EntityCallbackTarget* entity, const CollisionEvent& event)
{
    fireContactEvent(entity, [&](ContactListener* l) { l->collisionAddedCallback(event); });
}

// @func 0x009224B8 hkpEntityCallbackUtil::fireCollisionRemoved
void fireCollisionRemoved(EntityCallbackTarget* entity, const CollisionEvent& event)
{
    fireContactEvent(entity, [&](ContactListener* l) { l->collisionRemovedCallback(event); });
}

// @func 0x009222C8 hkpEntityCallbackUtil::fireContactPointAdded
void fireContactPointAdded(EntityCallbackTarget* entity, ContactPointAddedEvent& event)
{
    fireContactEvent(entity, [&](ContactListener* l) { l->contactPointAddedCallback(event); });
}

// @func 0x009220D8 hkpEntityCallbackUtil::fireContactPointRemoved
void fireContactPointRemoved(EntityCallbackTarget* entity, ContactPointRemovedEvent& event)
{
    fireContactEvent(entity, [&](ContactListener* l) { l->contactPointRemovedCallback(event); });
}

// @func 0x00921EE8 hkpEntityCallbackUtil::fireContactProcess
void fireContactProcess(EntityCallbackTarget* entity, ContactProcessEvent& event)
{
    fireContactEvent(entity, [&](ContactListener* l) { l->contactProcessCallback(event); });
}

} // namespace hk::EntityCallbackUtil
