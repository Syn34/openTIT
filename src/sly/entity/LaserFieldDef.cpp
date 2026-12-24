// openTIT - Laser field definitions: description parser, constructor and
// factory (0x000C0B80-0x000C1780; see LaserFieldEntity.h).
#include "sly/entity/LaserFieldEntity.h"
#include "ape/core/ApeString.h"

#include "ape/xml/ApeXml.h"
#include "sly/entity/PhysicsHooks.h"

namespace sly {
namespace entity {

namespace {
constexpr float kDegToRad = 0.017453292f;

bool IsZero(const ape::Vec3& v)
{
    return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f;
}

void ReadVec3(ape::xml::XmlElement* elem, uint32_t name, ape::Vec3& out, const ape::Vec3& fallback, bool degrees)
{
    const float def[3] = {fallback.x, fallback.y, fallback.z};
    float v[3];
    const bool found = elem->GetVec3(name, v, def) == 0;
    const float scale = (found && degrees) ? kDegToRad : 1.0f;
    out = ape::Vec3{v[0] * scale, v[1] * scale, v[2] * scale, 0.0f};
}
} // namespace

// @func 0x00744304 LaserFieldDefDesc::~LaserFieldDefDesc
// @func 0x00744314 LaserFieldDefDesc::~LaserFieldDefDesc (deleting)
LaserFieldDefDesc::~LaserFieldDefDesc() = default;

// @func 0x000C12A8 LaserFieldDefDesc::Parse
void LaserFieldDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                              const EntityDef* parent)
{
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);
    LaserFieldDefDesc defaults(kDefClass_Scripted | kDefClass_LaserField, loader);
    if (parent && (parent->classBits & kDefClass_LaserField)) {
        const auto* laser = static_cast<const LaserFieldDef*>(parent);
        defaults.halfExtents = laser->halfExtents;
        defaults.rotation = laser->rotation;
        defaults.field_9C = laser->field_E0;
        defaults.field_AC = laser->field_F4;
        defaults.field_B0 = laser->field_F8;
        defaults.field_B4 = laser->field_FC;
        defaults.field_B8 = laser->field_100;
        defaults.field_BC = laser->field_104;
        defaults.field_BD = laser->field_105;
        defaults.playersTrip = laser->playersTrip;
    }
    ReadVec3(elem, ape::NameHash("ColSize"), halfExtents, defaults.halfExtents, false);
    ReadVec3(elem, 0xD40C4BECu, rotation, defaults.rotation, true);
    ReadVec3(elem, 0xD40C4AFEu, field_9C, defaults.field_9C, true);
    elem->GetFloat(0x1E0DB5B2u, &field_AC, defaults.field_AC);
    elem->GetFloat(0x6A396AA4u, &field_B0, defaults.field_B0);
    elem->GetFloat(0x21641C05u, &field_B4, defaults.field_B4);
    elem->GetFloat(ape::NameHash("LifetimeMax"), &field_B8, defaults.field_B8);
    elem->GetBool(ape::NameHash("IsAnimated"), &field_BC, defaults.field_BC);
    elem->GetBool(ape::NameHash("AnimateOffscreen"), &field_BD, defaults.field_BD);
    elem->GetBool(0xF016EED0u, &playersTrip, defaults.playersTrip);
}

// @func 0x000C0B80 LaserFieldDef::LaserFieldDef
LaserFieldDef::LaserFieldDef(const LaserFieldDefDesc& desc)
    : ScriptedEntityDef(desc), halfExtents(desc.halfExtents), rotation(desc.rotation), field_E0(desc.field_9C),
      field_F4(desc.field_AC), field_F8(desc.field_B0), field_FC(desc.field_B4), field_100(desc.field_B8),
      field_104(desc.field_BC), field_105(desc.field_BD), playersTrip(desc.playersTrip)
{
    if (PhysicsWorldExists() && !IsZero(halfExtents))
        templateBody = LaserFieldCreateBody(halfExtents, rotation, field_E0);
}

// @func 0x000C1780 CreateLaserFieldDef
EntityDef* CreateLaserFieldDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                               const EntityDef* parent)
{
    LaserFieldDefDesc desc(kDefClass_Scripted | kDefClass_LaserField, loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);
    return new LaserFieldDef(desc);
}

} // namespace entity
} // namespace sly
