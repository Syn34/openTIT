// openTIT - West boss definitions: the description and its parser, the
// definition, its factory and Spawn (0x000B76E4-0x000BB4B0, 0x007430AC;
// see WestBoss.h).
#include "sly/entity/WestBoss.h"
#include "ape/core/ApeString.h"

#include "ape/xml/ApeXml.h"
#include "ape/world/ApeBase.h"
#include "sly/objects/EntityPlacements.h"

#include <algorithm>

namespace sly {
namespace entity {

namespace {
constexpr float kDegToRad = 0.017453292f;

// Element names: the rounds, the furnaces and the five action kinds
// (0x00F646C0, 0x00F646CC, 0x00F646D8).
constexpr uint32_t kRoundNames[3] = {ape::NameHash("Round1"), ape::NameHash("Round2"), ape::NameHash("Round3")};
constexpr uint32_t kFurnaceNames[3] = {ape::NameHash("Furnace1"), ape::NameHash("Furnace2"), ape::NameHash("Furnace3")};
constexpr uint32_t kActionNames[5] = {0x3805FA2Cu, 0xF37ADFC7u, 0x3B7F1879u, 0x00273BB1u, ape::NameHash("Idle")};

constexpr uint32_t kElem_Phase1 = ape::NameHash("Phase1");
constexpr uint32_t kElem_Phase2 = ape::NameHash("Phase2");
constexpr uint32_t kElem_Intro = ape::NameHash("Tutorial");
constexpr uint32_t kElem_Valve = ape::NameHash("Valve");
constexpr uint32_t kElem_TrapDoor = ape::NameHash("TrapDoor");
constexpr uint32_t kElem_MinePoint = ape::NameHash("MinePoint");
constexpr uint32_t kElem_MineCenter = 0x4856CB5Fu;
constexpr uint32_t kAttr_Name = ape::NameHash("Name");
constexpr uint32_t kAttr_Delay = 0xA7E295B8u;

int IndexOf(const uint32_t* names, int count, uint32_t hash)
{
    for (int i = 0; i < count; ++i)
        if (names[i] == hash)
            return i;
    return -1;
}

uint32_t ElementHash(ape::xml::XmlElement* elem) { return elem->IsValid() ? elem->GetNameHash() : 0; }

void ReadVec3(ape::xml::XmlElement* elem, uint32_t name, ape::Vec3& out, const ape::Vec3& fallback)
{
    const float def[3] = {fallback.x, fallback.y, fallback.z};
    float v[3];
    elem->GetVec3(name, v, def);
    out = ape::Vec3{v[0], v[1], v[2], 0.0f};
}

void ReadAngle(ape::xml::XmlElement* elem, uint32_t name, float& out, float fallback)
{
    if (elem->GetFloat(name, &out, fallback) == 0)
        out *= kDegToRad;
}

// A child element holding one name (attribute `attr`); a non-zero name is
// added to `list`.
void ReadNameInto(ape::xml::XmlElement* elem, uint32_t attr, ape::ApeTArray<uint32_t>& list)
{
    uint32_t name = 0;
    elem->GetHash(attr, &name, 0);
    if (name != 0)
        list.PushBack(name);
}

template <class T>
void CopyArray(ape::ApeTArray<T>& to, const ape::ApeTArray<T>& from)
{
    for (const T& item : from)
        to.PushBack(item);
}

void CopyRound(WestBossRound& to, const WestBossRound& from)
{
    CopyArray(to.events, from.events);
    to.vulnerableTime = from.vulnerableTime;
    to.healthLeft = from.healthLeft;
    to.minLeaps = from.minLeaps;
    to.maxLeaps = from.maxLeaps;
    to.leapDistance = from.leapDistance;
    to.leapTime = from.leapTime;
    to.stuckTime = from.stuckTime;
}

void CopyMines(WestBossMinesDesc& to, const WestBossMinesDesc& from)
{
    CopyArray(to.points, from.points);
    to.offset = from.offset;
    to.center = from.center;
    to.spawnPart = from.spawnPart;
    to.laserField = from.laserField;
    to.entityDef = from.entityDef;
    to.mineRadius = from.mineRadius;
    to.flightTime = from.flightTime;
    to.growTime = from.growTime;
    to.startRadius = from.startRadius;
}

// The action list of one round.
// @func 0x000BA318 WestBossDefDesc::ParseActions
// NOTE: the console keeps the
// parameter words from the previous element for the kinds that read fewer
// of them; the port starts each action from zero.
void ParseActions(ape::xml::XmlElement* elem, ape::ApeTArray<WestBossAction>& actions)
{
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const int kind = IndexOf(kActionNames, 5, ElementHash(child));
        if (kind < 0)
            continue;
        WestBossAction action;
        action.kind = uint32_t(kind);
        auto& p = action.params;
        switch (kind) {
        case WestBossAction::kThrow:
            child->GetInt(0xC56330D7u, &p[0].i, 0);
            child->GetInt(0xC5632FE9u, &p[1].i, 0);
            child->GetInt(0x2751B533u, &p[2].i, 0);
            child->GetFloat(0x2A4032AAu, &p[3].f, 0.0f);
            // NOTE: compared unsigned on the console.
            if (uint32_t(p[1].i) < uint32_t(p[0].i))
                p[0].i = p[1].i;
            break;
        case WestBossAction::kGrab:
            child->GetFloat(ape::NameHash("TimeFiring"), &p[0].f, 0.0f);
            ReadAngle(child, ape::NameHash("rotSpeed"), p[1].f, 0.0f);
            break;
        case WestBossAction::kMines:
            child->GetInt(0xF0150938u, &p[0].i, 0);
            child->GetInt(0xF015084Au, &p[1].i, 0);
            if (uint32_t(p[1].i) < uint32_t(p[0].i))
                p[0].i = p[1].i;
            break;
        default:   // kTaunt, kWait
            child->GetFloat(ape::NameHash("Time"), &p[0].f, 0.0f);
            break;
        }
        actions.PushBack(action);
    }
}

// The mine attack element.
// @func 0x000BA084 WestBossDefDesc::ParseMines
void ParseMines(ape::xml::XmlElement* elem, const WestBossMinesDesc& defaults, WestBossMinesDesc& out)
{
    ReadVec3(elem, ape::NameHash("SpawnPartOffset"), out.offset, defaults.offset);
    elem->GetHash(ape::NameHash("SpawnPart"), &out.spawnPart, defaults.spawnPart);
    elem->GetHash(ape::NameHash("LaserField"), &out.laserField, defaults.laserField);
    elem->GetHash(0x9E7F122Fu, &out.entityDef, defaults.entityDef);
    elem->GetFloat(ape::NameHash("MineRadius"), &out.mineRadius, defaults.mineRadius);
    elem->GetFloat(0x562C2C1Cu, &out.flightTime, defaults.flightTime);
    elem->GetFloat(0xC3D02A1Au, &out.growTime, defaults.growTime);
    elem->GetFloat(0x8078D810u, &out.startRadius, defaults.startRadius);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const uint32_t hash = ElementHash(child);
        if (hash == kElem_MinePoint)
            ReadNameInto(child, kAttr_Name, out.points);
        else if (hash == kElem_MineCenter)
            child->GetHash(kAttr_Name, &out.center, out.center);
    }
}

// One round's phase 2 timeline and settings.
// @func 0x000B9908 WestBossDefDesc::ParseRound
void ParseRound(ape::xml::XmlElement* elem, const WestBossRound& defaults, WestBossRound& out)
{
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        WestBossEvent event;
        switch (ElementHash(child)) {
        case 0x51EA2F9Bu:
            event.kind = WestBossEvent::kScript;
            child->GetHash(ape::NameHash("Script"), &event.script, 0);
            break;
        case 0x0A7CBA70u:
            event.kind = WestBossEvent::kFireAtPlayer;
            child->GetFloat(ape::NameHash("MoveSpeed"), &event.speed, 0.0f);
            child->GetFloat(ape::NameHash("LifetimeMax"), &event.timeout, 0.0f);
            break;
        case 0xA14FA55Bu:
            event.kind = WestBossEvent::kFire;
            child->GetFloat(ape::NameHash("Speed"), &event.speed, 0.0f);
            child->GetHash(ape::NameHash("TgtPt"), &event.target, 0);
            break;
        default:
            continue;
        }
        child->GetFloat(0x89979442u, &event.delay, 0.0f);
        child->GetHash(ape::NameHash("StartPt"), &event.point, 0);
        out.events.PushBack(event);
    }
    elem->GetFloat(ape::NameHash("StuckTimeMax"), &out.vulnerableTime, defaults.vulnerableTime);
    elem->GetFloat(ape::NameHash("DamageThreshold"), &out.healthLeft, defaults.healthLeft);
    elem->GetInt(0x15219E72u, &out.minLeaps, defaults.minLeaps);
    elem->GetInt(0x15219D84u, &out.maxLeaps, defaults.maxLeaps);
    elem->GetFloat(0xE8624EBFu, &out.leapDistance, defaults.leapDistance);
    elem->GetFloat(0xD585ED7Au, &out.leapTime, defaults.leapTime);
    elem->GetFloat(0x535B8D4Eu, &out.stuckTime, defaults.stuckTime);
}
} // namespace

