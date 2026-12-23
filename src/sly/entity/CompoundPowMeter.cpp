// openTIT - CompoundEntity (Bentley) bombs (0x0016B5F0) and POW meter
// refresh (0x0016BA60; see PropEntities.h).
#include "sly/entity/PropEntities.h"
#include "ape/core/ApeString.h"
#include "sly/entity/EntityHooks.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/world/ApeObj.h"
#include "sly/game/SlyGame.h"
#include "sly/entity/AlterEgoBentley.h"
#include "sly/objects/CharacterMoveTuning.h"
#include "sly/gameplay/Minigame.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMeter.h"

namespace sly {
namespace entity {

namespace {
// The POW scripts per part level (table 0x00F6495C: 0x1F247ABD and on).
constexpr uint32_t kPowScriptBase = ape::NameHash("BenRamboPM_LevelUp00");

void PlayPowScript(uint32_t level)
{
    if (ape::ApeAnimScriptInstance* script = ape::ApeAnimScriptInstance::Create(kPowScriptBase + level)) {
        script->Update(1.0f / 60.0f);
        script->SetRemoveWhenFinished(true);
    }
}
// Bomb icon instances of the HUD, three per player row.
constexpr uint32_t kBombIcons[2][3] = {
    {ape::NameHash("STATIC_BenRamboHMMissileA"), ape::NameHash("STATIC_BenRamboHMMissileB"), ape::NameHash("STATIC_BenRamboHMMissileC")},
    {ape::NameHash("STATIC_BenRamboHMMissileA2P"), ape::NameHash("STATIC_BenRamboHMMissileB2P"), 0x894F8651u},
};
} // namespace

// @func 0x001753C0 CompoundEntity::SetPower
void CompoundEntity::SetPower(uint32_t pips)
{
    constexpr uint32_t kMaxLevel = 10;
    constexpr uint32_t kScript_LevelUpPlayer1 = ape::NameHash("BenRamboPM_LevelUp");  // NOTE: script names unknown
    constexpr uint32_t kScript_LevelUpPlayer2 = ape::NameHash("BenRamboPMBlue_LevelUp");
    constexpr float kPulseFrequency = 4.0f;
    auto* meter = static_cast<hud::HudPowMeter*>(hud::Hud().powMeter);

    // Pips [gainFrom, gainTo) are new this call.
    const bool gained = pips > powPips;
    uint32_t gainFrom = gained ? powPips : 0;
    uint32_t gainTo = gained ? pips : 0;
    powPips = pips;

    if (powPips >= pipsPerLevel || objects::g_alterEgoLevelUpCheat) {
        if (meter) {
            if (partLevel + 1 < kMaxLevel)
                meter->PlayIntroScript();
            ++partLevel;
            if (gameplay::Minigame* minigame = g_game->minigame) {
                // NOTE: marks that the Bentley levelled up in this minigame.
                if (minigame->flags1C & 0x20u)
                    minigame->field_105 = 1;
            }
            if (partLevel > kMaxLevel) {
                partLevel = kMaxLevel;
            } else {
                RefreshPowMeter();
                hud::PlayGlobalScriptWithLevel(playerIndex == 0 ? kScript_LevelUpPlayer1 : kScript_LevelUpPlayer2,
                                               int32_t(partLevel));
            }
        }
        const bool maxed = partLevel >= kMaxLevel;
        if (!objects::g_alterEgoLevelUpCheat && !maxed)
            powPips -= pipsPerLevel;
        else if (!maxed)
            powPips = 0;
        parts[partLevel]->Enter(this);
        gainFrom = 0;
        gainTo = powPips;
        if (meter)
            meter->PlayPipScript(int(pipsPerLevel) - 1);
        RefreshPowMeter();
    }

    if (meter) {
        if (partLevel >= kMaxLevel) {
            for (int i = 0; i < 6; ++i)
                meter->PlayPipScript(i);
        } else if (powPips == 0) {
            meter->PlayIntroScript();
        } else {
            for (uint32_t i = gainFrom; i < gainTo; ++i)
                meter->PlayPipScript(int(i));
        }
    }
    if (gained) {
        pulseBase = pulseScale;
        pulseTimer = pulseTime;
        pulseFrequency = kPulseFrequency;
    }
    if (meter)
        meter->SetPipCount(partLevel == kMaxLevel ? 5 : int(powPips));
}

// @func 0x0016BA60 CompoundEntity::RefreshPowMeter
void CompoundEntity::RefreshPowMeter()
{
    hud::HudObject* meter = hud::Hud().powMeter;
    if (!meter)
        return;
    if (!meter->object || !meter->object->IsVisible()) {
        meter->SetActive(true);
        PlayPowScript(partLevel);
        meter->SetActive(false);
    } else {
        PlayPowScript(partLevel);
        static_cast<hud::HudPowMeter*>(meter)->SetPipCount(powPips);
    }
    if (g_game && g_game->menu != 0)
        meter->SetActive(false);
}

} // namespace entity
} // namespace sly

