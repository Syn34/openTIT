// openTIT - Penguin dodge minigame (see MinigameClasses.h): penguins jump
// at the player along four lanes, the stick ducks into one of them.
#include "sly/gameplay/MinigameClasses.h"
#include "ape/core/ApeString.h"

#include "ape/level/ApeGuiFile.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/GameEvent.h"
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
constexpr uint32_t kHud_DodgeCounter = ape::NameHash("DodgeCounter");  // "dodged / needed" text
constexpr uint32_t kHud_StartText    = ape::NameHash("CountDown");  // type 0x4000 start banner
constexpr uint32_t kHud_ResultText   = 0x35B15B25u;
constexpr uint32_t kHud_MissCounter       = ape::NameHash("MissCounter");   // hit popups for three / five lives
constexpr uint32_t kHud_Lives5       = 0xD45C946Eu;
// Global scripts.
constexpr uint32_t kScript_GameStart = 0xCA4FE780u;
constexpr uint32_t kScript_GameEnd   = 0x7FAD07CEu;
// Cutscenes queued at the end.
constexpr uint32_t kCutscene_Lost = 0xA0A873A8u;
constexpr uint32_t kCutscene_Won  = 0x47DC3F4Cu;
// Point the player is put back on afterwards.
constexpr uint32_t kPoint_PlayerReturn = 0xEED2FB5Fu;
// Part of the player hidden while the stand-in plays (NOTE: name unknown).
constexpr uint32_t kPart_Hidden = ape::NameHash("CavemanCooperBone");
// Stand-in clips: one per lane to duck into, the start clip, idle, cheer
// and the hit reaction (played on the secondary layer).
constexpr uint32_t kClip_Duck[4] = {ape::NameHash("HighKnee_Dodge_Right"), ape::NameHash("HighKnee_Dodge_Left"), ape::NameHash("HighKnee_Dodge_Down"), ape::NameHash("HighKnee_Dodge_Up")};
constexpr uint32_t kClip_Start = 0x3346E968u;
constexpr uint32_t kClip_Idle  = ape::NameHash("HighKnee_Idle");
constexpr uint32_t kClip_Cheer = ape::NameHash("GettingStronger_Idle");
constexpr uint32_t kClip_Hit   = ape::NameHash("HighKnee_HitReact");
constexpr uint32_t kLayer_Reaction = ape::NameHash("UpperBody");
// Penguin clips, anim script variable and states.
constexpr uint32_t kClip_PenguinSpawn  = ape::NameHash("JumpAir");
constexpr uint32_t kClip_PenguinBounce = 0x69CEFD78u;
constexpr uint32_t kDef_NoSpawnClip    = 0x4DA8BFF0u;
constexpr uint32_t kVar_PenguinTransform = ape::NameHash("Matrix");
constexpr uint32_t kState_PenguinSpawned = ape::NameHash("dodgeair");
constexpr uint32_t kState_PenguinHit     = ape::NameHash("dodgeHit");

constexpr float kStickDeadZone = 0.2f;
constexpr float kFloorHeight = 1.2f;
constexpr float kGravity = 5.0f;
constexpr float kLaunchSpeed = 4.0f;
constexpr ape::Vec3 kAxisX = {1.0f, 0.0f, 0.0f, 0.0f};
constexpr ape::Vec3 kAxisY = {0.0f, 1.0f, 0.0f, 0.0f};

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

void SetTargetingEnabled(entity::Entity* entity, bool enabled)
{
    if (entity::EntityComponent* targeting = entity::EntityTargeting(entity))
        targeting->SetOption(enabled);
}

void SetBodyEnabled(entity::Entity* entity, bool enabled)
{
    if (entity::EntityComponent* body = entity->GetComponent00())
        levels::ai::BodySetEnabled(body, enabled);
}

void ShowEntity(entity::Entity* entity, bool visible)
{
    entity->SetVisible(visible, true, true, true);
}

void ShowPart(entity::Entity* entity, uint32_t part, bool visible)
{
    if (entity::Entity* child = entity->FindDescendant(part))
        ShowEntity(child, visible);
}

// Rotation of the axis-angle pair (unit `axis`, `angle` radians).
ape::Quat AxisAngle(const ape::Vec3& axis, float angle)
{
    const float half = angle * 0.5f;
    const float s = ape::FastSin(half);
    return {axis.x * s, axis.y * s, axis.z * s, ape::FastCos(half)};
}

