// openTIT - The PC physics world (see PhysicsWorld.h).
#include "sly/physics/PhysicsWorld.h"
#include "ape/core/ApeString.h"
#include "sly/physics/PhysicsBroadPhase.h"
#include "sly/physics/PhysicsClosestPoints.h"
#include "sly/physics/PhysicsConstraints.h"
#include "sly/physics/PhysicsContacts.h"
#include "sly/physics/PhysicsContinuous.h"
#include "sly/physics/PhysicsIslands.h"
#include "sly/physics/PhysicsStepJobs.h"
#include "middleware/havok/hkAgentNnTrack.h"
#include "middleware/havok/hkBodyMotion.h"
#include "middleware/havok/hkCollisionInput.h"
#include "middleware/havok/hkConstraintSolverSetup.h"
#include "middleware/havok/hkRigidMotionUtil.h"
#include "middleware/havok/hkSimpleConstraintUtil.h"
#include "middleware/havok/hkSolverInfo.h"
#include "middleware/havok/hkWorldCinfo.h"
#include "middleware/havok/hkWorldComponents.h"
#include "middleware/havok/hkWorldListeners.h"
#include "middleware/havok/hkWorldMemoryUtil.h"
#include "middleware/havok/hkWorldQueries.h"
#include "middleware/havok/hkEntityCallbackUtil.h"
#include "middleware/havok/hkEntityTargets.h"
#include "middleware/havok/hkWorldExtension.h"

#include "ape/math/ApeMatrixOps.h"
#include "ape/tuning/ApeTuning.h"
#include "sly/game/PhysicsJobQueue.h"
#include "middleware/havok/hkJobQueue.h"
#include "crt/libc/Libc.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sly {
namespace components {
extern ape::TuningBool g_havokEnableCharacterPush;   // PhysicsComponent.cpp
}
namespace physics {

namespace {

ape::Vec3 V(float x, float y, float z) { return { x, y, z, 0.0f }; }
ape::Vec3 VAdd(const ape::Vec3& a, const ape::Vec3& b) { return V(a.x + b.x, a.y + b.y, a.z + b.z); }
ape::Vec3 VSub(const ape::Vec3& a, const ape::Vec3& b) { return V(a.x - b.x, a.y - b.y, a.z - b.z); }
ape::Vec3 Scale(const ape::Vec3& a, float s) { return V(a.x * s, a.y * s, a.z * s); }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return V(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
ape::Aabb BoxAround(const ape::Aabb& a, const ape::Aabb& b)
{
    return { V(std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y), std::min(a.min.z, b.min.z)),
             V(std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y), std::max(a.max.z, b.max.z)) };
}
// A body whose contacts have to be looked at: one that is simulated, or that the game moves along.
bool IsMoving(const Body& body)
{
    if (body.IsDynamic())
        return body.IsActive();
    const ape::Vec3 &v = body.LinearVelocity(), &w = body.AngularVelocity();
    return body.IsKeyframed() && (Dot(v, v) > 0.0f || Dot(w, w) > 0.0f);
}
World* g_world = nullptr;

// Bodies slower than this for kSleepDelay seconds stop being simulated until woken.
constexpr float kSleepSpeed = 0.05f;
constexpr float kSleepDelay = 2.0f;

} // namespace

// Where `shape`, moved from its owner's frame `from` to the position `to`, first touches
// `body`; false when it does not.
static bool CastShapeAgainstBody(const Shape& shape, const ape::Matrix34& from, const ape::Vec3& to, Body& body,
                                 ShapeCastResult& hit);

// ===========================================================================
// WorldObject
// ===========================================================================

// Releases the shape, the properties and the name (hkpWorldObject's members); `delete`
// also covers the deleting variant.
// @func 0x00940200 hkpWorldObject::~hkpWorldObject
// @func 0x00940428 hkpWorldObject::~hkpWorldObject (deleting)
WorldObject::~WorldObject()
{
    hk::forgetCollidable(this);
}

void WorldObject::BoundsChanged()
{
    if (m_world)
        m_world->m_broadPhase->Update(*this);
}

Body* WorldObject::AsBody() { return m_type == ObjectType::Body ? static_cast<Body*>(this) : nullptr; }
Phantom* WorldObject::AsPhantom()
{
    return m_type == ObjectType::Phantom ? static_cast<Phantom*>(this) : nullptr;
}

void WorldObject::RemoveReference()
{
    if (--m_refCount <= 0)
        delete this;
}

// @func 0x0074C738 WorldObject::FindProperty
const uint64_t* WorldObject::FindProperty(uint32_t key) const
{
    for (const auto& property : m_properties)
        if (property.first == key)
            return &property.second;
    return nullptr;
}

bool WorldObject::HasProperty(uint32_t key) const
{
    return FindProperty(key) != nullptr;
}

uint64_t WorldObject::GetProperty(uint32_t key, uint64_t fallback) const
{
    const uint64_t* value = FindProperty(key);
    return value ? *value : fallback;
}

// hkpWorldObject::editProperty: replaces the value of a key it has, adds it otherwise.
// @func 0x0094032C hkpWorldObject::editProperty
void WorldObject::SetProperty(uint32_t key, uint64_t value)
{
    for (auto& property : m_properties) {
        if (property.first == key) {
            property.second = value;
            return;
        }
    }
    m_properties.emplace_back(key, value);
}

// NOTE: the original also hands back the removed value (0 when absent); no port caller
// needs it.
// @func 0x0093FED8 hkpWorldObject::removeProperty
void WorldObject::RemoveProperty(uint32_t key)
{
    m_properties.erase(std::remove_if(m_properties.begin(), m_properties.end(),
                                      [key](const auto& property) { return property.first == key; }),
                       m_properties.end());
}

// ===========================================================================
// Body
// ===========================================================================

// @func 0x0091E100 hkpRigidBody::hkpRigidBody(const hkpRigidBodyCinfo&)
// @func 0x0091A92C hkpEntity::hkpEntity (the entity base part: default material,
// motion and deactivation state)
Body::Body(const BodyInfo& info)
    : WorldObject(ObjectType::Body),
      m_transform(info.transform),
      m_motionType(info.motionType),
      m_mass(info.mass > 0.0f ? info.mass : 1.0f),
      m_friction(info.friction),
      m_restitution(info.restitution),
      m_linearDamping(info.linearDamping),
      m_angularDamping(info.angularDamping),
      m_gravityFactor(info.gravityFactor),
      m_qualityType(info.qualityType)
{
    m_maxLinearVelocity = info.maxLinearVelocity;
    m_maxAngularVelocity = info.maxAngularVelocity;
    m_shape = info.shape;
    m_filterInfo = info.filterInfo;
}

// The body's deletion listeners hear about it first (hkpEntityCallbackUtil::
// fireEntityDeleted); the members go afterwards. `delete` covers the deleting variant.
// @func 0x0091C668 hkpEntity::~hkpEntity
// @func 0x0091C198 hkpEntity::~hkpEntity (base object copy)
// @func 0x0091D9AC hkpRigidBody::~hkpRigidBody
// @func 0x0091CB34 hkpEntity::~hkpEntity (deleting)
// @func 0x0091D928 hkpRigidBody::~hkpRigidBody (deleting)
Body::~Body()
{
    // Listeners may remove themselves from the callback; work on a copy.
    auto listeners = std::move(m_entityListeners);
    for (auto& entry : listeners)
        entry.second->BodyDeleted(*this);
    hk::forgetCallbackTarget(this);
}

// NOTE: the console's entity also holds lists of its constraints, actions and collision entries; the world
// keeps those here.
// @func 0x0091B1F8 hkpEntity::deallocateInternalArrays
void Body::DeallocateInternalArrays()
{
    if (m_contactListeners.empty())
        m_contactListeners.shrink_to_fit();
    if (m_entityListeners.empty())
        m_entityListeners.shrink_to_fit();
    if (m_properties.empty())
        m_properties.shrink_to_fit();
}

// @func 0x0091D208 hkpRigidBody::getCinfo
BodyInfo Body::Info() const
{
    BodyInfo info;
    info.shape = m_shape;
    info.transform = m_transform;
    info.motionType = m_motionType;
    info.mass = m_mass;
    info.friction = m_friction;
    info.restitution = m_restitution;
    info.linearDamping = m_linearDamping;
    info.angularDamping = m_angularDamping;
    info.gravityFactor = m_gravityFactor;
    info.filterInfo = m_filterInfo;
    info.qualityType = m_qualityType;
    info.maxLinearVelocity = m_maxLinearVelocity;
    info.maxAngularVelocity = m_maxAngularVelocity;
    return info;
}

void Body::TakeMassProperties(const Body& source)
{
    m_inertiaLocal = source.m_inertiaLocal;
    m_inertiaKind = source.m_inertiaKind;
    m_allowedPenetrationDepth = source.m_allowedPenetrationDepth;
    m_maxLinearVelocity = source.m_maxLinearVelocity;
    m_maxAngularVelocity = source.m_maxAngularVelocity;
    m_hasLocalCom = source.m_hasLocalCom;
    m_localCom = source.m_localCom;
}

// @func 0x0091EE98 hkpRigidBody::clone
Body* Body::Clone() const
{
    Body* copy = new Body(Info());
    copy->m_linearVelocity = m_linearVelocity;
    copy->m_angularVelocity = m_angularVelocity;
    copy->TakeMassProperties(*this);
    copy->m_properties = m_properties;
    copy->m_name = m_name;
    copy->field_A6 = field_A6;
    copy->autoRemoveLevel = autoRemoveLevel;
    return copy;
}

// After the body was put somewhere else: a sleeping one wakes, unless it is fixed or its world leaves that to
// the game.
// NOTE: the console also tells the listeners when a sleeping body moved.
// @func 0x0091D038 hkpRigidBody::updateBroadphaseAndResetCollisionInformationOfWarpedBody (NOTE: name from its use)
void Body::Moved()
{
    if (m_world && !IsDynamic())
        m_world->WakePartners(*this);   // what lay on it must not stay behind
    BoundsChanged();
    if (m_world) {
        m_world->m_continuous->ResetCollisionInformation(*this);
        if (!IsDynamic())
            m_world->WakePartners(*this);
    }
    if (!m_world || m_active) {
        Activate();   // moving counts as activity
        return;
    }
    if (m_world->CreationInfo().m_shouldActivateOnRigidBodyTransformChange && !IsStatic())
        Activate();
}

// @func 0x0091EAB8 hkpRigidBody::setTransform
void Body::SetTransform(const ape::Matrix34& transform)
{
    m_transform = transform;
    Moved();
}

// @func 0x0091E8C8 hkpRigidBody::setPosition
void Body::SetPosition(const ape::Vec3& position)
{
    m_transform.translation = position;
    Moved();
}

// @func 0x0091ECA8 hkpRigidBody::setPositionAndRotation
void Body::SetPositionAndRotation(const ape::Vec3& position, const ape::Vec4& rotation)
{
    ape::Matrix34FromQuat(m_transform, rotation, position);
    Moved();
}

// Queued while the world is locked.
// NOTE: the console also refreshes the motion's swept radius, the allowed penetration depth and the bounding
// volume and fires the world's and the entity's shape-set callbacks; here bounds and radius come from the
// shape when asked for, so only the shape and the wake-up remain.
// @func 0x0091DCA0 hkpRigidBody::setShape
void Body::ReplaceShape(const Shape& shape)
{
    UpdateShape([shape](Shape& current) { current = shape; });
}

// @func 0x0091D9DC hkpRigidBody::updateShape (with an hkpShapeModifier)
void Body::UpdateShape(const std::function<void(Shape& shape)>& modify)
{
    if (m_world && m_world->CriticalOperationsLocked()) {
        AddReference();
        m_world->QueueOperation([this, modify] {
            UpdateShape(modify);
            RemoveReference();
        });
        return;
    }
    modify(m_shape);
    m_contactShape.reset();
    BoundsChanged();
    if (m_world)
        m_world->m_continuous->ResetCollisionInformation(*this);
    Activate();
}

// NOTE: the console stores the result in the motion whenever the shape or the centre of mass
// changes; here it is worked out when asked for.
// @func 0x0091DFF0 hkpRigidBody::updateCachedShapeInfo
float Body::ObjectRadius() const
{
    const ape::Aabb box = m_shape.LocalBounds();
    const ape::Vec3 com = LocalCenterOfMass();
    const auto distance = [&com](const ape::Vec3& corner) {
        return std::hypot(corner.x - com.x, corner.y - com.y, corner.z - com.z);
    };
    return std::max(distance(box.min), distance(box.max));
}

