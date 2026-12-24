// openTIT - Definitions of the minigame targets (TargetableDefA and
// friends; see PropEntities.h): their descriptions, parsers, constructors
// and factories.
#include "sly/entity/PropEntities.h"
#include "ape/core/ApeString.h"

#include "ape/xml/ApeXml.h"
#include "sly/entity/PhysicsHooks.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace sly {
namespace entity {

namespace {

constexpr uint32_t kDefClass_TargetableA = 0x100;

constexpr uint32_t kAttr_Damage[10] = {
    0x824F3B6Fu, 0x6B5A442Du, 0xAD6099F3u, 0xA274B629u, ape::NameHash("ImpactDamageScalar"),
    0x9FF13A0Au, ape::NameHash("ImpactDamageMax"), 0x825857B0u, 0x6C74B00Cu, 0x86D97BF8u,
};

float* DamageField(PropDamageSettings& damage, int index)
{
    float* fields[10] = { &damage.impactScale, &damage.impactPush, &damage.blastScale, &damage.blastPush,
                          &damage.collisionScale, &damage.collisionThreshold, &damage.collisionMax,
                          &damage.environmentScale, &damage.environmentPush, &damage.projectileScale };
    return fields[index];
}

void SetDamageDefaults(PropDamageSettings& damage)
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

// "targetingFlags": six comma separated integers; anything else earns a
// warning (stripped) and keeps `flags`.
void ParseTargetingFlags(ape::xml::XmlElement* elem, uint8_t (&flags)[6])
{
    const char* text = elem->GetString("targetingFlags");
    if (!text)
        return;
    int values[6];
    if (std::sscanf(text, "%d,%d,%d,%d,%d,%d", &values[0], &values[1], &values[2], &values[3], &values[4],
                    &values[5]) == 6) {
        for (int i = 0; i < 6; ++i)
            flags[i] = uint8_t(values[i]);
    }
}

} // namespace

// -- TargetableDefA ----------------------------------------------------------------------

// The class defaults (inline in the factory and the parser).
TargetableDefADesc::TargetableDefADesc(const EntityDefDesc& loader)
    : ScriptedEntityDefDesc(kDefClass_Scripted | kDefClass_TargetableA, loader)
{
    SetDamageDefaults(damage);
}

// @func 0x0017CD54 TargetableDefADesc::Parse
void TargetableDefADesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                               const EntityDef* parent)
{
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);

    TargetableDefADesc defaults(loader);
    defaults.geomName = "";
    defaults.templateName = "";
    // A parent of another class only earns a warning (stripped).
    if (parent && (parent->classBits & kDefClass_TargetableA)) {
        const auto* target = static_cast<const TargetableDefA*>(parent);
        if (target->templateBody) {
            defaults.bodyName = HavokBodyName(target->templateBody);
            const RigidBodyMaterial material = RigidBodyGetMaterial(target->templateBody);
            defaults.mass = material.mass;
            defaults.friction = material.friction;
            defaults.restitution = material.restitution;
        }
        defaults.field_8C = target->field_C0;
        defaults.damage = target->damage;
        defaults.field_B8 = target->field_EC;
        defaults.field_BC = target->field_F8;   // NOTE: as on the console (not field_F0)
        defaults.field_C0 = target->field_F4;
        defaults.field_C8 = target->field_FC;
        defaults.field_D0 = target->field_104;
        defaults.field_D4 = target->field_108;
        defaults.field_D8 = target->field_10C;
        defaults.field_DC = target->field_110;
        defaults.field_E0 = target->field_114;
        defaults.field_E4 = target->field_118;
        for (int i = 0; i < 6; ++i)
            defaults.targetingFlags[i] = target->targetingFlags[i];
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
    elem->GetFloat(ape::NameHash("GravityScalar"), &field_B8, defaults.field_B8);
    elem->GetFloat(ape::NameHash("Speed"), &field_BC, defaults.field_BC);
    // NOTE: both take field_C0 as their default, as on the console.
    elem->GetFloat(0x001FE6E0u, &field_C0, defaults.field_C0);
    elem->GetFloat(ape::NameHash("StopDamp"), &field_C4, defaults.field_C0);
    elem->GetFloat(ape::NameHash("RotStrength"), &field_CC, defaults.field_CC);
    elem->GetFloat(ape::NameHash("RotDamp"), &field_C8, defaults.field_C8);
    elem->GetHash(ape::NameHash("Reticle"), &field_D0, defaults.field_D0);
    elem->GetFloat(ape::NameHash("ReticleDistance"), &field_D4, defaults.field_D4);
    elem->GetBool(0x07248538u, &field_D8, defaults.field_D8);
    elem->GetHash(ape::NameHash("GunObj"), &field_DC, defaults.field_DC);
    elem->GetHash(0xD49CCAAEu, &field_E0, defaults.field_E0);
    elem->GetBool(0xB8A0F299u, &field_E4, defaults.field_E4);
    // NOTE: only the first flag comes from the parent; the others start at 1.
    targetingFlags[0] = defaults.targetingFlags[0];
    for (int i = 1; i < 6; ++i)
        targetingFlags[i] = 1;
    ParseTargetingFlags(elem, targetingFlags);
    flags[0] = true;
}

