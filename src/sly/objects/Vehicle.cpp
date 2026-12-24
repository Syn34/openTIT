// openTIT - Vehicle definition and entity base (0x00226E80-0x00229C94).
#include "sly/objects/Vehicle.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/objects/CharacterMoveTuning.h"
#include "sly/objects/VehicleHooks.h"
#include "sly/objects/VehiclePhysics.h"
#include "sly/objects/VehicleTuning.h"

#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"
#include "sly/tuning/CameraTuning.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace sly {
namespace objects {

using entity::Entity;
using entity::EntityHitRecord;

namespace {

// Damage types handed to Damage() per hit category (the same values the
// actor base uses).
constexpr uint32_t kType_Collision = ape::NameHash("Impact");
constexpr uint32_t kType_Impact = ape::NameHash("Melee");
constexpr uint32_t kType_Blast = ape::NameHash("Blast");
constexpr uint32_t kType_Melee = ape::NameHash("environmental");
// Melee reaction that uses the definition's second melee scale.
constexpr uint32_t kReaction_MeleeSpecial = ape::NameHash("Water");

constexpr uint32_t kScript_Destroyed = ape::NameHash("onDeathStart");  // NOTE: state names unknown
constexpr uint32_t kScript_Hit = ape::NameHash("onHitReact");

// Damage large enough to destroy any vehicle ("Entity.Vehicle.DestroyMe").
constexpr float kDestroyDamage = 666666.0f;

enum Layer0State { kState_Alive = 0, kState_Destroyed = 1 };
enum Layer1State { kDestroy_Start = 0, kDestroy_Animating = 1, kDestroy_Done = 3 };

// Entity class bits read here.
constexpr uint64_t kClass_00000001 = 0x00000001u;
constexpr uint64_t kClass_00000020 = 0x00000020u;
constexpr uint64_t kClass_Invulnerable = 0x20000u | 0x40000u;

// Entity flag bits 22-23: the team a vehicle (or its attacker) belongs to.
uint32_t TeamOf(const Entity* e) { return (e->flags >> 22) & 3; }

} // namespace

// ===========================================================================
// VehicleDef

// @func 0x00226E80 VehicleDef::~VehicleDef
// @func 0x00226EE8 VehicleDef::~VehicleDef (deleting)
VehicleDef::~VehicleDef()
{
    std::free(displayName);
    displayName = nullptr;
}

// @func 0x00226F70 VehicleDef::GetDisplayName
const char* VehicleDef::GetDisplayName() const
{
    return (displayName && *displayName) ? displayName : name;
}

// ===========================================================================
// Vehicle definition description

namespace {

// Elements and attributes of the vehicle definitions.
constexpr uint32_t kElem_Camera = ape::NameHash("Camera");
constexpr uint32_t kElem_Damage = ape::NameHash("Damage");
constexpr uint32_t kElem_HeadingInterp = ape::NameHash("HeadingInterp");
constexpr uint32_t kElem_HeadingReturn = ape::NameHash("HeadingReturn");
constexpr uint32_t kAttr_DeathAnim = ape::NameHash("DeathAnim");
constexpr uint32_t kAttr_InvulnerableTime = ape::NameHash("InvulnerableTime");
constexpr uint32_t kAttr_IsAnimated = ape::NameHash("IsAnimated");
constexpr uint32_t kAttr_Team = ape::NameHash("Team");
constexpr uint32_t kAttr_ClassBit5 = ape::NameHash("IsDisguised");
constexpr uint32_t kAttr_OffsetPos = ape::NameHash("OffsetPos");
constexpr uint32_t kAttr_Behavior = ape::NameHash("behavior");
constexpr uint32_t kAttr_FOV = ape::NameHash("FOV");

// "Team" values, by team number (0x00AD3C58).
constexpr uint32_t kTeamNames[4] = {ape::NameHash("Friendly") /* Friendly */, ape::NameHash("Hostile") /* Hostile */,
                                    ape::NameHash("Neutral") /* Neutral */, ape::NameHash("Boss") /* Boss */};
// "behavior" values, by VehicleCameraBlock::Behavior (0x00F64A38).
constexpr uint32_t kBehaviorNames[4] = {ape::NameHash("NORMAL") /* Normal */, ape::NameHash("Default") /* default */,
                                        ape::NameHash("Havok") /* Havok */, ape::NameHash("Ortho") /* Ortho */};

constexpr float kZeroVec[3] = {0.0f, 0.0f, 0.0f};

void ReadFloat(ape::xml::XmlElement* elem, uint32_t attr, float& value)
{
    elem->GetFloat(attr, &value, value);
}

void ReadVec3(ape::xml::XmlElement* elem, uint32_t attr, ape::Vec3& value)
{
    float v[3] = {value.x, value.y, value.z};
    elem->GetVec3(attr, v, v);
    value = {v[0], v[1], v[2], value.pad};
}

ape::Vec3 TuningVec(const ape::TuningVec3& var)
{
    const float* v = var.Get();
    return {v[0], v[1], v[2], 0.0f};
}

char* CopyDisplayName(const char* text, uint32_t size)
{
    if (!size || !text)
        return nullptr;
    char* copy = static_cast<char*>(std::malloc(size));
    ape::StrNCopy(copy, text, size);
    return copy;
}

} // namespace

// @func 0x002266C0 VehicleCameraBlock::VehicleCameraBlock
VehicleCameraBlock::VehicleCameraBlock()
{
    ortho.offset = {0.0f, 2.0f, 0.0f, 0.0f};
    ortho.up = {0.0f, 0.0f, 1.0f, 0.0f};
    ortho.fov = -1.0f;

    chase.fov = g_cameraVehicleFOV;
    chase.localLookAtOffset = TuningVec(g_cameraVehicleLocalLookAtOffset);
    chase.horzInputRotScalar = g_cameraVehicleHorzInputRotScalar;
    chase.horzInputRotInterp = g_cameraVehicleHorzInputRotInterp;
    chase.lookAtXZInterp = g_cameraVehicleLookAtXZInterp;
    chase.lookAtYUpInterp = g_cameraVehicleLookAtYUpInterp;
    chase.lookAtYDownInterp = g_cameraVehicleLookAtYDownInterp;
    chase.gimbalRadius = g_cameraVehicleGimbalRadius;
    chase.vertGimbalMin = g_cameraVehicleVertGimbalMin;
    chase.vertGimbalMax = g_cameraVehicleVertGimbalMax;
    chase.vertGimbalRestShift = g_cameraVehicleVertGimbalRestShift;
    chase.gimbalOffset = TuningVec(g_cameraVehicleGimbalOffset);
    chase.vertInputRotScalar = g_cameraVehicleVertInputRotScalar;
    chase.vertInputRotAccelInterp = g_cameraVehicleVertInputRotAccelInterp;
    chase.vertInputRotVelInterp = g_cameraVehicleVertInputRotVelInterp;
    chase.gimbalReturnInterp = g_cameraVehicleGimbalReturnInterp;
    chase.colRadius = g_cameraVehicleColRadius;
    chase.colFractHS = g_cameraVehicleColFractHS;
    chase.colInterp = g_cameraVehicleColInterp;
    chase.colConeMin = g_cameraVehicleColConeMin;
    chase.colMomentMax = g_cameraVehicleColMomentMax;
    chase.colRetract = g_cameraVehicleColRetract;
    chase.headingReturnMinTimeDefault = g_cameraVehicleHeadingReturnMinTimeDefault;
    chase.headingReturnMinTimeFwd = g_cameraVehicleHeadingReturnMinTimeFwd;
    chase.headingReturnMinTimeReverse = g_cameraVehicleHeadingReturnMinTimeReverse;
    chase.headingReturnLowMaxRotSpeed = g_cameraVehicleHeadingReturnLowMaxRotSpeed;
    chase.headingReturnHighMaxRotSpeed = g_cameraVehicleHeadingReturnHighMaxRotSpeed;
    chase.headingReturnLowAngle = g_cameraVehicleHeadingReturnLowAngle;
    chase.headingReturnHighAngle = g_cameraVehicleHeadingReturnHighAngle;
    chase.headingReturnFullSpeedElapsedTime = g_cameraVehicleHeadingReturnFullSpeedElapsedTime;

    follow.LoadDefaults();

    havok[1].field_24 = 50.0f;
    havok[1].field_2C = 4.5f;
}

// @func 0x0075C364 VehicleDefDesc::VehicleDefDesc
VehicleDefDesc::VehicleDefDesc(const entity::EntityDefDesc& loader, const char* geom, const char* tmpl,
                               const VehicleCameraBlock& cameraDefaults)
    : ScriptedEntityDefDesc(entity::kDefClass_Scripted, loader), camera(cameraDefaults)
{
    geomName = geom;
    templateName = tmpl;
    damageFlags = 0x8200;
    for (int i = 0; i < 5; ++i)
        stageHealth[i] = float(((damageFlags >> 4) & 0xF) - i);
    registryFlags |= VehicleDef::kTypeBit;
}

VehicleDefDesc::~VehicleDefDesc()
{
    std::free(displayName);
}

void VehicleDefDesc::SetDisplayName(const char* text)
{
    std::free(displayName);
    displayName = nullptr;
    displayNameSize = uint32_t(std::strlen(text) + 1);
    displayName = CopyDisplayName(text, displayNameSize);
}

void VehicleDefDesc::InheritFrom(const VehicleDef& parent)
{
    std::memcpy(targetingFlags, parent.targetingFlags, sizeof(targetingFlags));
    damage.collisionScale = parent.collisionScale;
    damage.collisionMax = parent.collisionMax;
    damage.collisionThreshold = parent.collisionThreshold;
    damage.impactScale = parent.impactScale;
    damage.blastScale = parent.blastScale;
    damage.meleeScale = parent.meleeScale;
    damage.projectileScale = parent.projectileScale;
    damage.meleeScaleSpecial = parent.meleeScaleSpecial;
    camera = parent.camera;
    aimOffset = parent.aimOffset;
    destroyAnim = parent.destroyAnim;
    hitInvulnerableTime = parent.hitInvulnerableTime;
    flag298 = parent.flag2D8;
    std::free(displayName);
    displayNameSize = parent.displayNameSize;
    displayName = CopyDisplayName(parent.displayName, displayNameSize);
    team = parent.team;
    classBit5 = (parent.defFlags & 0x80000000u) != 0;
}

// @func 0x00226FA8 VehicleDefDesc::Parse
void VehicleDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                           const entity::EntityDefDesc& loader, const entity::EntityDef* parent)
{
    (void)root;   // only quoted by the warnings (stripped)
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);

    // What the element leaves out: a vehicle parent's values, else the
    // tuning defaults. A parent of another class only earns a warning.
    VehicleDefDesc defaults(loader, "", "", VehicleCameraBlock());
    if (parent && (parent->registryFlags & VehicleDef::kTypeBit))
        defaults.InheritFrom(static_cast<const VehicleDef&>(*parent));

    if (!geomName || !*geomName)
        geomName = defaults.geomName;
    if (!templateName || !*templateName)
        templateName = defaults.templateName;

    std::memcpy(targetingFlags, defaults.targetingFlags, sizeof(targetingFlags));
    if (const char* text = elem->GetString("targetingFlags")) {
        int values[6];
        if (std::sscanf(text, "%d,%d,%d,%d,%d,%d", &values[0], &values[1], &values[2], &values[3], &values[4],
                        &values[5]) == 6) {
            for (int i = 0; i < 6; ++i)
                targetingFlags[i] = uint8_t(values[i]);
        }
        // else: warning (stripped)
    }

    elem->GetHash(kAttr_DeathAnim, &destroyAnim, defaults.destroyAnim);
    elem->GetFloat(kAttr_InvulnerableTime, &hitInvulnerableTime, defaults.hitInvulnerableTime);
    elem->GetBool(kAttr_IsAnimated, &flag298, defaults.flag298);

    if (const char* text = elem->GetString("playerName")) {
        SetDisplayName(text);
    } else {
        std::free(displayName);
        displayName = nullptr;
        if (defaults.displayNameSize && defaults.displayName) {
            displayNameSize = defaults.displayNameSize;
            displayName = CopyDisplayName(defaults.displayName, displayNameSize);
        }
    }

    uint32_t teamName = 0;
    if (elem->GetHash(kAttr_Team, &teamName, 0) == ape::xml::kQuery_Ok) {
        for (uint32_t i = 0; i < 4; ++i) {
            if (kTeamNames[i] == teamName) {
                team = i;
                break;
            }
        }
        // An unknown team earns a warning (stripped).
    }
    elem->GetBool(kAttr_ClassBit5, &classBit5, defaults.classBit5);

    damage = defaults.damage;
    camera = defaults.camera;
    aimOffset = defaults.aimOffset;

    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const uint32_t name = child->IsValid() ? child->GetNameHash() : 0;
        if (name == kElem_Camera) {
            ParseCamera(child);
        } else if (name == kElem_Damage) {
            ReadFloat(child, ape::NameHash("ImpactDamageScalar"), damage.collisionScale);
            ReadFloat(child, ape::NameHash("ImpactDamageMax"), damage.collisionMax);
            ReadFloat(child, 0x9FF13A0Au, damage.collisionThreshold);
            ReadFloat(child, 0x824F3B6Fu, damage.impactScale);
            ReadFloat(child, 0xAD6099F3u, damage.blastScale);
            ReadFloat(child, 0x825857B0u, damage.meleeScale);
            ReadFloat(child, 0x86D97BF8u, damage.projectileScale);
            ReadFloat(child, ape::NameHash("WaterDamageScalar"), damage.meleeScaleSpecial);
        }
    }
    flags[0] = true;
}

