// openTIT - The physical entity base and its definition base (see PhysicalEntity.h).
#include "sly/entity/PhysicalEntity.h"

#include "sly/camera/CameraHooks.h"
#include "sly/components/OffscreenMarker.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/objects/EntityPlacements.h"
#include "ape/core/ApeString.h"
#include "ape/world/ApeBase.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/entity/EntityTuning.h"
#include "sly/game/GameMath.h"
#include "ape/anim/ApeAnimScriptVars.h"

#include <cmath>
#include <cstring>

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kMsg_Killed = 0xCCF83851u;
// Game event posted when a physical entity leaves the world (0x00465B30).
constexpr uint32_t kGameEvent_PhysicalReleased = 0x1E;
// Collision layer of the second body (low five bits of its filter word).
constexpr uint32_t kTriggerBodyLayer = 7;
constexpr uint32_t kFilterLayerMask = 0x1F;
// Anim script variables set on launch. NOTE: names unknown, roles from use.
constexpr uint32_t kScriptVar_AimFrame = 0x03CBAB04u;     // matrix
constexpr uint32_t kScriptVar_HasTarget = 0xCD22388Bu;    // int
constexpr uint32_t kScriptVar_LaunchValue = 0xCC2DABB0u;  // float
constexpr uint32_t kScriptState_Start = 0x04B8CC42u;      // "Start"
const ape::Matrix34 kIdentityFrame = {
    {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f},
};

// Drops a counted entity reference and clears the pointer.
void DropReference(Entity*& entity)
{
    if (entity) {
        entity->Release(false);
        entity = nullptr;
    }
}
} // namespace

// -- definition ------------------------------------------------------------------------

// @func 0x000E9820 PhysicalEntityDef::~PhysicalEntityDef
// @func 0x000E992C PhysicalEntityDef::~PhysicalEntityDef (deleting)
PhysicalEntityDef::~PhysicalEntityDef()
{
    if (collisionShape)
        HavokRelease(collisionShape);
}

// @func 0x000EB040 PhysicalEntityDef::FallAcceleration
float PhysicalEntityDef::FallAcceleration() const
{
    if (!collisionShape)
        return 0.0f;
    return PhysicsWorldGravity() * gravityScale;
}

// @func 0x000E99B0 PhysicalEntityDef::GetBounds
void PhysicalEntityDef::GetBounds(ape::Aabb& out) const
{
    if (!collisionShape) {
        EntityDefBaseBounds(this, out);
        return;
    }
    HavokShapeLocalAabb(collisionShape, out);
}

// -- entity ------------------------------------------------------------------------------

// @func 0x000EB0F8 PhysicalEntity::~PhysicalEntity
// @func 0x000EB1B0 PhysicalEntity::~PhysicalEntity (deleting)
// @func 0x000EB290 PhysicalEntity::~PhysicalEntity (thunk, +0x180)
// @func 0x000EB2B8 PhysicalEntity::~PhysicalEntity (thunk, +0x17C)
// @func 0x000EB1F8 PhysicalEntity::~PhysicalEntity (deleting thunk, +0x180)
// @func 0x000EB244 PhysicalEntity::~PhysicalEntity (deleting thunk, +0x17C)
// The main body is dropped by Release; only the second body and the sound
// are left here.
PhysicalEntity::~PhysicalEntity()
{
    if (triggerBody)
        camera::DestroyHavokEntity(triggerBody);
    audio::SoundNameRelease(impactSound);
}

bool PhysicalEntity::PostUpdate(float dt)
{
    // TODO(0x000EC5B8 PhysicalEntity::PostUpdate): body/transform sync,
    // impact sounds and the carried entity.
    return ScriptedEntity::PostUpdate(dt);
}

// @func 0x000E9BA0 PhysicalEntity::SetPhysState
// Entering puts the body (with the entity's collision group), its actions
// and the second body into the physics world and shows the entity;
// kPhys_Removed takes both bodies out again. Other states are only recorded.
void PhysicalEntity::SetPhysState(int state, uint32_t arg)
{
    (void)arg;   // NOTE: passed by every caller (0), never read
    if (physState == state)
        return;
    if (state == kPhys_Enter) {
        SetVisible(true, true, true, true);
        if (body) {
            RigidBodySetFilterInfo(body, (renderId << 16) | (RigidBodyFilterInfo(body) & kFilterLayerMask));
            if (!RigidBodyInWorld(body)) {
                RigidBodyAddToWorld(body, ~0u);
                if (action)
                    PhysicsAddAction(action);
                if (action2)
                    PhysicsAddAction(action2);
                if (triggerBody) {
                    RigidBodySetFilterInfo(triggerBody, (renderId << 16) | kTriggerBodyLayer);
                    RigidBodyAddToWorld(triggerBody, ~0u);
                }
            }
        }
        state = kPhys_InWorld;
    } else if (state == kPhys_Removed) {
        if (body && RigidBodyInWorld(body))
            RigidBodyRemoveFromWorld(body);
        if (triggerBody && RigidBodyInWorld(triggerBody))
            RigidBodyRemoveFromWorld(triggerBody);
    }
    physState = state;
}

