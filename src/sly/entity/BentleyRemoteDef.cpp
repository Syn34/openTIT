// openTIT - The definition of Bentley's remote gadgets ("BentleyRemote",
// 0x00203380-0x00203E70).
#include "sly/entity/MiscEntities.h"

#include "sly/entity/Character.h"
#include "sly/entity/EntityInterfaces.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/game/AudioSystem.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/physics/PhysicsQuery.h"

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