// @func 0x0017C918 TargetableDefA::TargetableDefA
TargetableDefA::TargetableDefA(const TargetableDefADesc& desc)
    : ScriptedEntityDef(desc), field_C0(desc.field_8C), damage(desc.damage), field_EC(desc.field_B8),
      field_F0(desc.field_BC), field_F4(desc.field_C0), field_F8(desc.field_C4), field_FC(desc.field_C8),
      field_100(desc.field_CC), field_104(desc.field_D0), field_108(desc.field_D4), field_10C(desc.field_D8),
      field_110(desc.field_DC), field_114(desc.field_E0), field_118(desc.field_E4)
{
    for (int i = 0; i < 6; ++i)
        targetingFlags[i] = desc.targetingFlags[i];
    if (damage.collisionMax < 0.0f)
        damage.collisionMax = desc.field_4C;
    templateBody = TargetableDefCreateBody(desc.bodyName, desc.mass, desc.friction, desc.restitution);
}

// @func 0x0017D640 CreateTargetableDefA
EntityDef* CreateTargetableDefA(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                const EntityDef* parent)
{
    TargetableDefADesc desc(loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);
    return new TargetableDefA(desc);
}


// -- TargetableDefB ----------------------------------------------------------------------

namespace {
constexpr uint32_t kDefClass_TargetableB = 0x200;
constexpr uint32_t kElem_StackInfo = ape::NameHash("ChildEntity");
}

TargetableDefBDesc::TargetableDefBDesc(const EntityDefDesc& loader)
    : ScriptedEntityDefDesc(kDefClass_Scripted | kDefClass_TargetableB, loader)
{
    SetDamageDefaults(damage);
}

