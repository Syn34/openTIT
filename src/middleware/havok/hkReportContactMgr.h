// hkpReportContactMgr: a contact manager that creates no contact constraints; it only
// reports the contact events of its pair to the world's and both entities' contact
// listeners.
#pragma once
#include <cstdint>

#include "middleware/havok/hkCollectors.h"
#include "middleware/havok/hkContactEvents.h"
#include "middleware/havok/hkEntityCallbackUtil.h"
#include "middleware/havok/hkWorldCallbackUtil.h"

namespace hk {

struct Collidable;
struct ConstraintOwner;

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

struct CdBody;
struct ProcessCollisionInput;
struct ProcessCollisionOutput;

// hkpContactPointAddedEvent: a new contact point (here a time of impact) offered to the
// listeners, which may change its projected velocity or reject it.
struct ContactPointAddedEvent {
    enum Type : std::int32_t { TypeToi = 0, TypeManifold = 1 };
    enum Status : std::int32_t { Accept = 0, Reject = 1 };

    const CdBody* m_bodyA = nullptr;                              // +0x00
    const CdBody* m_bodyB = nullptr;                              // +0x04
    Type m_type = TypeToi;                                        // +0x08
    ContactPoint* m_contactPoint = nullptr;                       // +0x10
    const void* m_gskCache = nullptr;                             // +0x14
    ContactPointProperties* m_contactPointProperties = nullptr;   // +0x18
    float m_projectedVelocity = 0.0f;                             // +0x1C
    Status m_status = Accept;                                     // +0x20
    const void* m_internalContactMgr = nullptr;                   // +0x24
    const ProcessCollisionInput* m_collisionInput = nullptr;      // +0x28
    ProcessCollisionOutput* m_collisionOutput = nullptr;          // +0x2C
    float m_toiTime = 0.0f;                                       // +0x30 TOI events only
    // Manifold events only: the point's id, and how many process callbacks to leave out after
    // this step (a listener may change it).
    std::uint16_t m_contactPointId = 0;                           // +0x30
    std::uint16_t m_nextProcessCallbackDelay = 0;                 // +0x32
};

// hkpToiEvent: the earliest time of impact of a step, as the contact manager is told.
struct ToiEvent {
    float m_time = 0.0f;                                  // +0x00
    float m_separatingVelocity = 0.0f;                    // +0x04 listeners may change it
    EntityCallbackTarget* m_entities[2] = {};             // +0x0C
    DynamicsContactMgr* m_contactMgr = nullptr;           // +0x14
    ContactPoint m_contactPoint;                          // +0x20
    ContactPointProperties m_properties{};                // +0x40
    void* m_extendedUserDatas = nullptr;                  // +0x54 (its address is passed on)
};

// hkpProcessCollisionData as the report manager reads it: how many contact points the
// step produced for the pair (the console counts them in the inline point array).
struct ProcessCollisionData {
    static constexpr int kMaxContactPoints = 64;
    int m_numContactPoints = 0;
};

// hkpContactProcessEvent: the pair's points after a step, before any constraint uses
// them. The report manager has no contact constraint, so every properties slot is null.
struct ContactProcessEvent {
    const Collidable* m_collidableA = nullptr;                     // +0x00
    const Collidable* m_collidableB = nullptr;                     // +0x04
    ProcessCollisionData* m_collisionData = nullptr;               // +0x0C
    ContactPointProperties* m_contactPointProperties[ProcessCollisionData::kMaxContactPoints] = {};   // +0x10
    const void* m_internalContactMgr = nullptr;                    // +0x110
};

// The contact-point callbacks of a time of impact: the world's contact listeners, then
// those of each entity that has any (the event names the side each one is on).
void fireToiContactPointCallbacks(WorldListenerLists& world, ToiEvent& toi, float& rotateNormal);

class ReportContactMgr {
public:
    ReportContactMgr(WorldListenerLists* world, EntityCallbackTarget* entityA, EntityCallbackTarget* entityB)
        : m_world(world), m_entityA(entityA), m_entityB(entityB) {}

    // hkpReportContactMgr::Factory::createContactMgr: a manager for the entities of the
    // two collidables. NOTE: the console factory reaches the listener lists through its
    // hkpWorld; the port's factory has no such lists, so they are passed in.
    static ReportContactMgr* create(WorldListenerLists* world, const Collidable& collA, const Collidable& collB);

    static constexpr std::uint16_t kInvalidId = 0xFFFF;
    // Offers a new contact point to the world's and the entities' listeners. Returns its id
    // (always 0, nothing is kept) or kInvalidId when one of them rejected it.
    std::uint16_t addContactPoint(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                  ProcessCollisionOutput& output, const void* gskCache, ContactPoint& point);
    void removeContactPoint(std::uint16_t id, ConstraintOwner& owner);
    void removeToi(ConstraintOwner& owner, ContactPointProperties& properties);
    // Offers a time of impact to the world's and the entities' listeners: 0 when they keep
    // it (projectedVelocity takes their value), 1 when one rejected it (it is removed again).
    int addToi(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input, ProcessCollisionOutput& output,
               float toi, ContactPoint& point, const void* gskCache, float& projectedVelocity,
               ContactPointProperties& propertiesOut);
    // Reports the pair's points of this step, unless the entities' callback delay says
    // to skip it.
    void processContact(const Collidable& collA, const Collidable& collB, ProcessCollisionData& data);
    // Reports a time of impact to the world's and the entities' listeners.
    void fireCallbacksForEarliestToi(ToiEvent& event, float& rotateNormal);

private:
    // World listeners first, then the entities that have contact listeners.
    void fireAdded(ContactPointAddedEvent& event);
    void fireRemoved(ContactPointRemovedEvent& event);
    // The smaller of the two entities' callback delays.
    static std::uint16_t callbackDelay(const EntityCallbackTarget* a, const EntityCallbackTarget* b);

    WorldListenerLists* m_world;          // +0x0C
    EntityCallbackTarget* m_entityA;      // +0x10
    EntityCallbackTarget* m_entityB;      // +0x14
    std::uint16_t m_skipNextNprocessCallbacks = 0;   // +0x18
};

} // namespace hk
