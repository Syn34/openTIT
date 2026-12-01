// openTIT - <Buoyancy> component (see BuoyancyComponent.h).
#include "sly/components/BuoyancyComponent.h"

#include "sly/components/ComponentHooks.h"
#include "sly/entity/PhysicsHooks.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"

namespace sly {
namespace components {

namespace {

// The description's angles are degrees, converted with the console's pi.
constexpr float kDegToRadCoarse = 3.1415f / 180.0f;

constexpr uint32_t kEntityTypeBit2 = 0x4u;

} // namespace

// @func 0x00256B60 BuoyancyComponent::BuoyancyComponent
BuoyancyComponent::BuoyancyComponent(const BuoyancyComponentDesc* desc)
    : EntityComponent(desc),
      maxDepth(desc->maxDepth),
      floatSpeed(desc->floatSpeed),
      sinkSpeed(desc->sinkSpeed),
      periodA(desc->value20),
      periodC(desc->value24),
      periodB(desc->value28),
      angle44(desc->value3C * kDegToRadCoarse),
      value48(desc->value40),
      angle4C(desc->value44 * kDegToRadCoarse),
      tiltSpeed(desc->tiltSpeed),
      value54(desc->value4C),
      maxRotation{desc->maxRotationX * kDegToRadCoarse, desc->maxRotationY * kDegToRadCoarse,
                  desc->maxRotationZ * kDegToRadCoarse, 0.0f},
      contactInterval(desc->contactInterval)
{
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0))
        contactScript = library->FindScript(desc->contactScript);
}

// @func 0x002AD2A4 BuoyancyComponent::~BuoyancyComponent
// @func 0x002AD438 BuoyancyComponent::~BuoyancyComponent (deleting)
// @func 0x002AD4CC BuoyancyComponent::~BuoyancyComponent (thunk, +0x18)
// @func 0x002AD480 BuoyancyComponent::~BuoyancyComponent (deleting thunk, +0x18)
BuoyancyComponent::~BuoyancyComponent()
{
    BuoyancyComponent::ResetState();
}

void* BuoyancyComponent::OwnerBody() const
{
    return owner ? static_cast<void*>(owner->GetRenderObject()) : nullptr;
}

// @func 0x002AD030 BuoyancyComponent::ResetState
void BuoyancyComponent::ResetState()
{
    contacts.Clear();
    contactCounts.Clear();
    previousContacts.Clear();
    restPoseFromNode = false;
    void* body = OwnerBody();
    if (!body || !entity::RigidBodyInWorld(body))
        return;
    tiltTarget = {};
    field_C0 = {};
    tiltVelocity = {};
    field_A0 = {};
    tilt = {};
    if (listening) {
        entity::RigidBodyRemoveContactListener(body, static_cast<entity::EntityInterface17C*>(this));
        listening = false;
    }
    RigidBodySetPositionAndRotation(body, restPosition, restRotation);
}

