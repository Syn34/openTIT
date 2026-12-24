// openTIT - The physical entity base and its definition base (see PhysicalEntity.h).
#include "sly/entity/PhysicalEntity.h"

#include "sly/camera/CameraHooks.h"
#include "sly/components/OffscreenMarker.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/GameMessages.h"
#include "sly/game/SlyGame.h"
#include "agl/AglRenderTarget.h"
#include "ape/world/ApeObj.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/objects/EntityPlacements.h"
#include "ape/core/ApeString.h"
#include "ape/world/ApeBase.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/entity/EntityTuning.h"
#include "sly/game/GameMath.h"
#include "sly/camera/CameraModes.h"
#include "sly/levels/ai/AIController.h"
#include "sly/objects/VehicleTargetMarker.h"
#include "ape/math/ApeMath.h"
#include "agl/AglRenderTarget.h"
#include "ape/anim/ApeAnimScriptVars.h"

#include <cmath>
#include <cstring>

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kMsg_Killed = ape::NameHash("EntityDeath");
// Game event posted when a physical entity leaves the world (0x00465B30).
constexpr uint32_t kGameEvent_PhysicalReleased = 0x1E;
// Collision layer of the second body (low five bits of its filter word).
constexpr uint32_t kTriggerBodyLayer = 7;
constexpr uint32_t kFilterLayerMask = 0x1F;
// Anim script variables set on launch. NOTE: names unknown, roles from use.
constexpr uint32_t kScriptVar_AimFrame = ape::NameHash("LaunchTarget");     // matrix
constexpr uint32_t kScriptVar_HasTarget = ape::NameHash("HasTarget");  // int
constexpr uint32_t kScriptVar_LaunchValue = 0xCC2DABB0u;  // float
constexpr uint32_t kScriptState_Start = ape::NameHash("Start");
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
    if (templateBody)
        HavokRelease(templateBody);
}

// @func 0x000EB040 PhysicalEntityDef::FallAcceleration
float PhysicalEntityDef::FallAcceleration() const
{
    if (!templateBody)
        return 0.0f;
    return PhysicsWorldGravity() * gravityScale;
}

// @func 0x000E99B0 PhysicalEntityDef::GetBounds
void PhysicalEntityDef::GetBounds(ape::Aabb& out) const
{
    if (!templateBody) {
        EntityDefBaseBounds(this, out);
        return;
    }
    HavokShapeLocalAabb(RigidBodyShape(templateBody), out);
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

namespace {
constexpr uint32_t kState_Arriving = 0x94180B0Bu;     // script state close to the aim point
constexpr uint32_t kState_FuseLit = 0xB4B59824u;      // the proximity fuse started
constexpr uint32_t kState_Redirected = ape::NameHash("reflect");  // deflected and back in the world
constexpr float kMinBounceSpeedSq = 0.1f;
constexpr float kScreenMargin = 0.05f;                // off screen beyond [-0.05, 1.05]

// Contact stages the update records (contactStage) besides ContactStage.
constexpr int32_t kStage_Expired = 0;
constexpr int32_t kStage_OffScreen = 5;
constexpr int32_t kStage_SelfDestroyed = 6;
constexpr int32_t kStage_Timeout = 7;

float DistanceSq(const ape::Vec3& a, const ape::Vec3& b)
{
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x / length, v.y / length, v.z / length, 0.0f};
}
} // namespace