// @func 0x000EFFC8 PhysicalEntity::InteractionDisabled
bool PhysicalEntity::InteractionDisabled() const
{
    return (Def()->defFlags & PhysicalEntityDef::kDefFlag_NoInteraction) != 0;
}

// @func 0x000F1D0C PhysicalEntity::OnStep
// @func 0x000F1D80 PhysicalEntity::OnStep (thunk, +0x17C)
void PhysicalEntity::OnStep(const void* event)
{
    if (physState != kPhys_InWorld) {
        ContactEventDisable(event);
        return;
    }
    HandleBodyContact(event, body);
    HandleTriggerContact(event, triggerBody);
}

// @func 0x000F0B48 PhysicalEntity::SetContactScriptVars
void PhysicalEntity::SetContactScriptVars(Entity* other, const ape::Vec3& normal, const ape::Vec3& position)
{
    constexpr uint32_t kVar_HasContactEntity = 0x28314D16u;   // NOTE: names unknown
    constexpr uint32_t kVar_ContactDefName = 0xC493B59Du;
    constexpr uint32_t kVar_ContactSlope = 0xE00B1920u;
    constexpr uint32_t kVar_ContactSurfaceAngle = 0x76CA7662u;
    constexpr float kRadToDeg = 57.2958f;
    if (!animScript)
        return;
    auto findVar = [this](uint32_t name, ape::AnimScriptVarType type) -> ape::ApeAnimScriptVar* {
        ape::ApeAnimScriptVar* var = animScript->FindVar(name);
        return var && var->GetType() == type ? var : nullptr;
    };

    if (auto* var = findVar(kVar_HasContactEntity, ape::AnimScriptVarType::Int))
        static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(other ? 1 : 0);
    if (other) {
        if (auto* var = findVar(kVar_ContactDefName, ape::AnimScriptVarType::Int))
            static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(
                int32_t(other->def ? other->def->nameHash : 0));
    }
    if (auto* var = findVar(kVar_ContactSlope, ape::AnimScriptVarType::Float)) {
        const float cosine = std::fmax(-1.0f, std::fmin(1.0f, normal.y));
        static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(std::acos(cosine) * kRadToDeg);
    }
    if (auto* var = findVar(kVar_ContactSurfaceAngle, ape::AnimScriptVarType::Float)) {
        float angle = 360.0f;
        const ape::Vec3 from{position.x + normal.x, position.y + normal.y, position.z + normal.z, 0.0f};
        ProbeSurfaceAngle(angle, from, normal);
        static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(angle);
    }
}

