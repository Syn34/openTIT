// Teardown of the Havok objects that attach themselves to bodies and phantoms as
// listeners: hkpTriggerVolume, hkpCharacterProxy and hkpCharacterRigidBody.
//
// Each registers listener interfaces on the port's sly::physics bodies / phantoms and
// tags them with a world-object property; the destructors undo that and free what the
// object owns. Only the members the teardown needs are modelled.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkBroadPhaseBorder.h"
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkResponseModifier.h"
#include "ape/math/ApeMath.h"

namespace sly::physics {
class Body;
class Phantom;
class World;
} // namespace sly::physics

namespace hk {

// Listener interface bases (no state).
struct ContactListener { virtual ~ContactListener() = default; };
struct PhantomListener { virtual ~PhantomListener() = default; };

// World-object property keys the controllers use to mark their bodies.
// NOTE: names are from the Havok property ranges; only the values are certain.
enum : std::uint32_t {
    kPropertyCharacterRigidBody = 0x1130,   // also set on a trigger volume's body
    kPropertyCharacterProxy = 0x1300,
    kPropertyTriggerVolume = 0x1310,
};

// hkpCollisionEvent / hkpContactPointEvent: what a contact listener is told.
struct CollisionEvent {
    std::int32_t m_source;                 // index of the body the listener is attached to
    sly::physics::Body* m_bodies[2];
    DynamicsContactMgr* m_contactMgr;

    sly::physics::Body* otherBody() const { return m_bodies[1 - m_source]; }
};

struct ContactPointProperties {
    static constexpr std::uint8_t kContactIsDisabled = 0x8;
    std::uint8_t pad0[0xF];
    std::uint8_t m_flags;   // +0xF
};

struct ContactPointEvent : CollisionEvent {
    enum Type : std::int32_t { TypeToi = 0, TypeExpandManifold = 1, TypeManifold = 2 };
    Type m_type;                                   // +0x10
    void* m_contactPoint;                          // +0x14
    ContactPointProperties* m_contactPointProperties;   // +0x18
};

// hkpTriggerVolume: reports bodies entering and leaving a trigger body.
class TriggerVolume : public ReferencedObject,
                      public ContactListener,
                      public WorldPostSimulationListener,
                      public EntityListener {
public:
    ~TriggerVolume() override;

    static void destroy(TriggerVolume* volume);
    static void destroyAndFree(TriggerVolume* volume);
    static void destroyFromBase(ContactListener* base);
    static void destroyFromBase(WorldPostSimulationListener* base);
    static void destroyFromBase(EntityListener* base);
    static void destroyAndFreeFromBase(ContactListener* base);
    static void destroyAndFreeFromBase(WorldPostSimulationListener* base);
    static void destroyAndFreeFromBase(EntityListener* base);

    sly::physics::Body* triggerBody() const { return m_triggerBody; }

    // hkpContactListener callbacks of the trigger body. Contacts with the trigger are
    // never solved; each callback queues an event for the post-simulation step.
    void collisionAddedCallback(const CollisionEvent& event);
    static void collisionAddedCallbackFromBase(ContactListener* base, const CollisionEvent& event);
    void collisionRemovedCallback(const CollisionEvent& event);
    void contactPointCallback(const ContactPointEvent& event);
    static void collisionRemovedCallbackFromBase(ContactListener* base, const CollisionEvent& event);
    static void contactPointCallbackFromBase(ContactListener* base, const ContactPointEvent& event);

    // What the user callback is told about a body.
    enum EventType : int {
        EnteredEvent = 1,
        LeftEvent = 2,
        EnteredAndLeftEvent = 3,
        TriggerBodyLeftEvent = 6,   // the trigger itself left the world
    };
    virtual void triggerEventCallback(sly::physics::Body* body, EventType type) {}

    // hkpEntityListener callbacks of the trigger body. While the trigger is in a world it
    // listens to the world's post-simulation step and keeps the world's collision
    // callback util attached; leaving the world reports every overlapping body as left.
    void entityAddedCallback(sly::physics::Body* entity);
    void entityRemovedCallback(sly::physics::Body* entity);
    // The trigger body is being destroyed: detach as above, stop listening to the body
    // and drop the trigger body's reference to this volume.
    void entityDeletedCallback(sly::physics::Body* entity);
    static void entityAddedCallbackFromBase(EntityListener* base, sly::physics::Body* entity);
    static void entityRemovedCallbackFromBase(EntityListener* base, sly::physics::Body* entity);
    static void entityDeletedCallbackFromBase(EntityListener* base, sly::physics::Body* entity);

    // hkpWorldPostSimulationListener: runs the step's queued events through the
    // per-body state machine, fires the enter / leave callbacks and rebuilds the
    // overlapping-body list (kept sorted by body uid).
    void postSimulationCallback(sly::physics::World* world);
    static void postSimulationCallbackFromBase(WorldPostSimulationListener* base, sly::physics::World* world);

private:
    void detachFromWorld(sly::physics::World* world);

    enum Operation : std::int32_t { AddedOp = 0, RemovedOp = 1, ContactOp = 2, ToiOp = 3 };

    // Queues `operation` for `body` (which the queue keeps a reference to). Events sort
    // by body, then by arrival.
    void queueEvent(sly::physics::Body* body, Operation operation);

    // A queued enter/leave event; holds a reference to its body.
    struct EventInfo {
        std::uint64_t sortValue;
        sly::physics::Body* body;
        std::int32_t operation;
    };
    // Queue order: by body uid, then by arrival.
    static bool eventLess(const EventInfo& a, const EventInfo& b);
    static void sortEvents(EventInfo* events, int count);

    Array<sly::physics::Body*> m_overlappingBodies;   // counted references
    Array<EventInfo> m_eventQueue;
    sly::physics::Body* m_triggerBody = nullptr;
    std::uint32_t m_sequenceNumber = 0;
};

// hkpCharacterProxy: a shape phantom that sweeps a character through the world.
class CharacterProxy : public ReferencedObject, public EntityListener, public PhantomListener {
public:
    ~CharacterProxy() override;

