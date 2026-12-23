// openTIT - Character abilities (see Abilities.h).
#include "sly/entity/Abilities.h"
#include "ape/core/ApeString.h"

namespace sly {
namespace entity {

namespace {

// Ability table (0x00AC9A18) merged with the control masks (0x00ACA980).
const AbilityInfo kAbilities[kAbilityCount] = {
    { "Turn", ape::NameHash("Turn"), 0x00000A00u, 3.5f, "", "", 0x01000000u, 0x00000000u },
    { "Walk", ape::NameHash("Walk"), 0x00000A00u, 3.5f, "", "", 0x01000000u, 0x00000000u },
    { "Run", 0x00013E6Bu, 0x00000A00u, 3.5f, "", "", 0x01000000u, 0x00000000u },
    { "Jump", ape::NameHash("Jump"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "Sprint", ape::NameHash("Sprint"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "DoubleJump", ape::NameHash("DoubleJump"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "TripleJump", ape::NameHash("TripleJump"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "SuperJump", ape::NameHash("SuperJump"), 0x00010A00u, 3.5f, "$BUTTON_RTRIG2 $UPGRADE_S_SUPERJUMP_TITLE", "$BUTTON_X $UPGRADE_S_SUPERJUMP_TITLE", 0x00000000u, 0x00000000u },
    { "Glide", ape::NameHash("Glide"), 0x00011400u, 3.5f, "$BUTTON_RTRIG1 $STR_PARAGLIDER", "$BUTTON_RTRIG1 $STR_MAGICCARPET", 0x00000000u, 0x00000000u },
    { "Hover", ape::NameHash("Hover"), 0x01011400u, 3.5f, "$BUTTON_X $STR_HOVER", "", 0x00000000u, 0x00000000u },
    { "AirSprint", ape::NameHash("AirSprint"), 0x01010A00u, 3.5f, "$BUTTON_RTRIG1 $UPGRADE_B_SPRINT_AIR_TITLE", "", 0x00000000u, 0x00000000u },
    { "CarrySprint", ape::NameHash("CarrySprint"), 0x00010A00u, 3.5f, "$BUTTON_RTRIG1 $STR_CARRYSPRINT", "", 0x00000000u, 0x00000000u },
    { "QuietSprint", ape::NameHash("QuietSprint"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "Sneak", ape::NameHash("Sneak"), 0x00000A00u, 3.5f, "", "", 0x01000000u, 0x00000000u },
    { "Skid", ape::NameHash("Skid"), 0x00000A00u, 3.5f, "", "", 0x01000000u, 0x00000000u },
    { "Combat", ape::NameHash("Combat"), 0x00000A00u, 3.5f, "", "", 0x01000000u, 0x00000000u },
    { "CombatStrafe", ape::NameHash("CombatStrafe"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "ClimbRail", ape::NameHash("ClimbRail"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000044u },
    { "ClimbPoint", ape::NameHash("ClimbPoint"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000008u },
    { "ClimbPole", ape::NameHash("ClimbPole"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000010u },
    { "ClimbChain", ape::NameHash("ClimbChain"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000020u },
    { "ClimbZipline", ape::NameHash("ClimbZipline"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000080u },
    { "ClimbSwing", ape::NameHash("ClimbSwing"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000100u },
    { "ClimbHang", ape::NameHash("ClimbHang"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000200u },
    { "ClimbGrind", ape::NameHash("ClimbGrind"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00002400u },
    { "ClimbSpring", ape::NameHash("ClimbSpring"), 0x00000A00u, 3.5f, "$LSTICK_UD_ANIM $STR_PULLDOWN", "$BUTTON_X $STR_SPRING", 0x00000000u, 0x00000800u },
    { "ClimbSidle", ape::NameHash("ClimbSidle"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00001000u },
    { "ClimbVehicle", ape::NameHash("ClimbVehicle"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00004000u },
    { "ClimbStealth", ape::NameHash("ClimbStealth"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00008000u },
    { "SuperRail", ape::NameHash("SuperRail"), 0x00020A00u, 3.5f, "$BUTTON_RTRIG1 $UPGRADE_S_RAILRUN_SPRINT_TITLE", "", 0x00000000u, 0x00000044u },
    { "SuperPoint", ape::NameHash("SuperPoint"), 0x00020A00u, 3.5f, "$BUTTON_R2_ANIM $JAPAN_RIOICHI_SPECIAL01", "$JAPAN_RIOICHI_SPECIAL02", 0x00000000u, 0x00000000u },
    { "SuperPole", ape::NameHash("SuperPole"), 0x00020A00u, 3.5f, "$BUTTON_RTRIG2 $STR_COBRA_CHARGE", "$LSTICK_UD_ANIM $STR_COBRA_CLIMB", 0x00000000u, 0x00000000u },
    { "SuperGrind", ape::NameHash("SuperGrind"), 0x00020A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "SuperSpring", ape::NameHash("SuperSpring"), 0x0002FF00u, 999999.0f, "$BUTTON_RTRIG2 $STR_CHARGE", "$BUTTON_X $STR_CATAPULT", 0x00000000u, 0x00000000u },
    { "SuperTrack", ape::NameHash("SuperTrack"), 0x00020A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "SpringJump", ape::NameHash("SpringJump"), 0x00020A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "ClimbAttack", ape::NameHash("ClimbAttack"), 0x00000A00u, 3.5f, "", "", 0x01000000u, 0x00000000u },
    { "Detach", ape::NameHash("Detach"), 0x0000FF00u, 999999.0f, "$BUTTON_TRIANGLE $STR_DISCONNECT", "", 0x00000000u, 0x00000000u },
    { "EdgeGrab", ape::NameHash("EdgeGrab"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "EdgePeer", ape::NameHash("EdgePeer"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "LedgePerch", ape::NameHash("LedgePerch"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CrawlView", ape::NameHash("CrawlView"), 0x0000FF00u, 3.5f, "", "", 0x00000000u, 0x00010000u },
    { "Crawl", ape::NameHash("Crawl"), 0x00010A00u, 3.5f, "$BUTTON_CIRCLE $STR_CRAWL", "$LSTICK_CIRCLE_ANIM $STR_MOVE", 0x00000000u, 0x00010000u },
    { "Disguise", ape::NameHash("Disguise"), 0x0000FF00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "Interact", ape::NameHash("Interact"), 0x0001FF00u, 3.5f, "$STR_PRESS_INTERACTBUTTON_TO_ACTIVATE", "", 0x01000000u, 0x00000000u },
    { "InteractTreasure", ape::NameHash("InteractTreasure"), 0x0001FF00u, 3.5f, "$STR_PRESS_INTERACTBUTTON_TO_ACTIVATE", "", 0x00000000u, 0x00000000u },
    { "Pickpocket", ape::NameHash("Pickpocket"), 0x00010A00u, 3.5f, "$BUTTON_CIRCLE $STR_PICKPOCKET", "$BUTTON_CIRCLE $STR_PICKPOCKET", 0x00000000u, 0x00000000u },
    { "PickpocketMoving", ape::NameHash("PickpocketMoving"), 0x00010A00u, 3.5f, "$BUTTON_CIRCLE $UPGRADE_B_PICKPOCKET_MOVING_TITLE", "", 0x00000000u, 0x00000000u },
    { "Carry", ape::NameHash("Carry"), 0x00010A00u, 3.5f, "$STR_STOMP", "", 0x00000000u, 0x00000000u },
    { "CarryThrowAim", ape::NameHash("CarryThrowAim"), 0x00010A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CarryThrow", ape::NameHash("CarryThrow"), 0x00010A00u, 3.5f, "$BUTTON_SQUARE $STR_THROW", "", 0x00000000u, 0x00000000u },
    { "CarryShake", ape::NameHash("CarryShake"), 0x00010A00u, 3.5f, "$BUTTON_CIRCLE $STR_SHAKE", "", 0x00000000u, 0x00000000u },
    { "CarrySlam", ape::NameHash("CarrySlam"), 0x00010A00u, 3.5f, "$BUTTON_TRIANGLE $STR_SLAM", "", 0x00000000u, 0x00000000u },
    { "LootyShake", ape::NameHash("LootyShake"), 0x00020A00u, 3.5f, "$BUTTON_CIRCLE $STR_SHAKE", "", 0x00000000u, 0x00000000u },
    { "Binocucom", ape::NameHash("Binocucom"), 0x00000A00u, 3.5f, "$BUTTON_LSTICK $STR_BINOCUCOM", "", 0x00000000u, 0x00000000u },
    { "BinocShoot", ape::NameHash("BinocShoot"), 0x00010A00u, 3.5f, "$BUTTON_RTRIG1 $STR_SHOOT", "", 0x00000000u, 0x00000000u },
    { "Cloak", ape::NameHash("Cloak"), 0x01010A00u, 3.5f, "$BUTTON_RTRIG2 $STR_CLOAK", "", 0x00000000u, 0x00000000u },
    { "SlowTime", ape::NameHash("SlowTime"), 0x01010A00u, 3.5f, "$BUTTON_RTRIG2 $STR_SLOWTIME", "", 0x00000000u, 0x00000000u },
    { "Archery", ape::NameHash("Archery"), 0x00010A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "BombPlant", ape::NameHash("BombPlant"), 0x00010A00u, 3.5f, "$BUTTON_TRIANGLE $STR_BOMB_ARM", "$BUTTON_TRIANGLE_ANIM $STR_BOMB_DROP", 0x00000000u, 0x00000000u },
    { "BombThrow", ape::NameHash("BombThrow"), 0x00010A00u, 3.5f, "$BUTTON_LTRIG1 $STR_BOMB_AIM", "$BUTTON_TRIANGLE $STR_THROW", 0x00000000u, 0x00000000u },
    { "BombTrigger", ape::NameHash("BombTrigger"), 0x00010A00u, 3.5f, "$BUTTON_RTRIG2 $STR_TRIGGER", "", 0x00000000u, 0x00000000u },
    { "WallClimb", ape::NameHash("WallClimb"), 0x0001FF00u, 3.5f, "$BUTTON_X$STR_SIGNPLUS$BUTTON_CIRCLE $STR_WALLATTACH", "", 0x00000000u, 0x00020000u },
    { "WallLeap", ape::NameHash("WallLeap"), 0x00010A00u, 3.5f, "$BUTTON_X $STR_LEAP", "", 0x00000000u, 0x00000000u },
    { "WallSlide", ape::NameHash("WallSlide"), 0x00010A00u, 3.5f, "$BUTTON_RTRIG1 $STR_WALLSLIDE", "", 0x00000000u, 0x00000000u },
    { "WallPound", ape::NameHash("WallPound"), 0x00010A00u, 3.5f, "$BUTTON_SQUARE $STR_WALLPOUND", "", 0x00000000u, 0x00000000u },
    { "ShootAim", ape::NameHash("ShootAim"), 0x00000A00u, 3.5f, "$BUTTON_LTRIG1 $STR_AIM", "$BUTTON_RTRIG1 $STR_SHOOT", 0x00000000u, 0x00000000u },
    { "SuperShot", ape::NameHash("SuperShot"), 0x01010A00u, 3.5f, "$BUTTON_RTRIG2 $STR_AIM", "", 0x00000000u, 0x00000000u },
    { "Ball", ape::NameHash("Ball"), 0x00010A00u, 3.5f, "$BUTTON_RTRIG2 $STR_BALL", "", 0x00000000u, 0x00000000u },
    { "AutoClimb", ape::NameHash("AutoClimb"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "PlayDead", ape::NameHash("PlayDead"), 0x00010A00u, 3.5f, "$BUTTON_RTRIG2 $STR_PLAYDEAD", "", 0x00000000u, 0x00000000u },
    { "Pounce", ape::NameHash("Pounce"), 0x01010A00u, 3.5f, "$BUTTON_X $STR_CYCLONE_POUNCE", "", 0x01000000u, 0x00000000u },
    { "Rewind", ape::NameHash("Rewind"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CustomTakedown", ape::NameHash("CustomTakedown"), 0x00010A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "LoudTakedown", ape::NameHash("LoudTakedown"), 0x00010A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "SprintTurbo1", ape::NameHash("SprintTurbo1"), 0x01010A00u, 3.5f, "$BUTTON_RTRIG1,$BUTTON_RTRIG1 $UPGRADE_B_SPRINT_BURST_01_TITLE", "", 0x00000000u, 0x00000000u },
    { "SprintTurbo2", ape::NameHash("SprintTurbo2"), 0x01010A00u, 3.5f, "$BUTTON_RTRIG1,$BUTTON_RTRIG1 $UPGRADE_B_SPRINT_BURST_02_TITLE", "", 0x00000000u, 0x00000000u },
    { "SprintAttack1", ape::NameHash("SprintAttack1"), 0x01010A00u, 3.5f, "$BUTTON_RTRIG1,$BUTTON_RTRIG1 $STR_SPRINT_ATTACK", "", 0x00000000u, 0x00000000u },
    { "SprintAttack2", ape::NameHash("SprintAttack2"), 0x01010A00u, 3.5f, "$BUTTON_RTRIG1,$BUTTON_RTRIG1 $STR_SPRINT_ATTACK", "", 0x00000000u, 0x00000000u },
    { "SmokeBomb", ape::NameHash("SmokeBomb"), 0x01010A00u, 3.5f, "$BUTTON_LTRIG1 $STR_SMOKEBOMB", "", 0x00000000u, 0x00000000u },
    { "FlashBomb", ape::NameHash("FlashBomb"), 0x01010A00u, 3.5f, "$BUTTON_LTRIG1 $STR_SMOKEBOMB", "", 0x00000000u, 0x00000000u },
    { "SpireAttack", ape::NameHash("SpireAttack"), 0x00010A00u, 3.5f, "$BUTTON_RTRIG1 $UPGRADE_S_PICKPOCKET_SPIRE_TITLE", "", 0x00000000u, 0x00000000u },
    { "GlideAttack", ape::NameHash("GlideAttack"), 0x00010A00u, 3.5f, "$BUTTON_RTRIG1 $STR_GLIDEATTACK", "", 0x00000000u, 0x00000000u },
    { "HoverAttack", ape::NameHash("HoverAttack"), 0x00010A00u, 3.5f, "$BUTTON_X $UPGRADE_B_HOVERPACK_02_TITLE", "", 0x00000000u, 0x00000000u },
    { "FastRecharge", ape::NameHash("FastRecharge"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "Roar", ape::NameHash("Roar"), 0x01010A00u, 3.5f, "$BUTTON_RTRIG2 $STR_ROAR", "", 0x00000000u, 0x00000000u },
    { "ShootingAutoFire", ape::NameHash("ShootingAutoFire"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "ShootingChargeShot", ape::NameHash("ShootingChargeShot"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "ShootingTripleShot", ape::NameHash("ShootingTripleShot"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "ShootingUpgrade1", ape::NameHash("ShootingUpgrade1"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "ShootingUpgrade2", ape::NameHash("ShootingUpgrade2"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp1", ape::NameHash("CombatUp1"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp2", ape::NameHash("CombatUp2"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp3", ape::NameHash("CombatUp3"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp4", ape::NameHash("CombatUp4"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp5", ape::NameHash("CombatUp5"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp6", ape::NameHash("CombatUp6"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp7", ape::NameHash("CombatUp7"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp8", ape::NameHash("CombatUp8"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp9", ape::NameHash("CombatUp9"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp10", ape::NameHash("CombatUp10"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp11", ape::NameHash("CombatUp11"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp12", ape::NameHash("CombatUp12"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp13", ape::NameHash("CombatUp13"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp14", ape::NameHash("CombatUp14"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp15", ape::NameHash("CombatUp15"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
    { "CombatUp16", ape::NameHash("CombatUp16"), 0x00000A00u, 3.5f, "", "", 0x00000000u, 0x00000000u },
};

} // namespace

const AbilityInfo& GetAbility(int index)
{
    return kAbilities[index];
}

// @func 0x001205AC FindAbility
int FindAbility(uint32_t nameHash)
{
    if (nameHash == 0)
        return -1;
    for (int i = 0; i < kAbilityCount; ++i)
        if (kAbilities[i].nameHash == nameHash)
            return i;
    return -1;
}

// @func 0x0012B630 AbilityHash
uint32_t AbilityHash(int index)
{
    return kAbilities[index].nameHash;
}

bool AbilityKnownByDefault(int index)
{
    static constexpr int kKnown[] = {0, 1, 2, 3, 14, 15, 16, 37, 45, 72};
    for (int known : kKnown)
        if (known == index)
            return true;
    return false;
}

// @func 0x0012A71C AbilityControlMask
uint32_t AbilityControlMask(const AbilitySet& set, int moveState)
{
    uint32_t mask = 0;
    for (int i = 0; i < kAbilityCount; ++i)
        if (set.IsUsable(i))
            mask |= kAbilities[i].controlMask;
    if (moveState == 1)
        mask &= ~0x10000u;
    else if (moveState == 7)
        mask &= ~0x20000u;
    return mask;
}

} // namespace entity
} // namespace sly
