// openTIT - The definition of Bentley's remote gadgets ("BentleyRemote",
// 0x00203380-0x00203E70).
#include "sly/entity/MiscEntities.h"

#include "sly/components/TargetingComponent.h"
#include "sly/components/WheelchairComponent.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/game/GameMath.h"
#include "sly/levels/ai/AIController.h"
#include "agl/AglParticleProps.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeDefTypes.h"

#include <algorithm>
#include <cmath>

#include "sly/entity/BoneAttach.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/game/GameMessages.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/EntityInterfaces.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/AudioSystem.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/tuning/RemoteItemTuning.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeWorldMath.h"

#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kAttr_Type = ape::NameHash("Type");
constexpr uint32_t kAttr_MaxInstances = ape::NameHash("MaxInstances");  // NOTE: name read from the hash
constexpr uint32_t kAttr_Lifetime = ape::NameHash("LifetimeMax");
constexpr uint32_t kAttr_ColRadius = ape::NameHash("ColRadius");
constexpr uint32_t kAttr_Mass = ape::NameHash("Mass");
constexpr uint32_t kAttr_Restitution = ape::NameHash("restitution");
constexpr uint32_t kAttr_Friction = ape::NameHash("friction");
constexpr uint32_t kAttr_GravityFactor = ape::NameHash("GravityScalar");
constexpr uint32_t kAttr_LinearDamping = ape::NameHash("linearDamping");
constexpr uint32_t kAttr_AngularDamping = ape::NameHash("angularDamping");
constexpr uint32_t kAttr_Sound = 0x5D1A6CBAu;
constexpr uint32_t kAttr_Projectile = ape::NameHash("projectile");
// Names of the six remote kinds (0x00AD2C54). NOTE: the strings are not in
// the executable.
constexpr uint32_t kRemoteTypeNames[6] = {ape::NameHash("Bomb_Explosive"), ape::NameHash("bomb_sleep"), ape::NameHash("bomb_electric"),
                                          ape::NameHash("bomb_confusion"), ape::NameHash("Bomb_Shrink"), ape::NameHash("defensepod")};
} // namespace

// The class defaults (inline in the factory and the parser).
BentleyRemoteDefDesc::BentleyRemoteDefDesc(const EntityDefDesc& loader)
    : ScriptedEntityDefDesc(kDefClass_Scripted | BentleyRemoteDef::kClassBit, loader)
{
}

// @func 0x00203718 BentleyRemoteDefDesc::Parse
void BentleyRemoteDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                 const EntityDef* parent)
{
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);

    // Defaults: the class's, or the parent remote's (a parent of another
    // class only earns a warning, stripped).
    BentleyRemoteDefDesc defaults(loader);
    uint32_t soundDefault = 0;
    uint32_t projectileDefault = 0;
    if (parent && (parent->classBits & BentleyRemoteDef::kClassBit)) {
        const auto* remote = static_cast<const BentleyRemoteDef*>(parent);
        defaults.remoteType = remote->remoteType;
        defaults.maxInstances = remote->maxInstances;
        defaults.lifetime = remote->lifetime;
        if (remote->body) {
            const RigidBodyMaterial material = RigidBodyGetMaterial(remote->body);
            defaults.radius = RigidBodySphereRadius(remote->body);
            defaults.mass = material.mass;
            defaults.friction = material.friction;
            defaults.restitution = material.restitution;
            defaults.gravityFactor = material.gravityFactor;
            defaults.linearDamping = material.linearDamping;
            defaults.angularDamping = material.angularDamping;
        }
        soundDefault = ape::HashNameNoCase(audio::SoundNameDebugString(remote->sound));
        projectileDefault = remote->projectile;
    }

    elem->GetEnum(kAttr_Type, &remoteType, kRemoteTypeNames, 6, defaults.remoteType);
    elem->GetInt(kAttr_MaxInstances, &maxInstances, defaults.maxInstances);
    elem->GetFloat(kAttr_Lifetime, &lifetime, defaults.lifetime);
    elem->GetFloat(kAttr_ColRadius, &radius, defaults.radius);
    elem->GetFloat(kAttr_Mass, &mass, defaults.mass);
    elem->GetFloat(kAttr_Restitution, &restitution, defaults.restitution);
    elem->GetFloat(kAttr_Friction, &friction, defaults.friction);
    elem->GetFloat(kAttr_GravityFactor, &gravityFactor, defaults.gravityFactor);
    elem->GetFloat(kAttr_LinearDamping, &linearDamping, defaults.linearDamping);
    elem->GetFloat(kAttr_AngularDamping, &angularDamping, defaults.angularDamping);
    elem->GetHash(kAttr_Sound, &sound, soundDefault);
    elem->GetHash(kAttr_Projectile, &projectile, projectileDefault);
}

// @func 0x00203380 BentleyRemoteDef::BentleyRemoteDef
BentleyRemoteDef::BentleyRemoteDef(const BentleyRemoteDefDesc& desc)
    : ScriptedEntityDef(desc), remoteType(static_cast<uint8_t>(desc.remoteType)),
      maxInstances(static_cast<uint16_t>(desc.maxInstances)), lifetime(desc.lifetime), projectile(desc.projectile)
{
    body = BentleyRemoteDefCreateBody(desc.radius, desc.mass, desc.restitution, desc.friction, desc.gravityFactor,
                                      desc.linearDamping, desc.angularDamping);
    sound = audio::CreateSoundName(desc.sound, 0);
}

// @func 0x00203614 BentleyRemoteDef::~BentleyRemoteDef
// @func 0x00203678 BentleyRemoteDef::~BentleyRemoteDef (deleting)
BentleyRemoteDef::~BentleyRemoteDef()
{
    HavokRelease(body);
    audio::SoundNameRelease(sound);
}

// @func 0x00203E70 BentleyRemoteDef::GetBounds
void BentleyRemoteDef::GetBounds(ape::Aabb& out) const
{
    if (body)
        HavokShapeLocalAabb(RigidBodyShape(body), out);
    else
        EntityDefBaseBounds(this, out);
}

