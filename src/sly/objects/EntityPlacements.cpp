// openTIT - Placement destructors (see EntityPlacements.h). Each class has its
// own copy of the scripted entity placement's destructor body on the console.
#include "sly/entity/ActorDefs.h"
#include "ape/core/ApeString.h"
#include "sly/objects/EntityPlacements.h"

#include "sly/tuning/TargetRangeTuning.h"
#include "sly/entity/ActorEntities.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/ActorDefs.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/PhysicalEntity.h"
#include "ape/xml/ApeXml.h"

#include <algorithm>

namespace sly {
namespace objects {

// @func 0x00739C5C ScriptedEntityPlacement::~ScriptedEntityPlacement
// @func 0x00747430 ScriptedEntityPlacement::~ScriptedEntityPlacement (deleting)
ScriptedEntityPlacement::~ScriptedEntityPlacement() = default;

// @func 0x0074D3EC CompoundEntityPlacement::~CompoundEntityPlacement
// @func 0x0074F008 CompoundEntityPlacement::~CompoundEntityPlacement (deleting)
CompoundEntityPlacement::~CompoundEntityPlacement() = default;

// @func 0x0074E0DC SystemCrackerShipPlacement::~SystemCrackerShipPlacement
// @func 0x0074F358 SystemCrackerShipPlacement::~SystemCrackerShipPlacement (deleting)
SystemCrackerShipPlacement::~SystemCrackerShipPlacement() = default;

// @func 0x007469B4 ActorPlacement::~ActorPlacement
// @func 0x007475DC ActorPlacement::~ActorPlacement (deleting)
ActorPlacement::~ActorPlacement() = default;

// @func 0x00746A70 PhysicalEntityPlacement::~PhysicalEntityPlacement
// @func 0x00748164 PhysicalEntityPlacement::~PhysicalEntityPlacement (deleting)
PhysicalEntityPlacement::~PhysicalEntityPlacement() = default;

// @func 0x0074D330 RigidPropPlacement::~RigidPropPlacement
// @func 0x0074EE9C RigidPropPlacement::~RigidPropPlacement (deleting)
RigidPropPlacement::~RigidPropPlacement() = default;

// @func 0x0074DF24 AlterEgoPlacement::~AlterEgoPlacement
// @func 0x0074F208 AlterEgoPlacement::~AlterEgoPlacement (deleting)
AlterEgoPlacement::~AlterEgoPlacement() = default;

// @func 0x0074E610 SystemCrackerDronePlacement::~SystemCrackerDronePlacement
// @func 0x0074F4EC SystemCrackerDronePlacement::~SystemCrackerDronePlacement (deleting)
SystemCrackerDronePlacement::~SystemCrackerDronePlacement() = default;

// @func 0x00739D18 ItemPlacement::~ItemPlacement
// @func 0x00758174 ItemPlacement::~ItemPlacement (deleting)
ItemPlacement::~ItemPlacement() = default;

// @func 0x00755ABC CollectItemPlacement::~CollectItemPlacement
// @func 0x00758AB4 CollectItemPlacement::~CollectItemPlacement (deleting)
CollectItemPlacement::~CollectItemPlacement() = default;

// @func 0x00761590 BentleyRemotePlacement::BentleyRemotePlacement
BentleyRemotePlacement::BentleyRemotePlacement(const char* placementName, EntityDef* ownerDef,
                                                       ape::world::ApeObj* source,
                                                       const ape::Matrix34& placementTransform,
                                                       const ape::Vec3& scale, bool bit31, bool bit30,
                                                       void* field74, const PhysicalSettings& physical,
                                                       entity::Entity* user, bool flag0, bool flag1, bool flag2)
    : ScriptedEntityPlacement(100.0f, placementName, ownerDef, source, placementTransform, scale, bit31, bit30,
                              field74),
      settings(physical), field_114(user), field_118{flag0, flag1, flag2}
{
    flags |= 0x1000;
}

// @func 0x00757A9C BentleyRemotePlacement::~BentleyRemotePlacement
// @func 0x00758F1C BentleyRemotePlacement::~BentleyRemotePlacement (deleting)
BentleyRemotePlacement::~BentleyRemotePlacement() = default;

// @func 0x0075005C ActorGroupPlacement::~ActorGroupPlacement
// @func 0x00751240 ActorGroupPlacement::~ActorGroupPlacement (deleting)
ActorGroupPlacement::~ActorGroupPlacement() = default;

// @func 0x00750118 DamageMoverActorPlacement::~DamageMoverActorPlacement
// @func 0x007519D0 DamageMoverActorPlacement::~DamageMoverActorPlacement (deleting)
DamageMoverActorPlacement::~DamageMoverActorPlacement() = default;

// @func 0x007501D4 GadgetActorPlacement::~GadgetActorPlacement
// @func 0x0075247C GadgetActorPlacement::~GadgetActorPlacement (deleting)
GadgetActorPlacement::~GadgetActorPlacement() = default;

// @func 0x00750290 RollerActorPlacement::~RollerActorPlacement
// @func 0x007525D8 RollerActorPlacement::~RollerActorPlacement (deleting)
RollerActorPlacement::~RollerActorPlacement() = default;

// @func 0x0075034C PullHookActorPlacement::~PullHookActorPlacement
// @func 0x00752BDC PullHookActorPlacement::~PullHookActorPlacement (deleting)
PullHookActorPlacement::~PullHookActorPlacement() = default;

// @func 0x00750988 SpringboardActorPlacement::~SpringboardActorPlacement
// @func 0x00753B34 SpringboardActorPlacement::~SpringboardActorPlacement (deleting)
SpringboardActorPlacement::~SpringboardActorPlacement() = default;

// @func 0x00750A44 DamageSwitchActorPlacement::~DamageSwitchActorPlacement
// @func 0x00754138 DamageSwitchActorPlacement::~DamageSwitchActorPlacement (deleting)
DamageSwitchActorPlacement::~DamageSwitchActorPlacement() = default;

// @func 0x00750B00 PressSwitchActorPlacement::~PressSwitchActorPlacement
// @func 0x007544B8 PressSwitchActorPlacement::~PressSwitchActorPlacement (deleting)
PressSwitchActorPlacement::~PressSwitchActorPlacement() = default;

// @func 0x00750BBC PressDeactivateActorPlacement::~PressDeactivateActorPlacement
// @func 0x007548E8 PressDeactivateActorPlacement::~PressDeactivateActorPlacement (deleting)
PressDeactivateActorPlacement::~PressDeactivateActorPlacement() = default;

// @func 0x00750C78 DamageVolumeActorPlacement::~DamageVolumeActorPlacement
// @func 0x00754AA0 DamageVolumeActorPlacement::~DamageVolumeActorPlacement (deleting)
DamageVolumeActorPlacement::~DamageVolumeActorPlacement() = default;

// @func 0x00750D34 TurretActorPlacement::~TurretActorPlacement
// @func 0x007550BC TurretActorPlacement::~TurretActorPlacement (deleting)
TurretActorPlacement::~TurretActorPlacement() = default;

// @func 0x00750DF0 RadiusActivateActorPlacement::~RadiusActivateActorPlacement
// @func 0x007552A0 RadiusActivateActorPlacement::~RadiusActivateActorPlacement (deleting)
RadiusActivateActorPlacement::~RadiusActivateActorPlacement() = default;

// @func 0x00755590 InputMoverActorPlacement::~InputMoverActorPlacement
// @func 0x00756080 InputMoverActorPlacement::~InputMoverActorPlacement (deleting)
InputMoverActorPlacement::~InputMoverActorPlacement() = default;

// @func 0x0075564C PlayerTurretPlacement::~PlayerTurretPlacement
// @func 0x00756684 PlayerTurretPlacement::~PlayerTurretPlacement (deleting)
PlayerTurretPlacement::~PlayerTurretPlacement() = default;

// @func 0x00755A00 SafePlacement::~SafePlacement
// @func 0x00756C00 SafePlacement::~SafePlacement (deleting)
SafePlacement::~SafePlacement() = default;

// @func 0x00755B78 TargetRangeActorPlacement::~TargetRangeActorPlacement
// @func 0x007574A8 TargetRangeActorPlacement::~TargetRangeActorPlacement (deleting)
TargetRangeActorPlacement::~TargetRangeActorPlacement() = default;

// @func 0x00755F3C TimedStealPropPlacement::~TimedStealPropPlacement
// @func 0x00757604 TimedStealPropPlacement::~TimedStealPropPlacement (deleting)
TimedStealPropPlacement::~TimedStealPropPlacement() = default;

// @func 0x00750408 PushBlockPlacement::~PushBlockPlacement
// @func 0x00753158 PushBlockPlacement::~PushBlockPlacement (deleting)
PushBlockPlacement::~PushBlockPlacement() = default;

// NOTE: the console reads the definition's pieces without a null check.
// @func 0x0074F680 BreakableChainPlacement::BreakableChainPlacement
BreakableChainPlacement::BreakableChainPlacement(const char* placementName, entity::BreakableChainDef* ownerDef,
                                                 ape::world::ApeObj* source, const ape::Matrix34& placementTransform,
                                                 const ape::Vec3& scale, bool bit31, bool bit30,
                                                 void* field74)
    : EntityPlacement(placementName, ownerDef, source, placementTransform, scale, bit31, bit30, field74)
{
    typeBits |= 0x400;
    if (!ownerDef)
        return;
    for (const entity::BreakableChainDef::Record& record : ownerDef->records)
        pieces.PushBack(BreakableChainPiece{{record.timeRampUp, record.field_04, record.timeRampDown}});
}

// @func 0x0074F9D8 BreakableChainPlacement::~BreakableChainPlacement
// @func 0x00750F94 BreakableChainPlacement::~BreakableChainPlacement (deleting)
BreakableChainPlacement::~BreakableChainPlacement() = default;

// @func 0x0074FA80 ChainPlacement::ChainPlacement
ChainPlacement::ChainPlacement(const char* placementName, EntityDef* ownerDef, ape::world::ApeObj* source,
                               const ape::Matrix34& placementTransform, const ape::Vec3& scale, bool bit31,
                               bool bit30, void* field74, uint32_t valueB4)
    : EntityPlacement(placementName, ownerDef, source, placementTransform, scale, bit31, bit30, field74),
      field_B4(valueB4)
{
    typeBits |= 0x800;
}

// @func 0x00750680 RopePlacement::RopePlacement
RopePlacement::RopePlacement(const char* placementName, EntityDef* ownerDef, ape::world::ApeObj* source,
                             const ape::Matrix34& placementTransform, const ape::Vec3& scale, bool bit31,
                             bool bit30, void* field74, ape::world::ApeObj* valueE0, const ape::Vec3& pointC0,
                             const ape::Vec3& pointD0, uint32_t valueE4, bool flagE8)
    : EntityPlacement(placementName, ownerDef, source, placementTransform, scale, bit31, bit30, field74),
      field_C0(pointC0), field_D0(pointD0), field_E0(valueE0), field_E4(valueE4), field_E8(flagE8)
{
    typeBits |= 0x1000;
}

// @func 0x00760088 GuideMarkerPlacement::GuideMarkerPlacement
GuideMarkerPlacement::GuideMarkerPlacement(const char* placementName, EntityDef* ownerDef,
                                 const ape::Matrix34& placementTransform, bool bit31, void* labelObject,
                                 bool flagB8)
    : EntityPlacement(placementName, ownerDef, nullptr, placementTransform, ape::Vec3{}, bit31, false, 0),
      label(labelObject), field_B8(flagB8)
{
    field_0C |= 0x80;
}

// @func 0x0074FD10 ChainPlacement::~ChainPlacement
// @func 0x00751130 ChainPlacement::~ChainPlacement (deleting)
ChainPlacement::~ChainPlacement() = default;

// @func 0x0073B790 RopePlacement::~RopePlacement
// @func 0x00753A24 RopePlacement::~RopePlacement (deleting)
RopePlacement::~RopePlacement() = default;

// @func 0x007592B8 GuideMarkerPlacement::~GuideMarkerPlacement
// @func 0x007593B0 GuideMarkerPlacement::~GuideMarkerPlacement (deleting)
GuideMarkerPlacement::~GuideMarkerPlacement() = default;

} // namespace objects
} // namespace sly

