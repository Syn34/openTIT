// openTIT - Combat attack and reaction definitions (see CombatDefs.h).
#include "sly/components/CombatDefs.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/xml/ApeXml.h"
#include "sly/entity/EntityHooks.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/entity/Character.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/SlyGame.h"

#include <cmath>

namespace sly {
namespace components {

using ape::xml::XmlElement;

namespace {

constexpr uint32_t kElem_Attack = ape::NameHash("Attack");
constexpr uint32_t kElem_Reaction = ape::NameHash("Reaction");

namespace attr {
constexpr uint32_t kType = ape::NameHash("Type");
constexpr uint32_t kFreeze = ape::NameHash("Freeze");
constexpr uint32_t kAnimVel = ape::NameHash("AnimVel");
constexpr uint32_t kAnimRot = ape::NameHash("AnimRot");
constexpr uint32_t kAnimGnd = ape::NameHash("AnimGnd");
constexpr uint32_t kAnimAir = ape::NameHash("AnimAir");
constexpr uint32_t kAnimWall = ape::NameHash("AnimWall");
constexpr uint32_t kAnimLoop = ape::NameHash("AnimLoop");
constexpr uint32_t kTimeMin = ape::NameHash("TimeMin");
constexpr uint32_t kTimeMax = ape::NameHash("TimeMax");
constexpr uint32_t kReact24 = 0x716A8C33u;         // NOTE: name unknown
constexpr uint32_t kReactTimeStun = ape::NameHash("TimeStun");
constexpr uint32_t kKnockback = ape::NameHash("Knockback");
constexpr uint32_t kReactKnockUp = ape::NameHash("KnockUp");
constexpr uint32_t kFrictionScalar = ape::NameHash("FrictionScalar");
constexpr uint32_t kScript = ape::NameHash("Script");
constexpr uint32_t kReactLayerCancel = ape::NameHash("LayerCancel");
constexpr uint32_t kReactionNext = ape::NameHash("ReactionNext");
constexpr uint32_t kReactionDeath = ape::NameHash("ReactionDeath");
constexpr uint32_t kReactionLand = ape::NameHash("ReactionLand");
// Shooting attacks.
constexpr uint32_t kAnimW = ape::NameHash("AnimW");
constexpr uint32_t kAnimA = ape::NameHash("AnimA");
constexpr uint32_t kAnimF = ape::NameHash("AnimF");
constexpr uint32_t kLayer = ape::NameHash("Layer");
constexpr uint32_t kAdditive = ape::NameHash("Additive");
constexpr uint32_t kTimeWindup = ape::NameHash("TimeWindup");
constexpr uint32_t kTimeActive = ape::NameHash("TimeActive");
constexpr uint32_t kShoot48 = 0xED297827u;         // NOTE: name unknown
constexpr uint32_t kAttackNext = ape::NameHash("AttackNext");
// Melee attacks.
constexpr uint32_t kAnimCS = ape::NameHash("AnimCS");
constexpr uint32_t kAnimCL = ape::NameHash("AnimCL");
constexpr uint32_t kTimeAuto = ape::NameHash("TimeAuto");
constexpr uint32_t kTimeAMin = 0x7963D934u;        // NOTE: name unknown ("...Min")
constexpr uint32_t kTimeAMax = 0x7963D846u;        // NOTE: name unknown ("...Max")
constexpr uint32_t kTimeBMin = 0xCCD66CABu;        // NOTE: name unknown ("...Min")
constexpr uint32_t kTimeBMax = 0xCCD66BBDu;        // NOTE: name unknown ("...Max")
constexpr uint32_t kTimeCombo = ape::NameHash("TimeCombo");
constexpr uint32_t kHitScript = ape::NameHash("HitScript");
constexpr uint32_t kAutoNext = ape::NameHash("autoNext");
constexpr uint32_t kMoveLimit = ape::NameHash("MoveLimit");
constexpr uint32_t kAttackSound = ape::NameHash("SoundCL");     // a sound
constexpr uint32_t kNextAttacks[3] = {ape::NameHash("AttackNextPri"), ape::NameHash("AttackNextSec"), ape::NameHash("AttackNextAlt")};
constexpr uint32_t kAttackCharge = ape::NameHash("AttackCharge");
constexpr uint32_t kAttackLand = ape::NameHash("AttackLand");
constexpr uint32_t kAttackSneak = ape::NameHash("AttackSneak");
constexpr uint32_t kHitDirection = ape::NameHash("HitDirection");
constexpr uint32_t kDamageMin = ape::NameHash("DamageMin");
constexpr uint32_t kDamageMax = ape::NameHash("DamageMax");
constexpr uint32_t kImpulseMin = ape::NameHash("ImpulseMin");
constexpr uint32_t kImpulseMax = ape::NameHash("ImpulseMax");
constexpr uint32_t kReactType = ape::NameHash("ReactType");
constexpr uint32_t kShape = 0xC0503CDBu;           // NOTE: name unknown (the hit volume's shape)
constexpr uint32_t kColSizeStart = ape::NameHash("ColSizeStart");
constexpr uint32_t kColSizeEnd = ape::NameHash("ColSizeEnd");
constexpr uint32_t kColBoneName = ape::NameHash("ColBoneName");
constexpr uint32_t kColOffset = ape::NameHash("ColOffset");
constexpr uint32_t kColOffsetEnd = ape::NameHash("ColOffsetEnd");
constexpr uint32_t kColAngles = ape::NameHash("ColAngles");
constexpr uint32_t kPowerCost = ape::NameHash("PowerCost");
constexpr uint32_t kUpgradeAttack = ape::NameHash("Attack");
constexpr uint32_t kUpgradeFlag = ape::NameHash("FLAG");
// The plain switches, in the order of CombatAttack::kSwitchFlags.
constexpr uint32_t kAttackSwitches[19] = {
    kAnimVel, kAnimRot, ape::NameHash("Invulnerable"), ape::NameHash("ChargeCancel"), ape::NameHash("LoopActive"), ape::NameHash("FreezeCS"), ape::NameHash("FreezeCL"),
    0x08207E72u, 0xEC86D714u, ape::NameHash("HitStun"), ape::NameHash("DetectGround"), ape::NameHash("ProjReflect"), ape::NameHash("steerable"), ape::NameHash("Movable"),
    0xD679B744u, ape::NameHash("MultiHit"), ape::NameHash("NoLand"), ape::NameHash("StartOnHold"), ape::NameHash("NoRaycast"),
};
} // namespace attr

constexpr uint32_t kElem_DamageTypes = ape::NameHash("DamageTypes");
constexpr uint32_t kElem_Upgrade = ape::NameHash("Upgrade");

// Damage type names of the <DamageTypes> child, in mask bit order (0x00AC66CC).
constexpr uint32_t kDamageTypes[CombatAttack::kDamageTypeCount] = {
    ape::NameHash("SuperSpring"),
    ape::NameHash("SinbadSword"), 0xB4AC34A8u,
    ape::NameHash("PushBlock"),
    ape::NameHash("JailBall"),
    ape::NameHash("CrackShot"),
    ape::NameHash("Bomb"),
    ape::NameHash("laser"),
    ape::NameHash("Dart"),
    ape::NameHash("ReflectProj"), ape::NameHash("RatchetWrench"), ape::NameHash("ColeAmp"), ape::NameHash("ThrowImpact"),
};

// Attack kinds ("Type", 0x00AD4D70), hit volume shapes (0x00AD4D98), move
// limits (0x00AD4DA4) and hit directions (0x00AD4D64).
constexpr uint32_t kAttackTypes[10] = {
    ape::NameHash("ground_primary"), ape::NameHash("ground_secondary"), 0x00ABCAB3u, ape::NameHash("air_primary"), ape::NameHash("air_secondary"), ape::NameHash("AirAlternate"),
    ape::NameHash("Charge"),
    ape::NameHash("Land"),
    ape::NameHash("Sneak"),
    ape::NameHash("Crawl"),
};
constexpr uint32_t kShapes[3] = {ape::NameHash("Sphere"), ape::NameHash("Capsule"), ape::NameHash("Box")};
constexpr uint32_t kMoveLimits[4] = {ape::NameHash("Stand"), ape::NameHash("Walk"),
                                     ape::NameHash("Run"), ape::NameHash("Sprint")};
constexpr uint32_t kHitDirections[3] = {0, ape::NameHash("left"), ape::NameHash("right")};

// Quaternion of Euler angles in degrees (inlined by the console).
ape::Vec4 QuatFromEulerDegrees(const ape::Vec3& degrees)
{
    constexpr float kDegToRad = 0.017453292f;
    const float cx = std::cos(degrees.x * kDegToRad * 0.5f), sx = std::sin(degrees.x * kDegToRad * 0.5f);
    const float cy = std::cos(degrees.y * kDegToRad * 0.5f), sy = std::sin(degrees.y * kDegToRad * 0.5f);
    const float cz = std::cos(degrees.z * kDegToRad * 0.5f), sz = std::sin(degrees.z * kDegToRad * 0.5f);
    return {sy * sz * cx + cy * cz * sx, cz * sy * cx + cy * sz * sx, cy * sz * cx - cz * sy * sx,
            cy * cz * cx - sy * sz * sx};
}

bool IsUnset(const ape::Vec3& v)
{
    constexpr float kUnset = 3.4028235e38f;
    return std::fabs(v.x - kUnset) < 1e-5f && std::fabs(v.y - kUnset) < 1e-5f && std::fabs(v.z - kUnset) < 1e-5f;
}

// Stance names of the shooting attacks (0x00AD5534).
constexpr uint32_t kStanceNames[9] = {
    ape::NameHash("ground"),
    ape::NameHash("Ground_Aim"), ape::NameHash("ground_supershot"),
    ape::NameHash("AIR"),
    ape::NameHash("Air_Aim"), 0xABBE3000u,
    ape::NameHash("CLIMB"),
    ape::NameHash("climb_aim"), ape::NameHash("Climb_supershot"),
};

} // namespace

ape::ApeTSortedMap<CombatReaction*>& CombatReactions()
{
    static ape::ApeTSortedMap<CombatReaction*> map;   // 0x01057544
    return map;
}

ape::ApeTSortedMap<CombatAttack*>& CombatAttacks()
{
    static ape::ApeTSortedMap<CombatAttack*> map;   // 0x0105752C
    return map;
}

// @func 0x0074CBE4 FindCombatAttack
CombatAttack* FindCombatAttack(uint32_t nameHash, bool warn)
{
    CombatAttack* attack = *CombatAttacks().Find(nameHash);
    if (warn && nameHash != 0 && !attack) {
        // The console build formats the warning but has no log to print it to.
        (void)ape::TempFormat("Combat Attack def '%s' not found.", ape::TempHexString(nameHash));
    }
    return attack;
}

const uint32_t CombatAttack::kSwitchFlags[19] = {
    kFlag_AnimVel,  kFlag_AnimRot,  kFlag_4A1B522D, kFlag_EFF0622E, kFlag_501DA6AA,
    kFlag_D305ED47, kFlag_D305ED40, kFlag_08207E72, kFlag_EC86D714, kFlag_621926AD,
    kFlag_54AA21EA, kFlag_FAAEB4A0, kFlag_E481268B, kFlag_74E91E4E, kFlag_D679B744,
    kFlag_559E77BA, kFlag_8996CB2C, kFlag_408701E0, kFlag_A1064568,
};

// @func 0x00271DA8 CombatAttack::CombatAttack
CombatAttack::CombatAttack(const Desc& desc)
    : animCS(desc.animCS), animCL(desc.animCL), animW(desc.animW), animA(desc.animA), animF(desc.animF),
      layer(desc.layer), field_40(desc.field_1C), type(desc.type), shape(desc.shape),
      autoNext(desc.autoNext), moveLimit(desc.moveLimit), damageTypes(desc.damageTypes),
      timeAuto(desc.timeAuto), timeAMax(desc.timeA[1]), timeAMin(desc.timeA[0]),
      timeWindup{desc.timeWindup, desc.timeWindup}, timeActive{desc.timeActive, desc.timeActive},
      timeBMax(desc.timeB[1]), timeBMin(desc.timeB[0]), timeCombo(desc.timeCombo),
      attackCharge(desc.attackCharge), attackLand(desc.attackLand), attackSneak(desc.attackSneak),
      colBoneName(desc.colBoneName), colRotation(QuatFromEulerDegrees(desc.colAngles)),
      colOffset(desc.colOffset), colSizeStart(desc.colSizeStart), damageMax(desc.damage[1]),
      damageMin(desc.damage[0]), impulseMax(desc.impulse[1]), impulseMin(desc.impulse[0]),
      reactType(desc.reactType), powerCost(desc.powerCost)
{
    for (int i = 0; i < 19; ++i) {
        if (desc.switches[i])
            flags |= kSwitchFlags[i];
    }
    for (int i = 0; i < 3; ++i)
        nextAttacks[i] = desc.nextAttacks[i];
    // The end volume defaults to the start one.
    colOffsetEnd = IsUnset(desc.colOffsetEnd) ? desc.colOffset : desc.colOffsetEnd;
    colSizeEnd = desc.colSizeEnd.x < 0.0f ? desc.colSizeStart : desc.colSizeEnd;
    for (int i = 0; i < kMaxUpgrades; ++i)
        upgrades[i] = desc.upgrades[i];
    ape::StrNCopy(name, desc.name, sizeof(name) - 1);
    nameHash = ape::HashNameNoCase(desc.name);
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0)) {
        script = library->FindScript(desc.script);
        hitScript = library->FindScript(desc.hitScript);
    }
    for (uint32_t i = 0; i < 3; ++i) {
        if (desc.hitDirection == kHitDirections[i]) {
            hitDirection = static_cast<HitDirection>(i);
            break;
        }
    }
    sound = audio::CreateSoundName(desc.sound, 0);
    CombatAttacks().Add(nameHash, this);
}

