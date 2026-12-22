// hkpSimpleConstraintContactMgr: the default contact manager. Its contact points live
// in a contact constraint atom; a small id manager maps contact point ids to slots in
// that atom.
#pragma once
#include <cstdint>
#include <vector>

namespace hk {

struct ModifierLink;
struct ToiEvent;
struct WorldLink;
class ConstraintInstanceImpl;
struct WorldListenerLists;
class EntityCallbackTarget;
class ConstraintOwner;
struct ContactPointProperties;
struct Collidable;
struct ProcessCollisionOutput;
namespace modifiers {
struct ContactPoint;
struct BodyInput;
struct BodyVelocity;
} // namespace modifiers

class SimpleConstraintContactMgr {
public:
    using ContactPointId = std::uint16_t;
    using Result = int;   // 0 = success, 1 = failure

    // Reserves room for `numPoints` more points; fails when the atom would get within
    // two points of its capacity.
    Result reserveContactPoints(int numPoints);

    // hkContactPoint: position and separating normal, 32 bytes.
    struct ContactPoint {
        std::uint8_t data[0x20];
    };
    ContactPoint* getContactPoint(ContactPointId id);
    // The point's hkpContactPointProperties (null for an unused id). They follow the
    // reserved contact points, one record of the atom's property stride per slot.
    void* getContactPointProperties(ContactPointId id);
    // Appends the id of every contact point in use.
    void getAllContactPointIds(std::vector<ContactPointId>& idsOut) const;

    // Tells the world's and the entities' contact listeners about a time of impact.
    // Whether it is then handled: not when a listener disabled the point or the contact
    // constraint is being ignored (its first modifier is an ignore-constraint atom).
    bool fireCallbacksForEarliestToi(ToiEvent& toi, float& rotateNormal);

    // hkpContactMgr::processContact: copies the points the agents made for the pair this step
    // into the contact constraint, telling the contact listeners about all of them first
    // (unless the entities' callback delay says to skip it).
    void processContact(const Collidable& collA, const Collidable& collB, ProcessCollisionOutput& output);

    // hkpContactMgr::removeToi: a time-of-impact point (id "TOI") is gone; tells the world's
    // and both entities' contact listeners.
    void removeToi(ConstraintOwner& owner, ContactPointProperties& properties);

    // Run the callbacks of the contact constraint's modifiers around a response to one of its
    // contacts (see hkSimpleConstraintUtil.h).
    void collisionResponseBegin(const modifiers::ContactPoint& contact, modifiers::BodyInput& inA,
                                modifiers::BodyVelocity& velA, modifiers::BodyInput& inB,
                                modifiers::BodyVelocity& velB) const;
    void collisionResponseEnd(const modifiers::ContactPoint& contact, float impulse, modifiers::BodyInput& inA,
                              modifiers::BodyVelocity& velA, modifiers::BodyInput& inB,
                              modifiers::BodyVelocity& velB) const;

    // ~hkpSimpleConstraintContactMgr: a contact constraint still holding points is taken
    // out of `world` first; then the embedded `contactConstraint` is destroyed (its
    // borrowed data and entities forgotten), the contact atom freed and the id table
    // released. The deleting form also returns the manager's own bytes.
    void destroy(WorldLink* world, ConstraintInstanceImpl& contactConstraint);
    static void destroyAndFree(SimpleConstraintContactMgr* mgr, WorldLink* world,
                               ConstraintInstanceImpl& contactConstraint);

    // The listener lists of the pair's world (the console reaches them through entity A).
    WorldListenerLists* m_worldListeners = nullptr;

private:
    // hkpSimpleContactConstraintAtom header and its point properties.
    struct ContactAtom {
        std::uint8_t pad00[2];
        std::uint16_t sizeOfAllAtoms;            // +0x02
        std::uint16_t numContactPoints;          // +0x04
        std::uint16_t numReservedContactPoints;  // +0x06
        std::uint8_t numUserDatasForBodyA;       // +0x08
        std::uint8_t numUserDatasForBodyB;       // +0x09
        std::uint8_t contactPointPropertiesStriding;   // +0x0A
        std::uint8_t pad0B;
        std::uint16_t maxNumContactPoints;       // +0x0C
        std::uint8_t pad0E[0x30 - 0x0E];
        ContactPoint points[1];                  // +0x30, then the properties
    };

    std::uint8_t pad00[4];
    std::uint16_t m_memSizeAndFlags = 0;        // +0x04
    std::uint8_t pad06[0x10 - 0x06];
    std::uint8_t m_reservedContactPoints = 0;   // +0x10
    std::uint8_t pad11 = 0;
    std::uint16_t m_skipNextNprocessCallbacks = 0;   // +0x12
    std::uint8_t pad14[0x20 - 0x14];
    static constexpr std::uint8_t kFreeSlot = 0xFF;
    const std::uint8_t* m_idToSlot = nullptr;   // +0x20 hkpDynamicsCpIdMgr: point id -> atom slot
    int m_numIds = 0;                           // +0x24 size of the id table
    std::uint32_t m_idCapacityAndFlags = 0;     // +0x28 (top bit: storage not owned)
    std::uint8_t pad2C[0x38 - 0x2C];
    ConstraintInstanceImpl* m_constraint = nullptr;   // +0x38 the contact constraint
    ContactAtom* m_atom = nullptr;              // +0x3C
    std::uint8_t pad40[0x54 - 0x40];
    const ModifierLink* m_constraintModifiers = nullptr;   // +0x54 the contact constraint's modifier chain
    EntityCallbackTarget* m_entityA = nullptr;  // +0x58 the contact constraint's entities
    EntityCallbackTarget* m_entityB = nullptr;  // +0x5C
};

} // namespace hk
