// openTIT - Alter ego definitions and their entities' construction
// (0x00175DB0-0x00177AD0; see PropEntities.h).
#include "sly/entity/PropEntities.h"
#include "ape/core/ApeString.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/xml/ApeXml.h"
#include "sly/entity/ActorHooks.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/objects/EntityPlacements.h"

#include <cfloat>
#include <cstdio>
#include <cstring>

namespace sly {
namespace entity {

namespace {

constexpr uint32_t kDefClass_AlterEgo = 0x800;
constexpr float kDegToRad = 3.1415f / 180.0f;

constexpr uint32_t kAttr_Damage[10] = {
    0x824F3B6Fu, 0x6B5A442Du, 0xAD6099F3u, 0xA274B629u, ape::NameHash("ImpactDamageScalar"),
    0x9FF13A0Au, ape::NameHash("ImpactDamageMax"), 0x825857B0u, 0x6C74B00Cu, 0x86D97BF8u,
};
// Flag attributes for bits 15 down to 10 of the description's flag word.
constexpr uint32_t kAttr_Flags[6] = { ape::NameHash("NoCollide"), 0xB5D9033Cu, 0xAB0BE3EDu, 0x7A3FBFFBu, 0xB0D191A7u, ape::NameHash("IsAnimated") };

float* DamageField(PropDamageSettings& damage, int index)
{
    float* fields[10] = { &damage.impactScale, &damage.impactPush, &damage.blastScale, &damage.blastPush,
                          &damage.collisionScale, &damage.collisionThreshold, &damage.collisionMax,
                          &damage.environmentScale, &damage.environmentPush, &damage.projectileScale };
    return fields[index];
}

} // namespace

// @func 0x0074DC64 AlterEgoDefDesc::AlterEgoDefDesc
// The class defaults (inline constructor 0x0074DC64 as the factory and the
// parser call it).
AlterEgoDefDesc::AlterEgoDefDesc(uint32_t bits, const EntityDefDesc& loader)
    : ScriptedEntityDefDesc(bits | kDefClass_AlterEgo, loader)
{
    field_4C = 100.0f;
    damage.impactScale = 1.0f;
    damage.impactPush = -1.0f;
    damage.blastScale = 1.0f;
    damage.blastPush = -1.0f;
    damage.collisionScale = 0.0f;
    damage.collisionThreshold = 0.3f;
    damage.collisionMax = -1.0f;
    damage.environmentScale = 1.0f;
    damage.environmentPush = -1.0f;
    damage.projectileScale = 1.0f;
}

// @func 0x001763F0 AlterEgoDefDesc::Parse
void AlterEgoDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                            const EntityDef* parent)
{
    (void)root;   // only the warnings (stripped) quote the document path
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);

    AlterEgoDefDesc defaults(kDefClass_Scripted, loader);
    defaults.geomName = "";
    defaults.templateName = "";
    if (parent && (parent->classBits & kDefClass_AlterEgo)) {
        const auto* alter = static_cast<const AlterEgoDef*>(parent);
        if (alter->templateBody) {
            defaults.bodyName = HavokBodyName(alter->templateBody);
            const RigidBodyMaterial material = RigidBodyGetMaterial(alter->templateBody);
            defaults.mass = material.mass;
            defaults.friction = material.friction;
            defaults.restitution = material.restitution;
            defaults.linearDamping = material.linearDamping;
            defaults.angularDamping = material.angularDamping;
        }
        defaults.field_94 = alter->field_C0;
        defaults.field_98 = alter->field_C4;
        defaults.damage = alter->damage;
        defaults.field_C4 = alter->field_F0;
        defaults.flagBits = (alter->deathFlags >> 16) & 0xFC00u;
        for (int i = 0; i < 6; ++i)
            defaults.targetingFlags[i] = alter->targetingFlags[i];
    }

    if (!geomName || !*geomName)
        geomName = defaults.geomName;
    if (!templateName || !*templateName)
        templateName = defaults.templateName;