// @func 0x000EB978 PhysicalEntity::UpdateHoming
void PhysicalEntity::UpdateHoming(float dt)
{
    const PhysicalEntityDef* d = Def();
    constexpr float kEpsilon = 1e-5f;
    const float coneRange = d->field_10C[0];
    const float coneAngle = d->field_10C[1];
    if (!target && coneRange >= kEpsilon && coneAngle >= kEpsilon) {
        levels::ai::AIManager* ai = levels::ai::GetAIManager();
        Entity* found = ai->FindEnemyInCone(transform.translation, coneRange, transform.zAxis, coneAngle);
        if (found && (found->typeBits[0] & 1u) && found != target)
            SetTarget(found);
    }
    if (!target)
        return;
    if (!target->IsAlive()) {
        SetTarget(nullptr);
        return;
    }

    if (d->defFlags & PhysicalEntityDef::kDefFlag_SecondAction) {
        // Steered: the velocity turns towards the target's aim point.
        const ape::Vec3 velocity = GetVelocity();
        const ape::Vec3 aim = target->GetAimPoint();
        ape::Vec3 toTarget = {aim.x - transform.translation.x, aim.y - transform.translation.y,
                              aim.z - transform.translation.z, 0.0f};
        const float maxTurn = d->field_124 * dt;
        ape::Vec3 heading;
        if (d->defFlags & PhysicalEntityDef::kDefFlag_TurnFlat) {
            ape::Vec3 flat = velocity;
            flat.y = 0.0f;
            toTarget.y = 0.0f;
            heading = ClampHeadingToward(maxTurn, flat, toTarget);
        } else {
            camera::RotateTowards(maxTurn, heading, velocity, toTarget);
        }
        SetVelocity({heading.x * flightSpeed, heading.y * flightSpeed, heading.z * flightSpeed, 0.0f});
        return;
    }
    if (d->defFlags & PhysicalEntityDef::kDefFlag_KeepTarget)
        return;
    // Unsteered: the target is forgotten once it leaves the forward cone.
    const ape::Vec3 aim = target->GetAimPoint();
    const ape::Vec3 dir = Normalized({aim.x - transform.translation.x, aim.y - transform.translation.y,
                                      aim.z - transform.translation.z, 0.0f});
    const ape::Vec3& forward = transform.zAxis;
    if (d->field_11C > dir.x * forward.x + dir.y * forward.y + dir.z * forward.z)
        SetTarget(nullptr);
}

// @func 0x000EBEF8 PhysicalEntity::FollowGround
void PhysicalEntity::FollowGround()
{
    constexpr float kDegToRad = 0.0174533f;
    const PhysicalEntityDef* d = Def();
    if (!(d->defFlags & PhysicalEntityDef::kDefFlag_Field164) || (field_270 & kPhys270_NoGroundFollow))
        return;
    if (target && objects::TargetInSight(transform.translation, target->GetAimPoint(), this, target))
        return;

    const float lead = d->field_164[0];
    const float depth = d->field_164[1];
    const ape::Vec3& pos = transform.translation;
    const ape::Vec3& forward = transform.zAxis;
    const ape::Vec3 from = {pos.x + forward.x * lead, pos.y + forward.y * lead, pos.z + forward.z * lead, 0.0f};
    const ape::Vec3 to = {from.x, from.y - depth, from.z, 0.0f};
    constexpr int kMaxHits = 16;
    physics::RayHit hits[kMaxHits];
    const int count = physics::CastRayAll(from, to, hits, kMaxHits, 0);
    for (int i = 0; i < count; ++i) {
        if (hits[i].entity)
            continue;   // only level geometry is followed
        const ape::Vec3& n = hits[i].normal;
        if (!(ape::FastCos(d->field_164[2] * kDegToRad) < n.y))
            return;     // too steep
        const ape::Vec3 velocity = GetVelocity();
        const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
        const ape::Vec3 dir = {velocity.x / speed, velocity.y / speed, velocity.z / speed, 0.0f};
        const float along = dir.x * n.x + dir.y * n.y + dir.z * n.z;
        const ape::Vec3 slide = Normalized({dir.x - n.x * along, dir.y - n.y * along, dir.z - n.z * along, 0.0f});
        // Only ever turned upwards.
        if (slide.y > 0.0f || dir.y < slide.y)
            SetVelocity({slide.x * speed, slide.y * speed, slide.z * speed, 0.0f});
        return;
    }
}