namespace sly {
namespace objects {

namespace {

// Attributes and child elements of the scripted placements.
constexpr uint32_t kAttr_HealthMax  = ape::NameHash("HealthMax");
constexpr uint32_t kAttr_Field_E0  = ape::NameHash("ScriptLifetime");
constexpr uint32_t kAttr_Field_E4  = 0x7973EFA5u;
constexpr uint32_t kAttr_Field_E8  = 0x2243757Fu;
constexpr uint32_t kElem_BindingsA = ape::NameHash("ScriptLifetimeVars");
constexpr uint32_t kElem_BindingsB = 0xB921AB51u;
constexpr uint32_t kAttr_PhysicalVecA = ape::NameHash("Velocity");
constexpr uint32_t kAttr_AngVelocity = ape::NameHash("AngVelocity");   // in degrees
constexpr float kDegToRad = 0.017453292f;

// Every binding the element's children describe, up to the list's capacity
// (the console helper 0x0049EF40 on an ApeArray of 0x4C-byte records).
void ParseBindings(ape::xml::XmlElement* elem, ape::ApeTArray<ScriptPropertyOverride>& list)
{
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        ScriptPropertyOverride binding;
        if (!ParseScriptBinding(child, &binding))
            continue;
        if (list.Count() >= list.Capacity())
            return;
        list.PushBack(binding);
    }
}

// Rotation attributes are given in degrees.
void ToRadians(ape::Vec3& angles)
{
    angles.x *= kDegToRad;
    angles.y *= kDegToRad;
    angles.z *= kDegToRad;
}

// Orientation from Euler angles in degrees (half angles through
// FastCos/FastSin; inlined by the console parsers).
ape::Vec4 QuatFromEulerDegrees(const ape::Vec3& euler)
{
    const float hx = euler.x * kDegToRad * 0.5f;
    const float hy = euler.y * kDegToRad * 0.5f;
    const float hz = euler.z * kDegToRad * 0.5f;
    const float cx = ape::FastCos(hx), cy = ape::FastCos(hy), cz = ape::FastCos(hz);
    const float sx = ape::FastSin(hx), sy = ape::FastSin(hy), sz = ape::FastSin(hz);
    ape::Vec4 q;
    q.x = sy * sz * cx + cy * cz * sx;
    q.y = cz * sy * cx + cy * sz * sx;
    q.z = cy * sz * cx - cz * sy * sx;
    q.w = cy * cz * cx - sy * sz * sx;
    return q;
}

// The two vectors every physical placement reads.
void ParsePhysicalSettings(ape::xml::XmlElement* elem, PhysicalSettings& settings)
{
    elem->GetVec3(kAttr_PhysicalVecA, &settings.velocity.x, &settings.velocity.x);
    elem->GetVec3(kAttr_AngVelocity, &settings.rotation.x, &settings.rotation.x);
}

} // namespace

// @func 0x000CC188 ScriptedEntityPlacement::ScriptedEntityPlacement
// @func 0x000CC4D4 ScriptedEntityPlacement::ScriptedEntityPlacement (thunk)
ScriptedEntityPlacement::ScriptedEntityPlacement(float defaultField_DC, const char* placementName,
                                                 EntityDef* ownerDef, ape::world::ApeObj* source,
                                                 const ape::Matrix34& placementTransform, const ape::Vec3& scale,
                                                 bool bit31, bool bit30, void* field74)
    : EntityPlacement(placementName, ownerDef, source, placementTransform, scale, bit31, bit30, field74)
{
    // NOTE: the definition is taken to be a scripted one, as on the console.
    const auto* scriptDef = static_cast<const entity::ScriptedEntityDef*>(ownerDef);
    healthMax = scriptDef ? scriptDef->field_8C : defaultField_DC;
    scriptLifetime = scriptDef ? scriptDef->lifetimeScriptName : 0;
    field_E4 = scriptDef ? scriptDef->field_98 : 0;
    field_E8 = scriptDef ? (scriptDef->damageFlags & 0x8000u) != 0 : true;
    flags |= kPlace_Scripted;
}

// @func 0x000CBE10 ScriptedEntityPlacement::Parse
void ScriptedEntityPlacement::Parse(ape::xml::XmlElement* elem)
{
    elem->GetFloat(kAttr_HealthMax, &healthMax, healthMax);
    elem->GetHash(kAttr_Field_E0, &scriptLifetime, scriptLifetime);
    elem->GetHash(kAttr_Field_E4, &field_E4, field_E4);
    elem->GetBool(kAttr_Field_E8, &field_E8, field_E8);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (child->GetNameHash() == kElem_BindingsA)
            ParseBindings(child, overridesA);
        else if (child->GetNameHash() == kElem_BindingsB)
            ParseBindings(child, overridesB);
    }
}