// @func 0x0018EFB0 TargetableDefBDesc::Parse
void TargetableDefBDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                               const EntityDef* parent)
{
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);

    TargetableDefBDesc defaults(loader);
    defaults.geomName = "";
    defaults.templateName = "";
    // A parent of another class only earns a warning (stripped).
    if (parent && (parent->classBits & kDefClass_TargetableB)) {
        const auto* target = static_cast<const TargetableDefB*>(parent);
        if (target->templateBody) {
            defaults.bodyName = HavokBodyName(target->templateBody);
            const RigidBodyMaterial material = RigidBodyGetMaterial(target->templateBody);
            defaults.mass = material.mass;
            defaults.friction = material.friction;
            defaults.restitution = material.restitution;
        }
        defaults.field_8C = target->field_C0;
        defaults.damage = target->damage;
        defaults.field_B8 = target->field_EC;
        defaults.field_BC = target->field_F0;
        defaults.field_C0 = target->field_F4;
        defaults.field_C4 = target->field_F8;
        defaults.field_C8 = target->field_FC;
        defaults.field_CC = target->field_100;
        defaults.field_D0 = target->field_104;
        defaults.field_D4 = target->field_108;
        defaults.field_D8 = target->field_10C;
        defaults.field_DC = target->field_110;
        defaults.field_E0 = target->field_114;
        defaults.field_E4 = target->field_118;
        defaults.field_E8 = target->field_11C;
        for (int i = 0; i < 6; ++i)
            defaults.targetingFlags[i] = target->targetingFlags[i];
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
    elem->GetFloat(ape::NameHash("GravityScalar"), &field_B8, defaults.field_B8);
    elem->GetFloat(ape::NameHash("Speed"), &field_BC, defaults.field_BC);
    elem->GetFloat(ape::NameHash("turnSpeed"), &field_C0, defaults.field_C0);
    elem->GetFloat(ape::NameHash("ShootRadius"), &field_C4, defaults.field_C4);
    elem->GetBool(0x7883C439u, &field_C8, defaults.field_C8);
    elem->GetHash(ape::NameHash("gunObject"), &field_CC, defaults.field_CC);
    elem->GetHash(0x00241C53u, &field_D0, defaults.field_D0);
    elem->GetFloat(0x5161B474u, &field_D4, defaults.field_D4);
    // NOTE: both take field_D8 as their default, as on the console.
    elem->GetFloat(ape::NameHash("Radius"), &field_D8, defaults.field_D8);
    elem->GetFloat(ape::NameHash("height"), &field_DC, defaults.field_D8);
    elem->GetFloat(0xDBAF7E49u, &field_E0, defaults.field_E0);
    elem->GetFloat(0x00DE534Eu, &field_E4, defaults.field_E4);
    elem->GetBool(0x641217B3u, &field_E8, defaults.field_E8);
    // NOTE: only the first flag comes from the parent; the others start at 1.
    targetingFlags[0] = defaults.targetingFlags[0];
    for (int i = 1; i < 6; ++i)
        targetingFlags[i] = 1;
    ParseTargetingFlags(elem, targetingFlags);
    flags[0] = false;
}

// @func 0x0018EA50 TargetableDefB::TargetableDefB
TargetableDefB::TargetableDefB(const TargetableDefBDesc& desc)
    : ScriptedEntityDef(desc), field_C0(desc.field_8C), damage(desc.damage), field_EC(desc.field_B8),
      field_F0(desc.field_BC), field_F4(desc.field_C0), field_F8(desc.field_C4), field_FC(desc.field_C8),
      field_100(desc.field_CC), field_104(desc.field_D0), field_108(desc.field_D4), field_10C(desc.field_D8),
      field_110(desc.field_DC), field_114(desc.field_E0), field_118(desc.field_E4), field_11C(desc.field_E8),
      entries(4)
{
    for (int i = 0; i < 6; ++i)
        targetingFlags[i] = desc.targetingFlags[i];
    if (damage.collisionMax < 0.0f)
        damage.collisionMax = desc.field_4C;
    templateBody = TargetableDefCreateBody(desc.bodyName, desc.mass, desc.friction, desc.restitution);
}

// @func 0x0018F8E8 CreateTargetableDefB
EntityDef* CreateTargetableDefB(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                const EntityDef* parent)
{
    TargetableDefBDesc desc(loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);
    auto* def = new TargetableDefB(desc);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(kElem_StackInfo); child;
         child = child->NextSiblingElement(kElem_StackInfo)) {
        auto* info = new TargetStackInfo();
        def->entries.PushBack(info);
        child->GetHash(ape::NameHash("Name"), &info->templateName, 0);
        child->GetHash(ape::NameHash("Part"), &info->field_24, 0);
        child->GetHash(ape::NameHash("Entity"), &info->field_28, 0);
        child->GetFloat(ape::NameHash("RotateDir"), &info->spinRate, 0.0f);
        child->GetHash(ape::NameHash("RotateStyle"), &info->field_30, 0);
        child->GetBool(0x8A0781F4u, &info->field_36, false);
        child->GetBool(0x716F7D47u, &info->field_34, false);
        child->GetBool(ape::NameHash("ProtectHealth"), &info->shieldsParent, false);
        child->GetBool(ape::NameHash("NeedsLoop"), &info->field_37, false);
        child->GetInt(ape::NameHash("Stage"), &info->field_38, 0);
        if (const char* text = child->GetString(ape::NameHash("Name")))
            std::snprintf(info->name, sizeof(info->name), "%s", text);
    }
    return def;
}