// @func 0x000F0298 PhysicalEntity::ProbeSurfaceAngle
bool PhysicalEntity::ProbeSurfaceAngle(float& angle, const ape::Vec3& from, const ape::Vec3& normal)
{
    // Five rays straight down from `from` and from points two units along
    // +x, +z, -x and -z (in that ring order); each keeps its nearest hit on
    // level geometry (bodies owned by an entity are ignored). With all five
    // ground points, each wedge (centre, ring point, next ring point) gives a
    // surface normal; the steepest one against `normal` is the answer.
    constexpr int kProbeCount = 5;
    constexpr float kRingRadius = 2.0f;
    constexpr float kRayLength = 5.0f;
    constexpr float kRadToDeg = 57.2958f;
    static const ape::Vec3 kOffsets[kProbeCount] = {
        {0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
        {-1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f, 0.0f}};

    ape::Vec3 ground[kProbeCount];
    int found = 0;
    for (const ape::Vec3& offset : kOffsets) {
        const ape::Vec3 start{from.x + offset.x * kRingRadius, from.y + offset.y * kRingRadius,
                              from.z + offset.z * kRingRadius, 0.0f};
        const ape::Vec3 end{start.x, start.y - kRayLength, start.z, 0.0f};
        physics::RayHit hits[4];
        const int count = physics::CastRayAll(start, end, hits, 4);
        for (int i = 0; i < count; ++i) {
            if (hits[i].entity)
                continue;
            const float t = hits[i].fraction;
            ground[found++] = {start.x + (end.x - start.x) * t, start.y + (end.y - start.y) * t,
                               start.z + (end.z - start.z) * t, 0.0f};
            break;
        }
    }
    if (found != kProbeCount)
        return false;

    auto unitFromCentre = [&](const ape::Vec3& p) {
        ape::Vec3 d{p.x - ground[0].x, p.y - ground[0].y, p.z - ground[0].z, 0.0f};
        const float inv = 1.0f / std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        return ape::Vec3{d.x * inv, d.y * inv, d.z * inv, 0.0f};
    };
    float minDot = 1.0f;
    for (int i = 1, prev = kProbeCount - 1; i < kProbeCount; prev = i++) {
        const ape::Vec3 a = unitFromCentre(ground[prev]);
        const ape::Vec3 b = unitFromCentre(ground[i]);
        // b x a: points up for the counter-clockwise ring seen from above.
        const float nx = b.y * a.z - b.z * a.y;
        const float ny = b.z * a.x - b.x * a.z;
        const float nz = b.x * a.y - b.y * a.x;
        minDot = std::fmin(minDot, nx * normal.x + ny * normal.y + nz * normal.z);
    }
    angle = std::acos(std::fmax(-1.0f, std::fmin(1.0f, minDot))) * kRadToDeg;
    return true;
}

// TODO(0x000F0E48 PhysicalEntity::HandleBodyContact): impacts of the main
// body (owner/target filtering, reflection, damage, impact sounds).
bool PhysicalEntity::HandleBodyContact(const void* event, void* ownBody)
{
    (void)event;
    return ownBody != nullptr;
}

// @func 0x000EFFE4 PhysicalEntity::HandleTriggerContact
// The trigger body never collides; when it touches another physical
// entity (type bits 1 and 13) both are destroyed outright.
bool PhysicalEntity::HandleTriggerContact(const void* event, void* ownBody)
{
    constexpr uint32_t kDamage_Destroy = 0xA77EB5E9u;   // NOTE: name unknown
    if (!ownBody)
        return false;
    void* other = ContactEventBody(event, 0);
    if (other == ownBody)
        other = ContactEventBody(event, 1);
    else if (ContactEventBody(event, 1) != ownBody)
        return false;
    ContactEventDisable(event);
    auto* owner = static_cast<Entity*>(RigidBodyOwner(other));
    if (RigidBodyOwnerType(other) == kBodyOwner_Entity && owner && (owner->typeBits[0] & 0x2) &&
        (owner->typeBits[0] & 0x2000) && owner != this) {
        auto* physical = static_cast<PhysicalEntity*>(owner);
        physical->Damage(physical->maxHealth, nullptr, kDamage_Destroy);
        Damage(maxHealth, nullptr, kDamage_Destroy);
    }
    return true;
}

// @func 0x000ED35C PhysicalEntity::Release
bool PhysicalEntity::Release(bool kill)
{
    if (kill) {
        GameWorldPostEntityEvent(0xFF, kGameEvent_PhysicalReleased, this);
        DropReference(target);
        SetPhysState(kPhys_Removed);
        if (action)
            HavokRelease(action);
        if (action2)
            HavokRelease(action2);
        if (body) {
            RigidBodyClearUserProperties(body);
            HavokRelease(body);
            body = nullptr;
        }
        DropReference(owner);
        if (carried && carried->IsAlive())
            carried->Release(true);
        carried = nullptr;
    }
    return ScriptedEntity::Release(kill);
}

// @func 0x000ED190 PhysicalEntity::SetTransform
void PhysicalEntity::SetTransform(const ape::Matrix34& m)
{
    Entity::SetTransform(m);
    if (body)
        RigidBodySetTransform(body, m);
}

// @func 0x000ED680 PhysicalEntity::SetVelocity
void PhysicalEntity::SetVelocity(const ape::Vec3& velocity)
{
    if (body)
        RigidBodySetLinearVelocity(body, velocity);
}

// @func 0x000ED5D8 PhysicalEntity::GetVelocity
ape::Vec3 PhysicalEntity::GetVelocity()
{
    return body ? RigidBodyLinearVelocity(body) : ape::Vec3{ 0.0f, 0.0f, 0.0f, 0.0f };
}

// @func 0x000ED74C PhysicalEntity::HandleMessage
// Forgets the target or the owner when it is killed.
void PhysicalEntity::HandleMessage(const EntityMessage& msg)
{
    if (msg.id == kMsg_Killed) {
        Entity* sender = MessageSenderEntity(msg);
        if (sender && sender == target) {
            SetTarget(nullptr);
        } else if (sender && sender == owner) {
            DropReference(owner);
        }
    }
    ScriptedEntity::HandleMessage(msg);
}

// @func 0x000EB2F0 PhysicalEntity::SetTarget
// The offscreen marker keeps its own reference (taken only while the
// target is alive).
void PhysicalEntity::SetTarget(Entity* newTarget)
{
    if (newTarget == target)
        return;
    if (target)
        target->Release(false);
    target = newTarget;
    if (target)
        target->AddRef();
    if (marker) {
        if (marker->target2)
            marker->target2->Release(false);
        marker->target2 = target;
        if (target && target->IsAlive())
            target->AddRef();
    }
}

// @func 0x000EF25C PhysicalEntity::AimAt
void PhysicalEntity::AimAt(Entity* target)
{
    ape::Matrix34 aim = kIdentityFrame;
    if (target)
        aim.translation = target->GetAimPoint();
    SetCarriedTransform(aim);
}

// @func 0x000EF3C8 PhysicalEntity::UpdateFlightTime
void PhysicalEntity::UpdateFlightTime()
{
    const ape::Vec3 velocity = GetVelocity();
    const ape::Vec3& aim = carriedTransform.translation;
    const ape::Vec3& from = Position();
    const float groundSpeed = std::sqrt(velocity.z * velocity.z + velocity.x * velocity.x);
    const float rise = aim.y - from.y;
    if (groundSpeed > 1e-05f) {
        const float dx = aim.x - from.x;
        const float dz = aim.z - from.z;
        flightTime = std::sqrt(dz * dz + dx * dx) / groundSpeed;
        return;
    }
    // NOTE: the console reads the gravity of the world the body is in.
    const float gravity = PhysicsWorldGravity() * Def()->gravityScale;
    if (std::fabs(velocity.y) * 0.1f < std::fabs(gravity)) {
        const float a = velocity.y / gravity;
        const float disc = a * a - (rise * 2.0f) / gravity;
        if (disc >= 0.0f)
            flightTime = a + std::sqrt(disc);
    } else {
        // Hardly any gravity: the rise at the vertical speed, corrected to
        // first order.
        flightTime = (rise / velocity.y) * ((gravity * rise) / (velocity.y * 2.0f * velocity.y) + 1.0f);
    }
}

// @func 0x000EF564 PhysicalEntity::OnLaunched
void PhysicalEntity::OnLaunched()
{
    UpdateFlightTime();
    if (!animScript)
        return;
    if (ape::ApeAnimScriptVar* var = animScript->FindVar(kScriptVar_AimFrame)) {
        if (var->GetType() == ape::AnimScriptVarType::Matrix)
            static_cast<ape::ApeAnimScriptMatrixVar*>(var)->SetMatrix(carriedTransform);
    }
    if (ape::ApeAnimScriptVar* var = animScript->FindVar(kScriptVar_HasTarget)) {
        if (var->GetType() == ape::AnimScriptVarType::Int)
            static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(target != nullptr ? 1 : 0);
    }
    if (ape::ApeAnimScriptVar* var = animScript->FindVar(kScriptVar_LaunchValue)) {
        if (var->GetType() == ape::AnimScriptVarType::Float)
            static_cast<ape::ApeAnimScriptFloatVar*>(var)->SetFloat(Def()->launchValue);
    }
    animScript->SetStateAndUpdate(kScriptState_Start);
}

// @func 0x000EB420 PhysicalEntity::SweepTo
void PhysicalEntity::SweepTo(const ape::Matrix34& from, const ape::Vec3& to, ape::Matrix34& out, bool orient)
{
    out = from;
    out.translation = {to.x, to.y, to.z, from.translation.pad};
    if (!body || !RigidBodyInWorld(body))
        return;
    const PhysicalEntityDef* def = Def();
    if (RigidBodySweep(body, from, to, out) && (def->defFlags & PhysicalEntityDef::kDefFlag_DieOnHit))
        Damage(maxHealth, nullptr, 0);
    if (!(def->defFlags & PhysicalEntityDef::kDefFlag_FaceMotion) || !orient)
        return;
    const ape::Vec3 at = out.translation;
    ape::Vec3 motion = {at.x - from.translation.x, at.y - from.translation.y, at.z - from.translation.z, 0.0f};
    if (std::fabs(motion.x) < 1e-05f && std::fabs(motion.y) < 1e-05f && std::fabs(motion.z) < 1e-05f)
        return;
    // Ease the forward axis towards the motion.
    float damping = g_entityProjectileOrientDampening;
    if (damping > 1000.0f)
        damping = 1000.0f;
    if (damping < 1.0f)
        damping = 1.0f;
    const float step = (1.0f / damping) / std::sqrt(motion.z * motion.z + motion.x * motion.x + motion.y * motion.y);
    ape::Vec3 forward = {motion.x * step + from.zAxis.x, motion.y * step + from.zAxis.y,
                         motion.z * step + from.zAxis.z, 0.0f};
    const float inv = 1.0f / std::sqrt(forward.z * forward.z + forward.x * forward.x + forward.y * forward.y);
    forward = {forward.x * inv, forward.y * inv, forward.z * inv, 0.0f};
    auto isZero = [](const ape::Vec3& v) {
        return std::fabs(v.x) < 1e-05f && std::fabs(v.y) < 1e-05f && std::fabs(v.z) < 1e-05f;
    };
    if (isZero(forward))
        forward = out.zAxis;
    auto cross = [](const ape::Vec3& a, const ape::Vec3& b) {
        return ape::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
    };
    ape::Matrix34 axes = out;
    axes.xAxis = cross(out.yAxis, forward);
    if (isZero(axes.xAxis)) {
        // Parallel to the up axis: use the world axis least aligned with forward.
        ape::Vec3 helper;
        const float ax = std::fabs(forward.x), ay = std::fabs(forward.y), az = std::fabs(forward.z);
        if (ay > az && ax > az)
            helper = {0.0f, 0.0f, 1.0f, 0.0f};
        else if (ax > ay)
            helper = {0.0f, 1.0f, 0.0f, 0.0f};
        else
            helper = {1.0f, 0.0f, 0.0f, 0.0f};
        axes.xAxis = cross(helper, forward);
    }
    axes.zAxis = forward;
    ape::Matrix34NormalizeAxes(axes);
    const ape::Vec3 side = axes.xAxis;
    out.xAxis = {side.x, side.y, side.z, out.xAxis.pad};
    out.yAxis = cross(forward, side);
    out.zAxis = {forward.x, forward.y, forward.z, out.zAxis.pad};
    out.translation = at;
}

// @func 0x000F1E00 PhysicalEntity::UpdateFromBody
void PhysicalEntity::UpdateFromBody(float dt)
{
    if (!body)
        return;
    const ape::Matrix34 bodyFrame = RigidBodyTransform(body);
    if (!(Def()->defFlags & PhysicalEntityDef::kDefFlag_FaceMotion)) {
        transform.xAxis = {bodyFrame.xAxis.x, bodyFrame.xAxis.y, bodyFrame.xAxis.z, transform.xAxis.pad};
        transform.yAxis = {bodyFrame.yAxis.x, bodyFrame.yAxis.y, bodyFrame.yAxis.z, transform.yAxis.pad};
        transform.zAxis = {bodyFrame.zAxis.x, bodyFrame.zAxis.y, bodyFrame.zAxis.z, transform.zAxis.pad};
        transform.translation = {bodyFrame.translation.x, bodyFrame.translation.y, bodyFrame.translation.z,
                                 transform.translation.pad};
        return;
    }
    auto isZero = [](const ape::Vec3& v) {
        return std::fabs(v.x) < 1e-05f && std::fabs(v.y) < 1e-05f && std::fabs(v.z) < 1e-05f;
    };
    auto cross = [](const ape::Vec3& a, const ape::Vec3& b) {
        return ape::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
    };
    // Forward along the velocity (the current forward when at rest), upright
    // to the current up axis.
    ape::Vec3 forward = RigidBodyLinearVelocity(body);
    if (isZero(forward))
        forward = transform.zAxis;
    ape::Vec3 side = cross(transform.yAxis, forward);
    if (isZero(side)) {
        ape::Vec3 helper;
        const float ax = std::fabs(forward.x), ay = std::fabs(forward.y), az = std::fabs(forward.z);
        if (ay > az && ax > az)
            helper = {0.0f, 0.0f, 1.0f, 0.0f};
        else if (ax > ay)
            helper = {0.0f, 1.0f, 0.0f, 0.0f};
        else
            helper = {1.0f, 0.0f, 0.0f, 0.0f};
        side = cross(helper, forward);
    }
    ape::Matrix34 frame;
    frame.xAxis = side;
    frame.yAxis = cross(forward, side);
    frame.zAxis = forward;
    frame.translation = bodyFrame.translation;
    ape::Matrix34NormalizeAxes(frame);
    ape::Matrix34 roll;
    ape::Matrix34RotationZ(Def()->rollRate * dt, roll);
    ape::Matrix34PreMultiply(frame, roll);
    transform.xAxis = {frame.xAxis.x, frame.xAxis.y, frame.xAxis.z, transform.xAxis.pad};
    transform.yAxis = {frame.yAxis.x, frame.yAxis.y, frame.yAxis.z, transform.yAxis.pad};
    transform.zAxis = {frame.zAxis.x, frame.zAxis.y, frame.zAxis.z, transform.zAxis.pad};
    transform.translation = {frame.translation.x, frame.translation.y, frame.translation.z,
                             transform.translation.pad};
}

// @func 0x000EDD74 PhysicalEntity::SetCarriedTransform
void PhysicalEntity::SetCarriedTransform(const ape::Matrix34& m)
{
    carriedTransform.xAxis = { m.xAxis.x, m.xAxis.y, m.xAxis.z, carriedTransform.xAxis.pad };
    carriedTransform.yAxis = { m.yAxis.x, m.yAxis.y, m.yAxis.z, carriedTransform.yAxis.pad };
    carriedTransform.zAxis = { m.zAxis.x, m.zAxis.y, m.zAxis.z, carriedTransform.zAxis.pad };
    carriedTransform.translation = { m.translation.x, m.translation.y, m.translation.z,
                                     carriedTransform.translation.pad };
    if (carried)
        carried->SetTransform(carriedTransform);
}

// @func 0x000EDBA4 PhysicalEntity::CanInteractWith
// Only interaction kinds 0-2, and only for an owned object or with a
// partner; the definition can rule out kind 2 or everything.
bool PhysicalEntity::CanInteractWith(Entity* other, int kind, float* priority)
{
    const uint32_t flags = Def()->defFlags;
    if (kind == 2 && (flags & PhysicalEntityDef::kDefFlag_NoKind2Interaction))
        return false;
    if (kind < 0 || kind >= 3)
        return false;
    if (!other && !owner)
        return false;
    if (flags & PhysicalEntityDef::kDefFlag_NoInteraction)
        return false;
    return Entity::CanInteractWith(other, kind, priority);
}

// @func 0x000ED898 PhysicalEntity::OnHitCategory1
void PhysicalEntity::OnHitCategory1(EntityHitRecord& hit)
{
    const float amount = Def()->impactScale * hit.data.impact.damage;
    if (amount > 0.0f)
        Damage(amount, hit.source, hit.damageBits);
}

// @func 0x000ED928 PhysicalEntity::OnHitCategory2
void PhysicalEntity::OnHitCategory2(EntityHitRecord& hit)
{
    const float amount = Def()->blastScale * hit.data.blast.damage;
    if (amount > 0.0f)
        Damage(amount, hit.source, hit.damageBits);
}

// @func 0x000ED9B8 PhysicalEntity::OnHitCategory3
void PhysicalEntity::OnHitCategory3(EntityHitRecord& hit)
{
    const float amount = Def()->meleeScale * hit.data.knock.amount;
    if (amount > 0.0f)
        Damage(amount, hit.source, hit.damageBits);
}

// @func 0x000EDA40 PhysicalEntity::OnHitCategory4
void PhysicalEntity::OnHitCategory4(EntityHitRecord& hit)
{
    const float amount = ProjectileDamageScale() * hit.data.projectile.damage;
    if (amount > 0.0f)
        Damage(amount, hit.source, hit.damageBits);
}

// @func 0x000EDAF0 PhysicalEntity::Damage
// Running out of health switches the physics state to kPhys_Dead.
bool PhysicalEntity::Damage(float amount, Entity* source, uint32_t type)
{
    if (amount <= 0.0f)
        return true;
    ScriptedEntity::Damage(amount, source, type);
    if (health <= 0.0f)
        SetPhysState(kPhys_Dead);
    return health > 0.0f;
}

// @func 0x000EDB98 PhysicalEntity::ProjectileDamageScale
float PhysicalEntity::ProjectileDamageScale() const
{
    return Def()->projectileScale;
}

// -- small overrides shared by every physical entity class (0x00748238-0x00748288)

// @func 0x00748238 PhysicalEntity::GetRenderObject
ape::world::ApeObj* PhysicalEntity::GetRenderObject() { return static_cast<ape::world::ApeObj*>(body); }

// @func 0x00748240 PhysicalEntity::OnHitCategory0
void PhysicalEntity::OnHitCategory0(EntityHitRecord& hit) { (void)hit; }

// @func 0x00748244 PhysicalEntity::Interface17CSlot7
// @func 0x00748248 PhysicalEntity::Interface17CSlot7 (thunk, +0x17C)
void PhysicalEntity::Interface17CSlot7() {}

// @func 0x0074824C PhysicalEntity::Interface17CSlot6
// @func 0x00748250 PhysicalEntity::Interface17CSlot6 (thunk, +0x17C)
void PhysicalEntity::Interface17CSlot6(const void*) {}

// @func 0x00748254 PhysicalEntity::Slot99
void PhysicalEntity::Slot99() {}

// @func 0x00748258 PhysicalEntity::Interface180Slot6
// @func 0x00748288 PhysicalEntity::Interface180Slot6 (thunk, +0x180)
void PhysicalEntity::Interface180Slot6(void* deleted)
{
    RigidBodyRemoveContactListener(deleted, static_cast<EntityInterface17C*>(this));
}

// @func 0x007482B8 PlainPhysicalEntity::~PlainPhysicalEntity
// @func 0x007482F8 PlainPhysicalEntity::~PlainPhysicalEntity (deleting)
// @func 0x0074848C PlainPhysicalEntity::~PlainPhysicalEntity (thunk, +0x17C)
// @func 0x007483D4 PlainPhysicalEntity::~PlainPhysicalEntity (deleting thunk, +0x17C)
// @func 0x00748444 PlainPhysicalEntity::~PlainPhysicalEntity (thunk, +0x180)
// @func 0x00748364 PlainPhysicalEntity::~PlainPhysicalEntity (deleting thunk, +0x180)
PlainPhysicalEntity::~PlainPhysicalEntity() = default;

namespace {
int g_projectileCounter = 0;   // 0x00F64738 numbers the spawned projectiles
constexpr uint32_t kTypeBit_Physical = 13;   // entities spawned from physical entity definitions
} // namespace

// @func 0x000EDE30 SpawnProjectile
// Spawns a physical entity of `def` (which needs a collision shape) at
// `transform`, moving along `direction` at `speed` with the definition's
// spin, fired by `owner` in collision group `group`. It gets `target`, and
// then aims at the frame `aim` (when given; the carried marker shows it)
// or at the target, and is launched. With `keepSpeed` the speed is kept in
// field_268. Null when the definition spawned nothing physical.
Entity* SpawnProjectile(float speed, EntityDef* def, Entity* owner, const ape::Matrix34& transform,
                        const ape::Vec3& direction, uint32_t group, Entity* target, const ape::Matrix34* aim,
                        bool keepSpeed)
{
    if (!def)
        return nullptr;
    const auto* physDef = static_cast<const PhysicalEntityDef*>(def);
    if (!physDef->collisionShape)
        return nullptr;

    const char* name = ape::TempFormat("EntityCompWeapon_Proj_%i", g_projectileCounter++);
    objects::PhysicalEntityPlacement placement(100.0f, name, def, nullptr, transform, ape::world::kWorldUnitScale,
                                               true, false);
    placement.flags |= EntityPlacement::kPlace_Physical;
    placement.settings.field_00 = {direction.x * speed, direction.y * speed, direction.z * speed, 0.0f};
    placement.settings.rotation = {physDef->angles.x, physDef->angles.y, physDef->angles.z, 0.0f};
    std::memcpy(&placement.settings.field_20, &physDef->field_148, sizeof(physDef->field_148));   // the word as it is
    placement.owner = owner;
    placement.field_88 = group;

    Entity* spawned = def->Spawn(&placement);
    if (!spawned || !spawned->HasTypeBit(kTypeBit_Physical))
        return nullptr;
    auto* projectile = static_cast<PhysicalEntity*>(spawned);

    projectile->SetTarget(target);
    if (projectile->carried)
        projectile->carried->SetVisible(aim != nullptr, true, true, true);
    if (!aim) {
        projectile->AimAt(target);
    } else {
        projectile->carriedTransform = *aim;
        if (projectile->carried)
            projectile->carried->SetTransform(projectile->carriedTransform);
    }
    if (keepSpeed)
        projectile->field_268 = speed;
    projectile->launchPoint = transform.translation;
    projectile->OnLaunched();
    return projectile;
}


// -- weapon launches ------------------------------------------------------------------------

ape::Vec3 LaunchAimPoint(const ProjectileLaunch& launch)
{
    ape::Vec3 aim = launch.target->GetAimPoint();
    const ape::Vec3& offset = launch.targetOffset;
    if (offset.x == 0.0f && offset.y == 0.0f && offset.z == 0.0f)
        return aim;

    // Frame looking from the target back at the muzzle, upright.
    const ape::Vec3& muzzle = launch.muzzle.translation;
    ape::Vec3 back = {muzzle.x - aim.x, muzzle.y - aim.y, muzzle.z - aim.z, 0.0f};
    const float inv = 1.0f / std::sqrt(back.x * back.x + back.y * back.y + back.z * back.z);
    back = {back.x * inv, back.y * inv, back.z * inv, 0.0f};
    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
    const ape::Vec3 side = {up.y * back.z - up.z * back.y, up.z * back.x - up.x * back.z,
                            up.x * back.y - up.y * back.x, 0.0f};
    aim.x += side.x * offset.x + up.x * offset.y + back.x * offset.z;
    aim.y += side.y * offset.x + up.y * offset.y + back.y * offset.z;
    aim.z += side.z * offset.x + up.z * offset.y + back.z * offset.z;
    return aim;
}

// @func 0x000EEB08 SolveAimedLaunch
bool SolveAimedLaunch(LaunchSolution& out, const ProjectileLaunch& launch)
{
    LaunchAtAngleQuery query;
    query.from = launch.muzzle.translation;
    query.to = LaunchAimPoint(launch);
    query.targetVelocity = launch.leadTarget ? launch.target->GetVelocity() : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    const auto* def = static_cast<const PhysicalEntityDef*>(launch.def);
    if (!def->collisionShape)
        return false;
    const float gravity = def->FallAcceleration();
    if (std::fabs(gravity) <= 0.0f)
        return false;
    query.angle = launch.angleOrSpeed;
    query.maxRange = launch.maxRange;
    query.gravity = gravity;
    query.passes = 7;
    ape::Vec3 landing;
    return LaunchAtAngle(query, out.direction, out.speed, landing);
}

// @func 0x000EEE80 LaunchAimedProjectile
Entity* LaunchAimedProjectile(const ProjectileLaunch& launch)
{
    if (!launch.target || !launch.def) {
        return SpawnProjectile(0.0f, launch.def, launch.owner, launch.muzzle, {0.0f, 0.0f, 1.0f, 0.0f},
                               launch.group, nullptr, nullptr, true);
    }
    LaunchSolution solution;
    if (!SolveAimedLaunch(solution, launch))
        return nullptr;
    Entity* spawned = SpawnProjectile(solution.speed, launch.def, launch.owner, launch.muzzle, solution.direction,
                                      launch.group, nullptr, nullptr, true);
    if (!spawned)
        return nullptr;

    auto* projectile = static_cast<PhysicalEntity*>(spawned);
    ape::Matrix34 aim = kIdentityFrame;
    aim.translation = LaunchAimPoint(launch);
    aim.translation.pad = 1.0f;
    projectile->SetCarriedTransform(aim);
    projectile->launchPoint = launch.muzzle.translation;
    return projectile;
}

// @func 0x000EE310 SolveDirectLaunch
bool SolveDirectLaunch(ape::Vec3& direction, const ProjectileLaunch& launch)
{
    const ape::Vec3 aim = LaunchAimPoint(launch);
    const auto* def = static_cast<const PhysicalEntityDef*>(launch.def);
    if (!def->collisionShape)
        return false;
    const float gravity = def->FallAcceleration();
    if (std::fabs(gravity) <= 0.0f)
        return false;

    const ape::Vec3 still{0.0f, 0.0f, 0.0f, 0.0f};
    LaunchAtSpeedQuery query;
    query.from = launch.muzzle.translation;
    query.shooterVelocity = launch.leadTarget ? launch.owner->GetVelocity() : still;
    query.target = aim;
    query.targetVelocity = launch.leadTarget ? launch.target->GetVelocity() : still;
    query.speed = launch.angleOrSpeed;
    query.gravity = gravity;
    query.passes = 7;
    query.highArc = launch.highArc;
    float flightTime = 0.0f;
    return LaunchAtSpeed(query, direction, flightTime);
}

// @func 0x000EE710 LaunchDirectProjectile
Entity* LaunchDirectProjectile(const ProjectileLaunch& launch)
{
    if (!launch.owner || !launch.target || !launch.def) {
        return SpawnProjectile(0.0f, launch.def, launch.owner, launch.muzzle, {0.0f, 0.0f, 1.0f, 0.0f},
                               launch.group, nullptr, nullptr, true);
    }
    ape::Vec3 direction;
    if (!SolveDirectLaunch(direction, launch))
        return nullptr;
    const auto* def = static_cast<const PhysicalEntityDef*>(launch.def);
    Entity* spawned = SpawnProjectile(def->field_DC, launch.def, launch.owner, launch.muzzle, direction, launch.group,
                                      nullptr, nullptr, true);
    if (!spawned)
        return nullptr;

    auto* projectile = static_cast<PhysicalEntity*>(spawned);
    const ape::Vec3& from = launch.muzzle.translation;
    ape::Vec3 aimPoint = LaunchAimPoint(launch);
    if (launch.leadTarget) {
        const float dx = aimPoint.x - from.x, dy = aimPoint.y - from.y, dz = aimPoint.z - from.z;
        const float reach = std::sqrt(dx * dx + dy * dy + dz * dz) * 2.0f;
        aimPoint = {from.x + direction.x * reach, from.y + direction.y * reach, from.z + direction.z * reach, 0.0f};
    }
    ape::Matrix34 aim = kIdentityFrame;
    aim.translation = {aimPoint.x, aimPoint.y, aimPoint.z, 1.0f};
    projectile->SetCarriedTransform(aim);
    projectile->launchPoint = from;
    return projectile;
}

// @func 0x000EFE28 PhysicalEntity::Shove
void PhysicalEntity::Shove(const ape::Vec3& force)
{
    constexpr float kShoveTime = 0.01f;
    constexpr uint32_t kState_Shoved = 0x86E4250Fu;   // NOTE: name unknown
    void* rigidBody = GetRenderObject();
    RigidBodyActivate(rigidBody);
    RigidBodyApplyForce(rigidBody, kShoveTime, {force.x, force.y, force.z, 0.0f});
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(GetAnimScript());
    if (!script)
        return;
    const ape::ApeAnimScriptState* state = script->GetState();
    if (!state || state->GetNameHash() != kState_Shoved)
        script->SetStateAndUpdate(kState_Shoved);
}

} // namespace entity
} // namespace sly
