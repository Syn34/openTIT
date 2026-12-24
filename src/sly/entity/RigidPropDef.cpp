// openTIT - Rigid prop definitions and their entities' construction
// (0x001664C8-0x00167D18, 0x0016A000; see PropEntities.h).
#include "sly/entity/PropEntities.h"
#include "ape/core/ApeString.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeObj.h"
#include "ape/xml/ApeXml.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/objects/CharacterMoveTuning.h"
#include "sly/objects/EntityPlacements.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace sly {
namespace entity {

namespace {

constexpr uint32_t kDefClass_RigidProp = 0x80;
constexpr uint32_t kEntityType_RigidProp = 0x80;     // entity type bit 7
constexpr uint32_t kListenerGroup_PropsA = 0xABB250AEu;   // NOTE: group names unknown
constexpr uint32_t kListenerGroup_PropsB = ape::NameHash("PickupGroup");

// Float attributes of the damage block, in PropDamageSettings order.
constexpr uint32_t kAttr_Damage[10] = {
    0x824F3B6Fu, 0x6B5A442Du, 0xAD6099F3u, 0xA274B629u, ape::NameHash("ImpactDamageScalar"),
    0x9FF13A0Au, ape::NameHash("ImpactDamageMax"), 0x825857B0u, 0x6C74B00Cu, 0x86D97BF8u,
};
constexpr uint32_t kAttr_Hashes[5] = { ape::NameHash("SoundRoll"), ape::NameHash("SoundImpact"), ape::NameHash("SoundJump"), ape::NameHash("SoundGrind"), ape::NameHash("SoundReset") };

float* DamageField(PropDamageSettings& damage, int index)
{
    float* fields[10] = { &damage.impactScale, &damage.impactPush, &damage.blastScale, &damage.blastPush,
                          &damage.collisionScale, &damage.collisionThreshold, &damage.collisionMax,
                          &damage.environmentScale, &damage.environmentPush, &damage.projectileScale };
    return fields[index];
}

// The class defaults of the damage block.
PropDamageSettings DefaultDamage()
{
    PropDamageSettings damage;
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
    return damage;
}

} // namespace

// @func 0x001668B4 RigidPropDefDesc::Parse
void RigidPropDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                             const EntityDef* parent)
{
    (void)root;   // only the warnings (stripped) quote the document path
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);

    // Defaults: the class's, or a rigid prop parent's values.
    RigidPropDefDesc defaults(kDefClass_Scripted | kDefClass_RigidProp, loader);
    defaults.geomName = "";
    defaults.templateName = "";
    defaults.damage = DefaultDamage();
    if (parent && (parent->classBits & kDefClass_RigidProp)) {
        const auto* prop = static_cast<const RigidPropDef*>(parent);
        if (prop->templateBody) {
            defaults.bodyName = HavokBodyName(prop->templateBody);
            const RigidBodyMaterial material = RigidBodyGetMaterial(prop->templateBody);
            defaults.mass = material.mass;
            defaults.friction = material.friction;
            defaults.restitution = material.restitution;
        }
        defaults.field_8C = prop->field_C0;
        defaults.damage = prop->damage;
        for (int i = 0; i < 5; ++i)
            defaults.field_B8[i] = prop->field_EC[i];
        for (int i = 0; i < 6; ++i)
            defaults.targetingFlags[i] = prop->targetingFlags[i];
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
    for (int i = 0; i < 5; ++i)
        elem->GetHash(kAttr_Hashes[i], &field_B8[i], defaults.field_B8[i]);
    elem->GetHash(ape::NameHash("bumper"), &partnerDefName, defaults.partnerDefName);

    // Interaction kind 0 inherits; the other kinds start allowed.
    // NOTE: as on the console, a parent's flags for kinds 1-5 are not inherited.
    targetingFlags[0] = defaults.targetingFlags[0];
    for (int i = 1; i < 6; ++i)
        targetingFlags[i] = 1;
    if (const char* targeting = elem->GetString("targetingFlags")) {
        int values[6];
        if (std::sscanf(targeting, "%d,%d,%d,%d,%d,%d", &values[0], &values[1], &values[2], &values[3],
                        &values[4], &values[5]) == 6) {
            for (int i = 0; i < 6; ++i)
                targetingFlags[i] = uint8_t(values[i]);
        }
    }
    flags[0] = true;
}

// @func 0x001664C8 RigidPropDef::RigidPropDef
RigidPropDef::RigidPropDef(const RigidPropDefDesc& desc)
    : ScriptedEntityDef(desc), field_C0(desc.field_8C), damage(desc.damage), partnerDefName(desc.partnerDefName)
{
    for (int i = 0; i < 5; ++i)
        field_EC[i] = desc.field_B8[i];
    for (int i = 0; i < 6; ++i)
        targetingFlags[i] = desc.targetingFlags[i];
    if (damage.collisionMax < 0.0f)
        damage.collisionMax = desc.field_4C;
    templateBody = RigidPropDefCreateBody(desc.bodyName, desc.mass, desc.friction, desc.restitution);
}