// @func 0x007430AC WestBossDefDesc::WestBossDefDesc
WestBossDefDesc::WestBossDefDesc(const EntityDefDesc& loader)
    : ScriptedEntityDefDesc(kDefClass_Scripted | kDefClass_WestBoss, loader)
{
    // The scripted defaults: flags 9 and 15, no damage stages.
    damageFlags = 0x8200;
    for (int i = 0; i < 5; ++i)
        stageHealth[i] = float(((damageFlags >> 4) & 0xF) - i);
    bodyOffset = halfExtents = ape::world::kWorldUnitScale;
}

// @func 0x00743BEC WestBossDefDesc::~WestBossDefDesc
// @func 0x00743D14 WestBossDefDesc::~WestBossDefDesc (deleting)
WestBossDefDesc::~WestBossDefDesc() = default;

void WestBossDefDesc::CopyFrom(const WestBossDef& def)
{
    CopyArray(valves, def.valves);
    CopyArray(trapDoors, def.trapDoors);
    for (int i = 0; i < 3; ++i) {
        cutscenes[i] = def.cutscenes[i];
        CopyArray(actions[i], def.actions[i]);
        CopyRound(rounds[i], def.rounds[i]);
        furnaces[i] = def.furnaces[i];
    }
    introDelay = def.introDelay;
    phase1Delay = def.phase1Delay;
    throwAttack = def.throwAttack;
    grabAttack = def.grabAttack;
    CopyMines(minesAttack, def.minesAttack);
    bodyOffset = def.bodyOffset;
    triggerOffset = def.triggerOffset;
    halfExtents = def.halfExtents;
    damageType = def.damageType;
    damageAmount = def.damageAmount;
    damageKnockback = def.damageKnockback;
    phase2Delay = def.phase2Delay;
    leapHeight = def.leapHeight;
    leapApex = def.leapApex;
    targetPoint = def.targetPoint;
    cameraPoint = def.cameraPoint;
    cameraFov = def.cameraFov;
    cameraBlendIn = def.cameraBlendIn;
    cameraBlendOut = def.cameraBlendOut;
    projectile = def.projectile;
    homingProjectile = def.homingProjectile;
    hitDamage = def.hitDamage;
    pushRadius = def.pushRadius;
    pushAngle = def.pushAngle;
    field_2B0 = def.field_2F0;
    field_2B4 = def.field_2F4;
    field_2B8 = def.field_2F8;
    arena = def.arena;
    hudContext = def.hudContext;
    minThrowDistance = def.minThrowDistance;
}