    static void destroy(CharacterProxy* proxy);
    static void destroyAndFree(CharacterProxy* proxy);
    static void destroyFromBase(EntityListener* base);
    static void destroyFromBase(PhantomListener* base);
    static void destroyAndFreeFromBase(EntityListener* base);
    static void destroyAndFreeFromBase(PhantomListener* base);

    // hkpPhantomListener::phantomRemovedCallback / hkpEntityListener::entityRemovedCallback:
    // something the proxy was touching left the world. The proxy stops listening to it
    // and forgets it, along with its manifold points (and, for a trigger body, the
    // trigger volume it belongs to).
    void onPhantomRemoved(sly::physics::Phantom* phantom);
    void onEntityRemoved(sly::physics::Body* body);

private:
    // hkpRootCdPoint: one contact of the manifold.
    struct RootCdPoint {
        float position[4];
        float separatingNormal[4];
        const void* rootCollidableA;
        std::uint32_t shapeKeyA;
        const void* rootCollidableB;
        std::uint32_t shapeKeyB;
    };

    Array<RootCdPoint> m_manifold;
    Array<sly::physics::Body*> m_bodies;                 // bodies we listen to
    Array<sly::physics::Phantom*> m_phantoms;            // phantoms we listen to
    Array<TriggerVolume*> m_overlappingTriggerVolumes;
    sly::physics::Phantom* m_shapePhantom = nullptr;     // counted reference
    Array<void*> m_listeners;                            // hkpCharacterProxyListener*
};

class CharacterRigidBody;

// hkpCharacterRigidBodyListener: told after every simulation step.
class CharacterRigidBodyListener : public ReferencedObject {
public:
    virtual void characterCallback(void* world, CharacterRigidBody* character) = 0;
};

// hkpSurfaceInfo: the ground a character stands on.
struct SurfaceInfo {
    enum SupportedState { Unsupported = 0, Sliding = 1, Supported = 2 };
    SupportedState supportedState = Unsupported;
    ape::Vec3 surfaceNormal{0.0f, 1.0f, 0.0f, 0.0f};
    ape::Vec3 surfaceVelocity{};
    float surfaceDistanceExcess = 0.0f;
    bool surfaceIsDynamic = false;
};

// hkpCharacterRigidBody: a character driven as a rigid body.
class CharacterRigidBody : public ReferencedObject, public EntityListener, public WorldPostSimulationListener {
public:
    ~CharacterRigidBody() override;

