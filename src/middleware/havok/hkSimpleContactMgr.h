// hkpSimpleConstraintContactMgr: the default contact manager. The contact points of its pair
// live in the atom of a contact constraint it owns; the constraint is in the world while there
// are any.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkContactAtomUtil.h"
#include "middleware/havok/hkContactEvents.h"
#include "middleware/havok/hkResponseModifier.h"

namespace hk {

class ContactListener;
class EntityCallbackTarget;
class Motion;
struct Collidable;
struct ContactPointAddedEvent;
struct ContactPointRemovedEvent;
struct SolverAccumulator;
struct ToiEvent;
struct WorldListenerLists;
namespace modifiers {
struct ContactPoint;
struct BodyInput;
struct BodyVelocity;
} // namespace modifiers

class SimpleConstraintContactMgr : public ContactMgr, public DynamicsContactMgr {
public:
    // A manager without points for the bodies of the two root collidables. `listeners` are
    // those of the pair's world (may be null).
    SimpleConstraintContactMgr(WorldListenerLists* listeners, const Collidable& collA, const Collidable& collB);
    // A contact constraint still holding points is taken out of its world first.
    ~SimpleConstraintContactMgr() override;

    // hkpSimpleConstraintContactMgr::Factory::createContactMgr: the constraint also gets the
    // priority of the pair's collision quality.
    static SimpleConstraintContactMgr* create(WorldListenerLists* listeners, const CollisionDispatcher& dispatcher,
                                              const Collidable& collA, const Collidable& collB);

    static constexpr ContactPointId kInvalidId = 0xFFFF;

    // A new contact point with its material and offered to the contact listeners. The first
    // point puts the constraint into the owner's island. Returns kInvalidId when there is no
    // room or a listener rejected the point.
    ContactPointId addContactPoint(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input,
                                   ProcessCollisionOutput& output, const void* gskCache,
                                   ContactPoint& point) override;
    // Reserves room for `numPoints` more points; fails when the atom would get within two
    // points of its capacity.
    Result reserveContactPoints(int numPoints) override;
    // Tells the listeners and drops the point; the last one takes the constraint out of the
    // owner's island.
    void removeContactPoint(ContactPointId id, ConstraintOwner& owner) override;
    // Copies the points the agents made for the pair this step into the contact constraint,
    // telling the contact listeners about all of them first (unless the entities' callback
    // delay says to skip it).
    void processContact(const void* collidableA, const void* collidableB, const ProcessCollisionInput& input,
                        void* collisionOutput) override;
    // Offers a time of impact with its material to the listeners: 0 when they keep it
    // (projectedVelocity takes their value), 1 when one rejected it.
    Result addToi(const CdBody& a, const CdBody& b, const ProcessCollisionInput& input, ProcessCollisionOutput& output,
                  float toi, ContactPoint& point, const void* gskCache, float& projectedVelocity,
                  ToiContactPointProperties& propertiesOut) override;
    // A time-of-impact point (id "TOI") is gone; tells the listeners.
    void removeToi(ConstraintOwner& owner, ContactPointProperties& properties) override;
    void cleanup() override;

    ContactPoint* getContactPoint(ContactPointId id);
    // The point's properties (null for an unused id).
    ContactPointProperties* getContactPointProperties(ContactPointId id);
    // Appends the id of every contact point in use.
    void getAllContactPointIds(std::vector<ContactPointId>& idsOut) const;

    // Tells the world's and the entities' contact listeners about a time of impact.
    // Whether it is then handled: not when a listener disabled the point or the contact
    // constraint is being ignored (its first modifier is an ignore-constraint atom).
    bool fireCallbacksForEarliestToi(ToiEvent& toi, float& rotateNormal);