// The <Camera> element: the aim point, the behavior and that behavior's
// settings (part of 0x00226FA8).
void VehicleDefDesc::ParseCamera(ape::xml::XmlElement* elem)
{
    ReadVec3(elem, kAttr_OffsetPos, aimOffset);
    uint32_t behaviorName = 0;
    if (elem->GetHash(kAttr_Behavior, &behaviorName, 0) == ape::xml::kQuery_Ok) {
        for (int32_t i = 0; i < 4; ++i) {
            if (kBehaviorNames[i] == behaviorName)
                camera.behavior = i;
        }
    }

    switch (camera.behavior) {
    case VehicleCameraBlock::kNormal: {
        VehicleChaseCameraDesc& c = camera.chase;
        ReadFloat(elem, kAttr_FOV, c.fov);
        ReadVec3(elem, ape::NameHash("LocalLookAtOffset"), c.localLookAtOffset);
        ReadFloat(elem, ape::NameHash("HorzInputRotScalar"), c.horzInputRotScalar);
        ReadFloat(elem, ape::NameHash("HorzInputRotInterp"), c.horzInputRotInterp);
        ReadFloat(elem, ape::NameHash("LookAtXZInterp"), c.lookAtXZInterp);
        ReadFloat(elem, ape::NameHash("LookAtYUpInterp"), c.lookAtYUpInterp);
        ReadFloat(elem, ape::NameHash("LookAtYDownInterp"), c.lookAtYDownInterp);
        ReadFloat(elem, ape::NameHash("GimbalRadius"), c.gimbalRadius);
        ReadFloat(elem, ape::NameHash("VertGimbalMin"), c.vertGimbalMin);
        ReadFloat(elem, ape::NameHash("VertGimbalMax"), c.vertGimbalMax);
        ReadFloat(elem, ape::NameHash("VertGimbalRestShift"), c.vertGimbalRestShift);
        ReadVec3(elem, ape::NameHash("GimbalOffset"), c.gimbalOffset);
        ReadFloat(elem, ape::NameHash("VertInputRotScalar"), c.vertInputRotScalar);
        ReadFloat(elem, ape::NameHash("VertInputRotAccelInterp"), c.vertInputRotAccelInterp);
        ReadFloat(elem, ape::NameHash("VertInputRotVelInterp"), c.vertInputRotVelInterp);
        ReadFloat(elem, ape::NameHash("GimbalReturnInterp"), c.gimbalReturnInterp);
        ReadFloat(elem, ape::NameHash("ColRadius"), c.colRadius);
        ReadFloat(elem, ape::NameHash("ColFractHS"), c.colFractHS);
        ReadFloat(elem, ape::NameHash("ColInterp"), c.colInterp);
        ReadFloat(elem, ape::NameHash("ColConeMin"), c.colConeMin);
        ReadFloat(elem, ape::NameHash("ColMomentMax"), c.colMomentMax);
        ReadFloat(elem, ape::NameHash("ColRetract"), c.colRetract);
        for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
            if (!child->IsValid() || child->GetNameHash() != kElem_HeadingReturn)
                continue;
            ReadFloat(child, ape::NameHash("MinTimeDefault"), c.headingReturnMinTimeDefault);
            ReadFloat(child, ape::NameHash("MinTimeFwd"), c.headingReturnMinTimeFwd);
            ReadFloat(child, ape::NameHash("MinTimeReverse"), c.headingReturnMinTimeReverse);
            ReadFloat(child, 0x39D67A60u, c.headingReturnLowMaxRotSpeed);
            ReadFloat(child, 0xF2721B32u, c.headingReturnHighMaxRotSpeed);
            ReadFloat(child, ape::NameHash("lowAngle"), c.headingReturnLowAngle);
            ReadFloat(child, ape::NameHash("highAngle"), c.headingReturnHighAngle);
            ReadFloat(child, 0xBD2D6031u, c.headingReturnFullSpeedElapsedTime);
        }
        break;
    }
    case VehicleCameraBlock::kDefault: {
        camera::CameraSettings& c = camera.follow;
        ReadFloat(elem, ape::NameHash("CamInterp"), c.interp);
        ReadFloat(elem, kAttr_FOV, c.fov);
        ReadVec3(elem, ape::NameHash("PosAdjust"), c.posAdjust);
        ReadFloat(elem, ape::NameHash("posAdjustTime"), c.posAdjustTime);
        ReadFloat(elem, ape::NameHash("GimbalRadius"), c.gimbalRadius);
        ReadFloat(elem, ape::NameHash("AngleHome"), c.angleHome);
        ReadFloat(elem, ape::NameHash("AngleMin"), c.angleMin);
        ReadFloat(elem, ape::NameHash("AngleMax"), c.angleMax);
        ReadFloat(elem, ape::NameHash("LookAheadXZ"), c.lookAheadXZ);
        ReadFloat(elem, ape::NameHash("LookAheadY"), c.lookAheadY);
        ReadFloat(elem, 0x057EB549u, c.targetYMinSoft);
        ReadFloat(elem, 0x057E9877u, c.targetYMaxSoft);
        ReadFloat(elem, ape::NameHash("HorzInputRotScalar"), c.horzInputRotScalar);
        ReadFloat(elem, ape::NameHash("LookAtXZInterp"), c.lookAtXZInterp);
        ReadFloat(elem, ape::NameHash("LookAtYUpInterp"), c.lookAtYUpInterp);
        ReadFloat(elem, ape::NameHash("LookAtYDownInterp"), c.lookAtYDownInterp);
        ReadFloat(elem, ape::NameHash("VertInputRotScalar"), c.vertInputRotScalar);
        ReadFloat(elem, ape::NameHash("VertInputRotVelInterp"), c.vertInputRotVelInterp);
        ReadFloat(elem, ape::NameHash("ColRadius"), c.colRadius);
        elem->GetInt(ape::NameHash("LookAheadVelMode"), &c.lookAheadVelMode, c.lookAheadVelMode);
        for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
            if (!child->IsValid() || child->GetNameHash() != kElem_HeadingInterp)
                continue;
            ReadFloat(child, ape::NameHash("MaxRate"), c.headingMaxRate);
            ReadFloat(child, ape::NameHash("LowSpeedInterp"), c.headingLowSpeedInterp);
            ReadFloat(child, ape::NameHash("HighSpeedInterp"), c.headingHighSpeedInterp);
            ReadFloat(child, ape::NameHash("LowSpeed"), c.headingLowSpeed);
            ReadFloat(child, ape::NameHash("HighSpeed"), c.headingHighSpeed);
        }
        break;
    }
    case VehicleCameraBlock::kHavok: {
        constexpr uint32_t kGroupAttrs[2][6] = {
            {0xA117656Fu, 0xF70DCF7Du, 0x9F357DFAu, 0xA81FA1A8u, 0xEC94C55Fu, 0x10F07034u},
            {0x8357A0C1u, 0x07C4FAEBu, 0x3E8921E8u, 0xC11A0216u, 0xFD4BF0CDu, 0x21A79BA2u},
        };
        for (int g = 0; g < 2; ++g) {
            VehicleHavokCameraGroup& group = camera.havok[g];
            ReadVec3(elem, kGroupAttrs[g][0], group.field_00);
            ReadVec3(elem, kGroupAttrs[g][1], group.field_10);
            ReadFloat(elem, kGroupAttrs[g][2], group.field_20);
            ReadFloat(elem, kGroupAttrs[g][3], group.field_24);
            ReadFloat(elem, kGroupAttrs[g][4], group.field_28);
            ReadFloat(elem, kGroupAttrs[g][5], group.field_2C);
        }
        break;
    }
    case VehicleCameraBlock::kOrtho:
        ReadVec3(elem, ape::NameHash("Offset"), camera.ortho.offset);
        ReadVec3(elem, 0xA93285B8u, camera.ortho.up);
        ReadFloat(elem, kAttr_FOV, camera.ortho.fov);
        break;
    default:
        break;
    }
}