#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kScript_LevelChanged = ape::NameHash("AlterEgo_LevelMusic");  // NOTE: script names unknown
constexpr uint32_t kScript_LevelUp = ape::NameHash("AlterEgo_LevelSounds");
constexpr uint32_t kScript_LevelDown = ape::NameHash("AlterEgo_LevelDown");
constexpr uint32_t kVar_Level = ape::NameHash("Level");
constexpr uint32_t kVar_OldLevel = ape::NameHash("lastLevel");
constexpr uint32_t kVar_Forced = ape::NameHash("PlaySound");
constexpr uint32_t kGoal_ForcesTopLevel = 0x0978863Cu;
constexpr int32_t kTopLevel = 11;

void SetIntVar(ape::ApeAnimScriptInstance* script, uint32_t name, int32_t value)
{
    ape::ApeAnimScriptVar* var = script->FindVar(name);
    if (var && var->GetType() == ape::AnimScriptVarType::Int)
        static_cast<ape::ApeAnimScriptIntVar*>(var)->SetInt(value);
}

// Starts a HUD script with its level variable and runs its first step.
void RunLevelScript(uint32_t scriptName, int32_t level)
{
    ape::ApeAnimScriptInstance* script = ape::ApeAnimScriptInstance::Create(scriptName);
    if (!script)
        return;
    script->SetRemoveWhenFinished(true);
    SetIntVar(script, kVar_Level, level);
    script->Update(1.0f / 60.0f);
}
} // namespace

// @func 0x0016B248 CompoundEntity::ShowLevel
void CompoundEntity::ShowLevel(int32_t level, bool force)
{
    int32_t shown = level;
    const game::JobManager* jobs = game::GetJobManager();
    if (jobs && jobs->trackedGoal && jobs->trackedGoal->nameHash == kGoal_ForcesTopLevel)
        shown = kTopLevel;
    if (shown != hudLevel || force) {
        if (ape::ApeAnimScriptInstance* script = ape::ApeAnimScriptInstance::Create(kScript_LevelChanged)) {
            script->SetRemoveWhenFinished(true);
            SetIntVar(script, kVar_Level, shown);
            SetIntVar(script, kVar_OldLevel, hudLevel);
            if (force)
                SetIntVar(script, kVar_Forced, 1);
            script->Update(1.0f / 60.0f);
        }
        hudLevel = shown;
    }
    if (level > lastLevel)
        RunLevelScript(kScript_LevelUp, level);
    else if (level < lastLevel)
        RunLevelScript(kScript_LevelDown, level);
    lastLevel = level;
}

// @func 0x0016B5F0 CompoundEntity::SetBombs
void CompoundEntity::SetBombs(uint32_t count)
{
    bombs = count > 3 ? 3 : count;
    for (const auto& row : kBombIcons) {
        for (uint32_t i = 0; i < 3; ++i) {
            ape::world::ApeObj* icon = ape::world::FindInstance(row[i], 0);
            if (!icon)
                continue;
            // NOTE: tested against the requested count, before clamping.
            ape::world::ApeObj* parent = icon->GetParent();
            const bool shown = count >= i + 1 && (!parent || parent->IsVisible());
            icon->SetVisible(shown, false);
        }
    }
    if (IsSinglePlayerMode())
        return;
    if (auto* other = static_cast<CompoundEntity*>(PlayerEntity(1 - playerIndex)))
        other->bombs = bombs;
}

} // namespace entity
} // namespace sly
