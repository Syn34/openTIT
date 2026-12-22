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
#include "middleware/havok/hkCharacterSupport.h"
#include "middleware/havok/hkContactEvents.h"
#include "middleware/havok/hkListeners.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkResponseModifier.h"
#include "ape/math/ApeMath.h"

namespace sly::physics {
class Body;
class Phantom;
class World;
struct SolverContact;
class WorldObject;
struct Shape;
} // namespace sly::physics

namespace hk {

// World-object property keys the controllers use to mark their bodies.
// NOTE: names are from the Havok property ranges; only the values are certain.
enum : std::uint32_t {
    kPropertyCharacterRigidBody = 0x1130,   // also set on a trigger volume's body
    kPropertyCharacterProxy = 0x1300,
    kPropertyTriggerVolume = 0x1310,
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
    void collisionAddedCallback(const CollisionEvent& event) override;
    static void collisionAddedCallbackFromBase(ContactListener* base, const CollisionEvent& event);
    void collisionRemovedCallback(const CollisionEvent& event) override;
    void contactPointCallback(const ContactPointEvent& event) override;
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
    void entityAddedCallback(EntityCallbackTarget* entity) override;
    void entityRemovedCallback(EntityCallbackTarget* entity) override;
    void entityAddedCallback(sly::physics::Body* entity);
    void entityRemovedCallback(sly::physics::Body* entity);
    // The trigger body is being destroyed: detach as above, stop listening to the body
    // and drop the trigger body's reference to this volume.
    void entityDeletedCallback(EntityCallbackTarget* entity) override;
    void entityDeletedCallback(sly::physics::Body* entity);
    static void entityAddedCallbackFromBase(EntityListener* base, sly::physics::Body* entity);
    static void entityRemovedCallbackFromBase(EntityListener* base, sly::physics::Body* entity);
    static void entityDeletedCallbackFromBase(EntityListener* base, sly::physics::Body* entity);

    // hkpWorldPostSimulationListener: runs the step's queued events through the
    // per-body state machine, fires the enter / leave callbacks and rebuilds the
    // overlapping-body list (kept sorted by body uid).
    void postSimulationCallback(sly::physics::World* world) override;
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

class CharacterProxy;

// hkpCharacterProxyCinfo: construction values of a character proxy. The defaults are
// Havok's documented ones (the Cinfo constructor is inlined by the game's callers).
struct CharacterProxyCinfo {
    ape::Vec3 position{};                              // +0x10
    ape::Vec3 velocity{};                              // +0x20
    float dynamicFriction = 1.0f;                      // +0x30
    float staticFriction = 0.0f;                       // +0x34
    float keepContactTolerance = 0.1f;                 // +0x38
    ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};              // +0x40
    float extraUpStaticFriction = 0.0f;                // +0x50
    float extraDownStaticFriction = 0.0f;              // +0x54
    sly::physics::Phantom* shapePhantom = nullptr;     // +0x58
    float keepDistance = 0.05f;                        // +0x5C
    float contactAngleSensitivity = 10.0f;             // +0x60
    int userPlanes = 4;                                // +0x64
    float maxCharacterSpeedForSolver = 10.0f;          // +0x68
    float characterStrength = 3.40282e38f;             // +0x6C
    float characterMass = 0.0f;                        // +0x70
    float maxSlope = 1.5707964f;                       // +0x74 radians
    float penetrationRecoverySpeed = 1.0f;             // +0x78
    int maxCastIterations = 10;                        // +0x7C
    bool refreshManifoldInCheckSupport = false;        // +0x80
};

// hkpCharacterProxyListener: told when the proxy's manifold gains or loses a contact.
class CharacterProxyListener {
public:
    virtual ~CharacterProxyListener() = default;
    virtual void processConstraintsCallback(CharacterProxy* proxy, void* manifold, void* input) {}
    virtual void contactPointAddedCallback(CharacterProxy* proxy, const void* point) {}
    virtual void contactPointRemovedCallback(CharacterProxy* proxy, const void* point) {}
};

// hkSurfaceConstraintInfo: one plane the character's simplex solver must respect.
struct SurfaceConstraintInfo {
    Vector4 plane;                         // normal, w = distance
    Vector4 velocity;                      // of the surface
    float staticFriction = 0.0f;           // +0x20
    float extraUpStaticFriction = 0.0f;    // +0x24
    float extraDownStaticFriction = 0.0f;  // +0x28
    float dynamicFriction = 0.0f;          // +0x2C
    int priority = 0;                      // +0x30: 0 dynamic, 1 keyframed, 2 fixed
};

// hkpCharacterProxy: a shape phantom that sweeps a character through the world.
class CharacterProxy : public ReferencedObject, public EntityListener, public PhantomListener {
public:
    // hkpRootCdPoint: one contact of the manifold. NOTE: the port names the touched
    // world object itself as the root collidable.
    struct RootCdPoint {
        Vector4 position;
        Vector4 separatingNormal;                       // w: distance
        sly::physics::WorldObject* rootCollidableA = nullptr;
        std::uint32_t shapeKeyA = 0;
        sly::physics::WorldObject* rootCollidableB = nullptr;
        std::uint32_t shapeKeyB = 0;
    };