// @func 0x00204660 BentleyRemoteDef::Spawn
Entity* BentleyRemoteDef::Spawn(EntityPlacement* placement)
{
    constexpr uint32_t kRemoteLayers = 4;
    constexpr uint32_t kRemoteStateData = 0x20;
    constexpr uint32_t kType_Remote = 1u << 12;
    objects::RigidEntityB19198InstanceDesc desc(kRemoteLayers, kRemoteStateData, InstanceName(placement), this,
                                                nullptr, "", ape::world::kWorldIdentity,
                                                ape::world::kWorldUnitScale, true, false, false, true, false, true,
                                                false, false, 0, 0xFF, 0);
    desc.typeBits[0] |= kType_Remote;
    placement->FillInstanceDesc(desc);
    auto* remote = new RigidEntityB19198(desc);
    remote->OnSpawn();
    return remote;
}

// -- the remote entity -----------------------------------------------------------

namespace {
constexpr uint32_t kVar_Seeker = ape::NameHash("SEEKER");
constexpr uint32_t kVar_Power = ape::NameHash("POWER");
// Ability of the user that powers the remote up. NOTE: entry 104 of the
// ability table (named "CombatUp14" there).
constexpr int kAbility_RemotePower = 104;

void SetScriptInt(ape::ApeAnimScriptInstance* script, uint32_t name, int32_t value)
{
    ape::ApeAnimScriptVar* var = script->FindVar(name);
    if (var && var->GetType() == ape::AnimScriptVarType::Int)
        static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(value);
}
} // namespace

// @func 0x002040A0 RigidEntityB19198::RigidEntityB19198
RigidEntityB19198::RigidEntityB19198(const objects::RigidEntityB19198InstanceDesc& desc)
    : RigidBodyEntity(desc)
{
    groupBits = (desc.field_F8[0] ? kRemote_Flag31 : 0u) | (desc.field_F8[1] ? kRemote_NoLifetime : 0u) |
                (desc.field_F8[2] ? kRemote_Seeker : 0u) |
                (static_cast<uint32_t>(desc.settings.field_20) & kRemote_GroupMask);
    field_D0 = 0.0f;

    const auto* remoteDef = static_cast<const BentleyRemoteDef*>(def);
    rigidBody = RigidBodyClone(remoteDef->body, object ? object->GetName() : "<unknown>");
    RigidBodySetTransform(rigidBody, desc.transform);
    RigidBodySetLinearVelocity(rigidBody, desc.settings.field_00);
    RigidBodySetAngularVelocity(rigidBody, desc.settings.rotation);
    RigidBodySetProperty(rigidBody, physics::kProp_OwnerType, physics::kOwner_Entity);
    RigidBodySetProperty(rigidBody, physics::kProp_OwnerPtr, reinterpret_cast<uintptr_t>(static_cast<Entity*>(this)));
    RigidBodyAddContactListener(rigidBody, static_cast<EntityInterface17C*>(this));
    RigidBodyAddEntityListener(rigidBody, static_cast<EntityInterface180*>(this));

    // The user (one reference held).
    if (linkedA)
        linkedA->Release(false);
    linkedA = desc.field_F4;
    if (linkedA)
        linkedA->AddRef();

    if (animScript) {
        SetScriptInt(animScript, kVar_Seeker, (groupBits & kRemote_Seeker) ? 1 : 0);
        if (animScript->FindVar(kVar_Power) && linkedA && linkedA->HasTypeBit(3)) {
            const auto* user = static_cast<const Character*>(linkedA);
            SetScriptInt(animScript, kVar_Power, user->abilities.IsUsable(kAbility_RemotePower) ? 1 : 0);
        }
    }
    RigidBodyAddToWorld(rigidBody, ~0u);
}

namespace {
constexpr uint32_t kType_Blast = ape::NameHash("Blast");
constexpr uint32_t kType_Environment = ape::NameHash("environmental");
constexpr uint32_t kType_Projectile = ape::NameHash("projectile");
constexpr uint32_t kReaction_04E8CCF7 = ape::NameHash("Water");
constexpr uint32_t kTypeBit_28 = 28;
constexpr int kState_Knocked = 4;   // NOTE: layer 0 state set by the special knock; name assumed

bool BodyMovable(void* body)
{
    if (!body)
        return false;
    const uint8_t motion = RigidBodyMotionType(body);
    return motion != 5 && motion != 4;   // neither fixed nor keyframed
}

ape::Vec3 Scaled(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }

// The hit is fatal when the damage left no health.
void MarkFatal(EntityHitRecord& hit, bool alive)
{
    hit.flags = alive ? uint16_t(hit.flags & ~EntityHitRecord::kHit_Fatal)
                      : uint16_t(hit.flags | EntityHitRecord::kHit_Fatal);
}
} // namespace

// @func 0x002084C0 RigidEntityB19198::OnHitCategory2
void RigidEntityB19198::OnHitCategory2(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit))
        return;
    const auto& blast = hit.data.blast;
    float falloff = 1.0f;
    if (blast.innerRadius < blast.outerRadius && blast.innerRadius < blast.distance)
        falloff = (blast.outerRadius - blast.distance) / (blast.outerRadius - blast.innerRadius);
    const float push = blast.force * g_bRemoteDamageBlastImp * falloff;
    if (BodyMovable(rigidBody) && !(groupBits & kRemote_Stuck) && push != 0.0f)
        RigidBodyApplyImpulse(rigidBody, Scaled(blast.pushDirection, push));
    const float amount = blast.damage * falloff * g_bRemoteDamageBlastDmg;
    if (amount > 0.0f)
        Damage(amount, hit.source, kType_Blast);
    hit.flags |= EntityHitRecord::kHit_Fatal;
}