// A fixed body stands still; the motion state stays otherwise. A body that can be pushed now gets an island, and
// the bodies its constraints link it to join it; one that no longer can leaves its own, which may fall apart
// without it. What it can collide with changes too.
// NOTE: the console keeps a keyframed body's dynamic motion inside its new one, to give it back later, takes the
// body's constraints and actions out and puts them in again, and fires no callback for the change here. A
// body's mass and dampings do not depend on its motion type in the port, and constraints look at their bodies
// anew every step.
// @func 0x0091D470 hkpRigidBody::setMotionType
// @func 0x00973600 hkpWorldOperationUtil::setRigidBodyMotionType
void Body::SetMotionType(MotionType type)
{
    if (m_world && m_world->CriticalOperationsLocked()) {
        AddReference();
        m_world->QueueOperation([this, type] {
            SetMotionType(type);
            RemoveReference();
        });
        return;
    }
    const bool couldBePushed = IsDynamic();
    m_motionType = type;
    if (IsStatic()) {
        m_linearVelocity = V(0.0f, 0.0f, 0.0f);
        m_angularVelocity = V(0.0f, 0.0f, 0.0f);
    }
    Activate();
    if (!m_world || couldBePushed == IsDynamic())
        return;
    IslandManager& islands = IslandsOf(*m_world);
    if (couldBePushed) {
        islands.RemoveEntityFromIsland(this);
    } else {
        islands.AddEntityToIsland(this, true);
        for (Constraint* constraint : m_world->Constraints())
            if (constraint->Involves(this))
                islands.MergeIslands(constraint->BodyA(), constraint->BodyB());
    }
    m_world->m_broadPhase->Reinsert(*this);
}

void Body::ApplyLinearImpulse(const ape::Vec3& impulse)
{
    if (!IsDynamic())
        return;
    m_linearVelocity = VAdd(m_linearVelocity, Scale(impulse, 1.0f / m_mass));
    Activate();
}

void Body::ApplyPointImpulse(const ape::Vec3& impulse, const ape::Vec3& point)
{
    if (!IsDynamic())
        return;
    ApplyLinearImpulse(impulse);
    const ape::Vec3 arm = VSub(point, CenterOfMass());
    m_angularVelocity = VAdd(m_angularVelocity, InverseInertiaTimes(Cross(arm, impulse)));
}

void Body::ApplyAngularImpulse(const ape::Vec3& impulse)
{
    if (!IsDynamic())
        return;
    m_angularVelocity = VAdd(m_angularVelocity, InverseInertiaTimes(impulse));
    Activate();
}

// NOTE: on the console the tensor comes with the body's description, worked out by hkpInertiaTensorComputer when
// the level was made; the port's bodies keep none. Shapes other than balls are taken for their boxes, less what
// their round sides leave out.
ape::Vec3 Body::LocalInertia() const
{
    constexpr float kSmallestRadius = 0.1f;
    constexpr float kSmallestShare = 0.1f;   // of the largest moment, which keeps rods and plates calm
    if (m_inertiaKind != InertiaKind::FromShape) {
        const ape::Vec3 diagonal = V(m_inertiaLocal.xAxis.x, m_inertiaLocal.yAxis.y, m_inertiaLocal.zAxis.z);
        const bool isInverse = m_inertiaKind == InertiaKind::Inverse;
        // An inverse of 0 is an axis the body never turns about.
        constexpr float kImmovable = 1e30f;
        const auto momentOf = [isInverse](float value) {
            return isInverse ? (value <= 0.0f ? kImmovable : 1.0f / value) : value <= 0.0f ? 1.0f : value;
        };
        return V(momentOf(diagonal.x), momentOf(diagonal.y), momentOf(diagonal.z));
    }
    if (m_shape.kind == ShapeKind::Sphere || m_shape.kind == ShapeKind::None) {
        const float radius = std::max(m_shape.radius, kSmallestRadius);
        const float moment = 0.4f * m_mass * radius * radius;
        return V(moment, moment, moment);
    }
    const float solidity = m_shape.kind == ShapeKind::Box        ? 1.0f
                           : m_shape.kind == ShapeKind::Cylinder ? 0.85f
                                                                 : 0.75f;
    const ape::Aabb box = m_shape.LocalBounds();
    const ape::Vec3 size = VSub(box.max, box.min);
    const float scale = solidity * m_mass / 12.0f;
    const float x = size.x * size.x, y = size.y * size.y, z = size.z * size.z;
    const ape::Vec3 moments = V(scale * (y + z), scale * (z + x), scale * (x + y));
    const float least = std::max(kSmallestShare * std::max({ moments.x, moments.y, moments.z }),
                                 0.4f * m_mass * kSmallestRadius * kSmallestRadius);
    return V(std::max(moments.x, least), std::max(moments.y, least), std::max(moments.z, least));
}

ape::Vec3 Body::InverseInertiaTimes(const ape::Vec3& impulse) const
{
    if (!IsDynamic())
        return V(0.0f, 0.0f, 0.0f);
    const ape::Vec3 moments = LocalInertia();
    const ape::Vec3 local = InverseRotateVector(m_transform, impulse);
    return RotateVector(m_transform, V(local.x / moments.x, local.y / moments.y, local.z / moments.z));
}

// Velocities that stay the same are not set again, so that a body kept in place can sleep.
// @func 0x009DD41C hkpKeyFrameUtility::applyHardKeyFrame
void Body::ApplyHardKeyFrame(const ape::Vec3& position, const ape::Vec4& rotation, float invDt)
{
    constexpr float kSmallestChange = 1e-05f;
    const auto differs = [](const ape::Vec3& a, const ape::Vec3& b) {
        const ape::Vec3 d = VSub(a, b);
        return std::max({std::fabs(d.x), std::fabs(d.y), std::fabs(d.z)}) > kSmallestChange;
    };
    ape::Matrix34 target;
    ape::Matrix34FromQuat(target, rotation, position);
    const ape::Vec3 linear = Scale(VSub(TransformPoint(target, LocalCenterOfMass()), CenterOfMass()), invDt);
    if (differs(linear, m_linearVelocity))
        SetLinearVelocity(linear);

    // The turn from where the body is, the short way round.
    const hk::Motion::Vec4 now = hk::motionOf(*this).m_motionState.rotation1_70;
    const ape::Vec3 from = V(now.x, now.y, now.z);
    const ape::Vec3 to = V(rotation.x, rotation.y, rotation.z);
    const float cosHalf = rotation.w * now.w + Dot(to, from);
    const ape::Vec3 axis = VAdd(VSub(Scale(to, now.w), Scale(from, rotation.w)), Cross(from, to));
    const float sinHalf = std::sqrt(Dot(axis, axis));
    ape::Vec3 angular = V(0.0f, 0.0f, 0.0f);
    if (sinHalf > 1.0e-7f) {
        const float angle = 2.0f * std::atan2(sinHalf, std::fabs(cosHalf));
        angular = Scale(axis, (cosHalf < 0.0f ? -angle : angle) * invDt / sinHalf);
    }
    if (differs(angular, m_angularVelocity))
        SetAngularVelocity(angular);
}

ape::Vec3 Body::LocalCenterOfMass() const
{
    if (m_hasLocalCom)
        return m_localCom;
    ape::Vec3 centre = V(0.0f, 0.0f, 0.0f);
    if (m_shape.kind == ShapeKind::Compound && m_shape.compound)
        centre = Scale(VAdd(m_shape.compound->bounds.min, m_shape.compound->bounds.max), 0.5f);
    return m_shape.hasOffset ? TransformPoint(m_shape.offset, centre) : centre;
}

ape::Vec3 Body::CenterOfMass() const
{
    return TransformPoint(m_transform, LocalCenterOfMass());
}

ape::Aabb Body::WorldBounds() const
{
    return m_shape.WorldBounds(m_transform);
}

// @func 0x0091A82C hkpEntity::addContactListener
void Body::AddContactListener(const void* key, std::unique_ptr<ContactListener> listener)
{
    RemoveContactListener(key);
    m_contactListeners.emplace_back(key, std::move(listener));
}

// NOTE: the console queues the request while the world is locked; the PC world is
// only changed between steps.
// @func 0x0092E618 hkpWorld::reenableCollisionBetweenEntityPair
void World::ReenableCollisionBetween(Body* a, Body* b)
{
    if (CriticalOperationsLocked()) {
        QueueOperation([this, a, b] { ReenableCollisionBetween(a, b); });
        return;
    }
    // The next step pairs them again, once one of them is awake.
    if (a && b && a->IsDynamic() + b->IsDynamic() > 0 && !IsMoving(*a) && !IsMoving(*b))
        (a->IsDynamic() ? a : b)->Activate();
}

// @func 0x0092E780 hkpWorld::activateRegion
void World::ActivateRegion(const ape::Aabb& region)
{
    for (Body* body : m_bodies) {
        if (ape::AabbOverlaps(region, body->WorldBounds()))
            body->Activate();
    }
}

// NOTE: Havok name inferred from what it computes.
// @func 0x009155FC hkpSimpleContactConstraintUtil::calculateSeparatingVelocity
float Body::SeparatingVelocity(const Body& a, const Body& b, const ape::Vec3& comA, const ape::Vec3& comB,
                               const ape::Vec3& contactPosition, const ape::Vec3& contactNormal)
{
    const ape::Vec3 velocityA = VAdd(a.m_linearVelocity, Cross(a.m_angularVelocity, VSub(contactPosition, comA)));
    const ape::Vec3 velocityB = VAdd(b.m_linearVelocity, Cross(b.m_angularVelocity, VSub(contactPosition, comB)));
    return Dot(contactNormal, VSub(velocityA, velocityB));
}

// @func 0x0091A3F8 hkpEntity::requestDeactivation
// NOTE: Havok resets the motion's deactivation reference frames and counters; the
// PC world's equivalent is the rest timer.
void Body::RequestDeactivation()
{
    if (!m_world || !m_active || !IsDynamic())
        return;
    m_sleepTime = kSleepDelay;
}

// @func 0x0091A2E0 hkpEntity::deactivate
// NOTE: the console first settles pending island merges / splits (0x0096EB18) with
// the world's deactivation callback suspended; the PC islands are rebuilt every step.
void Body::Deactivate()
{
    if (!m_world)
        return;
    IslandManager& islands = IslandsOf(*m_world);
    SimulationIsland* island = islands.IslandOf(this);
    if (!island || !island->IsActive())
        return;
    for (Body* body : island->Entities())
        body->m_sleepTime = kSleepDelay;
    islands.PutIslandOnDirtyList(island);
}

// @func 0x0091A228 hkpEntity::removeContactListener
void Body::RemoveContactListener(const void* key)
{
    m_contactListeners.erase(std::remove_if(m_contactListeners.begin(), m_contactListeners.end(),
                                            [key](const auto& entry) { return entry.first == key; }),
                             m_contactListeners.end());
}

// @func 0x0091A5F8 hkpEntity::addEntityListener
void Body::AddEntityListener(const void* key, std::unique_ptr<EntityListener> listener)
{
    RemoveEntityListener(key);
    m_entityListeners.emplace_back(key, std::move(listener));
}

// NOTE: the original nulls the slot in the (lazily created) extended-listener array
// instead of erasing it; dispatch skips null slots, so the effect is the same.
// @func 0x0091AE28 hkpEntity::removeEntityListener
void Body::RemoveEntityListener(const void* key)
{
    m_entityListeners.erase(std::remove_if(m_entityListeners.begin(), m_entityListeners.end(),
                                           [key](const auto& entry) { return entry.first == key; }),
                            m_entityListeners.end());
}

// @func 0x0091A2CC hkpEntity::getNumConstraints
int Body::NumConstraints() const
{
    if (!GetWorld())
        return 0;
    const auto& constraints = GetWorld()->Constraints();
    return int(std::count_if(constraints.begin(), constraints.end(),
                             [this](const Constraint* c) { return c->Involves(this); }));
}

// NOTE: the original reads the master list first, then the slave list; the port keeps
// one world-wide list and picks the index-th constraint that involves this body.
// @func 0x0091A784 hkpEntity::getConstraint
// @func 0x0091A7D8 hkpEntity::getConstraint (const)
Constraint* Body::GetConstraint(int index) const
{
    if (!GetWorld())
        return nullptr;
    for (Constraint* c : GetWorld()->Constraints()) {
        if (c->Involves(this) && index-- == 0)
            return c;
    }
    return nullptr;
}