void NormalizeQuat(ape::Quat& q)
{
    const float inv = 1.0f / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    q.x *= inv;
    q.y *= inv;
    q.z *= inv;
    q.w *= inv;
}

} // namespace

// ===========================================================================
// The thrown penguins

// @func 0x003FF920 PenguinDodgeRecord::Init
void PenguinDodgeRecord::Init(const PenguinDodgeConfig& config, PenguinDodgeMinigame* owner, uint32_t def,
                              uint32_t from, uint32_t to, int32_t laneIndex)
{
    std::memcpy(configCopy, &config, sizeof(configCopy));
    game = owner;
    timer = 0.0f;
    duration = 0.0f;
    jumpHeight = 0.0f;
    if (entity)
        entity->flags2 |= entity::kEnt2_NoUpdate;
    target = penguin::FindPoint(to);
    source = penguin::FindPoint(from);
    if (def != 0 && source) {
        const ape::Matrix34 start = source->GetLocal();
        entity = penguin::SpawnActor(def, "PenguinDodge", start);
        if (entity) {
            ShowEntity(entity, true);
            entity->SetTransform(start);
            if (def != kDef_NoSpawnClip)
                penguin::PlayClip(entity, kClip_PenguinSpawn);
        }
    }
    lane = laneIndex;
    state = kState_Spawned;
    if (entity)
        penguin::SetScriptTransform(entity, kVar_PenguinTransform, kState_PenguinSpawned);
}

void PenguinDodgeRecord::Launch(int32_t newState, float flightTime, const ape::Vec3& launchVelocity)
{
    velocity = launchVelocity;
    timer = 0.0f;
    duration = flightTime;
    state = newState;
    position = entity->Position();
}

// @func 0x00400728 PenguinDodgeRecord::UpdateJump
void PenguinDodgeRecord::UpdateJump(float dt)
{
    if (!target || !entity || !source)
        return;
    timer += dt;
    const float t = std::min(timer / duration, 1.0f);

    // Along the line between the points, with a parabola of `jumpHeight`
    // on top, turning from the start point's orientation to the end's.
    const ape::Matrix34& from = source->GetLocal();
    const ape::Matrix34& to = target->GetLocal();
    ape::Vec3 next;
    next.x = from.translation.x + (to.translation.x - from.translation.x) * t;
    next.z = from.translation.z + (to.translation.z - from.translation.z) * t;
    const float arc = (t - 0.5f) * 2.0f;
    next.y = jumpHeight * (1.0f - arc * arc) + from.translation.y + (to.translation.y - from.translation.y) * t;
    next.pad = 0.0f;

    ape::Quat qa, qb;
    ape::QuatFromMatrix34(qa, from);
    ape::QuatFromMatrix34(qb, to);
    if (qa.x * qb.x + qa.y * qb.y + qa.z * qb.z + qa.w * qb.w < 0.0f)
        qb = {-qb.x, -qb.y, -qb.z, -qb.w};
    orientation = {qa.x + (qb.x - qa.x) * t, qa.y + (qb.y - qa.y) * t, qa.z + (qb.z - qa.z) * t,
                   qa.w + (qb.w - qa.w) * t};
    NormalizeQuat(orientation);

    ape::Matrix34 m;
    ape::Matrix34FromQuat(m, orientation, next);
    const float invDt = 1.0f / dt;
    velocity = {(next.x - position.x) * invDt, (next.y - position.y) * invDt, (next.z - position.z) * invDt, 0.0f};
    position = next;
    entity->SetTransform(m);

    // Where the penguin leaves after a hit or a deflection, from the
    // jump's orientation: sideways lanes along x, the others along y.
    auto launchAlong = [&](const ape::Vec3& dir) {
        return ape::Vec3{dir.x * kLaunchSpeed, dir.y * kLaunchSpeed + kLaunchSpeed, dir.z * kLaunchSpeed, 0.0f};
    };
    const ape::Vec3 tiltedBack = {kAxisY.x * 0.3f - m.yAxis.x, kAxisY.y * 0.3f - m.yAxis.y,
                                  kAxisY.z * 0.3f - m.yAxis.z, 0.0f};

    // Each lane checks the dodge inside its own window; after the window
    // closes an unresolved penguin is checked once more.
    struct Window { float from, to, late; };
    static const Window kWindows[8] = {
        {0.71f, 0.82f, 0.82f}, {0.73f, 0.784f, 0.78f}, {0.70f, 0.80f, 0.80f}, {0.75f, 0.80f, 0.80f},
        {0.667f, 0.784f, 0.784f}, {0.71f, 0.82f, 0.82f}, {0.75f, 0.90f, 0.90f}, {0.96f, 1.0f, 0.96f},
    };
    if (lane >= 0 && lane < 8) {
        const Window& w = kWindows[lane];
        if ((t >= w.from && t <= w.to) || (t > w.late && !resolved)) {
            resolved = true;
            const ape::Vec3& launchDir = (lane == 2 || lane == 7) ? m.yAxis
                                       : (lane == 3 || lane == 6) ? tiltedBack
                                                                  : m.xAxis;
            if (lane >= 4) {
                // Deflected lanes (never set by the dodge game itself).
                if (game->deflectLane == lane) {
                    Launch(kState_Dodged, 0.0f, launchAlong(launchDir));
                    ++game->dodged;
                    penguin::RandomPair(-6.0f, 6.0f, spinXRate, -6.0f, 6.0f, spinYRate);
                    return;
                }
            } else if (game->duckLane != lane) {
                // The player is not in the lane the penguin aims at: hit.
                Launch(kState_HitPlayer, 2.0f, launchAlong(launchDir));
                if (components::AnimComponent* anim = penguin::AnimOf(game->standIn))
                    anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Hit, kLayer_Reaction, false, 0);
                ++game->hits;
                penguin::SetPopupVariant(game->lifePopup, game->hits);
                goals::GoalPenguinMontageGame::s_roundLost = true;
                penguin::RandomPair(-6.0f, 6.0f, spinXRate, -6.0f, 6.0f, spinYRate);
                penguin::PlayClip(entity, kClip_PenguinBounce);
                penguin::SetScriptTransform(entity, kVar_PenguinTransform, kState_PenguinHit);
                return;
            }
        }
    }

    if (t == 1.0f) {
        // Landed: the penguins the player ducked away from count as dodged.
        if (lane < 4) {
            Launch(kState_Dodged, 2.0f, velocity);
            ++game->dodged;
        } else {
            Launch(kState_HitPlayer, 2.0f, velocity);
            ++game->hits;
            goals::GoalPenguinMontageGame::s_roundLost = true;
        }
        penguin::RandomPair(-2.0f, 2.0f, spinXRate, -1.0f, 1.0f, spinYRate);
    }
}