// @func 0x00208730 RigidEntityB19198::OnHitCategory3
void RigidEntityB19198::OnHitCategory3(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit))
        return;
    const bool specialSource = hit.source && hit.source->HasTypeBit(kTypeBit_28);
    if (specialSource && hit.reaction == kReaction_04E8CCF7) {
        SetState(0, kState_Knocked);
        return;
    }
    const float push = hit.data.knock.knockback * g_bRemoteDamageEnvImp;
    if (rigidBody && BodyMovable(rigidBody) && push != 0.0f)
        RigidBodyApplyImpulse(rigidBody, Scaled(hit.vec10, push));
    // Entities of type bit 28 hurt at full strength.
    const float scale = specialSource ? 1.0f : float(g_bRemoteDamageEnvDmg);
    const float amount = hit.data.knock.amount * scale;
    if (amount > 0.0f)
        MarkFatal(hit, Damage(amount, hit.source, kType_Environment));
}

// @func 0x002089B0 RigidEntityB19198::OnHitCategory4
void RigidEntityB19198::OnHitCategory4(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit))
        return;
    const float amount = hit.data.projectile.damage * g_bRemoteDamageProjDmg;
    if (amount > 0.0f)
        MarkFatal(hit, Damage(amount, hit.source, kType_Projectile));
}

namespace {
constexpr uint32_t kType_Impact = ape::NameHash("Impact");  // NOTE: damage type of collisions (name unknown)
constexpr uint32_t kType_Melee = ape::NameHash("Melee");  // NOTE: damage type of melee hits (name unknown)
constexpr uint32_t kLayer_NoStick = 16;             // collision layer the remote ignores
constexpr uint32_t kTypeBit_Stickable = 1;          // entities the remote can stick to...
constexpr uint32_t kTypeBit_NotStickable = 12;      // ...unless they are remotes themselves
constexpr uint32_t kTypeBit_Character = 3;          // has a skeleton to stick to / a user that can kick
constexpr uint32_t kEnt_StickTargetMask = 0x3u << 22;   // NOTE: entity flag bits 22-23 (meaning unknown)
constexpr uint64_t kClass_KickTargeting = 0x8000;   // NOTE: user class bit 15 while its targeting looks for a kick target
constexpr int kAbility_RemoteKick = 94;             // NOTE: entry 94 ("CombatUp4")
constexpr int kAbility_RemoteKickAtTarget = 95;     // NOTE: entry 95 ("CombatUp5")
constexpr uint32_t kTargetKind_Kick = 2;
constexpr float kDegToRad = 0.017453292f;
constexpr uint8_t kRemoteType_Pod = 5;

ape::Vec3 V3Sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }

// Direction `horizontal` (only its x and z are used) raised by the kick angle.
ape::Vec3 KickDirection(const ape::Vec3& horizontal)
{
    const float angle = float(g_bRemoteKickAngle) * kDegToRad;
    const float length = std::sqrt(horizontal.x * horizontal.x + horizontal.z * horizontal.z);
    const float flat = std::cos(angle) / length;
    return {horizontal.x * flat, std::sin(angle), horizontal.z * flat, 0.0f};
}
} // namespace

// Characters can be stuck to unless an AI drives their transform or (for a
// remote that was not kicked) they are neither helpless nor unaware of the
// player.
bool RigidEntityB19198::CanStickTo(Entity* enemy) const
{
    if (enemy == linkedA || !(enemy->flags & kEnt_StickTargetMask))
        return false;
    auto* controller = dynamic_cast<levels::ai::AIController*>(enemy->listener);
    if (!controller)
        return true;
    if (controller->WritesEntityTransform())
        return false;
    if ((groupBits & kRemote_Kicked) || controller->IsHelpless())
        return true;
    return !controller->IsCalm() && !controller->IsEngaged();
}

// The remote keeps its place relative to the enemy's world object or, for
// characters, to the nearest limb.
void RigidEntityB19198::StickToEntity(Entity* enemy)
{
    ape::world::ApeObj* object = enemy->object;
    ape::Matrix34 toObject;
    ape::Matrix34InverseRigid(toObject, object->GetWorld());
    ape::Matrix34 local = transform;
    ape::Matrix34PostMultiply(local, toObject);
    stick.entity = enemy;
    stick.body = nullptr;
    stick.object = object;
    stick.bone = -1;
    stick.point = local.translation;
    ape::QuatFromMatrix34(stick.rotation, local);
    if (enemy->HasTypeBit(kTypeBit_Character))
        AttachToNearestLimb(*enemy, transform, RigidBodySphereRadius(rigidBody), stick.bone, stick.point,
                            stick.rotation);
    groupBits |= kRemote_StickPending;
}

// The remote lies flat on the surface (its up along the contact normal),
// kept relative to the body it hit.
void RigidEntityB19198::StickToBody(void* body, const ape::Vec3& normal)
{
    const ape::Matrix34 onSurface = FrameFromUpAndForward(normal, transform.zAxis, transform.translation);
    ape::Matrix34 toBody;
    ape::Matrix34InverseRigid(toBody, RigidBodyTransform(body));
    ape::Matrix34 local = onSurface;
    ape::Matrix34PostMultiply(local, toBody);
    stick.entity = static_cast<Entity*>(RigidBodyOwner(body));
    stick.body = body;
    stick.object = nullptr;
    stick.bone = -1;
    stick.point = local.translation;
    ape::QuatFromMatrix34(stick.rotation, local);
    groupBits |= kRemote_StickPending;
}