// @func 0x00167080 CreateRigidPropDef
EntityDef* CreateRigidPropDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                              const EntityDef* parent)
{
    RigidPropDefDesc desc(kDefClass_Scripted | kDefClass_RigidProp, loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.damage = DefaultDamage();
    desc.Parse(root, elem, loader, parent);
    return new RigidPropDef(desc);
}

// @func 0x00167D18 RigidPropDef::Spawn
Entity* RigidPropDef::Spawn(EntityPlacement* placement)
{
    objects::RigidPropInstanceDesc desc(0, 0, InstanceName(placement), this, nullptr, "", ape::world::kWorldIdentity,
                                        ape::world::kWorldUnitScale, false, false, false, true, false, true, false,
                                        false, 0, 0xFF, 0);
    desc.typeBits[0] |= kEntityType_RigidProp;
    desc.user = nullptr;
    desc.settings = objects::PhysicalSettings{};
    // NOTE: the word +0xF0 of the description carries a fresh collision group
    // here, but the placement's own value (attribute 0xCEDD379A) replaces it.
    const uint32_t group = PhysicsWorldNewCollisionGroup();
    std::memcpy(&desc.settings.gravityScalar, &group, sizeof(group));
    placement->FillInstanceDesc(desc);
    RigidProp* prop = new RigidProp(desc);
    prop->OnSpawn();
    return prop;
}

// @func 0x001676F8 RigidProp::RigidProp
RigidProp::RigidProp(const objects::RigidPropInstanceDesc& desc) : RigidBodyEntity(desc)
{
    field_1A0 = ape::world::kWorldZero;
    std::memcpy(&collisionGroup, &desc.settings.gravityScalar, sizeof(collisionGroup));   // the word as it is

    const RigidPropDef* propDef = Def();
    if (propDef->templateBody) {
        const char* name = object ? object->GetName() : "<unknown>";
        rigidBody = RigidBodyClone(propDef->templateBody, name);
        RigidBodySetTransform(rigidBody, desc.transform);
        const uint8_t motion = RigidBodyMotionType(rigidBody);
        if (motion != kMotionType_Fixed && motion != kMotionType_Keyframed) {
            RigidBodySetLinearVelocity(rigidBody, desc.settings.velocity);
            RigidBodySetAngularVelocity(rigidBody, desc.settings.rotation);
        }
        RigidBodySetProperty(rigidBody, kBodyOwnerTypeKey, kBodyOwner_Entity);
        RigidBodySetProperty(rigidBody, kBodyOwnerPtrKey, reinterpret_cast<uintptr_t>(this));
        RigidBodyAddContactListener(rigidBody, static_cast<EntityInterface17C*>(this));
        RigidBodyAddEntityListener(rigidBody, static_cast<EntityInterface180*>(this));
        RigidBodySetMotionType(rigidBody, 1);
        // Slot 72 hands out half the length of the shape's diagonal on every axis.
        ape::Aabb bounds;
        HavokShapeLocalAabb(RigidBodyShape(rigidBody), bounds);
        const float dx = bounds.max.x - bounds.min.x, dy = bounds.max.y - bounds.min.y,
                    dz = bounds.max.z - bounds.min.z;
        const float halfDiagonal = std::sqrt(dx * dx + dy * dy + dz * dz) * 0.5f;
        field_1A0 = { halfDiagonal, halfDiagonal, halfDiagonal, 0.0f };
    }
    interactor = desc.user;
    SetPropState(kProp_Dynamic, 0);
    EntityJoinListenerGroup(this, kListenerGroup_PropsA, true);
    EntityJoinListenerGroup(this, kListenerGroup_PropsB, true);
}

// @func 0x0016A000 RigidProp::Interface17CSlot5
// @func 0x0016A330 RigidProp::Interface17CSlot5 (thunk, +0x17C)
void RigidProp::Interface17CSlot5(const void* event)
{
    void* self = ContactEventBody(event, 0);
    void* other = ContactEventBody(event, 1);
    float normalY = ContactEventNormal(event).y;
    if (self != rigidBody) {
        std::swap(self, other);
        normalY = -normalY;   // the normal as seen from this prop
    }
    Entity* otherEntity = nullptr;
    Entity* match = nullptr;
    if (other && RigidBodyOwnerType(other) == kBodyOwner_Entity) {
        otherEntity = static_cast<Entity*>(RigidBodyOwner(other));
        if (otherEntity && def && otherEntity->def && otherEntity->def->nameHash == Def()->partnerDefName)
            match = otherEntity;
    }
    // Nothing happens against bodies on collision layer 5.
    constexpr uint32_t kLayer_Ignored = 5;
    if ((self && (RigidBodyFilterInfo(self) & 0x1F) == kLayer_Ignored) ||
        (other && (RigidBodyFilterInfo(other) & 0x1F) == kLayer_Ignored))
        return;
    if (match) {
        partner = match;
        field_1C1 = 1;
        field_1C0 = 1;
    } else if (ContactEventProjectedVelocity(event) < -objects::g_mechanicSparkRunnerMinSpeedForImpactFX.Get() &&
               normalY <= 0.2f && normalY > -0.2f && !otherEntity) {
        field_1C0 = 1;   // a hard, sideways bump into something that is not an entity
    }
}

} // namespace entity
} // namespace sly