    explicit CharacterProxy(const CharacterProxyCinfo& info);
    ~CharacterProxy() override;

    static void destroy(CharacterProxy* proxy);
    static void destroyAndFree(CharacterProxy* proxy);
    static void destroyFromBase(EntityListener* base);
    static void destroyFromBase(PhantomListener* base);
    static void destroyAndFreeFromBase(EntityListener* base);
    static void destroyAndFreeFromBase(PhantomListener* base);

    // @func 0x009CEEAC hkpCharacterProxy::getShapePhantom
    sly::physics::Phantom* getShapePhantom() const { return m_shapePhantom; }
    // Moves the shape phantom to `position`.
    void setPosition(const ape::Vec3& position);

    void addCharacterProxyListener(CharacterProxyListener* listener) { m_listeners.pushBack(listener); }

    // hkpPhantomListener::phantomRemovedCallback / hkpEntityListener::entityRemovedCallback:
    // something the proxy was touching left the world. The proxy stops listening to it
    // and forgets it, along with its manifold points (and, for a trigger body, the
    // trigger volume it belongs to).
    void phantomRemovedCallback(sly::physics::Phantom* phantom) override { onPhantomRemoved(phantom); }
    void entityRemovedCallback(EntityCallbackTarget* entity) override;
    void onPhantomRemoved(sly::physics::Phantom* phantom);
    void onEntityRemoved(sly::physics::Body* body);

    // Brings `manifold` up to date with this step's closest points (`startPoints`) and
    // the first hit of the linear cast (`castHits`, nearest first): old contacts follow
    // the start point that matches them best, the closest start points and the first
    // cast hit are added unless a contact already covers them, and near-duplicates are
    // dropped. Listeners hear about every added and removed contact. Unless the
    // manifold is a temporary one, the proxy then listens to exactly the bodies and
    // phantoms the manifold touches (`bodies` / `phantoms`).
    virtual void updateManifold(const Array<RootCdPoint>& startPoints, const Array<RootCdPoint>& castHits,
                                Array<RootCdPoint>& manifold, Array<sly::physics::Body*>& bodies,
                                Array<sly::physics::Phantom*>& phantoms, bool isTemporary);

    // The solver plane for one manifold contact: the contact plane pulled in by the keep
    // distance and moved with the surface over `timeTravelled`, the proxy's friction
    // values, and a priority by the surface's motion type. A penetrating contact gets a
    // push-out velocity instead of a negative distance.
    virtual void extractSurfaceConstraintInfo(const RootCdPoint& point, SurfaceConstraintInfo& surface,
                                              float timeTravelled) const;

private:
    void updateFromCinfo(const CharacterProxyCinfo& info);
    void stopListeningToAll(Array<sly::physics::Body*>& bodies, Array<sly::physics::Phantom*>& phantoms);
    void listenTo(sly::physics::Body* body, Array<sly::physics::Body*>& bodies);
    void listenTo(sly::physics::Phantom* phantom, Array<sly::physics::Phantom*>& phantoms);

    // updateManifold helpers.
    // Velocity of the touched surface at the contact (zero for phantoms).
    static Vector4 surfaceVelocity(const RootCdPoint& point);
    // How different two contacts are: normal angle (weighted by the angle sensitivity),
    // surface velocity and distance. Small means "the same surface".
    float matchScore(const RootCdPoint& a, const RootCdPoint& b) const;
    // Index of the point of `candidates` with the smallest score below `limit`, or -1.
    int findBestMatch(const RootCdPoint& point, const RootCdPoint* candidates, int count, float limit) const;
    void fireContactAdded(const RootCdPoint& point);
    void fireContactRemoved(const RootCdPoint& point);
    // manifold[index] takes `point`, telling listeners when the touched object changes.
    void replaceContact(Array<RootCdPoint>& manifold, int index, const RootCdPoint& point);
    void addContact(Array<RootCdPoint>& manifold, const RootCdPoint& point);
    void removeContact(Array<RootCdPoint>& manifold, int index);
    // Matches `point` against the manifold (score below 0.1): replaces the match or
    // adds the point.
    void mergeContact(Array<RootCdPoint>& manifold, const RootCdPoint& point);