// @func 0x00207290 RigidEntityB19198::OnHitCategory0
void RigidEntityB19198::OnHitCategory0(EntityHitRecord& hit)
{
    void* other = const_cast<void*>(hit.data.collision.otherCollidable);
    if (other && (RigidBodyFilterInfo(other) & 0x1Fu) == kLayer_NoStick)
        return;
    if (!ReceiveHit(hit))
        return;

    const auto armed = [this] {
        return (groupBits & kRemote_Flag31) && !(groupBits & (kRemote_StickPending | kRemote_Stuck));
    };
    Entity* enemy = hit.source;
    if (enemy && enemy->HasTypeBit(kTypeBit_Stickable) && !enemy->HasTypeBit(kTypeBit_NotStickable) &&
        CanStickTo(enemy) && armed())
        StickToEntity(enemy);

    // Fixed and keyframed surfaces steeper than the minimum slope, unless the
    // collision came from something an AI or another listener drives.
    if (armed() && other && !BodyMovable(other) && !(enemy && enemy->listener)) {
        const ape::Vec3 normal{hit.data.collision.normalX, hit.data.collision.normalUp, hit.data.collision.normalZ,
                               0.0f};
        const float slope = std::acos(std::clamp(std::fabs(normal.y), -1.0f, 1.0f));
        if (slope >= float(g_bRemoteStickySlopeMin) * kDegToRad)
            StickToBody(other, normal);
    }

    const float excess = std::max(hit.data.collision.speed - float(g_bRemoteDamageImpactVelMin), 0.0f);
    const float amount = std::min(excess * float(g_bRemoteDamageImpactDmg), float(g_bRemoteDamageImpactDmgMax));
    if (amount > 0.0f)
        MarkFatal(hit, Damage(amount, hit.source, kType_Impact));
}

// The kick sends the remote along the user's facing, raised by the kick
// angle, or with the second upgrade on a launch arc at the next target the
// user's targeting finds in the direction of the remote.
void RigidEntityB19198::Kick(Character* user)
{
    ape::Vec3 direction = KickDirection(user->transform.zAxis);
    auto* targeting = user->AbilityUsable(kAbility_RemoteKickAtTarget)
                          ? static_cast<components::TargetingComponent*>(user->GetComponent194())
                          : nullptr;
    if (targeting) {
        // Aim from the user's aim frame turned towards the remote.
        ape::Matrix34 aim = targeting->AimFrame();
        const ape::Vec3 toRemote = V3Sub(transform.translation, aim.translation);
        ape::Vec3Cross(aim.xAxis, aim.yAxis, toRemote);
        ape::Vec3Normalize(aim.xAxis);
        ape::Vec3Cross(aim.zAxis, aim.xAxis, aim.yAxis);
        targeting->frame = &aim;
        user->classBits |= kClass_KickTargeting;
        targeting->Update(0.0f);
        user->classBits &= ~kClass_KickTargeting;
        targeting->frame = nullptr;

        if (Entity* target = targeting->NextTarget(kTargetKind_Kick, nullptr)) {
            const ape::Vec3 targetPoint = target->GetAimPoint();
            const ape::Vec3 kZero{0.0f, 0.0f, 0.0f, 0.0f};
            const LaunchAtSpeedQuery launch(transform.translation, kZero, targetPoint, kZero,
                                            float(g_bRemoteKickSpeed), GetGravityFactor() * PhysicsWorldGravity(),
                                            7, false);
            float flightTime = 0.0f;
            if (!LaunchAtSpeed(launch, direction, flightTime))
                direction = KickDirection(V3Sub(target->GetAimPoint(), user->transform.translation));
        }
    }

    // The impulse that gives the remote the kick velocity.
    const float speed = float(g_bRemoteKickSpeed);
    const ape::Vec3 velocity = RigidBodyLinearVelocity(rigidBody);
    const ape::Vec3 change{direction.x * speed - velocity.x, direction.y * speed - velocity.y,
                           direction.z * speed - velocity.z, 0.0f};
    const float mass = RigidBodyAsBody(rigidBody)->Mass();
    RigidBodyActivate(rigidBody);
    RigidBodyApplyImpulse(rigidBody, Scaled(change, mass));
    groupBits |= kRemote_Kicked | kRemote_Flag25;
}

// @func 0x00207C58 RigidEntityB19198::OnHitCategory1
void RigidEntityB19198::OnHitCategory1(EntityHitRecord& hit)
{
    if (!ReceiveHit(hit))
        return;
    const auto* remoteDef = static_cast<const BentleyRemoteDef*>(def);
    if (hit.source == linkedA && BodyMovable(rigidBody) && remoteDef->remoteType != kRemoteType_Pod && linkedA &&
        linkedA->HasTypeBit(kTypeBit_Character)) {
        auto* user = static_cast<Character*>(linkedA);
        if (user->AbilityUsable(kAbility_RemoteKick) || user->AbilityUsable(kAbility_RemoteKickAtTarget)) {
            Kick(user);
            hit.flags &= ~EntityHitRecord::kHit_Fatal;
            return;
        }
    }

    const float push = hit.data.impact.push * float(g_bRemoteDamageMeleeImp);
    if (BodyMovable(rigidBody) && push != 0.0f) {
        const ape::Vec3 away{-hit.data.impact.direction.x, -hit.data.impact.direction.y,
                             -hit.data.impact.direction.z, 0.0f};
        RigidBodyActivate(rigidBody);
        RigidBodyApplyPointImpulse(rigidBody, Scaled(away, push), hit.vec10);
    }
    const float amount = hit.data.impact.damage * float(g_bRemoteDamageMeleeDmg);
    if (amount > 0.0f)
        MarkFatal(hit, Damage(amount, hit.source, kType_Melee));
}