// @func 0x000BA618 WestBossDefDesc::ParsePhase1
void WestBossDefDesc::ParsePhase1(ape::xml::XmlElement* elem, const WestBossDefDesc& defaults)
{
    elem->GetFloat(kAttr_Delay, &phase1Delay, defaults.phase1Delay);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const uint32_t hash = ElementHash(child);
        if (hash == kElem_Valve) {
            ReadNameInto(child, ape::NameHash("Entity"), valves);
            continue;
        }
        if (hash == kElem_TrapDoor) {
            ReadNameInto(child, kAttr_Name, trapDoors);
            continue;
        }
        const int round = IndexOf(kRoundNames, 3, hash);
        if (round >= 0) {
            ParseActions(child, actions[round]);
            continue;
        }
        switch (IndexOf(kActionNames, 5, hash)) {
        case WestBossAction::kThrow: {
            const WestBossThrowDesc& d = defaults.throwAttack;
            ReadVec3(child, ape::NameHash("SpawnPartOffset"), throwAttack.offset, d.offset);
            child->GetHash(ape::NameHash("SpawnPart"), &throwAttack.spawnPart, d.spawnPart);
            child->GetHash(0xAEDAEEADu, &throwAttack.entityDef, d.entityDef);
            child->GetFloat(0xB9D556E7u, &throwAttack.radius, d.radius);
            child->GetFloat(0xE998BF37u, &throwAttack.spread, d.spread);
            child->GetFloat(0xA2DDBF5Eu, &throwAttack.flightTime, d.flightTime);
            break;
        }
        case WestBossAction::kGrab: {
            const WestBossGrabDesc& d = defaults.grabAttack;
            child->GetHash(0xD0A12D53u, &grabAttack.entity, d.entity);
            child->GetHash(0xF4ED3EBAu, &grabAttack.part, d.part);
            child->GetFloat(ape::NameHash("CooldownTime"), &grabAttack.returnTime, d.returnTime);
            child->GetFloat(0x73F8C1C4u, &grabAttack.trackDelay, d.trackDelay);
            break;
        }
        case WestBossAction::kMines:
            ParseMines(child, defaults.minesAttack, minesAttack);
            break;
        default:
            break;
        }
    }
}