void PenguinDodgeRecord::Fly(float dt, bool bounceClip)
{
    timer += dt;
    if (timer > duration) {
        timer = 0.0f;
        duration = 0.0f;
        state = kState_Done;
    }
    position.x += velocity.x * dt;
    position.y += velocity.y * dt;
    position.z += velocity.z * dt;
    velocity.y -= dt * kGravity;
    spinX += spinXRate * dt;
    spinY += spinYRate * dt;
    if (position.y < kFloorHeight && velocity.y < 0.0f) {
        if (bounceClip && lane < 4)
            penguin::PlayClip(entity, kClip_PenguinBounce);
        velocity.y = -velocity.y;
        position.y = kFloorHeight;
        if (spinXRate < 0.0f)
            spinXRate = -spinXRate;
    }
    // Tumble: pitch about x, then yaw about y, on top of the jump's
    // final orientation.
    ape::Quat tumble, q;
    ape::QuatMul(tumble, AxisAngle(kAxisY, spinY), AxisAngle(kAxisX, -spinX));
    ape::QuatMul(q, tumble, orientation);
    NormalizeQuat(q);
    ape::Matrix34 m;
    ape::Matrix34FromQuat(m, q, position);
    entity->SetTransform(m);
}

// @func 0x003FFFF0 PenguinDodgeRecord::UpdateDodgedFlight
void PenguinDodgeRecord::UpdateDodgedFlight(float dt)
{
    Fly(dt, true);
}

// @func 0x004003A0 PenguinDodgeRecord::UpdateHitFlight
void PenguinDodgeRecord::UpdateHitFlight(float dt)
{
    Fly(dt, false);
}

// ===========================================================================
// The game