// @func 0x00206580 RigidEntityB19198::PostUpdate
bool RigidEntityB19198::PostUpdate(float dt)
{
    constexpr uint32_t kScriptState_Stuck = ape::NameHash("Attach");  // NOTE: state name unknown
    constexpr uint32_t kMsg_RemoteStuck = 0xF0DDDE46u;      // NOTE: message name unknown
    if (!ScriptedEntity::PostUpdate(dt))
        return false;
    if (health <= 0.0f && !(stateFlags & kState_Killed))
        return false;
    if ((groupBits & kRemote_Stuck) && stick.entity && !(stick.entity->flags & kEnt_Alive))
        return false;
    if (!RigidBodyInWorld(rigidBody))
        return false;

    if (groupBits & kRemote_StickPending) {
        // Collide like what it stuck to.
        uint32_t group = groupBits & kRemote_GroupMask;
        if (stick.entity) {
            if (auto* physics = static_cast<components::PhysicsComponent*>(stick.entity->GetComponent00()))
                group = physics->filterInfo >> 16;
            else if (stick.body)
                group = RigidBodyFilterInfo(stick.body) >> 16;
        } else if (stick.body) {
            group = RigidBodyFilterInfo(stick.body) >> 16;
        }
        RigidBodyStoreFilterInfo(rigidBody, (RigidBodyFilterInfo(rigidBody) & 0x1Fu) | (group << 16));
        if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(GetAnimScript()))
            script->SetState(kScriptState_Stuck);
        groupBits = (groupBits | kRemote_Stuck) & ~kRemote_StickPending;
        if (stick.entity)
            PostGameMessage(this, stick.entity, kMsg_RemoteStuck, 0, true);
    }

    if (groupBits & kRemote_Stuck) {
        // The frame the stick record is relative to.
        ape::Matrix34 base;
        if (stick.body) {
            base = RigidBodyTransform(stick.body);
        } else if (stick.bone >= 0) {
            base = stick.object->GetSkeleton()->model[stick.bone];
            ape::Matrix34PostMultiply(base, stick.object->GetWorld());
        } else {
            base = stick.object->GetWorld();
        }
        ape::Vec3 point;
        ape::Matrix34TransformPoint(point, stick.point, base);
        base.translation = point;
        ape::Matrix34 rotation;
        ape::Matrix34FromQuat(rotation, stick.rotation, {0.0f, 0.0f, 0.0f, 0.0f});
        ape::Matrix34PreMultiply(base, rotation);
        ape::Matrix34NormalizeAxes(base);
        RigidBodySetTransform(rigidBody, base);
    }

    const ape::Matrix34 bodyFrame = RigidBodyTransform(rigidBody);
    transform.xAxis = {bodyFrame.xAxis.x, bodyFrame.xAxis.y, bodyFrame.xAxis.z, transform.xAxis.pad};
    transform.yAxis = {bodyFrame.yAxis.x, bodyFrame.yAxis.y, bodyFrame.yAxis.z, transform.yAxis.pad};
    transform.zAxis = {bodyFrame.zAxis.x, bodyFrame.zAxis.y, bodyFrame.zAxis.z, transform.zAxis.pad};
    transform.translation = {bodyFrame.translation.x, bodyFrame.translation.y, bodyFrame.translation.z,
                             transform.translation.pad};
    return true;
}

// @func 0x00206FF0 RigidEntityB19198::SetBodyAngularVelocity
void RigidEntityB19198::SetBodyAngularVelocity(const ape::Vec3& velocity)
{
    if (RigidBodyInWorld(rigidBody) && BodyMovable(rigidBody))
        RigidBodySetAngularVelocity(rigidBody, velocity);
}

// @func 0x00208DE0 RigidEntityB19198::OnContact
// @func 0x0020920C RigidEntityB19198::OnContact (contact listener thunk)
void RigidEntityB19198::OnContact(const void* event)
{
    constexpr uint32_t kLayer_Ignored = 5;
    constexpr uint32_t kLayer_16 = 16;
    constexpr uint32_t kLayer_24 = 24;
    constexpr uint64_t kClass_Player = 1;
    const float speed = -ContactEventProjectedVelocity(event);
    void* bodyA = ContactEventBody(event, 0);
    void* bodyB = ContactEventBody(event, 1);
    ape::Vec3 normal = ContactEventNormal(event);   // from body B to body A
    void* mine = bodyA;
    void* other = bodyB;
    if (bodyA != rigidBody) {
        mine = bodyB;
        other = bodyA;
        normal = {-normal.x, -normal.y, -normal.z, 0.0f};
    }
    const uint32_t otherLayer = RigidBodyFilterInfo(other) & 0x1Fu;
    const uint32_t myLayer = RigidBodyFilterInfo(mine) & 0x1Fu;
    if (otherLayer == kLayer_Ignored || myLayer == kLayer_Ignored || otherLayer == kLayer_24 ||
        otherLayer == kLayer_16) {
        ContactEventDisable(event);
        return;
    }

    auto* source = static_cast<Entity*>(RigidBodyOwner(other));
    EntityHitRecord hit;
    hit.source = source;
    hit.reaction = 0;
    hit.damageBits = 0;
    hit.flags = EntityHitRecord::kHit_Deferrable;   // category 0: physics impact
    if (source && (source->classBits & kClass_Player))
        hit.flags |= EntityHitRecord::kHit_FromPlayer;
    hit.vec10 = ContactEventPosition(event);
    hit.data.collision.normalX = normal.x;
    hit.data.collision.normalUp = normal.y;
    hit.data.collision.normalZ = normal.z;
    hit.data.collision.speed = speed;
    hit.data.collision.otherCollidable = other;   // collidables are the bodies here
    OnHitCategory0(hit);
    if (hit.flags & EntityHitRecord::kHit_Fatal) {
        ContactEventDisable(event);
        return;
    }

    const auto* remoteDef = static_cast<const BentleyRemoteDef*>(def);
    if (!ContactEventIsDisabled(event) && remoteDef->sound && speed >= g_bRemoteImpactSFXSpeedMin)
        PlayEntitySound(remoteDef->sound, &hit.vec10, nullptr);
}

// @func 0x00203BE4 CreateBentleyRemoteDef
EntityDef* CreateBentleyRemoteDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                  const EntityDef* parent)
{
    BentleyRemoteDefDesc desc(loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);
    return new BentleyRemoteDef(desc);
}


