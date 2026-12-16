// hkpReportContactMgr: a contact manager that creates no contact constraints; it only
// reports the contact events of its pair to the world's and both entities' contact
// listeners.
#pragma once
#include <cstdint>

#include "middleware/havok/hkEntityCallbackUtil.h"
#include "middleware/havok/hkWorldCallbackUtil.h"

namespace hk {

struct ConstraintOwner;
struct ContactPointProperties;

// hkpContactPointRemovedEvent
struct ContactPointRemovedEvent {
    static constexpr std::uint16_t kToiId = 0xFFFF;   // the event is about a time-of-impact point

    std::uint16_t m_contactPointId = kToiId;
    ContactPointProperties* m_contactPointProperties = nullptr;   // +0x04
    EntityCallbackTarget* m_entityA = nullptr;                    // +0x08
    EntityCallbackTarget* m_entityB = nullptr;                    // +0x0C
    EntityCallbackTarget* m_callbackFiredFrom = nullptr;          // +0x10
    const void* m_internalContactMgr = nullptr;                   // +0x14
    ConstraintOwner* m_constraintOwner = nullptr;                 // +0x18
};

class ReportContactMgr {
public:
    ReportContactMgr(WorldListenerLists* world, EntityCallbackTarget* entityA, EntityCallbackTarget* entityB)
        : m_world(world), m_entityA(entityA), m_entityB(entityB) {}

    void removeContactPoint(std::uint16_t id, ConstraintOwner& owner);
    void removeToi(ConstraintOwner& owner, ContactPointProperties& properties);

private:
    // World listeners first, then the entities that have contact listeners.
    void fireRemoved(ContactPointRemovedEvent& event);

    WorldListenerLists* m_world;          // +0x0C
    EntityCallbackTarget* m_entityA;      // +0x10
    EntityCallbackTarget* m_entityB;      // +0x14
};

} // namespace hk