    const char* body = elem->GetString("colObjName");
    bodyName = body ? body : defaults.bodyName;
    elem->GetFloat(ape::NameHash("Mass"), &mass, defaults.mass);
    elem->GetFloat(ape::NameHash("friction"), &friction, defaults.friction);
    elem->GetFloat(ape::NameHash("restitution"), &restitution, defaults.restitution);
    elem->GetFloat(ape::NameHash("linearDamping"), &linearDamping, defaults.linearDamping);
    elem->GetFloat(ape::NameHash("angularDamping"), &angularDamping, defaults.angularDamping);
    elem->GetFloat(ape::NameHash("GravityScalar"), &field_94, defaults.field_94);
    elem->GetFloat(ape::NameHash("LifetimeMax"), &field_98, defaults.field_98);
    for (int i = 0; i < 10; ++i)
        elem->GetFloat(kAttr_Damage[i], DamageField(damage, i), *DamageField(defaults.damage, i));
    elem->GetFloat(ape::NameHash("FadeOutTime"), &field_C4, defaults.field_C4);
    elem->GetFloat(0x28672FC6u, &angleMin, defaults.angleMin);
    elem->GetFloat(0xBBC90058u, &angleMax, defaults.angleMax);
    angleMin = angleMin * 3.1415f / 180.0f;
    angleMax = angleMax * 3.1415f / 180.0f;
    for (int i = 0; i < 6; ++i) {
        const uint32_t bit = 1u << (15 - i);
        bool value = false;
        elem->GetBool(kAttr_Flags[i], &value, (defaults.flagBits & bit) != 0);
        flagBits = value ? (flagBits | bit) : (flagBits & ~bit);
    }
    elem->GetHash(0x8D14DBDFu, &scriptA, defaults.scriptA);
    elem->GetHash(ape::NameHash("AttackScript"), &scriptB, defaults.scriptB);
    for (int i = 0; i < 6; ++i)
        targetingFlags[i] = defaults.targetingFlags[i];
    if (const char* targeting = elem->GetString("targetingFlags")) {
        int values[6];
        if (std::sscanf(targeting, "%d,%d,%d,%d,%d,%d", &values[0], &values[1], &values[2], &values[3],
                        &values[4], &values[5]) == 6) {
            for (int i = 0; i < 6; ++i)
                targetingFlags[i] = uint8_t(values[i]);
        }
    }
}

// @func 0x00175DB0 AlterEgoDef::AlterEgoDef
// NOTE: the description's friction, restitution and damping are not applied
// to the body (as on the console).
AlterEgoDef::AlterEgoDef(const AlterEgoDefDesc& desc)
    : ScriptedEntityDef(desc), field_C0(desc.field_94), field_C4(desc.field_98), damage(desc.damage),
      field_F0(desc.field_C4), scriptB(desc.scriptB), scriptA(desc.scriptA), angleMin(desc.angleMin),
      angleMax(desc.angleMax)
{
    for (int i = 0; i < 6; ++i)
        targetingFlags[i] = desc.targetingFlags[i];
    deathFlags = (deathFlags & 0x03FFFFFFu) | ((desc.flagBits & 0xFC00u) << 16);
    if (damage.collisionMax < 0.0f)
        damage.collisionMax = desc.field_4C;
    templateBody = AlterEgoDefCreateBody(desc.bodyName, desc.mass);
}

// @func 0x00176CC0 CreateAlterEgoDef
EntityDef* CreateAlterEgoDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                             const EntityDef* parent)
{
    AlterEgoDefDesc desc(kDefClass_Scripted, loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);
    return new AlterEgoDef(desc);
}

// @func 0x00177AD0 AlterEgoDef::Spawn
// NOTE: the console passes a global of the entity module (0x00B14958) as the
// description's field_28; not identified, so null here.
Entity* AlterEgoDef::Spawn(EntityPlacement* placement)
{
    constexpr uint32_t kDeath_IsAnimated = 1u << 26;   // the attribute "IsAnimated"
    const bool isAnimated = (deathFlags & kDeath_IsAnimated) != 0;
    objects::AlterEgoInstanceDesc desc(0, 0, InstanceName(placement), this, nullptr, nullptr,
                                       ape::world::kWorldIdentity, ape::world::kWorldUnitScale, isAnimated, false,
                                       false, true, false, true, false, false, 0, 0xFF, 0);
    placement->FillInstanceDesc(desc);
    AlterEgoEntity* alterEgo = new AlterEgoEntity(desc);
    alterEgo->OnSpawn();
    // The skin's shots ignore the entity's own collision group.
    if (EntityComponent* skin = EntitySkin(alterEgo))
        SkinSetOwnerGroup(skin, alterEgo->GetRenderId());
    return alterEgo;
}

// -- AlterEgoBentleyDef ---------------------------------------------------------------

namespace {
constexpr uint32_t kDefClass_AlterEgoBentley = 0x400;
}

// The class defaults (inline in the factory and the parser).
AlterEgoBentleyDefDesc::AlterEgoBentleyDefDesc(const EntityDefDesc& loader)
    : ScriptedEntityDefDesc(kDefClass_Scripted | kDefClass_AlterEgoBentley, loader)
{
    damage.impactScale = 1.0f;
    damage.impactPush = -1.0f;
    damage.blastScale = 1.0f;
    damage.blastPush = -1.0f;
    damage.collisionScale = 0.0f;
    damage.collisionThreshold = 0.3f;
    damage.collisionMax = -1.0f;
    damage.environmentScale = 1.0f;
    damage.environmentPush = -1.0f;
    damage.projectileScale = 1.0f;
}

