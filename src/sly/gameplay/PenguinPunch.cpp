// openTIT - Penguin punch minigame (see MinigameClasses.h): penguins walk
// along a spline, are tossed up towards the player and must be punched
// while they pass the punch height.
#include "sly/gameplay/MinigameClasses.h"
#include "ape/core/ApeString.h"

#include "ape/level/ApeGuiFile.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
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

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sly {
namespace gameplay {

namespace {

// HUD elements.
constexpr uint32_t kHud_PunchCounter = ape::NameHash("PunchCounter");  // "punched / needed" text
constexpr uint32_t kHud_StartText    = ape::NameHash("CountDown");  // type 0x4000 start banner
constexpr uint32_t kHud_ResultText   = 0x35B15B25u;
// Global scripts.
constexpr uint32_t kScript_GameStart = 0x5C327C27u;
constexpr uint32_t kScript_GameEnd   = 0x2A1D0807u;
// Cutscenes queued at the end.
constexpr uint32_t kCutscene_Lost = 0xA1546CFFu;
constexpr uint32_t kCutscene_Won  = 0x488838A3u;
// Stand-in clips: start, idle, a punch that hits / misses.
constexpr uint32_t kClip_Start     = ape::NameHash("CavemanCooper_Punch_Start");
constexpr uint32_t kClip_Idle      = ape::NameHash("CavemanCooper_Punch_Idle");
constexpr uint32_t kClip_PunchHit  = ape::NameHash("CavemanCooper_Punch_Swing_Hit");
constexpr uint32_t kClip_PunchMiss = 0x42746146u;
// Penguin clips. NOTE: names unknown.
constexpr uint32_t kClip_PenguinWalk    = ape::NameHash("Move");
constexpr uint32_t kClip_PenguinToss    = ape::NameHash("Penguin_Punch_Dive_Start");
constexpr uint32_t kClip_PenguinTossLow = ape::NameHash("Penguin_Punch_Dive");
constexpr uint32_t kClip_PenguinFall    = ape::NameHash("Penguin_Punch_Dive_Fall");
constexpr uint32_t kClip_PenguinHit     = ape::NameHash("Penguin_Punch_Hit");
// The anim script transform variable and states.
constexpr uint32_t kVar_Transform = ape::NameHash("Matrix");
constexpr uint32_t kVar_PenguinWins = 0x1B2EEF42u; // same counter as PenguinBalance
constexpr uint32_t kState_StandInHit  = ape::NameHash("swinghit");
constexpr uint32_t kState_StandInMiss = ape::NameHash("swingmiss");
constexpr uint32_t kState_PenguinTossed  = 0x002005F4u;
constexpr uint32_t kState_PenguinLanding = ape::NameHash("divesplash");
constexpr uint32_t kState_PenguinPunched = 0x0000FD2Au;
constexpr uint32_t kState_PenguinFlying  = ape::NameHash("Impact");
// The flight paths after a punch: one in nine penguins takes the first,
// the others a random blend of the other four. NOTE: names unknown.
constexpr uint32_t kPath_Straight = 0xF425FD11u;
constexpr uint32_t kPath_Blend[4] = {0xF425FD12u, 0xF425FD13u, 0xF425FD14u, 0xF425FD15u};

// Pad bit of the punch button.
constexpr uint32_t kPad_Punch = 0x20;
// A punch lands while the penguin is between these heights above the
// point 0.2 s from now.
constexpr float kPunchLead = 0.2f;
constexpr float kPunchLow = -1.2f;
constexpr float kPunchHigh = 2.1f;
constexpr float kPi = 3.1415f;
constexpr float kInv65535 = 1.0f / 65535.0f;

constexpr ape::Vec3 kAxisX = {1.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B50
constexpr ape::Vec3 kAxisY = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60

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

ape::world::ApeSplineInstance* FindSpline(uint32_t nameHash)
{
    return static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(nameHash, ape::world::kObjType_SplineInstance));
}

ape::Vec3 Normalized(float x, float y, float z)
{
    const float inv = 1.0f / std::sqrt(x * x + y * y + z * z);
    return {x * inv, y * inv, z * inv, 0.0f};
}

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}

// An upright frame at `position` facing along the horizontal part of
// `tangent`.
ape::Matrix34 UprightFrame(const ape::Vec3& position, const ape::Vec3& tangent)
{
    const ape::Vec3 c = Cross(kAxisY, tangent);
    ape::Matrix34 m;
    m.xAxis = Normalized(c.x, c.y, c.z);
    m.yAxis = kAxisY;
    const ape::Vec3 z = Cross(m.xAxis, kAxisY);
    m.zAxis = Normalized(z.x, z.y, z.z);
    m.translation = position;
    return m;
}

ape::Quat AxisAngle(const ape::Vec3& axis, float angle)
{
    const ape::Vec3 unit = Normalized(axis.x, axis.y, axis.z);
    const float half = angle * 0.5f;
    const float s = ape::FastSin(half);
    return {unit.x * s, unit.y * s, unit.z * s, ape::FastCos(half)};
}

void PlayStandInClip(entity::Entity* standIn, uint32_t clip)
{
    if (standIn)
        penguin::PlayClip(standIn, clip);
}

// The stand-in plays its idle clip again once a punch clip ended.
void ReturnToIdle(entity::Entity* standIn)
{
    components::AnimComponent* anim = penguin::AnimOf(standIn);
    if (anim && !anim->IsLoopingLayer(0) && anim->IsDone(0, false))
        penguin::PlayClip(standIn, kClip_Idle);
}

} // namespace

// ===========================================================================
// The penguins

// @func 0x00405560 PenguinPunchRecord::Init
void PenguinPunchRecord::Init(const PenguinPunchConfig& config, PenguinPunchMinigame* owner, uint32_t def,
                              uint32_t spline)
{
    std::memcpy(configCopy, &config, sizeof(configCopy));
    game = owner;
    timer = 0.0f;
    duration = 0.0f;
    tossHeight = 0.0f;
    approach = FindSpline(spline);
    if (approach) {
        if (entity)
            entity->flags2 |= entity::kEnt2_NoUpdate;
        entity = nullptr;
        ape::Vec3 position, tangent;
        approach->Evaluate(0.0f, position, tangent, false);
        const ape::Matrix34 start = UprightFrame(position, tangent);
        if (def != 0) {
            // NOTE: the placement is named "PenguinBalance" on the console too.
            entity = penguin::SpawnActor(def, "PenguinBalance", start);
            if (entity) {
                ShowEntity(entity, true);
                entity->SetTransform(start);
                penguin::PlayClip(entity, kClip_PenguinWalk);
            }
        }
    }
    point = penguin::FindPoint(config.penguinPoint);
    state = kState_Spawned;
}

float PenguinPunchRecord::TossHeight(float t) const
{
    const float arc = (t - 0.5f) * 2.0f;
    const float pointY = point->GetLocal().translation.y;
    return tossHeight * (1.0f - arc * arc) + (pointY - tossStart.y) * t + tossStart.y;
}

void PenguinPunchRecord::PlaceOnToss(float t)
{
    const ape::Vec3& to = point->GetLocal().translation;
    ape::Matrix34 m = entity->transform;
    m.translation = {tossStart.x + (to.x - tossStart.x) * t, TossHeight(t), tossStart.z + (to.z - tossStart.z) * t,
                     0.0f};
    entity->SetTransform(m);
}

void PenguinPunchRecord::Toss(float time, float height, uint32_t clip)
{
    timer = 0.0f;
    duration = time;
    tossHeight = height;
    state = kState_InAir;
    if (!entity)
        return;
    tossStart = entity->transform.translation;
    if (penguin::AnimOf(entity))
        penguin::PlayClip(entity, clip);
}

// @func 0x00406E60 PenguinPunchRecord::Walk
void PenguinPunchRecord::Walk(float dt)
{
    timer += dt;
    const float t = std::min(timer / duration, 1.0f);
    if (approach) {
        ape::Vec3 position, tangent;
        approach->Evaluate(t, position, tangent, false);
        if (entity)
            entity->SetTransform(UprightFrame(position, tangent));
    }
    if (t == 1.0f) {
        state = kState_Tossed;
        penguin::SetScriptTransform(entity, kVar_Transform, kState_PenguinTossed);
    }
}

// @func 0x00406A40 PenguinPunchRecord::FlyTowardsPoint
void PenguinPunchRecord::FlyTowardsPoint(float dt)
{
    if (!point || !entity)
        return;
    timer += dt;
    const float t = std::min(timer / duration, 1.0f);
    if (t >= 0.5f) {
        components::AnimComponent* anim = penguin::AnimOf(entity);
        if (anim && !anim->IsLoopingLayer(0))
            penguin::PlayClip(entity, kClip_PenguinFall);
    }
    PlaceOnToss(t);
    // The landing starts as the toss passes 80 %.
    if (t > 0.8f && t - dt / duration <= 0.8f)
        penguin::SetScriptTransform(entity, kVar_Transform, kState_PenguinLanding);
    if (t == 1.0f) {
        timer = 0.0f;
        duration = 0.0f;
        state = kState_Landed;
        if (!CutsceneOrSequenceRunning(g_game)) {
            ++game->hits;
            penguin::SetPopupVariant(game->lifePopup, game->hits);
            goals::GoalPenguinMontageGame::s_roundLost = true;
        }
    }
}

// @func 0x00405FB8 PenguinPunchRecord::FlyPunched
void PenguinPunchRecord::FlyPunched(float dt)
{
    if (!point || !entity)
        return;
    timer += dt;
    const float t = std::min(timer / duration, 1.0f);
    PlaceOnToss(t);
    if (timer <= punchTime && t != 1.0f)
        return;

    // The punch lands: pick the flight paths.
    state = kState_Flying;
    ape::RandomState& rng = ape::g_gameRandom;
    const bool straight = rng.seed % 9 == 0;
    uint16_t draw[4];
    penguin::RandomSteps(1, draw);
    if (straight) {
        for (ape::world::ApeSplineInstance*& path : paths)
            path = FindSpline(kPath_Straight);
        pathWeights[0] = 1.0f;
        pathWeights[1] = pathWeights[2] = pathWeights[3] = 0.0f;
    } else {
        for (int i = 0; i < 4; ++i)
            paths[i] = FindSpline(kPath_Blend[i]);
        float sum = 0.0f;
        do {
            penguin::RandomSteps(4, draw);
            sum = 0.0f;
            for (int i = 0; i < 4; ++i) {
                pathWeights[i] = float(draw[i]) * kInv65535 * 10.0f;
                sum += pathWeights[i];
            }
        } while (sum < 0.2f);
        for (float& weight : pathWeights)
            weight /= sum;
    }
    timer = 0.0f;
    duration = 2.0f;

    // Knocked away from the camera's side.
    const ape::Vec3& to = point->GetLocal().translation;
    velocity = {to.x - tossStart.x, to.y - tossStart.y, to.z - tossStart.z, 0.0f};
    auto* camera = static_cast<ape::world::ApeCameraDef*>(
        ape::world::FindDef(configCopy[3], ape::world::kObjType_CameraDef));
    if (camera)
        velocity = camera->m_transform.xAxis;
    velocity.y = 0.0f;
    velocity = Normalized(velocity.x, velocity.y, velocity.z);
    velocity = {velocity.x * 10.0f, velocity.y * 10.0f, velocity.z * 10.0f, 0.0f};
    position = entity->transform.translation;
    ape::QuatFromMatrix34(orientation, entity->transform);

    // The tumble: low punches spin over, high ones twist.
    penguin::RandomSteps(2, draw);
    const float a = float(draw[0]) * kInv65535;
    const float b = float(draw[1]) * kInv65535 * 20.0f - 10.0f;
    if (TossHeight(t) - to.y < 1.0f) {
        spinXRate = a * kPi;
        spinYRate = b;
        velocity.y = -3.0f;
    } else {
        spinXRate = a * kPi - kPi;
        spinYRate = 0.0f;
        velocity.y = b;
    }
    if (penguin::AnimOf(entity))
        penguin::PlayClip(entity, kClip_PenguinHit);
    penguin::SetScriptTransform(entity, kVar_Transform, kState_PenguinFlying);

    // A third and two thirds of the punches are milestones of the round.
    const int32_t before = game->punched++;
    const int32_t needed = game->config.punchesNeeded;
    if (game->punched >= needed / 3 && before < needed / 3)
        game->flags[3] = 1;
    if (game->punched >= needed * 2 / 3 && before < needed * 2 / 3)
        game->flags[3] = 1;
}

// @func 0x00405C18 PenguinPunchRecord::FlyAway
void PenguinPunchRecord::FlyAway(float dt)
{
    timer += dt;
    const float t = std::clamp(timer / duration, 0.0f, 1.0f);
    spinX += spinXRate * dt;
    spinY += spinYRate * dt;
    ape::Vec3 points[4];
    for (int i = 0; i < 4; ++i)
        paths[i]->EvaluatePosition(t, points[i], false);
    position = {0.0f, 0.0f, 0.0f, 0.0f};
    for (int i = 0; i < 4; ++i) {
        position.x += points[i].x * pathWeights[i];
        position.y += points[i].y * pathWeights[i];
        position.z += points[i].z * pathWeights[i];
    }
    ape::Quat spin, rotation;
    ape::QuatMul(spin, AxisAngle(kAxisY, spinY), AxisAngle(kAxisX, -spinX));
    ape::QuatMul(rotation, spin, orientation);
    ape::Matrix34 m;
    ape::Matrix34FromQuat(m, rotation, position);
    entity->SetTransform(m);
    if (duration < timer) {
        timer = 0.0f;
        duration = 0.0f;
        state = kState_Gone;
    }
}

// @func 0x00407130 PenguinPunchRecord::Update
void PenguinPunchRecord::Update(float dt)
{
    switch (state) {
    case kState_Spawned:
        state = kState_Waiting;
        duration = reinterpret_cast<const PenguinPunchConfig*>(configCopy)->approachTime;
        break;
    case kState_Waiting:
    case kState_Walking:
        Walk(dt);
        break;
    case kState_Tossed:
        Toss(1.2f, 3.5f, kClip_PenguinToss);
        break;
    case kState_TossLow:
        Toss(1.7f, 1.9f, kClip_PenguinTossLow);
        break;
    case kState_TossSlow:
        punchTime = 0.0f;
        Toss(1.5f, 2.5f, kClip_PenguinTossLow);
        break;
    case kState_InAir:
        FlyTowardsPoint(dt);
        break;
    case kState_Punched:
        FlyPunched(dt);
        break;
    case kState_Flying:
        FlyAway(dt);
        break;
    default:
        break;
    }
}

// @func 0x00407520 PenguinPunchRecord::TryPunch
bool PenguinPunchRecord::TryPunch()
{
    if (state != kState_InAir || !point)
        return false;
    const float t = std::min((timer + kPunchLead) / duration, 1.0f);
    const float height = TossHeight(t);
    if (height >= kPunchHigh || height <= kPunchLow)
        return false;
    state = kState_Punched;
    penguin::SetScriptTransform(entity, kVar_Transform, kState_PenguinPunched);
    punchTime = timer + kPunchLead;
    return true;
}

// ===========================================================================
// The game

// @func 0x004088A8 PenguinPunchMinigame::RefreshCamera
void PenguinPunchMinigame::RefreshCamera()
{
    if (cameraMode)
        penguin::AimCamera(cameraMode, config.cameraName, config.cameraFov);
}

// @func 0x004089F0 PenguinPunchMinigame::SpawnPenguin
PenguinPunchRecord* PenguinPunchMinigame::SpawnPenguin(float fraction)
{
    auto* record = new PenguinPunchRecord();
    penguins.PushBack(record);
    ++sent;
    record->Init(config, this, PenguinPunchRecord::kDef, config.approachSpline);
    spawnTimer = 0.0f;
    record->timer = fraction * config.approachTime;
    return record;
}

// @func 0x00408B70 PenguinPunchMinigame::UpdatePenguins
void PenguinPunchMinigame::UpdatePenguins(float dt, bool spawnNew)
{
    if (spawnNew && sent < config.penguinCount && spawnTimer >= spawnInterval) {
        SpawnPenguin(0.0f);
        spawnInterval = 2.0f;
        spawnTimer = 0.0f;
    } else {
        for (uint32_t i = 0; i < penguins.Count();) {
            PenguinPunchRecord* record = penguins[i];
            // Without new penguins the waiting ones stay where they are.
            record->Update(!spawnNew && record->state == PenguinPunchRecord::kState_Waiting ? 0.0f : dt);
            if (record->state == PenguinPunchRecord::kState_Gone ||
                record->state == PenguinPunchRecord::kState_Landed) {
                delete record;
                penguins.RemoveAt(i);
            } else {
                ++i;
            }
        }
    }
    spawnTimer += dt;
}

// @func 0x00408D78 PenguinPunchMinigame::UpdatePunchInput
void PenguinPunchMinigame::UpdatePunchInput()
{
    const AppPlayer& pad = GetAppRuntime().players[GetGame()->players[0].padIndex % kLocalPlayerCount];
    if (!penguin::ClipIdle(standIn))
        return;
    if (!(pad.inputFlags & kPad_Punch) || !(pad.inputMask & kPad_Punch))
        return;
    bool hit = false;
    for (PenguinPunchRecord* record : penguins)
        hit = record->TryPunch() || hit;
    if (hit) {
        PlayStandInClip(standIn, kClip_PunchHit);
        penguin::SetScriptTransform(standIn, kVar_Transform, kState_StandInHit);
    } else {
        PlayStandInClip(standIn, kClip_PunchMiss);
        penguin::SetScriptTransform(standIn, kVar_Transform, kState_StandInMiss);
    }
}

void PenguinPunchMinigame::PlaceStandIn()
{
    ape::world::ApeObj* start = penguin::FindPoint(config.playerStart);
    if (!start)
        return;
    const ape::Matrix34& at = start->GetLocal();
    if (standIn) {
        standIn->SetTransform(at);
        ShowEntity(standIn, true);
    }
    standInStart = at;
}

// @func 0x00409238 PenguinPunchMinigame::HandleGameMessage
bool PenguinPunchMinigame::HandleGameMessage(const Message& message)
{
    if (!goalFailed && owner && static_cast<goals::Goal*>(owner)->status == goals::kGoal_Failed)
        goalFailed = true;
    SlyGame* world = GetGame();

    if (message.type == kMsg_LateUpdate) {
        if (!CutsceneOrSequenceRunning(world)) {
            if (!countdownDone) {
                countdown -= message.dt;
                if (countdown <= 0.0f) {
                    // The game starts: the field is cleared and four
                    // penguins are already on their way.
                    hits = 0;
                    sent = 0;
                    while (penguins.Count() != 0) {
                        delete penguins[penguins.Count() - 1];
                        penguins.PopBack();
                    }
                    countdownDone = true;
                    hud::ShowTextByName(-1.0f, kHud_PunchCounter, nullptr, true);
                    RunGlobalScript(kScript_GameStart);
                    standIn->SetTransform(standInStart);
                    ShowEntity(standIn, true);
                    penguin::PlayClip(standIn, kClip_Start);
                    if (entity::EntityComponent* targeting = entity::EntityTargeting(standIn)) {
                        game::TargetingClearTargets(targeting);
                        targeting->SetOption(false);
                    }
                    for (int i = 0; i < 4; ++i)
                        SpawnPenguin(float(i) / 5.0f);
                    if (lifePopup) {
                        ShowPopup(lifePopup);
                        penguin::SetPopupVariant(lifePopup, 0);
                    }
                }
            }
        } else {
            // During the intro cutscene a penguin walks the spline.
            if (!demoStarted) {
                PenguinPunchRecord* record = SpawnPenguin(0.0f);
                UpdatePenguins(message.dt, false);
                record->state = PenguinPunchRecord::kState_Walking;
                demoStarted = true;
            }
            UpdatePenguins(message.dt * 0.95f, false);
            hits = 0;
            sent = 0;
            punched = 0;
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
    SetCounterText(kHud_PunchCounter, punched, 0);
    SetCounterText(kHud_PunchCounter, config.punchesNeeded, 1);

    if (!countdownDone || flags[0]) {
        // NOTE: re-sets the lost flags of a finished montage round (no effect).
        if (flags[0] && flags[2] && inMontage)
            flags[2] = flags[0] = 1;
        return true;
    }

    const float dt = message.dt;
    if (punched < config.punchesNeeded) {
        UpdatePenguins(dt, true);
        if (hits == config.lives) {
            if (!inMontage) {
                if (!goalFailed && owner && static_cast<goals::Goal*>(owner)->status != goals::kGoal_Failed &&
                    !flags[0]) {
                    hud::ShowByName(kHud_PunchCounter, false, true, false);
                    RunGlobalScript(kScript_GameEnd);
                    world->QueueCutscene(kCutscene_Lost, 0, false, nullptr, 0, 0, nullptr, false, false, false);
                    if (lifePopup)
                        lifePopup->SetEnabled(false, false);
                    flags[0] = 1;
                    flags[2] = 1;
                    resultPending = true;
                    goalFailed = true;
                }
            } else {
                flags[2] = 1;
                flags[0] = 1;
            }
        }
    } else {
        // Enough punches: the game ends once no penguin is in the air.
        bool idle = true;
        for (PenguinPunchRecord* record : penguins) {
            if (record->state > PenguinPunchRecord::kState_Waiting)
                idle = false;
        }
        if (!idle) {
            UpdatePenguins(dt, false);
        } else {
            if (!inMontage) {
                resultPending = true;
                if (game::JobManager* jobs = game::GetJobManager()) {
                    if (game::Episode* job = jobs->instance) {
                        // The job keeps the win count shared by the penguin games.
                        TextField text;
                        text.Clear();
                        text.uintValue = 1;
                        text.id = kVar_PenguinWins;
                        text.flagA = kBinding_UInt;
                        job->LoadText(text);
                        ++text.uintValue;
                        job->StoreText(text);
                        SetCounterText(kHud_ResultText, static_cast<int32_t>(text.uintValue), 0);
                        SetCounterText(kHud_ResultText, 6, 1);
                    }
                }
                world->QueueCutscene(kCutscene_Won, 0, false, nullptr, 0, 0, nullptr, false, false, false);
            }
            flags[0] = 1;
            flags[1] = 1;
            hud::ShowByName(kHud_PunchCounter, false, true, false);
            RunGlobalScript(kScript_GameEnd);
            if (lifePopup)
                lifePopup->SetEnabled(false, false);
        }
    }

    // The start banner, then the punches.
    if (startText && static_cast<hud::HudSubtitle*>(startText)->IsFinished()) {
        ReturnToIdle(standIn);
        UpdatePunchInput();
        return true;
    }
    if (!startText) {
        startText = hud::FindType4000(kHud_StartText);
        hud::ReshowText(-1.0f, startText, nullptr, true);
    } else {
        ReturnToIdle(standIn);
    }
    return true;
}

// @func 0x00409EF0 PenguinPunchMinigame::Slot28
void PenguinPunchMinigame::Slot28(float dt)
{
    SlyGame* world = GetGame();
    if (TimeInState(0) == 0.0f) {
        // First frame of the round: the stand-in at its start, five
        // penguins already walking.
        standIn->SetTransform(standInStart);
        ShowEntity(standIn, true);
        penguin::PlayClip(standIn, kClip_Start);
        SetTargetingEnabled(standIn, false);
        standIn->SetActive(true);
        if (entity::EntityComponent* body = standIn->GetComponent00())
            levels::ai::BodySetEnabled(body, false);
        penguin::SetPopupVariant(lifePopup, 0);
        for (int i = 0; i < 5; ++i)
            SpawnPenguin(float(i) / 5.0f);
        PlaceStandIn();
    }
    SetTargetingEnabled(standIn, false);
    SetTargetingEnabled(world->players[0].character, false);
    SetCounterText(kHud_PunchCounter, punched, 0);
    SetCounterText(kHud_PunchCounter, config.punchesNeeded, 1);

    if (punched < config.punchesNeeded) {
        UpdatePenguins(dt, true);
        // NOTE: the montage rounds always allow three misses.
        if (hits == 3) {
            flags[0] = 1;
            flags[2] = 1;
        }
    } else {
        bool idle = true;
        for (PenguinPunchRecord* record : penguins) {
            if (record->state > PenguinPunchRecord::kState_Waiting)
                idle = false;
        }
        if (!idle) {
            UpdatePenguins(dt, false);
        } else {
            if (!inMontage) {
                resultPending = true;
                if (!flags[0]) {
                    if (game::JobManager* jobs = game::GetJobManager()) {
                        if (game::Episode* job = jobs->instance) {
                            // The job keeps the win count shared by the penguin games.
                            TextField text;
                            text.Clear();
                            text.uintValue = 1;
                            text.id = kVar_PenguinWins;
                            text.flagA = kBinding_UInt;
                            job->LoadText(text);
                            ++text.uintValue;
                            job->StoreText(text);
                            SetCounterText(kHud_ResultText, static_cast<int32_t>(text.uintValue), 0);
                            SetCounterText(kHud_ResultText, 6, 1);
                        }
                    }
                    world->QueueCutscene(kCutscene_Won, 0, false, nullptr, 0, 0, nullptr, false, false, false);
                }
            }
            flags[0] = 1;
            flags[1] = 1;
            hud::ShowByName(kHud_PunchCounter, false, true, false);
            RunGlobalScript(kScript_GameEnd);
            if (lifePopup)
                lifePopup->SetEnabled(false, false);
        }
    }

    if (startText && introDone) {
        ReturnToIdle(standIn);
        UpdatePunchInput();
        if (lifePopup)
            ShowPopup(lifePopup);
    } else if (!startText) {
        startText = hud::FindType4000(kHud_StartText);
    } else {
        // The intro ends with the start clip.
        components::AnimComponent* anim = penguin::AnimOf(standIn);
        if (anim && !anim->IsLoopingLayer(0) && anim->IsDone(0, false)) {
            penguin::PlayClip(standIn, kClip_Idle);
            hud::ShowTextByName(-1.0f, kHud_PunchCounter, nullptr, true);
            RunGlobalScript(kScript_GameStart);
            introDone = true;
            if (lifePopup) {
                ShowPopup(lifePopup);
                penguin::SetPopupVariant(lifePopup, 0);
            }
        }
    }
    RefreshCamera();
    // The montage drives the game without the state machine update, so
    // the state timers advance here.
    for (float& time : m_times)
        time += dt;
}

} // namespace gameplay
} // namespace sly