    // The response to a time of impact that the listeners let pass: both bodies get the
    // velocities a collision gives them (friction adds `frictionToNormal` of the sliding speed
    // to it). Bodies whose way through the step no longer fits, because the other one would
    // still hit where they were going, are added to `bodiesToRecollide`. Nothing happens when
    // neither can move.
    void respondToToi(ToiEvent& toi, float frictionToNormal, Motion& motionA, Motion& motionB,
                      std::vector<EntityCallbackTarget*>& bodiesToRecollide);

    // The solver setup's view of the pair.
    struct SolverStep {
        float subStepDeltaTime = 0.0f;
        float contactRestingVelocity = 0.0f;
        Motion* motions[2] = {};
        SolverAccumulator* accumulators[2] = {};
    };
    // Runs while the solver builds the contact constraint, when callbacks were asked for: the
    // listeners get a callback for every new point (for every point, when processContact asked
    // for the full manifold). New points then either bounce right away (fast and elastic) or
    // are given start values that let the solver do it.
    void fireSolverCallbacks(const SolverStep& step, ContactPointEvent::Type type);

    // The callbacks one listener gets for the pair's points after the step: for the new ones, or
    // for all when the full manifold was asked for. None while both bodies sleep.
    void fireEndOfStepCallbacks(ContactListener& listener, int source);

    // Run the callbacks of the contact constraint's modifiers around a response to one of its
    // contacts (see hkSimpleConstraintUtil.h).
    void collisionResponseBegin(const modifiers::ContactPoint& contact, modifiers::BodyInput& inA,
                                modifiers::BodyVelocity& velA, modifiers::BodyInput& inB,
                                modifiers::BodyVelocity& velB) const;
    void collisionResponseEnd(const modifiers::ContactPoint& contact, float impulse, modifiers::BodyInput& inA,
                              modifiers::BodyVelocity& velA, modifiers::BodyInput& inB,
                              modifiers::BodyVelocity& velB) const;

    // What response modifiers change (hkResponseModifier.h). NOTE: on the console it is the
    // contact constraint itself; the port keeps those changes apart.
    // @func 0x009797B0 hkpSimpleConstraintContactMgr::getConstraintInstance
    // @func 0x009797BC hkpSimpleConstraintContactMgr::getConstraintInstance_const
    ConstraintInstance* getConstraintInstance() override { return &m_responseModifiers; }

    ConstraintInstanceImpl& contactConstraint() { return m_contactConstraint; }
    SimpleContactConstraintData& contactConstraintData() { return m_contactConstraintData; }

private:
    // Solver callback requests (ConstraintInternal::callbackRequest). NOTE: names guesses.
    static constexpr std::uint8_t kRequestNewContactPoint = 1;
    static constexpr std::uint8_t kRequestContactProcess = 8;

    // The contact constraint must not do anything.
    bool isIgnored() const;
    void setMaterial(ContactPointProperties& properties) const;
    // Copies the shape keys of the touching parts behind the properties: up to numA words for
    // the constraint's first entity, then up to numB for the second.
    void storeShapeKeys(const CdBody& a, const CdBody& b, std::uint32_t* out, int numA, int numB) const;
    // The world's listeners, then those of the entities that have any.
    void fireAdded(ContactPointAddedEvent& event);
    void fireRemoved(ContactPointRemovedEvent& event);
    void fireContactPoint(ContactPointEvent& event);
    // The response to a new contact point; see fireSolverCallbacks.
    void respondToNewPoint(const SolverStep& step, ContactPoint& point, ContactPointProperties& properties,
                           float separatingVelocity);
    std::uint16_t callbackDelay() const;

    WorldListenerLists* m_worldListeners = nullptr;    // (the console reaches them through +0x0C)
    std::uint16_t m_reservedContactPoints = 0;         // +0x10
    std::uint16_t m_skipNextNprocessCallbacks = 0;     // +0x12
    EntityCallbackTarget* m_entities[2] = {};          // the constraint's entities, as listeners know them
    SimpleContactConstraintData m_contactConstraintData;   // +0x14
    ConstraintInstanceImpl m_contactConstraint;        // +0x44
    ConstraintInstance m_responseModifiers;
};

} // namespace hk
