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

} // namespace entity
} // namespace sly
