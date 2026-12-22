// hkpAction and its one- and two-body forms (the world steps them every frame and keeps
// the bodies they act on alive), plus hkpProjectileGun's reload handling.
#pragma once
#include <deque>
#include <memory>
#include <new>
#include <vector>

#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkString.h"

namespace sly::physics {
class Body;
class World;
class Phantom;
class WorldObject;
} // namespace sly::physics

namespace hk {

class Action;

// The world an action is stepped in, as the action sees it: when one of its bodies
// leaves the world the action asks the world to drop it (hkpWorld::removeAction).
class ActionWorld {
public:
    // hkpActionListener: told about every action the world drops.
    class Listener {
    public:
        virtual ~Listener() = default;
        virtual void actionRemovedCallback(Action* action) = 0;
    };

    virtual ~ActionWorld() = default;
    // Adds `action` (referenced) and links it to this world.
    void addAction(Action* action);
    // Takes `action` out right away: listeners are told, its world link cleared and
    // the world's reference released.
    virtual void removeActionImmediately(Action* action);
    const std::vector<Action*>& actions() const { return m_actions; }

    std::vector<Listener*> m_actionListeners;

private:
    std::vector<Action*> m_actions;
};

// Which new object stands for each old one while a whole physics system is cloned; null for
// objects outside the system.
class ActionCloneMap {
public:
    virtual ~ActionCloneMap() = default;
    virtual ReferencedObject* entity(ReferencedObject* old) const = 0;
    virtual sly::physics::Body* body(sly::physics::Body* old) const = 0;
};

class Action : public ReferencedObject {
public:
    Action() = default;
    Action(const Action&) = delete;
    Action& operator=(const Action&) = delete;
    ~Action() override = default;
    // Deleting destructor: destroys and returns the object's bytes to the heap.
    static void destroyAndFree(Action* action);
    // Actions live on the Havok heap, whether made with new, by clone() or in place.
    static void* operator new(std::size_t size);
    static void* operator new(std::size_t, void* place) { return place; }
    static void operator delete(void* p, std::size_t size);
    static void operator delete(void*, void*) {}

    // The bodies the action works on (appended to `entitiesOut`).
    virtual void getEntities(std::vector<ReferencedObject*>& entitiesOut) = 0;

    // The clone of this action between the mapped bodies (each kind's clone() below); null for
    // kinds that cannot be cloned.
    virtual Action* cloneMapped(const ActionCloneMap&) const { return nullptr; }

    void* m_userData = nullptr;   // +0x08
    ActionWorld* m_world = nullptr;   // +0x0C
    void* m_island = nullptr;     // +0x10
    StringPtr m_name;             // +0x14

protected:
    // Runs the destructor and returns the object's bytes to the heap allocator.
    template <class T>
    static void freeAction(T* action);
};

// hkpUnaryAction: acts on one body, holding a reference on it.
class UnaryAction : public Action {
public:
    UnaryAction() = default;
    // Acts on `entity` (referenced when not null).
    explicit UnaryAction(ReferencedObject* entity, void* userData = nullptr);
    ~UnaryAction() override;
    static void destroyAndFree(UnaryAction* action);
    void getEntities(std::vector<ReferencedObject*>& entitiesOut) override;
    // hkpEntityListener::entityRemovedCallback: the body left the world, so the
    // action leaves it too.
    virtual void entityRemovedCallback(ReferencedObject* entity);

    ReferencedObject* m_entity = nullptr;   // +0x18
};

// hkpBinaryAction: acts between two bodies, holding a reference on each.
class BinaryAction : public Action {
public:
    BinaryAction() = default;
    // Acts between `entityA` and `entityB` (each referenced when not null).
    BinaryAction(ReferencedObject* entityA, ReferencedObject* entityB, void* userData = nullptr);
    ~BinaryAction() override;
    static void destroyAndFree(BinaryAction* action);
    void getEntities(std::vector<ReferencedObject*>& entitiesOut) override;
    // Either body leaving the world takes the action out of it.
    virtual void entityRemovedCallback(ReferencedObject* entity);