// @func 0x00226A28 VehicleDef::VehicleDef
VehicleDef::VehicleDef(const VehicleDefDesc& desc)
    : ScriptedEntityDef(desc)
{
    collisionScale = desc.damage.collisionScale;
    collisionMax = desc.damage.collisionMax;
    collisionThreshold = desc.damage.collisionThreshold;
    impactScale = desc.damage.impactScale;
    blastScale = desc.damage.blastScale;
    meleeScale = desc.damage.meleeScale;
    projectileScale = desc.damage.projectileScale;
    meleeScaleSpecial = desc.damage.meleeScaleSpecial;
    camera = desc.camera;
    aimOffset = desc.aimOffset;
    destroyAnim = desc.destroyAnim;
    hitInvulnerableTime = desc.hitInvulnerableTime;
    flag2D8 = desc.flag298;
    displayName = nullptr;
    displayNameSize = desc.displayNameSize;
    team = desc.team;
    defFlags = (defFlags & 0x7FFFFFFFu) | (desc.classBit5 ? 0x80000000u : 0u);
    std::memcpy(targetingFlags, desc.targetingFlags, sizeof(targetingFlags));
    if (displayNameSize)
        displayName = CopyDisplayName(desc.displayName, displayNameSize);
}

// ===========================================================================
// VehicleEntity

