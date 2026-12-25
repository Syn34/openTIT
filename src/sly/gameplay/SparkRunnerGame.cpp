// openTIT - The Spark Runner hacking game (SparkRunnerGame, the level game
// mode 2): the tilted board, rails and rail jumps, the trail ribbon, the
// top-down camera, the countdown, pause overlay and high scores.
#include "sly/gameplay/MinigameClasses.h"

#include "agl/AglDrawList.h"
#include "agl/AglResources.h"
#include "agl/AglTexture.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/core/ApeString.h"
#include "ape/core/ApeSystem.h"
#include "ape/input/ApeInputDevice.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeWorldHooks.h"
#include "sly/camera/CameraHooks.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/PropEntities.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/GameEvent.h"
#include "sly/game/GamePlayer.h"
#include "sly/game/GameScripts.h"
#include "sly/game/LevelParams.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/WorldInterface.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudSubtitle.h"
#include "sly/gameplay/BvpTuning.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/tuning/GameTuning.h"
#include "sly/tuning/RemoteItemTuning.h"

#include <cfloat>
#include <cmath>
#include <cstring>

namespace sly {
namespace gameplay {

float g_sparkRunnerRailSpeed = 0.0f;
float SparkRunnerGame::s_savedHudCollectLifetime = 0.0f;

namespace {

enum SparkRunnerState : uint8_t {
    kState_Setup = 0,       // camera, ball physics and sounds
    kState_Start = 1,       // arcade levels wait on the pause overlay, others count down
    kState_Rolling = 2,     // the ball rolls on the tilted board
    kState_ToRail = 3,      // the ball is pulled onto the rail it came close to
    kState_OnRail = 4,      // the ball rides the rail
    kState_Jumping = 5,     // the ball flies to the rail picked with a flick
    kState_Fallen = 6,      // the ball fell off the board (non-arcade levels)
    kState_Paused = 7,      // arcade pause overlay ("press X to play")
    kState_HighScore = 8,   // initials entry
    kState_Leave = 9,
    kState_Resume = 10,     // short wait before the countdown
    kState_Countdown = 11,
    kState_Won = 12,        // the exit was reached
};

constexpr uint32_t kTypeBit_Ball = 7;                   // RigidProp
constexpr uint32_t kDef_Exit = ape::NameHash("BowlCupFinishA");  // NOTE: entity the ball has to reach
constexpr uint32_t kGoal_RoundWon = 0x14FBCu;           // tracked goal name (and exit script state)
constexpr uint32_t kHud_PlayHud = ape::NameHash("FX_PS3Controller");  // NOTE: name not recovered (shown while playing)
constexpr uint32_t kHud_Score = ape::NameHash("PointCounter");
constexpr uint32_t kHud_PauseOverlay = ape::NameHash("ScoreMenu");
constexpr uint32_t kHud_StartText = ape::NameHash("CountDown");
constexpr uint32_t kHud_C0E4A7C9 = ape::NameHash("AlterEgo_BentleyPOW");
constexpr float kTrailPointTime = 0.99f / 60.0f;   // just under a frame, so that 60 fps adds one each frame
constexpr uint32_t kTexture_Trail = ape::NameHash("TrailA_C.tga");
constexpr uint32_t kSpawnGroup_Bonus = ape::NameHash("SSpawnerGroup_Mask");  // NOTE: names from use
constexpr uint32_t kSpawnPoint_Bonus = ape::NameHash("SentitySpawner_Mask_HID_3");
constexpr uint32_t kScript_BonusUnlocked = ape::NameHash("SparkRunnerMaskCreated");
constexpr uint32_t kScript_HighScore = ape::NameHash("SparkRunnerHighScore");
constexpr uint32_t kScript_JumpMarker = ape::NameHash("Jump_FX");
constexpr uint32_t kMarker_Init = ape::NameHash("Spawn");
constexpr uint32_t kMarker_Show = 0x0026D2FDu;
constexpr uint32_t kMarker_Hide = 0x0021D542u;
constexpr uint32_t kMarkerVar_ObjectA = ape::NameHash("SparkGrindArcA");
constexpr uint32_t kMarkerVar_ObjectB = ape::NameHash("SparkGrindArcB");
constexpr uint32_t kMarkerVar_Scale = ape::NameHash("EffectScale");
constexpr uint32_t kBall_Fell = ape::NameHash("Death");
constexpr uint32_t kBall_FellDone = ape::NameHash("Destroy");
constexpr uint32_t kBall_OnRail = ape::NameHash("grind_on");
constexpr uint32_t kBall_LeaveRail = ape::NameHash("grind_off");
constexpr uint32_t kBallVar_Input = ape::NameHash("InputIndicator");
constexpr uint32_t kBallVar_InputScale = ape::NameHash("InputIndicatorScale");
constexpr uint32_t kBallVar_RailDir = ape::NameHash("GrindSparks");
constexpr uint32_t kEvent_Started = 0x08B95E45u;
constexpr uint32_t kSound_AtEntity = 0x7641A763u;
constexpr uint32_t kLevel_FrontEnd = ape::NameHash("FrontEnd");
constexpr uint32_t kLevelFlag_KeepScore = 1u << 20;     // NOTE: names from use
constexpr uint32_t kLevelFlag_Arcade = 1u << 21;
constexpr uint32_t kPad_Quit = 0x40u;
constexpr uint32_t kPad_Play = 0x80u;
constexpr float kFallHeight = -50.0f;
constexpr float kCameraSideShift = 20.0f;
constexpr float kDefaultFov = 45.0f;
constexpr float kShortDelay = 0.1f;
constexpr float kStartTextDelay = 0.8f;
constexpr float kAttachParamLimit = 0.5f;
constexpr float kBonusPerSecond = 10.0f;
constexpr int kTableRows = 5;
constexpr int kLetters = 4;
const uint8_t kNoTint[4] = {0, 0, 0, 0};                // 0x01164CA4
constexpr ape::xml::Color8 kWhite{0xFF, 0xFF, 0xFF, 0xFF};

// Axis vectors of the engine (0x01164B50.. on the console).
const ape::Vec3 kZero{0.0f, 0.0f, 0.0f, 0.0f};
const ape::Vec3 kUp{0.0f, 1.0f, 0.0f, 0.0f};
// Directions of the four jump markers: up, down, left and right on the
// stick (0x00F65808: 0x01164B70, 0x01164BA0, 0x01164B50, 0x01164B80).
const ape::Vec3 kJumpDirections[SparkRunnerGame::kJumpMarkers] = {
    {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f, 0.0f}};

const LevelParams* Level() { return g_game ? g_game->levelParams : nullptr; }

bool LevelFlag(uint32_t flag)
{
    const LevelParams* level = Level();
    return level && (level->flags & flag) != 0;
}

bool PadPressed(const AppPlayer& pad, uint32_t button)
{
    return (pad.inputFlags & button) != 0 && (pad.inputMask & button) != 0;
}

bool CutsceneOrSequence() { return g_game->cutsceneQueue.Count() != 0 || AnySequenceRunning(); }

ape::Vec3 Scaled(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
ape::Vec3 Sum(const ape::Vec3& a, const ape::Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
ape::Vec3 Difference(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(const ape::Vec3& v) { return std::sqrt(Dot(v, v)); }

// The countdown goal (JobManager +0x50), when one runs.
goals::GoalTimer* TimerGoal()
{
    return static_cast<goals::GoalTimer*>(game::GetJobManager()->timerGoal);
}

void PauseTimer()
{
    if (goals::GoalTimer* timer = TimerGoal())
        timer->paused = true;
}

// Starts the job of episode `name` and plays its first player goal.
void StartEpisode(uint32_t name)
{
    game::JobManager* jobs = game::GetJobManager();
    const uint32_t index = jobs->EpisodeIndex(name);
    if (index == uint32_t(-1))
        return;
    jobs->StartJob(index);
    if (goals::Goal* goal = game::PlayerGoalAt(0))
        jobs->PlayGoal(goal, true, false);
}

void ShowElement(uint32_t name) { hud::ShowTextByName(-1.0f, name, nullptr, true, false, nullptr, kNoTint); }
void HideElement(uint32_t name) { hud::ShowByName(name, false, true, false); }

// The ball's physics body (the prop's rigid body).
void* BallBody(entity::RigidProp* ball) { return ball->GetRigidBody(); }

void StopBall(void* body) { entity::RigidBodySetLinearVelocity(body, kZero); }

// Gravity of the board: that of the whole physics world (hkpWorld::setGravity).
void SetBoardGravity(void* body, const ape::Vec3& gravity) { entity::RigidBodySetWorldGravity(body, gravity); }

} // namespace

// @func 0x003E43B0 SparkRunnerGame::PrepareRender
// The trail ribbon: one strip from the newest point back, half the ball's
// bounding radius wide on either side, across the trail in the ground plane,
// added to the picture behind it. Alpha follows each point's
// strength (x256, clamped to 0..255); texture v runs 0 at the newer point to
// 1 at the older one.
void SparkRunnerGame::PrepareRender()
{
    entity::Entity* ball = GetGame()->players[0].character;
    if (!ball || !ball->HasTypeBit(kTypeBit_Ball))
        return;
    if (!trailMaterial) {
        if (agl::AglTexture* texture = agl::FindTexture(kTexture_Trail)) {
            // Added to the picture, drawn on both sides, depth tested.
            trailMaterial = agl::CreateSpriteMaterial(texture);
            trailMaterial->blendEnable = true;
            trailMaterial->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
            trailMaterial->blendEquation = agl::gpu::BlendEquation::Add;
            trailMaterial->blendDst = agl::gpu::BlendFactor::One;
            trailMaterial->depthTest = true;
            trailMaterial->depthFunc = agl::gpu::CompareFunc::LEqual;
            trailMaterial->cullFrontFace = 0;
        }
    }
    if (!trailMaterial)
        return;

    const float halfWidth = ball->object->m_worldBounds.w * 0.5f;
    auto previous = [](uint32_t index) { return index == 0 ? uint32_t(kTrailPoints - 1) : index - 1; };

    // The pieces to draw, from the newest point back: a piece begins at a
    // point that is still visible. The ball standing still leaves points on
    // top of each other, which make no piece.
    uint32_t pieces[kTrailPoints];
    uint32_t live = 0;
    uint32_t point = trailHead;
    for (int n = 0; n < kTrailPoints - 1 && trail[point].strength > 0.0f; ++n, point = previous(point)) {
        if (Length(Difference(trail[previous(point)].position, trail[point].position)) > 0.0f)
            pieces[live++] = point;
    }
    if (live == 0)
        return;

    agl::AglDrawList* list = g_game->frameRing->current;
    list->SetWorldMatrix(ape::world::kWorldIdentity, 0);
    list->SetMaterial(trailMaterial, 0);
    agl::AglDrawPrimitive prim;
    list->AllocPrimitive(&prim, uint8_t(agl::gpu::PrimitiveType::TriangleStrip), live * 4, 0);

    auto alphaOf = [](float strength) {
        const float a = std::fmax(0.0f, std::fmin(strength * 256.0f, 255.0f));
        return uint8_t(int(a));
    };
    auto put = [](agl::AglDrawVertex& v, const ape::Vec3& p, uint8_t alpha, float u, float t) {
        v.position[0] = p.x;
        v.position[1] = p.y;
        v.position[2] = p.z;
        v.color[0] = kWhite.r;
        v.color[1] = kWhite.g;
        v.color[2] = kWhite.b;
        v.color[3] = alpha;
        v.uv[0] = u;
        v.uv[1] = t;
    };

    agl::AglDrawVertex* out = prim.vertices;
    for (uint32_t n = 0; n < live; ++n) {
        const TrailPoint& here = trail[pieces[n]];
        const TrailPoint& older = trail[previous(pieces[n])];
        ape::Vec3 along = Difference(older.position, here.position);
        const float length = Length(along);
        along = Scaled(along, 1.0f / length);
        // Across the trail: up x along.
        const ape::Vec3 side = Scaled({kUp.y * along.z - kUp.z * along.y, kUp.z * along.x - kUp.x * along.z,
                                       kUp.x * along.y - kUp.y * along.x, 0.0f},
                                      halfWidth);
        const uint8_t alphaHere = alphaOf(here.strength);
        const uint8_t alphaOlder = alphaOf(older.strength);
        put(*out++, Difference(here.position, side), alphaHere, 0.0f, 0.0f);
        put(*out++, Sum(here.position, side), alphaHere, 1.0f, 0.0f);
        put(*out++, Difference(older.position, side), alphaOlder, 0.0f, 1.0f);
        put(*out++, Sum(older.position, side), alphaOlder, 1.0f, 1.0f);
    }
    list->EndPrimitive();
}

// @func 0x003E6058 SparkRunnerGame::Reset
void SparkRunnerGame::Reset()
{
    SlyGame* sly = GetGame();
    overlayItems.Clear();
    s_savedHudCollectLifetime = g_itemCollectHudCollectLifetimeMax.Get();
    g_sparkRunnerRailSpeed = g_mechanicSparkRunnerRailVel.Get();
    g_itemCollectHudCollectLifetimeMax.SetFloat(0.0f);
    rail = nullptr;
    cameraMode = nullptr;
    timeLeft = 0.0f;
    railParam = 0.0f;
    zoom = 1.0f;
    SetState(0, kState_Setup);

    // The whole board stays lit: lights relink only far away.
    ape::world::g_lightNoRescanDist = 200.0f;
    ape::world::g_lightNoUpdateDist = 250.0f;
    ape::world::g_lightNoRescanDistSq = 200.0f * 200.0f;
    ape::world::g_lightNoUpdateDistSq = 250.0f * 250.0f;
    startText = nullptr;
    for (TrailPoint& point : trail)
        point.strength = 0.0f;

    // Player 0 plays the ball.
    GamePlayer& player = sly->players[0];
    if (!player.character)
        sly->SwitchPlayerCharacter(player, ape::HashNameNoCase("SparkRunner_Ball"), nullptr, false, false, false,
                                   false, true);
    if (entity::Entity* ball = player.character) {
        ball->classBits |= 1;
        CloseOverlay();
        roundWon = false;
        overlayShown = false;
        newHighScore = false;
        leaving = false;
        field_918 = 1;

        // Arcade levels show their table; the score carries over from the
        // previous level only where the level says so.
        if (LevelFlag(kLevelFlag_Arcade)) {
            const LevelParams* level = Level();
            auto& table = game::CurrentProgress().arcade[level->field_15CC];
            if (hud::HudObject* board = hud::Find(kHud_PauseOverlay)) {
                for (int row = 0; row < kTableRows; ++row) {
                    char shown[5] = {};
                    std::memcpy(shown, table.initials[row], 4);
                    hud::SetFieldText(board, ape::TempFormat("%d.", row + 1), uint32_t(4 + row * 3));
                    hud::SetFieldText(board, ape::TempFormat("%d", table.scores[row]), uint32_t(5 + row * 3));
                    hud::SetFieldText(board, shown, uint32_t(6 + row * 3));
                }
            }
            auto* prop = static_cast<entity::RigidProp*>(ball);
            if (level->flags & kLevelFlag_KeepScore) {
                score = AlterEgoGame::s_savedA4;
            } else {
                AlterEgoGame::s_savedA4 = 0;
                score = 0;
            }
            prop->score = score;
        }

        // The bonus spawners wait until the ball has collected its pick-ups.
        // NOTE: the console also asks the job manager for the current
        // episode here and ignores the answer.
        if (g_spawnManager) {
            if (SpawnGroup* group = g_spawnManager->FindGroup(kSpawnGroup_Bonus)) {
                for (Spawner* spawner = group->firstSpawner; spawner; spawner = spawner->nextInGroup) {
                    if (spawner->PointKey() == kSpawnPoint_Bonus &&
                        game::GetJobManager()->MaskSpawnerAvailable(spawner, player.index))
                        spawner->Deactivate(false);
                }
            }
        }
    }

    bonusCount = 0;
    if (hud::HudObject* board = hud::Find(kHud_PauseOverlay)) {
        board->SetFieldText("$BUTTON_X $ArcadePlay", 0x13);
        board->SetFieldVisible(true, 0x14);
    }
}

// @func 0x003E6698 SparkRunnerGame::CleanUp
void SparkRunnerGame::CleanUp()
{
    g_itemCollectHudCollectLifetimeMax.SetFloat(s_savedHudCollectLifetime);

    // The pause backdrop goes off at once.
    g_game->blur.Start(g_gamePauseScreenBlurIntensity.Get(), 0.0f, 0.0f, uint32_t(g_gamePauseScreenBlurDepth.Get()),
                       true);
    g_game->desaturation.Set(1.0f, 0.0f, 0.0f, g_gamePauseScreenDesatColor.Get(), kWhite, 2, 0, true, backdropSlot);

    // The top-down camera comes off the game camera when it is on top.
    if (GetGame()->players[0].character) {
        entity::GameCamera* camera = GetGame()->camera;
        if (camera && cameraMode && camera->TopMode() == cameraMode)
            camera->RemoveMode(-1.0f, cameraMode);
    }

    // The level's own light distances come back.
    const float rescan = ape::g_engineConfig.lightNoRescanDist;
    const float update = ape::g_engineConfig.lightNoUpdateDist;
    ape::world::g_lightNoRescanDist = rescan;
    ape::world::g_lightNoUpdateDist = update;
    ape::world::g_lightNoRescanDistSq = rescan * rescan;
    ape::world::g_lightNoUpdateDistSq = update * update;

    field_854[0] = 1;
    field_854[1] = 1;
    audio::StopVoice(rollVoice, true);
    audio::StopVoice(railVoice, true);
    delete[] velocitySamples;
    velocitySamples = nullptr;
    hud::ShowSubtitleByName(kHud_StartText, false, true, false);
    startText = nullptr;
}

// @func 0x003E7D78 SparkRunnerGame::OnMessage
bool SparkRunnerGame::OnMessage(const Message& message)
{
    entity::Entity* character = GetGame()->players[0].character;
    if (!character || !character->HasTypeBit(kTypeBit_Ball))
        return true;
    auto* ball = static_cast<entity::RigidProp*>(character);
    if (!ball->GetAnimScript())
        return true;
    void* body = BallBody(ball);
    if (!body || !entity::RigidBodyInWorld(body))
        return true;

    ape::Vec3 velocity = kZero;
    switch (message.type) {
    case kMsg_Enter: {
        // Four jump markers riding on the ball, and the ball's sounds.
        for (ape::ApeAnimScriptInstance*& marker : jumpMarkers) {
            marker = ball->StartScript(kScript_JumpMarker, 0, true);
            if (!marker)
                continue;
            marker->SetRemoveWhenFinished(false);
            marker->SetStateAndUpdate(kMarker_Init);
        }
        const entity::RigidPropDef* def = ball->Def();
        rollSound = audio::CreateSoundName(def->field_EC[0], 0);
        railSound = audio::CreateSoundName(def->field_EC[3], 0);
        jumpSound = audio::CreateSoundName(def->field_EC[2], 0);
        startSound = audio::CreateSoundName(def->field_EC[4], 0);
        hud::HudObject* bottles = hud::Find(hud::g_bottleCounterName);
        hud::RefreshElement(bottles);
        hud::SetSuppressed(bottles, true);
        break;
    }
    case kMsg_Exit: {
        for (ape::ApeAnimScriptInstance* marker : jumpMarkers) {
            if (marker)
                marker->SetRemoveWhenFinished(true);
        }
        hud::HudObject* bottles = hud::Find(hud::g_bottleCounterName);
        hud::RefreshElement(bottles);
        hud::SetSuppressed(bottles, false);
        for (audio::SoundName** sound : {&rollSound, &railSound, &jumpSound, &startSound}) {
            audio::SoundNameRelease(*sound);
            *sound = nullptr;
        }
        break;
    }
    case kMsg_Update:
        Update(ball, message.dt);
        velocity = entity::RigidBodyLinearVelocity(body);
        // NOTE: the rail approach returns before the camera update when
        // the rail is gone; the camera then keeps its view.
        if ((GetState(0) == kState_ToRail || GetState(0) == kState_Jumping) && !rail)
            return true;
        break;
    default:
        break;
    }
    UpdateCamera(velocity);
    return true;
}

// The update message of slot 9 (0x003E7D78).
void SparkRunnerGame::Update(entity::RigidProp* ball, float dt)
{
    // The score on the HUD (arcade levels) whenever the ball's changes.
    const uint32_t ballScore = ball->score;
    if (LevelFlag(kLevelFlag_Arcade) && ballScore != score) {
        AlterEgoGame::s_savedA4 = ballScore;
        hud::ShowTextByName(-1.0f, kHud_Score, ape::TempFormat("%05d", ballScore), true, false, nullptr, kNoTint);
    }
    score = ballScore;
    if (goals::GoalTimer* timer = TimerGoal())
        timeLeft = timer->remaining;
    inputDirection = kZero;

    // The trail fades; a new point goes on unless the ball fell.
    const float decay = g_mechanicSparkRunnerTrailAlphaDecay.Get();
    for (TrailPoint& point : trail) {
        if (point.strength > 0.0f)
            point.strength -= dt * decay;
    }
    if (GetState(0) != kState_Fallen) {
        // NOTE: PC: at most 60 points a second, so that the trail is as long
        // at a high frame rate (the console adds one every frame). Between
        // two points the newest one moves along with the ball.
        trailPointAge += dt;
        if (trailPointAge >= kTrailPointTime) {
            trailPointAge = std::fmod(trailPointAge, kTrailPointTime);
            trailHead = (trailHead + 1) % kTrailPoints;
        }
        trail[trailHead].strength = g_mechanicSparkRunnerMaxTrailAlpha.Get();
        trail[trailHead].position = ball->Position();
        ballPosition = ball->Position();
    }

    // The fourth pick-up unlocks the bonus spawners.
    if (ball->pickups > bonusCount) {
        bonusCount = uint8_t(ball->pickups);
        if (ball->pickups == 4 && g_spawnManager) {
            if (SpawnGroup* group = g_spawnManager->FindGroup(kSpawnGroup_Bonus)) {
                for (Spawner* spawner = group->firstSpawner; spawner; spawner = spawner->nextInGroup) {
                    if (spawner->PointKey() != kSpawnPoint_Bonus ||
                        !game::GetJobManager()->MaskSpawnerAvailable(spawner, GetGame()->players[0].index))
                        continue;
                    spawner->Activate();
                    ball->StartScript(kScript_BonusUnlocked, 0, true);
                }
            }
        }
    }

    // Reaching the exit wins the round.
    game::JobManager* jobs = game::GetJobManager();
    if (jobs->trackedGoal && jobs->trackedGoal->nameHash == kGoal_RoundWon) {
        if (GetState(0) != kState_Won && !roundWon) {
            static_cast<ape::ApeAnimScriptInstance*>(ball->GetAnimScript())->SetState(kGoal_RoundWon);
            if (entity::Entity* exit = entity::FindNearestEntityOfDef(kDef_Exit, kZero))
                exit->SetScriptState(kGoal_RoundWon);
            HideElement(kHud_PlayHud);
            SetState(0, kState_Won);
            zoomTimer = 0.0f;
            zoom = 1.0f;
            roundWon = true;
        }
        PauseTimer();
    }
    if (roundWon && GetState(0) != kState_Leave && GetState(0) != kState_HighScore)
        UpdateRoundWon(ball, dt);

    switch (GetState(0)) {
    case kState_Setup:
        UpdateSetup(ball);
        break;
    case kState_Start:
        UpdateStart(ball);
        break;
    case kState_Rolling:
        UpdateRolling(ball, dt);
        break;
    case kState_ToRail:
    case kState_Jumping:
        UpdateToRail(ball, dt, GetState(0));
        if (!rail)
            return;
        break;
    case kState_OnRail:
        UpdateOnRail(ball, dt);
        break;
    case kState_Fallen:
        UpdateFallen(ball, dt);
        break;
    case kState_Paused:
        if (!UpdatePaused(ball))
            return;
        break;
    case kState_HighScore:
        UpdateHighScore(ball, dt);
        break;
    case kState_Leave:
        UpdateLeave(ball);
        break;
    case kState_Resume:
        if (!CutsceneOrSequence() && TimeInState(0) > kShortDelay)
            SetState(0, kState_Countdown);
        StopBall(BallBody(ball));
        SetBoardGravity(BallBody(ball), kZero);
        break;
    case kState_Countdown:
        UpdateCountdown(ball);
        break;
    default:
        break;
    }

    // The input arrow on the ball points along the board's gravity.
    inputDirection.y = 0.0f;
    AimScriptObject(static_cast<ape::ApeAnimScriptInstance*>(ball->GetAnimScript()), kBallVar_Input, inputDirection,
                    kBallVar_InputScale);
}

// The won round (part of 0x003E7D78): once the exit's script is done the
// camera eases up over zoomTime; after a short wait (no cutscene or
// sequence) the time left becomes bonus points (10 a second) and the score
// is entered: a new high score starts the initials entry, other arcade
// rounds leave.
void SparkRunnerGame::UpdateRoundWon(entity::RigidProp* ball, float dt)
{
    entity::Entity* exit = entity::FindNearestEntityOfDef(kDef_Exit, kZero);
    auto* exitScript = exit ? static_cast<ape::ApeAnimScriptInstance*>(exit->GetAnimScript()) : nullptr;
    if (exitScript && exitScript->IsFinished(false)) {
        zoomTimer += dt;
        const float t = std::fmin(zoomTimer / zoomTime, 1.0f);
        zoom = t * zoomTarget + (1.0f - t);
    }
    if (TimeInState(0) > kShortDelay && !CutsceneOrSequence()) {
        const uint32_t total = ball->score + uint32_t(int32_t(timeLeft * kBonusPerSecond));
        timeLeft = 0.0f;
        ball->score = total;
        if (LevelFlag(kLevelFlag_Arcade))
            hud::ShowTextByName(-1.0f, kHud_Score, ape::TempFormat("%05d", total), true, false, nullptr, kNoTint);
        score = total;
        AlterEgoGame::s_savedA4 = total;
        const LevelParams* level = Level();
        if (!LevelFlag(kLevelFlag_Arcade) || level->field_15C8 != 0)
            return;
        if (EnterHighScore()) {
            if (GetState(0) != kState_Leave && GetState(0) != kState_HighScore) {
                holdPosition = ball->Position();
                initialsCursor = 0;
                SetState(0, kState_HighScore);
            }
        } else if (GetState(0) != kState_Leave) {
            SetState(0, kState_Leave);
        }
    } else if (CutsceneOrSequence()) {
        SetTimeInState(0, 0.0f);
    }
}

// State 0: the top-down camera, the ball's physics (game gravity factor,
// collision layer 8) and its start and rolling sounds; the trail starts
// empty.
void SparkRunnerGame::UpdateSetup(entity::RigidProp* ball)
{
    zoom = 1.0f;
    zoomTimer = 0.0f;
    if (!cameraMode) {
        if (entity::GameCamera* camera = GetGame()->camera) {
            cameraMode = new camera::FixedCameraMode(camera, ape::world::kWorldIdentity, kDefaultFov, nullptr);
            camera->PushMode(-1.0f, cameraMode, false);
        }
    }
    void* body = BallBody(ball);
    entity::RigidBodySetGravityFactor(body, g_mechanicSparkRunnerGravity.Get());
    entity::RigidBodySetFilterInfo(body, physics::CalcFilterInfo(8, int32_t(ball->GetRenderId()), 0, 0));
    ball->PlaySound(startSound, kSound_AtEntity, 0, false, false, 0, 0);
    rollVoice = ball->PlaySound(rollSound, kSound_AtEntity, 0, false, false, 0, 0);
    SetState(0, kState_Start);
    for (TrailPoint& point : trail) {
        point.strength = 0.0f;
        point.position = ball->Position();
    }
}

// State 1: the ball's start is remembered; arcade levels (unless the score
// carries over) wait on the pause overlay, others show the play HUD and
// count down. The board stays level meanwhile.
void SparkRunnerGame::UpdateStart(entity::RigidProp* ball)
{
    PauseTimer();
    holdPosition = ball->Position();
    if (LevelFlag(kLevelFlag_Arcade) && !LevelFlag(kLevelFlag_KeepScore)) {
        SetState(0, kState_Paused);
    } else {
        SetState(0, kState_Countdown);
        ShowElement(kHud_PlayHud);
    }
    void* body = BallBody(ball);
    StopBall(body);
    SetBoardGravity(body, kZero);
}

// State 2: the board tilts with the input. At full speed the gravity loses
// its part along the ball's motion. Falling below the board ends the round;
// close to the start of a rail the ball goes onto it. The rolling sound's
// pitch follows the speed (Mechanic.SparkRunner.PitchBendCurveType: 0
// linear, 1 squared, 2 square root, 3 a quarter sine wave).
void SparkRunnerGame::UpdateRolling(entity::RigidProp* ball, float dt)
{
    void* body = BallBody(ball);

    // Out of time: the round is over (arcade levels).
    goals::GoalTimer* timer = TimerGoal();
    if ((!timer || timer->remaining <= 0.0f) && LevelFlag(kLevelFlag_Arcade)) {
        score = ball->score;
        PauseTimer();
        EndRound(ball);
    }

    const int state = GetState(0);
    const bool over = state == kState_Fallen || state == kState_Leave || state == kState_HighScore;
    ape::Vec3 gravity = kZero;
    if (!over && entity::RigidBodyMotionType(body) != entity::kMotionType_Fixed)
        gravity = TiltGravity();
    inputDirection = gravity;

    ape::Vec3 velocity = entity::RigidBodyLinearVelocity(body);
    velocity.y = 0.0f;
    if (over) {
        inputDirection = kZero;
        velocity = kZero;
    } else {
        const float speedSq = Dot(velocity, velocity);
        const float maxSpeed = g_mechanicSparkRunnerMaxVelocity.Get();
        if (speedSq >= maxSpeed * maxSpeed) {
            const float along = Dot(gravity, velocity);
            if (along > 0.0f)
                gravity = Difference(gravity, Scaled(velocity, along / speedSq));
        }
    }
    SetBoardGravity(body, gravity);

    // Fell off the board.
    if (GetState(0) != kState_Fallen && ball->Position().y < kFallHeight) {
        static_cast<ape::ApeAnimScriptInstance*>(ball->GetAnimScript())->SetStateAndUpdate(kBall_Fell);
        score = ball->score;
        PauseTimer();
        EndRound(ball);
        return;
    }

    if (!rail) {
        float param = 0.0f;
        float distance = 0.0f;
        const float reach = g_mechanicSparkRunnerProjectRadiusMax.Get();
        if (ape::world::ApeSplineInstance* found = FindRail(ball->Position(), reach, &param, &distance)) {
            if (distance <= reach && param < kAttachParamLimit) {
                rail = found;
                SetState(0, kState_ToRail);
                return;
            }
        }
    }

    // The rolling sound's pitch.
    if (!audio::IsVoiceValid(rollVoice))
        return;
    float speed = Length(velocity) / g_mechanicSparkRunnerMaxVelocity.Get();
    switch (g_mechanicSparkRunnerPitchBendCurveType.Get()) {
    case 1:
        speed *= speed;
        break;
    case 2:
        speed = std::sqrt(speed);
        break;
    case 3:
        speed = ape::FastSin(speed * 3.1415927f * 0.5f);
        break;
    default:
        break;
    }
    audio::SetVoiceRate(rollVoice, speed);
}

// The round ended without winning (fell, out of time): a new high score
// goes to the initials entry, other arcade rounds leave, a normal level
// shows the fall. The ball is held still where it is.
void SparkRunnerGame::EndRound(entity::RigidProp* ball)
{
    void* body = BallBody(ball);
    holdPosition = ball->Position();
    if (EnterHighScore()) {
        roundWon = false;
        field_918 = 0;
        initialsCursor = 0;
        SetState(0, kState_HighScore);
    } else if (LevelFlag(kLevelFlag_Arcade)) {
        SetState(0, kState_Leave);
    } else {
        SetState(0, kState_Fallen);
    }
    HideElement(kHud_PlayHud);
    StopBall(body);
    SetBoardGravity(body, kZero);
}

// States 3 and 5: the ball is pulled onto the rail (at the rail speed, or
// the jump speed when jumping) with physics off; on arrival it rides the
// rail with the rail sound. While jumping the ball's rail arrow points
// back along the way.
void SparkRunnerGame::UpdateToRail(entity::RigidProp* ball, float dt, int state)
{
    if (!rail)
        return;
    const float step = (state == kState_ToRail ? g_sparkRunnerRailSpeed : g_mechanicSparkRunnerJumpVel.Get()) * dt;
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(ball->GetAnimScript());
    void* body = BallBody(ball);

    ape::Vec3 position = ball->Position();
    float distance = 0.0f;
    const float param = rail->FindClosestParam(position, nullptr, &distance);
    ape::Vec3 onRail{};
    rail->EvaluatePosition(param, onRail, false);
    ape::Vec3 toRail = Difference(onRail, position);
    const float gap = Length(toRail);
    if (gap > 0.0f)
        toRail = Scaled(toRail, 1.0f / gap);

    if (distance < step) {
        railParam = param;
        if (state == kState_ToRail) {
            script->SetState(kBall_OnRail);
            audio::StopVoice(rollVoice, true);
        }
        railVoice = ball->PlaySound(railSound, kSound_AtEntity, 0, false, false, 0, 0);
        SetState(0, kState_OnRail);
    } else {
        position = Sum(position, Scaled(toRail, step));
        entity::RigidBodySetGravityFactor(body, 0.0f);
        SetBoardGravity(body, kZero);
        StopBall(body);
        camera::SetHavokEntityPosition(body, position);
        ball->SetTransform(entity::RigidBodyTransform(body));
    }

    if (GetState(0) == kState_Jumping) {
        AimScriptObject(script, kBallVar_RailDir, Scaled(toRail, -1.0f), 0);
        script->Update(dt);
    }
    TiltGravity();   // keeps the ball's spin following the tilt
}

// State 4: the ball rides the rail at the rail speed. At the end it leaves
// along the rail's direction under gravity again. On the way, the markers
// show the rails within jump reach in the four stick directions; a flick
// towards one jumps to it.
void SparkRunnerGame::UpdateOnRail(entity::RigidProp* ball, float dt)
{
    TiltGravity();   // keeps the ball's spin following the tilt
    void* body = BallBody(ball);
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(ball->GetAnimScript());

    if (entity::RigidBodyMotionType(body) != entity::kMotionType_Fixed) {
        const float length = rail->GetSplineDef()->m_spline.GetLength();
        const float next = railParam + g_sparkRunnerRailSpeed / length * dt;
        railParam = std::fmax(0.0f, std::fmin(next, 1.0f));
    }
    ape::Vec3 tangent{};
    rail->EvaluateTangent(railParam, tangent, false);
    AimScriptObject(script, kBallVar_RailDir, Scaled(tangent, -1.0f), 0);
    script->Update(dt);

    if (railParam >= 1.0f) {
        // Off the end of the rail.
        ape::Vec3 end{};
        rail->EvaluatePosition(1.0f, end, false);
        ape::Vec3 direction{};
        rail->EvaluateTangent(1.0f, direction, false);
        script->SetState(kBall_LeaveRail);
        script->Update(dt);
        entity::RigidBodySetGravityFactor(body, g_mechanicSparkRunnerGravity.Get());
        camera::SetHavokEntityPosition(body, end);
        entity::RigidBodySetLinearVelocity(body, Scaled(direction, g_sparkRunnerRailSpeed));
        rail = nullptr;
        railParam = 0.0f;
        audio::StopVoice(railVoice, true);
        rollVoice = ball->PlaySound(rollSound, kSound_AtEntity, 0, false, false, 0, 0);
        SetState(0, kState_Rolling);
        HideJumpMarkers();
        return;
    }

    ape::Vec3 here{};
    rail->EvaluatePosition(railParam, here, false);
    camera::SetHavokEntityPosition(body, here);
    entity::RigidBodySetGravityFactor(body, 0.0f);
    SetBoardGravity(body, kZero);
    StopBall(body);

    // Rails within jump reach, one per stick direction.
    const uint32_t flicks = ReadFlicks();
    const float reach = g_mechanicSparkRunnerJumpRadiusMax.Get();
    const float probeDistance = reach + g_mechanicSparkRunnerJumpRadiusMin.Get();
    ape::world::ApeSplineInstance* jumpTo = nullptr;
    float jumpParam = 0.0f;
    for (int i = 0; i < kJumpMarkers; ++i) {
        const ape::Vec3 probe = Sum(ball->Position(), Scaled(kJumpDirections[i], probeDistance));
        float param = 0.0f;
        float distance = 0.0f;
        ape::world::ApeSplineInstance* target = FindRail(probe, reach, &param, &distance);
        if (!target || distance > reach || !(distance < FLT_MAX)) {
            if (jumpMarkers[i] && jumpTargets[i])
                jumpMarkers[i]->SetState(kMarker_Hide);
            jumpTargets[i] = nullptr;
            continue;
        }
        if (ape::ApeAnimScriptInstance* marker = jumpMarkers[i]) {
            if (!jumpTargets[i])
                marker->SetState(kMarker_Show);
            ape::Vec3 there{};
            target->EvaluatePosition(param, there, false);
            const ape::Vec3 toTarget = Difference(there, here);
            AimScriptObject(marker, kMarkerVar_ObjectA, toTarget, kMarkerVar_Scale);
            AimScriptObject(marker, kMarkerVar_ObjectB, toTarget, kMarkerVar_Scale);
        }
        if (!jumpTo && (flicks & (1u << i))) {
            jumpTo = target;
            jumpParam = param;
        }
        jumpTargets[i] = target;
    }
    if (!jumpTo)
        return;
    rail = jumpTo;
    railParam = jumpParam;
    ball->PlaySound(jumpSound, kSound_AtEntity, 0, false, false, 0, 0);
    HideJumpMarkers();
    audio::StopVoice(railVoice, true);
    SetState(0, kState_Jumping);
}

void SparkRunnerGame::HideJumpMarkers()
{
    for (int i = 0; i < kJumpMarkers; ++i) {
        jumpTargets[i] = nullptr;
        if (jumpMarkers[i])
            jumpMarkers[i]->SetState(kMarker_Hide);
    }
}

// State 6: the fall plays out; when the ball's script reaches its end
// state the game restarts the level (game state 5).
void SparkRunnerGame::UpdateFallen(entity::RigidProp* ball, float dt)
{
    auto* script = static_cast<ape::ApeAnimScriptInstance*>(ball->GetAnimScript());
    script->Update(dt);
    if (script->StateNameHash() == kBall_FellDone && g_game->GetState(1) != 5)
        g_game->ChangeState(1, 5);
    void* body = BallBody(ball);
    StopBall(body);
    SetBoardGravity(body, kZero);
    inputDirection = kZero;
}

// State 7: the arcade pause overlay. Play starts the round from nothing
// (resume, then countdown); quit retries the job or leaves the level.
// Returns false when the level is being left.
bool SparkRunnerGame::UpdatePaused(entity::RigidProp* ball)
{
    PauseTimer();
    OpenOverlay();
    field_918 = 0;
    const AppPlayer& pad = GetGame()->players[0].Pad();
    if (PadPressed(pad, kPad_Play)) {
        AlterEgoGame::s_savedA4 = 0;
        static_cast<entity::RigidProp*>(GetGame()->players[0].character)->score = 0;
        SetState(0, kState_Resume);
        CloseOverlay();
    }
    if (PadPressed(pad, kPad_Quit)) {
        const LevelParams* level = Level();
        game::JobManager* jobs = game::GetJobManager();
        const uint32_t retryJob = level->hashes158C[3];
        const uint32_t retryEpisode = level->hashes158C[2];
        if (retryJob && retryEpisode) {
            if (jobs->FindJobById(retryJob))
                StartEpisode(retryEpisode);
            return false;
        }
        const uint32_t exitLevel = level->hashes158C[4];
        if (!exitLevel)
            return false;
        jobs->EndJob(false);
        GetGame()->ChangeState(1, 5);
        if (exitLevel == kLevel_FrontEnd) {
            g_game->ChangeState(0, 0);
            g_game->ChangeState(1, 7);
        } else {
            g_game->RequestLevel(exitLevel, false);
        }
        return false;
    }
    HoldBall(ball);
    return true;
}

// State 8: the initials entry over the pause overlay.
void SparkRunnerGame::UpdateHighScore(entity::RigidProp* ball, float dt)
{
    PauseTimer();
    if (!overlayShown)
        StartObjectScript(kScript_HighScore, nullptr, 0, true);
    OpenOverlay();
    field_918 = 0;
    ShowElement(kHud_PauseOverlay);
    EnterInitials(dt);
    HoldBall(ball);
}

// State 9: after a short wait (no cutscene or sequence) the next episode
// starts: the level's "won" episode after a won round, else its "next"
// episode, else the level restarts.
void SparkRunnerGame::UpdateLeave(entity::RigidProp* ball)
{
    PauseTimer();
    if (TimeInState(0) > kShortDelay && !leaving && !CutsceneOrSequence()) {
        const LevelParams* level = Level();
        AlterEgoGame::s_savedA4 = 0;
        if (roundWon && level->hashes158C[1])
            StartEpisode(level->hashes158C[1]);
        else if (level->hashes158C[0])
            StartEpisode(level->hashes158C[0]);
        else
            GetGame()->ChangeState(1, 5);
        leaving = true;
    }
    HoldBall(ball);
}

// State 11: the start banner shows after 0.8 s; once its text has run the
// game starts (state 2): game gravity, event 0x08B95E45, the play HUD and
// a full countdown goal.
void SparkRunnerGame::UpdateCountdown(entity::RigidProp* ball)
{
    void* body = BallBody(ball);
    if (TimeInState(0) > kAttachParamLimit && startText &&
        static_cast<hud::HudSubtitle*>(startText)->IsFinished()) {
        SetState(0, kState_Rolling);
        entity::RigidBodySetGravityFactor(body, g_mechanicSparkRunnerGravity.Get());
        GameEvent event{};
        InitEvent1C(event, kEvent_Started, 0, 0);
        g_game->RecordEvent(0, event);
        ShowElement(kHud_PlayHud);
        if (goals::GoalTimer* timer = TimerGoal()) {
            timer->paused = false;
            timer->remaining = timer->duration;
        }
        return;
    }
    if (TimeInState(0) > kStartTextDelay && !startText) {
        startText = hud::FindSubtitle(kHud_StartText);
        hud::ReshowText(-1.0f, startText, nullptr, true);
    }
    StopBall(body);
    SetBoardGravity(body, kZero);
    inputDirection = kZero;
}

void SparkRunnerGame::HoldBall(entity::RigidProp* ball)
{
    void* body = BallBody(ball);
    camera::SetHavokEntityPosition(body, holdPosition);
    entity::RigidBodySetGravityFactor(body, 0.0f);
    SetBoardGravity(body, kZero);
    StopBall(body);
}

// The camera part of 0x003E7D78: the ball's velocity goes into a ring of
// Mechanic.SparkRunner.NumVelocitySamples samples (1..256). The camera
// looks straight down from CameraDist (times the zoom) above the ball (the
// exit once the round is won), shifted sideways while zooming, ahead along
// the averaged velocity (CameraLeadScalar) and eased there (CameraBlendRate).
void SparkRunnerGame::UpdateCamera(const ape::Vec3& ballVelocity)
{
    if (!cameraMode)
        return;
    const int32_t wanted = g_mechanicSparkRunnerNumVelocitySamples.Get();
    const int32_t count = wanted < 1 ? 1 : wanted > 256 ? 256 : wanted;
    if (!velocitySamples || count != velocitySampleCount) {
        velocitySampleCount = count;
        delete[] velocitySamples;
        velocitySamples = new ape::Vec3[size_t(count)];
        for (int32_t i = 0; i < count; ++i)
            velocitySamples[i] = kZero;
    }
    if (velocitySample >= wanted)
        velocitySample = 0;
    velocitySamples[velocitySample++] = ballVelocity;
    ape::Vec3 average = kZero;
    for (int32_t i = 0; i < velocitySampleCount; ++i)
        average = Sum(average, velocitySamples[i]);
    average = Scaled(average, 1.0f / float(velocitySampleCount));

    // Looking down: x to the right, z up the screen.
    ape::Matrix34 frame = ape::world::kWorldIdentity;
    frame.xAxis = {1.0f, 0.0f, 0.0f, frame.xAxis.pad};
    frame.yAxis = {0.0f, 0.0f, 1.0f, frame.yAxis.pad};
    frame.zAxis = {0.0f, -1.0f, 0.0f, frame.zAxis.pad};

    ape::Vec3 focus = ballPosition;
    if (GetState(0) == kState_Won) {
        if (entity::Entity* exit = entity::FindNearestEntityOfDef(kDef_Exit, ballPosition))
            focus = exit->Position();
    }
    focus.y += g_mechanicSparkRunnerCameraDist.Get() * zoom;
    focus.x += (1.0f - zoom) * kCameraSideShift;
    const ape::Vec3 target = Sum(focus, Scaled(average, g_mechanicSparkRunnerCameraLeadScalar.Get()));
    cameraPosition =
        Sum(cameraPosition, Scaled(Difference(target, cameraPosition), g_mechanicSparkRunnerCameraBlendRate.Get()));
    frame.translation = {cameraPosition.x, cameraPosition.y, cameraPosition.z, frame.translation.pad};
    cameraMode->SetView(frame);
}

// @func 0x003E7550 SparkRunnerGame::TiltGravity
ape::Vec3 SparkRunnerGame::TiltGravity()
{
    entity::Entity* character = g_game->players[0].character;
    auto* ball = character && character->HasTypeBit(kTypeBit_Ball) ? static_cast<entity::RigidProp*>(character)
                                                                     : nullptr;
    // The average tilt of the last quarter second.
    ape::Vec3 tilt;
    FirstAppPlayer().Tilt(tilt);
    const float x = tilt.x;
    const float z = tilt.z;

    ape::Vec3 gravity{-x, -1.0f, -z, 0.0f};
    gravity = Scaled(gravity, g_mechanicSparkRunnerGravity.Get() * 2.0f / Length(gravity));

    // The ball's spin: the tilt about z, then about x.
    if (ball) {
        ape::Vec3 tiltX{x, 1.0f, 0.0f, 0.0f};
        ape::Vec3 tiltZ{0.0f, 1.0f, z, 0.0f};
        tiltX = Scaled(tiltX, 1.0f / Length(tiltX));
        tiltZ = Scaled(tiltZ, 1.0f / Length(tiltZ));
        ape::Quat first{};
        ape::Quat second{};
        ape::QuatRotationArc(first, kUp, tiltX);
        ape::QuatRotationArc(second, kUp, tiltZ);
        ape::QuatMul(ball->spin, second, first);
    }
    return gravity;
}

// @func 0x003E73A8 SparkRunnerGame::ReadFlicks
uint32_t SparkRunnerGame::ReadFlicks()
{
    const AppPlayer& pad = FirstAppPlayer();
    uint32_t bits = pad.ButtonsPressed();
    const float deadZone = g_mechanicSparkRunnerAnalogStickDeadZone.Get();
    auto flick = [&](float value, uint8_t& armed, uint32_t positive, uint32_t negative) {
        if (deadZone > 0.0f && std::fabs(value) < deadZone) {
            armed = 1;
            return;
        }
        if (!armed && deadZone > 0.0f)
            return;
        bits |= value > 0.0f ? positive : negative;
        armed = 0;
    };
    flick(-pad.GetAnalog(0), flickArmedX, 4, 8);
    flick(-pad.GetAnalog(1), flickArmedY, 1, 2);
    return bits;
}

// @func 0x003E7030 SparkRunnerGame::FindRail
ape::world::ApeSplineInstance* SparkRunnerGame::FindRail(const ape::Vec3& point, float radius, float* outParam,
                                                        float* outDistance) const
{
    using ape::world::ApeSplineInstance;
    ApeSplineInstance* best = nullptr;
    float bestDistance = FLT_MAX;
    float bestParam = 0.0f;
    ape::ApeTFreeList<ApeSplineInstance>& pool = ape::ApeTListAllocator<ApeSplineInstance>::GetAllocator();
    for (ape::ApeFreeList::Node* node = pool.First(); node; node = node->next) {
        auto* spline = static_cast<ApeSplineInstance*>(ape::ApeFreeList::NodeData(node));
        if (spline == rail)
            continue;
        const uint8_t kind = spline->GetKind();
        if (kind < 2 || kind > 15 || !spline->IsVisible())
            continue;
        if (const ape::world::ApeObj* parent = spline->GetParent(); parent && !parent->IsVisible())
            continue;
        // Quick reject on the bounding sphere.
        const ape::world::ApeDef* def = spline->GetDef();
        const ape::Sphere& sphere = def->GetSphere();
        ape::Vec3 centre{sphere.x, sphere.y, sphere.z, 0.0f};
        ape::Matrix34TransformPointInPlace(centre, spline->GetWorld());
        if (Length(Difference(centre, point)) - sphere.w > radius)
            continue;
        float distance = 0.0f;
        const float param = spline->FindClosestParam(point, nullptr, &distance);
        // Enough rail left to ride.
        const float ride =
            spline->GetSplineDef()->m_spline.GetLength() * (1.0f - param) / g_sparkRunnerRailSpeed;
        if (ride < g_mechanicSparkRunnerMinJumpSplineTime.Get())
            continue;
        if (distance < bestDistance) {
            best = spline;
            bestDistance = distance;
            bestParam = param;
        }
    }
    if (outParam)
        *outParam = bestParam;
    if (outDistance)
        *outDistance = bestDistance;
    return best;
}

// @func 0x003E6A60 SparkRunnerGame::AimScriptObject
void SparkRunnerGame::AimScriptObject(ape::ApeAnimScriptInstance* script, uint32_t objectVar, const ape::Vec3& dir,
                                     uint32_t scaleVar)
{
    if (!script)
        return;
    ape::ApeAnimScriptVar* var = script->FindVar(objectVar);
    if (!var || var->GetType() != ape::AnimScriptVarType::Object)
        return;
    ape::world::ApeObj* object = static_cast<ape::ApeAnimScriptObjectVar*>(var)->GetSceneObject();
    if (!object)
        return;
    const float length = Length(dir);
    if (length > 0.0f) {
        // Frame with z along dir, x across it in the ground plane.
        const ape::Vec3 forward = Scaled(dir, 1.0f / length);
        ape::Vec3 across{kUp.y * forward.z - kUp.z * forward.y, kUp.z * forward.x - kUp.x * forward.z,
                         kUp.x * forward.y - kUp.y * forward.x, 0.0f};
        across = Scaled(across, 1.0f / Length(across));
        const ape::Vec3 upward{forward.y * across.z - forward.z * across.y, forward.z * across.x - forward.x * across.z,
                               forward.x * across.y - forward.y * across.x, 0.0f};
        ape::Matrix34 frame = ape::world::kWorldIdentity;
        frame.xAxis = {across.x, across.y, across.z, 0.0f};
        frame.yAxis = {upward.x, upward.y, upward.z, 0.0f};
        frame.zAxis = {forward.x, forward.y, forward.z, 0.0f};
        // The marker models lie along y: turned a quarter about x first
        // (the console's static matrix 0x01085250).
        ape::Matrix34 base;
        ape::MatrixAxisAngle(1.5707964f, base, ape::Vec3{1.0f, 0.0f, 0.0f, 0.0f});
        ape::Matrix34 local = object->GetLocal();
        ape::Matrix34MulRotationKeepTranslation(local, base, frame);
        object->SetLocal(local);
        object->MarkDirty();
    }
    if (!scaleVar)
        return;
    ape::ApeAnimScriptVar* scale = script->FindVar(scaleVar);
    if (!scale || scale->GetType() != ape::AnimScriptVarType::Float)
        return;
    const float s = scale->GetFloat() * length;
    object->SetScale(ape::Vec3{ape::world::kWorldUnitScale.x * s, ape::world::kWorldUnitScale.y * s,
                               ape::world::kWorldUnitScale.z * s, 0.0f},
                     false);
}

// @func 0x003E5970 SparkRunnerGame::OpenOverlay
void SparkRunnerGame::OpenOverlay()
{
    if (overlayShown)
        return;
    const float intro = g_gamePauseScreenBlurOutroDuration.Get();
    g_game->blur.Start(0.0f, g_gamePauseScreenBlurIntensity.Get(), intro, uint32_t(g_gamePauseScreenBlurDepth.Get()),
                       false);
    backdropSlot = uint8_t(
        g_game->desaturation.Set(0.0f, 1.0f, intro, kWhite, g_gamePauseScreenDesatColor.Get(), 2, 0, false, -1));
    hud::ShowTextByName(-1.0f, kHud_PauseOverlay, nullptr, true, false);

    auto hideVisible = [this](hud::HudObject* element) {
        if (!element || !element->object || !element->object->IsVisible())
            return;
        element->SetActive(false);
        overlayItems.PushBack(element);
    };
    for (uint32_t name : {kHud_C0E4A7C9, kHud_Score}) {
        hud::HudObject** found = hud::Hud().objects.Find(name);
        hideVisible(found ? *found : nullptr);
    }
    hideVisible(hud::Hud().meterB);
    overlayShown = true;
}

// @func 0x003E5DF8 SparkRunnerGame::CloseOverlay
void SparkRunnerGame::CloseOverlay()
{
    if (overlayShown) {
        HideElement(kHud_PauseOverlay);
        for (size_t i = 0; i < overlayItems.Count(); ++i)
            overlayItems[i]->SetActive(true);
        overlayItems.Clear();

        const float outro = g_gamePauseScreenBlurOutroDuration.Get();
        g_game->blur.Start(g_gamePauseScreenBlurIntensity.Get(), 0.0f, outro,
                           uint32_t(g_gamePauseScreenBlurDepth.Get()), true);
        g_game->desaturation.Set(1.0f, 0.0f, outro, g_gamePauseScreenDesatColor.Get(), kWhite, 2, 0, true,
                                 backdropSlot);
    }
    overlayShown = false;
}

// @func 0x003E4884 SparkRunnerGame::EnterHighScore
bool SparkRunnerGame::EnterHighScore()
{
    auto scoreField = [](int row) { return uint32_t(5 + row * 3); };
    auto initialsField = [](int row) { return uint32_t(6 + row * 3); };

    newHighScore = false;
    const LevelParams* level = Level();
    if (!level || (level->flags & kLevelFlag_Arcade) == 0)
        return false;

    auto& table = game::CurrentProgress().arcade[level->field_15CC];
    highScoreRank = 0;
    hud::HudObject* board = hud::Find(kHud_PauseOverlay);
    // From the bottom up, every entry the score beats moves down a row.
    for (int row = kTableRows - 1; row >= 0; --row) {
        if (score <= uint32_t(table.scores[row]))
            continue;
        highScoreRank = row;
        newHighScore = true;
        if (row + 1 >= kTableRows)
            continue;
        char shown[5] = {};
        std::memcpy(shown, table.initials[row], 4);
        if (board) {
            hud::SetFieldText(board, ape::TempFormat("%d", table.scores[row]), scoreField(row + 1));
            hud::SetFieldText(board, shown, initialsField(row + 1));
        }
        std::memcpy(table.initials[row + 1], table.initials[row], 4);
        table.scores[row + 1] = table.scores[row];
    }

    if (newHighScore) {
        game::GetJobManager()->RecordArcadeScore(level->field_15CC, highScoreRank);
        std::memset(initials, ' ', kLetters);
        initials[kLetters] = '\0';
        initialsCursor = 0;
        std::memcpy(table.initials[highScoreRank], initials, kLetters);
        table.scores[highScoreRank] = int32_t(score);
        char shown[5];
        std::memcpy(shown, initials, sizeof(shown));
        if (shown[0] == ' ')
            shown[0] = '.';
        if (board) {
            hud::SetFieldText(board, ape::TempFormat("%d", score), scoreField(highScoreRank));
            hud::SetFieldText(board, shown, initialsField(highScoreRank));
            board->FieldScale(rankFieldScale, scoreField(highScoreRank));
        }
    }
    blinkTime = 0.6f;
    stickDir = kZero;
    return newHighScore;
}

// @func 0x003E4EB0 SparkRunnerGame::EnterInitials
// As AlterEgoGame::EnterInitials, with the high score prompt on the board
// and the leave state at the end.
void SparkRunnerGame::EnterInitials(float dt)
{
    constexpr uint32_t kPadNext = 0x01;
    constexpr uint32_t kPadPrevious = 0x02;
    constexpr uint32_t kPadBack = 0x40;
    constexpr uint32_t kPadConfirm = 0x80;
    constexpr uint32_t kScript_Click = ape::NameHash("HighScoreButton");
    constexpr float kRepeatDelay = 0.4f;
    constexpr float kBlinkPeriod = 0.6f;

    hud::HudObject* board = hud::Find(kHud_PauseOverlay);
    if (board) {
        board->SetFieldText("$STR_HIGHSCORE_PROMPT", 0x13);
        board->SetFieldVisible(false, 0x14);
    }
    const AppPlayer& pad = GetGame()->players[0].Pad();
    auto pressed = [&pad](uint32_t bit) { return PadPressed(pad, bit); };
    auto click = [board] {
        if (board)
            board->SetScriptState(kScript_Click);
    };
    auto showEntry = [this, board] {
        char shown[5];
        std::memcpy(shown, initials, sizeof(shown));
        if (shown[initialsCursor] == ' ')
            shown[initialsCursor] = '.';
        if (board) {
            hud::SetFieldText(board, ape::TempFormat("%d", score), uint32_t(5 + highScoreRank * 3));
            hud::SetFieldText(board, shown, uint32_t(6 + highScoreRank * 3));
        }
    };

    if (pressed(kPadConfirm)) {
        ++initialsCursor;
        click();
        if (initialsCursor == kLetters) {
            // Done: the balls' scores and the carried score are cleared.
            // NOTE: the console clears the score word of player 1's
            // character whatever it is; only balls are touched here.
            SlyGame* sly = GetGame();
            for (GamePlayer* player : {&sly->players[1], &sly->players[0]}) {
                if (player->character && player->character->HasTypeBit(kTypeBit_Ball))
                    static_cast<entity::RigidProp*>(player->character)->score = 0;
            }
            AlterEgoGame::s_savedA4 = 0;
            if (GetState(0) != kState_Leave)
                SetState(0, kState_Leave);
            return;
        }
        showEntry();
    }

    // The stick works as up/down with a repeat delay.
    const float stickY = pad.GetAnalog(1);
    float input = std::fabs(stickY);
    ape::Vec3 dir = kZero;
    if (input >= 0.1f)
        dir.y = stickY > 0.0f ? -1.0f : 1.0f;
    else
        input = 0.0f;
    stickDir = dir;

    if (pressed(kPadBack)) {
        click();
        if (initialsCursor != 0) {
            initials[initialsCursor] = ' ';
            --initialsCursor;
            showEntry();
        }
    }

    bool next = pressed(kPadNext);
    if (input > 0.0f && dir.y > 0.0f && letterRepeat <= 0.0f) {
        letterRepeat = kRepeatDelay;
        next = true;
    }
    if (next) {
        input = 1.0f;
        click();
        char& letter = initials[initialsCursor];
        letter = letter == ' ' ? 'A' : letter == 'Z' ? ' ' : char(letter + 1);
        showEntry();
    }

    bool previous = pressed(kPadPrevious);
    if (input > 0.0f && dir.y < 0.0f && letterRepeat <= 0.0f) {
        letterRepeat = kRepeatDelay;
        previous = true;
    }
    if (previous || (pad.inputFlags & kPadPrevious))
        input = 1.0f;
    letterRepeat -= dt;
    if (previous) {
        click();
        char& letter = initials[initialsCursor];
        letter = letter == ' ' ? 'Z' : letter == 'A' ? ' ' : char(letter - 1);
        showEntry();
    }

    // The row's score pulses.
    const float pulse = 1.0f + 0.2f * ape::FastSin(blinkTime * 2.0f * 3.1415f / kBlinkPeriod);
    const uint32_t scoreField = uint32_t(5 + highScoreRank * 3);
    const ape::Vec3 scale{rankFieldScale[0] * pulse, rankFieldScale[1] * pulse, 1.0f, 0.0f};
    hud::SetFieldScale(board, scale, scoreField);
    hud::SetFieldText(board, ape::TempFormat("%d", score), scoreField);

    // The cursor letter blinks off for the second half of the cycle while
    // nothing is pressed.
    blinkTime -= dt;
    if (blinkTime <= 0.0f)
        blinkTime = kBlinkPeriod;
    char shown[5];
    std::memcpy(shown, initials, sizeof(shown));
    if (blinkTime <= kBlinkPeriod * 0.5f) {
        if (input == 0.0f)
            shown[initialsCursor] = ' ';
    } else if (shown[initialsCursor] == ' ') {
        shown[initialsCursor] = '.';
    }
    hud::SetFieldText(board, shown, uint32_t(6 + highScoreRank * 3));

    // The table keeps the letters as they are entered.
    std::memcpy(game::CurrentProgress().arcade[Level()->field_15CC].initials[highScoreRank], initials, kLetters);
}

} // namespace gameplay
} // namespace sly