// @func 0x000EC5B8 PhysicalEntity::PostUpdate
bool PhysicalEntity::PostUpdate(float dt)
{
    if (owner && !owner->IsAlive()) {
        owner->Release(false);
        owner = nullptr;
    }
    const PhysicalEntityDef* d = Def();
    if ((stateFlags & kState_Killed) && object)
        object->UpdateWorld(false, false);
    if (!ScriptedEntity::PostUpdate(dt))
        return false;
    flightClock += dt;

    switch (physState) {
    case kPhys_InWorld:
        break;
    case kPhys_Deflected:
        // Sent back: the new velocity, the entity's own collision group, the
        // redirected state, and back into the world.
        if (body) {
            RigidBodySetLinearVelocity(body, field_210);
            RigidBodySetFilterInfo(body, (field_220 << 16) | (RigidBodyFilterInfo(body) & kFilterLayerMask));
            if (animScript)
                animScript->SetState(kState_Redirected);
            field_270 |= kPhys270_HitFlag9;
            SetPhysState(kPhys_InWorld);
        }
        return true;
    case kPhys_Dead:
        if (d->hasField150) {
            EntityHitRecord blast;
            const ape::Vec3 zero{0.0f, 0.0f, 0.0f, 0.0f};
            blast.SetBlast(this, 0, 0, false, transform.translation, zero, d->field_150[3], d->field_150[2],
                           d->field_150[0], d->field_150[1], renderId, uint8_t(d->field_160));
            BroadcastBlast(blast);
        }
        SetPhysState(5);
        return true;
    case 5:
        SetPhysState(kPhys_Removed);
        return false;
    default:
        return true;
    }

    // In the world.
    if (body && !RigidBodyInWorld(body)) {
        // The body was taken out from elsewhere.
        SetPhysState(5);
        contactStage = kStage_SelfDestroyed;
    } else {
        age += dt;
        if (lifetime > 0.0f && age >= lifetime) {
            if (d->defFlags & PhysicalEntityDef::kDefFlag_SurviveContact) {
                SetPhysState(kPhys_Dead);
                contactStage = kStage_Timeout;
            } else {
                SetPhysState(5);
                contactStage = kStage_Expired;
            }
        } else if (owner && d->field_130 > 0.0f && DistanceSq(owner->transform.translation, transform.translation) > d->field_130) {
            // Too far from the one that launched it.
            if (d->defFlags & PhysicalEntityDef::kDefFlag_DestroyFarFromOwner) {
                Damage(maxHealth, nullptr, 0);
                contactStage = kStage_SelfDestroyed;
            } else {
                SetPhysState(5);
                contactStage = kStage_Expired;
            }
        } else if (d->defFlags & PhysicalEntityDef::kDefFlag_KeepOnScreen) {
            float screen[4] = {};
            g_game->mainView->WorldToScreen(screen, transform.translation);
            const bool onScreen = screen[0] >= -kScreenMargin && screen[0] <= 1.0f + kScreenMargin &&
                                  screen[1] >= -kScreenMargin && screen[1] <= 1.0f + kScreenMargin;
            if (!onScreen) {
                SetPhysState(5);
                contactStage = kStage_OffScreen;
                if (object)
                    object->SetVisible(false, true);
            }
        }

        // Proximity fuse: armed within sqrt(field_134) of the target, it
        // destroys the entity after field_138 seconds.
        if (d->field_134 > 0.0f && d->field_138 > 0.0f) {
            const bool armed = fuseTime > 0.0f ||
                               (target && DistanceSq(target->transform.translation, transform.translation) < d->field_134);
            if (armed) {
                if (fuseTime == 0.0f && animScript)
                    animScript->SetStateAndUpdate(kState_FuseLit);
                fuseTime += dt;
            }
            if (d->field_138 < fuseTime) {
                Damage(maxHealth, nullptr, 0);
                contactStage = kStage_SelfDestroyed;
            }
        }
    }

    // After a bounce the speed is renewed (too slow: it breaks).
    if (field_270 & kPhys270_Reflected) {
        field_270 &= ~kPhys270_Reflected;
        const ape::Vec3 velocity = GetVelocity();
        const float speedSq = velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z;
        if (speedSq < kMinBounceSpeedSq) {
            Damage(maxHealth, nullptr, 0);
            contactStage = kStage_SelfDestroyed;
        } else if (d->field_DC > 1.0f) {
            const float scale = d->field_DC / std::sqrt(speedSq);
            SetVelocity({velocity.x * scale, velocity.y * scale, velocity.z * scale, 0.0f});
        }
    }

    FollowGround();
    UpdateFromBody(dt);

    // Spin about the up axis (field_104 rad/s).
    if (d->field_104 > 0.0f) {
        ape::Matrix34 spin;
        ape::Matrix34RotationY(d->field_104 * dt, spin);
        ape::Matrix34 local = object ? object->GetLocal() : kIdentityFrame;
        ape::Matrix34PreMultiply(local, spin);
        local.translation = {transform.translation.x, transform.translation.y, transform.translation.z, 0.0f};
        SetLocalTransform(local);
    }

    // The fly-by sound, once, when the listener comes within its range.
    if (!(field_270 & kPhys270_FlybySound) && audio::SoundNameHasDef(impactSound)) {
        const audio::SoundDef* sound = audio::SoundNameDef(impactSound);
        const ape::Vec3& listener = g_game->listener.translation;
        if (DistanceSq(listener, transform.translation) < sound->cullDistance * sound->cullDistance) {
            audio::SoundParams params;
            PlaySound(impactSound, &params, d->field_140, 0, false, false, 0);
            audio::SetRequestBusA(params, nullptr);
            audio::SetRequestBusB(params, nullptr);
            field_270 |= kPhys270_FlybySound;
        }
    }

    if (body && triggerBody && RigidBodyInWorld(triggerBody))
        RigidBodySetTransform(triggerBody, RigidBodyTransform(body));

    UpdateHoming(dt);

    if (animScript) {
        if (!(field_270 & kPhys270_Arriving) && !(stateFlags & kState_SpawnPending) &&
            flightClock > flightTime - d->launchValue) {
            field_270 |= kPhys270_Arriving;
            animScript->SetState(kState_Arriving);
        }
        if (impactReaction) {
            animScript->SetState(impactReaction);
            impactReaction = 0;
        }
    }
    if (marker)
        marker->offscreenSuppressed = fuseTime > 0.0f;
    return true;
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
    constexpr uint32_t kVar_HasContactEntity = ape::NameHash("HitEntity");
    constexpr uint32_t kVar_ContactDefName = ape::NameHash("entityType");
    constexpr uint32_t kVar_ContactSlope = ape::NameHash("HitAngle");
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

// @func 0x000F0E48 PhysicalEntity::HandleBodyContact
// What the main body (a thrown or fired object) does when it touches
// something: pass through what it must ignore, hand a projectile hit to a
// scripted entity, get reflected by entities that reflect projectiles,
// bounce, stick into what it hit, and end (be destroyed) unless the
// definition keeps it going. False when the event is not about `ownBody`.
bool PhysicalEntity::HandleBodyContact(const void* event, void* ownBody)
{
    constexpr uint32_t kTopByteMask = 0xFF000000u;   // field_270 bits 24-31: contacts are ignored
    constexpr uint32_t kImpact_Survived = ape::NameHash("Impact");  // NOTE: hash name unknown
    constexpr uint32_t kDamage_Destroy = ape::NameHash("Projectile");
    constexpr float kScreenMargin = 0.05f;

    if (!ownBody)
        return false;
    if (field_270 & kTopByteMask) {
        ContactEventDisable(event);
        return true;
    }

    // Normal pointing from the other body to ours.
    ape::Vec3 normal = ContactEventNormal(event);
    void* otherBody;
    if (ContactEventBody(event, 0) == ownBody) {
        otherBody = ContactEventBody(event, 1);
    } else if (ContactEventBody(event, 1) == ownBody) {
        otherBody = ContactEventBody(event, 0);
        normal = {-normal.x, -normal.y, -normal.z, 0.0f};
    } else {
        return false;
    }
    const float closingSpeed = -ContactEventProjectedVelocity(event);
    const ape::Vec3 contactPos = ContactEventPosition(event);
    const PhysicalEntityDef* d = Def();
    const uint32_t defFlags = d->defFlags;
    contactStage = kContact_Touching;

    auto* other = static_cast<Entity*>(RigidBodyOwner(otherBody));
    const bool otherScripted = other && other->HasTypeBit(1);
    bool otherPhysical = false;
    if (otherScripted) {
        if ((defFlags & PhysicalEntityDef::kDefFlag_IgnoreOwner) && other == owner) {
            ContactEventDisable(event);
            return true;
        }
        otherPhysical = other->HasTypeBit(13);
        if ((otherPhysical && other == this) || (ignoredTypeBit != 0 && other->HasTypeBit(ignoredTypeBit)) ||
            ((defFlags & PhysicalEntityDef::kDefFlag_PassTypeBit6) && other->HasTypeBit(6))) {
            ContactEventDisable(event);
            return true;
        }
        if (HandleScriptedContact(event, static_cast<ScriptedEntity*>(other), otherBody, normal, contactPos,
                                  closingSpeed))
            return true;
    }

    SetContactScriptVars(other, normal, contactPos);

    // Bouncing: the first surface reflects the velocity about its normal.
    if ((defFlags & PhysicalEntityDef::kDefFlag_Bounce) && !hitEntity) {
        // NOTE: slot 25 gives the value kept in field_220 (as the reflected
        // case keeps the reflector's collision group there).
        const uint32_t group = GetRenderId();
        const ape::Vec3 v = RigidBodyLinearVelocity(ownBody);
        const float twiceDot = 2.0f * (normal.x * v.x + normal.y * v.y + normal.z * v.z);
        SetPhysState(kPhys_Deflected);
        field_210 = {v.x - normal.x * twiceDot, v.y - normal.y * twiceDot, v.z - normal.z * twiceDot, 0.0f};
        field_220 = group;
        ContactEventEnable(event);
        return true;
    }

    // A physical entity that does no damage simply passes through others.
    if (otherPhysical && ProjectileDamageScale() <= 0.0f)
        ContactEventDisable(event);

    if ((defFlags & PhysicalEntityDef::kDefFlag_DropTargetOnHit) && hitEntity) {
        if (target && hitEntity == target)
            SetTarget(nullptr);
        ContactEventDisable(event);
        hitEntity = nullptr;
        contactStage = kContact_None;
        return true;
    }

    if (defFlags & PhysicalEntityDef::kDefFlag_SurviveContact) {
        impactReaction = kImpact_Survived;
        return true;
    }
    if (otherPhysical && ProjectileDamageScale() <= 0.0f) {
        if (!(defFlags & PhysicalEntityDef::kDefFlag_KeepOnScreen))
            return true;
        // Kept while it can be seen.
        if (g_game && g_game->mainView) {
            float screen[4];
            g_game->mainView->WorldToScreen(screen, Position());
            const bool onScreen = screen[0] >= -kScreenMargin && screen[0] <= 1.0f + kScreenMargin &&
                                  screen[1] >= -kScreenMargin && screen[1] <= 1.0f + kScreenMargin;
            if (onScreen)
                return true;
        }
    }

    // The contact ends the object: move it back out of the surface ...
    const float distance = ContactEventDistance(event);
    transform.translation = {transform.translation.x + normal.x * distance,
                             transform.translation.y + normal.y * distance,
                             transform.translation.z + normal.z * distance, transform.translation.pad};
    // ... optionally leave it stuck in what it hit ...
    if ((defFlags & PhysicalEntityDef::kDefFlag_StickToHit) && other && object)
        StickTo(other, otherBody);
    // ... and destroy it (and a physical entity it ran into, if asked).
    if (otherPhysical) {
        if (defFlags & PhysicalEntityDef::kDefFlag_DestroyOnPhysical)
            Damage(maxHealth, nullptr, kDamage_Destroy);
        else
            contactStage = kContact_None;
    } else {
        Damage(maxHealth, nullptr, 0);
    }
    ContactEventDisable(event);
    if (contactStage == kContact_Touching)
        contactStage = kContact_Destroyed;
    return true;
}

// Part of 0x000F0E48: the projectile hit on a scripted entity, and its
// reflection. True when the contact is fully handled.
bool PhysicalEntity::HandleScriptedContact(const void* event, ScriptedEntity* other, void* otherBody,
                                           const ape::Vec3& normal, const ape::Vec3& contactPos,
                                           float closingSpeed)
{
    constexpr uint32_t kImpact_ReflectedRandomly = ape::NameHash("reflect");
    constexpr uint32_t kListen_ProjectileContact = 0x5924BAFAu;
    constexpr uint32_t kMsg_ProjectileContact = 0xC6678E85u;
    constexpr uint64_t kClass_Player = 0x01;
    constexpr uint16_t kDefDamage_PostContact = 1u << 10;
    constexpr float kDegToRad = 0.0174533f;

    const PhysicalEntityDef* d = Def();
    EntityHitRecord hit;
    hit.source = owner ? owner : this;
    hit.reaction = d->field_14C;
    hit.damageBits = uint16_t(d->damageTypes | ((field_270 & kPhys270_HitFlag9) ? 0x200u : 0u));
    hit.flags = uint16_t((4u << 13) | EntityHitRecord::kHit_Deferrable);   // category 4: projectile
    if (hit.source->classBits & kClass_Player)
        hit.flags |= EntityHitRecord::kHit_FromPlayer;
    hit.vec10 = contactPos;
    hit.data.projectile.direction = {-normal.x, -normal.y, -normal.z, 0.0f};
    hit.data.projectile.impactSpeed = closingSpeed;
    hit.data.projectile.damage = d->field_C8;
    hit.data.projectile.otherCollidable = otherBody;
    hit.data.projectile.flag3C = (d->defFlags & PhysicalEntityDef::kDefFlag_HitFlag3C) != 0;

    const auto* otherDef = static_cast<const ScriptedEntityDef*>(other->def);
    if (otherDef && (otherDef->damageFlags & kDefDamage_PostContact)) {
        // The argument tells which body was hit: its address, here the low
        // half of it, as DamageMoverActor keeps for the part it counts for.
        PostToListeners(this, kListen_ProjectileContact, kMsg_ProjectileContact,
                        uint32_t(reinterpret_cast<uintptr_t>(otherBody)));
    }
    if (!(hit.source->flags & kEnt_Alive))
        hit.source = this;

    const bool reflectable = (d->defFlags & PhysicalEntityDef::kDefFlag_Reflectable) != 0;
    if (!reflectable || !other->ReflectsProjectiles()) {
        // An ordinary hit.
        other->OnHitCategory4(hit);
        hitEntity = other;
        contactStage = kContact_HitEntity;
        return false;
    }

    if (other->ReflectsProjectilesRandomly()) {
        impactReaction = kImpact_ReflectedRandomly;
        ContactEventEnable(event);
        field_270 |= kPhys270_Reflected;
        return true;
    }

    // Sent straight back when it comes in within the reflector's cone
    // (around its forward axis).
    const float halfCone = other->ProjectileReflectAngle() * 0.5f * kDegToRad;
    const ape::Vec3 v = RigidBodyLinearVelocity(body);
    const float speed = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (speed <= 0.0f) {
        ContactEventEnable(event);
        return true;
    }
    const float newSpeed = speed * other->ProjectileReflectVelScalar();
    const uint32_t group = RigidBodyCollisionGroup(otherBody);
    const ape::Vec3 back = {-v.x / speed * newSpeed, -v.y / speed * newSpeed, -v.z / speed * newSpeed, 0.0f};
    const float backLen = std::sqrt(back.x * back.x + back.y * back.y + back.z * back.z);
    const ape::Vec3& forward = other->transform.zAxis;
    float cosAngle = backLen > 0.0f ? (back.x * forward.x + back.y * forward.y + back.z * forward.z) / backLen : 1.0f;
    cosAngle = std::fmax(-1.0f, std::fmin(1.0f, cosAngle));
    if (std::acos(cosAngle) <= halfCone || other->ReflectsProjectilesRandomly()) {
        SetPhysState(kPhys_Deflected);
        field_210 = back;
        field_220 = group;
    }
    ContactEventEnable(event);
    return true;
}

// Part of 0x000F0E48: attaches the object to the object (or bone) of
// `other` that owns `otherBody`, keeping its current world placement.
void PhysicalEntity::StickTo(Entity* other, void* otherBody)
{
    int32_t bone = -1;
    ape::world::ApeObj* parent = other->ObjectForCollidable(otherBody, &bone);
    if (!parent)
        return;
    ape::Matrix34 local;
    if (bone >= 0)
        local = other->BoneTransform(bone, true, true);
    else
        local = parent->GetWorld();
    ape::Matrix34InvertRigid(local);
    ape::Matrix34PreMultiply(local, transform);   // our world transform, then into the parent's space
    parent->AttachChild(object, int16_t(bone));
    object->SetLocal(local);
    object->MarkDirty();
}

// @func 0x000EFFE4 PhysicalEntity::HandleTriggerContact
// The trigger body never collides; when it touches another physical
// entity (type bits 1 and 13) both are destroyed outright.
bool PhysicalEntity::HandleTriggerContact(const void* event, void* ownBody)
{
    constexpr uint32_t kDamage_Destroy = ape::NameHash("Projectile");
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
        PhysicsReleaseAction(action);
        PhysicsReleaseAction(action2);
        action = action2 = nullptr;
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

// @func 0x000EF750 PhysicalEntity::SteeringForce
// Without a live target the entity picks up the one its owner tracks and
// steers nowhere. With one (unless the definition keeps its target and
// steers itself):
//  * farther than the definition's near distance (+0x118) and more than 1
//    degree off the forward axis: a sideways pull of m v^2 / turn radius
//    (+0x114) towards the target;
//  * below the cruise speed (+0x268): a push along the velocity (forward
//    when still) of the speed shortfall times the definition's gain (+0x128)
//    and the mass.
// Definitions that keep their target without the steering action home in
// instead: a pull of a tenth of the offset (at most 20 units long) plus the
// speed setting (+0x120) along the velocity, over the mass.
ape::Vec3 PhysicalEntity::SteeringForce()
{
    const PhysicalEntityDef* d = Def();
    const ape::Vec3 zero = {0.0f, 0.0f, 0.0f, 0.0f};
    if (!target || !target->IsAlive()) {
        if (owner) {
            Entity* tracked = owner->GetTrackedTarget();
            if (tracked != target)
                SetTarget(tracked);
        }
        return zero;
    }
    const float mass = body ? RigidBodyMass(body) : 0.0f;
    const ape::Vec3& position = transform.translation;

    if (d->defFlags & PhysicalEntityDef::kDefFlag_KeepTarget) {
        if (d->defFlags & PhysicalEntityDef::kDefFlag_SecondAction)
            return zero;
        ape::Vec3 offset = target->GetAimPoint();
        offset = {offset.x - position.x, offset.y - position.y, offset.z - position.z, 0.0f};
        const float distance = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
        constexpr float kMaxReach = 20.0f;
        if (distance > kMaxReach) {
            const float s = kMaxReach / distance;
            offset = {offset.x * s, offset.y * s, offset.z * s, 0.0f};
        }
        ape::Vec3 dir = GetVelocity();
        const float speed = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
        dir = {dir.x / speed, dir.y / speed, dir.z / speed, 0.0f};
        // NOTE: the console subtracts the length of the normalised velocity
        // (1), not the speed.
        const float push = d->field_120 - 1.0f;
        return {(0.1f * offset.x + push * dir.x) / mass, (0.1f * offset.y + push * dir.y) / mass,
                (0.1f * offset.z + push * dir.z) / mass, 0.0f};
    }

    ape::Vec3 force = zero;
    ape::Vec3 forward = transform.zAxis;
    ape::Vec3 toTarget = target->GetAimPoint();
    toTarget = {toTarget.x - position.x, toTarget.y - position.y, toTarget.z - position.z, 0.0f};
    const float distSq = toTarget.x * toTarget.x + toTarget.y * toTarget.y + toTarget.z * toTarget.z;
    if (d->field_118 * d->field_118 < distSq) {
        const float dist = std::sqrt(distSq);
        const ape::Vec3 dir = {toTarget.x / dist, toTarget.y / dist, toTarget.z / dist, 0.0f};
        static const float kCosOneDegree = std::cos(0.0174532925f);
        if (dir.x * forward.x + dir.y * forward.y + dir.z * forward.z < kCosOneDegree) {
            ape::Vec3 side = {dir.x - forward.x, dir.y - forward.y, dir.z - forward.z, 0.0f};
            const float len = std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
            side = {side.x / len, side.y / len, side.z / len, 0.0f};
            const ape::Vec3 v = GetVelocity();
            const float pull = mass * (v.x * v.x + v.y * v.y + v.z * v.z) / d->field_114;
            force = {side.x * pull, side.y * pull, side.z * pull, 0.0f};
        }
    }
    const ape::Vec3 v = GetVelocity();
    const float speedSq = v.x * v.x + v.y * v.y + v.z * v.z;
    const float shortfall = flightSpeed - std::sqrt(speedSq);
    if (shortfall > 0.0f) {
        const float push = d->field_128 * shortfall * (body ? RigidBodyMass(body) : 0.0f);
        const ape::Vec3 velocity = GetVelocity();
        const float vSq = velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z;
        if (vSq > 0.01f) {
            const float vLen = std::sqrt(vSq);
            forward = {velocity.x / vLen, velocity.y / vLen, velocity.z / vLen, 0.0f};
        }
        force = {force.x + forward.x * push, force.y + forward.y * push, force.z + forward.z * push, 0.0f};
    }
    return force;
}

// Makes the body action (the console builds an hkpUnaryAction, 0x008FFEA0,
// with one of the two vtables below).
// @func 0x00748640 PhysicalEntityGravityAction::applyAction
// @func 0x00748880 PhysicalEntitySteeringAction::applyAction
// Kind 0 adds (gravity scale - 1) x gravity x mass each step, so the body
// falls with the definition's gravity scale; kind 1 applies the entity's
// steering force.
void* PhysicalEntityCreateAction(void* body, void* owner, int kind)
{
    auto* entity = static_cast<PhysicalEntity*>(owner);
    if (kind == 0) {
        return CreateBodyForceAction(body, [entity, body]() {
            const float extra = (entity->Def()->gravityScale - 1.0f) * RigidBodyMass(body);
            return ape::Vec3{0.0f, PhysicsWorldGravity() * extra, 0.0f, 0.0f};
        });
    }
    return CreateBodyForceAction(body, [entity]() { return entity->SteeringForce(); });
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

// @func 0x00748238 PhysicalEntity::GetRigidBody
void* PhysicalEntity::GetRigidBody() { return body; }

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
// flightSpeed. Null when the definition spawned nothing physical.
Entity* SpawnProjectile(float speed, EntityDef* def, Entity* owner, const ape::Matrix34& transform,
                        const ape::Vec3& direction, uint32_t group, Entity* target, const ape::Matrix34* aim,
                        bool keepSpeed)
{
    if (!def)
        return nullptr;
    const auto* physDef = static_cast<const PhysicalEntityDef*>(def);
    if (!physDef->templateBody)
        return nullptr;

    const char* name = ape::TempFormat("EntityCompWeapon_Proj_%i", g_projectileCounter++);
    objects::PhysicalEntityPlacement placement(100.0f, name, def, nullptr, transform, ape::world::kWorldUnitScale,
                                               true, false);
    placement.flags |= EntityPlacement::kPlace_Physical;
    placement.settings.velocity = {direction.x * speed, direction.y * speed, direction.z * speed, 0.0f};
    placement.settings.rotation = {physDef->angles.x, physDef->angles.y, physDef->angles.z, 0.0f};
    std::memcpy(&placement.settings.gravityScalar, &physDef->field_148, sizeof(physDef->field_148));   // the word as it is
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
        projectile->flightSpeed = speed;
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
    if (!def->templateBody)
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
    if (!def->templateBody)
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
    constexpr uint32_t kState_Shoved = ape::NameHash("deflect");
    void* rigidBody = GetRigidBody();
    RigidBodyActivate(rigidBody);
    RigidBodyApplyForce(rigidBody, kShoveTime, {force.x, force.y, force.z, 0.0f});
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(GetAnimScript());
    if (!script)
        return;
    const ape::ApeAnimScriptState* state = script->GetState();
    if (!state || state->GetNameHash() != kState_Shoved)
        script->SetStateAndUpdate(kState_Shoved);
}

// @func 0x00755E30 PhysicalEntity::HitEntityName
uint32_t PhysicalEntity::HitEntityName() const
{
    return hitEntity ? hitEntity->nameHash : 0;
}

} // namespace entity
} // namespace sly