// NOTE: written out in each of the three Spawn functions on the console.
VehicleInstanceDesc::VehicleInstanceDesc(VehicleDef* def, uint32_t kindBits, entity::EntityPlacement* placement)
    : ScriptedInstanceDesc(4, 0x80, def->InstanceName(placement), def, nullptr, "", ape::world::kWorldIdentity,
                           ape::world::kWorldUnitScale, def->flag2D8, false, false, true, false, true, false, false,
                           nullptr, 0xFF, 0)
{
    typeBits[2] |= kindBits;
    placement->FillInstanceDesc(*this);
    collisionGroup = NewCollisionGroup();
}

// @func 0x00228AC0 VehicleEntity::VehicleEntity
VehicleEntity::VehicleEntity(const VehicleInstanceDesc& desc) : ScriptedEntity(desc)
{
    const auto* vehicleDef = static_cast<const VehicleDef*>(def);
    invulnerableTimer = 0.0f;
    vehicleFlags = (vehicleFlags & ~uint32_t(kVehicle_FlashPending)) | kVehicle_Enabled |
                   kVehicle_ShowHelp;
    if (classBits & kClass_00000001)
        renderId = 0;
    flags = (flags & ~(3u << 22)) | ((vehicleDef->team & 3) << 22);
    if (vehicleDef->defFlags & 0x80000000u)
        classBits |= kClass_00000020;
    else
        classBits &= ~kClass_00000020;
    entity::EntitySetState(this, 0, kState_Alive);
}