// @func 0x000B9C88 WestBossDefDesc::ParsePhase2
void WestBossDefDesc::ParsePhase2(ape::xml::XmlElement* elem, const WestBossDefDesc& d)
{
    ReadVec3(elem, 0x0A146036u, bodyOffset, d.bodyOffset);
    ReadVec3(elem, 0xCF76A788u, triggerOffset, d.triggerOffset);
    ReadVec3(elem, ape::NameHash("ColSize"), halfExtents, d.halfExtents);
    elem->GetHash(0x6F830E8Au, &damageType, d.damageType);
    elem->GetFloat(ape::NameHash("DamageAmount"), &damageAmount, d.damageAmount);
    elem->GetFloat(0x3000B249u, &damageKnockback, d.damageKnockback);
    elem->GetFloat(kAttr_Delay, &phase2Delay, d.phase2Delay);
    elem->GetFloat(0xE7E0104Fu, &leapHeight, d.leapHeight);
    elem->GetFloat(0xD08693FAu, &leapApex, d.leapApex);
    elem->GetHash(0x68A7D152u, &targetPoint, d.targetPoint);
    elem->GetHash(0x6885DB46u, &cameraPoint, d.cameraPoint);
    elem->GetFloat(0xA83567ABu, &cameraFov, d.cameraFov);
    elem->GetFloat(0x1A08DA22u, &cameraBlendIn, d.cameraBlendIn);
    elem->GetFloat(0x706EAC4Bu, &cameraBlendOut, d.cameraBlendOut);
    elem->GetHash(0xA7FD77A6u, &projectile, d.projectile);
    elem->GetHash(0x1C705693u, &homingProjectile, d.homingProjectile);
    elem->GetFloat(0xAC8D9D61u, &hitDamage, d.hitDamage);
    elem->GetFloat(0x90DD5E33u, &pushRadius, d.pushRadius);
    ReadAngle(elem, 0x65C5D708u, pushAngle, d.pushAngle);
    elem->GetFloat(0x585F7EA5u, &field_2B0, d.field_2B0);
    elem->GetFloat(0x17326A5Cu, &field_2B4, d.field_2B4);
    elem->GetFloat(0x1210F240u, &field_2B8, d.field_2B8);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const int round = IndexOf(kRoundNames, 3, ElementHash(child));
        if (round >= 0)
            ParseRound(child, d.rounds[round], rounds[round]);
    }
}