void Body::FireContact(ContactPointEvent& event, bool removed)
{
    // A listener can remove listeners while it runs: call through keys.
    std::vector<const void*> keys;
    for (const auto& entry : m_contactListeners)
        keys.push_back(entry.first);
    for (const void* key : keys) {
        for (auto& entry : m_contactListeners) {
            if (entry.first == key) {
                if (removed)
                    entry.second->ContactPointRemoved(event);
                else
                    entry.second->ContactPointAdded(event);
                break;
            }
        }
    }
}

// ===========================================================================
// Phantom
// ===========================================================================

// @func 0x009256C0 hkpAabbPhantom::hkpAabbPhantom
Phantom::Phantom(const ape::Aabb& box) : WorldObject(ObjectType::Phantom), m_kind(PhantomKind::Aabb), m_box(box) {}

// @func 0x0092A718 hkpSimpleShapePhantom::hkpSimpleShapePhantom
// @func 0x0092A08C hkpShapePhantom::hkpShapePhantom (the shape-phantom base part)
// @func 0x00926564 hkpCachingShapePhantom::hkpCachingShapePhantom
// @func 0x009265D4 hkpCachingShapePhantom::hkpCachingShapePhantom (second copy)
// NOTE: the PC build has one shape phantom kind; caching vs simple only changed how
// the console kept its per-overlap collision details.
Phantom::Phantom(const Shape& shape, const ape::Matrix34& transform)
    : WorldObject(ObjectType::Phantom), m_kind(PhantomKind::Shape), m_transform(transform)
{
    m_shape = shape;
}

// Listeners hear of the deletion, newest first, before the phantom's lists go.
// The port's one Phantom class stands for the console's AABB, shape, caching and simple
// shape phantoms, whose destructors all end in the base one.
// @func 0x00929950 hkpPhantom::~hkpPhantom
// @func 0x009296F8 hkpPhantom::~hkpPhantom (vtable copy)
// @func 0x00929BA8 hkpPhantom::~hkpPhantom (deleting)
// @func 0x0092504C hkpAabbPhantom::~hkpAabbPhantom
// @func 0x00925C00 hkpAabbPhantom::~hkpAabbPhantom (deleting)
// @func 0x00929E44 hkpShapePhantom::~hkpShapePhantom
// @func 0x0092A318 hkpShapePhantom::~hkpShapePhantom (deleting)
// @func 0x0092B300 hkpSimpleShapePhantom::~hkpSimpleShapePhantom
// @func 0x0092B3B8 hkpSimpleShapePhantom::~hkpSimpleShapePhantom (deleting)
// @func 0x009286D8 hkpCachingShapePhantom::~hkpCachingShapePhantom
// @func 0x00928008 hkpCachingShapePhantom::~hkpCachingShapePhantom (base object copy)
// @func 0x00928548 hkpCachingShapePhantom::~hkpCachingShapePhantom (deleting)
Phantom::~Phantom()
{
    // Listeners may remove themselves from the callback; work on a copy.
    auto listeners = std::move(m_listeners);
    for (auto it = listeners.rbegin(); it != listeners.rend(); ++it)
        if (it->second)
            it->second->PhantomDeleted(*this);
}

// NOTE: the console grows a shape phantom's box by half the world's collision
// tolerance; the port's overlap tests take the exact bounds.
// @func 0x00929F68 hkpShapePhantom::calcAabb
ape::Aabb Phantom::WorldBounds() const
{
    return m_kind == PhantomKind::Aabb ? m_box : m_shape.WorldBounds(m_transform);
}

// @func 0x0044DD50 Phantom::GrowSphere
float Phantom::GrowSphere(float extra)
{
    if (!m_world || m_kind != PhantomKind::Shape || m_shape.kind != ShapeKind::Sphere)
        return 0.0f;
    const float oldRadius = m_shape.radius;
    if (std::fabs(extra) < 1e-5f)
        return oldRadius;
    SetShape(Shape::MakeSphere(oldRadius + extra));
    return oldRadius;
}

// @func 0x0044DED8 Phantom::GrowBox
bool Phantom::GrowBox(const ape::Vec3& minOffset, const ape::Vec3& maxOffset, ape::Vec3& oldMin, ape::Vec3& oldMax)
{
    if (!m_world || m_kind != PhantomKind::Shape || m_shape.kind != ShapeKind::Box)
        return false;
    const ape::Vec3 half = m_shape.halfExtents;
    oldMax = {half.x, half.y, half.z, 0.0f};
    oldMin = {-half.x, -half.y, -half.z, 0.0f};
    auto nearlyZero = [](const ape::Vec3& v) {
        return std::fabs(v.x) < 1e-5f && std::fabs(v.y) < 1e-5f && std::fabs(v.z) < 1e-5f;
    };
    if (nearlyZero(minOffset) && nearlyZero(maxOffset))
        return true;
    const ape::Vec3 lo = VAdd(oldMin, minOffset);
    const ape::Vec3 hi = VAdd(oldMax, maxOffset);
    // NOTE: the console's new box keeps a convex radius of 0.05.
    m_shape = Shape::MakeBox(Scale(VSub(hi, lo), 0.5f));
    const ape::Vec3 centre = Scale(VAdd(hi, lo), 0.5f);
    m_transform.translation = TransformPoint(m_transform, centre);
    BoundsChanged();
    return true;
}

// The console grows the phantom's broad-phase box to the whole sweep first and casts
// against what that box touches; the port's world does the same selection itself.
// @func 0x0092A3A8 hkpSimpleShapePhantom::setPositionAndLinearCast
// @func 0x00926C30 hkpCachingShapePhantom::setPositionAndLinearCast
int Phantom::LinearCastAll(const ape::Vec3& position, const ape::Vec3& to, std::vector<ShapeCastResult>& out,
                           bool withStart)
{
    out.clear();
    if (m_kind == PhantomKind::Aabb) {
        // An AABB phantom sweeps its box, keeping its size.
        ape::Vec3 half = Scale(VSub(m_box.max, m_box.min), 0.5f);
        SetBox({ VSub(position, half), VAdd(position, half) });
        if (!m_world)
            return 0;
        ape::Matrix34 frame = IdentityFrame();
        frame.translation = position;
        return m_world->CastShapeAll(Shape::MakeBox(half), frame, to, m_filterInfo, this, out, withStart);
    }
    SetPosition(position);
    if (!m_world)
        return 0;
    return m_world->CastShapeAll(m_shape, m_transform, to, m_filterInfo, this, out, withStart);
}

// @func 0x0092BC60 hkpSimpleShapePhantom::setTransformAndLinearCast
// @func 0x00927CA8 hkpCachingShapePhantom::setTransformAndLinearCast
int Phantom::SetTransformAndLinearCastAll(const ape::Matrix34& transform, const ape::Vec3& to,
                                          std::vector<ShapeCastResult>& out)
{
    m_transform = transform;
    return LinearCastAll(transform.translation, to, out);
}

// @func 0x00924C00 hkpAabbPhantom::linearCast
int Phantom::LinearCastOverlaps(const WorldObject& object, const ape::Matrix34& from, const ape::Vec3& to,
                                std::vector<ShapeCastResult>& out) const
{
    out.clear();
    for (WorldObject* other : m_overlaps) {
        Body* body = other->AsBody();
        ShapeCastResult hit;
        if (body && body != &object && m_world && m_world->PairAccepts(object, *body)
            && CastShapeAgainstBody(object.GetShape(), from, to, *body, hit))
            out.push_back(hit);
    }
    std::sort(out.begin(), out.end(),
              [](const ShapeCastResult& a, const ShapeCastResult& b) { return a.fraction < b.fraction; });
    return (int)out.size();
}

// @func 0x0092AA90 hkpSimpleShapePhantom::getPenetrations
// @func 0x00926644 hkpCachingShapePhantom::getPenetrations
void Phantom::GetPenetrations(const std::function<bool(WorldObject& other)>& onPenetration) const
{
    for (WorldObject* other : m_overlaps) {
        const Body* body = other->AsBody();
        if (body && ShapesOverlap(m_shape, m_transform, body->GetShape(), body->Transform()) && !onPenetration(*other))
            return;
    }
}

// NOTE: the console asks the bodies in its overlap list, which holds every body whose box meets the
// phantom's; the port's list only has those whose shapes meet, so the bodies are looked up here.
// @func 0x0092A8E8 hkpSimpleShapePhantom::getClosestPoints
// @func 0x009267C0 hkpCachingShapePhantom::getClosestPoints (through its cached agents)
void Phantom::GetClosestPoints(const std::function<void(WorldObject& other, const ClosestPoint& point)>& onPoint,
                               float tolerance) const
{
    if (!m_world || m_kind != PhantomKind::Shape)
        return;
    if (tolerance < 0.0f)
        tolerance = m_world->CreationInfo().m_collisionTolerance;
    // Each box is grown by half the tolerance, as in the console's broad phase.
    const auto grow = [half = 0.5f * tolerance](ape::Aabb box) {
        box.min = {box.min.x - half, box.min.y - half, box.min.z - half, 0.0f};
        box.max = {box.max.x + half, box.max.y + half, box.max.z + half, 0.0f};
        return box;
    };
    const ape::Aabb bounds = grow(WorldBounds());
    const std::vector<Body*>& bodies = m_world->Bodies();
    for (auto it = bodies.rbegin(); it != bodies.rend(); ++it) {   // the latest first
        Body& body = **it;
        if (!m_world->PairAccepts(*this, body) || !ape::AabbOverlaps(bounds, grow(body.WorldBounds())))
            continue;
        ForEachClosestPoint(m_shape, m_transform, body.GetShape(), body.Transform(), tolerance,
                            [&](const ClosestPoint& point) { onPoint(body, point); });
    }
}

// @func 0x0092A160 hkpShapePhantom::setShape
void Phantom::ReplaceShape(const Shape& shape)
{
    if (m_world && m_world->CriticalOperationsLocked()) {
        AddReference();
        m_world->QueueOperation([this, shape] {
            ReplaceShape(shape);
            RemoveReference();
        });
        return;
    }
    SetShape(shape);
    if (m_world)
        m_world->RefreshPhantom(this);
}

// NOTE: the console's copy also reports to the original's listeners; here every listener
// belongs to one phantom.
// @func 0x009257A0 hkpAabbPhantom::clone
// @func 0x0092AEF0 hkpSimpleShapePhantom::clone
// @func 0x00927070 hkpCachingShapePhantom::clone
Phantom* Phantom::Clone() const
{
    Phantom* copy = m_kind == PhantomKind::Aabb ? new Phantom(m_box) : new Phantom(m_shape, m_transform);
    copy->m_filterInfo = m_filterInfo;
    copy->m_properties = m_properties;
    return copy;
}

// @func 0x009250F0 hkpAabbPhantom::castRay (collector)
int Phantom::CastRayAll(const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo,
                        std::vector<RayResult>& out) const
{
    out.clear();
    for (WorldObject* object : m_overlaps) {
        Body* body = object->AsBody();
        if (!body)
            continue;
        if (filterInfo && m_world && !m_world->FilterAccepts(filterInfo, body->FilterInfo()))
            continue;
        RayResult hit;
        if (RayShape(from, to, body->GetShape(), body->Transform(), hit.fraction, hit.normal)) {
            hit.object = body;
            out.push_back(hit);
        }
    }
    std::sort(out.begin(), out.end(), [](const RayResult& a, const RayResult& b) { return a.fraction < b.fraction; });
    return static_cast<int>(out.size());
}

// @func 0x00925408 hkpAabbPhantom::castRay
bool Phantom::CastRay(const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo, RayResult& out) const
{
    std::vector<RayResult> hits;
    if (CastRayAll(from, to, filterInfo, hits) == 0)
        return false;
    out = hits.front();
    return true;
}

// @func 0x009263D8 hkpAabbPhantom::ensureDeterministicOrder
// @func 0x00927B38 hkpCachingShapePhantom::ensureDeterministicOrder
// @func 0x0092BAF8 hkpSimpleShapePhantom::ensureDeterministicOrder
// @func 0x00925CF0 hkAlgorithm::quickSortRecursive (hkpAabbPhantom overlaps)
// @func 0x00927480 hkAlgorithm::quickSortRecursive (hkpCachingShapePhantom overlaps)
// @func 0x0092B4B0 hkAlgorithm::quickSortRecursive (hkpSimpleShapePhantom overlaps)
void Phantom::EnsureDeterministicOrder()
{
    auto key = [](WorldObject* object) {
        const Body* body = object->AsBody();
        return body ? body->uid : 0xFFFFFFFFu;
    };
    std::stable_sort(m_overlaps.begin(), m_overlaps.end(),
                     [&](WorldObject* a, WorldObject* b) { return key(a) < key(b); });
}