// @func 0x00272660 CombatAttack::ResolveUpgrade
const CombatAttack* CombatAttack::ResolveUpgrade(const entity::Entity* attacker) const
{
    // Only players pay for attacks; everyone else has no power.
    float power = 0.0f;
    if ((attacker->classBits & 1) && g_game != nullptr)
        power = g_game->Player(static_cast<int8_t>(attacker->flags >> 24)).meter;
    const uint8_t* abilities = static_cast<const entity::Character*>(attacker)->abilities.state;
    for (const Upgrade& upgrade : upgrades) {
        if (upgrade.upgrade < 0)
            continue;
        const uint8_t state = abilities[upgrade.upgrade];
        if (!(state & entity::kAbility_Available) || (state & entity::kAbility_Blocked))
            continue;
        const CombatAttack* better = *CombatAttacks().Find(upgrade.attack);
        if (better != nullptr && !(power < better->powerCost))
            return better->ResolveUpgrade(attacker);
    }
    return this;
}

// @func 0x00760840 CombatAttack::Anim
uint32_t CombatAttack::Anim(int index) const
{
    const uint32_t anims[] = {animCS, animCL, animW, animA, animF};
    return anims[index];
}

// @func 0x00760858 CombatAttack::NextAttack
CombatAttack* CombatAttack::NextAttack(int index) const
{
    uint32_t name = 0;
    if (index < 3)
        name = nextAttacks[index];
    else if (index == kNext_Charge)
        name = attackCharge;
    else if (index == kNext_Land)
        name = attackLand;
    else if (index == kNext_Sneak)
        name = attackSneak;
    return *CombatAttacks().Find(name);
}