// -- PushBlockDef ------------------------------------------------------------------------

namespace {
constexpr uint32_t kType_PushBlock = 0x20000;
constexpr uint32_t kElem_PushBlockPoint = ape::NameHash("RayCast");
constexpr uint32_t kAttr_PushBlockPoint = ape::NameHash("OffsetXY");
constexpr uint32_t kAttr_PushBlockHashes[4] = { 0x5FF50739u, 0x9F02410Au, 0x9E5D5D17u, 0x5FF06C19u };
constexpr uint32_t kAttr_PushBlockFlags[3] = { ape::NameHash("IsAnimated"), ape::NameHash("AnimateOffscreen"), ape::NameHash("NoTarget") };  // bits 31, 30, 29
constexpr size_t kMaxPushBlockPoints = 4;
}

PushBlockDefDesc::PushBlockDefDesc(const EntityDefDesc& loader)
    : ScriptedEntityDefDesc(kDefClass_Scripted, loader), points(8)
{
    typeBits |= kType_PushBlock;
}

// @func 0x001B3BDC PushBlockDefDesc::Parse
void PushBlockDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                             const EntityDef* parent)
{
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);

    PushBlockDefDesc defaults(loader);
    defaults.bodyName = "";
    // A parent of another class only earns a warning (stripped).
    if (parent && (parent->typeBits & kType_PushBlock)) {
        const auto* block = static_cast<const PushBlockDef*>(parent);
        if (block->templateBody)
            defaults.bodyName = HavokBodyName(block->templateBody);
        defaults.field_A4 = block->field_E8;
        defaults.field_A8 = block->field_EC;
        defaults.navMode = block->navMode;
        defaults.blockFlags = block->blockFlags & 0xE0000000u;
        for (int i = 0; i < 4; ++i)
            defaults.field_90[i] = block->field_D4[i];
        for (const PushBlockPoint& point : block->points)
            defaults.points.PushBack(point);
    }

    if (!geomName || !*geomName)
        geomName = defaults.geomName;
    if (!templateName || !*templateName)
        templateName = defaults.templateName;

    for (const PushBlockPoint& point : defaults.points)
        points.PushBack(point);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(kElem_PushBlockPoint); child;
         child = child->NextSiblingElement(kElem_PushBlockPoint)) {
        if (points.Count() >= kMaxPushBlockPoints)
            continue;
        PushBlockPoint point{ { 0.0f, 0.0f } };
        if (child->GetVec2(kAttr_PushBlockPoint, point.xy, point.xy) == ape::xml::kQuery_Ok)
            points.PushBack(point);
    }
    for (int i = 0; i < 4; ++i)
        elem->GetHash(kAttr_PushBlockHashes[i], &field_90[i], defaults.field_90[i]);
    const char* body = elem->GetString("colObjName");
    bodyName = body ? body : defaults.bodyName;
    elem->GetFloat(ape::NameHash("MoveSpeed"), &field_A4, defaults.field_A4);
    elem->GetFloat(ape::NameHash("ImpactSpeedScale"), &field_A8, defaults.field_A8);
    elem->GetHash(ape::NameHash("ObstacleType"), &navMode, defaults.navMode);
    for (int i = 0; i < 3; ++i) {
        const uint32_t bit = 0x80000000u >> i;
        bool value = false;
        elem->GetBool(kAttr_PushBlockFlags[i], &value, (defaults.blockFlags & bit) != 0);
        blockFlags = value ? (blockFlags | bit) : (blockFlags & ~bit);
    }
}

// @func 0x001B37E8 PushBlockDef::PushBlockDef
PushBlockDef::PushBlockDef(const PushBlockDefDesc& desc)
    : ScriptedEntityDef(desc), points(desc.points.Count()), field_E8(desc.field_A4), field_EC(desc.field_A8),
      navMode(desc.navMode)
{
    blockFlags = (blockFlags & 0x1FFFFFFFu) | (desc.blockFlags & 0xE0000000u);
    for (const PushBlockPoint& point : desc.points)
        points.PushBack(point);
    for (int i = 0; i < 4; ++i)
        field_D4[i] = desc.field_90[i];
    templateBody = PushBlockDefCreateBody(desc.bodyName);
}

