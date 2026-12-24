// openTIT - Whack-a-penguin minigame (see MinigameClasses.h): penguins and
// hazards rise from four holes; each of four buttons whacks one hole.
// Whacking a hazard blocks the buttons for a moment, a penguin that sinks
// back unhit costs a life.
#include "sly/gameplay/MinigameClasses.h"
#include "ape/core/ApeString.h"

#include "ape/level/ApeGuiFile.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "sly/game/Upgrades.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudPopup.h"
#include "sly/game/hud/HudSubtitle.h"
#include "sly/gameplay/GameplayWorld.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/levels/ai/AIHooks.h"

#include <cstdio>
#include <cstring>

namespace sly {
namespace gameplay {

namespace {

// HUD elements.
constexpr uint32_t kHud_WhackCounter = ape::NameHash("WhackCounter");  // "whacked / needed" text
constexpr uint32_t kHud_StartText    = ape::NameHash("CountDown");
constexpr uint32_t kHud_ResultText   = 0x35B15B25u;
// Global scripts.
constexpr uint32_t kScript_GameStart = 0x9DF71241u;
constexpr uint32_t kScript_GameEnd   = 0x20EB352Du;
// Cutscenes queued at the end.
constexpr uint32_t kCutscene_Lost = 0xA1B0F7E9u;
constexpr uint32_t kCutscene_Won  = 0x48E4C38Du;
// Stand-in clips: start, idle, lost, and a whack per hole (at a target /
// at a hazard).
constexpr uint32_t kClip_Start = ape::NameHash("CavemanCooper_Whack_Start");
constexpr uint32_t kClip_Idle  = 0xA918C173u;
constexpr uint32_t kClip_Lost  = ape::NameHash("CavemanCooper_Whack_Fail");
constexpr uint32_t kClip_Whack[4]       = {ape::NameHash("CavemanCooper_Whack_Triangle_Hit"), ape::NameHash("CavemanCooper_Whack_Square_Hit"), 0x7ADF054Du, ape::NameHash("CavemanCooper_Whack_Circle_Hit")};
constexpr uint32_t kClip_WhackHazard[4] = {ape::NameHash("CavemanCooper_Whack_Triangle_Stun"), ape::NameHash("CavemanCooper_Whack_Square_Stun"), ape::NameHash("CavemanCooper_Whack_X_Stun"), 0xFA48404Au};
// Target clips (penguin / hazard): rise, up, sink; the whacked penguin.
constexpr uint32_t kClip_Rise[2] = {ape::NameHash("Penguin_Whack_Up"), 0x682AA9E1u};
constexpr uint32_t kClip_Up[2]   = {ape::NameHash("Whack_Idle"), 0x7A143360u};
constexpr uint32_t kClip_Sink[2] = {ape::NameHash("Penguin_Whack_Down_Miss"), 0x08200268u};
constexpr uint32_t kClip_Whacked = ape::NameHash("Penguin_Whack_Down_Hit");
// The anim script transform variable and the "hit" state.
constexpr uint32_t kVar_Transform = ape::NameHash("Matrix");
constexpr uint32_t kState_TargetHit = ape::NameHash("whackhit");
// Buttons of the four holes.
constexpr uint32_t kPad_Hole[4] = {0x10, 0x20, 0x80, 0x40};
constexpr float kHazardCooldown = 0.3f;

bool CutsceneOrSequenceRunning(SlyGame* game)
{
    return game->cutsceneQueue.Count() != 0 || AnySequenceRunning();
}

void SetCounterText(uint32_t element, int32_t value, uint32_t field)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%d", value);
    if (hud::HudObject* object = hud::Find(element))
        object->SetFieldText(text, field);
}

void ShowPopup(hud::HudObject* popup)
{
    if (!popup)
        return;
    static_cast<hud::HudPopup*>(popup)->active = true;
    popup->SetEnabled(true, false);
}

void ShowEntity(entity::Entity* entity, bool visible)
{
    entity->SetVisible(visible, true, true, true);
}

void SetTargetingEnabled(entity::Entity* entity, bool enabled)
{
    if (entity::EntityComponent* targeting = entity::EntityTargeting(entity))
        targeting->SetOption(enabled);
}

void PlayClip(entity::Entity* entity, uint32_t clip, float blend)
{
    if (components::AnimComponent* anim = penguin::AnimOf(entity))
        anim->PlayAnim(1.0f, blend, 0.0f, 0.0f, clip, 0, false, 0);
}

bool ClipDone(entity::Entity* entity)
{
    const components::AnimComponent* anim = penguin::AnimOf(entity);
    return anim && anim->IsDone(0, false);
}

void FinishWithResultText()
{
    if (game::JobManager* jobs = game::GetJobManager()) {
        if (game::Episode* job = jobs->instance) {
            TextField text;
            text.Clear();
            job->LoadText(text);
            job->StoreText(text);
            SetCounterText(kHud_ResultText, 2, 0);
            SetCounterText(kHud_ResultText, 6, 1);
        }
    }
}

} // namespace

// ===========================================================================
// The targets

// @func 0x0041A414 WhackPenguinRecord::Init
void WhackPenguinRecord::Init(const WhackPenguinConfig& config, WhackPenguinMinigame* owner, uint32_t def,
                              uint32_t holePoint)
{
    std::memcpy(configCopy, &config, sizeof(configCopy));
    game = owner;
    timer = 0.0f;
    duration = 0.0f;
    if (ape::world::ApeObj* point = penguin::FindPoint(holePoint)) {
        if (entity) {
            entity->flags2 |= entity::kEnt2_NoUpdate;
            entity = nullptr;
        }
        if (def != 0 && entity::FindEntityDef(def)) {
            transform = point->GetLocal();
            entity = penguin::SpawnActor(def, def == kDefHazard ? "WhackHazard" : "WhackPenguin", transform);
            if (entity) {
                ShowEntity(entity, true);
                entity->SetTransform(transform);
            }
        }
    }
    state = kState_Spawned;
    if (def == kDefHazard)
        hazard = true;
}

// @func 0x0041AB20 WhackPenguinRecord::Rise
void WhackPenguinRecord::Rise(float dt)
{
    if (hazard)
        dt *= 2.0f;
    timer += dt;
    if (!ClipDone(entity))
        return;
    timer = 0.0f;
    duration = reinterpret_cast<const WhackPenguinConfig*>(configCopy)->floats9to12[1];
    state = kState_Up;
    penguin::PlayClip(entity, kClip_Up[hazard ? 1 : 0]);
}

// @func 0x0041AD08 WhackPenguinRecord::Update
void WhackPenguinRecord::Update(float dt)
{
    const auto& config = *reinterpret_cast<const WhackPenguinConfig*>(configCopy);
    if (hazard)
        dt *= 2.0f;
    // The target stays on its hole.
    if (entity) {
        ape::Matrix34 m = entity->transform;
        m.translation = transform.translation;
        entity->SetTransform(m);
    }
    switch (state) {
    case kState_Spawned:
        state = kState_Rising;
        duration = config.floats9to12[0];
        timer = 0.0f;
        penguin::PlayClip(entity, kClip_Rise[hazard ? 1 : 0]);
        break;
    case kState_Rising:
        Rise(dt);
        break;
    case kState_Up:
        timer += dt;
        if (duration < timer) {
            timer = 0.0f;
            duration = config.floats9to12[2];
            state = kState_Sinking;
            penguin::PlayClip(entity, kClip_Sink[hazard ? 1 : 0]);
        }
        break;
    case kState_Sinking:
        // NOTE: hazards sink at four times the speed (the doubling is
        // applied twice on the console).
        if (hazard)
            dt *= 2.0f;
        timer += dt;
        if (ClipDone(entity)) {
            timer = 0.0f;
            duration = 0.0f;
            state = kState_Escaped;
            if (!hazard) {
                ++game->misses;
                penguin::SetPopupVariant(game->lifePopup, game->misses);
                if (game->misses == game->config.lives)
                    game->Lose();
                goals::GoalPenguinMontageGame::s_roundLost = true;
            }
        }
        break;
    case kState_Whacked:
        timer += dt * 5.0f;
        if (ClipDone(entity)) {
            timer = 0.0f;
            duration = 0.0f;
            state = kState_Gone;
        }
        break;
    default:
        break;
    }
}

// @func 0x0041B200 WhackPenguinRecord::Whack
bool WhackPenguinRecord::Whack(int32_t index)
{
    if (hole != index)
        return false;
    timer += duration * 0.4f;
    if (state == kState_Whacked)
        return false;

    // A penguin ducks away (a sinking one only right at the start of its
    // sink); a hazard only reacts.
    auto hit = [this]() {
        if (!hazard) {
            state = kState_Whacked;
            penguin::PlayClip(entity, kClip_Whacked);
        }
        penguin::SetScriptTransform(entity, kVar_Transform, kState_TargetHit);
    };
    bool landed = false;
    if (state == kState_Rising) {
        hit();
        landed = true;
    }
    if (state == kState_Up) {
        hit();
        landed = true;
    }
    if (state == kState_Sinking) {
        if (hazard || timer < 0.1f) {
            hit();
            landed = true;
        } else {
            landed = false;
        }
    }
    if (!hazard && landed) {
        // A third and two thirds of the whacks are milestones of the round.
        const int32_t before = game->whacked++;
        const int32_t needed = game->config.ints13to14[1];
        if (game->whacked >= needed / 3 && before < needed / 3)
            game->flags[3] = 1;
        if (game->whacked >= needed * 2 / 3 && before < needed * 2 / 3)
            game->flags[3] = 1;
    }
    return landed;
}

// ===========================================================================
// The game

// @func 0x0041D000 WhackPenguinMinigame::RefreshCamera
void WhackPenguinMinigame::RefreshCamera()
{
    if (cameraMode)
        penguin::AimCamera(cameraMode, config.cameraName, config.cameraFov);
}

// @func 0x0041D83C WhackPenguinMinigame::UpdatePenguins
void WhackPenguinMinigame::UpdatePenguins(float dt)
{
    if (penguins.Count() == 0 && sent < config.ints13to14[0] && whacked < config.ints13to14[1]) {
        // A wave: hazards into random free holes until a penguin comes
        // (at most four targets).
        bool used[4] = {};
        bool penguinSent = false;
        ape::RandomState& rng = ape::g_gameRandom;
        uint16_t draw;
        for (int i = 0; i < 4 && !penguinSent; ++i) {
            int index;
            do {
                index = int(rng.seed % 4);
                penguin::RandomSteps(1, &draw);
            } while (used[index]);
            used[index] = true;
            auto* record = new WhackPenguinRecord();
            record->transform = ape::world::kWorldIdentity;
            penguins.PushBack(record);
            const bool hazard = rng.seed % 2 == 1;
            penguin::RandomSteps(1, &draw);
            if (hazard) {
                record->Init(config, this, WhackPenguinRecord::kDefHazard, config.words1to5[index]);
            } else {
                record->Init(config, this, WhackPenguinRecord::kDefPenguin, config.words1to5[index]);
                penguinSent = true;
            }
            record->hole = index;
            if (!record->hazard)
                ++sent;
        }
        return;
    }
    for (uint32_t i = 0; i < penguins.Count();) {
        WhackPenguinRecord* record = penguins[i];
        record->Update(dt);
        if (record->state == WhackPenguinRecord::kState_Gone || record->state == WhackPenguinRecord::kState_Escaped) {
            delete record;
            penguins.RemoveAt(i);
        } else {
            ++i;
        }
    }
}

// @func 0x0041D158 WhackPenguinMinigame::UpdateWhackInput
void WhackPenguinMinigame::UpdateWhackInput(float dt)
{
    if (cooldown) {
        cooldownTimer -= dt;
        if (cooldownTimer <= 0.0f) {
            cooldown = false;
            cooldownTimer = 0.0f;
        }
        return;
    }
    if (!penguin::ClipIdle(standIn))
        return;
    const AppPlayer& pad = GetAppRuntime().players[GetGame()->players[0].padIndex % kLocalPlayerCount];
    int hole = -1;
    for (int i = 0; i < 4 && hole < 0; ++i) {
        if ((pad.inputFlags & kPad_Hole[i]) && (pad.inputMask & kPad_Hole[i]))
            hole = i;
    }
    if (hole < 0)
        return;
    bool any = false;
    bool hazardHit = false;
    for (WhackPenguinRecord* record : penguins) {
        if (record->Whack(hole)) {
            any = true;
            if (record->hazard)
                hazardHit = true;
        }
    }
    if (hazardHit)
        PlayClip(standIn, kClip_WhackHazard[hole], 0.0f);
    else
        PlayClip(standIn, kClip_Whack[hole], 0.1f);
    if (hazardHit && any) {
        cooldown = true;
        cooldownTimer = kHazardCooldown;
    }
}

// @func 0x0041A958 WhackPenguinMinigame::Lose
void WhackPenguinMinigame::Lose()
{
    if (inMontage) {
        flags[2] = 1;
        flags[0] = 1;
        return;
    }
    if (goalFailed || !owner || static_cast<goals::Goal*>(owner)->status == goals::kGoal_Failed || flags[0])
        return;
    hud::ShowByName(kHud_WhackCounter, false, true, false);
    PlayClip(standIn, kClip_Lost, 0.25f);
    GetGame()->QueueCutscene(kCutscene_Lost, 0, false, nullptr, 0, 0, nullptr, false, false, false);
    flags[0] = 1;
    RunGlobalScript(kScript_GameEnd);
    if (lifePopup)
        lifePopup->SetEnabled(false, false);
    flags[2] = 1;
    resultPending = true;
    goalFailed = true;
}

// @func 0x0041DCBC WhackPenguinMinigame::Win
void WhackPenguinMinigame::Win()
{
    if (!inMontage) {
        if (!flags[0]) {
            FinishWithResultText();
            flags[0] = 1;
            flags[1] = 1;
            resultPending = true;
            GetGame()->QueueCutscene(kCutscene_Won, 0, false, nullptr, 0, 0, nullptr, false, false, false);
        }
    } else {
        flags[1] = 1;
        flags[0] = 1;
    }
    hud::ShowByName(kHud_WhackCounter, false, true, false);
    RunGlobalScript(kScript_GameEnd);
    if (lifePopup)
        lifePopup->SetEnabled(false, false);
}

void WhackPenguinMinigame::ReturnToIdle()
{
    components::AnimComponent* anim = penguin::AnimOf(standIn);
    if (anim && !anim->IsLoopingLayer(0) && anim->IsDone(0, false)) {
        penguin::PlayClip(standIn, kClip_Idle);
        field_1DC = -1;
        idle = true;
    }
}

void WhackPenguinMinigame::PlaceStandIn()
{
    ape::world::ApeObj* start = penguin::FindPoint(config.playerStart);
    if (!start)
        return;
    if (standIn)
        standIn->SetTransform(start->GetLocal());
    standInStart = start->GetLocal();
}

// @func 0x0041DEC0 WhackPenguinMinigame::HandleGameMessage
bool WhackPenguinMinigame::HandleGameMessage(const Message& message)
{
    SlyGame* world = GetGame();
    if (!goalFailed && owner && static_cast<goals::Goal*>(owner)->status == goals::kGoal_Failed)
        goalFailed = true;

    if (message.type == kMsg_LateUpdate) {
        if (!CutsceneOrSequenceRunning(world) && !countdownDone) {
            countdown -= message.dt;
            if (countdown <= 0.0f) {
                countdownDone = true;
                hud::ShowTextByName(-1.0f, kHud_WhackCounter, nullptr, true);
                RunGlobalScript(kScript_GameStart);
                ShowEntity(standIn, true);
                standIn->SetTransform(standInStart);
                field_1DC = -1;
                idle = false;
                sent = 0;
                misses = 0;
                whacked = 0;
                if (entity::EntityComponent* targeting = entity::EntityTargeting(standIn)) {
                    game::TargetingClearTargets(targeting);
                    targeting->SetOption(false);
                }
                if (lifePopup) {
                    ShowPopup(lifePopup);
                    penguin::SetPopupVariant(lifePopup, 0);
                }
            }
        }
        RefreshCamera();
        return true;
    }
    if (message.type != kMsg_Update)
        return true;

    if (placePending && !CutsceneOrSequenceRunning(world)) {
        PlaceStandIn();
        placePending = false;
    }
    SetCounterText(kHud_WhackCounter, whacked, 0);
    SetCounterText(kHud_WhackCounter, config.ints13to14[1], 1);

    if (!countdownDone || flags[0]) {
        if (flags[0] && flags[2])
            Lose();
        return true;
    }

    if (startText && static_cast<hud::HudSubtitle*>(startText)->IsFinished()) {
        ReturnToIdle();
        if (whacked >= config.ints13to14[1] && penguins.Count() == 0) {
            Win();
            return true;
        }
        if (config.words1to5[4] != 1)
            UpdatePenguins(message.dt);
        UpdateWhackInput(message.dt);
        return true;
    }
    if (!startText) {
        startText = hud::FindSubtitle(kHud_StartText);
        hud::ReshowText(-1.0f, startText, nullptr, true);
        penguin::PlayClip(standIn, kClip_Start);
        idle = false;
    } else {
        ReturnToIdle();
    }
    return true;
}

// @func 0x0041E6A8 WhackPenguinMinigame::Slot28
void WhackPenguinMinigame::Slot28(float dt)
{
    SlyGame* world = GetGame();
    if (TimeInState(0) < 0.1f) {
        // The first frames of the round.
        ShowEntity(standIn, true);
        standIn->SetTransform(standInStart);
        field_1DC = -1;
        idle = false;
        sent = 0;
        misses = 0;
        whacked = 0;
        penguin::SetPopupVariant(lifePopup, 0);
        SetTargetingEnabled(standIn, false);
        standIn->SetActive(true);
        if (entity::EntityComponent* body = standIn->GetComponent00())
            levels::ai::BodySetEnabled(body, false);
        PlaceStandIn();
    }
    SetTargetingEnabled(standIn, false);
    SetTargetingEnabled(world->players[0].character, false);
    SetCounterText(kHud_WhackCounter, whacked, 0);
    SetCounterText(kHud_WhackCounter, config.ints13to14[1], 1);

    if (!startText || !introDone) {
        if (!startText) {
            startText = hud::FindSubtitle(kHud_StartText);
            penguin::PlayClip(standIn, kClip_Start);
            idle = false;
            field_1DC = -1;
        } else if (TimeInState(0) > 2.0f) {
            RunGlobalScript(kScript_GameStart);
            introDone = true;
            if (lifePopup) {
                ShowPopup(lifePopup);
                penguin::SetPopupVariant(lifePopup, 0);
            }
            idle = true;
            field_1DC = -1;
            // NOTE: the console compares the anim component's id with the
            // idle clip's name.
            components::AnimComponent* anim = penguin::AnimOf(standIn);
            if (anim && anim->id != kClip_Idle)
                penguin::PlayClip(standIn, kClip_Idle);
        } else {
            ReturnToIdle();
        }
    } else {
        components::AnimComponent* anim = penguin::AnimOf(standIn);
        if (anim && !anim->IsLoopingLayer(0) && anim->IsDone(0, false)) {
            penguin::PlayClip(standIn, kClip_Idle);
            field_1DC = -1;
            idle = true;
        } else if (anim && anim->IsLoopingLayer(0)) {
            idle = true;
            field_1DC = -1;
        }
        if (whacked < config.ints13to14[1]) {
            if (config.words1to5[4] != 1)
                UpdatePenguins(dt);
            UpdateWhackInput(dt);
            if (lifePopup)
                ShowPopup(lifePopup);
            // Too many misses lose the montage round.
            if (config.ints13to14[0] - config.ints13to14[1] <= misses) {
                flags[0] = 1;
                flags[2] = 1;
            }
        } else if (penguins.Count() == 0) {
            Win();
        } else {
            if (config.words1to5[4] != 1)
                UpdatePenguins(dt);
            UpdateWhackInput(dt);
        }
    }
    RefreshCamera();
    for (float& time : m_times)
        time += dt;
}

} // namespace gameplay
} // namespace sly
