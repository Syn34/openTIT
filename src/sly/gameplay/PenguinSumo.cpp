// openTIT - Penguin sumo: the ends of a round (one side pushed out of the
// ring) and the win. NOTE: the penguin's other states (0-11) and the game's
// message handler are not ported yet.
#include "sly/gameplay/MinigameClasses.h"

#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/Entity.h"
#include "sly/game/SlyGame.h"
#include "sly/levels/GameServices.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/gameplay/PenguinMinigames.h"
#include "sly/components/AnimComponent.h"

#include <cstdio>

namespace sly {
namespace gameplay {

namespace {

constexpr uint32_t kHud_SumoCounter = 0x6D7DA1D8u;
constexpr uint32_t kHud_ResultText = 0x35B15B25u;
constexpr uint32_t kScript_SumoEnd = 0x74128921u;
constexpr uint32_t kCutscene_Lost = 0xB2A0FD73u;
constexpr uint32_t kCutscene_Won = 0x6DB32D4Fu;
// Clips of the two sides at the end of a round. NOTE: names guessed from use.
constexpr uint32_t kClip_PushedOut = 0x055E16F9u;
constexpr uint32_t kClip_Cheer = 0x71CDB228u;
// Anim script of the side pushed out: its transform and state.
constexpr uint32_t kVar_Transform = 0x87208BC1u;
constexpr uint32_t kState_Fall = 0xC65270FFu;

void SetCounterText(uint32_t element, int32_t value, uint32_t field)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%d", value);
    if (hud::HudObject* object = hud::Find(element))
        object->SetFieldText(text, field);
}

bool ClipDone(entity::Entity* entity)
{
    components::AnimComponent* anim = penguin::AnimOf(entity);
    return anim && anim->IsDone(0, false);
}

} // namespace

// @func 0x00413DF8 PenguinSumoRecord::StartPenguinOut
void PenguinSumoRecord::StartPenguinOut()
{
    state = kState_PenguinFalling;
    penguin::PlayClip(game->standIn, kClip_Cheer);
    penguin::PlayClip(entity, kClip_PushedOut);
    penguin::SetScriptTransform(entity, kVar_Transform, kState_Fall);
    RunGlobalScript(kScript_SumoEnd);
}

// @func 0x00413970 PenguinSumoRecord::StartPlayerOut
void PenguinSumoRecord::StartPlayerOut()
{
    state = kState_PlayerFalling;
    penguin::PlayClip(game->standIn, kClip_PushedOut);
    penguin::PlayClip(entity, kClip_Cheer);
    penguin::SetScriptTransform(game->standIn, kVar_Transform, kState_Fall);
}

// @func 0x00413804 PenguinSumoRecord::UpdatePlayerFalling
void PenguinSumoRecord::UpdatePlayerFalling()
{
    if (!ClipDone(game->standIn))
        return;
    PenguinSumoMinigame& owner = *game;
    goals::GoalPenguinMontageGame::s_roundLost = true;
    if (owner.inMontage) {
        owner.flags[2] = 1;
        owner.flags[0] = 1;
        return;
    }
    auto* goal = static_cast<goals::Goal*>(owner.owner);
    if (owner.goalFailed || !goal || goal->status == goals::kGoal_Failed || owner.flags[0])
        return;
    g_game->QueueCutscene(kCutscene_Lost, 0, false, nullptr, 0, 0, nullptr, false, false, false);
    owner.flags[0] = 1;
    owner.flags[2] = 1;
    hud::ShowByName(kHud_SumoCounter, false, true, false);
    RunGlobalScript(kScript_SumoEnd);
    owner.resultPending = true;
    owner.goalFailed = true;
}

// @func 0x00413BAC PenguinSumoMinigame::Win
void PenguinSumoMinigame::Win()
{
    if (inMontage) {
        flags[1] = 1;
        flags[0] = 1;
    } else if (!flags[0]) {
        if (game::JobManager* jobs = game::GetJobManager()) {
            if (game::Episode* job = jobs->instance) {
                // The job's stored copy of the empty text field is refreshed.
                TextField text;
                text.Clear();
                job->LoadText(text);
                job->StoreText(text);
                // NOTE: the meaning of 2 and 6 is unknown.
                SetCounterText(kHud_ResultText, 2, 0);
                SetCounterText(kHud_ResultText, 6, 1);
            }
        }
        resultPending = true;
        g_game->QueueCutscene(kCutscene_Won, 0, false, nullptr, 0, 0, nullptr, false, false, false);
    }
    hud::ShowByName(kHud_SumoCounter, false, true, false);
    RunGlobalScript(kScript_SumoEnd);
    SetCounterText(kHud_SumoCounter, 1, 0);
    SetCounterText(kHud_SumoCounter, 1, 1);
    flags[0] = 1;
    flags[1] = 1;
}

} // namespace gameplay
} // namespace sly