// @func 0x000BAAC8 WestBossDefDesc::Parse
void WestBossDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                            const EntityDef* parent)
{
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);
    WestBossDefDesc defaults(loader);
    // A parent of another class is reported (with the document path) and ignored.
    if (parent && (parent->classBits & kDefClass_WestBoss))
        defaults.CopyFrom(*static_cast<const WestBossDef*>(parent));

    elem->GetHash(0x26327DB9u, &arena, defaults.arena);
    elem->GetHash(ape::NameHash("HealthMeter"), &hudContext, defaults.hudContext);
    elem->GetFloat(0xA7A2BFFCu, &minThrowDistance, defaults.minThrowDistance);
    for (ape::xml::XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        const uint32_t hash = ElementHash(child);
        const int round = IndexOf(kRoundNames, 3, hash);
        if (round >= 0) {
            child->GetHash(0xBAA6494Fu, &cutscenes[round].phase1, defaults.cutscenes[round].phase1);
            child->GetHash(0xC257EEAEu, &cutscenes[round].phase2, defaults.cutscenes[round].phase2);
            continue;
        }
        const int furnace = IndexOf(kFurnaceNames, 3, hash);
        if (furnace >= 0) {
            child->GetHash(kAttr_Name, &furnaces[furnace].name, defaults.furnaces[furnace].name);
            child->GetHash(ape::NameHash("AttachPt"), &furnaces[furnace].point, defaults.furnaces[furnace].point);
            continue;
        }
        if (hash == kElem_Phase1)
            ParsePhase1(child, defaults);
        else if (hash == kElem_Phase2)
            ParsePhase2(child, defaults);
        else if (hash == kElem_Intro)
            child->GetFloat(kAttr_Delay, &introDelay, defaults.introDelay);
    }
}

// @func 0x000B76E4 WestBossDef::WestBossDef
WestBossDef::WestBossDef(const WestBossDefDesc& desc)
    : ScriptedEntityDef(desc), introDelay(desc.introDelay), phase1Delay(desc.phase1Delay),
      throwAttack(desc.throwAttack), grabAttack(desc.grabAttack), bodyOffset(desc.bodyOffset),
      triggerOffset(desc.triggerOffset), halfExtents(desc.halfExtents), damageType(desc.damageType),
      damageAmount(desc.damageAmount), damageKnockback(desc.damageKnockback), phase2Delay(desc.phase2Delay),
      leapHeight(desc.leapHeight), leapApex(desc.leapApex), targetPoint(desc.targetPoint),
      cameraPoint(desc.cameraPoint), cameraFov(desc.cameraFov), cameraBlendIn(desc.cameraBlendIn),
      cameraBlendOut(desc.cameraBlendOut), projectile(desc.projectile), homingProjectile(desc.homingProjectile),
      hitDamage(desc.hitDamage), pushRadius(desc.pushRadius), pushAngle(desc.pushAngle),
      field_2F0(desc.field_2B0), field_2F4(desc.field_2B4), field_2F8(desc.field_2B8), arena(desc.arena),
      hudContext(desc.hudContext), minThrowDistance(desc.minThrowDistance)
{
    CopyArray(trapDoors, desc.trapDoors);
    for (int i = 0; i < 3; ++i) {
        cutscenes[i] = desc.cutscenes[i];
        furnaces[i] = desc.furnaces[i];
        CopyArray(actions[i], desc.actions[i]);
        CopyRound(rounds[i], desc.rounds[i]);
    }
    CopyMines(minesAttack, desc.minesAttack);
    CopyArray(valves, desc.valves);
}

// @func 0x00743E54 WestBossDef::~WestBossDef
// @func 0x00743F94 WestBossDef::~WestBossDef (deleting)
WestBossDef::~WestBossDef() = default;

// @func 0x000B9738 WestBossDef::Spawn
Entity* WestBossDef::Spawn(EntityPlacement* placement)
{
    objects::ScriptedInstanceDesc desc(4, 0x80, InstanceName(placement), this, nullptr, "",
                                       ape::world::kWorldIdentity, ape::world::kWorldUnitScale, true, true, false,
                                       true, false, true, false, false, 0, 0xFF, 0);
    desc.typeBits[0] |= kDefClass_WestBoss;
    placement->FillInstanceDesc(desc);
    auto* boss = new WestBossEntity(desc);
    boss->OnSpawn();
    return boss;
}

// @func 0x000BB4B0 CreateWestBossDef
EntityDef* CreateWestBossDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                             const EntityDef* parent)
{
    WestBossDefDesc desc(loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;
    desc.Parse(root, elem, loader, parent);
    return new WestBossDef(desc);
}

} // namespace entity
} // namespace sly
