// openTIT - Definitions of the minigame targets (TargetableDefA and
// friends; see PropEntities.h): their descriptions, parsers, constructors
// and factories.
#include "sly/entity/PropEntities.h"

#include "ape/xml/ApeXml.h"
#include "sly/entity/PhysicsHooks.h"

#include <cstdio>

namespace sly {
namespace entity {

namespace {

constexpr uint32_t kDefClass_TargetableA = 0x100;

constexpr uint32_t kAttr_Damage[10] = {
    0x824F3B6Fu, 0x6B5A442Du, 0xAD6099F3u, 0xA274B629u, 0x9AB17C61u,
    0x9FF13A0Au, 0x4AD59CEFu, 0x825857B0u, 0x6C74B00Cu, 0x86D97BF8u,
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
        if (target->collisionShape) {
            defaults.bodyName = HavokBodyName(target->collisionShape);
            const RigidBodyMaterial material = RigidBodyGetMaterial(target->collisionShape);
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
    elem->GetFloat(0x0023FEF4u, &mass, defaults.mass);
    elem->GetFloat(0xD9BA76FAu, &friction, defaults.friction);
    elem->GetFloat(0x5AF2884Au, &restitution, defaults.restitution);
    elem->GetFloat(0x43B894DBu, &field_8C, defaults.field_8C);
    for (int i = 0; i < 10; ++i)
        elem->GetFloat(kAttr_Damage[i], DamageField(damage, i), *DamageField(defaults.damage, i));
    elem->GetFloat(0xCEDD379Au, &field_B8, defaults.field_B8);
    elem->GetFloat(0x04B70827u, &field_BC, defaults.field_BC);
    // NOTE: both take field_C0 as their default, as on the console.
    elem->GetFloat(0x001FE6E0u, &field_C0, defaults.field_C0);
    elem->GetFloat(0x94E315E2u, &field_C4, defaults.field_C0);
    elem->GetFloat(0x53CAD6F8u, &field_CC, defaults.field_CC);
    elem->GetFloat(0x7D4D7117u, &field_C8, defaults.field_C8);
    elem->GetHash(0x6C3F4814u, &field_D0, defaults.field_D0);
    elem->GetFloat(0xD1A77009u, &field_D4, defaults.field_D4);
    elem->GetBool(0x07248538u, &field_D8, defaults.field_D8);
    elem->GetHash(0x7DFA87B7u, &field_DC, defaults.field_DC);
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
    collisionShape = TargetableDefCreateBody(desc.bodyName, desc.mass, desc.friction, desc.restitution);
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
constexpr uint32_t kElem_StackInfo = 0x523827DFu;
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
        if (target->collisionShape) {
            defaults.bodyName = HavokBodyName(target->collisionShape);
            const RigidBodyMaterial material = RigidBodyGetMaterial(target->collisionShape);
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
    elem->GetFloat(0x0023FEF4u, &mass, defaults.mass);
    elem->GetFloat(0xD9BA76FAu, &friction, defaults.friction);
    elem->GetFloat(0x5AF2884Au, &restitution, defaults.restitution);
    elem->GetFloat(0x43B894DBu, &field_8C, defaults.field_8C);
    for (int i = 0; i < 10; ++i)
        elem->GetFloat(kAttr_Damage[i], DamageField(damage, i), *DamageField(defaults.damage, i));
    elem->GetFloat(0xCEDD379Au, &field_B8, defaults.field_B8);
    elem->GetFloat(0x04B70827u, &field_BC, defaults.field_BC);
    elem->GetFloat(0x9FC855CAu, &field_C0, defaults.field_C0);
    elem->GetFloat(0xB595B151u, &field_C4, defaults.field_C4);
    elem->GetBool(0x7883C439u, &field_C8, defaults.field_C8);
    elem->GetHash(0x4578545Fu, &field_CC, defaults.field_CC);
    elem->GetHash(0x00241C53u, &field_D0, defaults.field_D0);
    elem->GetFloat(0x5161B474u, &field_D4, defaults.field_D4);
    // NOTE: both take field_D8 as their default, as on the console.
    elem->GetFloat(0x8FA16092u, &field_D8, defaults.field_D8);
    elem->GetFloat(0x7ECB8527u, &field_DC, defaults.field_D8);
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
    collisionShape = TargetableDefCreateBody(desc.bodyName, desc.mass, desc.friction, desc.restitution);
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
        child->GetHash(0x0024728Bu, &info->templateName, 0);
        child->GetHash(0x00255BF3u, &info->field_24, 0);
        child->GetHash(0x7A30D7E3u, &info->field_28, 0);
        child->GetFloat(0x5B9EF532u, &info->spinRate, 0.0f);
        child->GetHash(0xF08EF516u, &info->field_30, 0);
        child->GetBool(0x8A0781F4u, &info->field_36, false);
        child->GetBool(0x716F7D47u, &info->field_34, false);
        child->GetBool(0x1B3959CBu, &info->shieldsParent, false);
        child->GetBool(0xE757CAA1u, &info->field_37, false);
        child->GetInt(0x04B8CADEu, &info->field_38, 0);
        if (const char* text = child->GetString(0x0024728Bu))
            std::snprintf(info->name, sizeof(info->name), "%s", text);
    }
    return def;
}

// -- PushBlockDef ------------------------------------------------------------------------

namespace {
constexpr uint32_t kType_PushBlock = 0x20000;
constexpr uint32_t kElem_PushBlockPoint = 0x65AF9A49u;
constexpr uint32_t kAttr_PushBlockPoint = 0x01968AD4u;
constexpr uint32_t kAttr_PushBlockHashes[4] = { 0x5FF50739u, 0x9F02410Au, 0x9E5D5D17u, 0x5FF06C19u };
constexpr uint32_t kAttr_PushBlockFlags[3] = { 0xBA6158CDu, 0xA499B8DAu, 0x8CB95A92u };   // bits 31, 30, 29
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
        if (block->collisionShape)
            defaults.bodyName = HavokBodyName(block->collisionShape);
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
    elem->GetFloat(0xE6DF8EF6u, &field_A4, defaults.field_A4);
    elem->GetFloat(0xA05FDB29u, &field_A8, defaults.field_A8);
    elem->GetHash(0x5B1E4A49u, &navMode, defaults.navMode);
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
    collisionShape = PushBlockDefCreateBody(desc.bodyName);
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
constexpr uint32_t kAttr_TargetableCFlags[13] = { 0x9EB9A73Du, 0xB5D9033Cu, 0x88D0410Du, 0xAB0BE3EDu, 0x926425E9u,
                                                  0x7A3FBFFBu, 0xB0D191A7u, 0x0883B9B7u, 0xBA6158CDu, 0x8CB95A92u,
                                                  0xA8C3D7DAu, 0x1667C898u, 0xD13F28E4u };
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
        if (target->collisionShape) {
            defaults.bodyName = HavokBodyName(target->collisionShape);
            const RigidBodyMaterial material = RigidBodyGetMaterial(target->collisionShape);
            defaults.mass = material.mass;
            defaults.friction = material.friction;
            defaults.restitution = material.restitution;
            defaults.linearDamping = material.linearDamping;
            defaults.angularDamping = material.angularDamping;
        }
        defaults.field_B8 = target->field_E0;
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

    elem->GetVec3(0x63662D61u, &bodyOffset.x, &defaults.bodyOffset.x);
    elem->GetVec3(0x1B89D5F3u, &aimOffset.x, &defaults.aimOffset.x);
    const char* body = elem->GetString("colObjName");
    bodyName = body ? body : defaults.bodyName;
    elem->GetFloat(0x0023FEF4u, &mass, defaults.mass);
    elem->GetFloat(0xD9BA76FAu, &friction, defaults.friction);
    elem->GetFloat(0x5AF2884Au, &restitution, defaults.restitution);
    elem->GetFloat(0xA1FDE21Du, &linearDamping, defaults.linearDamping);
    elem->GetFloat(0x8933D0E0u, &angularDamping, defaults.angularDamping);
    elem->GetFloat(0xCEDD379Au, &field_B8, defaults.field_B8);
    elem->GetFloat(0x43B894DBu, &field_BC, defaults.field_BC);
    for (int i = 0; i < 10; ++i) {
        // The blast push is only read for a positive blast scale.
        if (i == 3 && damage.blastScale <= 0.0f) {
            damage.blastPush = 0.0f;
            continue;
        }
        elem->GetFloat(kAttr_Damage[i], DamageField(damage, i), *DamageField(defaults.damage, i));
    }
    elem->GetFloat(0x07EC64FFu, &field_E8, defaults.field_E8);
    elem->GetFloat(0xBC97EF2Bu, &field_EC, defaults.field_EC);
    elem->GetFloat(0x55B0EB25u, &field_F0, defaults.field_F0);
    elem->GetHash(0x5B1E4A49u, &navType, defaults.navType);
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
    : ScriptedEntityDef(desc), bodyOffset(desc.bodyOffset), aimOffset(desc.aimOffset), field_E0(desc.field_B8),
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
    body.field_B8 = field_E0;
    body.navType = navType;
    body.hitFlags = hitFlags;
    collisionShape = TargetableDefCCreateBody(body);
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

} // namespace entity
} // namespace sly