// @func 0x00760AE0 CombatAttack::PhaseTime
float CombatAttack::PhaseTime(int phase, int bound) const
{
    switch (phase) {
    case 0: return bound ? 0.0f : timeAuto;
    case 1: return bound ? timeAMin : timeAMax;
    case 2: return timeWindup[bound];
    case 3: return timeActive[bound];
    case 4: return bound ? timeBMin : timeBMax;
    case 5: return bound ? 0.0f : timeCombo;
    default: return 0.0f;
    }
}

// @func 0x0074BFF8 CombatReaction::Time
float CombatReaction::Time(int index) const
{
    const float times[] = {timeMax, timeMin, field_40};
    return times[index];
}

// @func 0x00760898 CombatAttack::ColSize
ape::Vec3 CombatAttack::ColSize(int index) const
{
    return index ? colSizeEnd : colSizeStart;
}

// @func 0x00760950 CombatAttack::ColOffset
ape::Vec3 CombatAttack::ColOffset(int index) const
{
    return index ? colOffsetEnd : colOffset;
}

// @func 0x0076097C CombatAttack::ColRotation
ape::Vec4 CombatAttack::ColRotation() const
{
    return colRotation;
}

// @func 0x007608C4 CombatAttack::MakeVolumeShape
CombatAttack::VolumeShape CombatAttack::MakeVolumeShape(int32_t shape, const ape::Vec3& size)
{
    VolumeShape out;
    out.shape = shape;
    switch (shape) {
    case kShape_Sphere:
    case kShape_Box:
        out.extent[0] = size.x;
        out.extent[1] = size.y;
        out.extent[2] = size.z;
        break;
    case kShape_Capsule:
        out.extent[0] = size.x;
        out.extent[1] = size.y;
        break;
    default:
        break;
    }
    return out;
}