// @func 0x000CBF88 PhysicalEntityPlacement::Parse
void PhysicalEntityPlacement::Parse(ape::xml::XmlElement* elem)
{
    ScriptedEntityPlacement::Parse(elem);
    elem->GetVec3(kAttr_PhysicalVecA, &settings.velocity.x, &settings.velocity.x);
    elem->GetVec3(kAttr_AngVelocity, &settings.rotation.x, &settings.rotation.x);
    ToRadians(settings.rotation);
}

// @func 0x000CC728 ParseScriptedEntityPlacement
EntityPlacement* ParseScriptedEntityPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                              const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new ScriptedEntityPlacement(name, def);
    placement->Parse(elem);
    return placement;
}

// @func 0x000CC510 ParseActorPlacement
EntityPlacement* ParseActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                     EntityDef* def)
{
    (void)root;
    auto* placement = new ActorPlacement(name, def);
    placement->flags |= EntityPlacement::kPlace_Actor;
    placement->Parse(elem);
    return placement;
}

// Inline in the placement loader (0x000CC920).
EntityPlacement* ParsePhysicalEntityPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                              const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new PhysicalEntityPlacement(name, def);
    placement->flags |= EntityPlacement::kPlace_Physical;
    placement->Parse(elem);
    return placement;
}

// @func 0x00167F58 ParseRigidPropPlacement
EntityPlacement* ParseRigidPropPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                         EntityDef* def)
{
    (void)root;
    auto* placement = new RigidPropPlacement(name, def);
    placement->flags |= 0x80;
    placement->Parse(elem);
    ParsePhysicalSettings(elem, placement->settings);
    ToRadians(placement->settings.rotation);
    return placement;
}

// @func 0x0016CBE0 ParseCompoundEntityPlacement
EntityPlacement* ParseCompoundEntityPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                              const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new CompoundEntityPlacement(name, def);
    placement->flags |= 0x400;
    placement->Parse(elem);
    return placement;
}

// @func 0x00177D78 ParseAlterEgoPlacement
// The definition's flag word (+0x100) bit 31 gives the placement's bit 30.
EntityPlacement* ParseAlterEgoPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                        EntityDef* def)
{
    (void)root;
    auto* placement = new AlterEgoPlacement(name, def);
    if (def) {
        const bool bit = (static_cast<const entity::AlterEgoDef*>(def)->deathFlags & 0x80000000u) != 0;
        placement->bits84 = (placement->bits84 & ~0x40000000u) | (bit ? 0x40000000u : 0u);
    }
    placement->flags |= 0x800;
    placement->Parse(elem);
    ParsePhysicalSettings(elem, placement->settings);
    elem->GetFloat(ape::NameHash("Mass"), &placement->mass, placement->mass);
    elem->GetFloat(ape::NameHash("GravityScalar"), &placement->gravityScalar, placement->gravityScalar);
    ToRadians(placement->settings.rotation);
    return placement;
}

// @func 0x0017EF48 SystemCrackerShipPlacement::Parse
void SystemCrackerShipPlacement::Parse(ape::xml::XmlElement* elem)
{
    ScriptedEntityPlacement::Parse(elem);
    ParsePhysicalSettings(elem, settings);
    elem->GetFloat(ape::NameHash("GravityScalar"), &settings.gravityScalar, settings.gravityScalar);
    elem->GetFloat(ape::NameHash("Speed"), &speed, speed);
    elem->GetFloat(0x001FE6E0u, &field_118, field_118);
    elem->GetFloat(ape::NameHash("StopDamp"), &stopDamp, stopDamp);
    elem->GetFloat(ape::NameHash("RotStrength"), &rotStrength, rotStrength);
    elem->GetFloat(ape::NameHash("RotDamp"), &rotDamp, rotDamp);
    elem->GetHash(ape::NameHash("Reticle"), &reticle, reticle);
    elem->GetFloat(ape::NameHash("ReticleDistance"), &reticleDistance, reticleDistance);
    elem->GetBool(0x07248538u, &field_130, field_130);
    elem->GetHash(ape::NameHash("GunObj"), &gunObj, gunObj);
    elem->GetHash(0xD49CCAAEu, &field_138, field_138);
    elem->GetBool(0xB8A0F299u, &field_13C, field_13C);
    ToRadians(settings.rotation);
}

// @func 0x0017F1A0 ParseSystemCrackerShipPlacement
EntityPlacement* ParseSystemCrackerShipPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new SystemCrackerShipPlacement(name, def);
    placement->flags |= 0x100;
    placement->Parse(elem);
    return placement;
}

// @func 0x00190C28 SystemCrackerDronePlacement::Parse
// NOTE: the console reads attribute 0x7ECB8527 with radius as the default.
void SystemCrackerDronePlacement::Parse(ape::xml::XmlElement* elem)
{
    ScriptedEntityPlacement::Parse(elem);
    ParsePhysicalSettings(elem, settings);
    elem->GetFloat(ape::NameHash("GravityScalar"), &settings.gravityScalar, settings.gravityScalar);
    elem->GetFloat(ape::NameHash("Speed"), &speed, speed);
    elem->GetFloat(ape::NameHash("turnSpeed"), &turnSpeed, turnSpeed);
    elem->GetFloat(ape::NameHash("ShootRadius"), &shootRadius, shootRadius);
    elem->GetBool(0x7883C439u, &field_120, field_120);
    elem->GetHash(ape::NameHash("gunObject"), &gunObject, gunObject);
    elem->GetHash(0x00241C53u, &field_128, field_128);
    elem->GetFloat(0x5161B474u, &field_12C, field_12C);
    elem->GetFloat(ape::NameHash("Radius"), &radius, radius);
    elem->GetFloat(ape::NameHash("height"), &field_134, radius);
    elem->GetFloat(0xDBAF7E49u, &field_138, field_138);
    elem->GetFloat(0x00DE534Eu, &field_13C, field_13C);
    elem->GetBool(0x641217B3u, &field_140, field_140);
    ToRadians(settings.rotation);
}

// @func 0x00190EA0 ParseSystemCrackerDronePlacement
EntityPlacement* ParseSystemCrackerDronePlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new SystemCrackerDronePlacement(name, def);
    placement->flags |= 0x200;
    placement->Parse(elem);
    return placement;
}

// @func 0x001AA360 ParseActorGroupPlacement
EntityPlacement* ParseActorGroupPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                          const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new ActorGroupPlacement(name, def);
    placement->flags |= EntityPlacement::kPlace_Actor;
    if (def) {
        const auto* groupDef = static_cast<const entity::ActorGroupDef*>(def);
        for (int i = 0; i < 4; ++i)
            placement->field_F0[i] = groupDef->field_130[i];
        placement->field_100 = groupDef->field_140;
    }
    placement->field_0C |= 1;
    placement->Parse(elem);
    elem->GetFloat(ape::NameHash("FinishedTime"), &placement->field_F0[0], placement->field_F0[0]);
    elem->GetFloat(0x6A96C7DBu, &placement->field_F0[1], placement->field_F0[1]);
    elem->GetFloat(0xEAEDFCE1u, &placement->field_F0[2], placement->field_F0[2]);
    elem->GetFloat(0x0A924DA2u, &placement->field_F0[3], placement->field_F0[3]);
    elem->GetBool(0x317F6BB4u, &placement->field_100, placement->field_100);
    return placement;
}

// @func 0x001AB7A0 ParseDamageMoverActorPlacement
EntityPlacement* ParseDamageMoverActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                               const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new DamageMoverActorPlacement(name, def);
    placement->flags |= EntityPlacement::kPlace_Actor;
    uint32_t defFlags = 0x80000000u;
    if (def) {
        const auto* counterDef = static_cast<const entity::DamageMoverActorDef*>(def);
        for (int i = 0; i < 5; ++i)
            placement->field_F0[i] = counterDef->field_130[i];
        defFlags = counterDef->flags_148;
    }
    placement->flags_104 = (placement->flags_104 & 0x3FFFFFFFu) | (defFlags & 0xC0000000u);
    placement->field_0C |= 1;
    placement->Parse(elem);
    elem->GetFloat(ape::NameHash("maxPts"), &placement->field_F0[0], placement->field_F0[0]);
    elem->GetFloat(0x1E6104E5u, &placement->field_F0[1], placement->field_F0[1]);
    elem->GetFloat(ape::NameHash("InterpSpeed"), &placement->field_F0[2], placement->field_F0[2]);
    elem->GetFloat(ape::NameHash("DecaySpeed"), &placement->field_F0[3], placement->field_F0[3]);
    elem->GetFloat(ape::NameHash("FinishedTime"), &placement->field_F0[4], placement->field_F0[4]);
    bool bit31 = (placement->flags_104 & 0x80000000u) != 0;
    bool bit30 = (placement->flags_104 & 0x40000000u) != 0;
    elem->GetBool(0x609A61B6u, &bit31, bit31);
    elem->GetBool(0x994327ADu, &bit30, bit30);
    placement->flags_104 = (placement->flags_104 & 0x3FFFFFFFu) | (bit31 ? 0x80000000u : 0u) |
                           (bit30 ? 0x40000000u : 0u);
    return placement;
}

