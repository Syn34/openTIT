// hkpReportContactMgr; see hkReportContactMgr.h.
#include "middleware/havok/hkReportContactMgr.h"

#include <algorithm>

#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkConstraintOwner.h"
#include "middleware/havok/hkEntityTargets.h"
#include "middleware/havok/hkWorldQueries.h"
#include "sly/physics/PhysicsWorld.h"

namespace hk {

namespace {

// The entity a root collidable belongs to (the console finds it at the collidable's
// owner offset): the port's body behind the collidable, through its callback target.
EntityCallbackTarget* entityOf(const Collidable& collidable)
{
    sly::physics::WorldObject* object = worldObjectOf(&collidable);
    return object ? callbackTargetOf(object->AsBody()) : nullptr;
}

bool hasContactListeners(const EntityCallbackTarget* entity)
{
    return entity && !entity->m_contactListeners.empty();
}

} // namespace

std::uint16_t ReportContactMgr::callbackDelay(const EntityCallbackTarget* a, const EntityCallbackTarget* b)
{
    const std::uint16_t delayA = a ? a->m_processContactCallbackDelay : 0;
    const std::uint16_t delayB = b ? b->m_processContactCallbackDelay : 0;
    return std::min(delayA, delayB);
}

// @func 0x0097DC18 hkpReportContactMgr::Factory::createContactMgr
ReportContactMgr* ReportContactMgr::create(WorldListenerLists* world, const Collidable& collA, const Collidable& collB)
{
    auto* mgr = new ReportContactMgr(world, entityOf(collA), entityOf(collB));
    mgr->m_skipNextNprocessCallbacks = callbackDelay(mgr->m_entityA, mgr->m_entityB);
    return mgr;
}

// @func 0x0097DAB0 hkpReportContactMgr::processContact
void ReportContactMgr::processContact(const Collidable& collA, const Collidable& collB, ProcessCollisionData& data)
{
    // Skip while the countdown runs; when it runs out, report and start it again.
    if (m_skipNextNprocessCallbacks-- != 0)
        return;
    EntityCallbackTarget* entityA = entityOf(collA);
    EntityCallbackTarget* entityB = entityOf(collB);
    m_skipNextNprocessCallbacks = callbackDelay(entityA, entityB);

    ContactProcessEvent event;
    event.m_collidableA = &collA;
    event.m_collidableB = &collB;
    event.m_collisionData = &data;
    event.m_internalContactMgr = this;
    // No contact constraint, so no point has properties (the array starts all null).
    WorldCallbackUtil::fireContactProcess(*m_world, event);
    if (hasContactListeners(entityA))
        EntityCallbackUtil::fireContactProcess(entityA, event);
    if (hasContactListeners(entityB))
        EntityCallbackUtil::fireContactProcess(entityB, event);
}

void fireToiContactPointCallbacks(WorldListenerLists& world, ToiEvent& toi, float& rotateNormal)
{
    ContactPointEvent event{};
    event.m_source = 2;   // hkpCollisionEvent::SOURCE_WORLD
    event.m_bodies[0] = bodyOf(toi.m_entities[0]);
    event.m_bodies[1] = bodyOf(toi.m_entities[1]);
    event.m_contactMgr = toi.m_contactMgr;
    event.m_type = ContactPointEvent::TypeToi;
    event.m_contactPoint = &toi.m_contactPoint;
    event.m_contactPointProperties = &toi.m_properties;
    event.m_separatingVelocity = &toi.m_separatingVelocity;
    event.m_rotateNormal = &rotateNormal;
    event.m_shapeKeyStorage = toi.m_properties.m_extendedUserDatas;
    WorldCallbackUtil::fireContactPointCallback(world, event);

    for (int side = 0; side < 2; ++side) {
        event.m_source = side;
        if (hasContactListeners(toi.m_entities[side]))
            EntityCallbackUtil::fireContactPointCallback(toi.m_entities[side], event);
    }
}

// @func 0x0097D658 hkpReportContactMgr::fireCallbacksForEarliestToi
void ReportContactMgr::fireCallbacksForEarliestToi(ToiEvent& toi, float& rotateNormal)
{
    fireToiContactPointCallbacks(*m_world, toi, rotateNormal);
}

void ReportContactMgr::fireRemoved(ContactPointRemovedEvent& event)
{
    event.m_entityA = m_entityA;
    event.m_entityB = m_entityB;
    event.m_internalContactMgr = this;
    WorldCallbackUtil::fireContactPointRemoved(*m_world, event);
    if (hasContactListeners(m_entityA))
        EntityCallbackUtil::fireContactPointRemoved(m_entityA, event);
    if (hasContactListeners(m_entityB))
        EntityCallbackUtil::fireContactPointRemoved(m_entityB, event);
}

// @func 0x0097DF68 hkpReportContactMgr::removeContactPoint
void ReportContactMgr::removeContactPoint(std::uint16_t id, ConstraintOwner& owner)
{
    ContactPointRemovedEvent event;
    event.m_contactPointId = id;
    event.m_constraintOwner = &owner;
    fireRemoved(event);
}

// @func 0x0097D9F0 hkpReportContactMgr::removeToi
void ReportContactMgr::removeToi(ConstraintOwner& owner, ContactPointProperties& properties)
{
    ContactPointRemovedEvent event;
    event.m_contactPointProperties = &properties;
    event.m_constraintOwner = &owner;
    fireRemoved(event);
}

void ReportContactMgr::fireAdded(ContactPointAddedEvent& event)
{
    WorldCallbackUtil::fireContactPointAdded(*m_world, event);
    if (hasContactListeners(m_entityA))
        EntityCallbackUtil::fireContactPointAdded(m_entityA, event);
    if (hasContactListeners(m_entityB))
        EntityCallbackUtil::fireContactPointAdded(m_entityB, event);
}

// @func 0x0097D760 hkpReportContactMgr::addContactPoint
std::uint16_t ReportContactMgr::addContactPoint(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                                ProcessCollisionOutput& output, const void* gskCache,
                                                ContactPoint& point)
{
    const auto velocityAtPoint = [&](const EntityCallbackTarget* entity) {
        const sly::physics::Body* body = bodyOf(entity);
        if (body == nullptr)
            return Vector4{};
        const auto com = body->CenterOfMass();
        const auto linear = body->LinearVelocity();
        const auto angular = body->AngularVelocity();
        const Vector4 arm = point.position - Vector4{com.x, com.y, com.z, 0.0f};
        return Vector4{linear.x, linear.y, linear.z, 0.0f} +
               Vector4{angular.x, angular.y, angular.z, 0.0f}.cross(arm);
    };

    ContactPointAddedEvent event;
    event.m_bodyA = &a;
    event.m_bodyB = &b;
    event.m_type = ContactPointAddedEvent::TypeManifold;
    event.m_contactPoint = &point;
    event.m_gskCache = gskCache;
    // NOTE: the velocity of B relative to A, as the console has it.
    event.m_projectedVelocity =
        point.separatingNormal.dot3(velocityAtPoint(m_entityB) - velocityAtPoint(m_entityA));
    event.m_internalContactMgr = this;
    event.m_collisionInput = &input;
    event.m_collisionOutput = &output;
    fireAdded(event);

    if (event.m_status == ContactPointAddedEvent::Reject) {
        removeContactPoint(0, *output.constraintOwner);
        return kInvalidId;
    }
    m_skipNextNprocessCallbacks = event.m_nextProcessCallbackDelay;
    return event.m_contactPointId;
}

// @func 0x0097DD90 hkpReportContactMgr::addToi
int ReportContactMgr::addToi(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                             ProcessCollisionOutput& output, float toi, ContactPoint& point, const void* gskCache,
                             float& projectedVelocity, ToiContactPointProperties& propertiesOut)
{
    // A fresh point without material.
    propertiesOut.m_friction = {};
    propertiesOut.m_restitution = 0;
    propertiesOut.m_maxImpulse = {};
    propertiesOut.m_flags = ContactPointProperties::kIsNew;

    ContactPointAddedEvent event;
    event.m_bodyA = &a;
    event.m_bodyB = &b;
    event.m_type = ContactPointAddedEvent::TypeToi;
    event.m_contactPoint = &point;
    event.m_gskCache = gskCache;
    event.m_contactPointProperties = &propertiesOut;
    event.m_projectedVelocity = projectedVelocity;
    event.m_internalContactMgr = this;
    event.m_collisionInput = &input;
    event.m_collisionOutput = &output;
    event.m_toiTime = toi;

    fireAdded(event);
    if (event.m_status == ContactPointAddedEvent::Reject) {
        removeToi(*output.constraintOwner, propertiesOut);
        return event.m_status;
    }
    projectedVelocity = event.m_projectedVelocity;
    return event.m_status;
}

} // namespace hk