// @func 0x00272F5C CombatAttack::HitVolumeTouches
int CombatAttack::HitVolumeTouches(float radius, const ape::Matrix34& frame, const ape::Vec3& point) const
{
    if (boundsState == 0)
        return -1;
    ape::Vec3 local;
    ape::Matrix34InvTransformPoint(local, point, frame);
    if (local.x + radius <= boundsMin.x || local.y + radius <= boundsMin.y || local.z + radius <= boundsMin.z ||
        boundsMax.x <= local.x - radius || boundsMax.y <= local.y - radius || boundsMax.z <= local.z - radius)
        return 0;
    return 1;
}

// @func 0x00272588 CombatAttack::~CombatAttack
// @func 0x002725E8 CombatAttack::~CombatAttack (deleting)
CombatAttack::~CombatAttack()
{
    CombatAttacks().Remove(nameHash);
    audio::SoundNameRelease(sound);
}

// @func 0x00273E90 CombatReaction::CombatReaction
CombatReaction::CombatReaction(const Desc& desc)
{
    type = desc.type;
    flags = (desc.freeze ? kReact_Freeze : 0u) | (desc.animVel ? kReact_AnimVel : 0u) |
            (desc.animRot ? kReact_AnimRot : 0u);
    field_54 = desc.field_30;
    knockbackSpeed = -desc.knockback;
    frictionScalar = desc.frictionScalar;
    field_6C = desc.field_3C;
    reactionNext = desc.reactionNext;
    reactionDeath = desc.reactionDeath;
    reactionLand = desc.reactionLand;
    nameHash = ape::HashNameNoCase(desc.name);
    ape::StrNCopy(name, desc.name, sizeof(name) - 1);
    animGnd = desc.animGnd;
    animAir = desc.animAir ? desc.animAir : desc.animGnd;
    animWall = desc.animWall ? desc.animWall : desc.animGnd;
    animLoop = desc.animLoop;
    timeMax = desc.timeMax;
    timeMin = desc.timeMin;
    field_40 = desc.field_24;
    field_44 = desc.field_28;
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0))
        script = library->FindScript(desc.script);
    CombatReactions().Add(nameHash, this);
}