// @func 0x001A7C70 ParseChainPlacement
EntityPlacement* ParseChainPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                     EntityDef* def)
{
    (void)root;
    auto* placement = new ChainPlacement(name, def, nullptr, ape::world::kWorldIdentity,
                                         ape::world::kWorldUnitScale, true, false, 0, 0xFFFFFFFFu);
    int32_t value = int32_t(placement->field_B4);
    elem->GetInt(ape::NameHash("numLinks"), &value, value);
    placement->field_B4 = uint32_t(value);
    return placement;
}

// @func 0x001BB830 ParseRopePlacement
EntityPlacement* ParseRopePlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                    EntityDef* def)
{
    (void)root;
    auto* placement = new RopePlacement(name, def, nullptr, ape::world::kWorldIdentity, ape::world::kWorldUnitScale,
                                        true, false, 0, nullptr, ape::world::kWorldZero, ape::world::kWorldZero,
                                        0xFFFFFFFFu, false);
    int32_t value = int32_t(placement->field_E4);
    elem->GetInt(ape::NameHash("NumSegments"), &value, value);
    placement->field_E4 = uint32_t(value);
    return placement;
}

// @func 0x001AE130 ParseGadgetActorPlacement
EntityPlacement* ParseGadgetActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                          const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new GadgetActorPlacement(name, def);
    placement->typeBits |= 0x80000;
    placement->flags |= EntityPlacement::kPlace_Actor;
    placement->Parse(elem);
    return placement;
}

void GadgetActorPlacement::Parse(ape::xml::XmlElement* elem)
{
    static const uint32_t kSlotAttrs[7] = {ape::NameHash("TimeStartup"), 0xEABE8E36u, ape::NameHash("TimeRampup"), 0xF9217A56u,
                                           0x7BA17740u, 0xA9262FCFu, ape::NameHash("TimeRampdown")};
    ScriptedEntityPlacement::Parse(elem);
    elem->GetFloat(ape::NameHash("TimeOffset"), &timeOffset, timeOffset);
    for (int i = 0; i < 7; ++i)
        elem->GetFloat(kSlotAttrs[i], &slotTimes[i], slotTimes[i]);
}

// @func 0x001B0398 ParseRollerActorPlacement
EntityPlacement* ParseRollerActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new RollerActorPlacement(name, def);
    placement->flags |= EntityPlacement::kPlace_Actor;
    const auto* signalDef = def ? static_cast<const entity::RollerActorDef*>(def) : nullptr;
    placement->field_F0[0] = signalDef ? signalDef->field_15C : 18.849556f;
    placement->field_F0[1] = signalDef ? signalDef->field_160 : 0.08726646f;
    placement->field_F0[2] = signalDef ? signalDef->field_168 : 0.0f;
    const uint32_t defFlags = signalDef ? signalDef->flags_174 : 0x00800000u;
    placement->flags_FC = (placement->flags_FC & 0x3FFFFFFFu) | ((defFlags & 0x00800000u) << 8) |
                          ((defFlags & 0x00400000u) << 8);
    placement->typeBits |= 0x40000;
    placement->Parse(elem);
    // The two angles are given in degrees.
    if (elem->GetFloat(0x26903F9Cu, &placement->field_F0[0], placement->field_F0[0]) == ape::xml::kQuery_Ok)
        placement->field_F0[0] *= kDegToRad;
    if (elem->GetFloat(0xC3017FF2u, &placement->field_F0[1], placement->field_F0[1]) == ape::xml::kQuery_Ok)
        placement->field_F0[1] *= kDegToRad;
    bool bit31 = (placement->flags_FC & 0x80000000u) != 0;
    bool bit30 = (placement->flags_FC & 0x40000000u) != 0;
    elem->GetBool(0x4D97C801u, &bit31, bit31);
    elem->GetBool(0x3AF62E9Eu, &bit30, bit30);
    placement->flags_FC = (placement->flags_FC & 0x3FFFFFFFu) | (bit31 ? 0x80000000u : 0u) | (bit30 ? 0x40000000u : 0u);
    elem->GetFloat(0xAA8C2237u, &placement->field_F0[2], placement->field_F0[2]);
    return placement;
}

// @func 0x001B2718 ParsePullHookActorPlacement
// The first four values are not negative, and the first is at most the second.
EntityPlacement* ParsePullHookActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def)
{
    static const uint32_t kAttrs[5] = {ape::NameHash("startDistance"), ape::NameHash("maxDistance"), ape::NameHash("pullSpeed"), ape::NameHash("RetractSpeed"), 0x285C1380u};
    static const float kDefaults[5] = {1.0f, 2.0f, 1.0f, 1.0f, 0.0f};
    (void)root;
    auto* placement = new PullHookActorPlacement(name, def);
    placement->flags |= EntityPlacement::kPlace_Actor;
    for (int i = 0; i < 5; ++i)
        placement->field_F0[i] = def ? static_cast<const entity::PullHookActorDef*>(def)->field_13C[i] : kDefaults[i];
    placement->typeBits |= 0x10000;
    placement->Parse(elem);
    for (int i = 0; i < 5; ++i)
        elem->GetFloat(kAttrs[i], &placement->field_F0[i], placement->field_F0[i]);
    for (int i = 0; i < 4; ++i)
        placement->field_F0[i] = std::max(placement->field_F0[i], 0.0f);
    if (placement->field_F0[1] < placement->field_F0[0])
        placement->field_F0[0] = placement->field_F0[1];
    return placement;
}

// @func 0x001BDDC0 ParseSpringboardActorPlacement
EntityPlacement* ParseSpringboardActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                 const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new SpringboardActorPlacement(name, def);
    const auto* objectDef = def ? static_cast<const entity::SpringboardActorDef*>(def) : nullptr;
    const ape::Vec3& vec = objectDef ? objectDef->field_140 : ape::world::kWorldZero;
    placement->launchRot[0] = vec.x;
    placement->launchRot[1] = vec.y;
    placement->launchRot[2] = vec.z;
    placement->launchVel = objectDef ? objectDef->launchVel : 0.0f;
    placement->typeBits |= 0x200;
    placement->Parse(elem);
    elem->GetVec3(ape::NameHash("LaunchRot"), placement->launchRot, placement->launchRot);
    elem->GetFloat(ape::NameHash("LaunchVel"), &placement->launchVel, placement->launchVel);
    elem->GetFloat(ape::NameHash("BallisticHeight"), &placement->ballisticHeight, placement->ballisticHeight);
    elem->GetBool(ape::NameHash("IsBallistic"), &placement->field_108[0], placement->field_108[0]);
    elem->GetBool(ape::NameHash("OrientToVelocity"), &placement->field_108[1], placement->field_108[1]);
    elem->GetBool(ape::NameHash("NoInterrupt"), &placement->field_108[2], placement->field_108[2]);
    return placement;
}

// @func 0x001BF2A0 DamageSwitchActorPlacement::Parse
// The switch state is named ("off" / "on"; anything else is "off").
void DamageSwitchActorPlacement::Parse(ape::xml::XmlElement* elem)
{
    static const uint32_t kStates[2] = {ape::NameHash("off"), ape::NameHash("on")};
    GadgetActorPlacement::Parse(elem);
    uint32_t state = 0;
    elem->GetHash(ape::NameHash("StartState"), &state, 0);
    switchState = 0;
    for (uint32_t i = 0; i < 2; ++i) {
        if (kStates[i] == state) {
            switchState = i;
            break;
        }
    }
    elem->GetFloat(0xA6710C18u, &field_114, field_114);
    elem->GetBool(0xD28465E5u, &field_118[0], field_118[0]);
    elem->GetBool(0xF0169515u, &field_118[1], field_118[1]);
}