// @func 0x00228B84 VehicleEntity::~VehicleEntity
// @func 0x00228BB4 VehicleEntity::~VehicleEntity (deleting)
VehicleEntity::~VehicleEntity() = default;

// @func 0x00228C0C VehicleEntity::Release
bool VehicleEntity::Release(bool kill)
{
    return ScriptedEntity::Release(kill);
}

// @func 0x00228C40 VehicleEntity::Update
bool VehicleEntity::Update(float dt)
{
    if (!ScriptedEntity::Update(dt))
        return false;
    if (entity::EntityGetState(this, 0) == kState_Destroyed) {
        if (entity::EntityGetState(this, 1) == kDestroy_Start) {
            OnDestroyed();
            entity::EntitySetState(this, 1, kDestroy_Animating);
        }
        return true;
    }
    // Debug switch: destroy the vehicle (the switch resets itself).
    if (g_vehicleDestroyMe.Get()) {
        g_vehicleDestroyMe.SetBool(false);
        Damage(kDestroyDamage, nullptr, 0);
    }
    if (invulnerableTimer > 0.0f)
        invulnerableTimer = std::max(invulnerableTimer - dt, 0.0f);
    if (vehicleFlags & kVehicle_FlashPending) {
        OnHitReaction();
        vehicleFlags &= ~uint32_t(kVehicle_FlashPending);
    }
    return true;
}