// @func 0x001B4394 CreatePushBlockDef
EntityDef* CreatePushBlockDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                              const EntityDef* parent)
{
    PushBlockDefDesc desc(loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);
    return new PushBlockDef(desc);
}

// -- TargetableDefC ("Item") -------------------------------------------------------------

namespace {
constexpr uint32_t kDefClass_TargetableC = 0x20;
// Flag attributes for bits 15 down to 3 of TargetableDefCDesc::flagBits.
constexpr uint32_t kAttr_TargetableCFlags[13] = { ape::NameHash("NoCollide"), 0xB5D9033Cu, 0x88D0410Du, 0xAB0BE3EDu, ape::NameHash("stickY"),
                                                  0x7A3FBFFBu, 0xB0D191A7u, ape::NameHash("ObstacleRadar"), ape::NameHash("IsAnimated"), ape::NameHash("NoTarget"),
                                                  ape::NameHash("NoCarry"), ape::NameHash("NoThrowAt"), 0xD13F28E4u };
} // namespace

// @func 0x007576D8 TargetableDefCDesc::TargetableDefCDesc
// NOTE: the console constructor takes every default as an argument; both
// callers pass the same values, which are the member defaults here.
TargetableDefCDesc::TargetableDefCDesc(const EntityDefDesc& loader)
    : ScriptedEntityDefDesc(kDefClass_Scripted | kDefClass_TargetableC, loader)
{
    field_4C = 100.0f;
    damage.impactScale = 1.0f;
    damage.impactPush = 1.0f;
    damage.blastScale = 1.0f;
    damage.blastPush = 1.0f;
    damage.collisionScale = 0.0f;
    damage.collisionThreshold = 0.3f;
    damage.collisionMax = -1.0f;
    damage.environmentScale = 1.0f;
    damage.environmentPush = 1.0f;
    damage.projectileScale = 1.0f;
}

// @func 0x001F9078 TargetableDefCDesc::Parse
void TargetableDefCDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                               const EntityDef* parent)
{
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);

    TargetableDefCDesc defaults(loader);
    defaults.geomName = "";
    defaults.templateName = "";
    // A parent of another class only earns a warning (stripped).
    if (parent && (parent->classBits & kDefClass_TargetableC)) {
        const auto* target = static_cast<const TargetableDefC*>(parent);
        defaults.bodyOffset = target->bodyOffset;
        if (target->templateBody) {
            defaults.bodyName = HavokBodyName(target->templateBody);
            const RigidBodyMaterial material = RigidBodyGetMaterial(target->templateBody);
            defaults.mass = material.mass;
            defaults.friction = material.friction;
            defaults.restitution = material.restitution;
            defaults.linearDamping = material.linearDamping;
            defaults.angularDamping = material.angularDamping;
        }
        defaults.gravityFactor = target->gravityFactor;
        defaults.field_BC = target->field_E4;
        defaults.damage = target->damage;
        defaults.field_E8 = target->field_110;
        defaults.field_EC = target->field_114;
        defaults.field_F0 = target->field_118;
        defaults.navType = target->navType;
        defaults.flagBits = (target->hitFlags >> 16) & 0xFFF8u;
        for (int i = 0; i < 6; ++i)
            defaults.targetingFlags[i] = target->targetingFlags[i];
    }

    if (!geomName || !*geomName)
        geomName = defaults.geomName;
    if (!templateName || !*templateName)
        templateName = defaults.templateName;

    elem->GetVec3(ape::NameHash("ColSize"), &bodyOffset.x, &defaults.bodyOffset.x);
    elem->GetVec3(ape::NameHash("ColOffset"), &aimOffset.x, &defaults.aimOffset.x);
    const char* body = elem->GetString("colObjName");
    bodyName = body ? body : defaults.bodyName;
    elem->GetFloat(ape::NameHash("Mass"), &mass, defaults.mass);
    elem->GetFloat(ape::NameHash("friction"), &friction, defaults.friction);
    elem->GetFloat(ape::NameHash("restitution"), &restitution, defaults.restitution);
    elem->GetFloat(ape::NameHash("linearDamping"), &linearDamping, defaults.linearDamping);
    elem->GetFloat(ape::NameHash("angularDamping"), &angularDamping, defaults.angularDamping);
    elem->GetFloat(ape::NameHash("GravityScalar"), &gravityFactor, defaults.gravityFactor);
    elem->GetFloat(ape::NameHash("LifetimeMax"), &field_BC, defaults.field_BC);
    for (int i = 0; i < 10; ++i) {
        // The blast push is only read for a positive blast scale.
        if (i == 3 && damage.blastScale <= 0.0f) {
            damage.blastPush = 0.0f;
            continue;
        }
        elem->GetFloat(kAttr_Damage[i], DamageField(damage, i), *DamageField(defaults.damage, i));
    }
    elem->GetFloat(ape::NameHash("FadeOutTime"), &field_E8, defaults.field_E8);
    elem->GetFloat(0xBC97EF2Bu, &field_EC, defaults.field_EC);
    elem->GetFloat(0x55B0EB25u, &field_F0, defaults.field_F0);
    elem->GetHash(ape::NameHash("ObstacleType"), &navType, defaults.navType);
    for (int i = 0; i < 13; ++i) {
        const uint32_t bit = 1u << (15 - i);
        bool value = false;
        elem->GetBool(kAttr_TargetableCFlags[i], &value, (defaults.flagBits & bit) != 0);
        flagBits = value ? (flagBits | bit) : (flagBits & ~bit);
    }
    for (int i = 0; i < 6; ++i)
        targetingFlags[i] = defaults.targetingFlags[i];
    ParseTargetingFlags(elem, targetingFlags);
}