// @func 0x004015D0 PenguinDodgeMinigame::PenguinDodgeMinigame
PenguinDodgeMinigame::PenguinDodgeMinigame(SlyGame* gameIn, const void* configWords, uint32_t scriptLibrary,
                                           void* ownerIn)
    : PenguinMinigame(gameIn, scriptLibrary, static_cast<const PenguinDodgeConfig*>(configWords)->scriptName,
                      ownerIn)
{
    std::memcpy(&config, configWords, sizeof(config));
    standInStart = ape::world::kWorldIdentity;
    // NOTE: the meaning of flags1C bit 12 is unknown.
    flags1C |= 0x1000u;
}

// @func 0x00405490 PenguinDodgeMinigame::FrameCallback
void PenguinDodgeMinigame::FrameCallback(void*, void*) {}

// @func 0x00401760 PenguinDodgeMinigame::Reset
void PenguinDodgeMinigame::Reset()
{
    countdown = 0.25f;
    field_36 = 0;
    startClipDone = false;
    goalFailed = false;
    countdownDone = false;
    PenguinMinigame::Reset();

    if (game::JobManager* jobs = game::GetJobManager()) {
        if (game::Episode* job = jobs->instance) {
            TextField text;
            text.Clear();
            job->StoreText(text);
        }
    }
    if (standIn && inMontage)
        penguin::Retire(standIn);

    SlyGame* world = GetGame();
    if (entity::Entity* player = world->PlayerCharacter()) {
        if (!inMontage) {
            standIn = player;
        } else if (player->def && player->def->nameHash) {
            // NOTE: the console names the montage's placement "PenguinBalance".
            standIn = penguin::SpawnActor(player->def->nameHash, "PenguinBalance", player->transform);
        }
        if (entity::EntityComponent* targeting = entity::EntityTargeting(player)) {
            game::TargetingClearTargets(targeting);
            targeting->SetOption(false);
        }
        player->AddRef();
        player->SetActive(true);
        SetBodyEnabled(player, false);
        if (standIn) {
            SetTargetingEnabled(standIn, false);
            standIn->SetActive(true);
            SetBodyEnabled(standIn, false);
            SetTargetingEnabled(standIn, false);
        }
    }

    if (entity::GameCamera* camera = world->camera) {
        cameraMode = penguin::CreateCamera(camera, config.cameraName, config.cameraFov);
        camera->PushMode(config.cameraBlend, cameraMode, false);
    }
    SetHudCounterVisible(true);
    placePending = true;

    gui = new ape::ApeGuiFile("UI_Minigame", "Scripts/UI/GettingStronger.xml");
    gui->AddLoadRef();

    for (PenguinDodgeRecord* record : penguins)
        delete record;
    penguins.Clear();
    thrown = dodged = hits = 0;
    throwInterval = throwTimer = 0.0f;
    startText = nullptr;
    introDone = false;
    flags[0] = 0;
    flags[1] = 0;
    flags[2] = 0;
    running = true;
    if (hud::HudObject* popup = hud::Find(config.lives == 5 ? kHud_Lives5 : kHud_MissCounter))
        lifePopup = (popup->typeFlags & hud::kHud_Popup) ? popup : nullptr;
}

// @func 0x00402218 PenguinDodgeMinigame::CleanUp
void PenguinDodgeMinigame::CleanUp()
{
    PenguinMinigame::CleanUp();
    if (!running)
        return;
    running = false;
    if (gui)
        gui->Release();
    gui = nullptr;

    SlyGame* world = GetGame();
    if (cameraMode) {
        if (world->camera)
            world->camera->RemoveMode(-1.0f, cameraMode);
        delete cameraMode;
        cameraMode = nullptr;
    }

    entity::Entity* player = world->PlayerCharacter();
    if (player) {
        SetTargetingEnabled(player, true);
        player->SetActive(false);
        player->Release(false);
        SetBodyEnabled(player, true);
        SetTargetingEnabled(player, true);
        if (ape::world::ApeObj* point = penguin::FindPoint(kPoint_PlayerReturn)) {
            if (!inMontage)
                player->SetPosition(point->GetLocal().translation);
        }
    }
    RunGlobalScript(kScript_GameEnd);
    hud::ShowSubtitleByName(kHud_StartText, false, true, false);
    startText = nullptr;
    hits = thrown = dodged = 0;
    for (PenguinDodgeRecord* record : penguins)
        delete record;
    penguins.Clear();
    introDone = false;
    if (player)
        ShowPart(player, kPart_Hidden, true);
    if (standIn && inMontage)
        penguin::Retire(standIn);
    if (lifePopup)
        lifePopup->SetEnabled(false, false);
}