// @func 0x00228E38 VehicleEntity::PostUpdate
bool VehicleEntity::PostUpdate(float dt)
{
    if (!ScriptedEntity::PostUpdate(dt))
        return false;
    if (entity::EntityGetState(this, 0) == kState_Destroyed &&
        entity::EntityGetState(this, 1) == kDestroy_Animating && IsAnimDone(0, false)) {
        // The destruction animation is over: the wreck has no health left.
        health = std::clamp(0.0f, 0.0f, std::max(maxHealth, 0.0f));
        entity::EntitySetState(this, 1, kDestroy_Done);
    }
    return health > 0.0f;
}

// @func 0x00228FA0 VehicleEntity::GetLocatorPosition
// Without a locator: the definition's aim point in the vehicle's frame.
ape::Vec3 VehicleEntity::GetLocatorPosition(const ape::Matrix34* locator)
{
    if (locator)
        return locator->translation;
    const ape::Vec3& p = Def()->aimOffset;
    const ape::Matrix34& m = transform;
    return {m.translation.x + p.x * m.xAxis.x + p.y * m.yAxis.x + p.z * m.zAxis.x,
            m.translation.y + p.x * m.xAxis.y + p.y * m.yAxis.y + p.z * m.zAxis.y,
            m.translation.z + p.x * m.xAxis.z + p.y * m.yAxis.z + p.z * m.zAxis.z, 0.0f};
}