// @func 0x002AE7F8 BuoyancyComponent::OnOwnerSpawned
void BuoyancyComponent::OnOwnerSpawned(entity::Entity* newOwner)
{
    if (newOwner && (newOwner->typeBits[0] & kEntityTypeBit2))
        EntityTypeBit2MarkFloating(newOwner);
    contacts.Clear();
    contactCounts.Clear();
    previousContacts.Clear();

    if (void* ownBody = newOwner ? static_cast<void*>(newOwner->GetRenderObject()) : nullptr) {
        (void)ownBody;
        void* body = OwnerBody();
        entity::RigidBodyAddContactListener(body, static_cast<entity::EntityInterface17C*>(this));
        listening = true;
        RigidBodyClearHalf1FE(body);
        entity::RigidBodySetMotionType(body, entity::kMotionType_Keyframed);
        entity::RigidBodyClearHalfA6(body);
        // NOTE: the console also reads the body's construction info into a
        // local and does not use it.
        if (ape::world::ApeObj* object = newOwner->object) {
            const ape::Matrix34& world = object->GetWorld();
            restPosition = {world.translation.x, world.translation.y, world.translation.z, 0.0f};
            ape::QuatFromMatrix34(restRotation, world);
        }
        // Random phases for the three motion periods.
        if (periodA != 0.0f)
            phaseA = (1.0f / periodA) * ape::RandomUnit(ape::g_gameRandom);
        if (periodB != 0.0f)
            phaseB = (1.0f / periodB) * ape::RandomUnit(ape::g_gameRandom);
        if (periodC != 0.0f)
            phaseC = (1.0f / periodC) * ape::RandomUnit(ape::g_gameRandom);
    }

    // The first time the object has a render node, its pose there is the
    // rest pose. NOTE: the console reads the render node's matrix; the port
    // reads the object's world matrix right after updating it, which is the
    // matrix the node is fed with.
    ape::world::ApeObj* object = owner ? owner->object : nullptr;
    if (!restPoseFromNode && object) {
        object->UpdateWorld(false, false);
        if (object->GetRenderNode()) {
            restPoseFromNode = true;
            const ape::Matrix34& world = object->GetWorld();
            restPosition = {world.translation.x, world.translation.y, world.translation.z, 0.0f};
            ape::QuatFromMatrix34(restRotation, world);
            RenderNodeBoundsSetFlag20(object);
            field_140 = true;
        }
    }
}

namespace {

// The console's pi in the bobbing phases.
constexpr float kCoarsePi = 3.1415f;
// Always animated this close to the camera.
constexpr float kAlwaysAnimateDistance = 10.0f;
constexpr float kOffScreenMargin = 0.2f;
// Character collision layers: only bodies on them weigh the platform down.
constexpr uint32_t kLayerCharacterA = 8;
constexpr uint32_t kLayerCharacterB = 9;
constexpr uint32_t kScriptVarThis = 0x0027469Eu;   // "this"

// Rotation from Euler angles (x, y, z), built with the fast sine (0x0074D900).
ape::Vec4 QuatFromEuler(float x, float y, float z)
{
    const float cy = ape::FastCos(y * 0.5f), sy = ape::FastSin(y * 0.5f);
    const float cz = ape::FastCos(z * 0.5f), sz = ape::FastSin(z * 0.5f);
    const float cx = ape::FastCos(x * 0.5f), sx = ape::FastSin(x * 0.5f);
    return {sy * sz * cx + cy * cz * sx, cz * sy * cx + cy * sz * sx, cy * sz * cx - cz * sy * sx,
            cy * cz * cx - sy * sz * sx};
}

// Linear blend of two rotations along the shorter way, not renormalised
// (0x0074BD78).
ape::Vec4 QuatBlend(float t, const ape::Vec4& from, const ape::Vec4& to)
{
    ape::Vec4 target = to;
    if (from.x * to.x + from.y * to.y + from.z * to.z + from.w * to.w < 0.0f)
        target = {-to.x, -to.y, -to.z, -to.w};
    return {from.x + (target.x - from.x) * t, from.y + (target.y - from.y) * t, from.z + (target.z - from.z) * t,
            from.w + (target.w - from.w) * t};
}

// Inverse of a transform with orthonormal axes (0x007341E0).
ape::Matrix34 RigidInverse(const ape::Matrix34& m)
{
    ape::Matrix34 inv{};
    inv.xAxis = {m.xAxis.x, m.yAxis.x, m.zAxis.x, 0.0f};
    inv.yAxis = {m.xAxis.y, m.yAxis.y, m.zAxis.y, 0.0f};
    inv.zAxis = {m.xAxis.z, m.yAxis.z, m.zAxis.z, 0.0f};
    const ape::Vec3& t = m.translation;
    inv.translation = {-(t.x * inv.xAxis.x + t.y * inv.yAxis.x + t.z * inv.zAxis.x),
                       -(t.x * inv.xAxis.y + t.y * inv.yAxis.y + t.z * inv.zAxis.y),
                       -(t.x * inv.xAxis.z + t.y * inv.yAxis.z + t.z * inv.zAxis.z), 0.0f};
    return inv;
}

ape::Matrix34 PoseMatrix(const ape::Vec4& rotation, const ape::Vec3& position)
{
    ape::Matrix34 m{};
    ape::Matrix34FromQuat(m, rotation, position);
    return m;
}

// Advances a motion phase, wrapping after one period.
void AdvancePhase(float& phase, float frequency, float dt)
{
    if (frequency <= 0.0f)
        return;
    phase += dt;
    const float period = 1.0f / frequency;
    if (phase > period)
        phase -= period;
}

// The owner and its world object take the pose.
void ApplyPose(entity::Entity* owner, const ape::Matrix34& pose)
{
    owner->SetTransform(pose);
    owner->object->SetLocalTransform(pose);
}

} // namespace