// @func 0x00928AF8 hkpPhantom::deallocateInternalArrays
// @func 0x00929E74 hkpShapePhantom::deallocateInternalArrays (only the base part)
// @func 0x00924FA8 hkpAabbPhantom::deallocateInternalArrays (base part, then its overlap list)
// @func 0x00926F60 hkpCachingShapePhantom::deallocateInternalArrays (its collision details, then the base)
// @func 0x0092ABE4 hkpSimpleShapePhantom::deallocateInternalArrays (its collision details, then the base)
void Phantom::DeallocateInternalArrays()
{
    if (m_listeners.empty())
        m_listeners.shrink_to_fit();
    if (m_overlaps.empty())
        m_overlaps.shrink_to_fit();
}

// The console keeps overlap listeners and phantom listeners in two lists; the
// port's listeners take both kinds of event.
// @func 0x00928990 hkpPhantom::addPhantomListener
// @func 0x009288D8 hkpPhantom::addPhantomOverlapListener
void Phantom::SetListener(const void* key, std::unique_ptr<PhantomListener> listener)
{
    RemoveListener(key);
    m_listeners.emplace_back(key, std::move(listener));
}

// @func 0x00928BF8 hkpPhantom::removePhantomListener
// @func 0x00928828 hkpPhantom::removePhantomOverlapListener
void Phantom::RemoveListener(const void* key)
{
    m_listeners.erase(std::remove_if(m_listeners.begin(), m_listeners.end(),
                                     [key](const auto& entry) { return entry.first == key; }),
                      m_listeners.end());
}

// @func 0x00924968 hkpAabbPhantom::isOverlappingCollidableAdded
// @func 0x0092AA20 hkpSimpleShapePhantom::isOverlappingCollidableAdded
// @func 0x0092674C hkpCachingShapePhantom::isOverlappingCollidableAdded
bool Phantom::IsOverlapping(const WorldObject* object) const
{
    return std::find(m_overlaps.begin(), m_overlaps.end(), object) != m_overlaps.end();
}

// @func 0x00924810 hkpAabbPhantom::addOverlappingCollidable
// @func 0x0092A788 hkpSimpleShapePhantom::addOverlappingCollidable
// @func 0x009268B0 hkpCachingShapePhantom::addOverlappingCollidable
// NOTE: the caching phantom also builds a collision agent per overlap (its cached
// details); the PC phantoms re-test shapes in UpdateOverlaps instead.
void Phantom::AddOverlap(WorldObject* object)
{
    m_overlaps.push_back(object);
    for (auto& entry : m_listeners)
        entry.second->OverlapAdded(*this, *object);
}

// @func 0x009249D8 hkpAabbPhantom::removeOverlappingCollidable
// @func 0x0092AC88 hkpSimpleShapePhantom::removeOverlappingCollidable
// @func 0x00928258 hkpCachingShapePhantom::removeOverlappingCollidable (also drops its agent)
void Phantom::DropOverlap(WorldObject* object)
{
    auto it = std::find(m_overlaps.begin(), m_overlaps.end(), object);
    if (it == m_overlaps.end())
        return;
    m_overlaps.erase(it);
    for (auto& entry : m_listeners)
        entry.second->OverlapRemoved(*this, *object);
}

static bool Contains(const ape::Aabb& outer, const ape::Aabb& inner)
{
    return outer.min.x <= inner.min.x && outer.min.y <= inner.min.y && outer.min.z <= inner.min.z &&
           outer.max.x >= inner.max.x && outer.max.y >= inner.max.y && outer.max.z >= inner.max.z;
}

// NOTE: the console moves the phantom's box in the broad phase and hears which pairs begin
// and end, so its overlaps are those of the boxes; the port tests the shapes themselves.
// @func 0x00928CA8 hkpPhantom::updateBroadPhase
void Phantom::UpdateOverlaps(World& world)
{
    const ape::Aabb bounds = WorldBounds();
    std::vector<WorldObject*> now;
    for (WorldObject* object : world.BroadPhase().Partners(*this)) {
        Body* const body = object->AsBody();
        if (!body || !world.PairAccepts(*this, *body))
            continue;
        const ape::Aabb box = body->WorldBounds();
        if (!ape::AabbOverlaps(bounds, box))
            continue;
        const bool isAabb = m_kind == PhantomKind::Aabb;
        if (isAabb && Contains(m_box, box))   // most of what is in the large ones
            now.push_back(body);
        else if (isAabb ? ShapeOverlapsAabb(body->GetShape(), body->Transform(), m_box)
                        : ShapesOverlap(m_shape, m_transform, body->GetShape(), body->Transform()))
            now.push_back(body);
    }

    // Large phantoms hold hundreds of bodies, so both lists are compared by marks. Everything is
    // decided before the first listener is called: it may take objects away.
    const uint32_t before = ++world.m_overlapMark;
    for (WorldObject* object : m_overlaps)
        object->m_overlapMark = before;
    std::vector<WorldObject*> newcomers;
    for (WorldObject* object : now)
        if (object->m_overlapMark != before)
            newcomers.push_back(object);
    const uint32_t inside = ++world.m_overlapMark;
    for (WorldObject* object : now)
        object->m_overlapMark = inside;
    std::vector<WorldObject*> leavers;
    for (WorldObject* object : m_overlaps)
        if (object->m_overlapMark != inside)
            leavers.push_back(object);

    for (WorldObject* object : leavers)
        DropOverlap(object);
    for (WorldObject* object : newcomers)
        if (!IsOverlapping(object))
            AddOverlap(object);
}

// ===========================================================================
// World
// ===========================================================================

World::World() : World([] {
    hk::WorldCinfo info;
    info.m_gravity.y = -9.81f;
    return info;
}())
{
}

namespace {

hk::InitCollisionQualityInfo QualitySettings(const hk::WorldCinfo& info)
{
    hk::InitCollisionQualityInfo settings;
    settings.gravityLength = std::sqrt(info.m_gravity.lengthSquared3());
    if (settings.gravityLength == 0.0f)
        settings.gravityLength = 9.81f;
    settings.collisionTolerance = info.m_collisionTolerance;
    settings.minDeltaTime = info.m_expectedMinPsiDeltaTime;
    settings.maxLinearVelocity = info.m_expectedMaxLinearVelocity;
    settings.numToisTillAllowedPenetrationSimplifiedToi = info.m_numToisTillAllowedPenetrationSimplifiedToi;
    settings.numToisTillAllowedPenetrationToi = info.m_numToisTillAllowedPenetrationToi;
    settings.numToisTillAllowedPenetrationToiHigher = info.m_numToisTillAllowedPenetrationToiHigher;
    settings.numToisTillAllowedPenetrationToiForced = info.m_numToisTillAllowedPenetrationToiForced;
    return settings;
}

} // namespace

// NOTE: the console's world also makes a fixed body for constraints to the world itself (here those name no
// body), its operation queue and constraint managers (members here), its maintenance manager (times here count
// from the start of each step) and a border around the broad phase, which the level's setup adds (createGameBroadPhaseBorder).
// It takes the filters from the description; the port's world filters by its layer table and pair filter.
// @func 0x00933DF8 hkpWorld::hkpWorld
World::World(const hk::WorldCinfo& info)
    : m_cinfo(std::make_unique<hk::WorldCinfo>(info)),
      m_solverInfo(std::make_unique<hk::SolverInfo>(info)),
      m_dispatcher(std::make_unique<hk::CollisionDispatcher>()),
      m_broadPhase(std::make_unique<WorldBroadPhase>(*this)),
      m_contacts(std::make_unique<ContactManager>(*this)),
      m_gravity(info.m_gravity.y)
{
    constexpr uint8_t kDiscreteSimulation = 1;   // hkpWorldCinfo::SimulationType
    m_continuous = std::make_unique<ContinuousSimulation>(*this, info.m_simulationType != kDiscreteSimulation);
    m_dispatcher->initCollisionQualityInfo(QualitySettings(info));
    m_cinfo->addReferencesToMembers();
    for (uint32_t& mask : m_layerMask)
        mask = 0xFFFFFFFFu;
}

// Everything still in the world leaves it before the world goes.
// @func 0x00939F08 hkpWorld::~hkpWorld
// @func 0x0093BC10 hkpWorld::~hkpWorld (deleting)
World::~World()
{
    const std::vector<hk::WorldDeletionListener*> deletionListeners = hk::worldDeletionListeners(this);
    for (hk::WorldDeletionListener* listener : deletionListeners)
        if (listener)
            listener->worldDeletedCallback(this);
    hk::forgetWorldListeners(this);
    hk::forgetWorldExtensions(this);
    while (!m_constraints.empty())
        RemoveConstraint(m_constraints.back());
    while (!m_phantoms.empty())
        Remove(m_phantoms.back());
    while (!m_bodies.empty())
        Remove(m_bodies.back());
    for (Body* body : m_namedBodies)
        body->RemoveReference();
    for (PendingBodyOperation& operation : m_pendingBodyOperations)
        operation.body->RemoveReference();
    for (auto& [a, b] : m_pendingIslandMerges) {
        a->RemoveReference();
        b->RemoveReference();
    }
    ReleaseIslands(*this);
    // The registries are keyed by the world's address: nothing may be left for
    // the next world, which can get the same one.
    hk::forgetWorldListeners(this);
    hk::forgetWorldExtensions(this);
    hk::forgetAgentTrack(this);
    m_cinfo->releaseReferencedMembers();
}

std::vector<std::pair<const Body*, const Body*>> World::IslandEdges() const
{
    std::vector<IslandEdge> edges;
    for (const auto& pair : m_contacts->Pairs())
        if (pair->isTouching)
            edges.emplace_back(pair->BodyA(), pair->BodyB());
    for (const Constraint* constraint : m_constraints)
        edges.emplace_back(constraint->BodyA(), constraint->BodyB());
    return edges;
}

void World::Add(WorldObject* object, bool activate)
{
    if (!object || object->m_world)
        return;
    object->m_world = this;
    object->AddReference();
    if (Body* body = object->AsBody()) {
        m_bodies.push_back(body);
        body->uid = ++m_lastEntityUid;
        body->Activate();
        if (body->IsDynamic())
            body->m_active = activate;
        IslandsOf(*this).AddEntityToIsland(body, activate);
    } else {
        m_phantoms.push_back(object->AsPhantom());
    }
    m_broadPhase->Add(*object);
    if (hk::EntityCallbackTarget* target = object->AsBody() ? hk::findCallbackTarget(object->AsBody()) : nullptr)
        hk::EntityCallbackUtil::fireEntityAdded(target);
}

void World::EndContact(ContactPair& pair)
{
    if (!pair.isTouching)
        return;
    pair.isTouching = false;
    pair.isRefused = false;
    if (!pair.isReported)
        return;
    pair.isReported = false;
    ContactPointEvent event = pair.firstEvent;
    event.bodies[0]->FireContact(event, true);
    event.bodies[1]->FireContact(event, true);
}

void World::Remove(WorldObject* object)
{
    if (!object || object->m_world != this)
        return;
    if (Body* body = object->AsBody()) {
        if (hk::EntityCallbackTarget* target = hk::findCallbackTarget(body)) {
            // Listeners may drop their references to the body.
            body->AddReference();
            hk::EntityCallbackUtil::fireEntityRemoved(target);
            const bool removed = body->m_world != this;
            body->RemoveReference();
            if (removed)
                return;
        }
        WakePartners(*body);
        while (!body->m_contactPairs.empty()) {
            ContactPair& pair = *body->m_contactPairs.back();
            m_contacts->Remove(pair);
            EndContact(pair);   // (in the bin: the listeners may change the world)
        }
        if (!m_stepping)
            m_contacts->EmptyBin();
        for (size_t i = m_constraints.size(); i-- > 0;)
            if (i < m_constraints.size() && m_constraints[i]->Involves(body))
                RemoveConstraint(m_constraints[i]);
        m_bodies.erase(std::find(m_bodies.begin(), m_bodies.end(), body));
        m_continuous->ResetCollisionInformation(*body);
        IslandsOf(*this).RemoveEntityFromIsland(body);
        SetContactSolverHook(body, nullptr);
        for (Phantom* phantom : m_phantoms)
            phantom->DropOverlap(body);
    } else {
        Phantom* phantom = object->AsPhantom();
        std::vector<WorldObject*> overlaps = phantom->m_overlaps;
        for (WorldObject* other : overlaps)
            phantom->DropOverlap(other);
        m_phantoms.erase(std::find(m_phantoms.begin(), m_phantoms.end(), phantom));
    }
    m_broadPhase->Remove(*object);
    object->m_world = nullptr;
    object->RemoveReference();
}