    ReferencedObject* m_entityA = nullptr;   // +0x18
    ReferencedObject* m_entityB = nullptr;   // +0x1C
};

// The binary actions of the dynamics utilities; their destructors only run the base
// one. NOTE: the three are told apart by link order (hkpAngularDashpotAction,
// hkpDashpotAction, hkpSpringAction source files), not by a recorded name.
// Each clone() is hkpAction::clone: a copy with the same settings acting between the
// two bodies in `newEntities` (no phantoms allowed); null when the lists do not fit.
class AngularDashpotAction : public BinaryAction {
public:
    using BinaryAction::BinaryAction;
    ~AngularDashpotAction() override;
    static void destroyAndFree(AngularDashpotAction* action);
    Action* cloneMapped(const ActionCloneMap& map) const override;
    AngularDashpotAction* clone(const std::vector<ReferencedObject*>& newEntities,
                                const std::vector<sly::physics::Phantom*>& newPhantoms) const;

    // Pulls B's orientation towards A's orientation times m_rotation and damps their
    // relative spin, with equal and opposite angular impulses.
    // NOTE: the port reaches the two bodies through setBodies (the image's entity
    // pointers are not sly::physics bodies); without them the action does nothing.
    void applyAction(float deltaTime);
    void setBodies(sly::physics::Body* bodyA, sly::physics::Body* bodyB) { m_bodyA = bodyA; m_bodyB = bodyB; }

    Quaternion m_rotation;      // +0x20 target relative orientation
    float m_strength = 0.1f;    // +0x30
    float m_damping = 0.01f;    // +0x34
    sly::physics::Body* m_bodyA = nullptr;   // port side
    sly::physics::Body* m_bodyB = nullptr;
};
class DashpotAction : public BinaryAction {
public:
    using BinaryAction::BinaryAction;
    ~DashpotAction() override;
    static void destroyAndFree(DashpotAction* action);
    Action* cloneMapped(const ActionCloneMap& map) const override;
    DashpotAction* clone(const std::vector<ReferencedObject*>& newEntities,
                         const std::vector<sly::physics::Phantom*>& newPhantoms) const;

    // A damped spring between the two attachment points: equal and opposite point
    // impulses, the one on B kept in m_impulse. NOTE: bodies as for AngularDashpotAction.
    void applyAction(float deltaTime);
    void setBodies(sly::physics::Body* bodyA, sly::physics::Body* bodyB) { m_bodyA = bodyA; m_bodyB = bodyB; }

    Vector4 m_point[2];         // +0x20 / +0x30 attachment points in each body's frame
    float m_strength = 0.1f;    // +0x40
    float m_damping = 0.01f;    // +0x44
    Vector4 m_impulse;          // +0x50 last applied
    sly::physics::Body* m_bodyA = nullptr;   // port side
    sly::physics::Body* m_bodyB = nullptr;
};
class SpringAction : public BinaryAction {
public:
    using BinaryAction::BinaryAction;
    ~SpringAction() override;
    static void destroyAndFree(SpringAction* action);
    Action* cloneMapped(const ActionCloneMap& map) const override;
    SpringAction* clone(const std::vector<ReferencedObject*>& newEntities,
                        const std::vector<sly::physics::Phantom*>& newPhantoms) const;

    // A spring of m_restLength between the two attachment points, damped along its line;
    // it may be told to act only when stretched or only when squeezed.
    // NOTE: bodies as for AngularDashpotAction.
    void applyAction(float deltaTime);
    void setBodies(sly::physics::Body* bodyA, sly::physics::Body* bodyB) { m_bodyA = bodyA; m_bodyB = bodyB; }

    Vector4 m_lastForce;             // +0x20 on A
    Vector4 m_positionAinA;          // +0x30
    Vector4 m_positionBinB;          // +0x40
    float m_restLength = 1.0f;       // +0x50
    float m_strength = 1000.0f;      // +0x54
    float m_damping = 0.1f;          // +0x58
    bool m_onCompression = true;     // +0x5C
    bool m_onExtension = true;       // +0x5D
    sly::physics::Body* m_bodyA = nullptr;   // port side
    sly::physics::Body* m_bodyB = nullptr;
};

// Unary actions of the dynamics utilities whose destructors only run the base one.
// hkpReorientAction: turns a body so that its local `upAxis` swings back to the world
// up direction about its local `rotationAxis` (a spring with damping).
// NOTE: the port keeps the body as a sly::physics::Body of its own (counted); the
// hkpUnaryAction entity slot stays empty.
class ReorientAction : public UnaryAction {
public:
    ReorientAction(sly::physics::Body* body, const Vector4& rotationAxis, const Vector4& upAxis,
                   float strength, float damping);
    ~ReorientAction() override;
    static void destroyAndFree(ReorientAction* action);
    Action* cloneMapped(const ActionCloneMap& map) const override;