    Array<RootCdPoint> m_manifold;                       // +0x10
    Array<sly::physics::Body*> m_bodies;                 // +0x1C bodies we listen to
    Array<sly::physics::Phantom*> m_phantoms;            // +0x28 phantoms we listen to
    Array<TriggerVolume*> m_overlappingTriggerVolumes;   // +0x34
    ape::Vec3 m_velocity{};                              // +0x40
    ape::Vec3 m_oldDisplacement{};                       // +0x50
    sly::physics::Phantom* m_shapePhantom = nullptr;     // +0x60 counted reference
    float m_dynamicFriction = 0.0f;                      // +0x64
    float m_staticFriction = 0.0f;                       // +0x68
    ape::Vec3 m_up{};                                    // +0x70
    float m_extraUpStaticFriction = 0.0f;                // +0x80
    float m_extraDownStaticFriction = 0.0f;              // +0x84
    float m_keepDistance = 0.0f;                         // +0x88
    float m_keepContactTolerance = 0.0f;                 // +0x8C
    float m_contactAngleSensitivity = 0.0f;              // +0x90
    int m_userPlanes = 0;                                // +0x94
    float m_maxCharacterSpeedForSolver = 0.0f;           // +0x98
    float m_characterStrength = 0.0f;                    // +0x9C
    float m_characterMass = 0.0f;                        // +0xA0
    Array<CharacterProxyListener*> m_listeners;          // +0xA4
    float m_maxSlopeCosine = 0.0f;                       // +0xB0
    float m_penetrationRecoverySpeed = 0.0f;             // +0xB4
    int m_maxCastIterations = 0;                         // +0xB8
    bool m_refreshManifoldInCheckSupport = false;        // +0xBC
};

class CharacterRigidBody;

// hkpCharacterRigidBodyListener: shapes the character's contacts. On the console it
// edits the contact managers' points after every step; in the port the character's
// body has a contact solver hook in its world (sly::physics::World::SetContactSolverHook)
// that hands each of its contacts to processActualPoints before it is solved, and
// characterCallback runs after the step.
class CharacterRigidBodyListener : public ReferencedObject {
public:
    // After a step: the vertical points added for steep slopes are dropped (they only
    // live for the solve they were added to).
    virtual void characterCallback(sly::physics::World* world, CharacterRigidBody* character);
    // One contact of the character about to be solved: unweld, then slopes, then mass.
    virtual void processActualPoints(sly::physics::World* world, CharacterRigidBody* character,
                                     int self, sly::physics::SolverContact& contact);
    // Points against the side of a capsule character get the normal from its axis, so
    // the character does not catch on edges between triangles.
    virtual void unweldContactPoints(CharacterRigidBody* character, int self,
                                     sly::physics::SolverContact& contact);
    // Surfaces steeper than the character's max slope also get a vertical (wall) point.
    virtual void considerCollisionEntryForSlope(sly::physics::World* world, CharacterRigidBody* character,
                                                int self, sly::physics::SolverContact& contact);
    // Limits the force the character pushes with to maxForce (by scaling its inverse mass).
    virtual void considerCollisionEntryForMassModification(sly::physics::World* world,
                                                           CharacterRigidBody* character, int self,
                                                           sly::physics::SolverContact& contact);
};

// hkpCharacterRigidBodyCinfo. The defaults are Havok's documented ones.
struct CharacterRigidBodyCinfo {
    std::uint32_t collisionFilterInfo = 0;                // +0x08
    const sly::physics::Shape* shape = nullptr;           // +0x0C
    ape::Vec3 position{};                                 // +0x10
    ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};           // +0x20 quaternion
    float mass = 100.0f;                                  // +0x30
    float friction = 0.0f;                                // +0x34
    float maxLinearVelocity = 20.0f;                      // +0x38
    float allowedPenetrationDepth = -0.1f;                // +0x3C
    ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};                 // +0x40
    float maxSlope = 1.0471976f;                          // +0x50 radians
    float maxForce = 1000.0f;                             // +0x54
    float unweldingHeightOffsetFactor = 0.5f;             // +0x58
    float maxSpeedForSimplexSolver = 10.0f;               // +0x5C
    float supportDistance = 0.1f;                         // +0x60
    float hardSupportDistance = 0.0f;                     // +0x64
    std::int32_t vdbColor = 0;                            // +0x68 stored as the character property
};