namespace {

// Remote states (layer 0) and their script states (0x00AD2C78).
enum RemoteState : uint8_t {
    kRemote_Idle = 0,
    kRemote_Armed = 1,      // flying / lying about; pods fly with their user
    kRemote_Trigger = 2,    // set off: waits for the trigger script (or TriggerTimeMax)
    kRemote_Explode = 3,
    kRemote_Gone = 4,       // removed without a blast
};
constexpr uint32_t kStateScripts[5] = {ape::NameHash("Spawn"), 0x0000FE3Cu, ape::NameHash("Trigger"), ape::NameHash("Explode"), ape::NameHash("Water")};
// Blast reaction of each bomb remote type (0x00AD2C98).
constexpr uint32_t kBlastReactions[5] = {ape::NameHash("Strong"), ape::NameHash("Sleep"), ape::NameHash("Electric"), ape::NameHash("Confusion"), ape::NameHash("Shrink")};
constexpr uint16_t kBlastDamageBits = 0x40;
constexpr uint32_t kScriptState_Flag25 = 0x00233246u;
// Pod behaviour (layer 1) of the type 5 remote.
enum PodState : uint8_t {
    kPod_Follow = 0,   // flies in formation around the user
    kPod_Attack = 1,   // hovers near linkedB and fires rockets at it
};
constexpr uint32_t kTypeBit_Remote = 12;   // entity type bit of the remotes
constexpr uint32_t kComp_Wheelchair = 0x24;
constexpr float kTwoPi = 6.2831855f;
const ape::Vec3 kUp{0.0f, 1.0f, 0.0f, 0.0f};
const ape::Matrix34 kIdentityFrame = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

ape::Vec3 V3Add(const ape::Vec3& a, const ape::Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
ape::Vec3 V3Scale(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
float V3Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float V3Length(const ape::Vec3& v) { return std::sqrt(V3Dot(v, v)); }
ape::Vec3 V3Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
ape::Vec3 V3Normalized(const ape::Vec3& v)
{
    const float l = V3Length(v);
    return l > 0.0f ? V3Scale(v, 1.0f / l) : v;
}

bool IsPodRemote(const Entity* e)
{
    return e && e->HasTypeBit(kTypeBit_Remote)
           && static_cast<const BentleyRemoteDef*>(e->def)->remoteType == kRemoteType_Pod;
}

} // namespace

// Layer-0 state data of a remote (0x20 bytes).
struct RemoteStateData {
    EntityDef* projectileDef;           // +0x00 rocket definition (pods)
    float fireTimer;                    // +0x04 time until the next rocket may fire
    uint32_t podCount;                  // +0x08 rocket emitters found ("Rocket1", "Rocket2", ...)
    ape::world::ApeObj* pods[5];        // +0x0C
};

// @func 0x00204DD0 RigidEntityB19198::OnMessage
bool RigidEntityB19198::OnMessage(const Message& msg)
{
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(GetAnimScript());
    if (msg.type == kMsg_Enter) {
        if (msg.layer == 0 && script && msg.newState < 5)
            script->SetState(kStateScripts[msg.newState]);
        return true;
    }
    if (msg.type != kMsg_Update)
        return true;

    if (linkedA && !linkedA->IsAlive())
        SetLinkedA(nullptr);

    const auto* remoteDef = static_cast<const BentleyRemoteDef*>(def);
    switch (GetState(0)) {
    case kRemote_Armed:
        return UpdateArmed(msg.dt);

    case kRemote_Trigger: {
        // The trigger script plays out (at most TriggerTimeMax), then the blast.
        const bool waiting = TimeInState(0) < float(g_bRemoteTriggerTimeMax) && script
                             && script->StateNameHash() == kStateScripts[kRemote_Trigger];
        if (waiting)
            return true;
        SetState(0, kRemote_Explode);
        return false;
    }

    case kRemote_Explode:
        if (FramesInState(0) != 0)
            return true;
        if (remoteDef->remoteType <= 4)
            Explode(remoteDef->remoteType);
        [[fallthrough]];
    case kRemote_Gone:
        if (FramesInState(0) != 0)
            return true;
        Damage(maxHealth, nullptr, 0);
        SetVisible(false, true, true, true);
        SetLinkedB(nullptr);
        groupBits &= ~(kRemote_Stuck | kRemote_Flag31);
        return true;

    default:
        return true;
    }
}

// The bomb's blast: the type's reaction and damage over Bomb.Radius with
// Bomb.Impulse, everything but the push scaled by Bomb.SuperScalar for a
// user with the power ability; a remote stuck to a scripted entity hits it
// directly as well.
void RigidEntityB19198::Explode(uint8_t type)
{
    EntityHitRecord blast;
    const ape::Vec3 zero{0.0f, 0.0f, 0.0f, 0.0f};
    blast.SetBlast(this, kBlastReactions[type], kBlastDamageBits, false, transform.translation, zero,
                   g_bRemoteBombRadius.At(1), g_bRemoteBombRadius.At(0), float(g_bRemoteBombDamage[type]),
                   float(g_bRemoteBombImpulse), GetRenderId(), 0);
    if (linkedA && linkedA->HasTypeBit(3)
        && static_cast<Character*>(linkedA)->AbilityUsable(kAbility_RemotePower)) {
        const float scale = float(g_bRemoteBombSuperScalar);
        blast.data.blast.outerRadius *= scale;
        blast.data.blast.innerRadius *= scale;
        blast.data.blast.damage *= scale;
    }
    blast.flags |= EntityHitRecord::kHit_FromPlayer;
    BroadcastBlast(blast);
    if ((groupBits & kRemote_Stuck) && stick.entity && stick.entity->HasTypeBit(1))
        static_cast<ScriptedEntity*>(stick.entity)->OnHitCategory2(blast);
}

// Layer 0 state 1: lifetime, the seeker's pull towards the nearest enemy,
// and the pod's formation flying and rocket fire.
bool RigidEntityB19198::UpdateArmed(float dt)
{
    auto* data = reinterpret_cast<RemoteStateData*>(StateData(0));
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(GetAnimScript());
    const auto* remoteDef = static_cast<const BentleyRemoteDef*>(def);

    if (FramesInState(0) == 0) {
        data->projectileDef = FindEntityDef(remoteDef->projectile);
        data->podCount = 0;
        // The rocket emitters are the script's object variables "Rocket1", "Rocket2", ...
        while (script && data->podCount < 5) {
            ape::ApeAnimScriptVar* var =
                script->FindVar(ape::HashNameNoCase(ape::TempFormat("Rocket%d", int(data->podCount + 1))));
            if (!var || var->GetType() != ape::AnimScriptVarType::Object)
                break;
            ape::world::ApeObj* emitter = static_cast<ape::ApeAnimScriptObjectVar*>(var)->GetSceneObject();
            if (!emitter || emitter->GetType() != ape::world::kObjType_EmitterInstance)
                break;
            data->pods[data->podCount++] = emitter;
        }
    }

    // Plain remotes go off at the end of their lifetime.
    if (!(groupBits & kRemote_NoLifetime) && remoteDef->lifetime >= 0.0f && TimeInState(0) >= remoteDef->lifetime) {
        SetState(0, kRemote_Trigger);
        return false;
    }
    if (groupBits & kRemote_Flag25) {
        if (script)
            script->SetState(kScriptState_Flag25);
        groupBits &= ~kRemote_Flag25;
    }

    if (remoteDef->remoteType == kRemoteType_Pod)
        return UpdatePod(dt, *data);

    if (groupBits & kRemote_Seeker) {
        const ape::Vec3 at = transform.translation;
        levels::ai::AIManager* ai = levels::ai::GetAIManager();
        Entity* enemy = ai ? ai->FindNearestEnemy(float(g_bRemoteSeekRadiusMax), at, false) : nullptr;
        if (enemy) {
            const ape::Vec3 target = enemy->HasTypeBit(0) ? enemy->GetAimPoint() : enemy->transform.translation;
            const ape::Vec3 toTarget = V3Sub(target, at);
            const float distSq = V3Dot(toTarget, toTarget);
            if (distSq >= 1e-05f) {
                // Stronger pull close in: SeekAcceleration.y / d^2 (at most
                // .y), at least SeekAcceleration.x.
                const ape::Vec3 dir = V3Scale(toTarget, 1.0f / std::sqrt(distSq));
                const float accel = ape::MaxOf(g_bRemoteSeekAcceleration.At(0),
                                               ape::MinOf(1.0f, 1.0f / distSq) * g_bRemoteSeekAcceleration.At(1));
                RigidBodyApplyForce(rigidBody, dt, V3Scale(dir, accel * RigidBodyMass(rigidBody)));
            }
        }
    }
    data->fireTimer -= dt;
    return true;
}

// The pod (remote type 5): a drone flying with its user that picks a target
// from the user's targeting list (one not taken by another pod) and hovers
// near it firing rockets; without a target the pods share a ring around the
// user. A spring pulls the body to the wanted frame (bobbing by
// OscFreq/OscMag) and the rocket flames follow the thrust.
bool RigidEntityB19198::UpdatePod(float dt, RemoteStateData& data)
{
    auto* chair = linkedA ? static_cast<components::WheelchairComponent*>(linkedA->GetComponent(kComp_Wheelchair))
                          : nullptr;
    if (!chair)
        return true;   // NOTE: the console assumes a user with a chair
    const ape::ApeTArray<Entity*>& pods = chair->launched;

    // Bobbing offset in the pod's current rotation.
    ape::Matrix34 rotation;
    CopyRotation(rotation, transform);
    const float t = TimeInState(0);
    const float* freq = g_bRemoteOscFreq.Get();
    const float* mag = g_bRemoteOscMag.Get();
    const ape::Vec3 bob{ape::FastSin(freq[0] * kTwoPi * t) * mag[0], ape::FastSin(freq[1] * kTwoPi * t) * mag[1],
                        ape::FastSin(freq[2] * kTwoPi * t) * mag[2], 0.0f};
    ape::Matrix34 wanted;
    ape::Matrix34FromRotationTranslation(wanted, rotation, bob);

    const uint8_t podState = GetState(1);
    if (podState == kPod_Follow) {
        // A target no other pod has taken.
        auto* targeting = static_cast<components::TargetingComponent*>(EntityComponent01(linkedA));
        for (Entity* target = targeting ? targeting->NextTarget(0, nullptr) : nullptr; target;
             target = targeting->NextTarget(0, target)) {
            if (!target->HasTypeBit(1) || static_cast<ScriptedEntity*>(target)->IsDead())
                continue;
            bool taken = false;
            for (Entity* pod : pods)
                taken = taken || (IsPodRemote(pod) && static_cast<RigidEntityB19198*>(pod)->linkedB == target);
            if (!taken) {
                SetLinkedB(target);
                SetState(1, kPod_Attack);
                return false;
            }
        }

        // No target: this pod's place on the ring of idle pods.
        int count = 0;
        int index = -1;
        for (Entity* pod : pods) {
            if (!IsPodRemote(pod) || pod->GetState(0) != kRemote_Armed || pod->GetState(1) != kPod_Follow)
                continue;
            if (pod == this)
                index = count;
            ++count;
        }
        const float* ring = g_bRemotePodOffset.Get();
        ape::Vec3 point = V3Add(wanted.translation, {0.0f, ring[1], ring[0] + float(count) * ring[2], 0.0f});
        if (count > 0) {   // NOTE: the console divides without the check
            ape::Matrix34 turn;
            ape::Matrix34RotationY(float(index) * kTwoPi / float(count), turn);
            ape::Matrix34TransformPointInPlace(point, turn);
        }
        ape::Matrix34TransformPointInPlace(point, linkedA->transform);
        wanted.translation = point;
        wanted.yAxis = kUp;
        wanted.zAxis = V3Sub(linkedA->transform.translation, point);
        wanted.xAxis = V3Normalized(V3Cross(kUp, wanted.zAxis));
        wanted.zAxis = V3Cross(wanted.xAxis, kUp);
    } else if (podState == kPod_Attack) {
        if (!linkedB || static_cast<ScriptedEntity*>(linkedB)->IsDead() || !linkedB->IsAlive()) {
            SetLinkedB(nullptr);
            SetState(1, kPod_Follow);
            return false;
        }
        const ape::Vec3 aim = linkedB->GetAimPoint();
        // Frame at the target facing the user.
        ape::Matrix34 atTarget;
        ape::Matrix34FromRotationTranslation(atTarget, kIdentityFrame, aim);
        atTarget.zAxis = V3Sub(linkedA->transform.translation, aim);
        const float distance = V3Length(atTarget.zAxis);
        if (distance > g_bRemoteRange.At(0)) {
            SetLinkedB(nullptr);
            SetState(1, kPod_Follow);
            return false;
        }
        atTarget.xAxis = V3Normalized(V3Cross(atTarget.yAxis, atTarget.zAxis));
        atTarget.zAxis = V3Cross(atTarget.xAxis, atTarget.yAxis);

        // Hover PodAttackOffset away from the target (at most 0.8 of the way back).
        const float back = std::min(distance * 0.8f, g_bRemotePodAttackOffset.At(0));
        ape::Vec3 point = V3Add(wanted.translation, {0.0f, g_bRemotePodAttackOffset.At(1), back, 0.0f});
        ape::Matrix34TransformPointInPlace(point, atTarget);
        wanted.translation = point;
        wanted.zAxis = V3Sub(aim, point);
        wanted.xAxis = V3Cross(kUp, wanted.zAxis);
        wanted.yAxis = V3Cross(wanted.zAxis, wanted.xAxis);
        ape::Matrix34NormalizeAxes(wanted);

        // Fire when reloaded, in range and facing the target.
        if (data.projectileDef && data.fireTimer <= 0.0f) {
            const ape::Vec3 toTarget = V3Sub(aim, transform.translation);
            const float range = g_bRemoteRange.At(1);
            if (V3Dot(toTarget, toTarget) <= range * range
                && ape::AngleFromCosine(V3Dot(transform.zAxis, wanted.zAxis))
                       <= float(g_bRemoteFireAngleMax) * kDegToRad) {
                auto* rocketDef = static_cast<PhysicalEntityDef*>(data.projectileDef);
                ape::Matrix34 muzzle = transform;
                const float speed = rocketDef->field_DC;   // NOTE: launch speed of the projectile (from this use)
                const LaunchAtSpeedQuery query(muzzle.translation, {0.0f, 0.0f, 0.0f, 0.0f}, aim,
                                               linkedB->GetVelocity(), speed, rocketDef->FallAcceleration(), 7,
                                               false);
                float flightTime = 0.0f;
                LaunchAtSpeed(query, muzzle.zAxis, flightTime);
                muzzle.xAxis = V3Cross(muzzle.yAxis, muzzle.zAxis);
                muzzle.yAxis = V3Cross(muzzle.zAxis, muzzle.xAxis);
                ape::Matrix34NormalizeAxes(muzzle);
                SpawnProjectile(speed, data.projectileDef, linkedA, muzzle, muzzle.zAxis, GetRenderId(), nullptr,
                                nullptr, true);
                data.fireTimer = float(g_bRemoteReloadTime);
            }
        }
    }

    // Spring towards the wanted position (PodSpringPos: stiffness, damping,
    // maximum) ...
    const float* springPos = g_bRemotePodSpringPos.Get();
    ape::Vec3 pull = V3Scale(V3Sub(wanted.translation, transform.translation), springPos[0]);
    float length = V3Length(pull);
    if (length > springPos[2])
        pull = V3Scale(pull, springPos[2] / length);
    const float invDt = 1.0f / dt;
    pull = V3Sub(pull, V3Scale(RigidBodyLinearVelocity(rigidBody), invDt * springPos[1]));

    // ... and towards the wanted rotation (PodSpringRot; the maximum in
    // degrees per second).
    ape::Quat turn;
    ape::QuatFromMatrix34(turn, wanted);
    ape::Quat current;
    ape::QuatFromMatrix34(current, transform);
    ape::Quat inverse;
    ape::QuatInverse(inverse, current);
    ape::QuatMulInPlace(turn, inverse);
    ape::Vec3 twist{};
    QuatToEuler(turn, twist.x, twist.y, twist.z);
    const float* springRot = g_bRemotePodSpringRot.Get();
    twist = V3Scale(twist, springRot[0]);
    length = V3Length(twist);
    const float maxTurn = springRot[2] * kDegToRad;
    if (length * dt > maxTurn)
        twist = V3Scale(twist, maxTurn / (length * dt));
    twist = V3Sub(twist, V3Scale(RigidBodyAngularVelocity(rigidBody), invDt * springRot[1]));

    RigidBodyApplyImpulse(rigidBody, V3Scale(pull, RigidBodyMass(rigidBody) * dt));
    RigidBodyApplyAngularImpulse(rigidBody, V3Scale(twist, dt));

    // Rocket flames: thrust against gravity along each nozzle, with a
    // random flicker (RocketRate: flicker, gain, maximum emit rate).
    const ape::Vec3 thrust = V3Sub(pull, {0.0f, PhysicsWorldGravity(), 0.0f, 0.0f});
    const float* rate = g_bRemoteRocketRate.Get();
    for (uint32_t i = 0; i < data.podCount; ++i) {
        ape::world::ApeObj* emitter = data.pods[i];
        const ape::Vec3 nozzle = emitter->GetWorld().yAxis;
        const float value = ape::RandomRange(0.0f, rate[0], ape::g_gameRandom) - V3Dot(thrust, nozzle) * rate[1];
        const float emitRate = std::max(0.0f, std::min(value, rate[2]));
        if (auto* emitterDef = static_cast<ape::world::ApeEmitterDef*>(emitter->GetDef()))
            if (emitterDef->m_particleDef)
                emitterDef->m_particleDef->emitRate = emitRate;
    }
    data.fireTimer -= dt;
    return true;
}

} // namespace entity
} // namespace sly