    // hkpAction::applyAction: one step's correcting angular impulse.
    void applyAction(float invDeltaTime);
    // hkpAction::clone: a copy acting on the single body in `newEntities` (no phantoms
    // allowed); null when the lists do not fit.
    ReorientAction* clone(const std::vector<sly::physics::Body*>& newEntities,
                          const std::vector<sly::physics::Phantom*>& newPhantoms) const;

    sly::physics::Body* body() const { return m_body; }

    Vector4 m_rotationAxis;   // +0x20 body space
    Vector4 m_upAxis;         // +0x30 the world up the body's local up is pulled to
    float m_strength;         // +0x40
    float m_damping;          // +0x44

private:
    sly::physics::Body* m_body = nullptr;
};
// hkpMotorAction: spins a body about a body-space axis towards a target spin rate.
// NOTE: like ReorientAction, the port keeps the body as a counted sly::physics::Body.
class MotorAction : public UnaryAction {
public:
    MotorAction() = default;
    // `axis` is normalised.
    MotorAction(sly::physics::Body* body, const Vector4& axis, float spinRate, float gain);
    ~MotorAction() override;
    static void destroyAndFree(MotorAction* action);
    Action* cloneMapped(const ActionCloneMap& map) const override;

    // hkpAction::applyAction: while active, a torque of gain x (spin rate - current spin
    // about the axis), through the body's inertia, applied over the step.
    void applyAction(float deltaTime);
    // hkpAction::clone: a copy acting on the single body in `newEntities` (no phantoms).
    MotorAction* clone(const std::vector<sly::physics::Body*>& newEntities,
                       const std::vector<sly::physics::Phantom*>& newPhantoms) const;

    Vector4 m_axis;           // +0x20 body space
    float m_spinRate = 0.0f;  // +0x30
    float m_gain = 2.0f;      // +0x34
    bool m_active = true;     // +0x38

private:
    sly::physics::Body* m_body = nullptr;
};

// hkpMouseSpringAction: drags a picked point of a body towards the mouse position
// with a damped spring. Its applyAction callbacks are kept in a list it owns.
class MouseSpringAction : public UnaryAction {
public:
    // Told of every impulse the spring gives.
    using ApplyCallback = void (*)(MouseSpringAction* action, float deltaTime, const Vector4& impulse);

    using UnaryAction::UnaryAction;
    ~MouseSpringAction() override;
    static void destroyAndFree(MouseSpringAction* action);
    Action* cloneMapped(const ActionCloneMap& map) const override;
    // hkpAction::clone: a copy (settings, picked point and callbacks) acting on the
    // single body in `newEntities` (no phantoms allowed); null when the lists do not fit.
    MouseSpringAction* clone(const std::vector<ReferencedObject*>& newEntities,
                             const std::vector<sly::physics::Phantom*>& newPhantoms) const;
    // Leaves the world like any unary action and forgets the dragged body.
    void entityRemovedCallback(ReferencedObject* entity) override;

    // One step of the drag: slows the body a little, then gives the impulse at the picked
    // point that changes the point's velocity as the damped spring asks, within a limit
    // set by the body's mass.
    // NOTE: the body is reached through setBody, as for AngularDashpotAction.
    void applyAction(float deltaTime);
    void setBody(sly::physics::Body* body) { m_body = body; }

    Vector4 m_positionInRbLocal;          // +0x20
    Vector4 m_mousePositionInWorld;       // +0x30
    float m_springDamping = 0.5f;         // +0x40
    float m_springElasticity = 0.3f;      // +0x44
    float m_maxRelativeForce = 250.0f;    // +0x48
    float m_objectDamping = 0.95f;        // +0x4C
    std::uint32_t m_shapeKey = 0xFFFFFFFFu;   // +0x50
    std::vector<ApplyCallback> m_applyCallbacks;   // +0x54
    sly::physics::Body* m_body = nullptr;          // port side
};

// hkpGravityGun's hold on the bodies it picked up: a grabbed body is made a hundred
// times lighter (its inverse mass scaled up) and referenced while held.
class GravityGunGrab {
public:
    // Lets go of every grabbed body, oldest first: its mass is restored and the
    // gun's reference released.
    void releaseAll();