void World::AddConstraint(Constraint* constraint)
{
    if (!constraint || constraint->m_world)
        return;
    constraint->m_world = this;
    constraint->AddReference();
    m_constraints.push_back(constraint);
    JoinIslands(constraint->BodyA(), constraint->BodyB());
}

void World::WakePartners(const Body& body)
{
    for (WorldObject* object : m_broadPhase->Partners(body))
        if (Body* const partner = object->AsBody(); partner && partner->IsDynamic() && !partner->m_active)
            partner->Activate();
}

void World::JoinIslands(Body* a, Body* b)
{
    if (!a || !b || a->m_world != this || b->m_world != this)
        return;
    if (!CriticalOperationsLocked()) {
        IslandsOf(*this).MergeIslands(a, b);
        return;
    }
    a->AddReference();
    b->AddReference();
    m_pendingIslandMerges.emplace_back(a, b);
}

void World::RemoveConstraint(Constraint* constraint)
{
    auto it = std::find(m_constraints.begin(), m_constraints.end(), constraint);
    if (it == m_constraints.end())
        return;
    m_constraints.erase(it);
    if (Body* a = constraint->BodyA(); a && a->m_island && a->m_world == this)
        IslandsOf(*this).RequestSplitCheck(a->m_island);
    constraint->m_world = nullptr;
    constraint->RemoveReference();
}

void World::AddAction(Action* action)
{
    if (action)
        m_actions.emplace_back(action);
}

void World::RemoveAction(Action* action)
{
    m_actions.erase(std::remove_if(m_actions.begin(), m_actions.end(),
                                   [action](const auto& owned) { return owned.get() == action; }),
                    m_actions.end());
}

void World::RefilterObjects()
{
    if (m_layersChanged)
        m_broadPhase->RefilterAll();
    m_layersChanged = false;
}

void Body::SetQualityType(uint8_t value)
{
    if (value == m_qualityType)
        return;
    m_qualityType = value;
    if (m_world && !IsDynamic())
        m_world->m_broadPhase->Refilter(*this);
}

void WorldObject::SetFilterInfo(uint32_t info)
{
    if (info == m_filterInfo)
        return;
    m_filterInfo = info;
    if (m_world)
        m_world->m_broadPhase->Refilter(*this);
}

bool World::LayersCollide(uint32_t a, uint32_t b) const
{
    return (m_layerMask[a & 0x1F] >> (b & 0x1F)) & 1u;
}

bool World::QualitiesMeet(const Body& a, const Body& b) const
{
    return a.IsDynamic() || b.IsDynamic()
        || Dispatcher().m_collisionQualityTable[CollisionQualityOf(a)][CollisionQualityOf(b)]
               != hk::CollisionDispatcher::kCollisionQualityNone;
}

void World::EnableLayerPair(uint32_t a, uint32_t b, bool enable)
{
    a &= 0x1F;
    b &= 0x1F;
    if (LayersCollide(a, b) != enable)
        m_layersChanged = true;
    if (enable) {
        m_layerMask[a] |= 1u << b;
        m_layerMask[b] |= 1u << a;
    } else {
        m_layerMask[a] &= ~(1u << b);
        m_layerMask[b] &= ~(1u << a);
    }
}

bool World::FilterAccepts(uint32_t infoA, uint32_t infoB) const
{
    uint32_t groupA = FilterGroup(infoA), groupB = FilterGroup(infoB);
    if (groupA != 0 && groupA == groupB) {
        const auto subSystem = [](uint32_t info) { return info >> 5 & 0x1Fu; };
        const auto refused = [](uint32_t info) { return info >> 10 & 0x1Fu; };
        return subSystem(infoA) != refused(infoB) && subSystem(infoB) != refused(infoA);
    }
    return LayersCollide(FilterLayer(infoA), FilterLayer(infoB));
}

bool World::ChildrenAccept(const WorldObject& a, uint32_t childOfA, const WorldObject& b, uint32_t childOfB) const
{
    if (childOfA == kOwnersFilterInfo && childOfB == kOwnersFilterInfo)
        return true;
    return FilterAccepts(childOfA == kOwnersFilterInfo ? a.FilterInfo() : childOfA,
                         childOfB == kOwnersFilterInfo ? b.FilterInfo() : childOfB);
}

// @func 0x0034284C GameGroupFilter::isCollisionEnabled
// @func 0x00342920 GameGroupFilter::isCollisionEnabled (thunk, collidable filter)
// The game's group filter asks its installed pair callback (+0x100) and the
// group/layer rules; a pair collides only when both agree.
bool World::PairAccepts(const WorldObject& a, const WorldObject& b) const
{
    if (!FilterAccepts(a.FilterInfo(), b.FilterInfo()))
        return false;
    return !m_pairFilter || m_pairFilter(a, b);
}

bool World::ReportContact(ContactPointEvent& event, ContactPair& pair)
{
    event.firstContact = !pair.isTouching;
    event.isOffered = event.firstContact || pair.isRefused;
    pair.isTouching = true;
    event.bodies[0]->FireContact(event);
    event.bodies[1]->FireContact(event);
    pair.isRefused = event.isRefused && event.disabled;
    pair.isAnswered = !event.disabled;
    if (event.disabled)
        return false;
    if (event.firstContact && pair.isTouching) {
        pair.firstEvent = event;
        pair.isReported = true;
    }
    return true;
}

bool World::ReportCharacterContact(Body& character, Body& other, const ape::Vec3& position, const ape::Vec3& normal,
                                   float separatingVelocity, bool isFirst)
{
    if (character.m_world != this || other.m_world != this)
        return true;
    if (const ContactPair* const pair = m_contacts->Find(character, other); pair && pair->isTouching)
        return true;
    ContactPointEvent event;
    const bool isInOrder = character.uid < other.uid;
    event.bodies[0] = isInOrder ? &character : &other;
    event.bodies[1] = isInOrder ? &other : &character;
    event.normal = isInOrder ? normal : Scale(normal, -1.0f);
    event.position = position;
    event.separatingVelocity = separatingVelocity;
    event.firstContact = isFirst;
    event.isOffered = isFirst;
    event.isFromMove = true;
    // The listeners are not to change the world here, as during a step.
    const bool wasStepping = m_stepping;
    m_stepping = true;
    character.AddReference();
    other.AddReference();
    event.bodies[0]->FireContact(event);
    event.bodies[1]->FireContact(event);
    character.RemoveReference();
    other.RemoveReference();
    m_stepping = wasStepping;
    return !event.disabled;
}

bool World::HasSolverHook(const Body* body) const
{
    return std::any_of(m_solverHooks.begin(), m_solverHooks.end(),
                       [body](const auto& hook) { return hook.first == body; });
}

void World::RunSolverHooks(SolverContact& contact)
{
    for (int self = 0; self < 2; ++self)
        for (auto& hook : m_solverHooks)
            if (hook.first == contact.bodies[self])
                hook.second(*this, self, contact);
}

// NOTE: the console's listeners hear of every new contact point by itself, and of all points of a pair again
// after the time given by the body's callback delay; here they hear of the pair in every step, with the point its
// bodies get to first.
void World::MeetPair(ContactPair& pair, float dt)
{
    // Bodies touch when they would by the end of the step, give or take what the solver leaves between them.
    constexpr float kTouch = 0.005f;
    constexpr float kPart = 0.02f;
    Body &a = *pair.BodyA(), &b = *pair.BodyB();
    ContactPair::Approach at;
    const bool isNear = pair.FindApproach(dt, at);
    if (!isNear || (at.distanceAhead > kTouch && (!pair.isTouching || at.distance > kPart))) {
        EndContact(pair);
        return;
    }

    ContactPointEvent event;
    const bool isInOrder = a.uid < b.uid;   // the body that was added first comes first
    event.bodies[0] = isInOrder ? &a : &b;
    event.bodies[1] = isInOrder ? &b : &a;
    event.normal = isInOrder ? at.normal : Scale(at.normal, -1.0f);
    event.position = at.position;
    event.distance = at.distance;
    event.separatingVelocity = at.separatingVelocity;
    const bool isAnswered = ReportContact(event, pair);
    if (!isAnswered || a.m_world != this || b.m_world != this)
        return;

    pair.SetMaterial(event.friction, event.restitution);
    pair.invMassScale[0] = event.invMassScale[isInOrder ? 0 : 1];
    pair.invMassScale[1] = event.invMassScale[isInOrder ? 1 : 0];
    pair.turnScale[0] = event.turnScale[isInOrder ? 0 : 1];
    pair.turnScale[1] = event.turnScale[isInOrder ? 1 : 0];
    if (HasSolverHook(&a) || HasSolverHook(&b)) {
        SolverContact contact;
        pair.WriteTo(contact);
        contact.invMassScale[0] = pair.invMassScale[0];
        contact.invMassScale[1] = pair.invMassScale[1];
        RunSolverHooks(contact);
        pair.TakeOver(contact);
    }

    // A sleeping body wakes when something runs into it. One on a moving keyframed body stays awake.
    for (Body* body : {&a, &b}) {
        const Body& other = body == &a ? b : a;
        if (body->IsDynamic() && (!body->m_active || (other.IsKeyframed() && IsMoving(other))))
            body->Activate();
    }
}

void World::SetContactSolverHook(Body* body, ContactSolverHook hook)
{
    m_solverHooks.erase(std::remove_if(m_solverHooks.begin(), m_solverHooks.end(),
                                       [body](const auto& entry) { return entry.first == body; }),
                        m_solverHooks.end());
    if (hook)
        m_solverHooks.emplace_back(body, std::move(hook));
}

// NOTE: the console walks the actions of the active islands only; the PC world keeps
// one action list and actions on sleeping bodies are expected to do nothing.
// @func 0x009435D0 hkpSimulation::applyActions
void World::ApplyActions(float dt)
{
    for (auto& action : m_actions)
        action->Apply(*this, dt);
}

// The bodies a constraint joins take part whether they are awake or not, as an island does.
void World::AddSolverGroups(StepJobs& jobs, std::vector<Body*>& grouped)
{
    const auto isAwake = [](const Body* body) { return body && body->IsDynamic() && body->m_active; };
    // Every awake body wakes the ones it is linked to, along the whole chain.
    for (bool wokeOne = true; wokeOne;) {
        wokeOne = false;
        for (Constraint* constraint : m_constraints) {
            Body* const pair[2] = {constraint->BodyA(), constraint->BodyB()};
            for (int i = 0; i < 2; ++i)
                if (isAwake(pair[i]) && pair[1 - i] && pair[1 - i]->IsDynamic() && !pair[1 - i]->m_active) {
                    pair[1 - i]->Activate();
                    wokeOne = true;
                }
        }
    }

    // What takes part. The contacts come last: that two bodies stay apart matters more than that a link holds
    // exactly. A body that is only near a sleeping one leaves it alone.
    std::vector<Constraint*> constraints;
    if (m_constraintMethod == ConstraintMethod::Iterative)
        for (Constraint* constraint : m_constraints)
            if (isAwake(constraint->BodyA()) || isAwake(constraint->BodyB()))
                constraints.push_back(constraint);
    std::vector<ContactPair*> contacts;
    for (const auto& pair : m_contacts->Pairs()) {
        Body *const a = pair->BodyA(), *const b = pair->BodyB();
        if (!pair->isAnswered || pair->NumPoints() == 0 || (!isAwake(a) && !isAwake(b)))
            continue;
        if ((a->IsDynamic() && !a->m_active) || (b->IsDynamic() && !b->m_active))
            continue;
        contacts.push_back(pair.get());
    }

    // Bodies that are to be solved together.
    const auto number = [&grouped](Body* body) {
        if (body && body->IsDynamic() && body->m_solverSlot < 0) {
            body->m_solverSlot = int(grouped.size());
            grouped.push_back(body);
        }
    };
    for (Constraint* constraint : constraints) {
        number(constraint->BodyA());
        number(constraint->BodyB());
    }
    for (ContactPair* pair : contacts) {
        number(pair->BodyA());
        number(pair->BodyB());
    }
    IslandUnionFind together{int(grouped.size())};
    const auto join = [&together](const Body* a, const Body* b) {
        if (a && b && a->IsDynamic() && b->IsDynamic())
            together.Union(a->m_solverSlot, b->m_solverSlot);
    };
    for (const Constraint* constraint : constraints)
        join(constraint->BodyA(), constraint->BodyB());
    for (const ContactPair* pair : contacts)
        join(pair->BodyA(), pair->BodyB());

    std::vector<StepJobs::Group> groups;
    std::vector<int> groupOf(grouped.size(), -1);   // by the number of the group's first body
    std::vector<int> slotInGroup(grouped.size(), 0);
    for (size_t i = 0; i < grouped.size(); ++i) {
        int& group = groupOf[size_t(together.Find(int(i)))];
        if (group < 0) {
            group = int(groups.size());
            groups.emplace_back();
        }
        slotInGroup[i] = int(groups[size_t(group)].bodies.size());
        groups[size_t(group)].bodies.push_back(grouped[i]);
    }
    const auto groupFor = [&](const Body* a, const Body* b) -> StepJobs::Group& {
        const Body* const pushed = a && a->IsDynamic() ? a : b;
        return groups[size_t(groupOf[size_t(together.Find(pushed->m_solverSlot))])];
    };
    const auto slotIn = [&](StepJobs::Group& group, Body* body) {
        if (!body)
            return hk::solver::SolverConstraint::kFixedBody;
        if (body->IsDynamic())
            return slotInGroup[size_t(body->m_solverSlot)];
        auto at = std::find(group.others.begin(), group.others.end(), body);
        if (at == group.others.end())
            at = group.others.insert(at, body);
        return int(group.bodies.size() + size_t(at - group.others.begin()));
    };
    for (Constraint* constraint : constraints) {
        StepJobs::Group& group = groupFor(constraint->BodyA(), constraint->BodyB());
        hk::solver::SolverConstraint& entry = group.constraints.emplace_back();
        entry.bodyA = slotIn(group, constraint->BodyA());
        entry.bodyB = slotIn(group, constraint->BodyB());
        entry.instance = constraint;
        entry.isLate = constraint->GetPriority() > Constraint::Priority::Psi;
        entry.build = [constraint](const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream) {
            constraint->AddRows(info, stream);
        };
    }
    for (ContactPair* pair : contacts) {
        Body *const a = pair->BodyA(), *const b = pair->BodyB();
        StepJobs::Group& group = groupFor(a, b);
        group.contacts.push_back(pair);
        hk::solver::SolverConstraint& entry = group.constraints.emplace_back(pair->MakeSolverConstraint());
        entry.bodyA = slotIn(group, a->IsStatic() ? nullptr : a);
        entry.bodyB = slotIn(group, b->IsStatic() ? nullptr : b);
    }
    for (StepJobs::Group& group : groups)
        jobs.AddGroup(std::move(group), [this](Body& body, const hk::Motion& motion) {
            m_continuous->RecordWay(body, motion);
            hk::copyPoseTo(motion, body);
            hk::copyVelocitiesTo(motion, body);
        });
}

