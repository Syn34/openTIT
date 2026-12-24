// openTIT - Character definitions: the description, its XML parser, the
// definition constructor and the "Character" factory (see Character.h).
#include "sly/entity/Character.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/memory/ApeMem.h"
#include "ape/xml/ApeXml.h"
#include "sly/entity/Abilities.h"
#include "sly/entity/TunableBlocks.h"
#include "sly/objects/CharacterMoveTuning.h"

namespace sly {
namespace entity {

namespace {

using ape::AnimHash;
using ape::xml::XmlElement;

constexpr float kDegToRad = 0.0174533f;

// Child elements of a character definition.
constexpr uint32_t kElem_Movement    = AnimHash("Movement");
constexpr uint32_t kElem_Damage      = AnimHash("Damage");
constexpr uint32_t kElem_DefaultCam  = AnimHash("DefaultCam");
constexpr uint32_t kElem_FollowCam   = AnimHash("FollowCam");
constexpr uint32_t kElem_ShoulderCam = AnimHash("ShoulderCam");
constexpr uint32_t kElem_Disguise    = AnimHash("Disguise");
constexpr uint32_t kElem_Abilities   = AnimHash("Abilities");
constexpr uint32_t kElem_Hud         = AnimHash("HUD");
constexpr uint32_t kElem_HudObj      = AnimHash("HudObj");
constexpr uint32_t kElem_HeadingInterp = AnimHash("HeadingInterp");
// NOTE: element names unknown: the list of linked definitions and its entries.
constexpr uint32_t kElem_LinkedList  = ape::NameHash("asyncFileGroups");
constexpr uint32_t kElem_LinkedEntry = ape::NameHash("AsyncFileGroup");

constexpr uint32_t kAttr_Name = AnimHash("name");

// "Team" values in CharacterTeam order.
constexpr uint32_t kTeamNames[4] = {
    AnimHash("Friendly"), AnimHash("Hostile"), AnimHash("Neutral"), AnimHash("Boss"),
};

// "ClimbJumpPowerMax<kind>" of the movement block, in the order of
// MoveSettingsBlock::climbJumpPowerMaxRail.. (table 0x00ACA7E8).
constexpr uint32_t kClimbJumpPowerAttrs[14] = {
    AnimHash("ClimbJumpPowerMaxRail"),    AnimHash("ClimbJumpPowerMaxPoint"),
    AnimHash("ClimbJumpPowerMaxPole"),    AnimHash("ClimbJumpPowerMaxChain"),
    AnimHash("ClimbJumpPowerMaxRope"),    AnimHash("ClimbJumpPowerMaxZipline"),
    AnimHash("ClimbJumpPowerMaxSwing"),   AnimHash("ClimbJumpPowerMaxHang"),
    AnimHash("ClimbJumpPowerMaxGrind"),   AnimHash("ClimbJumpPowerMaxSpring"),
    AnimHash("ClimbJumpPowerMaxSidle"),   AnimHash("ClimbJumpPowerMaxTrack"),
    AnimHash("ClimbJumpPowerMaxVehicle"), AnimHash("ClimbJumpPowerMaxStealth"),
};

// Attribute readers that keep the current value when the attribute is absent.
void Read(const XmlElement* elem, uint32_t attr, float& value) { elem->GetFloat(attr, &value, value); }
void Read(const XmlElement* elem, uint32_t attr, bool& value) { elem->GetBool(attr, &value, value); }
void Read(const XmlElement* elem, uint32_t attr, uint32_t& value) { elem->GetHash(attr, &value, value); }
void Read(const XmlElement* elem, uint32_t attr, int32_t& value) { elem->GetInt(attr, &value, value); }
void Read(const XmlElement* elem, uint32_t attr, ape::Vec3& value) { elem->GetVec3(attr, &value.x, &value.x); }

ape::Vec3 TuningVector(const ape::TuningVec3& var)
{
    const float* v = var.Get();
    return {v[0], v[1], v[2], 0.0f};
}

ape::Vec3 Scaled(const ape::Vec3& v, float scale)
{
    return {v.x * scale, v.y * scale, v.z * scale, v.pad};
}

// "Movement": any Entity.Character.Move value and the carry settings.
void ParseMovement(const XmlElement* elem, MoveSettingsBlock& m)
{
    Read(elem, AnimHash("GroundAlign"), m.groundAlignToSurface);
    Read(elem, AnimHash("GroundTurnInPlace"), m.groundTurnInPlace);
    Read(elem, AnimHash("GroundIdleTime"), m.groundIdleTime);
    Read(elem, AnimHash("GroundJoyMinTurn"), m.groundJoyMinTurn);
    Read(elem, AnimHash("GroundJoyMinWalk"), m.groundJoyMinWalk);
    Read(elem, AnimHash("GroundJoyMinRun"), m.groundJoyMinRun);
    Read(elem, AnimHash("GroundJoyMinSprint"), m.groundJoyMinSprint);
    Read(elem, AnimHash("GroundSpeedmaxDefault"), m.groundSpeedmaxDefault);
    Read(elem, AnimHash("GroundSpeedmaxSprint"), m.groundSpeedmaxSprint);
    Read(elem, AnimHash("GroundAnglemaxDefault"), m.groundAnglemaxDefault);
    Read(elem, AnimHash("GroundTurnMaxDefault"), m.groundTurnMaxDefault);
    Read(elem, AnimHash("GroundTurnMaxRun"), m.groundTurnMaxRun);
    Read(elem, AnimHash("GroundTurnMaxSprint"), m.groundTurnMaxSprint);
    Read(elem, AnimHash("GroundTurnAccelTime"), m.groundTurnAccelTime);
    Read(elem, AnimHash("GroundWalkAnimSpeed"), m.groundWalkAnimSpeed);
    Read(elem, AnimHash("GroundRunAnimSpeed"), m.groundRunAnimSpeed);
    Read(elem, AnimHash("GroundSprintAnimSpeed"), m.groundSprintAnimSpeed);
    Read(elem, AnimHash("GroundTakedownOffset"), m.groundTakedownOffset);
    Read(elem, AnimHash("GroundCombatSpeedmax"), m.groundCombatSpeedmax);
    Read(elem, AnimHash("GroundCombatAnimSpeed"), m.groundCombatAnimSpeed);
    Read(elem, AnimHash("GroundSneakSpeedmax"), m.groundSneakSpeedmax);
    Read(elem, AnimHash("GroundSneakAnimSpeed"), m.groundSneakAnimSpeed);
    Read(elem, AnimHash("GroundCrawlTurnInterp"), m.groundCrawlTurnInterp);
    Read(elem, AnimHash("GroundCrawlSpeedmaxDefault"), m.groundCrawlSpeedmaxDefault);
    Read(elem, AnimHash("GroundCrawlAnglemaxDefault"), m.groundCrawlAnglemaxDefault);
    Read(elem, AnimHash("GroundCrawlTurnMaxDefault"), m.groundCrawlTurnMaxDefault);
    // NOTE: the attribute names of the carry settings, the skid friction,
    // the climbing stick threshold, the pole animation speed and the hook
    // swing offset are not known.
    Read(elem, 0x10C2315Du, m.carryAttachBone);
    Read(elem, 0xFEA814ECu, m.carryAttachOffset);
    Read(elem, 0x742787FEu, m.carryAttachRot);
    Read(elem, 0x54F66E85u, m.carryThrowOffset);
    Read(elem, 0x45DCF018u, m.carryThrowDist);
    Read(elem, 0x9D5A8E4Fu, m.carryThrowVelocity);
    Read(elem, 0x71990A20u, m.carryDamageVelocity);
    Read(elem, AnimHash("GroundAimSpeedmaxRun"), m.groundAimSpeedmaxRun);
    Read(elem, AnimHash("GroundSkidTimeMax"), m.groundSkidTimeMax);
    Read(elem, AnimHash("GroundSkidSpeedMin"), m.groundSkidSpeedMin);
    Read(elem, 0xFB8FEC74u, m.groundSkidFrictionScalar);
    Read(elem, AnimHash("GroundLeanFactor"), m.groundLeanFactor);
    Read(elem, AnimHash("GroundLeanAngleMax"), m.groundLeanAngleMax);
    Read(elem, AnimHash("JumpPowerMaxDefault"), m.jumpPowerMaxDefault);
    Read(elem, AnimHash("DoublejumpTimeMin"), m.doublejumpTimeMin);
    Read(elem, AnimHash("DoublejumpTimeMax"), m.doublejumpTimeMax);
    Read(elem, AnimHash("DoublejumpPowerMax"), m.doublejumpPowerMax);
    Read(elem, AnimHash("AirJumpTimeMax"), m.airJumpTimeMax);
    Read(elem, AnimHash("AirSpeedMaxDefault"), m.airSpeedMaxDefault);
    Read(elem, AnimHash("AirSpeedMaxDoublejump"), m.airSpeedMaxDoublejump);
    Read(elem, AnimHash("AirAccDefault"), m.airAccDefault);
    Read(elem, AnimHash("AirAccDoublejump"), m.airAccDoublejump);
    Read(elem, AnimHash("AirAngleMaxDefault"), m.airAngleMaxDefault);
    Read(elem, AnimHash("AirTurnMaxDefault"), m.airTurnMaxDefault);
    Read(elem, AnimHash("AirVertInterp"), m.airVertInterp);
    Read(elem, 0xFCC8BC0Bu, m.climbJoyMin);
    Read(elem, AnimHash("ClimbRailSpeedMaxWalk"), m.climbRailSpeedMaxWalk);
    Read(elem, AnimHash("ClimbRailSpeedMaxRun"), m.climbRailSpeedMaxRun);
    Read(elem, AnimHash("ClimbRailSpeedMaxSprint"), m.climbRailSpeedMaxSprint);
    Read(elem, AnimHash("ClimbRailAnimSpeedWalk"), m.climbRailAnimSpeedWalk);
    Read(elem, AnimHash("ClimbRailAnimSpeedRun"), m.climbRailAnimSpeedRun);
    Read(elem, AnimHash("ClimbRailAnimSpeedSprint"), m.climbRailAnimSpeedSprint);
    Read(elem, AnimHash("ClimbPoleOffset"), m.climbPoleOffset);
    Read(elem, AnimHash("ClimbPoleSpeedMax"), m.climbPoleSpeedMax);
    Read(elem, 0x73B8B51Bu, m.climbPoleAnimSpeed);
    Read(elem, AnimHash("ClimbZiplineOffset"), m.climbZiplineOffset);
    Read(elem, ape::NameHash("ClimbSwingOffset"), m.climbHookSwingOffset);
    Read(elem, AnimHash("ClimbSidleSpeedMax"), m.climbSidleSpeedMax);
    Read(elem, AnimHash("ClimbSidleSpeedHiMin"), m.climbSidleSpeedHiMin);
    Read(elem, AnimHash("ClimbSidleAnimSpeedLo"), m.climbSidleAnimSpeedLo);
    Read(elem, AnimHash("ClimbSidleAnimSpeedHi"), m.climbSidleAnimSpeedHi);
    Read(elem, AnimHash("SuperSpirePowerMaxDefault"), m.superSpirePowerMaxDefault);
    Read(elem, AnimHash("AimDodgeCooldownTime"), m.aimDodgeCooldownTime);

    float* jumpPowers[14] = {
        &m.climbJumpPowerMaxRail,  &m.climbJumpPowerMaxPoint,   &m.climbJumpPowerMaxPole,
        &m.climbJumpPowerMaxChain, &m.climbJumpPowerMaxRope,    &m.climbJumpPowerMaxZipline,
        &m.climbJumpPowerMaxSwing, &m.climbJumpPowerMaxHang,    &m.climbJumpPowerMaxGrind,
        &m.climbJumpPowerMaxSpring, &m.climbJumpPowerMaxSidle,  &m.climbJumpPowerMaxTrack,
        &m.climbJumpPowerMaxVehicle, &m.climbJumpPowerMaxStealth,
    };
    for (int i = 0; i < 14; ++i)
        Read(elem, kClimbJumpPowerAttrs[i], *jumpPowers[i]);
}

// "Damage": the damage scalars (all but the poison duration).
// NOTE: the attribute names are not known.
void ParseDamage(const XmlElement* elem, DamageSettings& d)
{
    Read(elem, 0x2292672Du, d.impactScalarDyn);
    Read(elem, 0x068C9F24u, d.impactScalarKey);
    Read(elem, ape::NameHash("MeleeScalar"), d.melee);
    Read(elem, ape::NameHash("BlastScalar"), d.blast);
    Read(elem, 0x8B35FB41u, d.environment);
    Read(elem, 0x60DF3677u, d.environmentFire);
    Read(elem, 0x59FD719Eu, d.environmentElectric);
    Read(elem, ape::NameHash("ProjScalar"), d.projectile);
    Read(elem, 0x2BE4D623u, d.projectileReflect);
    Read(elem, 0x1F8FD8A6u, d.projectileRandomReflect);
    Read(elem, 0xBF21B013u, d.projectileAngle);
    Read(elem, 0x8EFB8D09u, d.projectileVelScalar);
}

// "DefaultCam": the default camera settings; "HeadingInterp" children give
// the heading blend speeds.
void ParseDefaultCam(XmlElement* elem, camera::CameraSettings& c)
{
    Read(elem, AnimHash("Interp"), c.interp);
    Read(elem, AnimHash("FOV"), c.fov);
    Read(elem, AnimHash("PosAdjust"), c.posAdjust);
    Read(elem, ape::NameHash("posAdjustTime"), c.posAdjustTime);  // NOTE: attribute name unknown
    Read(elem, AnimHash("GimbalRadius"), c.gimbalRadius);
    Read(elem, AnimHash("AngleHome"), c.angleHome);
    Read(elem, AnimHash("AngleMin"), c.angleMin);
    Read(elem, AnimHash("AngleMax"), c.angleMax);
    Read(elem, AnimHash("LookAheadXZ"), c.lookAheadXZ);
    Read(elem, AnimHash("LookAheadY"), c.lookAheadY);
    Read(elem, 0x057EB549u, c.targetYMinSoft);   // NOTE: attribute names unknown
    Read(elem, 0x057E9877u, c.targetYMaxSoft);
    Read(elem, AnimHash("HorzInputRotScalar"), c.horzInputRotScalar);
    Read(elem, AnimHash("LookAtXZInterp"), c.lookAtXZInterp);
    Read(elem, AnimHash("LookAtYUpInterp"), c.lookAtYUpInterp);
    Read(elem, AnimHash("LookAtYDownInterp"), c.lookAtYDownInterp);
    Read(elem, AnimHash("VertInputRotScalar"), c.vertInputRotScalar);
    Read(elem, AnimHash("VertInputRotVelInterp"), c.vertInputRotVelInterp);
    Read(elem, AnimHash("ColRadius"), c.colRadius);
    Read(elem, AnimHash("LookAheadVelMode"), c.lookAheadVelMode);

    for (XmlElement* child = elem->FirstChildElement(); child; child = child->NextSiblingElement()) {
        if (!child->IsValid() || child->GetNameHash() != kElem_HeadingInterp)
            continue;
        Read(child, AnimHash("LowSpeedInterp"), c.headingLowSpeedInterp);
        Read(child, AnimHash("HighSpeedInterp"), c.headingHighSpeedInterp);
        Read(child, AnimHash("LowSpeed"), c.headingLowSpeed);
        Read(child, AnimHash("HighSpeed"), c.headingHighSpeed);
    }
}

// "FollowCam": the Camera.Follow values.
void ParseFollowCam(const XmlElement* elem, SettingsBlockB14120& f)
{
    Read(elem, AnimHash("StepTimeMax"), f.stepTimeMax);
    Read(elem, AnimHash("FOV"), f.fOV);
    Read(elem, AnimHash("OffsetZ"), f.offsetZ);
    Read(elem, AnimHash("OffsetY"), f.offsetY);
    Read(elem, AnimHash("NearClip"), f.nearClip);
    Read(elem, AnimHash("ColRadius"), f.colRadius);
    Read(elem, AnimHash("ColFractHS"), f.colFractHS);
    Read(elem, AnimHash("ColInterp"), f.colInterp);
    Read(elem, AnimHash("ColConeMin"), f.colConeMin);
    Read(elem, AnimHash("ColMomentMax"), f.colMomentMax);
    Read(elem, AnimHash("ColRetract"), f.colRetract);
    Read(elem, AnimHash("Spring"), f.spring);
    Read(elem, AnimHash("Damping"), f.damping);
    Read(elem, AnimHash("SpringEnd"), f.springEnd);
    Read(elem, AnimHash("TargetXZ"), f.targetXZ);
    Read(elem, AnimHash("TargetYUp"), f.targetYUp);
    Read(elem, AnimHash("TargetYDown"), f.targetYDown);
    // NOTE: the four TargetY limits use attribute names that are not known.
    Read(elem, 0x057EB549u, f.targetYMinSoft);
    Read(elem, 0x057E9877u, f.targetYMaxSoft);
    Read(elem, 0x057EB53Eu, f.targetYMinHard);
    Read(elem, 0x057E986Cu, f.targetYMaxHard);
    Read(elem, AnimHash("TargetYMode"), f.targetYMode);
    Read(elem, AnimHash("YShift"), f.yShift);
    Read(elem, AnimHash("LookAheadXZ"), f.lookAheadXZ);
    Read(elem, AnimHash("LookAheadY"), f.lookAheadY);
    Read(elem, AnimHash("RotScalar"), f.rotateScalar);
    Read(elem, AnimHash("RotInterp"), f.rotateInterp);
    Read(elem, AnimHash("GimbalRadius"), f.gimbalRadius);
    Read(elem, AnimHash("GimbalMin"), f.gimbalMin);
    Read(elem, AnimHash("GimbalMax"), f.gimbalMax);
    Read(elem, AnimHash("GimbalShift"), f.gimbalShift);
    Read(elem, AnimHash("GimbalOffsetY"), f.gimbalOffsetY);
    Read(elem, AnimHash("GimbalOffsetZ"), f.gimbalOffsetZ);
    Read(elem, AnimHash("GimbalScalar"), f.gimbalScalar);
    Read(elem, AnimHash("GimbalInterpV"), f.gimbalInterpV);
    Read(elem, AnimHash("GimbalInterpD"), f.gimbalInterpD);
    Read(elem, AnimHash("GimbalInterpReturn"), f.gimbalInterpReturn);
    Read(elem, AnimHash("GimbalReturn"), f.gimbalReturn);
}

// "ShoulderCam": the over-the-shoulder camera.
void ParseShoulderCam(const XmlElement* elem, camera::ShoulderSettings& s)
{
    Read(elem, AnimHash("Offset"), s.offset);
    Read(elem, AnimHash("ColOffset"), s.colOffset);
    Read(elem, AnimHash("FOV"), s.fov);
}

// "Disguise": the disguise values and up to four HUD prompts.
void ParseDisguise(XmlElement* elem, DisguiseSettingsBlock& d)
{
    Read(elem, AnimHash("ExpirationRate"), d.disguiseExpirationRate);
    Read(elem, 0x9B5B959Bu, d.names[0]);   // NOTE: attribute names unknown
    Read(elem, 0xA0406394u, d.names[1]);
    Read(elem, 0xB2E545F5u, d.names[2]);
    Read(elem, 0x434E626Eu, d.names[3]);
    Read(elem, 0x94F099D7u, d.trackToggle);
    Read(elem, AnimHash("DisguiseEpisode"), d.episode);

    XmlElement* hud = elem->FirstChildElement(kElem_Hud);
    if (!hud)
        return;
    uint32_t count = 0;
    for (XmlElement* obj = hud->FirstChildElement(kElem_HudObj); obj; obj = obj->NextSiblingElement(kElem_HudObj))
        ++count;
    if (count == 0)
        return;
    d.hudPromptCount = count < 4 ? count : 4;

    uint32_t index = 0;
    for (XmlElement* obj = hud->FirstChildElement(kElem_HudObj); obj && index < d.hudPromptCount;
         obj = obj->NextSiblingElement(kElem_HudObj), ++index) {
        DisguiseSettingsBlock::HudPrompt& prompt = d.hudPrompts[index];
        Read(obj, kAttr_Name, prompt.hudName);
        Read(obj, AnimHash("DisplayTime"), prompt.time);
        Read(obj, AnimHash("Display"), prompt.fromStart);
        if (const char* text = obj->GetString("string"))
            ape::StrNCopy(prompt.text, text, 0x20);
    }
}

// "Abilities": one boolean per ability, defaulting to whether the ability
// is known from the start.
void ParseAbilities(const XmlElement* elem, uint32_t bits[4])
{
    for (int i = 0; i < kAbilityCount; ++i) {
        bool on = false;
        elem->GetBool(AbilityHash(i), &on, AbilityKnownByDefault(i));
        const uint32_t mask = 1u << (i & 31);
        if (on)
            bits[i >> 5] |= mask;
        else
            bits[i >> 5] &= ~mask;
    }
}

} // namespace

// -- description ------------------------------------------------------------------------

// @func 0x00119FF0 CharacterDefDesc::CharacterDefDesc
// @func 0x0011A42C CharacterDefDesc::CharacterDefDesc (forwarding copy)
CharacterDefDesc::CharacterDefDesc(const EntityDefDesc& loader)
    : ScriptedEntityDefDesc(kDefClass_Scripted | kDefClass_Character, loader)
{
    damageFlags = 0x8200;
    for (int i = 0; i < 5; ++i)
        stageHealth[i] = float(((damageFlags >> 4) & 0xF) - i);

    collectFreezeScreen = objects::g_characterCollectFreezeScreen.Get();
    collectCamAnim = objects::g_characterCollectCameraAnim.Get();
    itemAttachPart = objects::g_characterItemAttachDefaultPart.Get();
    itemAttachOffset = TuningVector(objects::g_characterItemAttachDefaultOffset);
    itemAttachRotation = TuningVector(objects::g_characterItemAttachDefaultRotation);
    treasurePart = objects::g_characterTreasureApproachPart.Get();
    treasureOffset = TuningVector(objects::g_characterTreasureApproachOffset);
    treasureRotation = TuningVector(objects::g_characterTreasureApproachRot);
}

// @func 0x0011A5CC CharacterDefDesc::~CharacterDefDesc
CharacterDefDesc::~CharacterDefDesc()
{
    if (playerName)
        ape::FreeIfNotNull(playerName);
}

void CharacterDefDesc::SetPlayerName(const char* text)
{
    if (playerName) {
        ape::FreeIfNotNull(playerName);
        playerName = nullptr;
    }
    playerNameSize = 0;
    if (!text)
        return;
    playerNameSize = uint32_t(ape::StrLen(text) + 1);
    playerName = static_cast<char*>(ape::Malloc(playerNameSize));
    ape::StrNCopy(playerName, text, playerNameSize);
}

// @func 0x0011BD90 CharacterDefDesc::Parse
void CharacterDefDesc::Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                             const EntityDef* parent, MoveSettingsBlock* moveBlock, DamageSettings* damageBlock,
                             CameraSettingsBlock* cameraBlock, SettingsBlockB14120* followBlock,
                             ShoulderSettingsBlock* shoulderBlock, DisguiseSettingsBlock* disguiseBlock)
{
    ScriptedEntityDefDesc::Parse(root, elem, loader, parent);

    // Defaults: those of a fresh description, or the parent character's.
    // (A parent of another class only drew a warning, stripped here.)
    CharacterDefDesc defaults(loader);
    const CharacterDef* from =
        (parent && parent->IsClass(kDefClass_Character)) ? static_cast<const CharacterDef*>(parent) : nullptr;
    if (from) {
        defaults.characterName = from->characterName;
        for (int i = 0; i < 4; ++i)
            defaults.abilityBits[i] = from->abilityBits[i];
        defaults.footstepSound = from->footstepSound;
        defaults.pitchedFootstepSound = from->pitchedFootstepSound;
        defaults.SetPlayerName(from->playerName);
        defaults.aimArcName = from->aimArcName;
        defaults.aimEndName = from->aimEndName;
        defaults.collectFreezeScreen = from->collectFreezeScreen;
        defaults.collectCamAnim = from->collectCamAnim;
        defaults.itemAttachPart = from->itemAttachPart;
        defaults.itemAttachOffset = from->itemAttachOffset;
        defaults.itemAttachRotation = from->itemAttachRotation;
        defaults.treasurePart = from->treasurePart;
        defaults.treasureOffset = from->treasureOffset;
        defaults.treasureRotation = from->treasureAngles;
        defaults.powerRecharge = from->powerRecharge;
    }

    elem->GetHash(AnimHash("type"), &characterName, defaults.characterName);
    animPrefix = defaults.animPrefix;
    if (const char* prefix = elem->GetString("animPrefix"))
        animPrefix = prefix;
    if (!animPrefix || !*animPrefix)
        animPrefix = name;

    team = defaults.team;
    uint32_t teamName = 0;
    if (elem->GetHash(AnimHash("Team"), &teamName, 0) == ape::xml::kQuery_Ok) {
        for (uint32_t i = 0; i < 4; ++i) {
            if (kTeamNames[i] == teamName) {
                team = i;
                break;
            }
        }
        // (An unknown team only drew a warning.)
    }

    // The blocks: the parent's values, then the child element's overrides.
    if (from)
        *moveBlock = from->move;
    if (XmlElement* child = elem->FirstChildElement(kElem_Movement))
        ParseMovement(child, *moveBlock);
    move = moveBlock;

    if (from)
        *damageBlock = from->damage;
    if (XmlElement* child = elem->FirstChildElement(kElem_Damage))
        ParseDamage(child, *damageBlock);
    damage = damageBlock;

    if (from)
        cameraBlock->settings = from->cameraBlock.settings;
    if (XmlElement* child = elem->FirstChildElement(kElem_DefaultCam))
        ParseDefaultCam(child, cameraBlock->settings);
    camera = cameraBlock;

    if (from)
        *followBlock = from->followBlock;
    if (XmlElement* child = elem->FirstChildElement(kElem_FollowCam))
        ParseFollowCam(child, *followBlock);
    follow = followBlock;

    if (from)
        shoulderBlock->settings = from->shoulder.settings;
    if (XmlElement* child = elem->FirstChildElement(kElem_ShoulderCam))
        ParseShoulderCam(child, shoulderBlock->settings);
    shoulder = shoulderBlock;

    if (from)
        *disguiseBlock = from->disguise;
    if (XmlElement* child = elem->FirstChildElement(kElem_Disguise))
        ParseDisguise(child, *disguiseBlock);
    disguise = disguiseBlock;

    if (XmlElement* child = elem->FirstChildElement(kElem_Abilities))
        ParseAbilities(child, abilityBits);

    elem->GetHash(AnimHash("FootstepSound"), &footstepSound, defaults.footstepSound);
    elem->GetHash(0xC1BC1681u, &pitchedFootstepSound, defaults.pitchedFootstepSound);   // NOTE: name unknown
    ape::xml::Color8 color(defaults.outlineColor[0], defaults.outlineColor[1], defaults.outlineColor[2],
                           defaults.outlineColor[3]);
    elem->GetColor(AnimHash("OutlineColor"), &color, &color);
    outlineColor[0] = color.r;
    outlineColor[1] = color.g;
    outlineColor[2] = color.b;
    outlineColor[3] = color.a;
    elem->GetBool(0x69DAD22Au, &forwardRootMotion, defaults.forwardRootMotion);   // NOTE: name unknown

    if (const char* text = elem->GetString("playerName"))
        SetPlayerName(text);
    else if (defaults.playerName && defaults.playerNameSize)
        SetPlayerName(defaults.playerName);

    elem->GetHash(AnimHash("AimArcObjName"), &aimArcName, defaults.aimArcName);
    elem->GetHash(AnimHash("AimEndObjName"), &aimEndName, defaults.aimEndName);

    // Up to four linked definitions by name.
    if (XmlElement* list = elem->FirstChildElement(kElem_LinkedList)) {
        uint32_t index = 0;
        for (XmlElement* entry = list->FirstChildElement(kElem_LinkedEntry); entry && index < 4;
             entry = entry->NextSiblingElement(kElem_LinkedEntry)) {
            uint32_t linked = 0;
            entry->GetHash(kAttr_Name, &linked, 0);
            linkedNames[index++] = linked;
        }
    }

    elem->GetBool(0xF5BB8312u, &allowPlayerInteraction, defaults.allowPlayerInteraction);   // NOTE: name unknown
    const ape::Vec3 noOffset = defaults.targetingOffset;
    elem->GetVec3(AnimHash("TargetingOffset"), &targetingOffset.x, &noOffset.x);
    elem->GetHash(AnimHash("CollectFreezeScreen"), &collectFreezeScreen, defaults.collectFreezeScreen);
    elem->GetHash(AnimHash("CollectCamAnim"), &collectCamAnim, defaults.collectCamAnim);
    // NOTE: the item attach point's attribute names are not known.
    elem->GetHash(0xA29CDE95u, &itemAttachPart, defaults.itemAttachPart);
    elem->GetVec3(0x6D6BBAB5u, &itemAttachOffset.x, &defaults.itemAttachOffset.x);
    elem->GetVec3(0x811DDED5u, &itemAttachRotation.x, &defaults.itemAttachRotation.x);
    itemAttachRotation = Scaled(itemAttachRotation, kDegToRad);
    elem->GetHash(AnimHash("TreasureApproachPart"), &treasurePart, defaults.treasurePart);
    elem->GetVec3(AnimHash("TreasureApproachOffset"), &treasureOffset.x, &defaults.treasureOffset.x);
    elem->GetVec3(AnimHash("TreasureApproachRot"), &treasureRotation.x, &defaults.treasureRotation.x);
    treasureRotation = Scaled(treasureRotation, kDegToRad);
    elem->GetFloat(AnimHash("PowerRechargeRate"), &powerRecharge, defaults.powerRecharge);
    elem->GetHash(AnimHash("AnimSetCarry"), &animSetCarry, defaults.animSetCarry);
    elem->GetHash(AnimHash("AnimSetCombat"), &animSetCombat, defaults.animSetCombat);
    elem->GetHash(AnimHash("AnimSetIdle"), &animSetIdle, defaults.animSetIdle);
    elem->GetHash(AnimHash("AnimSetShoot"), &animSetShoot, defaults.animSetShoot);
    elem->GetHash(AnimHash("AnimSetSneak"), &animSetSneak, defaults.animSetSneak);
}

// -- definition --------------------------------------------------------------------------

// @func 0x0011A608 CharacterDef::CharacterDef
// @func 0x0011BBA4 CharacterDef::CharacterDef (thunk)
CharacterDef::CharacterDef(const CharacterDefDesc& desc) : ScriptedEntityDef(desc)
{
    move.LoadDefaults();
    damage.LoadDefaults();
    disguise.LoadDefaults();
    cameraBlock.settings.Reset();
    cameraBlock.LoadDefaults();
    followBlock.LoadDefaults();
    shoulder.LoadDefaults();

    characterName = desc.characterName;
    flags_E4 = desc.team;
    footstepSound = desc.footstepSound;
    pitchedFootstepSound = desc.pitchedFootstepSound;
    for (int i = 0; i < 4; ++i)
        tint[i] = desc.outlineColor[i];
    aimOffset = desc.targetingOffset;
    playerNameSize = desc.playerNameSize;
    aimArcName = desc.aimArcName;
    aimEndName = desc.aimEndName;
    forwardRootMotion = desc.forwardRootMotion;
    allowPlayerInteraction = desc.allowPlayerInteraction;
    collectFreezeScreen = desc.collectFreezeScreen;
    collectCamAnim = desc.collectCamAnim;
    itemAttachPart = desc.itemAttachPart;
    itemAttachOffset = desc.itemAttachOffset;
    itemAttachRotation = desc.itemAttachRotation;
    treasurePart = desc.treasurePart;
    treasureOffset = desc.treasureOffset;
    treasureAngles = desc.treasureRotation;
    powerRecharge = desc.powerRecharge;
    ape::StrNCopy(animPrefix, desc.animPrefix, sizeof animPrefix - 1);

    if (desc.move)
        move = *desc.move;
    if (desc.damage)
        damage = *desc.damage;
    if (desc.disguise)
        disguise = *desc.disguise;
    if (desc.camera)
        cameraBlock.settings = desc.camera->settings;
    if (desc.follow)
        followBlock = *desc.follow;
    if (desc.shoulder)
        shoulder.settings = desc.shoulder->settings;

    for (int i = 0; i < 4; ++i)
        abilityBits[i] = desc.abilityBits[i];

    // Animation sets left unnamed follow the prefix.
    auto animSet = [this](uint32_t named, const char* suffix) {
        return named ? named : ape::HashNameNoCase(ape::TempFormat(suffix, animPrefix));
    };
    skinModels[0] = animSet(desc.animSetSneak, "%s_Sneak");
    skinModels[1] = animSet(desc.animSetCombat, "%s_Combat");
    skinModels[2] = animSet(desc.animSetIdle, "%s_Idle");
    skinModels[3] = animSet(desc.animSetCarry, "%s_Carry");
    skinModels[4] = animSet(desc.animSetShoot, "%s_Shoot");

    for (int i = 0; i < 4; ++i)
        linkedNames[i] = desc.linkedNames[i];

    if (playerNameSize) {
        playerName = static_cast<char*>(ape::Malloc(playerNameSize));
        ape::StrNCopy(playerName, desc.playerName, playerNameSize);
    }
}

// -- factory -----------------------------------------------------------------------------

// @func 0x0011E2B8 CreateCharacterDef
EntityDef* CreateCharacterDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                              const EntityDef* parent)
{
    CharacterDefDesc desc(loader);
    desc.geomName = loader.geomName;
    desc.templateName = loader.templateName;

    // The blocks the description points at, loaded from the tuning.
    MoveSettingsBlock moveBlock;
    moveBlock.LoadDefaults();
    DamageSettings damageBlock;
    damageBlock.LoadDefaults();
    CameraSettingsBlock cameraBlock;
    cameraBlock.settings.Reset();
    cameraBlock.LoadDefaults();
    SettingsBlockB14120 followBlock;
    followBlock.LoadDefaults();
    ShoulderSettingsBlock shoulderBlock;
    shoulderBlock.LoadDefaults();
    DisguiseSettingsBlock disguiseBlock;
    disguiseBlock.LoadDefaults();

    desc.Parse(root, elem, loader, parent, &moveBlock, &damageBlock, &cameraBlock, &followBlock, &shoulderBlock,
               &disguiseBlock);
    return new CharacterDef(desc);
}

} // namespace entity
} // namespace sly
