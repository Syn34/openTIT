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

constexpr uint32_t kElem_Attack = 0x73B1E248u;     // "Attack"
constexpr uint32_t kElem_Reaction = 0xFAF0CA29u;   // "Reaction"

namespace attr {
constexpr uint32_t kType = 0x0027873Au;            // "Type"
constexpr uint32_t kFreeze = 0x7C172E97u;          // "Freeze"
constexpr uint32_t kAnimVel = 0xF7B80BCCu;         // "AnimVel"
constexpr uint32_t kAnimRot = 0xF7B7FE06u;         // "AnimRot"
constexpr uint32_t kAnimGnd = 0xF7B7D48Cu;         // "AnimGnd"
constexpr uint32_t kAnimAir = 0xF7B7BD79u;         // "AnimAir"
constexpr uint32_t kAnimWall = 0xFF49D35Bu;        // "AnimWall"
constexpr uint32_t kAnimLoop = 0xFF450835u;        // "AnimLoop"
constexpr uint32_t kTimeMin = 0xDC7AD045u;         // "TimeMin"
constexpr uint32_t kTimeMax = 0xDC7ACF57u;         // "TimeMax"
constexpr uint32_t kReact24 = 0x716A8C33u;         // NOTE: name unknown
constexpr uint32_t kReact28 = 0xB2E21D07u;         // NOTE: name unknown
constexpr uint32_t kKnockback = 0xE0490B9Bu;       // "Knockback"
constexpr uint32_t kReact30 = 0x0906364Fu;         // NOTE: name unknown
constexpr uint32_t kFrictionScalar = 0x7FD0E766u;  // "FrictionScalar"
constexpr uint32_t kScript = 0x9178C4CBu;          // "Script"
constexpr uint32_t kReact3C = 0x2DD296EBu;         // NOTE: name unknown
constexpr uint32_t kReactionNext = 0x23E2109Cu;    // "ReactionNext"
constexpr uint32_t kReactionDeath = 0x57D2C1CBu;   // "ReactionDeath"
constexpr uint32_t kReactionLand = 0x23E11794u;    // "ReactionLand"
// Shooting attacks.
constexpr uint32_t kAnimW = 0x03B88866u;           // "AnimW"
constexpr uint32_t kAnimA = 0x03B88850u;           // "AnimA"
constexpr uint32_t kAnimF = 0x03B88855u;           // "AnimF"
constexpr uint32_t kLayer = 0x044DDD31u;           // "Layer"
constexpr uint32_t kAdditive = 0xE589ABCCu;        // "Additive"
constexpr uint32_t kTimeWindup = 0x89040DB0u;      // "TimeWindup"
constexpr uint32_t kTimeActive = 0x6327B013u;      // "TimeActive"
constexpr uint32_t kShoot48 = 0xED297827u;         // NOTE: name unknown
constexpr uint32_t kAttackNext = 0xA80C013Bu;      // "AttackNext"
// Melee attacks.
constexpr uint32_t kAnimCS = 0x73588241u;          // "AnimCS"
constexpr uint32_t kAnimCL = 0x7358823Au;          // "AnimCL"
constexpr uint32_t kTimeAuto = 0xB2D9F1FCu;        // "TimeAuto"
constexpr uint32_t kTimeAMin = 0x7963D934u;        // NOTE: name unknown ("...Min")
constexpr uint32_t kTimeAMax = 0x7963D846u;        // NOTE: name unknown ("...Max")
constexpr uint32_t kTimeBMin = 0xCCD66CABu;        // NOTE: name unknown ("...Min")
constexpr uint32_t kTimeBMax = 0xCCD66BBDu;        // NOTE: name unknown ("...Max")
constexpr uint32_t kTimeCombo = 0xA87DA6C1u;       // "TimeCombo"
constexpr uint32_t kHitScript = 0x3F7939FEu;       // "HitScript"
constexpr uint32_t kAutoNext = 0x8472E922u;        // "autoNext"
constexpr uint32_t kMoveLimit = 0xE679DA6Au;       // "MoveLimit"
constexpr uint32_t kAttackSound = 0xB2465998u;     // NOTE: name unknown (a sound)
constexpr uint32_t kNextAttacks[3] = {0xCD04676Cu, 0xCD047116u, 0xCD042E6Eu};   // NOTE: names unknown
constexpr uint32_t kAttackCharge = 0xC26B22FCu;    // "AttackCharge"
constexpr uint32_t kAttackLand = 0xA80B0833u;      // "AttackLand"
constexpr uint32_t kAttackSneak = 0x59BE69ACu;     // "AttackSneak"
constexpr uint32_t kHitDirection = 0x33FEB14Cu;    // "HitDirection"
constexpr uint32_t kDamageMin = 0x1E8DC063u;       // "DamageMin"
constexpr uint32_t kDamageMax = 0x1E8DBF75u;       // "DamageMax"
constexpr uint32_t kImpulseMin = 0xCEB8CD3Du;      // "ImpulseMin"
constexpr uint32_t kImpulseMax = 0xCEB8CC4Fu;      // "ImpulseMax"
constexpr uint32_t kReactType = 0x632DA119u;       // "ReactType"
constexpr uint32_t kShape = 0xC0503CDBu;           // NOTE: name unknown (the hit volume's shape)
constexpr uint32_t kColSizeStart = 0x40ACD381u;    // "ColSizeStart"
constexpr uint32_t kColSizeEnd = 0x2F7BD7BAu;      // "ColSizeEnd"
constexpr uint32_t kColBoneName = 0x02FA48AFu;     // "ColBoneName"
constexpr uint32_t kColOffset = 0x1B89D5F3u;       // "ColOffset"
constexpr uint32_t kColOffsetEnd = 0xAD198DE8u;    // "ColOffsetEnd"
constexpr uint32_t kColAngles = 0x04171360u;       // "ColAngles"
constexpr uint32_t kPowerCost = 0xD87F3E32u;       // "PowerCost"
constexpr uint32_t kUpgradeAttack = 0x73B1E248u;   // "Attack"
constexpr uint32_t kUpgradeFlag = 0x0020F76Cu;     // "FLAG"
// The plain switches, in the order of CombatAttack::kSwitchFlags.
constexpr uint32_t kAttackSwitches[19] = {
    kAnimVel, kAnimRot, 0x4A1B522Du, 0xEFF0622Eu, 0x501DA6AAu, 0xD305ED47u, 0xD305ED40u,
    0x08207E72u, 0xEC86D714u, 0x621926ADu, 0x54AA21EAu, 0xFAAEB4A0u, 0xE481268Bu, 0x74E91E4Eu,
    0xD679B744u, 0x559E77BAu, 0x8996CB2Cu, 0x408701E0u, 0xA1064568u,
};
} // namespace attr

