// hkpAction family and hkpProjectileGun (see hkActions.h).
#include "middleware/havok/hkActions.h"

#include "middleware/havok/hkMemory.h"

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