// hkpCharacterRigidBody: a character driven as a rigid body.
class CharacterRigidBody : public ReferencedObject, public EntityListener, public WorldPostSimulationListener {
public:
    // Makes the character's body (a rotation-locked character body built from `info`,
    // tagged with the character property) and starts listening to it.
    explicit CharacterRigidBody(const CharacterRigidBodyCinfo& info);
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
    void entityAddedCallback(EntityCallbackTarget* entity) override;
    void entityRemovedCallback(EntityCallbackTarget* entity) override;
    void entityAddedCallback(sly::physics::Body* entity);
    void entityRemovedCallback(sly::physics::Body* entity);
    static void entityAddedCallbackFromBase(EntityListener* base, sly::physics::Body* entity);
    static void entityRemovedCallbackFromBase(EntityListener* base, sly::physics::Body* entity);

    // hkpCharacterRigidBody::SupportInfo: one contact that may hold the character up.
    struct SupportInfo {
        Vector4 position;                     // +0x00 contact point
        Vector4 normal;                       // +0x10 away from the ground, w = distance
        sly::physics::Body* body = nullptr;   // +0x20 the supporting body
        Vector4 surfaceVelocity;              // +0x30 velocity of the supporting surface
    };
    // Whether (and how) the character is held up this step: the supporting contacts are
    // gathered, and unless there are none the ground is worked out from them (ignoring
    // the velocities of dynamic supports).
    void checkSupport(float stepDeltaTime, SurfaceInfo& ground);
    // The contacts that hold the character up over a step of `stepDeltaTime` and how
    // (slot 5 of the console vtable): a push down by the support distance is solved
    // against the surfaces around the body. Nothing in the way: unsupported; the push
    // stopped dead: supported; deflected: sliding. Every surface that stopped it and
    // faces up becomes a support.
    virtual SurfaceInfo::SupportedState getSupportInfo(float stepDeltaTime, Array<SupportInfo>& supportInfo);
    // The ground surface averaged over the supporting contacts (slot 6): normal,
    // distance and velocity. Keyframed supports always add their point velocity,
    // dynamic ones only with `useDynamicBodyVelocities` (and mark the surface dynamic).
    virtual void getGround(const Array<SupportInfo>& supportInfo, bool useDynamicBodyVelocities,
                           SurfaceInfo& ground) const;

    // Velocity setters that leave the body alone unless the velocity really changes
    // (by more than 1e-3 on some axis); the linear one records the acceleration.
    void setLinearVelocity(const ape::Vec3& velocity, float timestep);
    void setAngularVelocity(const ape::Vec3& velocity);

    // Installs the user listener (taking a reference) and, when the character's body is
    // already in a world, starts listening to that world's post-simulation step.
    // NOTE: like the console, a listener set before is neither released nor replaced
    // in the world's list.
    void setListener(CharacterRigidBodyListener* listener);

    // hkpWorldPostSimulationListener::postSimulationCallback: hands the step to the
    // user listener.
    void postSimulationCallback(sly::physics::World* world) override;
    static void postSimulationCallbackFromBase(WorldPostSimulationListener* base, sly::physics::World* world);

    // A wall point added for a steep slope (0x30 bytes on the console: position,
    // normal, contact manager).
    struct VerticalContactPoint {
        ape::Vec3 position{};
        ape::Vec3 normal{};
        sly::physics::Body* other = nullptr;
    };
    Array<VerticalContactPoint>& verticalContactPoints() { return m_verticalContactPoints; }
    const ape::Vec3& up() const { return m_up; }
    float unweldingHeightOffsetFactor() const { return m_unweldingHeightOffsetFactor; }
    float maxSlopeCosine() const { return m_maxSlopeCosine; }
    float maxForce() const { return m_maxForce; }
    const ape::Vec3& acceleration() const { return m_acceleration; }

private:
    void installSolverHook(sly::physics::World* world);

    sly::physics::Body* m_character = nullptr;            // +0x10 counted reference
    CharacterRigidBodyListener* m_listener = nullptr;     // +0x14 counted
    ape::Vec3 m_up{0.0f, 1.0f, 0.0f, 0.0f};               // +0x20
    float m_unweldingHeightOffsetFactor = 0.0f;           // +0x30
    float m_maxSlopeCosine = 0.0f;                        // +0x34
    float m_maxSpeedForSimplexSolver = 0.0f;              // +0x38
    float m_supportDistance = 0.0f;                       // +0x3C
    float m_hardSupportDistance = 0.0f;                   // +0x40
    ape::Vec3 m_acceleration{};                           // +0x50
    float m_maxForce = 0.0f;                              // +0x60
    Array<VerticalContactPoint> m_verticalContactPoints;        // +0x64
};

} // namespace hk