// @func 0x001BF4E0 ParseDamageSwitchActorPlacement
EntityPlacement* ParseDamageSwitchActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new DamageSwitchActorPlacement(name, def);
    placement->typeBits |= 0x80000;
    placement->flags |= EntityPlacement::kPlace_Actor;
    const auto* switchDef = def ? static_cast<const entity::DamageSwitchActorDef*>(def) : nullptr;
    placement->switchState = switchDef ? switchDef->field_190 : 0;
    placement->field_114 = switchDef ? switchDef->field_194 : -1.0f;
    placement->field_118[0] = switchDef && switchDef->field_198;
    placement->field_118[1] = switchDef && switchDef->field_199;
    placement->typeBits |= 0x100000;
    placement->Parse(elem);
    return placement;
}

// @func 0x001C0C64 PressSwitchActorPlacement::Parse
void PressSwitchActorPlacement::Parse(ape::xml::XmlElement* elem)
{
    GadgetActorPlacement::Parse(elem);
    elem->GetFloat(0x08C08CA8u, &field_110, field_110);
    bool bit31 = (flags_114 & 0x80000000u) != 0;
    elem->GetBool(0xD28465E5u, &bit31, bit31);
    flags_114 = (flags_114 & 0x7FFFFFFFu) | (bit31 ? 0x80000000u : 0u);
    bool bit30 = (flags_114 & 0x40000000u) != 0;
    elem->GetBool(0xD02B978Au, &bit30, bit30);
    flags_114 = (flags_114 & 0xBFFFFFFFu) | (bit30 ? 0x40000000u : 0u);
}

// @func 0x001C0E70 ParsePressSwitchActorPlacement
EntityPlacement* ParsePressSwitchActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new PressSwitchActorPlacement(name, def);
    placement->typeBits |= 0x80000;
    placement->flags |= EntityPlacement::kPlace_Actor;
    const auto* soundDef = def ? static_cast<const entity::PressSwitchActorDef*>(def) : nullptr;
    placement->field_110 = soundDef ? soundDef->field_198 : 0.0f;
    const uint32_t defFlags = soundDef ? soundDef->flags_19C : 0x40000000u;
    placement->flags_114 = (placement->flags_114 & 0x3FFFFFFFu) | (defFlags & 0xC0000000u);
    placement->typeBits |= 0x200000;
    placement->Parse(elem);
    return placement;
}

// @func 0x001C3040 ParsePressDeactivateActorPlacement
EntityPlacement* ParsePressDeactivateActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new PressDeactivateActorPlacement(name, def);
    placement->typeBits |= 0x80000;
    placement->flags |= EntityPlacement::kPlace_Actor;
    placement->activationTime = def ? static_cast<const entity::PressDeactivateActorDef*>(def)->activationTime : 0.0f;
    placement->typeBits |= 0x1000000;
    placement->Parse(elem);
    elem->GetFloat(ape::NameHash("ActivationTime"), &placement->activationTime, placement->activationTime);
    return placement;
}

// @func 0x001C6838 DamageVolumeActorPlacement::Parse
// At most six records are read; the orientation is built from Euler angles
// in degrees (half angles through FastCos/FastSin).
void DamageVolumeActorPlacement::Parse(ape::xml::XmlElement* elem)
{
    constexpr uint32_t kElem_Record = ape::NameHash("Trigger");
    GadgetActorPlacement::Parse(elem);
    elem->GetHash(ape::NameHash("ActivationSpln"), &activationSpln, activationSpln);
    elem->GetHash(ape::NameHash("ActivationTrigger"), &activationTrigger, activationTrigger);
    elem->GetFloat(ape::NameHash("DetectRadius"), &detectRadius, detectRadius);
    elem->GetFloat(ape::NameHash("ActivationRadius"), &activationRadius, activationRadius);
    bool bit30 = (flags_300 & 0x40000000u) != 0;
    elem->GetBool(0xA8DB95B1u, &bit30, bit30);
    flags_300 = (flags_300 & 0xBFFFFFFFu) | (bit30 ? 0x40000000u : 0u);

    uint32_t count = 0;
    for (ape::xml::XmlElement* child = elem->FirstChildElement(kElem_Record); child;
         child = child->NextSiblingElement(kElem_Record), ++count) {
        if (count >= 6)
            continue;
        DamageVolumeActorRecord& record = records.records[count];
        child->GetHash(ape::NameHash("PartName"), &record.name, record.name);
        child->GetVec3(ape::NameHash("halfSize"), &record.halfSize.x, &record.halfSize.x);
        child->GetVec3(ape::NameHash("OffsetPos"), &record.offsetPos.x, &record.offsetPos.x);
        ape::Vec3 euler{};
        if (child->GetVec3(ape::NameHash("OffsetRot"), &euler.x, &ape::world::kWorldZero.x) == ape::xml::kQuery_Ok)
            record.rotation = QuatFromEulerDegrees(euler);
        child->GetHash(ape::NameHash("ReactType"), &record.reactType, record.reactType);
        child->GetBool(ape::NameHash("isAabb"), &record.isAabb, record.isAabb);
        child->GetBool(ape::NameHash("IsKeyframed"), &record.isKeyframed, record.isKeyframed);
    }
    flags_300 = (flags_300 & 0x7FFFFFFFu) | (count != 0 ? 0x80000000u : 0u);
}

// @func 0x001C6D30 ParseDamageVolumeActorPlacement
EntityPlacement* ParseDamageVolumeActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new DamageVolumeActorPlacement(name, def);
    placement->typeBits |= 0x80000;
    placement->flags |= EntityPlacement::kPlace_Actor;
    if (def) {
        const auto* trackDef = static_cast<const entity::DamageVolumeActorDef*>(def);
        placement->activationSpln = trackDef->activationSpln;
        placement->activationTrigger = trackDef->activationTrigger;
        placement->detectRadius = trackDef->detectRadius;
        placement->activationRadius = trackDef->activationRadius;
        placement->flags_300 = (placement->flags_300 & 0x3FFFFFFFu) | ((trackDef->options & 0x00400000u) << 8);
    } else {
        placement->flags_300 &= 0x3FFFFFFFu;
    }
    placement->typeBits |= 0x400000;
    placement->Parse(elem);
    return placement;
}

// @func 0x001CB740 TurretActorPlacement::Parse
void TurretActorPlacement::Parse(ape::xml::XmlElement* elem)
{
    GadgetActorPlacement::Parse(elem);
    elem->GetHash(ape::NameHash("ActivationTrigger"), &activationTrigger, activationTrigger);
    elem->GetFloat(0x09198A77u, &field_114[0], field_114[0]);
    elem->GetFloat(ape::NameHash("AttackDelay"), &field_114[1], field_114[1]);
    static const uint32_t kClamped[3] = {0x0B109E97u, 0x0B10795Bu, 0x0B13D227u};
    for (int i = 0; i < 3; ++i) {
        float& value = field_114[2 + i];
        if (elem->GetFloat(kClamped[i], &value, value) == ape::xml::kQuery_Ok)
            value = std::max(value, 0.0f);
    }
    elem->GetFloat(ape::NameHash("DetectRadius"), &field_114[5], field_114[5]);
    elem->GetFloat(ape::NameHash("AttackRadius"), &field_114[6], field_114[6]);
    elem->GetInt(0x9F5A4080u, &field_130, field_130);
    elem->GetBool(0x3EFBF433u, &field_134[0], field_134[0]);
    elem->GetBool(0x4128CDCDu, &field_134[1], field_134[1]);
}

// @func 0x001CBA90 ParseTurretActorPlacement
EntityPlacement* ParseTurretActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new TurretActorPlacement(name, def);
    placement->typeBits |= 0x80000;
    placement->flags |= EntityPlacement::kPlace_Actor;
    if (def) {
        const auto* turretDef = static_cast<const entity::TurretActorDef*>(def);
        placement->activationTrigger = turretDef->activationTrigger;
        for (int i = 0; i < 7; ++i)
            placement->field_114[i] = turretDef->field_1B8[i];
        placement->field_130 = turretDef->field_1E0;
        placement->field_134[0] = turretDef->field_1E4;
        placement->field_134[1] = turretDef->field_1E5;
    }
    placement->typeBits |= 0x2000000;
    placement->Parse(elem);
    return placement;
}