// @func 0x0016A828 AlterEgoBentleyDefDesc::Parse
void AlterEgoBentleyDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                   const EntityDefDesc& loader, const EntityDef* parent)
{
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);

    AlterEgoBentleyDefDesc defaults(loader);
    defaults.geomName = "";
    defaults.templateName = "";
    // A parent of another class only earns a warning (stripped).
    if (parent && (parent->classBits & kDefClass_AlterEgoBentley)) {
        const auto* bentley = static_cast<const AlterEgoBentleyDef*>(parent);
        if (bentley->templateBody) {
            defaults.bodyName = HavokBodyName(bentley->templateBody);
            const RigidBodyMaterial material = RigidBodyGetMaterial(bentley->templateBody);
            defaults.mass = material.mass;
            defaults.friction = material.friction;
            defaults.restitution = material.restitution;
        }
        defaults.field_8C = bentley->field_C0;
        defaults.damage = bentley->damage;
        defaults.field_BC = bentley->field_F0;
    }

    if (!geomName || !*geomName)
        geomName = defaults.geomName;
    if (!templateName || !*templateName)
        templateName = defaults.templateName;

    const char* body = elem->GetString("colObjName");
    bodyName = body ? body : defaults.bodyName;
    elem->GetFloat(ape::NameHash("Mass"), &mass, defaults.mass);
    elem->GetFloat(ape::NameHash("friction"), &friction, defaults.friction);
    elem->GetFloat(ape::NameHash("restitution"), &restitution, defaults.restitution);
    elem->GetFloat(ape::NameHash("LifetimeMax"), &field_8C, defaults.field_8C);
    for (int i = 0; i < 10; ++i)
        elem->GetFloat(kAttr_Damage[i], DamageField(damage, i), *DamageField(defaults.damage, i));
    elem->GetHash(ape::NameHash("SoundBank"), &field_BC, defaults.field_BC);
    flags[0] = true;
}

// @func 0x0016A448 AlterEgoBentleyDef::AlterEgoBentleyDef
AlterEgoBentleyDef::AlterEgoBentleyDef(const AlterEgoBentleyDefDesc& desc)
    : ScriptedEntityDef(desc), field_C0(desc.field_8C), damage(desc.damage), field_F0(desc.field_BC)
{
    if (damage.collisionMax < 0.0f)
        damage.collisionMax = desc.field_4C;
    templateBody = BentleyDefCreateBody(desc.bodyName, desc.friction, desc.restitution);
}

// @func 0x0016ADC4 CreateAlterEgoBentleyDef
EntityDef* CreateAlterEgoBentleyDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                    const EntityDefDesc& loader, const EntityDef* parent)
{
    AlterEgoBentleyDefDesc desc(loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);
    return new AlterEgoBentleyDef(desc);
}

// @func 0x001774D8 AlterEgoEntity::AlterEgoEntity
AlterEgoEntity::AlterEgoEntity(const objects::AlterEgoInstanceDesc& desc) : RigidBodyEntity(desc)
{
    std::memcpy(&collisionGroup, &desc.settings.gravityScalar, sizeof(collisionGroup));   // the word as it is
    field_19C &= 0x7FFFFFFFu;
    field_1A8 = desc.field_100[0];
    field_1AC = desc.field_100[1];
    std::memcpy(flashFade, ape::world::g_defaultObjectColor, sizeof(flashFade));

    const AlterEgoDef* alterDef = Def();
    if (alterDef->templateBody) {
        const char* name = object ? object->GetName() : "<unknown>";
        rigidBody = RigidBodyClone(alterDef->templateBody, name);
        RigidBodySetTransform(rigidBody, desc.transform);

        // A placement mass overrides the template's motion.
        const float mass = desc.mass;
        auto isStatic = [this] {
            const uint8_t motion = RigidBodyMotionType(rigidBody);
            return motion == kMotionType_Fixed || motion == kMotionType_Keyframed;
        };
        if (mass > 0.0f) {
            if (isStatic()) {
                RigidBodySetFilterInfo(rigidBody, 9);
                RigidBodySetMotionType(rigidBody, 1);
                RigidBodySetQualityType(rigidBody, 4);
            }
            RigidBodySetMass(rigidBody, mass);
        } else if (mass == 0.0f && !isStatic()) {
            RigidBodySetFilterInfo(rigidBody, 2);
            RigidBodySetMotionType(rigidBody, kMotionType_Fixed);
            RigidBodySetQualityType(rigidBody, 0);
        }
        if (desc.gravityScalar < FLT_MAX)
            RigidBodySetGravityFactor(rigidBody, desc.gravityScalar);
        if (!isStatic()) {
            RigidBodySetLinearVelocity(rigidBody, desc.settings.velocity);
            RigidBodySetAngularVelocity(rigidBody, desc.settings.rotation);
        }
        RigidBodySetProperty(rigidBody, kBodyOwnerTypeKey, kBodyOwner_Entity);
        RigidBodySetProperty(rigidBody, kBodyOwnerPtrKey, reinterpret_cast<uintptr_t>(this));
        RigidBodyAddContactListener(rigidBody, static_cast<EntityInterface17C*>(this));
        RigidBodyAddEntityListener(rigidBody, static_cast<EntityInterface180*>(this));
    }
    refusedPartner = desc.user;
    SetAlterState(1);
    if (alterDef->scriptB)
        PlayScript1A4(alterDef->scriptB);
    if (alterDef->scriptA)
        PlayScript1A0(alterDef->scriptA);
}

} // namespace entity
} // namespace sly