// @func 0x00402810 PenguinDodgeMinigame::RefreshCamera
void PenguinDodgeMinigame::RefreshCamera()
{
    if (cameraMode)
        penguin::AimCamera(cameraMode, config.cameraName, config.cameraFov);
}

// @func 0x00402970 PenguinDodgeMinigame::UpdateDodgeInput
void PenguinDodgeMinigame::UpdateDodgeInput()
{
    float x = 0.0f, y = 0.0f;
    const float magnitude = penguin::ReadStick(GetGame(), x, y);
    // A new duck only starts once the current clip loops or has ended.
    if (!penguin::ClipIdle(standIn))
        return;
    if (magnitude <= kStickDeadZone) {
        heldLane = -1;
        duckLane = -1;
        return;
    }
    int lane;
    if (std::fabs(x) < std::fabs(y))
        lane = y > 0.0f ? 2 : 3;
    else
        lane = x > 0.0f ? 1 : 0;
    if (duckLane == lane || heldLane == lane)
        return;
    penguin::PlayClip(standIn, kClip_Duck[lane]);
    penguin::StopLayer(standIn, kLayer_Reaction);
    deflectLane = -1;
    duckLane = lane;
    heldLane = lane;
}

// @func 0x00402FE0 PenguinDodgeMinigame::ThrowPenguin
PenguinDodgeRecord* PenguinDodgeMinigame::ThrowPenguin()
{
    auto* record = new PenguinDodgeRecord();
    record->configCopy[17] = 3;
    penguins.PushBack(record);
    ++thrown;
    const int lane = penguin::RandomIndex(4);
    record->Init(config, this, PenguinDodgeRecord::kDef, config.laneStart[lane], config.laneEnd[lane], lane);
    throwTimer = 0.0f;
    // Flag the moments a third and two thirds of the penguins are out.
    const int third = config.penguinCount / 3;
    const int twoThirds = (config.penguinCount * 2) / 3;
    if (thrown == third || thrown == twoThirds)
        flags[3] = 1;
    return record;
}

// @func 0x00403270 PenguinDodgeMinigame::UpdatePenguins
void PenguinDodgeMinigame::UpdatePenguins(float dt)
{
    const bool allThrown = thrown >= config.penguinCount;
    if (!allThrown && throwTimer >= throwInterval && dodged < config.dodgesNeeded) {
        ThrowPenguin();
        throwInterval = 2.0f;
        throwTimer = 0.0f;
    } else {
        for (uint32_t i = 0; i < penguins.Count();) {
            PenguinDodgeRecord* record = penguins[i];
            if (dodged >= config.dodgesNeeded && record->state < PenguinDodgeRecord::kState_HitPlayer)
                record->state = PenguinDodgeRecord::kState_Done;
            switch (record->state) {
            case PenguinDodgeRecord::kState_Dodged:
                record->UpdateDodgedFlight(dt);
                break;
            case PenguinDodgeRecord::kState_HitPlayer:
                record->UpdateHitFlight(dt);
                break;
            case PenguinDodgeRecord::kState_Jumping:
                record->UpdateJump(dt);
                break;
            case PenguinDodgeRecord::kState_Ready:
                record->timer = 0.0f;
                record->duration = 2.0f;
                record->jumpHeight = record->lane == 3 ? 0.1f : 1.0f;
                record->state = PenguinDodgeRecord::kState_Jumping;
                break;
            case PenguinDodgeRecord::kState_Spawned:
                record->resolved = false;
                record->state = PenguinDodgeRecord::kState_Ready;
                break;
            default:
                break;
            }
            if (record->state == PenguinDodgeRecord::kState_Done) {
                delete record;
                penguins.RemoveAt(i);
            } else {
                ++i;
            }
        }
    }
    throwTimer += dt;
}

void PenguinDodgeMinigame::ReturnToIdle()
{
    if (!penguin::ClipEnded(standIn))
        return;
    float x, y;
    const float magnitude = penguin::ReadStick(GetGame(), x, y);
    penguin::PlayClip(standIn, kClip_Idle);
    penguin::StopLayer(standIn, kLayer_Reaction);
    duckLane = -1;
    deflectLane = -1;
    if (magnitude <= kStickDeadZone)
        heldLane = -1;
}