// @func 0x002AD528 BuoyancyComponent::Update
void BuoyancyComponent::Update(float dt)
{
    ape::Vec3 position = restPosition;
    ape::Vec4 rotation = restRotation;
    ape::world::ApeObj* object = owner->object;
    const ape::Matrix34 previousLocal = object->GetLocal();

    // Only bodies on the character layers weigh the platform down. NOTE:
    // bodies that already left the world stay until their contact goes.
    if (contacts.Count() != 0) {
        for (uint32_t i = 0; i < contacts.Count();) {
            void* body = contacts[i];
            const uint32_t layer = entity::RigidBodyFilterInfo(body) & 0x1Fu;
            if (!entity::RigidBodyInWorld(body) || layer == kLayerCharacterA || layer == kLayerCharacterB) {
                ++i;
            } else {
                contacts.RemoveAtSwap(i);
                contactCounts.RemoveAtSwap(i);
            }
        }
        if (contacts.Count() != 0)
            loadTimer = 1.0f;
    }

    // A rest pose taken from the render node follows the node's own
    // animation.
    if (restPoseFromNode) {
        if (void* node = object->GetRenderNode()) {
            ape::Matrix34 local = object->GetLocal();
            local.translation = restPosition;
            object->SetLocalTransform(local);
            ape::Matrix34 animated{};
            RenderNodeAnimate(dt, node, animated);
            position = {animated.translation.x + position.x, animated.translation.y + position.y,
                        animated.translation.z + position.z, 0.0f};
            ape::QuatFromMatrix34(rotation, animated);
        }
    }

    previousContacts.Clear();
    {
        ape::Matrix34 local = object->GetLocal();
        local.translation = position;
        object->SetLocalTransform(local);
    }

    const float distance = owner->DistanceToCamera();
    float fade = loadTimer;
    void* ownBody = OwnerBody();
    const bool nearby = fade > 0.0f || distance <= kAlwaysAnimateDistance ||
                        (!owner->IsOffScreen(kOffScreenMargin) && (owner->flags & entity::kEnt_Suspended) == 0 &&
                         object->IsVisible());
    if (!nearby) {
        contacts.Clear();
        contactCounts.Clear();
    }
    if (!nearby || (fade <= 0.0f && distance > nearDistance + fadeDistance)) {
        // Out of reach: the rest pose, without listening to contacts.
        ApplyPose(owner, PoseMatrix(rotation, position));
        if (listening) {
            entity::RigidBodyRemoveContactListener(ownBody, static_cast<entity::EntityInterface17C*>(this));
            listening = false;
        }
        return;
    }

    loadTimer = fade - dt;
    // How far the motion has faded into the rest pose (0 when near).
    if (distance > nearDistance) {
        fade = (distance - nearDistance) / fadeDistance;
        if (listening) {
            entity::RigidBodyRemoveContactListener(ownBody, static_cast<entity::EntityInterface17C*>(this));
            listening = false;
        }
    } else {
        fade = 0.0f;
        if (!listening) {
            entity::RigidBodyAddContactListener(ownBody, static_cast<entity::EntityInterface17C*>(this));
            listening = true;
        }
    }
    object->MarkDirty();

    if (ownBody) {
        // Sinking under load, floating back up without.
        if (contacts.Count() == 0) {
            depth += floatSpeed * dt;
            if (depth > 0.0f)
                depth = 0.0f;
        } else {
            depth -= sinkSpeed * dt;
            if (depth < -maxDepth)
                depth = -maxDepth;
        }
        AdvancePhase(phaseA, periodA, dt);
        AdvancePhase(phaseB, periodB, dt);
        AdvancePhase(phaseC, periodC, dt);

        // The motion shrinks as the platform goes under.
        const float afloat = ape::Clamp((depth + maxDepth) / maxDepth, 0.0f, 1.0f);
        const float bob = ape::FastSin(phaseA * 2.0f * kCoarsePi * periodA) * value48 * afloat;
        const float roll = ape::FastSin(phaseC * 2.0f * kCoarsePi * periodC) * angle44 * afloat;
        const float pitch = ape::FastSin(phaseB * 2.0f * kCoarsePi * periodB) * angle4C * afloat;
        position.y += bob + depth;
        const ape::Matrix34 basePose = PoseMatrix(rotation, position);
        const ape::Matrix34 inversePrevious = RigidInverse(previousLocal);
        ape::Vec4 swayRotation{};
        const ape::Vec4 rollRotation = QuatFromEuler(roll, 0.0f, 0.0f);
        const ape::Vec4 pitchRotation = QuatFromEuler(0.0f, 0.0f, pitch);
        ape::QuatMul(swayRotation, rollRotation, pitchRotation);
        const ape::Matrix34 sway = PoseMatrix(swayRotation, {0.0f, 0.0f, 0.0f, 0.0f});

        // Tilt towards the average position of the bodies on the platform
        // (in its own frame), on a damped spring.
        tiltTarget = {0.0f, 0.0f, 0.0f, 0.0f};
        if (contacts.Count() != 0 && value54 > 0.0f && tiltSpeed > 0.0f) {
            float sumX = 0.0f;
            float sumZ = 0.0f;
            for (void* body : contacts) {
                const ape::Vec3 bodyPosition = entity::RigidBodyTransform(body).translation;
                ape::Vec3 offset = {bodyPosition.x - previousLocal.translation.x,
                                    bodyPosition.y - previousLocal.translation.y,
                                    bodyPosition.z - previousLocal.translation.z, 0.0f};
                ape::Matrix34InvRotateVectorInPlace(offset, previousLocal);
                sumX += offset.x;
                sumZ += offset.z;
            }
            const float inverseCount = 1.0f / float(contacts.Count());
            const float averageX = ape::Clamp(sumX * inverseCount, -value54, value54);
            const float averageZ = ape::Clamp(sumZ * inverseCount, -value54, value54);
            if (averageX != 0.0f)
                tiltTarget.x = maxRotation.x * (averageX * tiltSpeed / value54);
            if (averageZ != 0.0f)
                tiltTarget.z = maxRotation.z * (averageZ * tiltSpeed / value54);
        }
        const ape::Vec3 accel = {(tiltTarget.x - tilt.x) * tiltStiffness - tiltVelocity.x * tiltDamping,
                                 (tiltTarget.y - tilt.y) * tiltStiffness - tiltVelocity.y * tiltDamping,
                                 (tiltTarget.z - tilt.z) * tiltStiffness - tiltVelocity.z * tiltDamping, 0.0f};
        const ape::Vec3 oldVelocity = tiltVelocity;
        tiltVelocity = {accel.x * dt + oldVelocity.x, accel.y * dt + oldVelocity.y, accel.z * dt + oldVelocity.z,
                        0.0f};
        tilt = {(accel.x * 0.5f + oldVelocity.x) * dt + tilt.x, (accel.y * 0.5f + oldVelocity.y) * dt + tilt.y,
                (accel.z * 0.5f + oldVelocity.z) * dt + tilt.z, 0.0f};
        ape::Vec4 tiltRotation{};
        ape::QuatMul(tiltRotation, QuatFromEuler(0.0f, 0.0f, -tilt.x), QuatFromEuler(tilt.z, 0.0f, 0.0f));
        const ape::Matrix34 tiltMatrix = PoseMatrix(tiltRotation, {0.0f, 0.0f, 0.0f, 0.0f});

        ape::Matrix34 tilted{};
        ape::Matrix34MulRotation(tilted, tiltMatrix, sway);
        ape::Matrix34 pose{};
        ape::Matrix34MulRotation(pose, tilted, basePose);
        pose.translation = basePose.translation;

        // The entities of the bodies on the platform move with it.
        ape::Matrix34 delta{};
        ape::world::Matrix34Mul(delta, inversePrevious, pose);
        for (void* body : contacts) {
            previousContacts.PushBack(body);
            if (auto* rider = static_cast<entity::Entity*>(entity::RigidBodyOwner(body))) {
                ape::Matrix34 moved{};
                ape::world::Matrix34Mul(moved, rider->transform, delta);
                rider->SetTransform(moved);
            }
        }

        // Fading out: blend towards the rest pose.
        if (distance > nearDistance) {
            ape::Vec4 current{};
            ape::QuatFromMatrix34(current, pose);
            const ape::Vec4 blended = QuatBlend(fade, current, restRotation);
            ape::Vec3 blendedPosition{};
            ape::Vec3Lerp(fade, blendedPosition, pose.translation, restPosition);
            pose = PoseMatrix(blended, blendedPosition);
        }
        ApplyPose(owner, pose);
    }

    contacts.Clear();
    contactCounts.Clear();

    // A new body on the platform runs the contact script (with a cooldown).
    if (contactsChanged) {
        contactsChanged = false;
        if (contactScript && contactCooldown == 0.0f) {
            contactCooldown = contactInterval;
            auto* script = new ape::ApeAnimScriptInstance(contactScript);
            if (owner) {
                ape::ApeAnimScriptVar* self = script->FindVar(kScriptVarThis);
                if (self && self->GetType() == ape::AnimScriptVarType::Object)
                    static_cast<ape::ApeAnimScriptObjectVar*>(self)->SetObject(EntityScriptObject(owner));
            }
            script->SetRemoveWhenFinished(true);
            ape::ApeAnimScriptInstance::Register(script);
        }
    }
    if (contactCooldown > 0.0f)
        contactCooldown = ape::Max(contactCooldown - dt, 0.0f);
}