// @func 0x00274144 CombatReaction::~CombatReaction
// @func 0x0027418C CombatReaction::~CombatReaction (deleting)
CombatReaction::~CombatReaction()
{
    CombatReactions().Remove(nameHash);
}

// @func 0x00274DD4 ClearCombatDefs
void ClearCombatDefs()
{
    ape::ApeTSortedMap<CombatAttack*>& attacks = CombatAttacks();
    while (attacks.Count() != 0) {
        const uint16_t before = attacks.Count();
        delete attacks.Data()[0].value;
        if (attacks.Count() == before)
            attacks.Remove(attacks.Data()[0].key);   // NOTE: guard; the console would loop forever
    }
    attacks.Clear();
    ape::ApeTSortedMap<CombatReaction*>& reactions = CombatReactions();
    while (reactions.Count() != 0) {
        const uint16_t before = reactions.Count();
        delete reactions.Data()[0].value;
        if (reactions.Count() == before)
            reactions.Remove(reactions.Data()[0].key);   // NOTE: guard, as above
    }
    reactions.Clear();
}

// @func 0x002741F4 ParseCombatReaction
CombatReaction* ParseCombatReaction(XmlElement* root, XmlElement* element)
{
    (void)root;   // the console only names its file in a compiled-out warning
    const char* name = element->GetString("name");
    if (!name || *CombatReactions().Find(ape::HashNameNoCase(name)))
        return nullptr;
    CombatReaction::Desc desc;
    desc.name = name;
    element->GetHash(attr::kAnimGnd, &desc.animGnd, 0);
    element->GetHash(attr::kAnimAir, &desc.animAir, 0);
    element->GetHash(attr::kAnimWall, &desc.animWall, 0);
    element->GetHash(attr::kAnimLoop, &desc.animLoop, 0);
    element->GetHash(attr::kType, &desc.type, 0);
    element->GetFloat(attr::kTimeMin, &desc.timeMin, 3.4028235e38f);
    element->GetFloat(attr::kTimeMax, &desc.timeMax, -1.0f);
    element->GetFloat(attr::kReact24, &desc.field_24, 0.0f);
    element->GetFloat(attr::kReactTimeStun, &desc.field_28, 0.0f);
    element->GetBool(attr::kFreeze, &desc.freeze, false);
    element->GetBool(attr::kAnimVel, &desc.animVel, false);
    element->GetBool(attr::kAnimRot, &desc.animRot, false);
    element->GetFloat(attr::kKnockback, &desc.knockback, 0.0f);
    element->GetFloat(attr::kReactKnockUp, &desc.field_30, 0.0f);
    element->GetFloat(attr::kFrictionScalar, &desc.frictionScalar, 1.0f);
    element->GetHash(attr::kScript, &desc.script, 0);
    element->GetHash(attr::kReactLayerCancel, &desc.field_3C, 0);
    element->GetHash(attr::kReactionNext, &desc.reactionNext, 0);
    element->GetHash(attr::kReactionDeath, &desc.reactionDeath, 0);
    element->GetHash(attr::kReactionLand, &desc.reactionLand, 0);
    return new CombatReaction(desc);
}