void PenguinDodgeMinigame::PlaceStandIn()
{
    ape::world::ApeObj* point = penguin::FindPoint(config.playerStart);
    if (!point)
        return;
    const ape::Matrix34& at = point->GetLocal();
    if (standIn) {
        standIn->SetTransform(at);
        ShowEntity(standIn, true);
        ShowPart(standIn, kPart_Hidden, false);
    }
    standInStart = at;
}

// @func 0x004034F0 PenguinDodgeMinigame::HandleGameMessage
bool PenguinDodgeMinigame::HandleGameMessage(const Message& message)
{
    SlyGame* world = GetGame();
    if (!goalFailed && owner && static_cast<goals::Goal*>(owner)->status == goals::kGoal_Failed)
        goalFailed = true;

    if (message.type == kMsg_LateUpdate) {
        // Count down to the start, then put the stand-in in place.
        if (!CutsceneOrSequenceRunning(world) && !countdownDone) {
            countdown -= message.dt;
            if (countdown <= 0.0f) {
                countdownDone = true;
                hud::ShowTextByName(-1.0f, kHud_DodgeCounter, nullptr, true);
                RunGlobalScript(kScript_GameStart);
                standIn->SetTransform(standInStart);
                ShowEntity(standIn, true);
                duckLane = -1;
                deflectLane = -1;
                introDone = false;
                ShowPart(standIn, kPart_Hidden, false);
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
    SetCounterText(kHud_DodgeCounter, dodged, 0);
    SetCounterText(kHud_DodgeCounter, config.dodgesNeeded, 1);

    if (flags[0]) {
        // NOTE: re-sets the lost flags of a finished montage round (no effect).
        if (flags[2] && inMontage)
            flags[2] = flags[0] = 1;
        return true;
    }
    if (!countdownDone || CutsceneOrSequenceRunning(world))
        return true;

    if (!introDone) {
        const bool startOver = startClipDone && startText &&
                               static_cast<hud::HudSubtitle*>(startText)->IsFinished() &&
                               penguin::AnimOf(standIn) && penguin::ClipIdle(standIn);
        if (!startOver) {
            if (!startText) {
                // The start banner while the stand-in plays its start clip.
                startText = hud::FindSubtitle(kHud_StartText);
                hud::ReshowText(-1.0f, startText, nullptr, true);
                if (standIn) {
                    penguin::PlayClip(standIn, kClip_Start);
                    penguin::StopLayer(standIn, kLayer_Reaction);
                }
            } else if (penguin::ClipEnded(standIn)) {
                penguin::PlayClip(standIn, kClip_Idle);
                penguin::StopLayer(standIn, kLayer_Reaction);
                duckLane = deflectLane = heldLane = -1;
                startClipDone = true;
            }
            return true;
        }
    }

    introDone = true;
    ReturnToIdle();
    const float dt = message.dt;
    if (dodged < config.dodgesNeeded) {
        UpdatePenguins(dt);
        UpdateDodgeInput();
        if (hits == config.lives) {
            if (!inMontage) {
                if (!goalFailed && owner && static_cast<goals::Goal*>(owner)->status != goals::kGoal_Failed &&
                    !flags[0]) {
                    hud::ShowByName(kHud_DodgeCounter, false, true, false);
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
    } else if (penguins.Count() == 0 ||
               (penguins[0]->state == PenguinDodgeRecord::kState_Dodged && penguins[0]->timer > 1.0f)) {
        // Every dodge done and the last penguin gone (or well away): won.
        if (!inMontage) {
            resultPending = true;
            if (!flags[0]) {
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
                world->QueueCutscene(kCutscene_Won, 0, false, nullptr, 0, 0, nullptr, false, false, false);
            }
        }
        flags[0] = 1;
        flags[1] = 1;
        hud::ShowByName(kHud_DodgeCounter, false, true, false);
        RunGlobalScript(kScript_GameEnd);
        if (lifePopup)
            lifePopup->SetEnabled(false, false);
    } else {
        if (!cheered) {
            cheered = true;
            penguin::PlayClip(standIn, kClip_Cheer);
        }
        UpdatePenguins(dt);
        UpdateDodgeInput();
    }
    return true;
}

// @func 0x00404450 PenguinDodgeMinigame::Slot28
void PenguinDodgeMinigame::Slot28(float dt)
{
    SlyGame* world = GetGame();
    if (TimeInState(0) == 0.0f) {
        // First frame of the round: the stand-in starts at the start point.
        SetTargetingEnabled(standIn, false);
        penguin::SetPopupVariant(lifePopup, 0);
        standIn->SetTransform(standInStart);
        ShowEntity(standIn, true);
        standIn->SetActive(true);
        SetBodyEnabled(standIn, false);
        duckLane = -1;
        deflectLane = -1;
        introDone = false;
        ShowPart(standIn, kPart_Hidden, false);
        PlaceStandIn();
    }
    SetTargetingEnabled(standIn, false);
    SetTargetingEnabled(world->PlayerCharacter(), false);
    SetCounterText(kHud_DodgeCounter, dodged, 0);
    SetCounterText(kHud_DodgeCounter, config.dodgesNeeded, 1);

    bool play = introDone;
    if (!play && startClipDone && startText && penguin::AnimOf(standIn) && penguin::ClipIdle(standIn))
        play = true;
    if (!play) {
        if (!startText) {
            startText = hud::FindSubtitle(kHud_StartText);
            if (standIn) {
                penguin::PlayClip(standIn, kClip_Start);
                penguin::StopLayer(standIn, kLayer_Reaction);
            }
        } else if (penguin::ClipEnded(standIn)) {
            penguin::PlayClip(standIn, kClip_Idle);
            penguin::StopLayer(standIn, kLayer_Reaction);
            hud::ShowTextByName(-1.0f, kHud_DodgeCounter, nullptr, true);
            RunGlobalScript(kScript_GameStart);
            duckLane = deflectLane = heldLane = -1;
            startClipDone = true;
            if (lifePopup) {
                ShowPopup(lifePopup);
                penguin::SetPopupVariant(lifePopup, 0);
            }
        }
    } else {
        introDone = true;
        ReturnToIdle();
        if (dodged < config.dodgesNeeded) {
            if (lifePopup)
                ShowPopup(lifePopup);
            UpdatePenguins(dt);
            UpdateDodgeInput();
            // NOTE: the montage rounds always allow three hits.
            if (hits == 3) {
                flags[0] = 1;
                flags[2] = 1;
            }
        } else if (penguins.Count() == 0) {
            if (!inMontage) {
                resultPending = true;
                if (!flags[0]) {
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
                    world->QueueCutscene(kCutscene_Won, 0, false, nullptr, 0, 0, nullptr, false, false, false);
                }
            }
            flags[0] = 1;
            flags[1] = 1;
            hud::ShowByName(kHud_DodgeCounter, false, true, false);
            RunGlobalScript(kScript_GameEnd);
            if (lifePopup)
                lifePopup->SetEnabled(false, false);
        } else {
            if (!cheered) {
                cheered = true;
                penguin::PlayClip(standIn, kClip_Cheer);
            }
            UpdatePenguins(dt);
            UpdateDodgeInput();
        }
    }
    RefreshCamera();
    // The montage drives the game without the state machine update, so
    // the state timers advance here.
    for (float& time : m_times)
        time += dt;
}

// @func 0x004051E0 PenguinDodgeMinigame::Slot23
void PenguinDodgeMinigame::Slot23()
{
    flags[3] = 0;
    hud::ShowTextByName(-1.0f, kHud_DodgeCounter, nullptr, true);
    ShowEntity(standIn, true);
    ShowPart(standIn, kPart_Hidden, false);
    entity::GameCamera* camera = GetGame()->camera;
    if (camera && !camera->HasMode(cameraMode))
        camera->PushMode(-1.0f, cameraMode, false);
}

// @func 0x00405358 PenguinDodgeMinigame::Slot24
void PenguinDodgeMinigame::Slot24()
{
    if (!running)
        return;
    GetGame()->RemoveCallback(0, this, nullptr);
    hud::ShowByName(kHud_DodgeCounter, false, true, false);
    RunGlobalScript(kScript_GameEnd);
    ShowEntity(standIn, false);
    entity::GameCamera* camera = GetGame()->camera;
    if (camera && camera->HasMode(cameraMode))
        camera->RemoveMode(-1.0f, cameraMode);
}

} // namespace gameplay
} // namespace sly