// @func 0x001D7D98 ParseInputMoverActorPlacement
EntityPlacement* ParseInputMoverActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new InputMoverActorPlacement(name, def);
    placement->field_EC = 0;
    placement->flags |= EntityPlacement::kPlace_Actor;
    const auto* moverDef = static_cast<const entity::InputMoverActorDef*>(def);
    if (moverDef) {
        placement->camOffset = {moverDef->field_170.x, moverDef->field_170.y, moverDef->field_170.z,
                               placement->camOffset.pad};
        placement->field_100 = {moverDef->field_180.x, moverDef->field_180.y, moverDef->field_180.z,
                                placement->field_100.pad};
        placement->field_110[0] = moverDef->field_190;
        placement->field_110[1] = moverDef->field_194;
        placement->field_110[2] = moverDef->field_198;
        placement->field_110[3] = moverDef->field_19C;
        placement->block = moverDef->control;
        placement->flags_164 = (placement->flags_164 & 0x3FFFFFFFu) | (((moverDef->moverFlags >> 27) & 3u) << 30);
    } else {
        placement->field_110[0] = 50.0f;
        placement->field_110[1] = 0.5f;
        placement->field_110[2] = 0.5f;
        placement->field_110[3] = 0.5f;
        placement->block = entity::InputMoverControl();
        placement->flags_164 &= 0x3FFFFFFFu;
    }
    placement->typeBits |= 0x1;
    placement->Parse(elem);
    return placement;
}

// @func 0x001D7470 InputMoverActorPlacement::Parse
void InputMoverActorPlacement::Parse(ape::xml::XmlElement* elem)
{
    ActorPlacement::Parse(elem);
    auto setBit = [](uint32_t& word, uint32_t bit, bool on) { word = on ? (word | bit) : (word & ~bit); };
    elem->GetVec3(ape::NameHash("CamOffset"), &camOffset.x, &camOffset.x);
    static constexpr uint32_t kValueAttrs[4] = {ape::NameHash("CamFOV"), ape::NameHash("CamEaseInTime"), 0x440242A6u, 0x7D51873Bu};
    for (int i = 0; i < 4; ++i)
        elem->GetFloat(kValueAttrs[i], &field_110[i], field_110[i]);
    uint32_t kind = 0;
    if (elem->GetHash(ape::NameHash("CameraType"), &kind, 0) == ape::xml::kQuery_Ok) {
        const uint32_t value = kind == ape::NameHash("Fixed") ? 1u : kind == ape::NameHash("Animated") ? 2u : 0u;  // 0x8CD18EE1 is 0 too
        flags_164 = (flags_164 & 0x3FFFFFFFu) | (value << 30);
    }
    if (elem->GetVec3(ape::NameHash("CamRot"), &field_100.x, &field_100.x) == ape::xml::kQuery_Ok) {
        field_100.x *= kDegToRad;
        field_100.y *= kDegToRad;
        field_100.z *= kDegToRad;
    }
    elem->GetFloat(0x11AA6429u, &block.field_00, block.field_00);
    elem->GetFloat(0x26A56A39u, &block.field_04, block.field_04);
    elem->GetFloat(0xCB13F34Du, &block.field_08, block.field_08);
    block.field_08 = std::max(block.field_08, 0.0f);

    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        switch (child->GetNameHash()) {
        case ape::NameHash("ButtonSpam"): {   // buttons
            uint32_t button = 0;
            if (child->GetHash(ape::NameHash("ButtonType"), &button, 0) == ape::xml::kQuery_Ok)
                block.press.buttons = entity::InputButtonMask(button);
            block.mode = entity::InputMoverControl::kMode_Buttons;
            child->GetFloat(0xE1555935u, &block.press.field_14, block.press.field_14);
            child->GetFloat(ape::NameHash("PtsDecay"), &block.press.ptsDecay, block.press.ptsDecay);
            child->GetFloat(0xE18D39E5u, &block.press.field_1C, block.press.field_1C);
            child->GetFloat(0x0C28FD40u, &block.press.field_20, block.press.field_20);
            bool flag = false;
            child->GetBool(0x0E0CA78Cu, &flag, (block.press.flags24 & 0x80000000u) != 0);
            setBit(block.press.flags24, 0x80000000u, flag);
            block.press.ptsDecay = std::max(block.press.ptsDecay, 0.0f);
            break;
        }
        case ape::NameHash("StickRot"): {   // the third mode
            block.mode = entity::InputMoverControl::kMode_Mode3;
            float range = 0.0f;
            child->GetFloat(ape::NameHash("StickThreshold"), &range, 0.0f);
            block.mode3.rangeSq = range * range;
            child->GetFloat(0x02D738DFu, &block.mode3.field_14, block.mode3.field_14);
            uint32_t value = 0;
            if (child->GetHash(ape::NameHash("Stick"), &value, 0) == ape::xml::kQuery_Ok) {
                if (value == ape::NameHash("Right"))
                    block.mode3.flags18 |= 0x80000000u;
                else if (value == ape::NameHash("Left"))
                    block.mode3.flags18 &= ~0x80000000u;
            }
            if (child->GetHash(ape::NameHash("RotDir"), &value, 0) == ape::xml::kQuery_Ok) {
                if (value == 0x00000874u)
                    block.mode3.flags18 |= 0x40000000u;
                else if (value == 0x000103F7u)
                    block.mode3.flags18 &= ~0x40000000u;
            }
            break;
        }
        case ape::NameHash("StickAlt"): {   // stick
            uint32_t stickName = 0;
            if (child->GetHash(ape::NameHash("StickType"), &stickName, 0) == ape::xml::kQuery_Ok) {
                switch (stickName) {
                case ape::NameHash("LStickY"): block.stick.stick = 1; break;
                case ape::NameHash("RStickY"): block.stick.stick = 3; break;
                case ape::NameHash("RStickX"): block.stick.stick = 2; break;
                default:          block.stick.stick = 0; break;   // 0x46BDBD34 and unknown names
                }
            }
            block.mode = entity::InputMoverControl::kMode_Stick;
            static constexpr uint32_t kStickAttrs[11] = {ape::NameHash("StickThreshold"), 0x0BF5ADB7u, 0x96CB0082u, 0x3CE11DA0u,
                                                         0x46FFF512u, 0x31D7B193u, 0x036A8EAFu, 0x4C005DE1u,
                                                         0xA4D3EB03u, 0x57557B45u, 0x8C06F037u};
            for (int i = 0; i < 11; ++i)
                child->GetFloat(kStickAttrs[i], &block.stick.values[i], block.stick.values[i]);
            static constexpr uint32_t kFlagAttrs[3] = {ape::NameHash("StartForward"), ape::NameHash("NeverComplete"), 0x153912A7u};
            for (int i = 0; i < 3; ++i) {
                const uint32_t bit = 0x80000000u >> i;
                bool flag = false;
                child->GetBool(kFlagAttrs[i], &flag, (block.stick.flags40 & bit) != 0);
                setBit(block.stick.flags40, bit, flag);
            }
            block.stick.values[0] = std::max(block.stick.values[0], 0.0f);
            block.stick.values[1] = std::max(block.stick.values[1], 0.0f);
            break;
        }
        default:
            break;
        }
    }
}

// @func 0x001D4328 ParseRadiusActivateActorPlacement
EntityPlacement* ParseRadiusActivateActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new RadiusActivateActorPlacement(name, def);
    placement->typeBits |= 0x80000;
    placement->flags |= EntityPlacement::kPlace_Actor;
    if (def) {
        const auto* doorDef = static_cast<const entity::RadiusActivateActorDef*>(def);
        placement->activationTrigger = doorDef->activationTrigger;
        placement->detectRadius = doorDef->detectRadius;
    }
    placement->typeBits |= 0x4000000;
    placement->Parse(elem);
    elem->GetHash(ape::NameHash("ActivationTrigger"), &placement->activationTrigger, placement->activationTrigger);
    elem->GetFloat(ape::NameHash("DetectRadius"), &placement->detectRadius, placement->detectRadius);
    return placement;
}

// @func 0x001DE9D8 ParsePlayerTurretPlacement
EntityPlacement* ParsePlayerTurretPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new PlayerTurretPlacement(name, def);
    placement->flags |= EntityPlacement::kPlace_Actor;
    if (def) {
        const auto* propDef = static_cast<const entity::PlayerTurretDef*>(def);
        placement->field_F0[0] = propDef->field_278[0];
        placement->field_F0[1] = propDef->field_278[1];
    }
    placement->typeBits |= 0x40000000;
    placement->Parse(elem);
    if (elem->GetVec2(ape::NameHash("startAngle"), placement->field_F0, placement->field_F0) == ape::xml::kQuery_Ok) {
        placement->field_F0[0] *= kDegToRad;
        placement->field_F0[1] *= kDegToRad;
    }
    return placement;
}