// The actions first (what they queue runs before anything moves), then the bodies: those under constraints
// together with them, every other awake one on its own.
// NOTE: the console's post-integrate callbacks have no listeners in the game.
// @func 0x00945AD0 hkpSimulation::integrate
void World::Integrate(float dt)
{
    ApplyActions(dt);
    if (m_criticalLock == 0) {
        m_stepping = false;
        ExecutePendingOperations();
        m_stepping = true;
    }

    // (Times count from the start of the step.)
    const hk::StepInfo stepInfo{0.0f, dt, dt, 1.0f / dt};
    for (Body* body : m_bodies)
        body->m_stepStart = body->m_transform;
    m_continuous->BeginStep(stepInfo);
    m_solverInfo->setStep(stepInfo, {m_sideGravity.x, m_gravity, m_sideGravity.z, 0.0f});
    const hk::Vector4 gravityStep = m_solverInfo->gravityStep;

    StepJobs jobs(*m_solverInfo, stepInfo);
    std::vector<Body*> grouped;
    AddSolverGroups(jobs, grouped);
    const auto moveAlone = [&](Body& body) {
        hk::Motion motion = hk::motionOf(body);
        hk::Motion* const motions[1] = {&motion};
        hk::RigidMotionUtil::applyForcesAndStep(*m_solverInfo, stepInfo, gravityStep, motions, 1);
        m_continuous->RecordWay(body, motion);
        hk::copyPoseTo(motion, body);
        hk::copyVelocitiesTo(motion, body);
    };
    // The groups look at the keyframed bodies as they are before the step, so those move last.
    std::vector<Body*> alone, keyframed;
    for (Body* body : m_bodies)
        if (!body->IsStatic() && body->m_active && body->m_solverSlot < 0)
            (body->IsKeyframed() ? keyframed : alone).push_back(body);
    constexpr int kBodiesPerJob = 32;
    jobs.AddRange(int(alone.size()), kBodiesPerJob, [&](int first, int last) {
        for (int i = first; i < last; ++i)
            moveAlone(*alone[size_t(i)]);
    });
    jobs.Run();
    for (Body* body : keyframed)
        moveAlone(*body);
    for (Body* body : grouped)
        body->m_solverSlot = -1;
}

// NOTE: the console's collision agents go island by island, and look at the pairs at the end of the step, for the
// next one; done at its start this takes in what the game did in between. Its check for torn constraints and its
// world listeners, which the game has none of, are left out.
// @func 0x00945718 hkpSimulation::collide
// @func 0x00946460 hkpSimulation::collideInternal (NOTE: name from its place in the interface)
void World::Collide(float dt)
{
    // Referenced copies: listeners may take bodies out of the world.
    const std::vector<Body*> bodies = m_bodies;
    for (Body* body : bodies)
        body->AddReference();
    const uint32_t update = ++m_contacts->updateCount;
    std::vector<ContactPair*> pairs;
    for (Body* body : bodies)
        FindPairs(*body, false, pairs);
    UpdatePairs(pairs, dt);
    // Pairs of bodies that rest stay as they are; others were near enough to be looked at, or are over.
    std::vector<ContactPair*> over;
    for (const auto& pair : m_contacts->Pairs())
        if (pair->lastUpdate != update && (IsMoving(*pair->BodyA()) || IsMoving(*pair->BodyB())))
            over.push_back(pair.get());
    DropPairs(over);
    m_contacts->EmptyBin();
    for (Body* body : bodies)
        body->RemoveReference();
}

void World::FindPairs(Body& a, bool allPartners, std::vector<ContactPair*>& pairs)
{
    if (a.m_shape.kind == ShapeKind::None || a.m_world != this)
        return;
    const float tolerance = m_cinfo->m_collisionTolerance;
    ape::Aabb box = a.WorldBounds();
    box.min = VSub(box.min, V(tolerance, tolerance, tolerance));
    box.max = VAdd(box.max, V(tolerance, tolerance, tolerance));
    uint64_t last = allPartners ? 0 : m_broadPhase->OrderOf(a);
    while (WorldObject* const near = m_broadPhase->NextPartner(a, last)) {
        Body* const b = near->AsBody();
        if (!b || b->m_shape.kind == ShapeKind::None)
            continue;
        if (!QualitiesMeet(a, *b))   // (the listeners hear of two that nobody can push; the solver leaves them alone)
            continue;
        if (!allPartners && !IsMoving(a) && !IsMoving(*b))
            continue;
        if (!ape::AabbOverlaps(box, b->WorldBounds()) || !PairAccepts(a, *b))
            continue;
        ContactPair& pair = m_contacts->FindOrMake(a, *b);
        if (pair.lastUpdate == m_contacts->updateCount)
            continue;   // found from the other side
        pair.lastUpdate = m_contacts->updateCount;
        pairs.push_back(&pair);
    }
}

// The points of different pairs have nothing in common, so that part is spread over the threads; the listeners
// then hear of them one after the other.
// @func 0x0095C250 hkpMultiThreadedSimulation agent job (NOTE: name from its timer, "TtNarrowPhase")
void World::UpdatePairs(const std::vector<ContactPair*>& pairs, float dt)
{
    for (const ContactPair* pair : pairs) {   // made when first asked for
        pair->BodyA()->ContactShape();
        pair->BodyB()->ContactShape();
    }
    constexpr int kPairsPerJob = 16;
    StepJobs jobs;
    jobs.AddRange(int(pairs.size()), kPairsPerJob, [&](int first, int last) {
        for (int i = first; i < last; ++i)
            m_contacts->Update(*pairs[size_t(i)]);
    });
    jobs.Run();
    for (ContactPair* pair : pairs)
        if (!pair->isOver)
            MeetPair(*pair, dt);
}

void World::DropPairs(const std::vector<ContactPair*>& pairs)
{
    for (ContactPair* pair : pairs) {
        if (pair->isOver)
            continue;   // a listener took one of its bodies away
        m_continuous->RemoveEventsOfPair(*pair->BodyA(), *pair->BodyB());
        m_contacts->Remove(*pair);
        EndContact(*pair);
    }
}

// @func 0x00962480 hkpWorldAgentUtil::removeAgentAndItsToiEvents
void World::DropCollisionBetween(Body* a, Body* b)
{
    ContactPair* const pair = a && b && a->m_world == this && b->m_world == this ? m_contacts->Find(*a, *b) : nullptr;
    if (!pair)
        return;
    for (const Body* body : {a, b})
        if (body->m_island)
            IslandsOf(*this).RequestSplitCheck(body->m_island);
    DropPairs({pair});
    if (!m_stepping)
        m_contacts->EmptyBin();
}

void World::RefilterContacts(Body* body)
{
    std::vector<std::pair<Body*, Body*>> refused;
    const auto check = [&](const ContactPair& pair) {
        if (!PairAccepts(*pair.BodyA(), *pair.BodyB()))
            refused.emplace_back(pair.BodyA(), pair.BodyB());
    };
    if (body) {
        for (const ContactPair* pair : body->m_contactPairs)
            check(*pair);
    } else {
        for (const auto& pair : m_contacts->Pairs())
            check(*pair);
    }
    for (const auto& [a, b] : refused)
        DropCollisionBetween(a, b);
}

// @func 0x009482D0 hkpSimulation::collideEntitiesDiscrete
void World::CollideEntities(const std::vector<Body*>& bodies)
{
    for (Body* body : bodies)
        if (body->m_world == this)
            body->BoundsChanged();
    const uint32_t update = ++m_contacts->updateCount;
    std::vector<ContactPair*> pairs, over;
    for (Body* body : bodies)
        FindPairs(*body, true, pairs);
    UpdatePairs(pairs, m_lastDeltaTime);
    for (const Body* body : bodies)
        for (ContactPair* pair : body->m_contactPairs)
            if (pair->lastUpdate != update && std::find(over.begin(), over.end(), pair) == over.end())
                over.push_back(pair);
    DropPairs(over);
    if (!m_stepping)
        m_contacts->EmptyBin();
}

// NOTE: the console takes a body back along its last stretch, which may begin at an impact.
// @func 0x00947510 hkpSimulation::reintegrateAndRecollideEntities
void World::ReintegrateAndRecollide(const std::vector<Body*>& bodies, uint32_t stages)
{
    if (stages & kReintegrate) {
        const float dt = m_lastDeltaTime;
        const hk::StepInfo stepInfo{0.0f, dt, dt, 1.0f / dt};
        for (Body* body : bodies) {
            if (body->m_world != this || body->IsStatic())
                continue;
            body->m_transform = body->m_stepStart;
            hk::Motion motion = hk::motionOf(*body);
            hk::Motion* const motions[1] = {&motion};
            hk::RigidMotionUtil::step(stepInfo, motions, 1);
            hk::copyPoseTo(motion, *body);
        }
    }
    if (stages & kBroadPhase)
        for (Body* body : bodies)
            body->BoundsChanged();
    if (stages & kNarrowPhase)
        CollideEntities(bodies);
}

// The step with worker threads: this thread takes part in the jobs and finishes the step
// once they are done.
// @func 0x0092F0C8 hkpWorld::stepMultithreaded
void World::Step(float dt)
{
    if (dt <= 0.0f)
        return;
    if (m_memoryWatchDog) {
        hk::WorldMemoryUtil::checkHeapBeforeStep(*this, *m_memoryWatchDog);
        hk::WorldMemoryUtil::watchSolverMemory(*this, *m_memoryWatchDog);
    }
    m_stepping = true;
    m_lastDeltaTime = dt;
    RefilterObjects();

    Collide(dt);
    Integrate(dt);

    // Constraints pull their pivots together before the contacts push.
    if (m_constraintMethod == ConstraintMethod::Direct)
        for (Constraint* constraint : m_constraints)
            constraint->Solve(dt);

    m_broadPhase->Optimize(dt);
    m_continuous->Collide();
    m_continuous->AdvanceTime();
    m_continuous->EndStep();
    m_contacts->EmptyBin();

    UpdateSleeping(dt);

    // Phantoms report what entered and left them (a copy: listeners may
    // remove phantoms from the world).
    std::vector<Phantom*> phantoms = m_phantoms;
    for (Phantom* phantom : phantoms) {
        if (phantom->m_world != this)
            continue;
        phantom->AddReference();
        phantom->UpdateOverlaps(*this);
        phantom->RemoveReference();
    }

    m_currentTime += dt;
    m_currentPsiTime = m_currentTime;
    m_stepping = false;
    if (m_criticalLock == 0)
        ExecutePendingOperations();
    // Listeners may come and go in the callbacks: one that left has an empty
    // slot, a new one is at the end and waits for the next step.
    const size_t listenerCount = hk::worldPostSimulationListeners(this).size();
    for (size_t i = 0; i < listenerCount; ++i)
        if (hk::WorldPostSimulationListener* listener = hk::worldPostSimulationListeners(this)[i])
            listener->postSimulationCallback(this);
    hk::compactWorldListeners(this);
}