    std::vector<sly::physics::Body*> m_grabbedBodies;   // +0x20
};

// hkpBallGun's projectile bookkeeping: every ball it fired stays in a queue (oldest
// first) until the gun goes, and the gun's bullet listeners hear about each removal.
class BallGun {
public:
    // hkpFirstPersonGunBulletListener (the slot the ball gun calls on teardown).
    // NOTE: callback name inferred from its use.
    class Listener {
    public:
        virtual ~Listener() = default;
        virtual void projectileRemovedCallback(sly::physics::Body* projectile) = 0;
        // NOTE: names inferred from the arguments fireGun passes (slots +0x10 / +0x18).
        virtual void projectileCreatedCallback(sly::physics::Body* /*projectile*/) {}
        virtual void gunFiredCallback(const Vector4& /*from*/, const Vector4& /*to*/) {}
    };

    // Where a shot aimed along [from, to] first meets something.
    struct AimHit {
        Vector4 position;
        Vector4 normal;
        sly::physics::WorldObject* object = nullptr;
    };
    // Sweeps a sphere of `radius` from `from` to `to` through `world`; true with the
    // first contact in `hit`, false (with `hit` at `to`) when the way is free.
    static bool castAim(const sly::physics::World& world, const Vector4& from, float radius,
                        const Vector4& to, AimHit& hit);
    // Launch velocity of `speed` from `from` that, with `gravity` pulling over the
    // flight time, heads for `to`: the straight-line velocity plus half the gravity
    // drop, the correction capped at `speed`.
    static Vector4 velocityTowards(const Vector4& from, const Vector4& to, const Vector4& gravity, float speed);

    BallGun();
    BallGun(const BallGun&) = delete;
    BallGun& operator=(const BallGun&) = delete;
    // Removes every fired ball, oldest first: listeners are told (last added first),
    // the ball leaves its world and the gun's reference is released.
    virtual ~BallGun();
    static void destroyAndFree(BallGun* gun);
    // hkpBallGun::reset: drops every fired ball as the destructor does, but only takes
    // balls out of `world` (balls in another world, or none, are just released).
    virtual void reset(sly::physics::World* world);
    // hkpFirstPersonGun::quitGun: leaving the world resets the gun.
    // NOTE: name from the vtable slot before getName; the body only calls reset.
    // @func 0x009E0BA4 hkpFirstPersonGun::quitGun
    void quitGun(sly::physics::World* world) { reset(world); }
    // hkpBallGun::fireGun: launches a ball from one unit in front of the eye (plus
    // m_bulletOffsetFromCenter) along the view direction, or lobbed at what the aim
    // ray hits within 200 units, then keeps at most m_maxBulletsInWorld balls.
    virtual void fireGun(sly::physics::World* world, const Transform& viewTransform);

    std::vector<Listener*> m_listeners;                         // +0x14
    // NOTE: defaults are the SDK's hkpBallGun ones; loaded guns overwrite them.
    float m_bulletRadius = 0.2f;                                // +0x20
    float m_bulletVelocity = 40.0f;                             // +0x24
    float m_bulletMass = 50.0f;                                 // +0x28
    float m_damageMultiplier = 50.0f;                           // +0x2C
    int m_maxBulletsInWorld = 100;                              // +0x30
    Vector4 m_bulletOffsetFromCenter;                           // +0x40
protected:
    void releaseBalls(sly::physics::World* onlyWorld, bool anyWorld);
    // Builds, announces and adds one ball, then retires the oldest over the limit.
    void launchBall(sly::physics::World* world, const Vector4& position, const Vector4& velocity);

public:
    std::unique_ptr<std::deque<sly::physics::Body*>> m_addedBodies;   // +0x50
};

// hkpGravityGun: picks up the bodies in front of the player, carries them and throws them.
class GravityGun : public GravityGunGrab {
public:
    // One frame of the gun held by `character`, whose view looks along the transform's first axis. Fire throws
    // the body held longest, or gives the nearest one ahead a push when none is held; the other button picks
    // up the body ahead (or pulls at it when it is too heavy or the hands are full), and lets go of the oldest
    // when no more can be held. The held bodies then follow their places in front of the view.
    void stepGun(float timeStep, sly::physics::World* world, sly::physics::Body* character,
                 const Transform& viewTransform, bool fire, bool fireRmb);