bool VehicleEntity::CanTakeHit() const
{
    if (g_cheatInvulnerable.Get() || (classBits & kClass_Invulnerable))
        return false;
    if (entity::EntityComponent* blocker = entity::EntityComponent03(this))
        if (VehicleComponent03Blocks(blocker))
            return false;
    return invulnerableTimer <= 0.0f;
}

void VehicleEntity::ApplyHitDamage(EntityHitRecord& hit, float amount, uint32_t type)
{
    const bool alive = Damage(amount, hit.source, type);
    hit.flags = alive ? uint16_t(hit.flags & ~EntityHitRecord::kHit_Fatal)
                      : uint16_t(hit.flags | EntityHitRecord::kHit_Fatal);
}

// @func 0x00229088 VehicleEntity::OnHitCategory0
// Collisions hurt above a speed threshold, in proportion to the excess
// speed, up to a maximum.
void VehicleEntity::OnHitCategory0(EntityHitRecord& hit)
{
    if (!CanTakeHit() || !ReceiveHit(hit))
        return;
    const VehicleDef* d = Def();
    if (d->collisionScale <= 0.0f || d->collisionMax <= 0.0f)
        return;
    const float speed = hit.data.collision.speed;
    if (speed <= d->collisionThreshold)
        return;
    ApplyHitDamage(hit, std::min((speed - d->collisionThreshold) * d->collisionScale, d->collisionMax),
                   kType_Collision);
}

// @func 0x002291F0 VehicleEntity::OnHitCategory1
void VehicleEntity::OnHitCategory1(EntityHitRecord& hit)
{
    if (!CanTakeHit() || !ReceiveHit(hit) || Def()->impactScale <= 0.0f)
        return;
    ApplyHitDamage(hit, hit.data.impact.damage * Def()->impactScale, kType_Impact);
}

// @func 0x00229320 VehicleEntity::OnHitCategory2
// Blasts do full damage inside the inner radius and fall off linearly to the
// outer radius. The hit is always reported as fatal (the console ignores
// the damage result here).
void VehicleEntity::OnHitCategory2(EntityHitRecord& hit)
{
    if (!CanTakeHit() || !ReceiveHit(hit))
        return;
    const EntityHitRecord::Blast& blast = hit.data.blast;
    float falloff = 1.0f;
    if (blast.innerRadius < blast.distance && blast.innerRadius < blast.outerRadius)
        falloff = (blast.outerRadius - blast.distance) / (blast.outerRadius - blast.innerRadius);
    const float amount = blast.damage * falloff * Def()->blastScale;
    if (amount > 0.0f)
        Damage(amount, hit.source, kType_Blast);
    hit.flags |= EntityHitRecord::kHit_Fatal;
}

// @func 0x00229490 VehicleEntity::OnHitCategory3
void VehicleEntity::OnHitCategory3(EntityHitRecord& hit)
{
    if (!CanTakeHit() || !ReceiveHit(hit))
        return;
    const float scale = hit.reaction == kReaction_MeleeSpecial ? Def()->meleeScaleSpecial : Def()->meleeScale;
    if (scale <= 0.0f)
        return;
    ApplyHitDamage(hit, hit.data.knock.amount * scale, hit.reaction ? hit.reaction : kType_Melee);
}

// @func 0x002295F8 VehicleEntity::OnHitCategory4
void VehicleEntity::OnHitCategory4(EntityHitRecord& hit)
{
    if (!CanTakeHit() || !ReceiveHit(hit) || Def()->projectileScale <= 0.0f)
        return;
    ApplyHitDamage(hit, hit.data.projectile.damage * Def()->projectileScale, hit.reaction);
}