// Sleeping, island by island (hkpSimulationIsland): each body tracks how long it
// has been slow; an island deactivates only when all of its bodies have rested
// long enough, and one awake body wakes its whole island.
void World::UpdateSleeping(float dt)
{
    for (Body* body : m_bodies) {
        if (!body->IsDynamic() || !body->m_active)
            continue;
        const float speedSq = Dot(body->m_linearVelocity, body->m_linearVelocity) +
                              Dot(body->m_angularVelocity, body->m_angularVelocity);
        if (speedSq < kSleepSpeed * kSleepSpeed)
            body->m_sleepTime += dt;
        else
            body->m_sleepTime = 0.0f;
    }
    IslandManager& islands = IslandsOf(*this);
    islands.Update(IslandEdges());
    for (const auto& island : islands.Islands()) {
        const std::vector<Body*>& entities = island->Entities();
        islands.RequestActivity(island.get(), std::any_of(entities.begin(), entities.end(), [](const Body* body) {
                                    return body->m_active && body->m_sleepTime < kSleepDelay;
                                }));
    }
    islands.CleanUpDirtyIslands();
}

void World::UnlockCriticalOperations()
{
    if (--m_criticalLock == 0 && !m_stepping)
        ExecutePendingOperations();
}

// @func 0x0092D5E4 hkpWorld::queueOperation
// @func 0x00967A18 hkpWorldOperationQueue::queueOperation (the queue the world forwards to;
// the console copies the operation record and references the objects it names, the port
// keeps a closure)
void World::QueueOperation(std::function<void()> operation)
{
    m_pendingOperations.push_back(std::move(operation));
}

// @func 0x0092D6E4 hkpWorld::internal_executePendingOperations
void World::ExecutePendingOperations()
{
    if (m_executingPending)
        return;   // the pass under way takes them up
    m_executingPending = true;
    RunQueuedOperations();
    m_executingPending = false;
}

// What an operation queues runs right after it, ahead of the ones that were waiting.
// The islands to be merged come first, in an order that does not depend on who asked for it.
// NOTE: the console switches over the kind of each operation record; here an operation is a closure.
// @func 0x00969658 hkpWorldOperationQueue::executeAllPending
// @func 0x00968D50 hkAlgorithm::quickSortRecursive<hkWorldOperation::BiggestOperation> (the merges)
void World::RunQueuedOperations()
{
    std::vector<std::pair<Body*, Body*>> merges;
    merges.swap(m_pendingIslandMerges);
    std::sort(merges.begin(), merges.end(), [](const auto& x, const auto& y) {
        return x.first->uid != y.first->uid ? x.first->uid < y.first->uid : x.second->uid < y.second->uid;
    });
    for (const auto& [a, b] : merges) {
        IslandsOf(*this).MergeIslands(a, b);   // (nothing for bodies that have left since)
        a->RemoveReference();
        b->RemoveReference();
    }
    std::vector<std::function<void()>> operations;
    operations.swap(m_pendingOperations);
    for (std::function<void()>& operation : operations) {
        operation();
        if (HasPendingOperations())
            RunQueuedOperations();
    }
}

void World::QueueBodyOperation(Body* body, int priority, std::function<void(Body& body)> operation)
{
    body->AddReference();
    m_pendingBodyOperations.push_back({body, priority, std::move(operation)});
}

// Operations that the operations queue themselves run in the next round.
// @func 0x0092D718 hkpWorld::internal_executePendingBodyOperations
// @func 0x00968990 hkpWorldOperationQueue::executeAllPendingBodyOperations
// @func 0x00968218 hkAlgorithm::quickSortRecursive<hkpBodyOperationEntry>
void World::ExecutePendingBodyOperations()
{
    std::lock_guard<std::recursive_mutex> guard(m_worldLock);
    while (!m_pendingBodyOperations.empty()) {
        std::vector<PendingBodyOperation> operations;
        operations.swap(m_pendingBodyOperations);
        std::stable_sort(operations.begin(), operations.end(),
                         [](const PendingBodyOperation& a, const PendingBodyOperation& b) {
                             return a.body->uid != b.body->uid ? a.body->uid < b.body->uid : a.priority > b.priority;
                         });
        for (PendingBodyOperation& operation : operations)
            operation.run(*operation.body);
        for (PendingBodyOperation& operation : operations)
            operation.body->RemoveReference();
    }
}

// @func 0x0092D5A8 hkpWorld::lock
void World::Lock()
{
    m_worldLock.lock();
    ++m_lockCount;
}

// @func 0x0092D578 hkpWorld::unlock
void World::Unlock()
{
    --m_lockCount;
    m_worldLock.unlock();
}

int World::ContactsOf(const Body& body, std::vector<BodyContact>& out) const
{
    if (body.m_world != this || body.m_shape.kind == ShapeKind::None)
        return 0;
    int count = 0;
    const ape::Aabb bounds = body.WorldBounds();
    for (WorldObject* object : m_broadPhase->NearBox(bounds)) {
        Body* const other = object->AsBody();
        if (!other || other == &body || other->m_shape.kind == ShapeKind::None)
            continue;
        if (!PairAccepts(body, *other))
            continue;
        BodyContact contact;
        contact.other = other;
        // ShapesOverlap's normal points from its second shape to its first.
        if (ape::AabbOverlaps(bounds, other->WorldBounds())
            && ShapesOverlap(body.m_shape, body.m_transform, other->m_shape, other->m_transform, &contact.normal,
                             &contact.depth)) {
            contact.position = VSub(body.CenterOfMass(), Scale(contact.normal, body.m_shape.BoundingRadius()));
            out.push_back(contact);
            ++count;
            continue;
        }
        constexpr float kResting = 0.02f;
        const ContactPair* const pair = m_contacts->Find(body, *other);
        ClosestPoint point;
        if (!pair || !pair->isTouching
            || !FindClosestPoint(body.m_shape, body.m_transform, other->m_shape, other->m_transform, kResting, point))
            continue;
        contact.normal = point.normal;
        contact.position = point.position;
        out.push_back(contact);
        ++count;
    }
    return count;
}

bool World::CastRayClosest(const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo, RayResult& out) const
{
    RayResult hit;
    int count = CastRayAll(from, to, filterInfo, &hit, 1);
    out = count ? hit : RayResult{};
    return count != 0;
}

int World::CastRayAll(const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo, RayResult* out,
                      int maxHits) const
{
    if (maxHits <= 0)
        return 0;
    std::vector<RayResult> hits;
    ape::Aabb rayBox{ V(std::min(from.x, to.x), std::min(from.y, to.y), std::min(from.z, to.z)),
                      V(std::max(from.x, to.x), std::max(from.y, to.y), std::max(from.z, to.z)) };
    for (WorldObject* object : m_broadPhase->NearSegment(from, to)) {
        Body* const body = object->AsBody();
        if (!body || (filterInfo && !FilterAccepts(filterInfo, body->FilterInfo())))
            continue;
        if (!ape::AabbOverlaps(rayBox, body->WorldBounds()))
            continue;
        RayResult hit;
        if (RayShape(from, to, body->GetShape(), body->Transform(), hit.fraction, hit.normal)) {
            hit.object = body;
            hits.push_back(hit);
        }
    }
    std::sort(hits.begin(), hits.end(), [](const RayResult& a, const RayResult& b) { return a.fraction < b.fraction; });
    int count = std::min((int)hits.size(), maxHits);
    std::copy(hits.begin(), hits.begin() + count, out);
    return count;
}

void World::QueryAabb(const ape::Aabb& box, bool includePhantoms, std::vector<WorldObject*>& out) const
{
    std::vector<WorldObject*> phantoms;   // these go last
    for (WorldObject* object : m_broadPhase->NearBox(box)) {
        const bool isPhantom = object->AsPhantom() != nullptr;
        if ((!isPhantom || includePhantoms) && ape::AabbOverlaps(box, object->WorldBounds()))
            (isPhantom ? phantoms : out).push_back(object);
    }
    out.insert(out.end(), phantoms.begin(), phantoms.end());
}

namespace {

ShapeSweep StraightSweep(const ape::Matrix34& from, const ape::Vec3& to)
{
    ShapeSweep sweep;
    sweep.travel = VSub(to, from.translation);
    sweep.frameAt = [from, travel = sweep.travel](float fraction) {
        ape::Matrix34 frame = from;
        frame.translation = VAdd(from.translation, Scale(travel, fraction));
        return frame;
    };
    return sweep;
}

ShapeSweep Standing(const ape::Matrix34& frame)
{
    ShapeSweep sweep;
    sweep.frameAt = [frame](float) { return frame; };
    return sweep;
}

// A cast stops at the first touch. What it touches from the start only counts when it goes
// further into it (hkpWorld::linearCast): a body on the ground can move along it or leave it.
ImpactSettings CastSettings()
{
    ImpactSettings settings;
    settings.minExtraDepth = 1e-4f;
    return settings;
}

} // namespace

float World::LinearCast(const Body& body, const ape::Matrix34& from, const ape::Vec3& to, float minMass,
                        ape::Vec3* normal, Body** met, const std::vector<Body*>* passed) const
{
    const Shape& shape = body.GetShape();
    if (shape.kind == ShapeKind::None)
        return 1.0f;

    ape::Matrix34 target = from;
    target.translation = V(to.x, to.y, to.z);
    const std::vector<WorldObject*> nearby = m_broadPhase->NearBox(BoxAround(shape.WorldBounds(from), shape.WorldBounds(target)));
    // The first body in the way sets how far it gets.
    const ShapeSweep sweep = StraightSweep(from, to);
    const auto blocks = [&](WorldObject* object) -> Body* {
        Body* const other = object->AsBody();
        if (!other || other == &body || other->GetShape().kind == ShapeKind::None || !PairAccepts(body, *other)
            || (other->IsDynamic() && other->Mass() < minMass)
            || (passed && std::find(passed->begin(), passed->end(), other) != passed->end()))
            return nullptr;
        return other;
    };
    const auto freeWay = [&](const ImpactSettings& settings) {
        float free = 1.0f;
        for (WorldObject* object : nearby) {
            ShapeImpact impact;
            Body* const other = blocks(object);
            if (other && FindImpact(shape, sweep, other->GetShape(), Standing(other->Transform()), settings, impact)
                && impact.fraction < free) {
                free = impact.fraction;
                if (normal)
                    *normal = impact.point.normal;
                if (met)
                    *met = other;
            }
        }
        return free;
    };
    ImpactSettings settings = CastSettings();
    const float free = freeWay(settings);
    if (free > 0.0f)
        return free;

    // Held from the start. A body that rests a little inside the floor meets the edges of the floor's next
    // triangles, and of the next floor, as if they stood in its way: they don't if it gets no deeper there.
    constexpr float kDeepestRest = 0.02f;
    for (WorldObject* object : nearby) {
        ClosestPoint point;
        const Body* const other = blocks(object);
        if (other && FindClosestPoint(shape, from, other->GetShape(), other->Transform(), 0.0f, point))
            settings.startDepth = std::min(settings.startDepth, std::max(point.distance, -kDeepestRest));
    }
    return settings.startDepth < 0.0f ? freeWay(settings) : free;
}

static bool CastShapeAgainstBody(const Shape& shape, const ape::Matrix34& from, const ape::Vec3& to, Body& body,
                                 ShapeCastResult& hit)
{
    if (shape.kind == ShapeKind::None || body.GetShape().kind == ShapeKind::None)
        return false;
    const ShapeSweep sweep = StraightSweep(from, to);
    // The swept bounds: the shape's bounds at both ends.
    const ape::Aabb swept = BoxAround(shape.WorldBounds(from), shape.WorldBounds(sweep.frameAt(1.0f)));
    if (!ape::AabbOverlaps(swept, body.WorldBounds()))
        return false;
    ShapeImpact impact;
    if (!FindImpact(shape, sweep, body.GetShape(), Standing(body.Transform()), CastSettings(), impact))
        return false;
    hit.fraction = impact.fraction;
    hit.object = &body;
    hit.normal = impact.point.normal;
    // Shapes that touch from the start meet where they are deepest in each other.
    if (impact.fraction <= 0.0f)
        ShapesOverlap(shape, from, body.GetShape(), body.Transform(), &hit.normal, nullptr);
    const ape::Matrix34 frame = sweep.frameAt(impact.fraction);
    const ape::Vec3 centre = shape.hasOffset
                               ? TransformPoint(Concatenate(shape.offset, frame), V(0.0f, 0.0f, 0.0f))
                               : frame.translation;
    hit.position = ClosestPointOnShape(body.GetShape(), body.Transform(), centre);
    return true;
}