ape::ApeTSortedMap<ShootingAttack*>& ShootingAttacks()
{
    static ape::ApeTSortedMap<ShootingAttack*> map;   // 0x0105ABB8
    return map;
}

// @func 0x002C9DA4 ClearShootingAttacks
// Level unload: every shooting attack goes (each one leaves the registry
// in its destructor).
void ClearShootingAttacks()
{
    ape::ApeTSortedMap<ShootingAttack*>& attacks = ShootingAttacks();
    while (attacks.Count() != 0) {
        const uint16_t before = attacks.Count();
        delete attacks.Data()[0].value;
        if (attacks.Count() == before)
            attacks.Remove(attacks.Data()[0].key);   // NOTE: guard; the console would loop forever
    }
    attacks.Clear();
}

// NOTE: built inline by ParseShootingAttack on the console.
ShootingAttack::ShootingAttack(const char* attackName)
{
    ape::StrNCopy(name, attackName, sizeof(name) - 1);
    nameHash = ape::HashNameNoCase(name);
}

// @func 0x002C0DB8 ShootingAttack::~ShootingAttack
// @func 0x002C0E14 ShootingAttack::~ShootingAttack (deleting)
ShootingAttack::~ShootingAttack()
{
    ShootingAttacks().Remove(ape::HashNameNoCase(name));
}