constexpr uint32_t kElem_DamageTypes = 0xB2892E4Au;   // "DamageTypes"
constexpr uint32_t kElem_Upgrade = 0x1D0425FCu;       // "Upgrade"

// Damage type names of the <DamageTypes> child, in mask bit order (0x00AC66CC).
constexpr uint32_t kDamageTypes[CombatAttack::kDamageTypeCount] = {
    0x3B8B3D28u,   // "SuperSpring"
    0xCB378DD0u, 0xB4AC34A8u,
    0x786E8593u,   // "PushBlock"
    0xF66BC199u,
    0xF91ADF94u,   // "CrackShot"
    0x001F32A2u,   // "Bomb"
    0x044DC6ABu,   // "laser"
    0x001FE77Fu,   // "Dart"
    0xA3C4677Au, 0xCBEBC6C2u, 0x635FB09Fu, 0x974D338Cu,
};

// Attack kinds ("Type", 0x00AD4D70), hit volume shapes (0x00AD4D98), move
// limits (0x00AD4DA4) and hit directions (0x00AD4D64).
constexpr uint32_t kAttackTypes[10] = {
    0x4F62972Au, 0x3E2C4C9Cu, 0x00ABCAB3u, 0x998673CDu, 0x8ECB8C7Fu, 0xFB038270u,
    0x766A16B4u,   // "Charge"
    0x002389EBu,   // "Land"
    0x04B61EF4u,   // "Sneak"
    0x03D66C07u,   // "Crawl"
};
constexpr uint32_t kShapes[3] = {0x922B5BCDu /* "Sphere" */, 0x4BBADE0Du /* "Capsule" */, 0x000101ABu /* "Box" */};
constexpr uint32_t kMoveLimits[4] = {0x04B8CBB6u /* "Stand" */, 0x002889C9u /* "Walk" */,
                                     0x00013E6Bu /* "Run" */, 0x922FF61Au /* "Sprint" */};
constexpr uint32_t kHitDirections[3] = {0, 0x00239807u /* "left" */, 0x04A5C9FCu /* "right" */};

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
    0x7DD0CD87u,   // "ground"
    0x663CDE6Du, 0x5B1EF01Du,
    0x0000FD2Au,   // "AIR"
    0xEFB68490u, 0xABBE3000u,
    0x03D3CE95u,   // "CLIMB"
    0x419CA87Bu, 0x829677ABu,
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
    element->GetFloat(attr::kReact28, &desc.field_28, 0.0f);
    element->GetBool(attr::kFreeze, &desc.freeze, false);
    element->GetBool(attr::kAnimVel, &desc.animVel, false);
    element->GetBool(attr::kAnimRot, &desc.animRot, false);
    element->GetFloat(attr::kKnockback, &desc.knockback, 0.0f);
    element->GetFloat(attr::kReact30, &desc.field_30, 0.0f);
    element->GetFloat(attr::kFrictionScalar, &desc.frictionScalar, 1.0f);
    element->GetHash(attr::kScript, &desc.script, 0);
    element->GetHash(attr::kReact3C, &desc.field_3C, 0);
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
    element->GetHash(attr::kReact3C, &d.field_1C, d.field_1C);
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
