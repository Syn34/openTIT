// openTIT - The definition of Bentley's remote gadgets ("BentleyRemote",
// 0x00203380-0x00203E70).
#include "sly/entity/MiscEntities.h"

#include "sly/entity/Character.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/EntityInterfaces.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/AudioSystem.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/physics/PhysicsQuery.h"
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
constexpr uint32_t kAttr_Type = 0x0027873Au;            // "Type"
constexpr uint32_t kAttr_MaxInstances = 0xBF93119Au;    // NOTE: name read from the hash
constexpr uint32_t kAttr_Lifetime = 0x43B894DBu;
constexpr uint32_t kAttr_ColRadius = 0x2060DDF2u;       // "ColRadius"
constexpr uint32_t kAttr_Mass = 0x0023FEF4u;
constexpr uint32_t kAttr_Restitution = 0x5AF2884Au;
constexpr uint32_t kAttr_Friction = 0xD9BA76FAu;
constexpr uint32_t kAttr_GravityFactor = 0xCEDD379Au;
constexpr uint32_t kAttr_LinearDamping = 0xA1FDE21Du;   // "linearDamping"
constexpr uint32_t kAttr_AngularDamping = 0x8933D0E0u;  // "angularDamping"
constexpr uint32_t kAttr_Sound = 0x5D1A6CBAu;
constexpr uint32_t kAttr_Projectile = 0xA77EB5E9u;      // "projectile"
// Names of the six remote kinds (0x00AD2C54). NOTE: the strings are not in
// the executable.
constexpr uint32_t kRemoteTypeNames[6] = {0xEA3F0E68u, 0x44F4CADAu, 0xD4587A1Au,
                                          0xA7169E89u, 0x59722A46u, 0x0D606805u};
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
constexpr uint32_t kVar_Seeker = 0x918F1125u;   // "SEEKER"
constexpr uint32_t kVar_Power = 0x048C90E5u;    // "POWER"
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
    groupBits = (desc.field_F8[0] ? kRemote_Flag31 : 0u) | (desc.field_F8[1] ? kRemote_Flag30 : 0u) |
                (desc.field_F8[2] ? kRemote_Flag29 : 0u) |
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
        SetScriptInt(animScript, kVar_Seeker, (groupBits & kRemote_Flag29) ? 1 : 0);
        if (animScript->FindVar(kVar_Power) && linkedA && linkedA->HasTypeBit(3)) {
            const auto* user = static_cast<const Character*>(linkedA);
            SetScriptInt(animScript, kVar_Power, user->abilities.IsUsable(kAbility_RemotePower) ? 1 : 0);
        }
    }
    RigidBodyAddToWorld(rigidBody, ~0u);
}

namespace {
constexpr uint32_t kType_Blast = 0x03C599D8u;
constexpr uint32_t kType_Environment = 0x811B1D5Eu;
constexpr uint32_t kType_Projectile = 0xA77EB5E9u;   // "projectile"
constexpr uint32_t kReaction_04E8CCF7 = 0x04E8CCF7u;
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
    if (BodyMovable(rigidBody) && !(groupBits & kRemote_NoPush) && push != 0.0f)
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
    ape::Vec3 normal = ContactEventNormal(event);   // from body A to body B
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

} // namespace entity
} // namespace sly