// @func 0x002C0EA4 ParseShootingAttack
ShootingAttack* ParseShootingAttack(XmlElement* root, XmlElement* element)
{
    (void)root;   // only named in compiled-out warnings
    const char* name = element->GetString("name");
    if (!name || *ShootingAttacks().Find(ape::HashNameNoCase(name)))
        return nullptr;
    uint32_t animW = 0, animA = 0, animF = 0, layer = 0, attackNext = 0;
    element->GetHash(attr::kAnimW, &animW, 0);
    element->GetHash(attr::kAnimA, &animA, 0);
    element->GetHash(attr::kAnimF, &animF, 0);
    uint32_t stance = 0;
    uint32_t stanceName = 0;
    if (element->GetHash(attr::kType, &stanceName, 0) == ape::xml::kQuery_Ok) {
        uint32_t i = 0;
        while (i < 9 && kStanceNames[i] != stanceName)
            ++i;
        // An unknown stance keeps the default (the console warns).
        if (i < 9)
            stance = i;
    }
    element->GetHash(attr::kLayer, &layer, 0);
    bool additive = false;
    element->GetBool(attr::kAdditive, &additive, false);
    float timeWindup = -1.0f, timeActive = -1.0f, field48 = 3.4028235e38f;
    element->GetFloat(attr::kTimeWindup, &timeWindup, timeWindup);
    element->GetFloat(attr::kTimeActive, &timeActive, timeActive);
    element->GetFloat(attr::kShoot48, &field48, field48);
    element->GetHash(attr::kAttackNext, &attackNext, 0);

    auto* attack = new ShootingAttack(name);
    attack->animW = animW;
    attack->animA = animA;
    attack->animF = animF;
    attack->layer = layer;
    attack->additive = additive;
    attack->stance = stance;
    attack->timeWindup = timeWindup;
    attack->timeActive = timeActive;
    attack->field_48 = field48;
    attack->attackNext = attackNext;
    ShootingAttacks().Add(attack->nameHash, attack);
    return attack;
}