// @func 0x001F85F0 TargetableDefC::TargetableDefC
TargetableDefC::TargetableDefC(const TargetableDefCDesc& desc)
    : ScriptedEntityDef(desc), bodyOffset(desc.bodyOffset), aimOffset(desc.aimOffset), gravityFactor(desc.gravityFactor),
      field_E4(desc.field_BC), damage(desc.damage), field_110(desc.field_E8), field_114(desc.field_EC),
      field_118(desc.field_F0), navType(desc.navType)
{
    hitFlags = (hitFlags & 0x0007FFFFu) | ((desc.flagBits & 0xFFF8u) << 16);
    for (int i = 0; i < 6; ++i)
        targetingFlags[i] = desc.targetingFlags[i];
    if (damage.collisionMax < 0.0f)
        damage.collisionMax = desc.field_4C;
    TargetableBodySettings body;
    body.bodyName = desc.bodyName;
    body.offset = bodyOffset;
    body.mass = desc.mass;
    body.friction = desc.friction;
    body.restitution = desc.restitution;
    body.linearDamping = desc.linearDamping;
    body.angularDamping = desc.angularDamping;
    body.gravityFactor = gravityFactor;
    body.navType = navType;
    body.hitFlags = hitFlags;
    templateBody = TargetableDefCCreateBody(body);
}

// @func 0x001F9BA0 CreateTargetableDefC
EntityDef* CreateTargetableDefC(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                                const EntityDef* parent)
{
    TargetableDefCDesc desc(loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);
    return new TargetableDefC(desc);
}

// -- TargetableCLinkedDef ----------------------------------------------------------------