// @func 0x001E6D78 ParseSafePlacement
EntityPlacement* ParseSafePlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const char* name,
                                    EntityDef* def)
{
    (void)root;
    auto* placement = new SafePlacement(name, def);
    placement->flags |= EntityPlacement::kPlace_Actor;
    if (def) {
        const auto* safeDef = static_cast<const entity::SafeDef*>(def);
        placement->rewardDefName = safeDef->rewardDefName;
        for (int i = 0; i < 3; ++i)
            placement->rewardOffset[i] = safeDef->rewardOffset[i];
        placement->openScript = safeDef->openScript;
    }
    placement->typeBits |= 0x10000000;
    placement->Parse(elem);
    elem->GetHash(0x06556689u, &placement->rewardDefName, placement->rewardDefName);
    elem->GetVec3(0xC88E4511u, placement->rewardOffset, placement->rewardOffset);
    elem->GetHash(ape::NameHash("openScript"), &placement->openScript, placement->openScript);
    return placement;
}

// @func 0x001ED004 TargetRangeActorPlacement::Parse
// Attribute 0xBE5301F3 defaults to the target range's charge speed.
void TargetRangeActorPlacement::Parse(ape::xml::XmlElement* elem)
{
    static const uint32_t kNameAttrs[7] = {ape::NameHash("ProjDefName"), 0xEFE3F2BEu, 0x80F96352u, ape::NameHash("Target"),
                                           ape::NameHash("HitScript"), 0x04623C7Cu, 0xDEC8B85Du};
    static const uint32_t kFlagAttrs[5] = {0x6C2C79ECu, ape::NameHash("RopeEnabled"), 0xF9C0C1B5u, 0x1E85A989u, ape::NameHash("AllowCancel")};
    ScriptedEntityPlacement::Parse(elem);
    elem->GetVec2(0x64231FD8u, field_F0, field_F0);
    elem->GetVec2(0x64231EEAu, field_F8, field_F8);
    for (int i = 0; i < 7; ++i)
        elem->GetHash(kNameAttrs[i], &names[i], names[i]);
    elem->GetHash(0x6350BDB4u, &names[8], names[8]);
    elem->GetFloat(ape::NameHash("ProjectileSpeed"), &projectileSpeed, projectileSpeed);
    for (int i = 0; i < 5; ++i)
        elem->GetBool(kFlagAttrs[i], &field_134[i], field_134[i]);
    elem->GetFloat(ape::NameHash("ChargeSpeed"), &chargeSpeed, g_tgtRangeChargeSpeed.Get());
    elem->GetFloat(0x48CDF4C0u, &field_12C, field_12C);
    elem->GetBool(0x850F9FE3u, &field_134[5], field_134[5]);
    elem->GetFloat(0x81B5B597u, &field_130, field_130);
    elem->GetHash(ape::NameHash("EmbedArrow"), &names[7], names[7]);
    elem->GetBool(ape::NameHash("RayCastSpline"), &field_134[6], field_134[6]);
    elem->GetBool(ape::NameHash("HoldCam"), &field_134[7], field_134[7]);
}

// @func 0x001ED358 ParseTargetRangeActorPlacement
// NOTE: the console reads the definition without checking it for null.
EntityPlacement* ParseTargetRangeActorPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                          const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new TargetRangeActorPlacement(name, def);
    placement->flags |= EntityPlacement::kPlace_Actor;
    if (def) {
        const auto* tweenDef = static_cast<const entity::TargetRangeActorDef*>(def);
        placement->names[0] = tweenDef->projDefName;
        placement->names[1] = tweenDef->field_150;
        placement->names[2] = tweenDef->field_154;
        placement->names[5] = tweenDef->field_1A4;
        placement->names[8] = tweenDef->field_1A0;
        placement->field_130 = tweenDef->field_1A8;
    }
    placement->field_0C |= 8;
    placement->Parse(elem);
    return placement;
}

// @func 0x001F5E50 TimedStealPropPlacement::Parse
void TimedStealPropPlacement::Parse(ape::xml::XmlElement* elem)
{
    ScriptedEntityPlacement::Parse(elem);
    elem->GetHash(0x2899600Fu, &field_F0, field_F0);
    elem->GetVec3(0xEF4DDD13u, &field_100.x, &field_100.x);
    ape::Vec3 euler = ape::world::kWorldZero;
    elem->GetVec3(0xC7400937u, &euler.x, &euler.x);
    rotation = QuatFromEulerDegrees(euler);
    elem->GetFloat(ape::NameHash("StealTime"), &stealTime, stealTime);
    elem->GetFloat(ape::NameHash("FailDamage"), &failDamage, failDamage);
    elem->GetFloat(0x6AA47C5Au, &field_128, field_128);
    elem->GetHash(0x6AA4B8C7u, &field_12C, field_12C);
    elem->GetBool(0xEA3BBF97u, &field_130, field_130);
}

// @func 0x001F60D8 ParseTimedStealPropPlacement
EntityPlacement* ParseTimedStealPropPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new TimedStealPropPlacement(name, def);
    placement->flags |= EntityPlacement::kPlace_Actor;
    placement->field_0C |= 0x10;
    placement->Parse(elem);
    return placement;
}

// @func 0x001FAB38 ParseItemPlacement
// The definition's hitFlags bit 31 gives the placement's bit 30.
EntityPlacement* ParseItemPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                           const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new ItemPlacement(name, def);
    if (def) {
        const bool bit = (static_cast<const entity::ItemDef*>(def)->hitFlags & 0x80000000u) != 0;
        placement->bits84 = (placement->bits84 & ~0x40000000u) | (bit ? 0x40000000u : 0u);
    }
    placement->flags |= 0x20;
    placement->Parse(elem);
    ParsePhysicalSettings(elem, placement->settings);
    elem->GetFloat(ape::NameHash("Mass"), &placement->mass, placement->mass);
    elem->GetFloat(ape::NameHash("GravityScalar"), &placement->gravityScalar, placement->gravityScalar);
    ToRadians(placement->settings.rotation);
    return placement;
}

// @func 0x002048A0 ParseBentleyRemotePlacement
EntityPlacement* ParseBentleyRemotePlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                 const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new BentleyRemotePlacement(name, def);
    placement->flags |= 0x1000;
    placement->Parse(elem);
    ParsePhysicalSettings(elem, placement->settings);
    ToRadians(placement->settings.rotation);
    elem->GetBool(ape::NameHash("stickY"), &placement->field_118[0], placement->field_118[0]);
    elem->GetBool(ape::NameHash("Triggered"), &placement->field_118[1], placement->field_118[1]);
    elem->GetBool(ape::NameHash("Seeker"), &placement->field_118[2], placement->field_118[2]);
    return placement;
}

} // namespace objects
} // namespace sly

namespace sly {
namespace objects {

// @func 0x000CBB40 EntitySimplePlacement::EntitySimplePlacement
EntitySimplePlacement::EntitySimplePlacement(const char* placementName, EntityDef* ownerDef, ape::world::ApeObj* source,
                                 const ape::Matrix34& placementTransform, const ape::Vec3& scale, bool bit31,
                                 bool bit30, void* field74)
    : EntityPlacement(placementName, ownerDef, source, placementTransform, scale, bit31, bit30, field74)
{
    // NOTE: the definition is taken to be a scripted one, as on the console.
    scriptLifetime = ownerDef ? static_cast<const entity::ScriptedEntityDef*>(ownerDef)->field_B4 : 0;
    field_0C |= 0x40;
}

// @func 0x007468F8 EntitySimplePlacement::~EntitySimplePlacement
// @func 0x007470CC EntitySimplePlacement::~EntitySimplePlacement (deleting)
EntitySimplePlacement::~EntitySimplePlacement() = default;

// @func 0x000DE454 EntitySimplePlacement::FillInstanceDesc
void EntitySimplePlacement::FillInstanceDesc(EntityInstanceDesc& baseDesc) const
{
    EntityPlacement::FillInstanceDesc(baseDesc);
    auto& desc = static_cast<EntitySimpleInstanceDesc&>(baseDesc);
    desc.scriptLifetime = scriptLifetime;
    for (const ScriptPropertyOverride& binding : bindings)
        desc.bindings.PushBack(binding);
}

// @func 0x001B5438 PushBlockPlacement::Parse
void PushBlockPlacement::Parse(ape::xml::XmlElement* elem)
{
    constexpr uint32_t kElem_Point = ape::NameHash("RayCast");
    ScriptedEntityPlacement::Parse(elem);
    elem->GetFloat(ape::NameHash("MoveSpeed"), &moveSpeed, moveSpeed);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (child->GetNameHash() != kElem_Point || field_EC.Count() >= 4)
            continue;
        Entry point = {{0.0f, 0.0f}};
        if (child->GetVec2(ape::NameHash("OffsetXY"), point.xy, point.xy) == ape::xml::kQuery_Ok)
            field_EC.PushBack(point);
    }
}

// @func 0x001B55C8 ParsePushBlockPlacement
// NOTE: the console copies the definition's points without checking it for null.
EntityPlacement* ParsePushBlockPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                         const char* name, EntityDef* def)
{
    (void)root;
    auto* placement = new PushBlockPlacement(name, def);
    if (def) {
        const auto* blockDef = static_cast<const entity::PushBlockDef*>(def);
        placement->moveSpeed = blockDef->moveSpeed;
        for (const entity::PushBlockDef::Point& point : blockDef->points)
            placement->field_EC.PushBack(point);
    }
    placement->typeBits |= 0x20000;
    placement->Parse(elem);
    return placement;
}

