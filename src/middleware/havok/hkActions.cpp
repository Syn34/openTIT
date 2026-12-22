// hkpAction family and hkpProjectileGun (see hkActions.h).
#include "middleware/havok/hkActions.h"

#include "middleware/havok/hkMemory.h"

#include <algorithm>
#include <cmath>
#include <new>

#include "sly/physics/PhysicsWorld.h"

namespace hk {

namespace {
void release(ReferencedObject*& object)
{
    if (object) {
        object->removeReference();
        object = nullptr;
    }
}
} // namespace

template <class T>
void Action::freeAction(T* action)
{
    const int size = action->m_memSizeAndFlags;
    action->~T();
    MemoryRouter::getInstance().heap().blockFree(action, size);
}

// @func 0x0090000C hkpAction::~hkpAction (deleting)
void Action::destroyAndFree(Action* action) { freeAction(action); }

void ActionWorld::addAction(Action* action)
{
    action->addReference();
    action->m_world = this;
    m_actions.push_back(action);
}

// @func 0x00932DF8 hkpWorld::removeActionImmediately
// NOTE: the console also unlinks the action from each body's action list and from its
// simulation island; port bodies keep no such lists.
void ActionWorld::removeActionImmediately(Action* action)
{
    auto it = std::find(m_actions.begin(), m_actions.end(), action);
    if (it == m_actions.end())
        return;
    action->addReference();   // keep it alive through the callbacks
    for (Listener* listener : m_actionListeners)
        listener->actionRemovedCallback(action);
    m_actions.erase(it);
    action->m_world = nullptr;
    action->m_island = nullptr;
    action->removeReference();   // the world's reference
    action->removeReference();
}

// @func 0x008FFE68 hkpUnaryAction::entityRemovedCallback
void UnaryAction::entityRemovedCallback(ReferencedObject*)
{
    if (m_world)
        m_world->removeActionImmediately(this);
}

// @func 0x008FFEA0 hkpUnaryAction::hkpUnaryAction
UnaryAction::UnaryAction(ReferencedObject* entity, void* userData) : m_entity(entity)
{
    m_userData = userData;
    if (m_entity)
        m_entity->addReference();
}

// @func 0x008FFF84 hkpUnaryAction::~hkpUnaryAction
// @func 0x009000A0 hkpUnaryAction::~hkpUnaryAction (base object copy)
UnaryAction::~UnaryAction() { release(m_entity); }

// @func 0x00900128 hkpUnaryAction::~hkpUnaryAction (deleting)
void UnaryAction::destroyAndFree(UnaryAction* action) { freeAction(action); }

// @func 0x008FFDA8 hkpUnaryAction::getEntities
void UnaryAction::getEntities(std::vector<ReferencedObject*>& entitiesOut) { entitiesOut.push_back(m_entity); }

// @func 0x00AB804C hkpBinaryAction::hkpBinaryAction
BinaryAction::BinaryAction(ReferencedObject* entityA, ReferencedObject* entityB, void* userData)
    : m_entityA(entityA), m_entityB(entityB)
{
    m_userData = userData;
    if (m_entityA)
        m_entityA->addReference();
    if (m_entityB)
        m_entityB->addReference();
}

// @func 0x00AB7E88 hkpBinaryAction::entityRemovedCallback
void BinaryAction::entityRemovedCallback(ReferencedObject*)
{
    if (m_world)
        m_world->removeActionImmediately(this);
}

// @func 0x00AB7FA4 hkpBinaryAction::~hkpBinaryAction
// @func 0x00AB8120 hkpBinaryAction::~hkpBinaryAction (base object copy)
BinaryAction::~BinaryAction()
{
    release(m_entityA);
    release(m_entityB);
}

// @func 0x00AB81C8 hkpBinaryAction::~hkpBinaryAction (deleting)
void BinaryAction::destroyAndFree(BinaryAction* action) { freeAction(action); }

// @func 0x00AB7EC0 hkpBinaryAction::getEntities
void BinaryAction::getEntities(std::vector<ReferencedObject*>& entitiesOut)
{
    entitiesOut.push_back(m_entityA);
    entitiesOut.push_back(m_entityB);
}

// The callback list goes with the object; the base releases the body.
// @func 0x009E45D0 hkpMouseSpringAction::~hkpMouseSpringAction
MouseSpringAction::~MouseSpringAction() = default;
// @func 0x009E4674 hkpMouseSpringAction::~hkpMouseSpringAction (deleting)
void MouseSpringAction::destroyAndFree(MouseSpringAction* action) { freeAction(action); }

// @func 0x009E15F0 hkpGravityGun::reset (release the grabbed bodies)
void GravityGunGrab::releaseAll()
{
    constexpr float kHeldInvMassScale = 100.0f;   // the grab scaled 1/m up by this
    while (!m_grabbedBodies.empty()) {
        sly::physics::Body* body = m_grabbedBodies.front();
        m_grabbedBodies.erase(m_grabbedBodies.begin());
        const float mass = body->Mass();
        const float heldInvMass = mass > 0.0f ? 1.0f / mass : 0.0f;
        body->SetMassInv(heldInvMass / kHeldInvMassScale);
        body->RemoveReference();
    }
}

BallGun::BallGun() : m_addedBodies(std::make_unique<std::deque<sly::physics::Body*>>()) {}

void BallGun::releaseBalls(sly::physics::World* onlyWorld, bool anyWorld)
{
    if (!m_addedBodies)
        return;
    while (!m_addedBodies->empty()) {
        sly::physics::Body* ball = m_addedBodies->front();
        m_addedBodies->pop_front();
        for (auto it = m_listeners.rbegin(); it != m_listeners.rend(); ++it)
            (*it)->projectileRemovedCallback(ball);
        sly::physics::World* world = ball->GetWorld();
        if (world && (anyWorld || world == onlyWorld))
            world->Remove(ball);
        ball->RemoveReference();
    }
}

// @func 0x009DFD68 hkpBallGun::~hkpBallGun
// @func 0x009DFF88 hkpBallGun::~hkpBallGun (base object copy, run by the mounted ball gun)
BallGun::~BallGun() { releaseBalls(nullptr, true); }

// @func 0x009DFB10 hkpBallGun::~hkpBallGun (deleting)
void BallGun::destroyAndFree(BallGun* gun) { delete gun; }

// @func 0x009DF700 hkpBallGun::reset
void BallGun::reset(sly::physics::World* world) { releaseBalls(world, false); }

namespace {
ape::Vec3 toApe(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }
Vector4 fromApe(const ape::Vec3& v) { return {v.x, v.y, v.z, 0.0f}; }
} // namespace

// @func 0x009E1130 hkpBallGun castAim (sphere linear cast along the aim)
bool BallGun::castAim(const sly::physics::World& world, const Vector4& from, float radius, const Vector4& to,
                      AimHit& hit)
{
    ape::Matrix34 frame = sly::physics::IdentityFrame();
    frame.translation = toApe(from);
    std::vector<sly::physics::ShapeCastResult> contacts;
    const int count = world.CastShapeAll(sly::physics::Shape::MakeSphere(radius), frame, toApe(to), 0, nullptr,
                                         contacts);
    if (count == 0) {
        hit.position = to;
        hit.normal = Vector4{};
        hit.object = nullptr;
        return false;
    }
    hit.position = fromApe(contacts.front().position);
    hit.normal = fromApe(contacts.front().normal);
    hit.object = contacts.front().object;
    return true;
}

// @func 0x009E0DC8 hkpBallGun velocityTowards (aim velocity with gravity lead)
Vector4 BallGun::velocityTowards(const Vector4& from, const Vector4& to, const Vector4& gravity, float speed)
{
    constexpr float kEpsilon = 1.1920929e-7f;
    Vector4 offset = to - from;
    offset.w = 0.0f;
    const float distance = std::sqrt(offset.lengthSquared3());
    if (distance <= kEpsilon)
        return offset;
    // Over the flight time distance/speed gravity drops the ball by g t^2 / 2:
    // aim higher by g t / 2, but never by more than the launch speed.
    const float flightTime = distance / speed;
    Vector4 lift = gravity * (-0.5f * flightTime);
    lift.w = 0.0f;
    const float liftLength = std::sqrt(lift.lengthSquared3());
    if (speed < liftLength)
        lift = lift * (speed / liftLength);
    return offset * (speed / distance) + lift;
}

void BallGun::launchBall(sly::physics::World* world, const Vector4& position, const Vector4& velocity)
{
    sly::physics::BodyInfo info;
    info.shape = sly::physics::Shape::MakeSphere(m_bulletRadius);
    info.transform.translation = toApe(position);
    info.mass = m_bulletMass;
    info.linearDamping = 0.0f;
    info.angularDamping = 0.4f;
    info.restitution = 0.2f;   // NOTE: the console cinfo also sets 0.01 allowed penetration
    info.qualityType = 6;      // bullet quality: continuous collision against everything
    auto* ball = new sly::physics::Body(info);
    ball->SetLinearVelocity(toApe(velocity));
    // NOTE: m_damageMultiplier goes to hkpEntity::m_damageMultiplier on the console;
    // the port's bodies have no damage field, so it is not carried over.
    for (Listener* listener : m_listeners)
        listener->projectileCreatedCallback(ball);
    world->Add(ball);
    m_addedBodies->push_back(ball);

    if (int(m_addedBodies->size()) > m_maxBulletsInWorld) {
        sly::physics::Body* oldest = m_addedBodies->front();
        m_addedBodies->pop_front();
        for (auto it = m_listeners.rbegin(); it != m_listeners.rend(); ++it)
            (*it)->projectileRemovedCallback(oldest);
        if (sly::physics::World* home = oldest->GetWorld())
            home->Remove(oldest);
        oldest->RemoveReference();
    }
}

// @func 0x009E01A8 hkpBallGun::fireGun
void BallGun::fireGun(sly::physics::World* world, const Transform& viewTransform)
{
    constexpr float kAimRange = 200.0f;
    const Vector4& forward = viewTransform.rotation.col[0];
    const Vector4 muzzle = viewTransform.translation + forward;
    const Vector4 aimEnd = muzzle + forward * kAimRange;
    const Vector4 start = muzzle + m_bulletOffsetFromCenter;

    AimHit hit;
    Vector4 velocity;
    if (castAim(*world, muzzle, m_bulletRadius, aimEnd, hit)) {
        const Vector4 gravity{0.0f, world->Gravity(), 0.0f, 0.0f};
        velocity = velocityTowards(start, hit.position, gravity, m_bulletVelocity);
    } else {
        velocity = forward * m_bulletVelocity;
    }
    for (Listener* listener : m_listeners)
        listener->gunFiredCallback(viewTransform.translation, hit.position);
    launchBall(world, start, velocity);
}

// @func 0x009E2538 hkpMountedBallGun::fireGun
void MountedBallGun::fireGun(sly::physics::World* world, const Transform& viewTransform)
{
    constexpr float kAimRange = 200.0f;
    constexpr float kAimRadius = 0.05f;
    const Vector4& forward = viewTransform.rotation.col[0];
    const Vector4 muzzle = viewTransform.translation + forward;
    const Vector4 aimEnd = muzzle + forward * kAimRange;

    AimHit hit;
    Vector4 velocity;
    if (castAim(*world, muzzle, kAimRadius, aimEnd, hit)) {
        const Vector4 gravity{0.0f, world->Gravity(), 0.0f, 0.0f};
        velocity = velocityTowards(m_position, hit.position, gravity, m_bulletVelocity);
    } else {
        velocity = forward * m_bulletVelocity;
    }
    for (Listener* listener : m_listeners)
        listener->gunFiredCallback(m_position, hit.position);
    launchBall(world, m_position, velocity);
}

// @func 0x009E2508 hkpMountedBallGun::~hkpMountedBallGun
MountedBallGun::~MountedBallGun() = default;

// @func 0x009E2430 hkpMountedBallGun::~hkpMountedBallGun (deleting)
void MountedBallGun::destroyAndFree(MountedBallGun* gun) { delete gun; }

// @func 0x009E40A4 hkpMouseSpringAction::entityRemovedCallback
// NOTE: like the console, the body pointer is dropped without releasing its reference
// (the picked body is being torn down by the world anyway).
void MouseSpringAction::entityRemovedCallback(ReferencedObject* entity)
{
    UnaryAction::entityRemovedCallback(entity);
    m_entity = nullptr;
}

// @func 0x009E4770 hkpMouseSpringAction::clone
MouseSpringAction* MouseSpringAction::clone(const std::vector<ReferencedObject*>& newEntities,
                                            const std::vector<sly::physics::Phantom*>& newPhantoms) const
{
    if (newEntities.size() != 1 || !newPhantoms.empty())
        return nullptr;
    void* memory = MemoryRouter::getInstance().heap().blockAlloc(int(sizeof(MouseSpringAction)));
    auto* copy = new (memory) MouseSpringAction(newEntities[0], m_userData);
    copy->m_memSizeAndFlags = std::uint16_t(sizeof(MouseSpringAction));
    copy->m_name = "hkpMouseSpringAction";
    copy->m_positionInRbLocal = m_positionInRbLocal;
    copy->m_mousePositionInWorld = m_mousePositionInWorld;
    copy->m_springDamping = m_springDamping;
    copy->m_springElasticity = m_springElasticity;
    copy->m_maxRelativeForce = m_maxRelativeForce;
    copy->m_objectDamping = m_objectDamping;
    copy->m_shapeKey = m_shapeKey;
    copy->m_applyCallbacks = m_applyCallbacks;
    return copy;
}

namespace {
// A clone of a two-body action, allocated like the console objects (the caller records
// the size so the deleting destructor can return it); the new bodies are referenced.
template <class T>
T* cloneBinaryAction(const T& source, const std::vector<ReferencedObject*>& newEntities,
                     const std::vector<sly::physics::Phantom*>& newPhantoms)
{
    if (newEntities.size() != 2 || !newPhantoms.empty())
        return nullptr;
    void* memory = MemoryRouter::getInstance().heap().blockAlloc(int(sizeof(T)));
    return new (memory) T(newEntities[0], newEntities[1], source.m_userData);
}
} // namespace

// @func 0x009E343C hkpAngularDashpotAction::clone
AngularDashpotAction* AngularDashpotAction::clone(const std::vector<ReferencedObject*>& newEntities,
                                                  const std::vector<sly::physics::Phantom*>& newPhantoms) const
{
    AngularDashpotAction* copy = cloneBinaryAction(*this, newEntities, newPhantoms);
    if (copy) {
        copy->m_memSizeAndFlags = std::uint16_t(sizeof(AngularDashpotAction));
        copy->m_rotation = m_rotation;
        copy->m_strength = m_strength;
        copy->m_damping = m_damping;
    }
    return copy;
}

// @func 0x009E3B48 hkpDashpotAction::clone
DashpotAction* DashpotAction::clone(const std::vector<ReferencedObject*>& newEntities,
                                    const std::vector<sly::physics::Phantom*>& newPhantoms) const
{
    DashpotAction* copy = cloneBinaryAction(*this, newEntities, newPhantoms);
    if (copy) {
        copy->m_memSizeAndFlags = std::uint16_t(sizeof(DashpotAction));
        copy->m_point[0] = m_point[0];
        copy->m_point[1] = m_point[1];
        copy->m_impulse = m_impulse;
        copy->m_strength = m_strength;
        copy->m_damping = m_damping;
    }
    return copy;
}

// NOTE: the last force is not carried over (the clone starts from zero).
// @func 0x009E4E14 hkpSpringAction::clone
SpringAction* SpringAction::clone(const std::vector<ReferencedObject*>& newEntities,
                                  const std::vector<sly::physics::Phantom*>& newPhantoms) const
{
    SpringAction* copy = cloneBinaryAction(*this, newEntities, newPhantoms);
    if (copy) {
        copy->m_memSizeAndFlags = std::uint16_t(sizeof(SpringAction));
        copy->m_positionAinA = m_positionAinA;
        copy->m_positionBinB = m_positionBinB;
        copy->m_restLength = m_restLength;
        copy->m_strength = m_strength;
        copy->m_damping = m_damping;
        copy->m_onCompression = m_onCompression;
        copy->m_onExtension = m_onExtension;
    }
    return copy;
}

// @func 0x009E3388 hkpAngularDashpotAction::~hkpAngularDashpotAction
AngularDashpotAction::~AngularDashpotAction() = default;
// @func 0x009E33B8 hkpAngularDashpotAction::~hkpAngularDashpotAction (deleting)
void AngularDashpotAction::destroyAndFree(AngularDashpotAction* action) { freeAction(action); }

// @func 0x009E3854 hkpDashpotAction::~hkpDashpotAction
DashpotAction::~DashpotAction() = default;
// @func 0x009E3884 hkpDashpotAction::~hkpDashpotAction (deleting)
void DashpotAction::destroyAndFree(DashpotAction* action) { freeAction(action); }

// --- hkpReorientAction ------------------------------------------------------------------

namespace {
Vector4 toVector4(const ape::Vec3& v) { return {v.x, v.y, v.z, 0.0f}; }
ape::Vec3 toVec3(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }

// A body-space direction in world space.
Vector4 bodyToWorld(const sly::physics::Body& body, const Vector4& local)
{
    const ape::Matrix34& frame = body.Transform();
    return toVector4(frame.xAxis) * local.x + toVector4(frame.yAxis) * local.y + toVector4(frame.zAxis) * local.z;
}

Vector4 normalized3(const Vector4& v)
{
    const float lengthSq = v.lengthSquared3();
    if (lengthSq <= 0.0f)
        return {};
    return v * (1.0f / std::sqrt(lengthSq));
}
} // namespace

// @func 0x009CE8A0 hkpReorientAction::hkpReorientAction
ReorientAction::ReorientAction(sly::physics::Body* body, const Vector4& rotationAxis, const Vector4& upAxis,
                               float strength, float damping)
    : m_rotationAxis(rotationAxis), m_upAxis(upAxis), m_strength(strength), m_damping(damping), m_body(body)
{
    if (m_body)
        m_body->AddReference();
}

// The body's up (its local m_upAxis in world space) is compared with the world up
// flattened onto the plane the rotation axis allows; the angle between them, signed by
// which way round the axis it lies, drives a spring impulse about the axis, less a
// damping share of the current spin.
// @func 0x009CE92C hkpReorientAction::applyAction
void ReorientAction::applyAction(float invDeltaTime)
{
    sly::physics::Body& body = *m_body;
    const Vector4 currentUp = bodyToWorld(body, m_upAxis);
    const Vector4 axis = bodyToWorld(body, m_rotationAxis);

    const Vector4 targetUp = normalized3(m_upAxis - axis * axis.dot3(m_upAxis));
    const float cosine = currentUp.dot3(targetUp);
    float angle;
    if (std::fabs(cosine) < 1.0f)
        angle = std::acos(cosine);
    else
        angle = cosine > 0.0f ? 0.0f : 3.14159265f;
    // currentUp x targetUp is parallel to the axis: its direction gives the turn's sense.
    if (currentUp.cross(targetUp).dot3(axis) < 0.0f)
        angle = -angle;

    // NOTE: the step value read is hkStepInfo::m_invDeltaTime (+0x30).
    const Vector4 spring = axis * (angle * m_strength * invDeltaTime);
    const Vector4 damping = toVector4(body.AngularVelocity()) * (m_damping * invDeltaTime);
    body.Activate();
    body.ApplyAngularImpulse(toVec3(spring - damping));
}

// NOTE: hkpAction::m_userData is copied as the console copies its word at +0x10.
// @func 0x009CED7C hkpReorientAction::clone
ReorientAction* ReorientAction::clone(const std::vector<sly::physics::Body*>& newEntities,
                                      const std::vector<sly::physics::Phantom*>& newPhantoms) const
{
    if (newEntities.size() != 1 || !newPhantoms.empty())
        return nullptr;
    void* memory = MemoryRouter::getInstance().heap().blockAlloc(int(sizeof(ReorientAction)));
    auto* copy = new (memory) ReorientAction(newEntities[0], m_rotationAxis, m_upAxis, m_strength, m_damping);
    copy->m_memSizeAndFlags = std::uint16_t(sizeof(ReorientAction));
    copy->m_userData = m_userData;
    return copy;
}

// @func 0x009CE870 hkpReorientAction::~hkpReorientAction
ReorientAction::~ReorientAction()
{
    if (m_body)
        m_body->RemoveReference();
}
// @func 0x009CECF8 hkpReorientAction::~hkpReorientAction (deleting)
void ReorientAction::destroyAndFree(ReorientAction* action) { freeAction(action); }

MotorAction::MotorAction(sly::physics::Body* body, const Vector4& axis, float spinRate, float gain)
    : m_axis(normalized3(axis)), m_spinRate(spinRate), m_gain(gain), m_body(body)
{
    if (m_body)
        m_body->AddReference();
}

// @func 0x009E3CBC hkpMotorAction::applyAction
void MotorAction::applyAction(float deltaTime)
{
    if (!m_active || !m_body)
        return;
    sly::physics::Body& body = *m_body;
    const ape::Matrix34& frame = body.Transform();
    const Vector4 xAxis = toVector4(frame.xAxis), yAxis = toVector4(frame.yAxis), zAxis = toVector4(frame.zAxis);
    // The spin in body space and the angular acceleration wanted about the axis.
    const Vector4 spin = toVector4(body.AngularVelocity());
    const Vector4 localSpin{spin.dot3(xAxis), spin.dot3(yAxis), spin.dot3(zAxis), 0.0f};
    const Vector4 wanted = m_axis * ((m_spinRate - m_axis.dot3(localSpin)) * m_gain);

    // Through the body-space inertia (stored inverted on some bodies).
    bool isInverse = false;
    const ape::Matrix34& inertia = body.InertiaLocal(isInverse);
    const Vector4 r0 = toVector4(inertia.xAxis), r1 = toVector4(inertia.yAxis), r2 = toVector4(inertia.zAxis);
    Vector4 localTorque;
    if (!isInverse) {
        localTorque = Vector4{r0.dot3(wanted), r1.dot3(wanted), r2.dot3(wanted), 0.0f};
    } else {
        // Solve inverse * torque = wanted (Cramer's rule).
        const float det = r0.dot3(r1.cross(r2));
        if (det == 0.0f)
            return;
        const float invDet = 1.0f / det;
        localTorque = Vector4{wanted.dot3(r1.cross(r2)), r0.dot3(wanted.cross(r2)), r0.dot3(r1.cross(wanted)), 0.0f} *
                      invDet;
    }
    const Vector4 torque = bodyToWorld(body, localTorque);
    body.Activate();
    body.ApplyAngularImpulse(toVec3(torque * deltaTime));
}

// @func 0x009E3F14 hkpMotorAction::clone
MotorAction* MotorAction::clone(const std::vector<sly::physics::Body*>& newEntities,
                                const std::vector<sly::physics::Phantom*>& newPhantoms) const
{
    if (newEntities.size() != 1 || !newPhantoms.empty())
        return nullptr;
    void* memory = MemoryRouter::getInstance().heap().blockAlloc(int(sizeof(MotorAction)));
    auto* copy = new (memory) MotorAction(newEntities[0], m_axis, m_spinRate, m_gain);
    copy->m_memSizeAndFlags = std::uint16_t(sizeof(MotorAction));
    copy->m_userData = m_userData;
    copy->m_active = m_active;
    return copy;
}

// @func 0x009E3C8C hkpMotorAction::~hkpMotorAction
MotorAction::~MotorAction()
{
    if (m_body)
        m_body->RemoveReference();
}
// @func 0x009E3E90 hkpMotorAction::~hkpMotorAction (deleting)
void MotorAction::destroyAndFree(MotorAction* action) { freeAction(action); }

// @func 0x009E4A00 hkpSpringAction::~hkpSpringAction
SpringAction::~SpringAction() = default;
// @func 0x009E4A30 hkpSpringAction::~hkpSpringAction (deleting)
void SpringAction::destroyAndFree(SpringAction* action) { freeAction(action); }

// @func 0x009E2F88 hkpProjectileGun::reset (clear projectiles)
void ProjectileGun::clearProjectiles()
{
    for (GunProjectile* projectile : m_projectiles) {
        if (!projectile->isDestroyed())
            projectile->destroy();
        projectile->removeReference();
    }
    m_projectiles.clear();
}

// @func 0x009E3220 hkpProjectileGun::~hkpProjectileGun
ProjectileGun::~ProjectileGun() { clearProjectiles(); }

// @func 0x009E3080 hkpProjectileGun::~hkpProjectileGun (deleting)
void ProjectileGun::destroyAndFree(ProjectileGun* gun) { delete gun; }

// @func 0x009E2DD0 hkpProjectileGun::updateProjectiles
void ProjectileGun::updateProjectiles(float timeStep)
{
    for (GunProjectile* projectile : m_projectiles) {
        if (!projectile->isDestroyed())
            projectile->advance(timeStep);
    }
    for (GunProjectile* projectile : m_projectiles)
        projectile->clearHit();
    for (std::size_t i = 0; i < m_projectiles.size();) {
        if (!m_projectiles[i]->isDestroyed()) {
            ++i;
            continue;
        }
        m_projectiles[i]->removeReference();
        m_projectiles[i] = m_projectiles.back();
        m_projectiles.pop_back();
    }
}

// @func 0x009E2C80 hkpProjectileGun::fireGun
void ProjectileGun::fireGun(void* world, const Transform& viewTransform)
{
    if (m_reload > 0.0f)
        return;
    m_reload = m_reloadTime;
    onGunFired(world, viewTransform);
}

// @func 0x009E2CF0 hkpProjectileGun::stepGun
void ProjectileGun::stepGun(float timeStep, void* world, const void* characterBody, const Transform& viewTransform,
                            bool fire, bool fireRmb)
{
    if (m_reload > 0.0f)
        m_reload -= timeStep;
    onUpdate(timeStep, world, characterBody, viewTransform, fire, fireRmb);
}

} // namespace hk