namespace {
constexpr uint32_t kDefClass_TargetableCLinked = 0x40;
constexpr float kDegToRadians = 0.017453292f;
constexpr uint32_t kReward_Health = ape::NameHash("Health");
constexpr uint32_t kReward_Time = ape::NameHash("Time");
constexpr uint32_t kReward_1AD44BCD = ape::NameHash("Monetary");
constexpr uint32_t kReward_Bomb = ape::NameHash("Bomb");
constexpr uint32_t kReward_Ability = ape::NameHash("ability");
constexpr uint32_t kReward_8D057FB5 = ape::NameHash("powBit");
// Flag attributes for bits 31 down to 22 of the link flags.
constexpr uint32_t kAttr_LinkFlags[10] = { 0x0A2882D4u, ape::NameHash("LockY"), 0xCC917892u, 0x834B9881u, ape::NameHash("IsTreasure"),
                                           0x4D058766u, 0x49EEE8B3u, 0x4C05A62Bu, 0xEBF777CEu, 0xF08E2C6Eu };

// A vector given in degrees, converted to radians when present.
void GetDegreesVec3(ape::xml::XmlElement* elem, uint32_t name, ape::Vec3& out, const ape::Vec3& fallback)
{
    if (elem->GetVec3(name, &out.x, &fallback.x) == ape::xml::kQuery_Ok)
        out = { out.x * kDegToRadians, out.y * kDegToRadians, out.z * kDegToRadians, out.pad };
}

// Quaternion of Euler angles (radians).
ape::Vec4 QuatFromEuler(const ape::Vec3& euler)
{
    const float cx = std::cos(euler.x * 0.5f), sx = std::sin(euler.x * 0.5f);
    const float cy = std::cos(euler.y * 0.5f), sy = std::sin(euler.y * 0.5f);
    const float cz = std::cos(euler.z * 0.5f), sz = std::sin(euler.z * 0.5f);
    return { sy * sz * cx + cy * cz * sx, cz * sy * cx + cy * sz * sx, cy * sz * cx - cz * sy * sx,
             cy * cz * cx - sy * sz * sx };
}
} // namespace

TargetableCLinkedDefDesc::TargetableCLinkedDefDesc(const EntityDefDesc& loader) : TargetableDefCDesc(loader)
{
    classBits |= kDefClass_TargetableCLinked;
}

// @func 0x001FDF7C TargetableCLinkedDef::TargetableCLinkedDef
TargetableCLinkedDef::TargetableCLinkedDef(const TargetableCLinkedDefDesc& desc)
    : TargetableDefC(desc), field_130(desc.field_100), field_140(desc.field_110), rotation(desc.rotation),
      field_160(desc.field_130), field_170(desc.field_140), field_180(desc.field_150), field_190(desc.field_160),
      field_194(desc.field_164), field_198(desc.field_168), field_19C(desc.field_16C), field_1A0(desc.field_170),
      field_1A4(desc.field_174), field_1A8(desc.field_178), rewardKind(desc.rewardKind),
      rewardValue(desc.rewardValue), field_1B4(desc.field_184), field_1B8(desc.field_188),
      field_1BC(desc.field_18C), field_1C0(desc.field_190)
{
    linkFlags = (linkFlags & 0x003FFFFFu) | (desc.linkFlags & 0xFFC00000u);
}