// @func 0x001A5C90 ParseBreakableChainPlacement
// A piece count (attribute "NumPieces") replaces the definition's pieces with
// that many pieces of 3.0; piece children (0x048992CE, 1-based index
// attribute 0x042930B2) override a piece's three values (not below zero).
// NOTE: the console tests the placement element's own name instead of the
// child's when looking for piece children (kept), so they are normally
// ignored.
EntityPlacement* ParseBreakableChainPlacement(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                              const char* name, EntityDef* def)
{
    constexpr uint32_t kElem_Piece = ape::NameHash("Piece");
    static const uint32_t kValueAttrs[3] = {0xEABE8E36u, ape::NameHash("TimeRampup"), ape::NameHash("TimeRampdown")};
    (void)root;
    auto* placement = new BreakableChainPlacement(name, static_cast<entity::BreakableChainDef*>(def), nullptr,
                                                  ape::world::kWorldIdentity, ape::world::kWorldUnitScale, true,
                                                  false, 0);
    int32_t count = 0;
    if (elem->GetInt(ape::NameHash("NumPieces"), &count, 0) == ape::xml::kQuery_Ok && count > 0) {
        placement->pieces.Clear();
        for (int32_t i = 0; i < count; ++i)
            placement->pieces.PushBack(BreakableChainPiece{{3.0f, 3.0f, 3.0f}});
    }
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (elem->GetNameHash() != kElem_Piece)
            continue;
        int32_t index = 0;
        if (child->GetInt(ape::NameHash("index"), &index, 0) != ape::xml::kQuery_Ok)
            continue;
        if (index < 1 || index > int32_t(placement->pieces.Count()))
            continue;   // warning "BreakableChain Piece index is out of range" (stripped)
        BreakableChainPiece& piece = placement->pieces[size_t(index - 1)];
        for (int k = 0; k < 3; ++k) {
            float value = 0.0f;
            if (child->GetFloat(kValueAttrs[k], &value, piece.values[k]) == ape::xml::kQuery_Ok)
                piece.values[k] = std::max(value, 0.0f);
        }
    }
    return placement;
}

// @func 0x000DFDF8 ScriptedInstanceDesc::ScriptedInstanceDesc
ScriptedInstanceDesc::ScriptedInstanceDesc(uint32_t layerCount, uint32_t dataSize, const char* instanceName,
                                           EntityDef* ownerDef, ape::world::ApeObj* source, const void* field28,
                                           const ape::Matrix34& initialTransform, const ape::Vec3& initialScale,
                                           bool bit16, bool bit15, bool bit14, bool startVisible, bool bit12,
                                           bool bit9, bool bit8, bool notListed, void* field80, uint8_t playerSlot,
                                           uint32_t field8C)
    : EntityInstanceDesc(-1.0f, -1.0f, layerCount, dataSize, instanceName, ownerDef, source, field28,
                         initialTransform, initialScale, bit16, bit15, bit14, startVisible, bit12, bit9, bit8,
                         notListed, field80, playerSlot, field8C)
{
    // NOTE: the definition is taken to be a scripted one, as on the console.
    const auto* scriptDef = static_cast<const entity::ScriptedEntityDef*>(ownerDef);
    typeBits[0] |= 1u << kType_Scripted | 1u;
    healthMax = scriptDef ? scriptDef->field_8C : 100.0f;
    scriptLifetime = scriptDef ? scriptDef->lifetimeScriptName : 0;
    field_C0 = scriptDef ? scriptDef->field_98 : 0;
    field_C4 = scriptDef ? (scriptDef->damageFlags & 0x8000u) != 0 : true;
}

// The arguments the scripted spawns pass: one state layer, no source
// object, identity transform, unit scale, no player.
ScriptedInstanceDesc::ScriptedInstanceDesc(const char* instanceName, EntityDef* ownerDef)
    : ScriptedInstanceDesc(1, 0, instanceName, ownerDef, nullptr, nullptr, ape::world::kWorldIdentity,
                           ape::world::kWorldUnitScale, false, false, true, false, false, true, false, false, 0,
                           0xFF, 0)
{
}

PhysicalInstanceDesc::PhysicalInstanceDesc(const char* instanceName, EntityDef* ownerDef)
    : ScriptedInstanceDesc(0, 0, instanceName, ownerDef, nullptr, "", ape::world::kWorldIdentity,
                           ape::world::kWorldUnitScale,
                           (static_cast<const entity::PhysicalEntityDef*>(ownerDef)->defFlags >> 31) & 1,
                           (static_cast<const entity::PhysicalEntityDef*>(ownerDef)->defFlags >> 30) & 1, false,
                           true, false, true, false, false, 0, 0xFF, 0)
{
    typeBits[0] = (typeBits[0] & ~(1u << kType_Scripted)) | 1u;
    const auto* physDef = static_cast<const entity::PhysicalEntityDef*>(ownerDef);
    lifetime = physDef->field_C4;
    speed = physDef->field_DC;
}

// @func 0x0017EAD4 SystemCrackerShipInstanceDesc::SystemCrackerShipInstanceDesc
SystemCrackerShipInstanceDesc::SystemCrackerShipInstanceDesc(const char* instanceName, EntityDef* ownerDef,
                                                 ape::world::ApeObj* source, const ape::Matrix34& initialTransform,
                                                 const ape::Vec3& initialScale, const ape::Vec3& settings0,
                                                 const ape::Vec3& rotation, float settings20, float f4, float f8,
                                                 float fc, float f100, float f104, uint32_t v108, float f10c,
                                                 bool b110, uint32_t v114, uint32_t v118, bool b11c, int32_t group,
                                                 Entity* thrower, bool startVisible, bool bit12, bool notListed,
                                                 void* field80, uint8_t player)
    : ScriptedInstanceDesc(5, 0x20, instanceName, ownerDef, source, "", initialTransform, initialScale, false,
                           false, source != nullptr, startVisible, bit12, true, false, notListed, field80, player, 0)
{
    user = thrower;
    settings.velocity = settings0;
    settings.rotation = rotation;
    settings.gravityScalar = settings20;
    speed = f4;
    field_F8 = f8;
    stopDamp = fc;
    rotDamp = f100;
    rotStrength = f104;
    reticle = v108;
    reticleDistance = f10c;
    field_110 = b110;
    gunObj = v114;
    field_118 = v118;
    field_11C = b11c;
    field_120 = uint32_t(group);
    typeBits[0] |= 1u << 8;   // entity type bit 8: SystemCrackerShip
    if (group == 0 || group == -1)
        field_120 = entity::PhysicsWorldNewCollisionGroup();
}

// @func 0x000E40E0 ActorInstanceDesc::ActorInstanceDesc
// @func 0x000E44E0 ActorInstanceDesc::ActorInstanceDesc (thunk)
ActorInstanceDesc::ActorInstanceDesc(const char* instanceName, EntityDef* ownerDef, ape::world::ApeObj* source,
                                     const ape::Matrix34& initialTransform, const ape::Vec3& initialScale,
                                     bool startVisible, bool bit12, bool notListed, void* field80,
                                     uint32_t group, entity::Entity* cc)
    : ScriptedInstanceDesc(4, 0x80, instanceName, ownerDef, source, "", initialTransform, initialScale,
                           (static_cast<const entity::ActorDef*>(ownerDef)->defFlags >> 31) & 1,
                           (static_cast<const entity::ActorDef*>(ownerDef)->defFlags >> 30) & 1, false,
                           startVisible, bit12, false, false, notListed, field80, 0xFF, 0),
      collisionGroup(group), field_CC(cc)
{
    typeBits[0] |= 6u;
}

ActorInstanceDesc::ActorInstanceDesc(const char* instanceName, EntityDef* ownerDef)
    : ActorInstanceDesc(instanceName, ownerDef, nullptr, ape::world::kWorldIdentity, ape::world::kWorldUnitScale,
                        true, false)
{
}

} // namespace objects
} // namespace sly