// @func 0x00229738 VehicleEntity::Damage
// A hit that would destroy the vehicle starts the destruction states and
// leaves a sliver of health (at most 1) for the destruction sequence; other
// hits make it invulnerable for a moment and queue the hit reaction.
bool VehicleEntity::Damage(float amount, Entity* source, uint32_t type)
{
    if (source == this || g_cheatInvulnerable.Get() || (classBits & kClass_Invulnerable))
        return true;
    if (entity::EntityComponent* blocker = entity::EntityComponent03(this))
        if (VehicleComponent03Blocks(blocker))
            return true;
    if (invulnerableTimer > 0.0f || amount <= 0.0f || entity::EntityGetState(this, 0) == kState_Destroyed)
        return true;

    const float current = health;
    if (current > 0.0f) {
        if (amount >= current) {
            entity::EntitySetState(this, 0, kState_Destroyed);
            entity::EntitySetState(this, 1, kDestroy_Start);
            // The destroyed state records the damage type that caused it.
            if (uint8_t* data = entity::EntityStateData(this, 0))
                *reinterpret_cast<uint32_t*>(data) = type;
            if (field_16C)
                entity::DamageRecordSetType(field_16C, type);
            const float sliver = std::min(current * 0.01f, 1.0f);
            ScriptedEntity::Damage(current - sliver, source, type);
        } else {
            ScriptedEntity::Damage(amount, source, type);
            invulnerableTimer = Def()->hitInvulnerableTime;
            vehicleFlags |= kVehicle_FlashPending;
        }
        // Game event 0x10 (0x00465494) for the vehicle's player.
        entity::GameWorldPostEntityEvent(uint8_t(flags >> 24), 0x10, this);
    }
    return health > 0.0f;
}

// @func 0x00229A0C VehicleEntity::ProjectileDamageScale
float VehicleEntity::ProjectileDamageScale() const
{
    return Def()->projectileScale;
}

// @func 0x00229A18 VehicleEntity::InteractionNeeds
uint32_t VehicleEntity::InteractionNeeds(int kind, Entity* other)
{
    (void)kind;
    (void)other;
    return 0;
}

// @func 0x00229A20 VehicleEntity::InteractionOffer
uint32_t VehicleEntity::InteractionOffer(int kind, Entity* other)
{
    (void)kind;
    (void)other;
    return (classBits & kClass_00000001) ? 1u : 0u;
}

// @func 0x00229A48 VehicleEntity::CanInteractWith
// Only kinds 0 and 1 while intact; never with a member of the same team,
// and kind 1 never at all.
bool VehicleEntity::CanInteractWith(Entity* other, int kind, float* priority)
{
    if (uint32_t(kind) >= 2 || health <= 0.0f)
        return false;
    if (other && (other->typeBits[2] & 0x400) && TeamOf(this) == TeamOf(other))
        return false;
    return kind == 0 ? Entity::CanInteractWith(other, kind, priority) : false;
}

// @func 0x00229B30 VehicleEntity::OnDestroyed
void VehicleEntity::OnDestroyed()
{
    if (Def()->destroyAnim)
        VehiclePlayClip(this, Def()->destroyAnim);
    if (animScript)
        animScript->SetStateAndUpdate(kScript_Destroyed);
}

// @func 0x00229C5C VehicleEntity::OnHitReaction
void VehicleEntity::OnHitReaction()
{
    if (animScript)
        animScript->SetStateAndUpdate(kScript_Hit);
}

// @func 0x00229C94 VehicleEntity::IsPlayerTeamVehicle
bool VehicleEntity::IsPlayerTeamVehicle() const
{
    return (classBits & kClass_00000020) && TeamOf(this) == 1;
}

// @func 0x0075D624 VehicleEntity::GetCenterOfMass
ape::Vec3 VehicleEntity::GetCenterOfMass()
{
    const ape::Vec3& p = object->GetLocal().translation;
    return { p.x, p.y, p.z, 0.0f };
}

// @func 0x0075D64C VehicleEntity::GetAngularVelocity
ape::Vec3 VehicleEntity::GetAngularVelocity() { return { 0.0f, 0.0f, 0.0f, 0.0f }; }

// @func 0x0075D670 VehicleEntity::SetAngularVelocity
void VehicleEntity::SetAngularVelocity(const ape::Vec3& velocity) { (void)velocity; }

// @func 0x0075D674 VehicleEntity::ApplyPointImpulse
void VehicleEntity::ApplyPointImpulse(const ape::Vec3& impulse, const ape::Vec3& point)
{
    (void)impulse;
    (void)point;
}

// @func 0x0075D680 VehicleEntity::GetMass
float VehicleEntity::GetMass() { return 0.0f; }

// @func 0x0075D690 VehicleEntity::SetEnabled
void VehicleEntity::SetEnabled(bool on)
{
    vehicleFlags = on ? (vehicleFlags | kVehicle_Enabled) : (vehicleFlags & ~uint32_t(kVehicle_Enabled));
}

} // namespace objects
} // namespace sly
