// hkpCollisionCallbackUtil; see hkCollisionCallbackUtil.h.
#include "middleware/havok/hkCollisionCallbackUtil.h"

#include "middleware/havok/hkContactAtomUtil.h"
#include "middleware/havok/hkContactEvents.h"
#include "middleware/havok/hkEntityCallbackUtil.h"
#include "middleware/havok/hkEntityTargets.h"
#include "middleware/havok/hkWorldCallbackUtil.h"

namespace hk {

namespace {

// Builds the event for a contact constraint (null for any other constraint).
bool makeCollisionEvent(const ConstraintInstanceImpl& constraint, CollisionEvent& event)
{
    // Only contact constraints (hkpConstraintData::CONSTRAINT_TYPE_CONTACT) report.
    const auto* data = dynamic_cast<const SimpleContactConstraintData*>(constraint.getData());
    if (data == nullptr)
        return false;
    event.m_source = 2;   // CALLBACK_SOURCE_WORLD
    event.m_bodies[0] = constraint.entityA() ? constraint.entityA()->body : nullptr;
    event.m_bodies[1] = constraint.entityB() ? constraint.entityB()->body : nullptr;
    event.m_contactMgr = data->m_contactMgr;
    return true;
}

template <typename FireWorld, typename FireEntity>
void report(const ConstraintInstanceImpl& constraint, FireWorld fireWorld, FireEntity fireEntity)
{
    CollisionEvent event;
    if (!makeCollisionEvent(constraint, event))
        return;
    const ConstrainedEntity* entityA = constraint.entityA();
    if (entityA && entityA->world && entityA->world->listeners)
        fireWorld(*entityA->world->listeners, event);
    event.m_source = 0;
    fireEntity(callbackTargetOf(event.m_bodies[0]), event);
    event.m_source = 1;
    fireEntity(callbackTargetOf(event.m_bodies[1]), event);
}

} // namespace

// @func 0x0097B548 hkpCollisionCallbackUtil::constraintAddedCallback
// @func 0x0097B540 hkpCollisionCallbackUtil::constraintAddedCallback (listener-base thunk)
void CollisionEventReporter::constraintAddedCallback(ConstraintInstanceImpl* constraint)
{
    report(
        *constraint, [](WorldListenerLists& w, const CollisionEvent& e) { WorldCallbackUtil::fireCollisionAdded(w, e); },
        [](EntityCallbackTarget* t, const CollisionEvent& e) {
            if (t)
                EntityCallbackUtil::fireCollisionAdded(t, e);
        });
}

// @func 0x0097B6A0 hkpCollisionCallbackUtil::constraintRemovedCallback
// @func 0x0097B698 hkpCollisionCallbackUtil::constraintRemovedCallback (listener-base thunk)
void CollisionEventReporter::constraintRemovedCallback(ConstraintInstanceImpl* constraint)
{
    report(
        *constraint,
        [](WorldListenerLists& w, const CollisionEvent& e) { WorldCallbackUtil::fireCollisionRemoved(w, e); },
        [](EntityCallbackTarget* t, const CollisionEvent& e) {
            if (t)
                EntityCallbackUtil::fireCollisionRemoved(t, e);
        });
}

} // namespace hk
