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
#include "ape/math/ApeMath.h"

namespace sly::physics {
class Body;
class Phantom;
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

private:
    // A queued enter/leave event; holds a reference to its body.
    struct EventInfo {
        std::uint64_t sortValue;
        sly::physics::Body* body;
        std::int32_t operation;
    };

    Array<sly::physics::Body*> m_overlappingBodies;   // counted references
    Array<EventInfo> m_eventQueue;
    sly::physics::Body* m_triggerBody = nullptr;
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