// Whether the shape is in the body from the start; `hit` is where it is deepest.
static bool TouchesAtStart(const Shape& shape, const ape::Matrix34& from, Body& body, ShapeCastResult& hit)
{
    ClosestPoint point;
    if (body.GetShape().kind == ShapeKind::None
        || !FindClosestPoint(shape, from, body.GetShape(), body.Transform(), 0.0f, point))
        return false;
    hit.fraction = 0.0f;
    hit.object = &body;
    hit.normal = point.normal;
    hit.position = point.position;
    return true;
}

int World::CastShapeAll(const Shape& shape, const ape::Matrix34& from, const ape::Vec3& to, uint32_t filterInfo,
                        const WorldObject* ignore, std::vector<ShapeCastResult>& out, bool withStart) const
{
    out.clear();
    ape::Matrix34 target = from;
    target.translation = V(to.x, to.y, to.z);
    for (WorldObject* object : m_broadPhase->NearBox(BoxAround(shape.WorldBounds(from), shape.WorldBounds(target)))) {
        Body* const body = object->AsBody();
        ShapeCastResult hit;
        if (body && body != ignore && (!filterInfo || FilterAccepts(filterInfo, body->FilterInfo()))
            && ((withStart && TouchesAtStart(shape, from, *body, hit)) || CastShapeAgainstBody(shape, from, to, *body, hit)))
            out.push_back(hit);
    }
    std::sort(out.begin(), out.end(),
              [](const ShapeCastResult& a, const ShapeCastResult& b) { return a.fraction < b.fraction; });
    return (int)out.size();
}

// NOTE: the console's narrow phase counts shapes as penetrating once they come within
// half the world's collision tolerance; the port asks for a real overlap.
// @func 0x0092F588 hkpWorld::getPenetrations
void World::GetPenetrations(const WorldObject& object,
                            const std::function<bool(WorldObject& other)>& onPenetration) const
{
    const auto frameOf = [](const WorldObject& o) {
        WorldObject& any = const_cast<WorldObject&>(o);
        return any.AsBody() ? any.AsBody()->Transform() : any.AsPhantom()->Transform();
    };
    const ape::Matrix34 frame = frameOf(object);
    const ape::Aabb bounds = object.WorldBounds();
    std::vector<WorldObject*> candidates;
    QueryAabb(bounds, true, candidates);
    for (WorldObject* other : candidates) {
        // (AABB phantoms have no shape and never collide.)
        if (other == &object || other->GetShape().kind == ShapeKind::None || !PairAccepts(object, *other))
            continue;
        if (ShapesOverlap(object.GetShape(), frame, other->GetShape(), frameOf(*other)) && !onPenetration(*other))
            return;
    }
}

void World::RegisterNamedBody(Body* body)
{
    if (!body)
        return;
    body->AddReference();
    m_namedBodies.push_back(body);
}

// @func 0x0034654C World::FindNamedBody
// NOTE: the console asks each physics system of the level in turn for a
// rigid body of that name, upper and lower case alike (the data often differ
// from the definitions there); an empty name finds nothing.
Body* World::FindNamedBody(const char* name) const
{
    if (!name || !name[0])
        return nullptr;
    for (Body* body : m_namedBodies)
        if (crt::StrCaseCmp(body->Name(), name) == 0)
            return body;
    return nullptr;
}

// @func 0x00346604 World::AddFrameBody
// NOTE: the console appends every time; StepFrame empties the list. The PC
// list keeps each body once.
void World::AddFrameBody(Body* body)
{
    if (body && std::find(m_frameBodies.begin(), m_frameBodies.end(), body) == m_frameBodies.end())
        m_frameBodies.push_back(body);
}

// @func 0x00346698 World::RemoveFrameBody
// Takes the first entry of `body` off the list (the last entry fills its
// place).
void World::RemoveFrameBody(Body* body)
{
    if (!body)
        return;
    auto it = std::find(m_frameBodies.begin(), m_frameBodies.end(), body);
    if (it == m_frameBodies.end())
        return;
    *it = m_frameBodies.back();
    m_frameBodies.pop_back();
}

// @func 0x00345EB8 World::StepFrame
// The push handling is off while Havok.Default.EnableCharacterPush is set.
// NOTE: the character test is hkpMotion type 7 (MOTION_CHARACTER)
// on the console; here a character body is one on the frame list.
void World::StepFrame(float dt)
{
    constexpr float kMinStep = 1e-5f;
    constexpr float kMaxSubStep = 1.0f / 15.0f;
    if (dt >= kMinStep) {
        std::vector<BodyContact> contacts;
        const bool pushAllowed = components::g_havokEnableCharacterPush.Get();
        for (Body* body : pushAllowed ? std::vector<Body*>() : m_frameBodies) {
            contacts.clear();
            ContactsOf(*body, contacts);
            for (const BodyContact& contact : contacts) {
                Body* other = contact.other;
                if (std::find(m_frameBodies.begin(), m_frameBodies.end(), other) == m_frameBodies.end())
                    continue;
                const ape::Vec3 toOther = VSub(other->Position(), body->Position());
                ape::Vec3 velocity = body->LinearVelocity();
                if (Dot(velocity, toOther) < 0.0f)
                    continue;   // moving away from the other character
                velocity = VSub(velocity, Scale(contact.normal, Dot(velocity, contact.normal)));
                body->SetLinearVelocity(velocity);
            }
        }

        // Equal sub-steps: the count rounds up, the step gets a little slack
        // so the last one is not a sliver.
        const float exact = dt / kMaxSubStep;
        int count = static_cast<int>(exact);
        if (exact - static_cast<float>(count) > kMinStep)
            ++count;
        if (count < 1)
            count = 1;
        const float subStep = dt / static_cast<float>(count) + kMinStep;
        for (float left = dt; left > 0.0f; left -= subStep)
            Step(std::min(subStep, left));
    }
    m_frameBodies.clear();
}

// @func 0x00346734 World::QueueRayCast
void World::QueueRayCast(const ape::Vec3& from, const ape::Vec3& to, bool shapeCollectionFilter, uint32_t filterInfo,
                         uint32_t userData, RayResult* results, int capacity, bool firstHitOnly)
{
    QueuedRayCast cast;
    cast.from = from;
    cast.to = to;
    cast.shapeCollectionFilter = shapeCollectionFilter;
    cast.filterInfo = filterInfo;
    cast.userData = userData;
    cast.results = results;
    cast.capacity = capacity;
    cast.firstHitOnly = firstHitOnly;
    m_rayQueue.push_back(cast);
}

// @func 0x0034688C World::RunQueuedRayCasts
// The batch goes to the level's Havok job queue as ray-cast jobs of up to 64
// commands each, which the job thread pool works off; the call waits for them.
// Outside a level (no queue) the casts run on the calling thread.
void World::RunQueuedRayCasts()
{
    // These casts go through the port's own world query, so they get a job type of
    // their own; hkpRayCastQueryJob's (3) takes the hkp-level commands.
    constexpr int kRayCastJobType = hk::JobQueue::kMaxJobTypes - 1;
    constexpr int kCommandsPerJob = 64;
    struct RayCastJob {
        const World* world;
        const QueuedRayCast* commands;
        int numCommands;
    };
    static_assert(sizeof(RayCastJob) <= sizeof(hk::JobQueueEntry::data), "ray cast job too big");

    static constexpr auto runCommands = [](const World& world, const QueuedRayCast* commands, int count) {
        for (int c = 0; c < count; ++c) {
            const QueuedRayCast& cast = commands[c];
            if (!cast.results || cast.capacity <= 0)
                continue;
            for (int i = 0; i < cast.capacity; ++i)
                cast.results[i] = RayResult{};
            const int limit = cast.firstHitOnly ? 1 : cast.capacity;
            world.CastRayAll(cast.from, cast.to, cast.filterInfo, cast.results, limit);
        }
    };

    hk::JobQueue* queue = sly::GetHavokJobQueue();
    hk::CpuJobThreadPool* pool = sly::GetHavokJobThreadPool();
    if (!queue || !pool) {
        runCommands(*this, m_rayQueue.data(), int(m_rayQueue.size()));
        m_rayQueue.clear();
        return;
    }

    static const hk::JobQueue::ProcessJobFunc kProcessFuncs[] = {
        [](hk::JobQueue&, hk::JobQueueEntry& entry) {
            RayCastJob job;
            std::memcpy(&job, entry.data, sizeof(job));
            runCommands(*job.world, job.commands, job.numCommands);
            return hk::JobQueue::JobStatus::GotNextJob;
        },
    };
    hk::JobQueue::JobHandlerFuncs funcs;
    funcs.numProcessFuncs = 1;
    funcs.processFuncs = const_cast<hk::JobQueue::ProcessJobFunc*>(kProcessFuncs);
    queue->registerJobHandler(kRayCastJobType, funcs);

    const int total = int(m_rayQueue.size());
    for (int first = 0; first < total; first += kCommandsPerJob) {
        RayCastJob job{ this, m_rayQueue.data() + first, std::min(kCommandsPerJob, total - first) };
        hk::JobQueueEntry entry{};
        entry.jobType = std::uint8_t(kRayCastJobType);
        entry.jobSubType = 0;
        std::memcpy(entry.data, &job, sizeof(job));
        queue->addJob(entry, hk::JobQueue::JobPriority::High);
    }
    if (total > 0) {
        pool->processAllJobs(queue);
        pool->waitForCompletion();
    }
    m_rayQueue.clear();
}

// @func 0x003557B8 CollisionLayerFromName
// NOTE: the layer names behind the hashes are not known.
uint32_t CollisionLayerFromName(uint32_t nameHash)
{
    static constexpr uint32_t kLayerNames[] = {
        ape::NameHash("Debug"), ape::NameHash("static"), ape::NameHash("Fixed"), ape::NameHash("Keyframed"), ape::NameHash("Dynamic"), ape::NameHash("Debris"), ape::NameHash("Projectile"), ape::NameHash("ProjDetect"),
        ape::NameHash("Player"), ape::NameHash("Enemy"), 0x0A210FE7, ape::NameHash("CombatNPC"), ape::NameHash("PlyVehicle"), 0x4D0D4D5E, 0xD0F5D7B2, 0x16E57A97,
        ape::NameHash("Camera"), ape::NameHash("TriggerPly"), ape::NameHash("TriggerEnemy"), 0x8CC1BC14, ape::NameHash("TriggerChar"), ape::NameHash("TriggerObj"), ape::NameHash("TriggerAll"), ape::NameHash("Invisible"),
        ape::NameHash("Water"), 0x05C3A339, ape::NameHash("Disabled"), 0x6A3FDA1F, ape::NameHash("PushBlock"),
    };
    constexpr uint32_t kDefaultLayer = 23;
    for (uint32_t layer = 0; layer < sizeof(kLayerNames) / sizeof(kLayerNames[0]); ++layer)
        if (kLayerNames[layer] == nameHash)
            return layer;
    return kDefaultLayer;
}

World* CurrentWorld() { return g_world; }

void World::SetBroadPhaseBox(const ape::Aabb& box)
{
    m_cinfo->m_broadPhaseWorldAabbMin = {box.min.x, box.min.y, box.min.z, 0.0f};
    m_cinfo->m_broadPhaseWorldAabbMax = {box.max.x, box.max.y, box.max.z, 0.0f};
}

World& EnsureWorld()
{
    if (!g_world)
        g_world = new World();
    return *g_world;
}

World& EnsureWorld(const hk::WorldCinfo& info)
{
    if (!g_world)
        g_world = new World(info);
    return *g_world;
}

void DestroyWorld()
{
    delete g_world;
    g_world = nullptr;
}

} // namespace physics
} // namespace sly

namespace sly {
namespace physics {

void World::RefreshPhantom(Phantom* phantom)
{
    if (phantom && phantom->GetWorld() == this)
        phantom->UpdateOverlaps(*this);
}

} // namespace physics
} // namespace sly