// @func 0x00273088 ParseCombatAttack
CombatAttack* ParseCombatAttack(XmlElement* root, XmlElement* element, uint8_t scope)
{
    (void)root;    // only named in compiled-out warnings
    (void)scope;
    const char* name = element->GetString("name");
    if (!name || *CombatAttacks().Find(ape::HashNameNoCase(name)))
        return nullptr;
    CombatAttack::Desc d;
    d.name = name;
    element->GetHash(attr::kAnimCS, &d.animCS, d.animCS);
    element->GetHash(attr::kAnimCL, &d.animCL, d.animCL);
    element->GetHash(attr::kAnimW, &d.animW, d.animW);
    element->GetHash(attr::kAnimA, &d.animA, d.animA);
    element->GetHash(attr::kAnimF, &d.animF, d.animF);
    element->GetEnum(attr::kType, &d.type, kAttackTypes, 10, d.type);
    element->GetHash(attr::kLayer, &d.layer, 0);
    element->GetHash(attr::kReactLayerCancel, &d.field_1C, d.field_1C);
    element->GetFloat(attr::kTimeAuto, &d.timeAuto, d.timeAuto);
    element->GetFloat(attr::kTimeAMin, &d.timeA[0], d.timeA[0]);
    element->GetFloat(attr::kTimeAMax, &d.timeA[1], d.timeA[1]);
    element->GetFloat(attr::kTimeWindup, &d.timeWindup, d.timeWindup);
    element->GetFloat(attr::kTimeActive, &d.timeActive, d.timeActive);
    element->GetFloat(attr::kTimeBMin, &d.timeB[0], d.timeB[0]);
    element->GetFloat(attr::kTimeBMax, &d.timeB[1], d.timeB[1]);
    element->GetFloat(attr::kTimeCombo, &d.timeCombo, d.timeCombo);
    element->GetHash(attr::kHitScript, &d.hitScript, d.hitScript);
    for (int i = 0; i < 19; ++i)
        element->GetBool(attr::kAttackSwitches[i], &d.switches[i], d.switches[i]);
    int32_t autoNext = int32_t(d.autoNext);
    element->GetInt(attr::kAutoNext, &autoNext, autoNext);
    d.autoNext = uint32_t(autoNext) & 3;
    uint32_t moveLimit = d.moveLimit;
    element->GetEnum(attr::kMoveLimit, &moveLimit, kMoveLimits, 4, moveLimit);
    d.moveLimit = static_cast<CombatAttack::MoveLimit>(moveLimit & 3);
    element->GetHash(attr::kScript, &d.script, d.script);
    element->GetHash(attr::kAttackSound, &d.sound, d.sound);
    for (int i = 0; i < 3; ++i)
        element->GetHash(attr::kNextAttacks[i], &d.nextAttacks[i], d.nextAttacks[i]);
    element->GetHash(attr::kAttackCharge, &d.attackCharge, d.attackCharge);
    element->GetHash(attr::kAttackLand, &d.attackLand, d.attackLand);
    element->GetHash(attr::kAttackSneak, &d.attackSneak, d.attackSneak);
    element->GetHash(attr::kHitDirection, &d.hitDirection, d.hitDirection);
    element->GetFloat(attr::kDamageMin, &d.damage[0], d.damage[0]);
    element->GetFloat(attr::kDamageMax, &d.damage[1], d.damage[1]);
    element->GetFloat(attr::kImpulseMin, &d.impulse[0], d.impulse[0]);
    element->GetFloat(attr::kImpulseMax, &d.impulse[1], d.impulse[1]);
    element->GetHash(attr::kReactType, &d.reactType, d.reactType);
    uint32_t shape = d.shape;
    element->GetEnum(attr::kShape, &shape, kShapes, 3, shape);
    d.shape = static_cast<CombatAttack::Shape>(shape & 3);
    element->GetVec3(attr::kColSizeStart, &d.colSizeStart.x, &d.colSizeStart.x);
    element->GetVec3(attr::kColSizeEnd, &d.colSizeEnd.x, &d.colSizeEnd.x);
    element->GetHash(attr::kColBoneName, &d.colBoneName, d.colBoneName);
    element->GetVec3(attr::kColOffset, &d.colOffset.x, &d.colOffset.x);
    element->GetVec3(attr::kColOffsetEnd, &d.colOffsetEnd.x, &d.colOffsetEnd.x);
    element->GetVec3(attr::kColAngles, &d.colAngles.x, &d.colAngles.x);
    element->GetFloat(attr::kPowerCost, &d.powerCost, d.powerCost);

    // <DamageTypes>: each type given switches its bit.
    if (XmlElement* types = element->FirstChildElement(kElem_DamageTypes)) {
        for (int i = 0; i < CombatAttack::kDamageTypeCount; ++i) {
            bool on = false;
            if (types->GetBool(kDamageTypes[i], &on, false) == ape::xml::kQuery_Ok) {
                if (on)
                    d.damageTypes |= 1u << i;
                else
                    d.damageTypes &= ~(1u << i);
            }
        }
    }
    // Up to four <Upgrade> replacements; a bad or surplus one only warns.
    int upgradeCount = 0;
    for (XmlElement* up = element->FirstChildElement(kElem_Upgrade); up;
         up = up->NextSiblingElement(kElem_Upgrade)) {
        uint32_t attack = 0;
        int32_t flag = 0;
        if (upgradeCount < CombatAttack::kMaxUpgrades &&
            up->GetHash(attr::kUpgradeAttack, &attack, 0) == ape::xml::kQuery_Ok &&
            up->GetInt(attr::kUpgradeFlag, &flag, 0) == ape::xml::kQuery_Ok && flag > 0 && flag <= 16) {
            d.upgrades[upgradeCount].attack = attack;
            d.upgrades[upgradeCount].upgrade = flag + 0x5A;
            ++upgradeCount;
        }
    }
    return new CombatAttack(d);
}

} // namespace components

namespace entity {

// @func 0x00274CDC LoadCombatDefs
void LoadCombatDefs(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, uint8_t scope)
{
    for (ape::xml::XmlElement* e = elem->FirstChildElement(components::kElem_Attack); e;
         e = e->NextSiblingElement(components::kElem_Attack))
        components::ParseCombatAttack(root, e, scope);
    for (ape::xml::XmlElement* e = elem->FirstChildElement(components::kElem_Reaction); e;
         e = e->NextSiblingElement(components::kElem_Reaction))
        components::ParseCombatReaction(root, e);
}

// @func 0x002C9D0C LoadShootingDefs
void LoadShootingDefs(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, uint8_t scope)
{
    (void)scope;
    for (ape::xml::XmlElement* e = elem->FirstChildElement(components::kElem_Attack); e;
         e = e->NextSiblingElement(components::kElem_Attack))
        components::ParseShootingAttack(root, e);
}

} // namespace entity
} // namespace sly