    static void destroy(CharacterRigidBody* character);
    static void destroyAndFree(CharacterRigidBody* character);
    static void destroyFromBase(EntityListener* base);
    static void destroyFromBase(WorldPostSimulationListener* base);
    static void destroyAndFreeFromBase(EntityListener* base);
    static void destroyAndFreeFromBase(WorldPostSimulationListener* base);

    // @func 0x009D19C8 hkpCharacterRigidBody::getRigidBody
    sly::physics::Body* getRigidBody() const { return m_character; }
    const ape::Vec3& getPosition() const;
    const ape::Vec3& getLinearVelocity() const;
    const ape::Vec3& getAngularVelocity() const;

    // hkpEntityListener callbacks for the character's body: while the body is in a
    // world (and a user listener wants the step) the character listens to that world's
    // post-simulation step, and the world holds a reference to the character.
    void entityAddedCallback(sly::physics::Body* entity);
    void entityRemovedCallback(sly::physics::Body* entity);
    static void entityAddedCallbackFromBase(EntityListener* base, sly::physics::Body* entity);
    static void entityRemovedCallbackFromBase(EntityListener* base, sly::physics::Body* entity);

    // hkpCharacterRigidBody::SupportInfo: one contact that may hold the character up.
    struct SupportInfo {
        ape::Vec3 point{};
        ape::Vec3 normal{};
        sly::physics::Body* body = nullptr;
    };
    // Whether (and how) the character is held up this step: the supporting contacts are
    // gathered, and unless there are none the ground is worked out from them (ignoring
    // the velocities of dynamic supports).
    void checkSupport(float stepDeltaTime, SurfaceInfo& ground);
    // The supporting contacts and the resulting state (slot 5 of the console vtable).
    // NOTE: the port's character support query lives in sly::physics::CharacterBody;
    // this layer reports no support unless a subclass provides one.
    virtual SurfaceInfo::SupportedState getSupportInfo(float stepDeltaTime, Array<SupportInfo>& supportInfo)
    {
        (void)stepDeltaTime;
        (void)supportInfo;
        return SurfaceInfo::Unsupported;
    }
    // The ground surface from the supporting contacts (slot 6).
    virtual void getGround(const Array<SupportInfo>& supportInfo, bool useDynamicBodyVelocities,
                           SurfaceInfo& ground) const
    {
        (void)supportInfo;
        (void)useDynamicBodyVelocities;
        (void)ground;
    }

    // Installs the user listener (taking a reference) and, when the character's body is
    // already in a world, starts listening to that world's post-simulation step.
    // NOTE: like the console, a listener set before is neither released nor replaced
    // in the world's list.
    void setListener(CharacterRigidBodyListener* listener);

    // hkpWorldPostSimulationListener::postSimulationCallback: hands the step to the
    // user listener.
    void postSimulationCallback(void* world);
    static void postSimulationCallbackFromBase(WorldPostSimulationListener* base, void* world);

private:
    struct SupportContact {
        std::uint8_t data[0x30];
    };

    sly::physics::Body* m_character = nullptr;            // counted reference
    CharacterRigidBodyListener* m_listener = nullptr;     // counted
    Array<SupportContact> m_verticalContactPoints;
};

} // namespace hk