// @func 0x001FE170 CreateTargetableCLinkedDef
// The TargetableDefC attributes, then the linked ones; another linked
// definition as `parent` supplies their defaults.
EntityDef* CreateTargetableCLinkedDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                      const EntityDefDesc& loader, const EntityDef* parent)
{
    TargetableCLinkedDefDesc desc(loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);

    TargetableCLinkedDefDesc defaults(loader);
    // A parent of another class only earns a warning (stripped).
    if (parent && (parent->classBits & kDefClass_TargetableCLinked)) {
        const auto* linked = static_cast<const TargetableCLinkedDef*>(parent);
        defaults.field_100 = linked->field_130;
        defaults.field_110 = linked->field_140;
        defaults.rotation = linked->rotation;
        defaults.field_130 = linked->field_160;
        defaults.field_140 = linked->field_170;
        defaults.field_150 = linked->field_180;
        defaults.field_160 = linked->field_190;
        defaults.field_164 = linked->field_194;
        defaults.field_168 = linked->field_198;
        defaults.field_16C = linked->field_19C;
        defaults.field_170 = linked->field_1A0;
        defaults.field_174 = linked->field_1A4;
        defaults.field_178 = linked->field_1A8;
        defaults.rewardKind = linked->rewardKind;
        defaults.rewardValue = linked->rewardValue;
        defaults.field_184 = linked->field_1B4;
        defaults.field_188 = linked->field_1B8;
        defaults.field_18C = linked->field_1BC;
        defaults.field_190 = linked->field_1C0;
        defaults.linkFlags = linked->linkFlags & 0xFFC00000u;
    }

    GetDegreesVec3(elem, 0xAABBF852u, desc.field_100, defaults.field_100);
    GetDegreesVec3(elem, 0xAA4FC800u, desc.field_110, defaults.field_110);
    // NOTE: the parent's rotation is not the default here: without the
    // attribute the description keeps the identity.
    const ape::Vec3 noAngles{ 0.0f, 0.0f, 0.0f, 0.0f };
    ape::Vec3 euler = noAngles;
    if (elem->GetVec3(ape::NameHash("ApproachRot"), &euler.x, &noAngles.x) == ape::xml::kQuery_Ok)
        desc.rotation = QuatFromEuler({ euler.x * kDegToRadians, euler.y * kDegToRadians, euler.z * kDegToRadians, 0.0f });
    elem->GetVec3(ape::NameHash("ApproachOffset"), &desc.field_130.x, &defaults.field_130.x);
    elem->GetVec3(ape::NameHash("ApproachEndScale"), &desc.field_140.x, &defaults.field_140.x);
    elem->GetHash(ape::NameHash("ApproachPart"), &desc.field_160, defaults.field_160);
    elem->GetFloat(ape::NameHash("ApproachAccel"), &desc.field_164, defaults.field_164);
    elem->GetFloat(0x84B98EBBu, &desc.field_168, defaults.field_168);
    elem->GetFloat(0xA12FA1B9u, &desc.field_16C, defaults.field_16C);
    elem->GetFloat(ape::NameHash("ApproachRotInterpSpeed"), &desc.field_170, defaults.field_170);
    elem->GetFloat(0x149D1641u, &desc.field_174, defaults.field_174);
    elem->GetFloat(ape::NameHash("NoCollectTime"), &desc.field_178, defaults.field_178);
    // The value is read as the kind says (the description's own value, zero,
    // is the default). NOTE: the console's float default is a stale register.
    constexpr uint32_t kAttr_RewardValue = ape::NameHash("CollectValue");
    if (elem->GetHash(ape::NameHash("CollectType"), &desc.rewardKind, defaults.rewardKind) == ape::xml::kQuery_Ok) {
        switch (desc.rewardKind) {
        case kReward_Health:
        case kReward_Time: {
            float value = 0.0f;
            elem->GetFloat(kAttr_RewardValue, &value, 0.0f);
            std::memcpy(&desc.rewardValue, &value, sizeof(value));
            break;
        }
        case kReward_1AD44BCD:
        case kReward_Bomb:
        case kReward_8D057FB5: {
            int32_t value = 0;
            elem->GetInt(kAttr_RewardValue, &value, static_cast<int32_t>(desc.rewardValue));
            desc.rewardValue = static_cast<uint32_t>(value);
            break;
        }
        case kReward_Ability:
            elem->GetHash(kAttr_RewardValue, &desc.rewardValue, desc.rewardValue);
            break;
        default:
            break;
        }
    }
    elem->GetHash(0xEFE5DFE7u, &desc.field_184, defaults.field_184);
    elem->GetFloat(0xCF1529C8u, &desc.field_188, defaults.field_188);
    elem->GetVec3(ape::NameHash("AttachSplineOffset"), &desc.field_150.x, &defaults.field_150.x);
    elem->GetFloat(ape::NameHash("AttachSplineDuration"), &desc.field_18C, defaults.field_18C);
    elem->GetHash(0xB0E03CC1u, &desc.field_190, defaults.field_190);
    for (int i = 0; i < 10; ++i) {
        const uint32_t bit = 0x80000000u >> i;
        bool value = false;
        elem->GetBool(kAttr_LinkFlags[i], &value, (defaults.linkFlags & bit) != 0);
        desc.linkFlags = value ? (desc.linkFlags | bit) : (desc.linkFlags & ~bit);
    }
    return new TargetableCLinkedDef(desc);
}

} // namespace entity
} // namespace sly