// @func 0x002AEE58 BuoyancyComponent::OnContactAdded
// @func 0x002AF09C BuoyancyComponent::OnContactAdded (thunk, +0x18)
void BuoyancyComponent::OnContactAdded(const void* event)
{
    if (contacts.Count() > kMaxContacts)
        return;
    void* ownBody = OwnerBody();
    void* other = entity::ContactEventBody(event, 0);
    if (other == ownBody)
        other = entity::ContactEventBody(event, 1);
    if (!other || !entity::RigidBodyOwner(other))
        return;
    for (uint32_t i = 0; i < contacts.Count(); ++i) {
        if (contacts[i] == other) {
            ++contactCounts[i];
            return;
        }
    }
    contacts.PushBack(other);
    contactCounts.PushBack(1);
    for (void* body : previousContacts) {
        if (body == other)
            return;
    }
    contactsChanged = true;
}

// @func 0x002AEC9C BuoyancyComponent::OnContactRemoved
// @func 0x002AEE28 BuoyancyComponent::OnContactRemoved (thunk, +0x18)
void BuoyancyComponent::OnContactRemoved(const void* event)
{
    void* ownBody = OwnerBody();
    void* other = ContactRemovedEventBody(event, 0);
    if (other == ownBody)
        other = ContactRemovedEventBody(event, 1);
    if (!other)
        return;
    for (uint32_t i = 0; i < contacts.Count(); ++i) {
        if (contacts[i] != other)
            continue;
        if (--contactCounts[i] != 0)
            return;
        contacts.RemoveAtSwap(i);
        contactCounts.RemoveAtSwap(i);
        return;
    }
}

} // namespace components
} // namespace sly