    // NOTE: defaults are the SDK's; loaded guns overwrite them.
    std::vector<BallGun::Listener*> m_listeners;       // +0x14
    int m_maxNumObjectsPicked = 10;                    // +0x2C
    float m_maxMassOfObjectPicked = 200.0f;            // +0x30
    float m_maxDistOfObjectPicked = 50.0f;             // +0x34
    float m_impulseAppliedWhenObjectNotPicked = 100.0f;   // +0x38
    float m_throwVelocity = 30.0f;                     // +0x3C
    Vector4 m_capturedObjectPosition{2.5f, 0.6f, 0.0f, 0.0f};   // +0x40 of the first body, in the view's frame
    Vector4 m_capturedObjectsOffset{0.0f, 0.5f, 0.0f, 0.0f};    // +0x50 from each body to the next

private:
    // The body nearest to the middle of the view that is close enough, in plain sight and not held.
    sly::physics::Body* bodyAhead(const sly::physics::World& world, const sly::physics::Body* character,
                                  const Transform& viewTransform) const;
    void releaseOldest();
    void carryBodies(float timeStep, const sly::physics::Body& character, const Transform& viewTransform);
};

// hkpMountedBallGun: a ball gun fired from a fixed mount; its teardown is the ball gun's.
class MountedBallGun : public BallGun {
public:
    ~MountedBallGun() override;
    static void destroyAndFree(MountedBallGun* gun);
    // hkpMountedBallGun::fireGun: the ball starts at the mount; the player's view only
    // picks the target (the aim ray uses a thin 0.05 sphere).
    void fireGun(sly::physics::World* world, const Transform& viewTransform) override;

    Vector4 m_position;   // +0x60 the mount
};

// hkpGunProjectile: a projectile owned (referenced) by its gun until it is destroyed.
class GunProjectile : public ReferencedObject {
public:
    bool isDestroyed() const { return m_destroyed; }
    // Marks the projectile destroyed after letting it clean up.
    void destroy()
    {
        onDestroy();
        m_destroyed = true;
    }
    // Ages the projectile, then lets it move.
    void advance(float timeStep)
    {
        m_existenceTime += timeStep;
        update(timeStep);
    }
    void clearHit() { m_hit = false; }

protected:
    virtual void onDestroy() {}
    virtual void update(float timeStep) { (void)timeStep; }

    bool m_destroyed = false;      // +0xC bit 0
    bool m_hit = false;            // +0xC bit 1: set during an update, cleared after it
    float m_existenceTime = 0.0f;  // +0x14
};

// hkpProjectileGun: a gun that has to reload between shots.
class ProjectileGun {
public:
    // Destroys every live projectile and releases them all.
    virtual ~ProjectileGun();
    static void destroyAndFree(ProjectileGun* gun);
    // Destroys and releases every projectile (hkpProjectileGun::reset).
    // NOTE: name from the slot's position (before slot 10); the body clears the list.
    void clearProjectiles();
    // Advances the live projectiles, clears their hit flags, then drops the ones that
    // were destroyed (the last one takes a dropped one's slot).
    void updateProjectiles(float timeStep);
    // Fires unless the gun is still reloading; a shot starts the reload.
    virtual void fireGun(void* world, const Transform& viewTransform);
    // Counts the reload down, then lets the gun update its projectiles.
    virtual void stepGun(float timeStep, void* world, const void* characterBody, const Transform& viewTransform,
                         bool fire, bool fireRmb);

protected:
    virtual void onGunFired(void* world, const Transform& viewTransform) = 0;
    virtual void onUpdate(float timeStep, void* world, const void* characterBody, const Transform& viewTransform,
                          bool fire, bool fireRmb) = 0;

    float m_reloadTime = 0.0f;   // +0x24
    float m_reload = 0.0f;       // +0x28: time left until the next shot
    std::vector<GunProjectile*> m_projectiles;   // +0x2C
};

} // namespace hk
