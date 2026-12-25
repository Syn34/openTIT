// openTIT - Penguin sumo (see MinigameClasses.h): the penguin record's
// rounds (wait, shove, prompt duel or mash, ring out), the game's message
// handler, montage frame, camera follow and constructor.
#include "sly/gameplay/MinigameClasses.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/core/ApeString.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/math/ApeMath.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudSubtitle.h"
#include "sly/gameplay/PenguinMinigames.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/levels/GameServices.h"
#include "sly/levels/ai/AIHooks.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace sly {
namespace gameplay {

namespace {

constexpr uint32_t kHud_SumoCounter = ape::NameHash("SumoCounter");
constexpr uint32_t kHud_ResultText = 0x35B15B25u;
constexpr uint32_t kHud_StartText = ape::NameHash("CountDown");
// Prompt elements that animate once the prompt has been up a moment, and
// their clips. NOTE: names unknown.
constexpr uint32_t kHud_ShovePrompt = ape::NameHash("ButtonCircleSquare");
constexpr uint32_t kHudClip_ShovePrompt = ape::NameHash("ButtonCircleSquare_Mash");
constexpr uint32_t kHud_MashPrompt = ape::NameHash("ButtonX");
constexpr uint32_t kHudClip_MashPrompt = ape::NameHash("ButtonX_Mash");
// Global script run whenever the prompts change (and at the round's start
// and end). NOTE: the name is a guess; it hides the prompt elements.
constexpr uint32_t kScript_SumoHud = 0x74128921u;
// Prompt scripts: shove (both buttons), duel (one per face button), mash.
constexpr uint32_t kScript_ShovePrompt = 0x0E3F4988u;
constexpr uint32_t kScript_DuelPrompt[4] = {0xFD029907u, 0xD5FC2D81u, 0xF1BBC9CEu, 0xFA3C0E79u};
constexpr uint32_t kScript_MashPrompt = 0x0E4082B6u;
constexpr uint32_t kCutscene_Lost = 0xB2A0FD73u;
constexpr uint32_t kCutscene_Won = 0x6DB32D4Fu;
// Pad buttons of the prompts.
constexpr uint32_t kPad_ShoveButtons[2] = {0x20, 0x40};
constexpr uint32_t kPad_DuelButtons[4] = {0x80, 0x40, 0x20, 0x10};
constexpr uint32_t kPad_MashButton = 0x80;
constexpr uint32_t kPad_FaceButtons = 0xF0;
// Clips (both sides use the same names). NOTE: names guessed from use.
constexpr uint32_t kClip_Idle = ape::NameHash("Sumo_Start");
constexpr uint32_t kClip_Ready = ape::NameHash("Sumo_Clinch");
constexpr uint32_t kClip_GripA = ape::NameHash("Sumo_ClinchAdvantage");  // the two holds between exchanges
constexpr uint32_t kClip_GripB = ape::NameHash("Sumo_ClinchDisadvantage");
constexpr uint32_t kClip_DuelReady = ape::NameHash("Sumo_ClinchLosingWindup");
constexpr uint32_t kClip_DuelReadyPenguin = 0xD8E1A885u;
constexpr uint32_t kClip_DuelWin = ape::NameHash("Sumo_ClinchLosingBlock");  // the prompt was answered
constexpr uint32_t kClip_DuelWinPenguin = 0x81B7704Bu;
constexpr uint32_t kClip_DuelLose = ape::NameHash("Sumo_ClinchLosingHit");  // late or wrong
constexpr uint32_t kClip_DuelLosePenguin = 0xB3261AD1u;
constexpr uint32_t kClip_Mash = ape::NameHash("Sumo_Slap");
constexpr uint32_t kClip_PushedOut = ape::NameHash("Sumo_Fail");
constexpr uint32_t kClip_Cheer = ape::NameHash("Sumo_Success");
// Anim script transform variable and states.
constexpr uint32_t kVar_Transform = ape::NameHash("Matrix");
constexpr uint32_t kState_Fall = ape::NameHash("sumofall");
constexpr uint32_t kState_Shove = ape::NameHash("sumoclinch");
constexpr uint32_t kState_Mash = ape::NameHash("sumoslap");
constexpr uint32_t kState_DuelWin = 0x2496BD80u;
constexpr uint32_t kState_DuelLose = 0xB6931B97u;
// Part of the player hidden while the stand-in plays.
constexpr uint32_t kPart_Hidden = ape::NameHash("CavemanCooperBone");

// Pushes per press and per second (scaled by the configured push).
constexpr float kDuelPushScale = 0.007f;
constexpr float kShovePushScale = 0.002f;
constexpr float kMashPushScale = 0.03f;
// Each shove frame pulls both sides 10% towards the other.
constexpr float kShoveCloseIn = 0.9f;
constexpr float kCameraEase = 0.1f;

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

void SetLayerSpeed(entity::Entity* entity, float speed)
{
    if (components::AnimComponent* anim = penguin::AnimOf(entity))
        anim->SetLayerSpeed(speed, 0);
}

// Plays `clip` without blending in.
void PlayClipCut(entity::Entity* entity, uint32_t clip)
{
    if (components::AnimComponent* anim = penguin::AnimOf(entity))
        anim->PlayAnim(1.0f, 0.0f, 0.0f, 0.0f, clip, 0, false, 0);
}

void ShowEntity(entity::Entity* entity, bool visible)
{
    if (entity)
        entity->SetVisible(visible, true, true, true);
}

void HidePart(entity::Entity* entity)
{
    if (entity)
        if (entity::Entity* part = entity->FindDescendant(kPart_Hidden))
            part->SetVisible(false, true, true, true);
}

void SetTargetingEnabled(entity::Entity* entity, bool enabled)
{
    if (entity)
        if (entity::EntityComponent* targeting = entity::EntityTargeting(entity))
            targeting->SetOption(enabled);
}

// Puts an entity on the point `pointName` (no change without the point).
void PlaceOnPoint(entity::Entity* entity, uint32_t pointName)
{
    if (!entity)
        return;
    if (ape::world::ApeObj* point = penguin::FindPoint(pointName))
        entity->SetTransform(point->GetLocal());
}

bool CutsceneOrSequenceRunning(SlyGame* game)
{
    return game->cutsceneQueue.Count() != 0 || AnySequenceRunning();
}

// The pad of the player driving the game.
const AppPlayer& DrivingPad()
{
    return GetAppRuntime().players[g_game->players[0].padIndex % kLocalPlayerCount];
}

// A button of `mask` went down this frame.
bool Pressed(const AppPlayer& pad, uint32_t mask)
{
    return (pad.inputFlags & mask) != 0 && (pad.inputMask & mask) != 0;
}

// Plays `clip` on the HUD element `element` (looping).
void AnimatePrompt(uint32_t element, uint32_t clip)
{
    hud::HudObject** found = hud::Hud().objects.Find(element);
    if (found && *found)
        hud::PlayHudClip((*found)->animController, clip, 1.0f, true);
}

ape::world::ApeCameraDef* FindCameraDef(uint32_t name)
{
    return static_cast<ape::world::ApeCameraDef*>(ape::world::FindDef(name, ape::world::kObjType_CameraDef));
}

} // namespace


// ===========================================================================
// The penguin's record

float PenguinSumoRecord::RingOutDistance() const { float v; std::memcpy(&v, &configCopy[3], 4); return v; }
float PenguinSumoRecord::MashPush() const { float v; std::memcpy(&v, &configCopy[8], 4); return v; }
float PenguinSumoRecord::PenguinPush() const { float v; std::memcpy(&v, &configCopy[9], 4); return v; }
float PenguinSumoRecord::MaxWait() const { float v; std::memcpy(&v, &configCopy[11], 4); return v; }
float PenguinSumoRecord::MinWait() const { float v; std::memcpy(&v, &configCopy[12], 4); return v; }
float PenguinSumoRecord::ShoveTime() const { float v; std::memcpy(&v, &configCopy[13], 4); return v; }
float PenguinSumoRecord::PressInterval() const { float v; std::memcpy(&v, &configCopy[14], 4); return v; }
float PenguinSumoRecord::ReactionTime() const { float v; std::memcpy(&v, &configCopy[15], 4); return v; }
float PenguinSumoRecord::MashTime() const { float v; std::memcpy(&v, &configCopy[16], 4); return v; }

void PenguinSumoRecord::PopPrompt()
{
    if (prompts.Count() != 0)
        prompts.RemoveAt(0);
    if (buttons.Count() != 0)
        buttons.RemoveAt(0);
}

void PenguinSumoRecord::ClearPrompts()
{
    prompts.Clear();
    buttons.Clear();
}

void PenguinSumoRecord::AddPrompt(uint32_t script, uint32_t button)
{
    prompts.PushBack(script);
    buttons.PushBack(button);
}

void PenguinSumoRecord::PlayClips(uint32_t standInClip, uint32_t penguinClip)
{
    penguin::PlayClip(game->standIn, standInClip);
    penguin::PlayClip(entity, penguinClip);
}

void PenguinSumoRecord::ZoomTo(float target)
{
    zoom = zoomTarget * zoomBlend + (1.0f - zoomBlend) * zoom;
    zoomBlend = 0.0f;
    zoomTarget = target;
}

// @func 0x004168B0 PenguinSumoRecord::Update
void PenguinSumoRecord::Update(float dt)
{
    // Both sides stand on the line through their start points, pushed along
    // the game camera's side axis (the world x axis without the camera).
    SlyGame* world = game->GetGame();
    ape::Vec3 axis{1.0f, 0.0f, 0.0f, 0.0f};
    if (world->camera) {
        if (const ape::world::ApeCameraDef* def = FindCameraDef(configCopy[5])) {
            const ape::Vec3& x = def->m_transform.xAxis;
            axis = {-x.x, -x.y, -x.z, 0.0f};
        }
    }
    if (ape::world::ApeObj* start = penguin::FindPoint(StartPoint()); start && entity) {
        ape::Vec3 at = start->GetLocal().translation;
        if (world->camera) {
            at.x += axis.x * push;
            at.y += axis.y * push;
            at.z += axis.z * push;
        }
        entity->SetPosition(at);
    }
    if (ape::world::ApeObj* start = penguin::FindPoint(PlayerPoint()); start && world->camera && game->standIn) {
        ape::Vec3 at = start->GetLocal().translation;
        at.x += axis.x * push;
        at.y += axis.y * push;
        at.z += axis.z * push;
        game->standIn->SetPosition(at);
    }

    zoomBlend = std::min(zoomBlend + dt, 1.0f);
    switch (state) {
    case kState_Start:
        state = kState_Waiting;
        timer = 0.0f;
        duration = ape::RandomRange(MinWait(), MaxWait(), ape::g_gameRandom);
        break;
    case kState_Waiting:
        timer += dt;
        if (timer > duration) {
            duration = 1.0f;
            state = kState_StartShove;
        }
        break;
    case kState_StartShove:
        ZoomTo(0.8f);
        StartShove();
        break;
    case kState_Shove:
        UpdateShove(dt);
        break;
    case kState_EndShove:
        UpdateEndShove(dt);
        ZoomTo(1.0f);
        break;
    case kState_StartDuel:
        StartDuel();
        break;
    case kState_DuelPause:
        UpdateDuelPause(dt);
        break;
    case kState_DuelPrompt:
        UpdateDuelPrompt(dt);
        break;
    case kState_DuelAnswered:
        UpdateDuelAnswered(dt);
        break;
    case kState_StartMash:
        StartMash();
        ZoomTo(0.9f);
        break;
    case kState_Mash:
        UpdateMash(dt);
        break;
    case kState_EndMash:
        UpdateEndMash(dt);
        break;
    case kState_PenguinOut:
        StartPenguinOut();
        break;
    case kState_PenguinFalling:
        if (ClipDone(game->standIn))
            game->Win();
        break;
    case kState_PlayerOut:
        StartPlayerOut();
        break;
    case kState_PlayerFalling:
        UpdatePlayerFalling();
        break;
    default:
        break;
    }

    // Pushed past the ring's edge: that side is out.
    const float offset = push - ringRadius;
    if (offset > RingOutDistance() && state != kState_PlayerOut && state != kState_PlayerFalling)
        state = kState_PlayerOut;
    if (offset < -RingOutDistance() && state != kState_PenguinOut && state != kState_PenguinFalling)
        state = kState_PenguinOut;
}

// @func 0x00416360 PenguinSumoRecord::StartShove
void PenguinSumoRecord::StartShove()
{
    lastButton = -1;
    field_5C = 0;
    timer = 0.0f;
    pressTimer = 0.0f;
    shoveTime = 0.0f;
    presses = 0;
    state = kState_Shove;
    RunGlobalScript(kScript_ShovePrompt);
    for (uint32_t button : kPad_ShoveButtons)
        AddPrompt(kScript_ShovePrompt, button);
    PlayClips(kClip_Ready, kClip_Ready);
    penguin::SetScriptTransform(game->standIn, kVar_Transform, kState_Shove);
    penguin::SetScriptTransform(entity, kVar_Transform, kState_Shove);
}

// @func 0x00415F10 PenguinSumoRecord::UpdateShove
void PenguinSumoRecord::UpdateShove(float dt)
{
    const float before = promptTimer;
    promptTimer += dt;
    if (promptTimer > promptDelay && before <= promptDelay)
        AnimatePrompt(kHud_ShovePrompt, kHudClip_ShovePrompt);

    // Too slow: the penguin gains ground.
    pressTimer += dt;
    shoveTime += dt;
    if (pressTimer > PressInterval())
        push += PenguinPush() * kShovePushScale * dt;

    // The two buttons must alternate; a press of the other one is accepted.
    const AppPlayer& pad = DrivingPad();
    bool accepted = false;
    if (lastButton != 0 && buttons.Count() > 0 && Pressed(pad, buttons[0])) {
        lastButton = 0;
        accepted = true;
    }
    if (lastButton != 1 && buttons.Count() > 1 && Pressed(pad, buttons[1])) {
        lastButton = 1;
        accepted = true;
    }
    // NOTE: the console also evaluates a cosine of the timer while no button
    // was pressed yet; its result is not used.
    if (accepted) {
        // A quick press wins back the ground of the time left.
        if (pressTimer < PressInterval())
            push -= PenguinPush() * kShovePushScale * (PressInterval() - pressTimer);
        pressTimer = 0.0f;
        ++presses;
    }

    // Both sides close in on each other.
    entity::Entity* standIn = game->standIn;
    if (entity && standIn) {
        const ape::Vec3 p = entity->Position();
        const ape::Vec3 q = standIn->Position();
        const ape::Vec3 d{p.x - q.x, p.y - q.y, p.z - q.z, 0.0f};
        entity->SetPosition({q.x + d.x * kShoveCloseIn, q.y + d.y * kShoveCloseIn, q.z + d.z * kShoveCloseIn, 0.0f});
        standIn->SetPosition({p.x - d.x * kShoveCloseIn, p.y - d.y * kShoveCloseIn, p.z - d.z * kShoveCloseIn, 0.0f});
    }

    timer += dt;
    if (timer > ShoveTime())
        state = kState_EndShove;
}

// @func 0x00415DA0 PenguinSumoRecord::UpdateEndShove
void PenguinSumoRecord::UpdateEndShove(float dt)
{
    promptTimer += dt;
    if (promptTimer <= promptDelay)
        return;
    promptTimer = promptDelay;
    PopPrompt();
    // A slow shove leads to the button duel, a quick one to the mash; the
    // first montage round always duels.
    const float averageInterval = shoveTime / float(presses + 1);
    state = averageInterval / PressInterval() <= 1.0f ? kState_StartMash : kState_StartDuel;
    if (game->inMontage && game->montageRound == 1)
        state = kState_StartDuel;
    timer = 0.0f;
}

// @func 0x00415830 PenguinSumoRecord::StartDuel
void PenguinSumoRecord::StartDuel()
{
    ClearPrompts();
    for (int i = 0; i < 3; ++i) {
        const int pick = ape::RandomInt(ape::g_gameRandom, 0, 3);
        AddPrompt(kScript_DuelPrompt[pick], kPad_DuelButtons[pick]);
    }
    promptTimer = 0.0f;
    timer = 0.0f;
    duration = 2.0f;
    state = kState_DuelPause;
    pressTimer = 0.0f;
    PlayClips(kClip_GripB, kClip_GripA);
    RunGlobalScript(kScript_SumoHud);
}

// @func 0x00415680 PenguinSumoRecord::UpdateDuelPause
void PenguinSumoRecord::UpdateDuelPause(float dt)
{
    timer += dt;
    if (timer <= duration)
        return;
    timer = 0.0f;
    duration = 2.0f;
    state = kState_DuelPrompt;
    pressTimer = 0.0f;
    PlayClips(kClip_DuelReady, kClip_DuelReadyPenguin);
    if (prompts.Count() != 0)
        RunGlobalScript(prompts[0]);
    ZoomTo(0.9f);
}

// @func 0x00415088 PenguinSumoRecord::UpdateDuelPrompt
void PenguinSumoRecord::UpdateDuelPrompt(float dt)
{
    promptTimer = std::min(promptTimer + dt, promptDelay);
    pressTimer += dt;
    const bool late = pressTimer > ReactionTime();
    if (late) {
        push += PenguinPush() * kDuelPushScale;
        PlayClips(kClip_DuelLose, kClip_DuelLosePenguin);
    }
    const AppPlayer& pad = DrivingPad();
    if (buttons.Count() != 0 && Pressed(pad, buttons[0])) {
        PlayClips(kClip_DuelWin, kClip_DuelWinPenguin);
        penguin::SetScriptTransform(entity, kVar_Transform, kState_DuelWin);
    } else if (Pressed(pad, kPad_FaceButtons)) {
        // A wrong button costs as much as being late.
        push += PenguinPush() * kDuelPushScale;
        PlayClips(kClip_DuelLose, kClip_DuelLosePenguin);
        penguin::SetScriptTransform(entity, kVar_Transform, kState_DuelLose);
    } else if (!late) {
        return;
    }
    state = kState_DuelAnswered;
    promptTimer = 0.0f;
}

// @func 0x00414CB0 PenguinSumoRecord::UpdateDuelAnswered
void PenguinSumoRecord::UpdateDuelAnswered(float dt)
{
    promptTimer += dt;
    if (promptTimer <= promptDelay)
        return;
    promptTimer = promptDelay;
    if (!penguin::ClipIdle(game->standIn))
        return;
    PopPrompt();
    timer = 0.0f;
    duration = 1.0f;
    state = kState_DuelPause;
    RunGlobalScript(kScript_SumoHud);
    pressTimer = 0.0f;
    PlayClips(kClip_GripB, kClip_GripA);
    if (prompts.Count() == 0) {
        // The duel is over; the first montage round ends with it.
        state = kState_Start;
        game->roundFlag = 1;
        if (game->inMontage && game->montageRound == 1)
            game->Win();
    }
}

// @func 0x004149D0 PenguinSumoRecord::StartMash
void PenguinSumoRecord::StartMash()
{
    ClearPrompts();
    // NOTE: the console draws a random number here and does not use it.
    ape::RandomUnit(ape::g_gameRandom);
    AddPrompt(kScript_MashPrompt, kPad_MashButton);
    promptTimer = 0.0f;
    PlayClips(kClip_GripA, kClip_GripB);
    timer = 0.0f;
    duration = MashTime();
    state = kState_Mash;
    RunGlobalScript(prompts[0]);
}

// @func 0x004142F0 PenguinSumoRecord::UpdateMash
void PenguinSumoRecord::UpdateMash(float dt)
{
    const float before = promptTimer;
    promptTimer += dt;
    if (promptTimer > promptDelay && before <= promptDelay)
        AnimatePrompt(kHud_MashPrompt, kHudClip_MashPrompt);

    entity::Entity* standIn = game->standIn;
    if (buttons.Count() != 0 && Pressed(DrivingPad(), buttons[0])) {
        push -= MashPush() * kMashPushScale * dt;
        penguin::SetScriptTransform(standIn, kVar_Transform, kState_Mash);
        if (penguin::ClipIdle(entity)) {
            PlayClips(kClip_Mash, kClip_Mash);
            SetLayerSpeed(entity, 1.0f);
            SetLayerSpeed(standIn, 1.0f);
        }
    }

    timer += dt;
    if (timer > duration) {
        state = kState_EndMash;
        promptTimer = 0.0f;
        SetLayerSpeed(entity, 1.0f);
        SetLayerSpeed(standIn, 1.0f);
    }
    if (penguin::ClipEnded(entity)) {
        SetLayerSpeed(entity, 1.0f);
        SetLayerSpeed(standIn, 1.0f);
        PlayClips(kClip_GripA, kClip_GripB);
    }
}

// @func 0x00414058 PenguinSumoRecord::UpdateEndMash
void PenguinSumoRecord::UpdateEndMash(float dt)
{
    promptTimer += dt;
    if (promptTimer <= promptDelay)
        return;
    promptTimer = promptDelay;
    RunGlobalScript(kScript_SumoHud);
    PopPrompt();
    state = kState_Start;
    components::AnimComponent* anim = penguin::AnimOf(entity);
    if (anim && !anim->IsLoopingLayer(0))
        PlayClips(kClip_GripA, kClip_GripB);
    game->roundFlag = 1;
    // The third montage round ends with the penguin out.
    if (game->inMontage && game->montageRound == 3)
        state = kState_PenguinOut;
}

// @func 0x00413DF8 PenguinSumoRecord::StartPenguinOut
void PenguinSumoRecord::StartPenguinOut()
{
    state = kState_PenguinFalling;
    penguin::PlayClip(game->standIn, kClip_Cheer);
    penguin::PlayClip(entity, kClip_PushedOut);
    penguin::SetScriptTransform(entity, kVar_Transform, kState_Fall);
    RunGlobalScript(kScript_SumoHud);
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
    RunGlobalScript(kScript_SumoHud);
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
    RunGlobalScript(kScript_SumoHud);
    SetCounterText(kHud_SumoCounter, 1, 0);
    SetCounterText(kHud_SumoCounter, 1, 1);
    flags[0] = 1;
    flags[1] = 1;
}

// ===========================================================================
// The game

// @func 0x00416FA4 PenguinSumoMinigame::PenguinSumoMinigame
PenguinSumoMinigame::PenguinSumoMinigame(SlyGame* gameIn, const void* configWords, uint32_t scriptLibrary,
                                         void* ownerIn)
    : PenguinMinigame(gameIn, scriptLibrary, static_cast<const Config*>(configWords)->scriptName, ownerIn)
{
    std::memcpy(&config, configWords, sizeof(config));
    // NOTE: the console also fills the penguin record's configuration copy
    // with defaults (fov -1, blend 1, pushes 100, waits 1.5/0.5, shove 5 s,
    // press interval 0.2 s, reaction 2 s, mash 10 s); Reset overwrites them
    // with the goal's words before they are read.
    field_120 = ape::world::kWorldIdentity;
    field_160 = ape::world::kWorldIdentity;
    // NOTE: the meaning of flags1C bit 11 is unknown.
    flags1C |= 0x800u;
}

void PenguinSumoMinigame::PlacePenguin()
{
    entity::Entity* opponent = penguin.entity;
    if (!opponent)
        return;
    if (ape::world::ApeObj* point = penguin::FindPoint(config.penguinStart)) {
        ShowEntity(opponent, true);
        opponent->SetTransform(point->GetLocal());
    }
}

void PenguinSumoMinigame::PlayReadyClips()
{
    penguin::PlayClip(standIn, kClip_Ready);
    penguin::PlayClip(penguin.entity, kClip_Ready);
}

// @func 0x00417EB8 PenguinSumoMinigame::FollowCamera
void PenguinSumoMinigame::FollowCamera()
{
    if (!cameraMode)
        return;
    ape::world::ApeObj* point = penguin::FindPoint(config.playerStart);
    if (!point)
        return;
    const ape::world::ApeCameraDef* def = FindCameraDef(config.cameraName);
    const ape::Vec3 cameraAt = def ? def->m_transform.translation : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
    float fov = config.cameraFov;
    if (fov == -1.0f && def)
        fov = def->m_fov;
    // The penguin's zoom: from `zoom` towards `zoomTarget` over a second.
    const float t = std::min(penguin.zoomBlend, 1.0f);
    cameraMode->fov = t * fov * penguin.zoomTarget + fov * (1.0f - t) * penguin.zoom;
    if (!standIn)
        return;
    // The camera keeps its offset from the player's start point, following
    // the stand-in.
    const ape::Vec3& start = point->GetLocal().translation;
    const ape::Vec3& at = standIn->Position();
    ape::Vec3& eye = cameraMode->transform.translation;
    const float ease = ape::EasePerFrame(kCameraEase);
    eye.x += ((cameraAt.x - start.x) + at.x - eye.x) * ease;
    eye.y += ((cameraAt.y - start.y) + at.y - eye.y) * ease;
    eye.z += ((cameraAt.z - start.z) + at.z - eye.z) * ease;
}

// @func 0x004180E0 PenguinSumoMinigame::HandleGameMessage
bool PenguinSumoMinigame::HandleGameMessage(const Message& message)
{
    SlyGame* world = GetGame();
    auto* goal = static_cast<goals::Goal*>(owner);
    if (!goalFailed && goal && goal->status == goals::kGoal_Failed)
        goalFailed = true;

    if (message.type == kMsg_Update) {
        if (placePending && !CutsceneOrSequenceRunning(world)) {
            PlaceOnPoint(standIn, config.playerStart);
            placePending = false;
        }
        HidePart(standIn);
        if (!flags[0]) {
            if (!countdownDone) {
                // Before the countdown ends the penguin waits, hidden, on
                // its start point.
                if (standIn)
                    PlayClipCut(penguin.entity, kClip_Idle);
                PlacePenguin();
                ShowEntity(penguin.entity, false);
            } else {
                if (startText && static_cast<hud::HudSubtitle*>(startText)->IsFinished() && readyDone) {
                    penguin.Update(message.dt);
                } else if (!startText) {
                    startText = hud::FindSubtitle(kHud_StartText);
                    hud::ReshowText(-1.0f, startText, nullptr, true);
                    if (standIn) {
                        PlayClipCut(standIn, kClip_Idle);
                        PlayClipCut(penguin.entity, kClip_Idle);
                    }
                    PlacePenguin();
                }
                if (!readyDone) {
                    PlacePenguin();
                    if (ClipDone(standIn)) {
                        readyDone = true;
                        PlayReadyClips();
                    }
                }
            }
        } else if (flags[2]) {
            goals::GoalPenguinMontageGame::s_roundLost = true;
            if (inMontage) {
                flags[2] = 1;
                flags[0] = 1;
            } else if (!goalFailed && goal && goal->status != goals::kGoal_Failed && !flags[0]) {
                // NOTE: unreachable (flags[0] is set here); kept from the
                // console, where it mirrors UpdatePlayerFalling.
                g_game->QueueCutscene(kCutscene_Lost, 0, false, nullptr, 0, 0, nullptr, false, false, false);
                flags[0] = 1;
                flags[2] = 1;
                hud::ShowByName(kHud_SumoCounter, false, true, false);
                RunGlobalScript(kScript_SumoHud);
                resultPending = true;
                goalFailed = true;
            }
        }
        return true;
    }
    if (message.type != kMsg_LateUpdate)
        return true;

    if (!CutsceneOrSequenceRunning(world)) {
        if (!countdownDone) {
            countdown -= message.dt;
            if (standIn) {
                PlayClipCut(standIn, kClip_Idle);
                PlayClipCut(penguin.entity, kClip_Idle);
                ShowEntity(standIn, true);
            }
            PlacePenguin();
            if (countdown <= 0.0f) {
                hud::ShowTextByName(-1.0f, kHud_SumoCounter, nullptr, true);
                PlaceOnPoint(standIn, config.playerStart);
                HidePart(standIn);
                SetCounterText(kHud_SumoCounter, 0, 0);
                SetCounterText(kHud_SumoCounter, 1, 1);
                countdownDone = true;
                if (standIn) {
                    if (entity::EntityComponent* targeting = entity::EntityTargeting(standIn)) {
                        game::TargetingClearTargets(targeting);
                        targeting->SetOption(false);
                    }
                }
                ShowEntity(penguin.entity, true);
                ShowEntity(standIn, true);
                float fov = config.cameraFov;
                if (fov == -1.0f)
                    if (const ape::world::ApeCameraDef* def = FindCameraDef(config.cameraName))
                        fov = def->m_fov;
                if (cameraMode)
                    cameraMode->fov = fov;
            }
        }
    } else if (!flags[0]) {
        if (standIn)
            PlayClipCut(penguin.entity, kClip_Idle);
        ShowEntity(penguin.entity, false);
    }
    FollowCamera();
    return true;
}

// @func 0x00418EA8 PenguinSumoMinigame::Slot28
void PenguinSumoMinigame::Slot28(float dt)
{
    SlyGame* world = GetGame();
    roundFlag = 0;
    if (TimeInState(0) == 0.0f) {
        // The first frame of the round.
        SetTargetingEnabled(standIn, false);
        if (standIn) {
            standIn->SetActive(true);
            if (entity::EntityComponent* body = standIn->GetComponent00())
                levels::ai::BodySetEnabled(body, false);
        }
        PlaceOnPoint(standIn, config.playerStart);
        HidePart(standIn);
        ShowEntity(penguin.entity, true);
        SetCounterText(kHud_SumoCounter, 0, 0);
        SetCounterText(kHud_SumoCounter, 1, 1);
    }
    SetTargetingEnabled(standIn, false);
    SetTargetingEnabled(world->players[0].character, false);

    // During a cutscene both sides wait hidden, the penguin on its point.
    auto waitHidden = [this]() {
        PlacePenguin();
        if (components::AnimComponent* anim = penguin::AnimOf(standIn))
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Ready, 0, false, 0);
        ShowEntity(standIn, false);
        ShowEntity(penguin.entity, false);
    };

    if (startText && readyDone) {
        ShowEntity(standIn, true);
        ShowEntity(penguin.entity, true);
        HidePart(standIn);
        penguin.Update(dt);
    } else if (!startText) {
        startText = hud::FindSubtitle(kHud_StartText);
        if (standIn) {
            penguin::PlayClip(standIn, kClip_Idle);
            PlayClipCut(penguin.entity, kClip_Idle);
        }
        ShowEntity(standIn, true);
        PlacePenguin();
        if (CutsceneOrSequenceRunning(world))
            waitHidden();
    }
    if (!readyDone) {
        PlacePenguin();
        if (ClipDone(standIn)) {
            hud::ShowTextByName(-1.0f, kHud_SumoCounter, nullptr, true);
            readyDone = true;
            PlayReadyClips();
        }
        if (!CutsceneOrSequenceRunning(world)) {
            ShowEntity(standIn, true);
            ShowEntity(penguin.entity, true);
            HidePart(standIn);
        } else {
            waitHidden();
        }
    }
    if (flags[0] && CutsceneOrSequenceRunning(world))
        waitHidden();
    FollowCamera();
    roundTime += dt;
}

} // namespace gameplay
} // namespace sly
