// openTIT - Minigame destructors and small overrides (see MinigameClasses.h).
#include "sly/gameplay/MinigameClasses.h"

#include "ape/sys/ApeFrameClock.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraMode.h"
#include "sly/camera/CameraModes.h"
#include "sly/levels/LevelServices.h"
#include "ape/math/ApeMath.h"
#include "ape/anim/ApeAnimClip.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeInstances.h"
#include "sly/entity/EntityDef.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/AnimComponent.h"
#include "sly/game/AppRuntime.h"
#include "sly/anim/AnimController.h"
#include "sly/anim/AnimLayer.h"
#include "sly/game/GamePlayer.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "sly/game/goals/JobManager.h"
#include "sly/entity/Awards.h"
#include "sly/gameplay/BvpTuning.h"
#include "agl/AglColors.h"
#include "agl/AglVideo.h"
#include "ape/memory/ApeDebugPrim.h"
#include "sly/game/GameScripts.h"
#include "ape/anim/ApeAnimScript.h"
#include "sly/game/FxManager.h"
#include "ape/world/ApeObj.h"

#include "sly/gameplay/GameplayWorld.h"

#include "sly/entity/Character.h"
#include "sly/entity/Entity.h"
#include "sly/game/SlyGame.h"
#include "sly/game/goals/GoalHooks.h"
#include "sly/game/hud/HudManager.h"
#include "sly/tuning/GameTuning.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/game/GameEvent.h"
#include "sly/game/GameMessages.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/entity/ScriptedEntity.h"
#include "ape/level/ApeGui.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "ape/world/ApeSceneSetup.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/components/ComponentHooks.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/game/LevelParams.h"

namespace sly {
namespace gameplay {

// Game value 0x010854AC that SystemCrackerGame's slot 16 tests: a countdown
// the System Cracker's play state runs down to zero (SystemCrackerGame.cpp).
// NOTE: the console only ever sets it to zero too.
float g_value10854AC = 0.0f;

namespace {

// A spawned entity the minigame owns leaves the world with it.
void ReleaseSpawned(WorldObject*& entity)
{
    if (entity != nullptr && EntityIsInWorld(entity))
        EntityMarkForRemoval(entity);
    entity = nullptr;
}
} // namespace

// @func 0x0077D934 BartenderMinigame::~BartenderMinigame
// @func 0x0077DB10 BartenderMinigame::~BartenderMinigame (deleting)
// @func 0x0077E6BC BartenderMinigame::~BartenderMinigame (thunk, +0x38)
// @func 0x0077E100 BartenderMinigame::~BartenderMinigame (deleting thunk, +0x38)
// @func 0x0077E4DC BartenderMinigame::~BartenderMinigame (thunk, +0x3C)
// @func 0x0077DF04 BartenderMinigame::~BartenderMinigame (deleting thunk, +0x3C)
// @func 0x0077E2FC BartenderMinigame::~BartenderMinigame (thunk, +0x40)
// @func 0x0077DD08 BartenderMinigame::~BartenderMinigame (deleting thunk, +0x40)
BartenderMinigame::~BartenderMinigame() = default;

// @func 0x0077AF08 FishingMinigame::~FishingMinigame
// @func 0x0077E8AC FishingMinigame::~FishingMinigame (deleting)
FishingMinigame::~FishingMinigame() = default;


PingPongMinigame* PingPongMinigame::s_active = nullptr;

// @func 0x003D1E4C PingPongMinigame::~PingPongMinigame
// @func 0x003D1F1C PingPongMinigame::~PingPongMinigame (deleting)
PingPongMinigame::~PingPongMinigame()
{
    s_active = nullptr;
    GetGame()->RemoveCallback(0, this, nullptr);
    if (ball.entity) {
        game::GetFxManager()->KillEntityEffects(ball.entity);
        ball.entity->flags2 |= entity::kEnt2_NoUpdate;
    }
    playerB.character = nullptr;
    playerA.character = nullptr;
}

// @func 0x003C6CC0 PingPongMinigame::PingPongMinigame
PingPongMinigame::PingPongMinigame(SlyGame* gameIn, uint32_t scriptLibraryIn, uint32_t scriptNameIn, void* ownerIn)
    : Minigame(gameIn, scriptLibraryIn, scriptNameIn, ownerIn)
{
    playerA.owner = this;
    playerB.owner = this;
    players[0] = &playerA;
    players[1] = &playerB;
    s_active = this;
}

namespace {
// The level's camera definition of that name, or null.
const ape::world::ApeCameraDef* FindCameraDef(uint32_t nameHash)
{
    ape::world::ApeDef* def = *ape::world::GetDefMap(ape::world::kObjType_CameraDef).Find(nameHash);
    return static_cast<const ape::world::ApeCameraDef*>(def);
}

ape::Matrix34 IdentityMatrix()
{
    ape::Matrix34 m{};
    m.xAxis.x = m.yAxis.y = m.zAxis.z = 1.0f;
    return m;
}

// The view of a camera definition: camera records look down -Z, so the X
// and Z axes flip.
ape::Matrix34 CameraDefView(const ape::world::ApeCameraDef& def)
{
    ape::Matrix34 view = def.m_transform;
    ape::Vec3Scale(view.xAxis, def.m_transform.xAxis, -1.0f);
    ape::Vec3Scale(view.zAxis, def.m_transform.zAxis, -1.0f);
    return view;
}

// Spawns an entity of definition `defName` at `point` (identity without
// one). A placement registered under the definition's name takes the
// place, transform and definition instead of the temporary one.
entity::Entity* SpawnAtPoint(uint32_t defName, const char* placementName, const ape::world::ApeObj* point)
{
    entity::EntityDef* def = entity::FindEntityDef(defName);
    if (def == nullptr)
        return nullptr;
    const ape::Matrix34 transform = point ? point->GetLocal() : IdentityMatrix();
    entity::EntityPlacement placement(placementName, def, nullptr, transform, ape::world::kWorldUnitScale, true,
                                      false, 0);
    if (entity::EntityPlacement* registered = entity::FindEntityPlacement(defName)) {
        registered->sourceObject = placement.sourceObject;
        registered->transform = placement.transform;
        registered->field_60 = placement.field_60;
        registered->def = def;
        return entity::SpawnFromDef(def, *registered);
    }
    return entity::SpawnFromDef(def, placement);
}

constexpr uint32_t kHud_ScoreA = ape::NameHash("SlyCounter");
constexpr uint32_t kHud_ScoreB = ape::NameHash("BentleyCounter");
constexpr uint32_t kCamera_Table = ape::NameHash("Camera_PingPong");
} // namespace

// @func 0x003D2CD0 PingPongMinigame::Reset
void PingPongMinigame::Reset()
{
    started = false;
    if (entity::GameCamera* camera = GetGame()->camera) {
        ape::Matrix34 view = IdentityMatrix();
        float fov = 55.0f;
        if (const ape::world::ApeCameraDef* def = FindCameraDef(kCamera_Table)) {
            view = CameraDefView(*def);
            fov = def->m_fov;
        }
        tableCamera = new camera::FixedCameraMode(camera, view, fov, nullptr);
        camera->PushMode(0.5f, tableCamera, true);
    }

    static const uint32_t kTablePoints[5] = {ape::NameHash("Spawn_PingPongNet"), 0x4B0DC7B7u, 0x4B0DC7B8u, 0x55CF649Cu, 0x55CF649Du};
    for (int i = 0; i < 5; ++i)
        tablePoints[i] = ape::world::FindObject(kTablePoints[i], ape::world::kObjType_PointInstance);
    SetUpPlayer(0, characters[0], ape::NameHash("Spline_PlayerA"), tablePoints[3], tablePoints[1], tablePoints[2]);
    SetUpPlayer(1, characters[1], ape::NameHash("Spline_PlayerB"), tablePoints[4], tablePoints[2], tablePoints[1]);
    ball.Spawn(tablePoints[3]);

    players[0]->nextState = 1;
    players[1]->nextState = 4;
    if (!field_244)
        players[1]->computer = true;
    for (int i = 0; i < 2; ++i) {
        players[i]->side = i;
        players[i]->ball = &ball;
        players[i]->opponent = players[1 - i];
    }
    field_245 = false;
    hud::ShowTextByName(-1.0f, kHud_ScoreA, "0", true, false, nullptr, agl::kColorClear);
    hud::ShowTextByName(-1.0f, kHud_ScoreB, "0", true, false, nullptr, agl::kColorClear);
    if (hud::HudObject* score = hud::Find(kHud_ScoreA))
        score->FieldScale(&scoreScale.x, 0);
}

// @func 0x003D28C8 PingPongMinigame::SetUpPlayer
void PingPongMinigame::SetUpPlayer(int index, entity::Entity* character, uint32_t pathName, ape::world::ApeObj* home,
                                   ape::world::ApeObj* near, ape::world::ApeObj* far)
{
    constexpr uint32_t kDef_Paddle = ape::NameHash("PingPongPaddle");
    Player* player = players[index];
    player->character = character;
    player->points[0] = home;
    player->points[1] = near;
    player->points[2] = far;
    player->path = static_cast<ape::world::ApeSplineInstance*>(
        ape::world::FindObject(pathName, ape::world::kObjType_SplineInstance));
    player->index = index;
    if (entity::Entity* paddle = SpawnAtPoint(kDef_Paddle, "PingPong", home)) {
        paddles[index] = paddle;
        player->paddle = paddle;
    }
}

// @func 0x003CBC24 PingPongMinigame::Ball::Spawn
void PingPongMinigame::Ball::Spawn(const ape::world::ApeObj* servePoint)
{
    constexpr uint32_t kDef_Ball = ape::NameHash("PingPongBall");
    entity = SpawnAtPoint(kDef_Ball, "PingPongBall", servePoint);
    if (entity == nullptr)
        return;
    if (auto* physics = static_cast<components::PhysicsComponent*>(entity->GetComponent00()))
        physics->SetBodyEnabled(false);
    if (entity::EntityComponent* targeting = entity::EntityTargeting(entity))
        targeting->SetOption(false);
    entity->SetActive(true);
}

namespace {
constexpr uint32_t kClip_Cheer = ape::NameHash("PingPong_MiniGame_Victory");  // point / game won
constexpr uint32_t kClip_Dismay = ape::NameHash("PingPong_MiniGame_Fail");  // point / game lost
constexpr uint32_t kClip_IdleStance = 0xE1C7FA75u;
constexpr uint32_t kBone_BallHand = ape::NameHash("Hand_L");
const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};    // 0x01164B60
} // namespace

void PingPongMinigame::Player::PlayClip(uint32_t clip, bool waitForEnd)
{
    auto* anim = static_cast<components::AnimComponent*>(character->GetCharacterComponent());
    if (waitForEnd && !anim->IsLoopingLayer(0) && !anim->IsDone(0, false))
        return;
    if (currentAnim == clip)
        return;
    currentAnim = clip;
    anim->PlayAnim(1.0f, 0.1f, 0.0f, 0.0f, clip, 0, false, -1);
}

// @func 0x003CCC68 PingPongMinigame::Player::MoveToward
// NOTE: the console also eases a facing direction (along the path, or
// toward the ball while serving in state 3) but then keeps the character's
// rotation; only the position changes.
void PingPongMinigame::Player::MoveToward(const ape::Vec3& target)
{
    constexpr uint32_t kClip_StepA = ape::NameHash("PingPong_MiniGame_Walk_R");  // moving to higher path parameters
    constexpr uint32_t kClip_StepB = ape::NameHash("PingPong_MiniGame_Walk_L");  // moving to lower ones
    const float param = path->FindClosestParam(target, nullptr, nullptr);
    ape::Vec3 point{};
    ape::Vec3 tangent{};
    path->Evaluate(param, point, tangent, false);

    ape::Matrix34 world;
    ape::Matrix34FromRotationTranslation(world, character->transform, point);
    character->SetTransform(world);

    const float still = 0.001f * ape::FrameShare();
    if (param > pathParam + still)
        PlayClip(kClip_StepA, true);
    else if (param < pathParam - still)
        PlayClip(kClip_StepB, true);
    else
        PlayClip(kClip_IdleStance, true);
    pathParam = param;
    position = point;
}

void PingPongMinigame::Player::ForceClip(uint32_t clip)
{
    auto* anim = static_cast<components::AnimComponent*>(character->GetCharacterComponent());
    anim->PlayAnim(1.0f, 0.1f, 0.0f, 0.0f, clip, 0, false, -1);
    currentAnim = clip;
}

void PingPongMinigame::Player::EndPoint(int32_t next, bool receiving)
{
    nextState = next;
    state = 0;
    stateTime = 0.0f;
    field_5E = receiving;
    ball->state = Ball::kState_None;
}

// @func 0x003CFA18 PingPongMinigame::Player::UpdateToss
// The toss: 4 units/s up and 0.3 forward.
void PingPongMinigame::Player::UpdateToss(float dt)
{
    (void)dt;
    if (stateTime < 0.3f) {
        ape::world::ApeSkeletonBone* bone = character->GetBoneByName(kBone_BallHand);
        ape::Matrix34 hand;
        ape::world::Matrix34Mul(hand, *bone->model, character->transform);
        ball->position = hand.translation;
        ball->PlaceEntity();
        ball->entity->SetVisible(true, true, true, true);
        return;
    }
    const ape::Vec3& forward = character->transform.zAxis;
    ball->velocity = {forward.x * 0.3f + kUp.x * 4.0f, forward.y * 0.3f + kUp.y * 4.0f,
                      forward.z * 0.3f + kUp.z * 4.0f, 0.0f};
    ball->entity->SetVisible(true, true, true, true);
    ball->state = Ball::kState_Dropping;
    ball->timeScale = 1.0f;
    state = 3;
    stateTime = 0.0f;
}

// @func 0x003D1268 PingPongMinigame::Player::UpdateServe
// The character springs toward `restPoint` (a random spot in the middle
// 60 % of the path, picked again between 1 and 1.5 s), at most 0.2 units a
// frame. After 2 s, once it has settled, the ball appears in its other hand
// and the serve clip plays; the rest point moves a little for the toss.
void PingPongMinigame::Player::UpdateServe(float dt)
{
    constexpr uint32_t kBone_ServeHand = ape::NameHash("Hand_R");
    constexpr uint32_t kClip_Serve = 0x57C4CC6Eu;
    constexpr float kMaxStep = 0.2f;
    auto randomRestPoint = [this] {
        path->EvaluatePosition(ape::RandomUnit(ape::g_gameRandom) * 0.6f + 0.2f, restPoint, false);
    };
    auto* anim = static_cast<components::AnimComponent*>(character->GetCharacterComponent());

    if (stateTime == 0.0f) {
        randomRestPoint();
        field_7C = false;
        const bool looping = anim->IsLoopingLayer(0);
        if (looping ? currentAnim != kClip_IdleStance : anim->IsDone(0, false))
            ForceClip(kClip_IdleStance);
    }

    // A damped spring toward the rest point, kept on the path.
    const ape::Vec3 at = character->transform.translation;
    const float halfDt2 = 0.5f * dt * dt;
    ape::Vec3 predicted;
    predicted.x = at.x + velocity.x * dt + ((restPoint.x - at.x) - velocity.x * 0.2f) * halfDt2;
    predicted.y = at.y + velocity.y * dt + ((restPoint.y - at.y) - velocity.y * 0.2f) * halfDt2;
    predicted.z = at.z + velocity.z * dt + ((restPoint.z - at.z) - velocity.z * 0.2f) * halfDt2;
    predicted.pad = 0.0f;
    ape::Vec3 onPath{};
    path->EvaluatePosition(path->FindClosestParam(predicted, nullptr, nullptr), onPath, false);
    ape::Vec3 step = {onPath.x - at.x, onPath.y - at.y, onPath.z - at.z, 0.0f};
    const float stepLength = std::sqrt(step.x * step.x + step.y * step.y + step.z * step.z);
    if (stepLength > kMaxStep) {
        const float scale = kMaxStep / stepLength;
        step = {step.x * scale, step.y * scale, step.z * scale, 0.0f};
    }
    ape::Vec3 target = {at.x + step.x, at.y + step.y, at.z + step.z, 0.0f};
    const float param = path->FindClosestParam(target, nullptr, nullptr);
    path->EvaluatePosition(param, target, false);
    const float invDt = 1.0f / dt;
    velocity = {(target.x - at.x) * invDt, (target.y - at.y) * invDt, (target.z - at.z) * invDt, 0.0f};
    MoveToward(target);

    if (stateTime > 1.0f && stateTime < 1.5f)
        randomRestPoint();
    if (!anim->IsLoopingLayer(0) && !anim->IsDone(0, false))
        return;
    auto length = [](const ape::Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); };
    if (stateTime <= 2.0f || length(velocity) >= 0.1f || length(step) >= 0.1f)
        return;

    ape::world::ApeSkeletonBone* bone = character->GetBoneByName(kBone_ServeHand);
    ape::Matrix34 hand;
    ape::world::Matrix34Mul(hand, *bone->model, character->transform);
    ball->position = hand.translation;
    ball->state = Ball::kState_Held;
    ball->timeScale = 1.0f;
    ball->velocity = {kUp.x * 4.0f, kUp.y * 4.0f, kUp.z * 4.0f, 0.0f};
    ball->entity->SetVisible(true, true, true, true);
    state = 2;
    stateTime = 0.0f;
    ForceClip(kClip_Serve);
    const float tossParam = std::clamp(param + ape::RandomUnit(ape::g_gameRandom) * 0.2f - 0.1f, 0.0f, 1.0f);
    path->EvaluatePosition(tossParam, restPoint, false);
}

// @func 0x003D03A0 PingPongMinigame::Player::UpdateReturn
// The step along the path is at most one unit, a tenth of it scaled by the
// move speed (1.4 while receiving) per frame. NOTE: the console only moves
// while the game camera exists.
void PingPongMinigame::Player::UpdateReturn(float dt)
{
    (void)dt;
    const ape::Vec3 offset = {restPoint.x - position.x, restPoint.y - position.y, restPoint.z - position.z, 0.0f};
    float distance = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
    if (distance < 0.05f)
        return;
    distance = std::min(distance, 1.0f);
    ape::Vec3 tangent{};
    path->EvaluateTangent(pathParam, tangent, false);
    if (tangent.x * offset.x + tangent.y * offset.y + tangent.z * offset.z < 0.0f)
        distance = -distance;
    if (owner->GetGame()->camera == nullptr)
        return;
    const float speed = (field_5E ? 1.4f : moveSpeed) * ape::EasePerFrame(0.1f) * distance;
    const ape::Vec3& at = character->transform.translation;
    MoveToward({at.x + tangent.x * speed, at.y + tangent.y * speed, at.z + tangent.z * speed, 0.0f});
}

// @func 0x003D0158 PingPongMinigame::Player::UpdatePointWon
void PingPongMinigame::Player::UpdatePointWon(float dt)
{
    (void)dt;
    if (stateTime == 0.0f) {
        if (field_0C > 0.7f && moveSpeed > 0.33f) {
            field_0C -= 0.1f;
            moveSpeed = std::max(moveSpeed - 0.02f, 0.3f);
        }
        ForceClip(kClip_Cheer);
        owner->rallyHits = 0;
        if (this == &owner->playerA)
            ++owner->scores[0];
        else if (this == &owner->playerB)
            ++owner->scores[1];
    }
    auto* anim = static_cast<components::AnimComponent*>(character->GetCharacterComponent());
    if (anim->IsLoopingLayer(0) || currentAnim != kClip_Cheer || anim->IsDone(0, false))
        EndPoint(1, false);
}

// @func 0x003CFF28 PingPongMinigame::Player::UpdateGameWon
void PingPongMinigame::Player::UpdateGameWon(float dt)
{
    (void)dt;
    if (stateTime == 0.0f)
        ForceClip(kClip_Cheer);
    PlayClip(kClip_IdleStance, true);
}

// @func 0x003CFD10 PingPongMinigame::Player::UpdateGameLost
void PingPongMinigame::Player::UpdateGameLost(float dt)
{
    (void)dt;
    if (stateTime == 0.0f)
        ForceClip(kClip_Dismay);
    PlayClip(kClip_IdleStance, true);
}

// @func 0x003D3190 PingPongMinigame::CleanUp
void PingPongMinigame::CleanUp()
{
    if (entity::GameCamera* camera = GetGame()->camera) {
        if (camera->HasMode(tableCamera))
            camera->RemoveMode(-1.0f, tableCamera);
        delete tableCamera;
        tableCamera = nullptr;
    }
    game::FxManager* fx = game::GetFxManager();
    for (entity::Entity*& paddle : paddles) {
        if (paddle) {
            fx->KillEntityEffects(paddle);
            paddle->flags2 |= entity::kEnt2_NoUpdate;
        }
    }
    for (entity::Entity* character : characters) {
        if (character)
            fx->KillEntityEffects(character);
    }
    paddles[0] = nullptr;
    paddles[1] = nullptr;
    hud::ShowByName(kHud_ScoreA, false, true, false);
    hud::ShowByName(kHud_ScoreB, false, true, false);
    // The score elements get back the scale Reset saved.
    hud::SetFieldScale(hud::Find(kHud_ScoreA), scoreScale, 0);
    hud::SetFieldScale(hud::Find(kHud_ScoreB), scoreScale, 0);
}

// @func 0x003D280C PingPongMinigame::Update25
void PingPongMinigame::Update25(float dt)
{
    constexpr uint32_t kState_Start = ape::NameHash("PingPongGameStarted");
    if (!started) {
        started = true;
        if (director)
            director->SetStateAndUpdate(kState_Start);
    }
    UpdateCamera();
    UpdatePlayers(dt);
    UpdateBall(dt);
    UpdateScore(dt);
    g_game->AddCallback(0, reinterpret_cast<void*>(&PingPongMinigame::AttachPaddlesCallback), this, nullptr);
}

void PingPongMinigame::UpdateBall(float dt) { ball.Update(dt); }

namespace {
constexpr float kBallGravity = -10.0f;
constexpr float kTableHeight = 1.0f;
constexpr float kBounceDamping = -0.9f;
constexpr uint32_t kScript_BallBounce = ape::NameHash("PingPongBounce");   // the bounce sound
} // namespace

void PingPongMinigame::Ball::Integrate(float dt)
{
    // Constant acceleration: x += v dt + a dt^2 / 2, v += a dt.
    position.x += velocity.x * dt;
    position.y += velocity.y * dt + 0.5f * kBallGravity * dt * dt;
    position.z += velocity.z * dt;
    velocity.y += kBallGravity * dt;
}

void PingPongMinigame::Ball::PlaceEntity()
{
    ape::Matrix34 world;
    ape::Matrix34FromRotationTranslation(world, entity->transform, position);
    entity->SetTransform(world);
}

// @func 0x003CB968 PingPongMinigame::Ball::Update
// In flight the ball's look follows its speed (scripts 0x0020D05C fast,
// 0x87E69C4E normal); out of play it hides (script 0x03C28089).
void PingPongMinigame::Ball::Update(float dt)
{
    constexpr uint32_t kScript_Fast = 0x0020D05Cu;
    constexpr uint32_t kScript_Normal = ape::NameHash("Moving");
    constexpr uint32_t kScript_Hidden = ape::NameHash("Begin");
    auto setScriptState = [this](uint32_t hash) {
        if (entity->GetScriptStateHash() != hash)
            entity->SetScriptState(hash);
    };
    dt *= timeScale;
    switch (state) {
    case kState_Flying:
        setScriptState(timeScale > 1.8f ? kScript_Fast : kScript_Normal);
        entity->SetVisible(true, true, true, true);
        UpdateFlying(dt);
        break;
    case kState_Arc:
        UpdateArc(dt);
        break;
    case kState_Bouncing:
        entity->SetVisible(true, true, true, true);
        UpdateBouncing(dt);
        break;
    case kState_Dropping:
        entity->SetVisible(true, true, true, true);
        UpdateDropping(dt);
        break;
    case kState_Hidden:
        entity->SetVisible(false, true, true, true);
        setScriptState(kScript_Hidden);
        break;
    default:
        break;
    }
}

// @func 0x003CB808 PingPongMinigame::Ball::UpdateFlying
// The floor (height 0) stops the fall; the table does not.
void PingPongMinigame::Ball::UpdateFlying(float dt)
{
    Integrate(dt);
    if (position.y < 0.0f)
        position.y = 0.0f;
    PlaceEntity();
}

// @func 0x003CB260 PingPongMinigame::Ball::UpdateArc
// A lob: the ball goes straight from `arcFrom` to `arcTo` over
// `arcDuration`, lifted by a parabola one unit high at the middle; the
// velocity is the step's displacement. At the end it pops up (2.5 units/s),
// bounces (sound) and flies on.
void PingPongMinigame::Ball::UpdateArc(float dt)
{
    arcTime += dt;
    const float t = arcTime / arcDuration;
    if (t > 1.0f) {
        velocity.y = 2.5f;
        state = kState_Flying;
        StartObjectScript(kScript_BallBounce, nullptr, 0, true);
        return;
    }
    const float centered = t * 2.0f - 1.0f;
    const float lift = 1.0f - centered * centered;
    const ape::Vec3 previous = entity->transform.translation;
    position.x = arcFrom.x + (arcTo.x - arcFrom.x) * t;
    position.y = arcFrom.y + (arcTo.y - arcFrom.y) * t + lift;
    position.z = arcFrom.z + (arcTo.z - arcFrom.z) * t;
    const float invDt = 1.0f / dt;
    velocity.x = (position.x - previous.x) * invDt;
    velocity.y = (position.y - previous.y) * invDt;
    velocity.z = (position.z - previous.z) * invDt;
    PlaceEntity();
}

// @func 0x003CB430 PingPongMinigame::Ball::UpdateBouncing
// On the table the ball stops sliding and bounces back up with 90 % of its
// speed; bounces faster than 0.5 units/s are heard.
void PingPongMinigame::Ball::UpdateBouncing(float dt)
{
    Integrate(dt);
    if (position.y < kTableHeight) {
        position.y = kTableHeight;
        velocity.x = 0.0f;
        if (velocity.y < 0.0f) {
            velocity.y *= kBounceDamping;
            if (velocity.y > 0.5f)
                StartObjectScript(kScript_BallBounce, nullptr, 0, true);
        }
    }
    PlaceEntity();
}

// @func 0x003CB618 PingPongMinigame::Ball::UpdateDropping
// The first touch of the table bounces (sound) and the ball goes on
// bouncing.
void PingPongMinigame::Ball::UpdateDropping(float dt)
{
    Integrate(dt);
    if (position.y < kTableHeight && velocity.y < 0.0f) {
        position.y = kTableHeight;
        velocity.x = 0.0f;
        velocity.y *= kBounceDamping;
        StartObjectScript(kScript_BallBounce, nullptr, 0, true);
        state = kState_Bouncing;
    }
    PlaceEntity();
}

// @func 0x003D2020 PingPongMinigame::UpdateScore
// The score elements show both scores. The first to 11 points wins the
// game: the winner goes to state 7, the loser to state 8, and the winner's
// score pulses (two beats a second). NOTE: the console also formats a
// debug read-out of the scores and serve states that nothing draws.
void PingPongMinigame::UpdateScore(float dt)
{
    constexpr int32_t kWinningScore = 11;
    constexpr int32_t kState_Won = 7;
    constexpr int32_t kState_Lost = 8;

    auto serving = [](const Player* player) { return player->state == 1 || player->state == 2; };
    if (serving(players[0])) {
        players[1]->field_5E = true;
        field_21C = 1.0f;
    }
    if (serving(players[1]))
        field_21C = 1.0f;

    hud::HudObject* scoreHud[2] = {hud::Find(kHud_ScoreA), hud::Find(kHud_ScoreB)};
    for (int i = 0; i < 2; ++i) {
        if (scoreHud[i] != nullptr)
            scoreHud[i]->SetFieldText(ape::TempFormat("%d", scores[i]), 0);
    }

    int winner = -1;
    if (scores[0] == kWinningScore)
        winner = 0;
    else if (scores[1] == kWinningScore)
        winner = 1;
    if (winner < 0) {
        winPulseTime = 0.0f;
        hud::SetFieldScale(scoreHud[0], scoreScale, 0);
        hud::SetFieldScale(scoreHud[1], scoreScale, 0);
        return;
    }

    Player* won = players[winner];
    Player* lost = players[1 - winner];
    if (won->state != kState_Won) {
        won->state = kState_Won;
        won->stateTime = 0.0f;
        lost->state = kState_Lost;
        lost->stateTime = 0.0f;
    }
    winPulseTime += dt;
    if (winPulseTime > 1.0f)
        winPulseTime -= 1.0f;
    const float pulse = ape::FastCos(winPulseTime * 3.1415f * 4.0f) * 0.4f + 1.4f;
    const ape::Vec3 scale = {pulse * scoreScale.x, pulse * scoreScale.y, 1.0f, 0.0f};
    hud::SetFieldScale(scoreHud[winner], scale, 0);
}

// @func 0x003D2514 PingPongMinigame::UpdatePlayers
void PingPongMinigame::UpdatePlayers(float dt)
{
    auto update = [dt](Player& player) {
        if (!player.character || !player.points[0] || !player.points[1] || !player.points[2] || !player.path)
            return;
        const int32_t before = player.state;
        if (player.computer)
            UpdateComputer(player, dt);
        else
            UpdateHuman(player, dt);
        if (player.state == before)
            player.stateTime += dt;
    };
    auto rallyOver = [](const Player& player) { return player.state == 7 || player.state == 8; };
    const bool wasOver = rallyOver(*players[0]);
    update(*players[0]);
    update(*players[1]);
    // A new rally started: the words +0x50 / +0x54 are cleared.
    if (wasOver && !rallyOver(*players[0])) {
        scores[0] = 0;
        scores[1] = 0;
    }
}

// @func 0x003D1AD8 PingPongMinigame::UpdateComputer
// State 0 starts the next point (`nextState`); a server (1) hides the ball
// first; a receiver (4) waits in the middle of its side. State 6: the
// point is lost (dismay clip, the skill values rise), then receive.
void PingPongMinigame::UpdateComputer(Player& player, float dt)
{
    switch (player.state) {
    case 0: {
        player.stateTime = 0.0f;
        player.state = player.nextState;
        if (player.nextState == 1)
            player.ball->entity->SetVisible(false, true, true, true);
        ape::Vec3 middle{};
        player.path->EvaluatePosition(0.5f, middle, false);
        player.MoveToward(middle);
        player.stateTime = 0.0f;
        player.field_74 = false;
        player.swingTime = 0.0f;
        break;
    }
    case 1:
        player.ball->entity->SetVisible(false, true, true, true);
        player.UpdateServe(dt);
        break;
    case 2:
        player.UpdateToss(dt);
        break;
    case 3:
        player.UpdateRally(dt);
        break;
    case 4:
        player.field_74 = false;
        player.path->EvaluatePosition(0.5f, player.restPoint, false);
        player.UpdateReturn(dt);
        break;
    case 5:
        player.UpdatePointWon(dt);
        break;
    case 6: {
        if (player.stateTime == 0.0f) {
            player.ForceClip(kClip_Dismay);
            player.field_0C += 0.1f;
            player.moveSpeed += 0.02f;
        }
        auto* anim = static_cast<components::AnimComponent*>(player.character->GetCharacterComponent());
        if (anim->IsLoopingLayer(0) || player.currentAnim != kClip_Dismay || anim->IsDone(0, false))
            player.EndPoint(4, true);
        break;
    }
    case 7:
        player.UpdateGameWon(dt);
        break;
    case 8:
        player.UpdateGameLost(dt);
        break;
    default:
        break;
    }
}

namespace {
// NOTE: pad bits as the ping pong reads them (0x40 quits, 0x80 rematch).
constexpr uint32_t kPad_Quit = 0x40u;
constexpr uint32_t kPad_Rematch = 0x80u;
bool PadPressed(const AppPlayer& pad, uint32_t button)
{
    return (pad.inputFlags & button) != 0 && (pad.inputMask & button) != 0;
}
} // namespace

AppPlayer& PingPongMinigame::Player::Pad() const
{
    return owner->GetGame()->Player(side).Pad();
}

void PingPongMinigame::Player::StartRematch(Player& winner, Player& loser)
{
    winner.EndPoint(1, false);
    loser.nextState = 4;
    loser.state = 0;
    loser.stateTime = 0.0f;
    loser.field_5E = true;
}

// @func 0x003CCA60 PingPongMinigame::Player::UpdatePadPointWon
void PingPongMinigame::Player::UpdatePadPointWon(float dt)
{
    constexpr uint32_t kScript_PointWon = ape::NameHash("PingPongPointWin_Sly");
    (void)dt;
    if (stateTime == 0.0f) {
        ForceClip(kClip_Cheer);
        owner->rallyHits = 0;
        if (this == &owner->playerA)
            ++owner->scores[0];
        else if (this == &owner->playerB)
            ++owner->scores[1];
        if (index == 0)
            StartObjectScript(kScript_PointWon, nullptr, 0, true);
    }
    auto* anim = static_cast<components::AnimComponent*>(character->GetCharacterComponent());
    if (anim->IsLoopingLayer(0) || currentAnim != kClip_Cheer || anim->IsDone(0, false)) {
        nextState = 1;
        state = 0;
        stateTime = 0.0f;
        ball->state = Ball::kState_None;
    }
}

// @func 0x003CC720 PingPongMinigame::Player::UpdatePadGameWon
void PingPongMinigame::Player::UpdatePadGameWon(float dt)
{
    (void)dt;
    if (stateTime == 0.0f) {
        if (index == 0) {
            StartObjectScript(ape::NameHash("PingPongWin"), nullptr, 0, true);
            StartObjectScript(ape::NameHash("PingPongWin_Sly"), nullptr, 0, true);
        }
        ForceClip(kClip_Cheer);
    }
    PlayClip(kClip_IdleStance, true);
    if (PadPressed(Pad(), kPad_Rematch))
        StartRematch(*this, *opponent);
    ball->state = Ball::kState_None;
    ball->entity->SetVisible(false, true, true, true);
}

// @func 0x003CC420 PingPongMinigame::Player::UpdatePadGameLost
void PingPongMinigame::Player::UpdatePadGameLost(float dt)
{
    (void)dt;
    if (stateTime == 0.0f) {
        if (index == 0) {
            StartObjectScript(ape::NameHash("PingPongLose"), nullptr, 0, true);
            StartObjectScript(ape::NameHash("PingPongWin_Bentley"), nullptr, 0, true);
        }
        ForceClip(kClip_Dismay);
    }
    PlayClip(kClip_IdleStance, true);
    if (PadPressed(Pad(), kPad_Rematch))
        StartRematch(*opponent, *this);
}

// @func 0x003CD290 PingPongMinigame::Player::PadMove
void PingPongMinigame::Player::PadMove(float dt)
{
    constexpr uint32_t kPad_Left = 0x4u;
    constexpr uint32_t kPad_Right = 0x8u;
    const AppPlayer& pad = Pad();
    float stick = pad.GetAnalog(0);
    const float stickY = pad.GetAnalog(1);
    if (std::sqrt(stick * stick + stickY * stickY) < 0.0001f) {
        if (pad.inputFlags & kPad_Left)
            stick = -1.0f;
        if (pad.inputFlags & kPad_Right)
            stick = 1.0f;
    }
    if (owner->GetGame()->camera == nullptr)
        return;
    ape::Vec3 at{};
    ape::Vec3 tangent{};
    path->Evaluate(pathParam, at, tangent, false);
    const float step = stick * 0.1f;
    MoveToward({at.x + tangent.x * step, at.y + tangent.y * step, at.z + tangent.z * step, 0.0f});
    if (dt > 0.0f) {
        const float invDt = 1.0f / dt;
        velocity = {(position.x - at.x) * invDt, (position.y - at.y) * invDt, (position.z - at.z) * invDt, 0.0f};
    }
}

// @func 0x003CE128 PingPongMinigame::CheckRallyAward
void PingPongMinigame::CheckRallyAward()
{
    constexpr uint32_t kAward_PingPong = ape::NameHash("PingPong");
    // The hideouts with a table (0x00ADF900).
    static const uint32_t kHideoutLevels[6] = {ape::NameHash("Arabia Hideout"), ape::NameHash("England Hideout"), 0xC9A34D20u,
                                               0xFE492072u, ape::NameHash("West Hideout"), ape::NameHash("Paris Hideout")};
    if (g_mechanicPingPongAwardNumHits > rallyHits)
        return;
    game::PlayerProgress& progress = game::CurrentProgress();
    const uint16_t before = progress.field_140;
    for (int i = 0; i < 6; ++i) {
        if (kHideoutLevels[i] == GetGame()->pendingLevelHash) {
            progress.field_140 |= uint16_t(1u << i);
            break;
        }
    }
    if (progress.field_140 == before)
        return;
    int marked = 0;
    for (uint16_t bits = progress.field_140; bits != 0; bits &= uint16_t(bits - 1))
        ++marked;
    if (marked == g_mechanicPingPongAwardNumLevels)
        AwardTrophyByName(kAward_PingPong);
}

// @func 0x003CF0F8 PingPongMinigame::Player::UpdatePadServe
// The server moves with the pad (kept off the path's ends); the serve
// button takes the ball in hand. The first player's serve clip plays on the
// upper body layer (bone weights 0xC52D311C).
void PingPongMinigame::Player::UpdatePadServe(float dt)
{
    constexpr uint32_t kScript_ServePrompt = ape::NameHash("PingPongServe");
    constexpr uint32_t kPad_Serve = 0x20u;
    constexpr uint32_t kBone_Hold = ape::NameHash("Spine_2");
    constexpr uint32_t kClip_Serve = 0x57C4CC6Eu;
    constexpr uint32_t kAnim_UpperBody = ape::NameHash("UpperBody");
    constexpr uint32_t kWeights_UpperBody = ape::NameHash("Sly_UpperBody_Mask_NOIK");
    constexpr uint32_t kClip_Serving = ape::NameHash("Serve");  // what the serve records as current
    auto* anim = static_cast<components::AnimComponent*>(character->GetCharacterComponent());
    if (stateTime == 0.0f) {
        StartObjectScript(kScript_ServePrompt, nullptr, 0, true);
        const bool looping = anim->IsLoopingLayer(0);
        if (looping ? currentAnim != kClip_IdleStance : anim->IsDone(0, false))
            ForceClip(kClip_IdleStance);
    }
    PadMove(dt);
    if (index == 0)
        pathParam = std::clamp(pathParam, 0.1f, 0.9f);
    else if (index == 1)
        pathParam = std::min(pathParam, 0.9f);
    if (!PadPressed(Pad(), kPad_Serve))
        return;

    ape::world::ApeSkeletonBone* bone = character->GetBoneByName(kBone_Hold);
    ape::Matrix34 hand;
    ape::world::Matrix34Mul(hand, *bone->model, character->transform);
    const ape::Vec3& side = character->transform.xAxis;
    ball->position = hand.translation;
    ball->state = Ball::kState_Held;
    ball->velocity = {kUp.x * 4.0f - side.x * 0.5f, kUp.y * 4.0f - side.y * 0.5f, kUp.z * 4.0f - side.z * 0.5f,
                      0.0f};
    ball->timeScale = 1.0f;
    state = 2;
    stateTime = 0.0f;
    if (index == 0) {
        anim->PlayAnim(1.0f, 0.1f, 0.0f, 0.0f, kClip_Serve, kAnim_UpperBody, false, -1);
        if (auto* controller = static_cast<anim::AnimController*>(character->animController)) {
            anim::AnimLayer* layer = controller->FindLayer(kAnim_UpperBody);
            if (layer != nullptr && (layer->flags >> 30) == 1)
                layer->SetBoneWeights(anim::FindBoneWeightList(kWeights_UpperBody));
        }
    } else {
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_Serve, 0, false, -1);
    }
    currentAnim = kClip_Serving;
}
// @func 0x003CC068 PingPongMinigame::Player::UpdatePadToss
// As UpdateToss; near the end of its path the toss leans back toward the
// table (first player below 0.1, second above 0.7). NOTE: the second
// player's toss gets the forward part twice, as on the console.
void PingPongMinigame::Player::UpdatePadToss(float dt)
{
    (void)dt;
    if (stateTime < 0.3f) {
        UpdateToss(dt);
        return;
    }
    const ape::Matrix34& frame = character->transform;
    auto add = [](ape::Vec3& v, const ape::Vec3& axis, float scale) {
        v.x += axis.x * scale;
        v.y += axis.y * scale;
        v.z += axis.z * scale;
    };
    ape::Vec3 velocity = {kUp.x * 4.0f, kUp.y * 4.0f, kUp.z * 4.0f, 0.0f};
    if (index == 1) {
        add(velocity, frame.zAxis, 0.3f);
        if (pathParam > 0.7f)
            add(velocity, frame.xAxis, -0.2f);
    } else if (index == 0 && pathParam < 0.1f) {
        add(velocity, frame.xAxis, 0.2f);
        add(velocity, frame.zAxis, -0.1f);
    }
    add(velocity, frame.zAxis, 0.3f);
    ball->velocity = velocity;
    ball->entity->SetVisible(true, true, true, true);
    ball->state = Ball::kState_Dropping;
    ball->timeScale = 1.0f;
    state = 3;
    stateTime = 0.0f;
}
// @func 0x003CE2C0 PingPongMinigame::Player::UpdatePadRally
// As UpdatePadWait; during a swing a ball within 0.8 units of the paddle
// (or of the point 0.3 in front of the character for a first player's
// backhand) goes back. The shot follows the character's own movement,
// bent toward the middle when off centre; the rally count goes up.
void PingPongMinigame::Player::UpdatePadRally(float dt)
{
    constexpr uint32_t kScript_RallyStart = ape::NameHash("PingPongGame");
    constexpr uint32_t kScript_HitSound = ape::NameHash("PingPongHit");
    constexpr uint32_t kBone_PaddleHand = ape::NameHash("Hand_R");
    constexpr uint32_t kClip_Backswinging = ape::NameHash("Power");
    if (stateTime == 0.0f)
        StartObjectScript(kScript_RallyStart, nullptr, 0, true);
    if (ball->position.y <= 0.0f || ball->state == Ball::kState_Bouncing) {
        opponent->state = 5;
        opponent->stateTime = 0.0f;
        state = 6;
        stateTime = 0.0f;
    }
    PadMove(dt);
    PadSwings();

    swingTime -= dt;
    ape::world::ApeSkeletonBone* bone = character->GetBoneByName(kBone_PaddleHand);
    ape::Matrix34 paddleFrame;
    ape::world::Matrix34Mul(paddleFrame, *bone->model, character->transform);
    float reachX = paddleFrame.translation.x;
    float reachZ = paddleFrame.translation.z;
    if (currentAnim == kClip_Backswinging) {
        const ape::Matrix34& frame = character->transform;
        reachX = frame.translation.x + frame.zAxis.x * 0.3f;
        reachZ = frame.translation.z + frame.zAxis.z * 0.3f;
    }
    if (swingTime <= 0.0f) {
        swingTime = 0.0f;
        return;
    }
    const float dx = reachX - ball->position.x;
    const float dz = reachZ - ball->position.z;
    if (std::sqrt(dx * dx + dz * dz) >= 0.8f)
        return;

    if (!computer) {
        ++owner->rallyHits;
        owner->CheckRallyAward();
    }
    ape::Vec3 aim = velocity;
    if (pathParam != 0.5f) {
        const bool low = pathParam < 0.5f;
        const float offCentre = low ? 1.0f - pathParam * 2.0f : pathParam * 2.0f - 1.0f;
        ape::Vec3 tangent{};
        path->EvaluateTangent(pathParam, tangent, false);
        if (low ? aim.z < 0.0f : aim.z > 0.0f)
            aim.z *= 1.0f - offCentre;
        const float bend = (low ? 0.1f : -0.1f) * offCentre;
        aim.x += tangent.x * bend;
        aim.y += tangent.y * bend;
        aim.z += tangent.z * bend;
    }
    HitBall(paddleFrame, aim);

    auto swapRole = [](Player& player) {
        if (player.state == 3 || player.state == 4) {
            player.state = player.state == 3 ? 4 : 3;
            player.stateTime = 0.0f;
        }
    };
    swapRole(*this);
    swapRole(*opponent);
    field_74 = true;
    swingTime = 0.0f;
    StartObjectScript(kScript_HitSound, nullptr, 0, true);
}
// @func 0x003CD4A0 PingPongMinigame::Player::UpdatePadWait
// While the opponent has the ball the character moves with the pad and can
// swing: button 0x20 a forehand (for the first player on its upper body
// layer), 0x10 a backhand (the paddle shows the fast trail); a swing lasts
// 0.3 s and waits for the previous one.
void PingPongMinigame::Player::UpdatePadWait(float dt)
{
    PadMove(dt);
    PadSwings();
    swingTime = std::max(swingTime - dt, 0.0f);
}

void PingPongMinigame::Player::PadSwings()
{
    constexpr uint32_t kPad_Forehand = 0x20u;
    constexpr uint32_t kPad_Backhand = 0x10u;
    constexpr uint32_t kAnim_UpperBody = ape::NameHash("UpperBody");
    constexpr uint32_t kWeights_UpperBody = ape::NameHash("Sly_UpperBody_Mask_NOIK");
    constexpr uint32_t kClip_Forehand = ape::NameHash("PingPong_MiniGame_Swing_Forehand");
    constexpr uint32_t kClip_Backhand = ape::NameHash("PingPong_MiniGame_Swing_Power_Finish");
    constexpr uint32_t kClip_ReturnSwing = 0x16535B78u;
    constexpr uint32_t kClip_Swinging = ape::NameHash("Swing");
    constexpr uint32_t kClip_Backswinging = ape::NameHash("Power");
    constexpr uint32_t kPaddle_Fast = 0x0020D05Cu;
    auto* anim = static_cast<components::AnimComponent*>(character->GetCharacterComponent());
    const AppPlayer& pad = Pad();
    const bool upperBody = index == 0;
    auto play = [&](uint32_t clip, uint32_t layer) { anim->PlayAnim(1.0f, 0.1f, 0.0f, 0.0f, clip, layer, false, -1); };
    // The full body clip has finished (or was not a swing).
    auto bodyFree = [&] {
        return anim->IsLoopingLayer(0) || currentAnim != kClip_Swinging || anim->IsDone(0, false);
    };

    // Forehand.
    bool ready = upperBody ? anim->IsDone(kAnim_UpperBody, false) &&
                                 (currentAnim != kClip_Backswinging || anim->IsDone(0, false))
                           : bodyFree();
    if (ready && PadPressed(pad, kPad_Forehand) && swingTime <= 0.0f) {
        swingTime = 0.3f;
        backhand = false;
        currentAnim = kClip_Swinging;
        if (field_7C) {
            play(kClip_ReturnSwing, upperBody ? kAnim_UpperBody : 0);
        } else if (upperBody) {
            play(kClip_Forehand, kAnim_UpperBody);
            if (auto* controller = static_cast<anim::AnimController*>(character->animController)) {
                anim::AnimLayer* layer = controller->FindLayer(kAnim_UpperBody);
                if (layer != nullptr && (layer->flags >> 30) == 1)
                    layer->SetBoneWeights(anim::FindBoneWeightList(kWeights_UpperBody));
            }
        } else {
            play(kClip_Forehand, 0);
        }
    }

    // Backhand.
    ready = upperBody ? anim->IsDone(kAnim_UpperBody, false) && currentAnim != kClip_Swinging &&
                            (currentAnim != kClip_Backswinging || anim->IsDone(0, false))
                      : bodyFree();
    if (ready && PadPressed(pad, kPad_Backhand) && swingTime <= 0.0f) {
        swingTime = 0.3f;
        backhand = true;
        play(field_7C ? kClip_ReturnSwing : kClip_Backhand, 0);
        static_cast<ape::ApeAnimScriptInstance*>(paddle->GetAnimScript())->SetStateAndUpdate(kPaddle_Fast);
        currentAnim = upperBody ? kClip_Backswinging : kClip_Swinging;
    }
}

// @func 0x003CF648 PingPongMinigame::UpdateHuman
// The pad player's state machine (see UpdateComputer); a press of the quit
// button asks the minigame to end (+0x245).
void PingPongMinigame::UpdateHuman(Player& player, float dt)
{
    constexpr uint32_t kScript_PointLost = ape::NameHash("PingPongPointLose_Sly");
    // NOTE: the console also looks up bone 0xB3521F36 here and ignores it.
    player.field_7C = false;
    switch (player.state) {
    case 0: {
        player.state = player.nextState;
        player.stateTime = 0.0f;
        player.ball->entity->SetVisible(false, true, true, true);
        ape::Vec3 middle{};
        player.path->EvaluatePosition(0.5f, middle, false);
        player.MoveToward(middle);
        player.stateTime = 0.0f;
        player.field_74 = false;
        player.swingTime = 0.0f;
        break;
    }
    case 1:
        player.ball->entity->SetVisible(false, true, true, true);
        player.UpdatePadServe(dt);
        break;
    case 2:
        player.UpdatePadToss(dt);
        break;
    case 3:
        player.UpdatePadRally(dt);
        break;
    case 4:
        player.field_74 = false;
        player.UpdatePadWait(dt);
        break;
    case 5:
        player.UpdatePadPointWon(dt);
        break;
    case 6: {
        if (player.stateTime == 0.0f) {
            player.ForceClip(kClip_Dismay);
            if (player.index == 0)
                StartObjectScript(kScript_PointLost, nullptr, 0, true);
        }
        auto* anim = static_cast<components::AnimComponent*>(player.character->GetCharacterComponent());
        if (anim->IsLoopingLayer(0) || player.currentAnim != kClip_Dismay || anim->IsDone(0, false)) {
            player.nextState = 4;
            player.state = 0;
            player.stateTime = 0.0f;
            player.ball->state = Ball::kState_None;
        }
        break;
    }
    case 7:
        player.UpdatePadGameWon(dt);
        break;
    case 8:
        player.UpdatePadGameLost(dt);
        break;
    default:
        break;
    }
    if (PadPressed(player.Pad(), kPad_Quit))
        s_active->field_245 = true;
}
// @func 0x003CDEA0 PingPongMinigame::Player::HitBall
void PingPongMinigame::Player::HitBall(const ape::Matrix34& paddleFrame, const ape::Vec3& aim)
{
    const ape::Vec3 from = ball->position;
    const ape::Vec3& paddle = paddleFrame.translation;
    ape::Vec3 shot = {from.x - paddle.x + aim.x * 0.3f, aim.y * 0.3f, from.z - paddle.z + aim.z * 0.3f, 0.0f};
    const float shotLength = std::sqrt(shot.x * shot.x + shot.y * shot.y + shot.z * shot.z);
    if (shotLength > 0.1f)
        shot = {shot.x / shotLength, shot.y / shotLength, shot.z / shotLength, 0.0f};

    // The far half: its edge runs from `near` to `far` (the net line), its
    // width along the far point's Z axis (both flattened).
    const ape::Matrix34& nearFrame = points[1]->GetLocal();
    const ape::Matrix34& farFrame = points[2]->GetLocal();
    const ape::Vec3& farPos = farFrame.translation;
    ape::Vec3 across = {farPos.x - nearFrame.translation.x, 0.0f, farPos.z - nearFrame.translation.z, 0.0f};
    const float acrossLength = std::sqrt(across.x * across.x + across.z * across.z);
    across = {across.x / acrossLength, 0.0f, across.z / acrossLength, 0.0f};
    const float widthLength = std::sqrt(farFrame.zAxis.x * farFrame.zAxis.x + farFrame.zAxis.z * farFrame.zAxis.z);
    const ape::Vec3 width = {farFrame.zAxis.x / widthLength, 0.0f, farFrame.zAxis.z / widthLength, 0.0f};

    // The ball's place projected on the line 0.13 units before `far`.
    const ape::Vec3 lineOrigin = {farPos.x - across.x * 0.13f, farPos.y, farPos.z - across.z * 0.13f, 0.0f};
    const float t = across.x * (lineOrigin.x - from.x) + across.z * (lineOrigin.z - from.z);
    const ape::Vec3 onLine = {from.x + across.x * t, from.y, from.z + across.z * t, 0.0f};
    // Sideways: where the ball is, pushed by the shot direction, at most
    // 1.4 units from the middle.
    const float push = (width.x * shot.x + width.z * shot.z) * 1.2f;
    const float side = std::clamp(width.x * (onLine.x - farPos.x + width.x * push) +
                                      width.z * (onLine.z - farPos.z + width.z * push),
                                  -1.4f, 1.4f);
    const ape::Vec3& up = farFrame.yAxis;
    ball->arcFrom = from;
    ball->arcTo = {farPos.x + width.x * side + up.x * 0.06f, farPos.y + up.y * 0.06f,
                   farPos.z + width.z * side + up.z * 0.06f, 0.0f};
    ball->arcDuration = 1.0f;
    ball->arcTime = 0.0f;
    ball->state = Ball::kState_Arc;
    if (backhand)
        ball->timeScale += 0.2f;
}

// @func 0x003D0598 PingPongMinigame::Player::UpdateRally
// A ball that reaches the floor or dies on the table gives the opponent the
// point. The character aims for the ball's line (with some random error,
// mirrored for the two sides); once the ball is within reach (0.8 x the
// move speed) of the paddle a swing starts (forehand, one time in four a
// backhand) and, during the 0.3 s swing, hits it back: the shot goes
// toward the side away from the opponent, bent toward the middle when the
// character stands off centre. Then both players swap roles.
void PingPongMinigame::Player::UpdateRally(float dt)
{
    constexpr uint32_t kBone_PaddleHand = ape::NameHash("Hand_R");
    constexpr uint32_t kClip_Forehand = ape::NameHash("PingPong_MiniGame_Swing_Forehand");
    constexpr uint32_t kClip_Backhand = ape::NameHash("PingPong_MiniGame_Swing_Power_Finish");
    constexpr uint32_t kClip_ReturnSwing = 0x16535B78u;
    constexpr uint32_t kClip_Swinging = ape::NameHash("Swing");  // what the swing records as current
    constexpr uint32_t kPaddle_Fast = 0x0020D05Cu;
    constexpr uint32_t kScript_HitSound = ape::NameHash("PingPongHit");
    auto random = [] { return ape::RandomUnit(ape::g_gameRandom); };

    if (ball->position.y <= 0.0f || ball->state == Ball::kState_Bouncing) {
        opponent->state = 5;
        opponent->stateTime = 0.0f;
        state = 6;
        stateTime = 0.0f;
    }

    // Head for the point of the path level with the ball (or where an arc
    // will land).
    ape::Vec3 axis{};
    path->EvaluateTangent(0.5f, axis, false);
    const ape::Vec3& ballAt = ball->state == Ball::kState_Arc ? ball->arcTo : ball->position;
    const ape::Vec3& at = character->transform.translation;
    const float along = axis.x * (ballAt.x - at.x) + axis.y * (ballAt.y - at.y) + axis.z * (ballAt.z - at.z);
    const ape::Vec3 level = {at.x + axis.x * along, at.y + axis.y * along, at.z + axis.z * along, 0.0f};
    float param = path->FindClosestParam(level, nullptr, nullptr);
    const float error = random() * 0.04f - 0.02f;
    const float error2 = random() * 0.05f;
    if (1.0f - pathParam < opponent->pathParam)
        param += error + error2;
    else
        param -= error + error2;
    path->EvaluatePosition(std::clamp(param, 0.0f, 1.0f), restPoint, false);

    swingTime -= dt;
    const float speed = field_5E ? 1.4f : moveSpeed;
    const ape::Vec3& forward = character->transform.zAxis;
    const float reachX = at.x + forward.x * 0.3f;
    const float reachZ = at.z + forward.z * 0.3f;
    auto ballInReach = [&] {
        const float dx = reachX - ball->position.x;
        const float dz = reachZ - ball->position.z;
        return std::sqrt(dx * dx + dz * dz) < speed * 0.8f;
    };
    auto* anim = static_cast<components::AnimComponent*>(character->GetCharacterComponent());

    if (swingTime <= 0.0f) {
        if ((anim->IsLoopingLayer(0) || anim->IsDone(0, false)) && ballInReach()) {
            // NOTE: the console keeps the generator's raw seed bits here.
            const bool forehand = ape::RandomInt(ape::g_gameRandom, 0, 3) != 0;
            swingTime = 0.3f;
            backhand = !forehand;
            const uint32_t clip = field_7C ? kClip_ReturnSwing : forehand ? kClip_Forehand : kClip_Backhand;
            anim->PlayAnim(1.0f, 0.1f, 0.0f, 0.0f, clip, 0, false, -1);
            currentAnim = kClip_Swinging;
            if (backhand)
                static_cast<ape::ApeAnimScriptInstance*>(paddle->GetAnimScript())->SetStateAndUpdate(kPaddle_Fast);
        }
        UpdateReturn(dt);
        return;
    }

    if (!ballInReach()) {
        UpdateReturn(dt);
        return;
    }

    // The hit, from the paddle hand with the paddle at table height.
    ape::world::ApeSkeletonBone* bone = character->GetBoneByName(kBone_PaddleHand);
    ape::Matrix34 paddleFrame;
    ape::world::Matrix34Mul(paddleFrame, *bone->model, character->transform);
    paddleFrame.translation = {reachX, 2.0f, reachZ, paddleFrame.translation.pad};

    ape::Vec3 aim{};
    path->EvaluateTangent(pathParam, aim, false);
    if (opponent->pathParam > 0.5f)
        aim = {-aim.x, -aim.y, -aim.z, 0.0f};
    const float strength = (1.0f + random() * 0.6f - 0.3f) * field_0C;
    aim = {aim.x * strength, aim.y * strength, aim.z * strength, 0.0f};
    if (pathParam != 0.5f) {
        // Off centre: bend the shot back toward the middle.
        const bool low = pathParam < 0.5f;
        const float offCentre = low ? 1.0f - pathParam * 2.0f : pathParam * 2.0f - 1.0f;
        ape::Vec3 tangent{};
        path->EvaluateTangent(pathParam, tangent, false);
        if (low ? aim.z < 0.0f : aim.z > 0.0f)
            aim.z *= 1.0f - offCentre;
        const float bend = (low ? 0.1f : -0.1f) * offCentre;
        aim.x += tangent.x * bend;
        aim.y += tangent.y * bend;
        aim.z += tangent.z * bend;
    }
    HitBall(paddleFrame, aim);

    auto swapRole = [](Player& player) {
        if (player.state == 3 || player.state == 4) {
            player.state = player.state == 3 ? 4 : 3;
            player.stateTime = 0.0f;
        }
    };
    swapRole(*this);
    swapRole(*opponent);
    field_74 = true;
    swingTime = 0.0f;
    field_5E = false;
    StartObjectScript(kScript_HitSound, nullptr, 0, true);
    UpdateReturn(dt);
}
// @func 0x003D26B8 PingPongMinigame::UpdateCamera
// The table camera follows the level's table camera record. NOTE: the
// console reads the record's field of view before checking it exists;
// without the record the view is the identity and the mode's field of view
// stays.
void PingPongMinigame::UpdateCamera()
{
    if (GetGame()->camera == nullptr)
        return;
    auto* mode = static_cast<camera::FixedCameraMode*>(tableCamera);
    if (const ape::world::ApeCameraDef* def = FindCameraDef(kCamera_Table)) {
        mode->transform = CameraDefView(*def);
        mode->fov = def->m_fov;
    } else {
        mode->transform = IdentityMatrix();
    }
}

// @func 0x003D35E8 PingPongMinigame::AttachPaddlesCallback
// The game hands the queued minigame back as the second argument.
void PingPongMinigame::AttachPaddlesCallback(void* context, entity::Entity* owner)
{
    (void)context;
    reinterpret_cast<PingPongMinigame*>(owner)->AttachPaddles();
}
// @func 0x003D33AC PingPongMinigame::AttachPaddles
// Each paddle goes to its character's paddle hand bone (hash 0xAACCC4A2);
// the second player, and a character without that bone, use bone
// 0x0408E092. The paddle is then shown.
void PingPongMinigame::AttachPaddles()
{
    constexpr uint32_t kBone_PaddleHand = ape::NameHash("Hand_R_Attach");
    constexpr uint32_t kBone_Fallback = ape::NameHash("GearA");
    for (int i = 0; i < 2; ++i) {
        entity::Entity* character = characters[i];
        entity::Entity* paddle = paddles[i];
        character->object->UpdateWorld(false, false);
        character->object->GetSkeleton()->UpdateModel();
        ape::world::ApeSkeletonBone* bone = character->GetBoneByName(kBone_PaddleHand);
        if (bone == nullptr || i == 1)
            bone = character->GetBoneByName(kBone_Fallback);
        ape::Matrix34 world;
        ape::world::Matrix34Mul(world, *bone->model, character->transform);
        if (paddle != nullptr)
            paddle->SetTransform(world);
        paddle->SetVisible(true, true, true, true);
    }
}

// @func 0x0077E9AC PingPongMinigame::Slot22
bool PingPongMinigame::Slot22() { return false; }
// @func 0x0077E9B4 PingPongMinigame::Slot23
bool PingPongMinigame::Slot23() { return false; }
// @func 0x0077E9BC PingPongMinigame::Slot24
bool PingPongMinigame::Slot24() { return false; }

// @func 0x0077B384 QteMinigame::~QteMinigame
// @func 0x0077E9C4 QteMinigame::~QteMinigame (deleting)
QteMinigame::~QteMinigame() = default;

MinigameListener::~MinigameListener()
{
    if (joined)
        ListenerLeaveAllGroups(this);
}

// @func 0x0077B514 FencingMinigame::~FencingMinigame
// @func 0x0077EBA4 FencingMinigame::~FencingMinigame (deleting)
// @func 0x0077EC98 FencingMinigame::~FencingMinigame (thunk, +0x38)
// @func 0x0077EC1C FencingMinigame::~FencingMinigame (deleting thunk, +0x38)
FencingMinigame::~FencingMinigame() = default;

// @func 0x003D360C QteShakeDetector::Update
void QteShakeDetector::Update(float dt)
{
    const AppPlayer& pad = GetAppRuntime().players[0];
    const float x = pad.GetAnalog(0x12);
    const float y = pad.GetAnalog(0x13);
    const float z = pad.GetAnalog(0x14);
    if (timer >= timeout)
        return;
    // PC: nothing at all comes from a pad without motion sensors; pushing the left stick over is the shake then.
    float strength = std::sqrt(x * x + y * y + z * z);
    if (strength == 0.0f) {
        const float stickX = pad.GetAnalog(0), stickY = pad.GetAnalog(1);
        strength = std::sqrt(stickX * stickX + stickY * stickY);
    }
    if (strength > threshold) {
        timer = 0.0f;
        triggered = true;
    } else {
        timer += dt;
    }
}

// @func 0x003D8A80 QteMinigame::OnGamePaused
void QteMinigame::OnGamePaused(bool paused)
{
    if (!paused)
        return;
    for (size_t i = 0; i < config->events.Count() && i < eventStates.size(); ++i) {
        if (config->events[i].type == goals::GoalQteGame::kEvent_Button && eventStates[i].buttonObject)
            eventStates[i].buttonObject->SetVisible(false, true);
    }
}

// -- quick time events ---------------------------------------------------------------

namespace {
constexpr uint32_t kHud_QtePrompt = ape::NameHash("DanceMenu");  // NOTE: name not recovered
constexpr uint32_t kHud_QteEnd = ape::NameHash("FX_Shake");  // NOTE: name not recovered
constexpr uint32_t kState_ScriptEnd = 0x00010CBBu;
constexpr uint32_t kState_SetCompleted = ape::NameHash("rewardSeqSuccess");
constexpr uint64_t kClass_InQte = 0x40000000u;        // NOTE: class bit of the player's character
constexpr uint32_t kQteSoundCategory = 3;
constexpr uint32_t kState_ButtonFailed = ape::NameHash("inputFail");  // button object script
constexpr uint32_t kState_ButtonHit = ape::NameHash("inputSuccess");  // button object script
constexpr uint32_t kState_EventFailed = ape::NameHash("ButtonFail");  // director
constexpr uint32_t kState_SetHit = ape::NameHash("rewardButtonSuccess");  // director: a hit counted for a set
constexpr uint32_t kState_ButtonHitAlone = ape::NameHash("ButtonSuccess");  // director: a hit outside any set

// Director states of the prompt levels (low, medium, high).
constexpr uint32_t kState_LevelEnter[3] = {ape::NameHash("StartLowMood"), ape::NameHash("StartMedMood"), ape::NameHash("StartHighMood")};
} // namespace

// @func 0x003D3704 QteMinigame::QteMinigame
QteMinigame::QteMinigame(SlyGame* gameIn, const Config* configIn, uint32_t library, void* ownerIn)
    : Minigame(gameIn, library, configIn->lifetimeScript, ownerIn), config(configIn)
{
    eventStates.resize(config->events.Count());
    field_1B4 = config->field_10C;
    field_1B8 = config->field_10C;
    flags1C |= 4u;
}

// @func 0x003D4934 QteMinigame::CleanUp
void QteMinigame::CleanUp()
{
    for (size_t i = 0; i < config->events.Count() && i < eventStates.size(); ++i) {
        if (config->events[i].type != goals::GoalQteGame::kEvent_Button)
            continue;
        EventState& state = eventStates[i];
        if (state.buttonObject) {
            state.buttonObject->SetVisible(false, true);
            state.buttonObject->Release();
            state.buttonObject = nullptr;
        }
        if (state.buttonScript) {
            state.buttonScript->SetState(kState_ScriptEnd);
            state.buttonScript->SetRemoveWhenFinished(true);
            state.buttonScript = nullptr;
        }
    }
    std::fill(std::begin(promptParts), std::end(promptParts), nullptr);
    hud::ShowByName(kHud_QtePrompt, false, false, false);

    if (controllable) {
        controllable->SetActive(false);
        controllable->Release(false);
        controllable = nullptr;
    }
    if (guiFrame)
        guiFrame->SetVisible(false);

    setProgress.clear();
    for (EventState& state : eventStates) {
        if (state.prompt) {
            delete state.prompt;
            state.prompt = nullptr;
        }
    }

    StopSequenceByName(config->seqScript);
    StopAllSounds();
    if (entity::Entity* player = g_game->PlayerCharacter(0))
        player->SetClassBit(kClass_InQte, false);

    flags &= ~(kFlag_02000000 | kFlag_01000000);
    hud::ShowByName(kHud_QteEnd, false, true, false);
    shake = QteShakeDetector{};
}

// @func 0x003D3FD0 QteMinigame::Reset
void QteMinigame::Reset()
{
    // Button object instances and the button script states (with / without
    // an animation set), in GoalQteGame::Button order.
    static constexpr uint32_t kButtonInstance[4] = {ape::NameHash("STATIC_DanceMenuT"), ape::NameHash("STATIC_DanceMenuX"), ape::NameHash("STATIC_DanceMenuO"), ape::NameHash("STATIC_DanceMenuS")};
    static constexpr uint32_t kButtonScriptInSet[4] = {ape::NameHash("GoldDanceButton_Triangle_Lifetime"), ape::NameHash("GoldDanceButton_X_Lifetime"), ape::NameHash("GoldDanceButton_Circle_Lifetime"), ape::NameHash("GoldDanceButton_Square_Lifetime")};
    static constexpr uint32_t kButtonScriptAlone[4] = {ape::NameHash("DanceButton_Triangle_Lifetime"), ape::NameHash("DanceButton_X_Lifetime"), ape::NameHash("DanceButton_Circle_Lifetime"), ape::NameHash("DanceButton_Square_Lifetime")};
    static constexpr uint32_t kVar_EventIndex = ape::NameHash("EventIndex");
    static constexpr uint32_t kPromptPart[5] = {ape::NameHash("STATIC_DanceMenuWindow"), ape::NameHash("STATIC_DanceMenuTextA"), ape::NameHash("STATIC_DanceMenuTextB"), ape::NameHash("STATIC_DanceMenuTextC"), ape::NameHash("STATIC_DanceMenuTextD")};
    constexpr float kStepTime = 0.0167f;
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};

    StopAllSounds();
    comboCount = 0;
    field_1B4 = config->field_10C;
    field_1B8 = config->field_10C;
    promptLevel = 2;
    field_1E8 = -1;
    flags = (flags | kFlag_Running) & ~(kFlag_10000000 | kFlag_AnimsLocked);

    eventStates.assign(config->events.Count(), EventState{});
    setProgress.clear();
    for (const auto& set : config->animSets)
        setProgress[set.first] = AnimSetProgress{};

    // The last event that waits for the player (a button or a shake).
    for (size_t i = config->events.Count(); i-- > 0;) {
        const int32_t type = config->events[i].type;
        if (type == goals::GoalQteGame::kEvent_Button || type == goals::GoalQteGame::kEvent_Shake) {
            field_1E8 = static_cast<int32_t>(i);
            break;
        }
    }

    // The controllable becomes the first player's character.
    // NOTE: the console passes one more (true) argument.
    game->SwitchPlayerCharacter(0, config->controllableDef, nullptr, false, false, false, false);
    game->ClearCameraModes();
    entity::Entity* character = game->PlayerCharacter(0);
    if (character)
        character->classBits |= kClass_InQte;
    controllable = character && character->HasTypeBit(3) ? static_cast<entity::ScriptedEntity*>(character) : nullptr;
    if (controllable) {
        controllable->AddRef();
        controllable->SetActive(true);
    }

    if ((guiFrame = ape::FindGuiObject(config->guiParentFrame, nullptr)) != nullptr)
        guiFrame->SetVisible(true);

    soundName = audio::CreateSoundName(config->bgMusic, 0);
    if (audio::SoundNameHasDef(soundName)) {
        audio::SoundParams params;
        voice = audio::Requests().RequestImmediate(soundName, &params);
        audio::SetRequestBusA(params, nullptr);
        audio::SetRequestBusB(params, nullptr);
    }

    flags &= ~0x08000000u;
    SetState(0, 1);

    ape::ApeAnimScriptVar* var = script ? script->FindVar(kVar_EventIndex) : nullptr;
    if (var && var->GetType() == ape::AnimScriptVarType::Int) {
        eventVar = static_cast<ape::ApeAnimScriptIntVar*>(var);
        eventVar->SetInt(-2);
    }
    if (script)
        script->Update(kStepTime);

    if (controllable && controllable->def)
        game->ShowPlayerHudScreen(controllable->PlayerSlot(), controllable->def->GetDisplayName(), true);
    hud::UpdateMeterB();
    hud::ShowTextByName(-1.0f, kHud_QtePrompt, nullptr, true, false, nullptr, kNoTint);
    hud::HudObject* prompt = hud::Find(kHud_QtePrompt);
    if (!prompt)
        return;
    for (int i = 0; i < 5; ++i)
        promptParts[i] = FindInHierarchy(prompt->object, kPromptPart[i]);

    // Every button event gets its own copy of the button's object, running
    // the button script.
    ape::world::ApeObj* templates[4];
    for (int i = 0; i < 4; ++i)
        templates[i] = ape::world::FindInstance(kButtonInstance[i], 0);
    for (size_t i = 0; i < config->events.Count(); ++i) {
        const Event& event = config->events[i];
        if (event.type != goals::GoalQteGame::kEvent_Button)
            continue;
        EventState& state = eventStates[i];
        const uint32_t button = event.data[0];
        if (button < 4 && templates[button])
            state.buttonObject = templates[button]->Clone(ape::world::kClone_Children | 0x04u);
        if (!state.buttonObject)
            continue;
        const uint32_t scriptHash =
            button < 4 ? (event.animSet >= 0 ? kButtonScriptInSet[button] : kButtonScriptAlone[button]) : 0;
        state.buttonScript = StartObjectScript(scriptHash, components::WorldObjectScriptRef(state.buttonObject), 0, true);
        ape::world::AddToDynamicObjects(state.buttonObject, true);
        if (state.buttonScript) {
            state.buttonScript->SetRemoveWhenFinished(false);   // NOTE: clears flag 0x200 of the instance
            state.buttonScript->Update(kStepTime);
        }
    }
}

namespace {
// Plays `clip` on the controllable unless a finished set locked the animations.
void PlayControllableClip(entity::ScriptedEntity* controllable, uint32_t flags, uint32_t clip)
{
    if ((flags & QteMinigame::kFlag_AnimsLocked) || clip == 0 || !controllable)
        return;
    if (auto* anim = static_cast<components::AnimComponent*>(controllable->GetCharacterComponent()))
        anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, -1);
}
} // namespace

namespace {
// Data word `i` of an event read as a float.
float EventFloat(const goals::GoalQteGame::Event& event, int i)
{
    float value;
    std::memcpy(&value, &event.data[i], sizeof value);
    return value;
}
} // namespace

// @func 0x003D6C18 QteMinigame::StartEvent
void QteMinigame::StartEvent(uint32_t index)
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};
    constexpr uint32_t kState_SequenceStart = ape::NameHash("onSequenceStart");  // director
    constexpr uint32_t kState_ShakeStart = ape::NameHash("onShakeStart");  // director
    using goals::GoalQteGame;

    const Event& event = config->events[index];
    EventState& state = eventStates[index];

    // The presses under the reward of a set (the coins and the dance that
    // goes with them) are left out; they only come after a failed set.
    bool runByType = true;
    if (event.skippedBySet >= 0) {
        auto it = setProgress.find(event.skippedBySet);
        if (it != setProgress.end() && it->second.status != kSet_Failed) {
            state.status = kStatus_Succeeded;
            runByType = false;
        }
    }

    if (runByType) {
        switch (event.type) {
        case GoalQteGame::kEvent_Button:
            if (event.startTime - field_1B4 <= 0.0f)
                state.status = kStatus_Succeeded;   // its time has already passed
            break;

        case GoalQteGame::kEvent_Sequence: {
            // data: health threshold, cutscene above it, cutscene below it.
            uint32_t cutscene = event.data[2];
            if (controllable) {
                const float ratio = controllable->maxHealth > 0.0f ? controllable->health / controllable->maxHealth : 0.0f;
                if (ratio >= EventFloat(event, 0))
                    cutscene = event.data[1];
            }
            if (script)
                script->SetStateAndUpdate(kState_SequenceStart);
            if (cutscene) {
                game->QueueCutscene(cutscene, scriptLibrary, false, nullptr, 0, 0, nullptr, false, false, false);
                state.cutscene = cutscene;
            } else {
                state.status = kStatus_Succeeded;
            }
            flags &= ~kFlag_Running;
            SetSequenceEnabled(config->seqScript, false, true);
            break;
        }

        case GoalQteGame::kEvent_ShowHud:
            ShowPromptIfButtonNext(index);   // the prompt HUD shows up when a button comes next
            break;

        case GoalQteGame::kEvent_Script: {
            ape::ApeAnimScriptInstance* slot = nullptr;
            ReplaceObjectScript(slot, event.data[0], scriptLibrary, nullptr, 0, false);
            state.status = kStatus_Succeeded;
            break;
        }

        case GoalQteGame::kEvent_ChangeState:
            if (script)
                script->SetStateAndUpdate(event.data[0]);
            state.status = kStatus_Succeeded;
            break;

        case GoalQteGame::kEvent_EnableInput:
            flags = (flags & ~kFlag_Running) | (event.data[0] ? kFlag_Running : 0u);   // "Enable"
            state.status = kStatus_Succeeded;
            break;

        case GoalQteGame::kEvent_Shake: {
            state.status = kStatus_Active;
            hud::ShowByName(kHud_QtePrompt, false, true, false);
            flags |= kFlag_02000000 | kFlag_01000000;
            hud::ShowTextByName(-1.0f, kHud_QteEnd, nullptr, true, false, hud::Find(kHud_QtePrompt), kNoTint);

            // The shake animation, or the prompt level's idle without one.
            uint32_t clip = event.data[1];
            if (!clip && promptLevel >= 0 && promptLevel < 3)
                clip = config->prompts[promptLevel].idleAnim;
            PlayControllableClip(controllable, flags, clip);

            SetSequenceEnabled(config->seqScript, false, true);
            field_1DC = 1;
            if (game->camera)
                game->camera->PlayClipByHash(1.0f, 0.25f, 0.0f, event.data[2], 0, false);   // ShakeCameraAnim
            field_1E0 = event.data[3];
            shake = QteShakeDetector{};
            shake.threshold = EventFloat(event, 12);   // ShakeThreshold
            shake.timeout = EventFloat(event, 11);     // ShakeTolerance
            if (script)
                script->SetStateAndUpdate(kState_ShakeStart);
            break;
        }
        default:
            break;
        }
    }

    if (state.status == kStatus_Succeeded)
        BookEventResult(index);
    else
        state.status = kStatus_Active;
}

void QteMinigame::ShowPromptIfButtonNext(uint32_t index)
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};
    using goals::GoalQteGame;
    for (uint32_t next = index + 1; next < config->events.Count(); ++next) {
        const int32_t type = config->events[next].type;
        if (type == GoalQteGame::kEvent_Sequence || type == GoalQteGame::kEvent_ShowHud ||
            type == GoalQteGame::kEvent_EnableInput)
            return;
        if (type == GoalQteGame::kEvent_Button) {
            hud::ShowTextByName(-1.0f, kHud_QtePrompt, nullptr, true, false, hud::Find(kHud_QteEnd), kNoTint);
            return;
        }
    }
}

void QteMinigame::EndShake(uint32_t index, bool succeeded)
{
    const Event& event = config->events[index];
    // SHAKE words 5/6: SuccessAnim / FailAnim; a success without its own
    // animation falls back to the prompt level's idle.
    uint32_t clip = succeeded ? event.data[5] : event.data[6];
    if (succeeded && !clip && promptLevel >= 0 && promptLevel < 3)
        clip = config->prompts[promptLevel].idleAnim;
    PlayControllableClip(controllable, flags, clip);

    // Word 4: the camera clip of the result; without one the sequence
    // simply resumes.
    if (event.data[4] == 0) {
        SetSequenceEnabled(config->seqScript, true, true);
    } else {
        field_1DD = 1;
        if (game->camera)
            game->camera->PlayClipByHash(1.0f, 0.25f, 0.0f, event.data[4], 0, false);
    }
}

// @func 0x003D5EE8 QteMinigame::UpdateEvent
void QteMinigame::UpdateEvent(uint32_t index, float dt)
{
    using goals::GoalQteGame;
    constexpr uint32_t kState_TrackedEventDone = ape::NameHash("endGameplay");  // director, for the event of field_1E8
    constexpr uint32_t kState_ShakeFailed = ape::NameHash("shakeFail");  // director
    constexpr uint32_t kState_ShakeSucceeded = ape::NameHash("shakeSuccess");  // director

    const Event& event = config->events[index];
    EventState& state = eventStates[index];
    const float now = field_1B4;   // sequence clock
    auto signalTracked = [&] {
        if (static_cast<int32_t>(index) == field_1E8 && script)
            script->SetStateAndUpdate(kState_TrackedEventDone);
    };

    // A button not pressed by the end of its window is missed.
    if (event.type == GoalQteGame::kEvent_Button && now > EventFloat(event, 5)) {
        OnEventFailed(static_cast<int>(index));
        return;
    }
    // A sequence event is done once its cutscene has played out.
    if (event.type == GoalQteGame::kEvent_Sequence && !IsSequenceRunning(state.cutscene) &&
        !game->IsSequenceQueued(state.cutscene)) {
        OnEventSucceeded(static_cast<int>(index));
        return;
    }

    if (event.type == GoalQteGame::kEvent_Button) {
        // Only the earliest waiting button event takes input.
        if (field_1BC == -1)
            field_1BC = static_cast<int32_t>(index);
        if ((flags & kFlag_Running) && field_1BC == static_cast<int32_t>(index)) {
            const bool inWindow = now >= EventFloat(event, 4) && now <= EventFloat(event, 5);
            const uint32_t wanted = 1u << (event.data[0] & 3);
            if (inWindow && (g_mechanicQTEGameCheatAlwaysSucceedInput || buttonInput == wanted)) {
                OnButtonSucceeded(static_cast<int>(index));
                signalTracked();
                return;
            }
            // A fresh press of any button outside the window (or of the
            // wrong one inside it) is a miss.
            if (buttonInput != 0 && buttonInput < (1u << kHeldShift)) {
                OnEventFailed(static_cast<int>(index));
                signalTracked();
                return;
            }
        }

        // The prompt grows in and fades up.
        if (!(flags & (kFlag_Hit | kFlag_Missed)) && state.prompt) {
            float t = state.promptGrowTime != 0.0f ? (now - state.promptGrowStart) / state.promptGrowTime : 0.0f;
            t = std::clamp(t, 0.0f, 1.0f);
            ape::Vec3 scale{};
            scale.x = state.promptScaleFrom[0] + (state.promptScaleTo[0] - state.promptScaleFrom[0]) * t;
            scale.y = state.promptScaleFrom[1] + (state.promptScaleTo[1] - state.promptScaleFrom[1]) * t;
            scale.z = state.promptScaleFrom[2] + (state.promptScaleTo[2] - state.promptScaleFrom[2]) * t;
            state.prompt->SetScale(scale);
            ape::xml::Color8 color = state.prompt->GetColor();
            color.a = static_cast<uint8_t>(t * 255.0f);
            state.prompt->SetColor(color);
            state.prompt->Invalidate();
        }
        return;
    }

    if (event.type != GoalQteGame::kEvent_Shake)
        return;

    // SHAKE words: 0 ShakeAnim (played on the first shake), 7/8 the shake
    // window, 9 EndTime, 13/14 animation speed at the window's start/end.
    if (now > EventFloat(event, 9)) {
        // Kept shaking to the end.
        state.status = kStatus_Succeeded;
        flags &= ~(kFlag_02000000 | kFlag_01000000);
        if (game->cutsceneQueue.Count() == 0)
            ShowPromptIfButtonNext(index);
        hud::ShowByName(kHud_QteEnd, false, true, false);
        if (controllable) {
            controllable->AddHealth(config->field_FC);
            g_game->SnapPlayerMeter(controllable->PlayerSlot());
            UpdatePromptLevel();
        }
        if (script)
            script->SetStateAndUpdate(kState_ShakeSucceeded);
        signalTracked();
        EndShake(index, true);
        return;
    }
    if (now < EventFloat(event, 7))
        return;

    const bool wasTriggered = shake.triggered;
    shake.Update(dt);
    if (!wasTriggered && shake.triggered && !(flags & kFlag_AnimsLocked) && event.data[0] && controllable) {
        if (auto* anim = static_cast<components::AnimComponent*>(controllable->GetCharacterComponent()))
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, event.data[0], 0, false, -1);
    }

    const bool shaking = shake.timer < shake.timeout;
    flags = (flags & ~kFlag_01000000) | (shaking ? kFlag_01000000 : 0u);
    if (shaking) {
        // The animation speeds up across the window.
        const float start = EventFloat(event, 7);
        const float t = (now - start) / (EventFloat(event, 9) - start);
        const float speed = EventFloat(event, 13) + t * (EventFloat(event, 14) - EventFloat(event, 13));
        if (controllable) {
            if (auto* anim = static_cast<components::AnimComponent*>(controllable->GetCharacterComponent()))
                anim->SetLayerSpeed(speed, 0);
        }
        return;
    }
    if (now < EventFloat(event, 8))
        return;

    // Stopped shaking for too long inside the window: failed.
    if (script)
        script->SetStateAndUpdate(kState_ShakeFailed);
    flags &= ~kFlag_02000000;
    OnEventFailed(-1);
    signalTracked();
    state.status = kStatus_Failed;
    hud::ShowByName(kHud_QteEnd, false, true, false);
    if (game->cutsceneQueue.Count() == 0)
        ShowPromptIfButtonNext(index);
    EndShake(index, false);
}

namespace {
// File-static byte 0x00F65848: a cutscene was queued last frame, so the
// button prompt has to come back once it is over.
bool s_qtePromptInterrupted = true;
constexpr uint32_t kState_MusicStarted = ape::NameHash("OnStartMusic");  // director
constexpr uint32_t kScript_QteBeat = 0xF04CFA58u;        // global script pulsing the prompt on the beat
} // namespace

// @func 0x003D75A8 QteMinigame::OnMessage
// With Mechanic.QTEGame.DebugDraw / DebugDrawEvents it also shows the clock,
// the controllable's animation and one label per event.
bool QteMinigame::OnMessage(const Message& message)
{
    static const uint8_t kOpaque[4] = {0, 0, 0, 255};
    static const uint8_t kClear[4] = {0, 0, 0, 0};
    if (message.type != kMsg_Update)
        return true;

    switch (GetState(0)) {
    case 1:
        if (g_mechanicQTEGameDebugDraw)
            DrawPlayingDebug();
        UpdatePlaying(message.dt);
        if (controllable && controllable->health <= 0.0f) {
            // The controllable ran out of health: the minigame is lost.
            GameEvent event;
            InitEvent0E(event, reinterpret_cast<uintptr_t>(this));
            game->RecordEvent(0, event);
            return true;
        }
        break;
    case 2:
        // Ending: after the end delay hide the lane and fade out.
        if (TimeInState(0) >= config->endDelayTime) {
            for (uint32_t i = 0; i < config->events.Count() && i < eventStates.size(); ++i) {
                if (config->events[i].type == goals::GoalQteGame::kEvent_Button && eventStates[i].buttonObject)
                    eventStates[i].buttonObject->SetVisible(false, true);
            }
            hud::ShowByName(kHud_QtePrompt, false, false, false);
            if (config->fadeOutTime > 0.0f) {
                game->screenFade.Start(config->fadeOutTime, ape::xml::Color8{kClear[0], kClear[1], kClear[2], kClear[3]},
                                       ape::xml::Color8{kOpaque[0], kOpaque[1], kOpaque[2], kOpaque[3]}, false, false);
            }
            SetState(0, 3);
        }
        break;
    case 3:
        // Won: report it once the fade is over and fade back in.
        if (game->Flag1282A0Clear()) {
            GameEvent event;
            InitEvent0D(event, reinterpret_cast<uintptr_t>(this));
            game->RecordEvent(0, event);
            game->screenFade.Start(0.25f, ape::xml::Color8{kOpaque[0], kOpaque[1], kOpaque[2], kOpaque[3]},
                                   ape::xml::Color8{kClear[0], kClear[1], kClear[2], kClear[3]}, true, false);
        }
        break;
    default:
        break;
    }

    // Every state: the HUD frame follows the debug switch, and once the
    // controllable's animation is over it returns to the level's idle.
    if (guiFrame)
        guiFrame->SetVisible(!g_mechanicQTEGameDebugHideUI);
    if (controllable && controllable->IsAnimDone(0, false)) {
        if (flags & kFlag_AnimsLocked)
            flags = (flags | kFlag_Running) & ~kFlag_AnimsLocked;
        if (promptLevel >= 0 && promptLevel < 3)
            PlayControllableClip(controllable, flags, config->prompts[promptLevel].idleAnim);
    }
    if (g_mechanicQTEGameDebugDraw && guiFrame) {
        constexpr int32_t kGuiType_Label = 3;
        ape::ApeGuiObject* label = ape::FindGuiObject("DEBUG_timer", guiFrame);
        if (label && label->GetType() == kGuiType_Label)
            label->SetText(ape::TempFormat("Timer: %.2f", double(field_1B4)), false);
    }
    return true;
}

void QteMinigame::DrawPlayingDebug() const
{
    auto line = [](float y, const char* text) {
        ape::ApeDebug::AddText3D(1.0f, ape::Vec3{100.0f, y, 0.0f, 0.0f}, text, agl::kColorWhite);
    };
    line(140.0f, ape::TempFormat("camera anim  %s", ape::TempHexString(game->camera ? game->camera->lastAnim : 0)));
    const auto* anim =
        controllable ? static_cast<components::AnimComponent*>(controllable->GetCharacterComponent()) : nullptr;
    if (const auto* slot = anim ? anim->FindSlot(0) : nullptr)
        line(160.0f, ape::TempFormat("player anim  %s          clip  %s", slot->playAnimName ? slot->playAnimName : "",
                                     slot->clip && slot->clip->name ? slot->clip->name : ""));
    line(180.0f, ape::TempFormat("timer %6.2f", double(field_1B4)));
}

void QteMinigame::UpdatePlaying(float dt)
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};

    // Start the music once its request has loaded.
    if (!(flags & kFlag_MusicStarted) && voice && audio::IsRequestReady(voice)) {
        const audio::VoiceId previous = audio::MusicVoice();
        if (audio::IsVoiceValid(previous))
            audio::StopVoice(previous, true);
        musicVoice = audio::ReleaseRequestVoice(voice, nullptr);
        flags |= kFlag_MusicStarted;
        if (script)
            script->SetStateAndUpdate(kState_MusicStarted);
        PlayPromptLevelState();
        // A start offset skips the events before it (they count as hit).
        if (config->field_10C > 0.0f) {
            field_1B4 = field_1B8 = config->field_10C;
            for (uint32_t i = 0; i < config->events.Count() && i < eventStates.size(); ++i)
                eventStates[i].status = field_1B4 >= config->events[i].startTime ? kStatus_Succeeded : kStatus_Pending;
        }
    }
    if (!audio::IsVoiceValid(musicVoice))
        musicVoice = 0;
    if (controllable && controllable->health <= 0.0f)
        return;   // lost (reported by the caller)

    if (flags & kFlag_Running)
        LatchButtons();
    // Camera clips started by a shake: the loop after the shake clip, the
    // sequence once the result clip is over.
    if (field_1DC) {
        entity::GameCamera* camera = game->camera;
        if (camera && camera->IsAnimDone(0, false)) {
            camera->PlayClipByHash(1.0f, 0.25f, 0.0f, field_1E0, 0, true);
            field_1DC = 0;
        }
    }
    if (field_1DD) {
        entity::GameCamera* camera = game->camera;
        if (camera && camera->IsAnimDone(0, false)) {
            SetSequenceEnabled(config->seqScript, true, true);
            field_1DD = 0;
        }
    }

    // The sequence clock follows the music's stream position (never going
    // back), or the frame time without music.
    field_1B8 = field_1B4;
    float now = field_1B4 + dt;
    if ((flags & kFlag_MusicStarted) && audio::IsVoiceValid(musicVoice)) {
        // NOTE: 0x00444108 (VoiceLevel here) is used as the length of one
        // pass of the stream.
        const float position = audio::VoiceStreamPosition(musicVoice) +
                               static_cast<float>(audio::VoiceStreamLoops(musicVoice)) * audio::VoiceLevel(musicVoice);
        now = std::max(field_1B8, position);
    }
    field_1B4 = now;

    const bool cutsceneQueued = game->cutsceneQueue.Count() != 0;
    // Bring the prompt back after a cutscene when a button is waiting.
    if (s_qtePromptInterrupted && !cutsceneQueued) {
        for (uint32_t i = 0; i < config->events.Count() && i < eventStates.size(); ++i) {
            if (eventStates[i].status < kStatus_Succeeded && config->events[i].type == goals::GoalQteGame::kEvent_Button) {
                hud::ShowTextByName(-1.0f, kHud_QtePrompt, nullptr, true, false, nullptr, kNoTint);
                break;
            }
        }
    }
    // Pulse the prompt on every beat.
    if (!cutsceneQueued) {
        const float beat = g_mechanicQTEGameBeatOffset;
        if (static_cast<int>(field_1B8 + beat) < static_cast<int>(now + beat)) {
            hud::HudObject* prompt = hud::Find(kHud_QtePrompt);
            if (prompt && !(flags & kFlag_02000000) && prompt->object && prompt->object->IsVisible()) {
                hud::ShowTextByName(-1.0f, kHud_QtePrompt, nullptr, true, false, nullptr, kNoTint);
                StartObjectScript(kScript_QteBeat, nullptr, 0, true);
            }
        }
    }
    s_qtePromptInterrupted = cutsceneQueued;

    PlaceButtonObjects();
    flags &= ~(kFlag_Hit | kFlag_Missed);
    field_1BC = -1;
    RunEvents(dt);

    // A press with nothing to hit is a miss.
    if ((flags & kFlag_Running) && !(flags & (kFlag_Hit | kFlag_Missed)) && buttonInput != 0 &&
        buttonInput < (1u << kHeldShift))
        OnEventFailed(-1);
}

void QteMinigame::PlaceButtonObjects()
{
    const float secondsPerMeasure = g_mechanicQTEGameSecondsPerMeasure;
    const float metersPerMeasure = g_mechanicQTEGameMetersPerMeasure;
    const float now = field_1B4;
    const float windowStart = now - static_cast<float>(static_cast<int32_t>(g_mechanicQTEGameNumPreMeasures)) * secondsPerMeasure;
    const float windowEnd = now + static_cast<float>(static_cast<int32_t>(g_mechanicQTEGameNumPostMeasures)) * secondsPerMeasure;
    // promptParts[0] is the hit marker; parts 1-4 give the height of the
    // triangle, square, circle and cross lanes.
    static constexpr int kLanePart[4] = {1, 4, 3, 2};   // by GoalQteGame::Button
    float laneZ = promptParts[0] ? promptParts[0]->GetWorld().translation.z : 0.0f;
    laneZ += g_mechanicQTEGameButtonUIZBuffer;
    const bool cutsceneQueued = game->cutsceneQueue.Count() != 0;

    for (uint32_t i = 0; i < config->events.Count() && i < eventStates.size(); ++i) {
        const Event& event = config->events[i];
        if (event.type != goals::GoalQteGame::kEvent_Button)
            continue;
        EventState& state = eventStates[i];
        const float pressTime = EventFloat(event, 4);
        bool show = pressTime >= windowStart && pressTime <= windowEnd && !cutsceneQueued;
        if (show && event.skippedBySet >= 0) {
            // Left out while the set has not been failed: hidden.
            auto it = setProgress.find(event.skippedBySet);
            show = it == setProgress.end() || it->second.status == kSet_Failed;
        }
        if (!state.buttonObject)
            continue;
        if (!show) {
            state.buttonObject->SetVisible(false, true);
            continue;
        }
        if (state.status != kStatus_Succeeded && state.status != kStatus_Failed)
            state.buttonObject->SetVisible(true, true);

        // Scrolls toward the hit marker: one measure per MetersPerMeasure.
        ape::Matrix34 local = ape::world::kWorldIdentity;
        local.translation.x = (promptParts[0] ? promptParts[0]->GetWorld().translation.x : 0.0f) -
                              g_mechanicQTEGameDetectionOffset -
                              (pressTime - now) / secondsPerMeasure * metersPerMeasure;
        local.translation.y = 0.0f;
        local.translation.z = 0.0f;
        const uint32_t button = event.data[0];
        if (button < 4 && promptParts[kLanePart[button]]) {
            local.translation.y = promptParts[kLanePart[button]]->GetWorld().translation.y;
            local.translation.z = laneZ;
        }
        state.buttonObject->SetLocalTransform(local);
    }
}

void QteMinigame::RunEvents(float dt)
{
    using goals::GoalQteGame;
    const float now = field_1B4;
    const uint32_t count = config->events.Count();
    // Mechanic.QTEGame.DebugDrawEvents: one line of text per event, from the
    // top left corner of the title safe area down.
    const agl::AglVideoOutput& output = agl::GetVideoOutput();
    float debugY = float(output.safeY) + 42.0f;
    auto label = [&](const char* kind, uint32_t index, const char* status) {
        if (!g_mechanicQTEGameDebugDrawEvents)
            return;
        ape::ApeDebug::AddText3D(1.0f, ape::Vec3{float(output.safeX), debugY, 0.0f, 0.0f},
                                 ape::TempFormat("ID (%s): %i %s", kind, index, status), agl::kColorWhite);
        debugY += 14.0f;
    };
    for (uint32_t i = 0; i < count && i < eventStates.size(); ++i) {
        const Event& event = config->events[i];
        const char* kind = event.type == GoalQteGame::kEvent_Sequence ? "SEQ" : "BTN";
        if (eventStates[i].status >= kStatus_Succeeded) {
            label(kind, i, "COMPLETE");
            // Once the last event is resolved the minigame ends.
            if (i == count - 1 && GetState(0) != 2)
                SetState(0, 2);
            continue;
        }
        // Events are ordered: stop at the first one not yet due.
        if ((event.type == GoalQteGame::kEvent_Sequence && now < event.startTime) ||
            (event.type == GoalQteGame::kEvent_Button && now < EventFloat(event, 3))) {
            label(kind, i, "INACTIVE");
            break;
        }

        if (eventStates[i].status == kStatus_Pending) {
            bool due;
            switch (event.type) {
            case GoalQteGame::kEvent_Button:
                due = now >= EventFloat(event, 3);   // the prompt appears
                break;
            case GoalQteGame::kEvent_Sequence:
                due = now >= event.startTime && (flags & kFlag_Running);
                break;
            default:
                due = now >= event.startTime;
                break;
            }
            if (due)
                StartEvent(i);
        }
        if (eventStates[i].status == kStatus_Active)
            UpdateEvent(i, dt);

        if (event.type != GoalQteGame::kEvent_Button && event.type != GoalQteGame::kEvent_Sequence)
            kind = "SHK";   // every other type
        const int32_t status = eventStates[i].status;
        label(kind, i,
              status == kStatus_Pending ? "INACTIVE" : (status == kStatus_Active ? "ACTIVE" : "COMPLETE"));
    }
}

// @func 0x003D4C70 QteMinigame::OnPromptLevelChanged
// NOTE: the low and medium levels test for "came from 2", the high level for
// "came from 1", as on the console.
void QteMinigame::OnPromptLevelChanged(int previousLevel)
{
    uint32_t state = 0;
    switch (promptLevel) {
    case 0: state = previousLevel == 2 ? ape::NameHash("FromHighToLowMood") : ape::NameHash("FromMedToLowMood"); break;
    case 1: state = previousLevel == 2 ? ape::NameHash("FromHighToMedMood") : ape::NameHash("FromLowToMedMood"); break;
    case 2: state = previousLevel == 1 ? 0x0A16FE56u : ape::NameHash("FromLowToHighMood"); break;
    default: break;
    }
    if (promptLevel >= 0 && promptLevel < 3)
        PlayControllableClip(controllable, flags, config->prompts[promptLevel].idleAnim);
    audio::StopCategory(static_cast<audio::SoundCategory>(kQteSoundCategory), true);
    if (script && state)
        script->SetStateAndUpdate(state);
}

// @func 0x003D7408 QteMinigame::PlayPromptLevelState
void QteMinigame::PlayPromptLevelState()
{
    const uint32_t state = promptLevel >= 0 && promptLevel < 3 ? kState_LevelEnter[promptLevel] : 0;
    if (promptLevel >= 0 && promptLevel < 3)
        PlayControllableClip(controllable, flags, config->prompts[promptLevel].idleAnim);
    audio::StopCategory(static_cast<audio::SoundCategory>(kQteSoundCategory), true);
    if (script && state)
        script->SetStateAndUpdate(state);
}

// @func 0x003D7310 QteMinigame::LatchButtons
void QteMinigame::LatchButtons()
{
    // Pad bits of the triangle, cross, circle and square buttons, in
    // GoalQteGame::Button order.
    static constexpr uint32_t kPadBits[4] = {0x10u, 0x80u, 0x40u, 0x20u};
    const AppPlayer& pad = GetAppRuntime().players[0];
    const uint32_t held = pad.inputFlags;
    const uint32_t pressed = held & pad.inputMask;
    buttonInput = 0;
    for (uint32_t button = 0; button < 4; ++button) {
        if (pressed & kPadBits[button])
            buttonInput |= 1u << button;
        else if (held & kPadBits[button])
            buttonInput |= 1u << (button + kHeldShift);
    }
}

// @func 0x003D4E34 QteMinigame::ReplaceSetPrompts
// Swaps the HUD prompt of every button event of animation set `setId` (and
// of every event still active) for a fresh "Scale<i>" copy of the prompt
// template, carrying over the old prompt's colour and scale.
// NOTE: on the console the template is a constant null object (the call
// would fault); `promptTemplate` stays null here, which makes this a no-op.
void QteMinigame::ReplaceSetPrompts(int setId)
{
    if (setId < 0)
        return;
    for (uint32_t i = 0; i < config->events.Count() && i < eventStates.size(); ++i) {
        const Event& event = config->events[i];
        EventState& state = eventStates[i];
        if (event.animSet != setId && state.status != kStatus_Active)
            continue;
        if (event.type != goals::GoalQteGame::kEvent_Button || !state.prompt || !promptTemplate)
            continue;
        ape::ApeGuiObject* old = state.prompt;
        ape::ApeGuiObject* copy = promptTemplate->Clone(ape::TempFormat("Scale%d", i),
                                                        promptTemplateParent, promptTemplateOwner, true);
        if (!copy)
            continue;
        copy->SetColor(old->GetColor());
        copy->SetScale(old->GetScale());
        copy->SetVisible(true);
        copy->Invalidate();
        state.prompt = copy;
        delete old;
    }
}

// @func 0x003D5100 QteMinigame::BookEventResult
bool QteMinigame::BookEventResult(uint32_t index)
{
    if (index >= config->events.Count() || index >= eventStates.size())
        return false;
    const Event& event = config->events[index];
    if (event.animSet < 0)
        return false;
    auto progressIt = setProgress.find(event.animSet);
    if (progressIt == setProgress.end() || progressIt->second.status == kSet_Failed)
        return false;
    const goals::GoalQteGame::AnimSet* set = nullptr;
    for (const auto& entry : config->animSets) {
        if (entry.first == event.animSet) {
            set = entry.second.get();
            break;
        }
    }
    if (!set)
        return false;

    AnimSetProgress& progress = progressIt->second;
    if (progress.status == kSet_Idle)
        progress.status = kSet_Running;

    switch (eventStates[index].status) {
    case kStatus_Succeeded:
        if (++progress.successes < static_cast<uint32_t>(set->useCount)) {
            PlayControllableClip(controllable, flags, event.data[1]);   // the event's SuccessAnim
            return true;
        }
        PlayControllableClip(controllable, flags, set->successAnim);
        progress.status = kSet_Completed;
        if (script)
            script->SetStateAndUpdate(kState_SetCompleted);
        flags = (flags & ~kFlag_Running) | kFlag_AnimsLocked;
        return true;
    case kStatus_Failed:
        PlayControllableClip(controllable, flags, set->failAnim);
        progress.status = kSet_Failed;
        ReplaceSetPrompts(event.animSet);
        return true;
    default:
        return false;
    }
}

// @func 0x003D5CC8 QteMinigame::OnEventSucceeded
void QteMinigame::OnEventSucceeded(int index)
{
    if (index >= 0 && static_cast<size_t>(index) < eventStates.size())
        eventStates[index].status = kStatus_Succeeded;
    BookEventResult(static_cast<uint32_t>(index));

    if (controllable) {
        // Event word 3 is the health reward of the event.
        float reward = 0.0f;
        if (index >= 0 && static_cast<size_t>(index) < config->events.Count())
            std::memcpy(&reward, &config->events[index].data[3], sizeof reward);
        controllable->AddHealth(reward);
        g_game->SnapPlayerMeter(controllable->PlayerSlot());
        UpdatePromptLevel();
    }

    flags |= kFlag_Running;
    SetSequenceEnabled(config->seqScript, true, true);
    FinishAfterEvent(index);
}

// Picks the prompt level from the controllable's health (the first level
// whose threshold the health ratio does not exceed).
void QteMinigame::UpdatePromptLevel()
{
    if (!controllable)
        return;
    const float ratio = controllable->maxHealth > 0.0f ? controllable->health / controllable->maxHealth : 0.0f;
    for (int level = 0; level < 3; ++level) {
        if (ratio <= config->prompts[level].threshold) {
            const int previous = promptLevel;
            promptLevel = level;
            if (previous != level)
                OnPromptLevelChanged(previous);
            return;
        }
    }
}

// Moves the minigame to its end state once the last event is resolved.
void QteMinigame::FinishAfterEvent(int index)
{
    if (index != -1 && static_cast<uint32_t>(index) >= config->events.Count() - 1u && GetState(0) != 2)
        SetState(0, 2);
}

// Deletes the HUD prompt of event `index`.
void QteMinigame::DropPrompt(uint32_t index)
{
    delete eventStates[index].prompt;
    eventStates[index].prompt = nullptr;
}

// @func 0x003D54D8 QteMinigame::OnEventFailed
void QteMinigame::OnEventFailed(int index)
{
    uint32_t clip = 0;
    uint32_t layer = 0;
    if (index == -1) {
        clip = config->field_F0;   // NOTE: the miss animation outside any event
    } else if (config->events[index].type == goals::GoalQteGame::kEvent_Button) {
        const Event& event = config->events[index];
        EventState& state = eventStates[index];
        if (state.buttonScript)
            state.buttonScript->SetState(kState_ButtonFailed);
        state.status = kStatus_Failed;
        DropPrompt(index);
        if (!BookEventResult(index)) {
            clip = event.data[2];   // FailAnim
            layer = config->buttons[event.data[0] & 3].animLayer;
        }
    }

    comboCount = 0;
    if (script) {
        if (eventVar)
            eventVar->SetInt(index);
        script->SetStateAndUpdate(kState_EventFailed);
    }
    if (controllable) {
        controllable->Damage(config->field_100, nullptr, 0);
        if (!(flags & kFlag_AnimsLocked) && clip) {
            if (auto* anim = static_cast<components::AnimComponent*>(controllable->GetCharacterComponent()))
                anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, layer, false, -1);
        }
        UpdatePromptLevel();
        const GamePlayer& player = g_game->Player(controllable->PlayerSlot());
        GetAppRuntime().players[player.padIndex].Rumble(1.0f, 1.0f);
    }

    flags |= kFlag_Missed;
    if (index != -1)
        flags |= kFlag_Running;
    flags &= ~kFlag_AnimsLocked;
    FinishAfterEvent(index);
}

// @func 0x003D58E8 QteMinigame::OnButtonSucceeded
void QteMinigame::OnButtonSucceeded(int index)
{
    const Event& event = config->events[index];
    if (event.type == goals::GoalQteGame::kEvent_Button) {
        EventState& state = eventStates[index];
        if (state.buttonScript)
            state.buttonScript->SetState(kState_ButtonHit);
        state.status = kStatus_Succeeded;
        DropPrompt(index);

        uint32_t directorState = kState_SetHit;
        if (!BookEventResult(index)) {
            directorState = kState_ButtonHitAlone;
            const uint32_t clip = event.data[1];   // SuccessAnim
            if (!(flags & kFlag_AnimsLocked) && clip && controllable) {
                if (auto* anim = static_cast<components::AnimComponent*>(controllable->GetCharacterComponent()))
                    anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, config->buttons[event.data[0] & 3].animLayer, false, -1);
            }
        }
        if (script) {
            if (eventVar)
                eventVar->SetInt(index);
            script->SetStateAndUpdate(directorState);
        }

        // A run of hits may have its own director state ("COMBO").
        ++comboCount;
        for (const auto& combo : config->comboStates) {
            if (combo.first == comboCount) {
                if (combo.second && *combo.second && script)
                    script->SetStateAndUpdate(*combo.second);
                break;
            }
        }

        if (controllable) {
            controllable->AddHealth(config->field_FC);
            g_game->SnapPlayerMeter(controllable->PlayerSlot());
            UpdatePromptLevel();
        }
    }
    FinishAfterEvent(index);
    flags |= kFlag_Hit;
}

namespace {
constexpr uint32_t kState_FencerDone = ape::NameHash("ReturnCaneToNormal");  // NOTE: name not recovered
} // namespace

// @func 0x003DB698 FencingMinigame::UpdateButtonPrompt
void FencingMinigame::UpdateButtonPrompt()
{
    const AppPlayer& pad = GetAppRuntime().players[0];
    const uint32_t pressed = pad.inputFlags & pad.inputMask;
    if (promptTime <= 0.0f) {
        if (pressed & 0xF0u)
            phase = 1;
        return;
    }
    // The face buttons, later ones in this order taking precedence.
    int button = 0;
    if (pressed & 0x20u) button = 2;
    if (pressed & 0x80u) button = 1;
    if (pressed & 0x10u) button = 4;
    if (pressed & 0x40u) button = 3;
    if (pressed & 0x08u) {
        GameEvent event{};
        InitEvent0D(event, reinterpret_cast<uintptr_t>(this));
        GetGame()->RecordEvent(0, event);
    }
    if (button == 0)
        return;
    promptTime = 0.0f;
    if (button == promptButton) {
        phase = 2;
        promptHit = true;
    }
}

// Animation events the fencers send (hashes; names not recovered).
constexpr uint32_t kFenceEvent_OpponentAttackEnd = 0xD87EF1D1u;
constexpr uint32_t kFenceEvent_OpponentHit = ape::NameHash("PlayerDealsDamage");
constexpr uint32_t kFenceEvent_D6F80AE3 = ape::NameHash("AllowCancel");
constexpr uint32_t kFenceEvent_BAC4B348 = ape::NameHash("vulnerable");
constexpr uint32_t kFenceEvent_AttackTell = ape::NameHash("SlowTell");
constexpr uint32_t kFenceEvent_FencerHit = ape::NameHash("DealDamage");
constexpr uint32_t kFenceEvent_ParryWindowEnd = ape::NameHash("HitIfNoParry");
constexpr uint32_t kFenceEvent_FencerKilled = ape::NameHash("Fail");

// Clips of the duel (hashes; names not recovered). The attack, parry and
// parried clips come in four variants picked by attackVariant.
namespace {
constexpr uint32_t kClip_Idle = ape::NameHash("Fencing_Idle");
constexpr uint32_t kClip_Staggered = 0xA1A31C84u;
constexpr uint32_t kClip_FencingDodge = ape::NameHash("Fencing_Dodge");
constexpr uint32_t kClip_HitA = 0xA6C90455u;
constexpr uint32_t kClip_HitB = 0x32ADE76Eu;     // after an odd number of fencer attacks
constexpr uint32_t kClip_FencingKick = ape::NameHash("Fencing_Kick");
constexpr uint32_t kClip_FencerKnockedOff = 0x872BE0D3u;
constexpr uint32_t kClip_Clash = ape::NameHash("Fencing_Clash_Start");
constexpr uint32_t kClip_CameraClash = ape::NameHash("Camera_Fencing_Clash_Start");
constexpr uint32_t kClip_ClashLost = 0xFDC6C157u;   // the clash timed out
constexpr uint32_t kClip_ClashWon = ape::NameHash("Fencing_Clash_Sly_Hit");
constexpr uint32_t kClip_ClashFinish = 0xB1FB9932u; // the clash won with the last hit
constexpr uint32_t kClip_OpponentRiposte = 0x188E2F80u;
constexpr uint32_t kClip_FencerRiposte = 0xB7372F0Du;
constexpr uint32_t kClip_Recover = 0x0E981161u;
constexpr uint32_t kClips_Attack[4] = {ape::NameHash("Fencing_Attack01"), ape::NameHash("Fencing_Attack02"), ape::NameHash("Fencing_Attack03"), ape::NameHash("Fencing_Attack04")};
constexpr uint32_t kClips_Parry[4] = {ape::NameHash("Fencing_Parry01"), ape::NameHash("Fencing_Parry02"), ape::NameHash("Fencing_Parry03"), ape::NameHash("Fencing_Parry04")};
constexpr uint32_t kClips_OpponentParried[4] = {ape::NameHash("Fencing_Attack_Hit01"), ape::NameHash("Fencing_Attack_Hit02"), ape::NameHash("Fencing_Attack_Hit03"), ape::NameHash("Fencing_Attack_Hit04")};
constexpr uint32_t kClips_FencerParried[4] = {ape::NameHash("Fencing_Hit_React01"), 0x6EB7F0A4u, 0x6EB7F0A5u, ape::NameHash("Fencing_Hit_React04")};
} // namespace

void FencingMinigame::PlayDuelClip(entity::Entity* who, uint32_t clip)
{
    auto* anim = static_cast<components::AnimComponent*>(who->GetCharacterComponent());
    anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, clip, 0, false, 0);
    const float speed = g_mechanicFencingSpeed;
    if (speed != 1.0f)
        anim->SetLayerSpeed(std::max(speed, 0.1f), 0);
}

void FencingMinigame::PushTargets(float delta, bool fencerSide)
{
    float& moved = fencerSide ? fencerTarget : opponentTarget;
    const float clamped = std::clamp(moved + delta, 0.0f, 1.0f);
    const float applied = clamped - moved;
    fencerTarget += applied;
    opponentTarget += applied;
}

// @func 0x003D8C10 FencingMinigame::SetOpponentState
void FencingMinigame::SetOpponentState(int state)
{
    switch (state) {
    case kDuel_Idle:
        PlayDuelClip(opponent, kClip_Idle);
        break;
    case kDuel_Attack:
        ++opponentCombo;
        opponentAttackDelay = ape::RandomRange(g_mechanicFencingAttackMinTime, g_mechanicFencingAttackMaxTime,
                                               ape::g_gameRandom);
        attackVariant = (attackVariant + ape::RandomInt(ape::g_gameRandom, 1, 3)) % 4;
        if (track)   // the attack drives the pair up the track
            PushTargets(g_mechanicFencingAttackPushDistParadox / track->GetSplineDef()->m_spline.GetLength(), true);
        PlayDuelClip(opponent, kClips_Attack[attackVariant]);
        break;
    case kDuel_Parried:
        PlayDuelClip(opponent, kClips_OpponentParried[attackVariant]);
        opponentCombo = 0;
        break;
    case kDuel_Staggered:
        PlayDuelClip(opponent, kClip_Staggered);
        opponentCombo /= 2;
        break;
    case kDuel_Parry:
        ++opponentCombo;
        PlayDuelClip(opponent, kClips_Parry[attackVariant]);
        break;
    case kDuel_Counter:
        ++opponentCombo;
        PlayDuelClip(opponent, kClip_FencingDodge);
        break;
    case kDuel_Hit:
        opponentCombo = 0;
        PlayDuelClip(opponent, (fencerAttacks & 1) ? kClip_HitB : kClip_HitA);
        break;
    case kDuel_KnockedOff:
        PlayDuelClip(opponent, kClip_FencingKick);
        break;
    case kDuel_Clash:
        PlayDuelClip(opponent, kClip_Clash);
        break;
    default:
        break;
    }
    opponentState = state;
    flagAF = false;
}

// @func 0x003D95E0 FencingMinigame::SetFencerState
void FencingMinigame::SetFencerState(int state)
{
    auto pushBack = [this] {
        if (track)
            PushTargets(-g_mechanicFencingAttackPushDistSly / track->GetSplineDef()->m_spline.GetLength(), false);
    };
    switch (state) {
    case kDuel_Idle:
        PlayDuelClip(fencer, kClip_Idle);
        break;
    case kDuel_Attack:
        if (++fencerAttacks >= static_cast<int32_t>(g_mechanicFencingAttacksUntilCounter) &&
            g_mechanicFencingCounterAttack) {
            fencerAttacks = 0;
            if (fencerTarget < 0.75f)
                counterHits = ape::RandomInt(ape::g_gameRandom, g_mechanicFencingAttackSmallComboMinHits,
                                             g_mechanicFencingAttackSmallComboMaxHits);
        }
        attackVariant = (attackVariant + ape::RandomInt(ape::g_gameRandom, 1, 3)) % 4;
        pushBack();
        PlayDuelClip(fencer, kClips_Attack[attackVariant]);
        break;
    case kDuel_Parried:
        PlayDuelClip(fencer, (fencerAttacks & 1) ? kClip_HitB : kClip_HitA);
        break;
    case kDuel_Staggered:
        pushBack();
        PlayDuelClip(fencer, kClip_Staggered);
        break;
    case kDuel_Parry: {
        ++fencerParries;
        promptTime = 0.0f;
        PlayDuelClip(fencer, kClips_Parry[attackVariant]);
        // The parry picks up where the opponent's attack was.
        auto* anim = static_cast<components::AnimComponent*>(fencer->GetCharacterComponent());
        anim->SetLayerTime(opponentAttackTime, false, 0);
        break;
    }
    case kDuel_Counter:
        PlayDuelClip(fencer, kClip_FencingDodge);
        break;
    case kDuel_Hit:
        promptTime = 0.0f;
        PlayDuelClip(fencer, kClips_FencerParried[attackVariant]);
        break;
    case kDuel_KnockedOff:
        PlayDuelClip(fencer, kClip_FencerKnockedOff);
        break;
    case kDuel_Clash:
        PlayDuelClip(fencer, kClip_Clash);
        camera->PlayClipByHash(1.0f, 0.25f, 0.0f, kClip_CameraClash, 0, false, 0);
        clashTime = 0.0f;
        clashInputs = 0;
        break;
    default:
        break;
    }
    fencerState = state;
    flagAC = false;
    flagAD = false;
}

// @func 0x003DA128 FencingMinigame::OnListenerMessage
// @func 0x003DA528 FencingMinigame::OnListenerMessage (thunk, +0x38)
void FencingMinigame::OnListenerMessage(const void* message)
{
    const auto& msg = *static_cast<const components::ListenerMessage*>(message);
    auto opponentLayerTime = [this] {
        auto* anim = static_cast<components::AnimComponent*>(opponent->GetCharacterComponent());
        return anim->LayerTime(false, 0);
    };
    switch (msg.message) {
    case kFenceEvent_OpponentAttackEnd:
        attackVariant = 1;   // the parry/hit clips below use the second variant
        promptTime = 0.0f;
        if (phase == 2) {
            // The prompt was answered: the fencer parries.
            opponentAttackTime = 0.0f;
            SetOpponentState(1);
            SetFencerState(4);
        } else {
            opponentAttackTime = opponentLayerTime();
            SetOpponentState(2);
            SetFencerState(6);
        }
        break;
    case kFenceEvent_OpponentHit:
        if (!g_mechanicFencingDebugEnabled) {
            static_cast<entity::ScriptedEntity*>(opponent)->Damage(g_mechanicFencingDamageToParadox, nullptr, 0);
            hud::SnapMeterA();
            ++opponentHits;
        }
        break;
    case kFenceEvent_D6F80AE3:
        flagAC = true;
        flagAD = true;
        break;
    case kFenceEvent_BAC4B348:
        flagAF = true;
        break;
    case kFenceEvent_AttackTell: {
        // Both fencers slow down for the tell while the prompt asks for a
        // random face button.
        const float scale = std::max(static_cast<float>(g_mechanicFencingAttackTellTimeScale), 0.05f);
        static_cast<components::AnimComponent*>(opponent->GetCharacterComponent())->SetLayerSpeed(scale, 0);
        static_cast<components::AnimComponent*>(fencer->GetCharacterComponent())->SetLayerSpeed(scale, 0);
        promptTime = g_mechanicFencingAttackTellTimeScaleDuration;
        promptHit = false;
        promptButton = ape::RandomInt(ape::g_gameRandom, 0, 3) + 1;
        break;
    }
    case kFenceEvent_FencerHit:
        if (!g_mechanicFencingDebugEnabled)
            static_cast<entity::ScriptedEntity*>(fencer)->Damage(g_mechanicFencingDamageToSly, nullptr, 0);
        break;
    case kFenceEvent_ParryWindowEnd:
        if (promptHit)
            break;
        promptTime = 0.0f;
        opponentAttackTime = opponentLayerTime();
        if (static_cast<int32_t>(g_mechanicFencingDebugParadoxAttack) != 0 && g_mechanicFencingDebugAlwaysCancel) {
            SetFencerState(4);
        } else {
            SetFencerState(6);
            SetOpponentState(2);
        }
        break;
    case kFenceEvent_FencerKilled:
        static_cast<entity::ScriptedEntity*>(fencer)->Damage(10000.0f, nullptr, 0);
        break;
    default:
        break;
    }
}

// Frame at `position` looking along `forward`: the side axis is the
// horizontal part of up x forward, the up axis completes the basis.
// NOTE: "up" is the console's spline default-tangent global (0x01164B60).
static ape::Matrix34 FencerFrame(const ape::Vec3& position, const ape::Vec3& forward)
{
    const ape::Vec3& up = ape::kSplineDefaultTangent;
    float sx = up.y * forward.z - up.z * forward.y;
    float sz = up.x * forward.y - up.y * forward.x;
    const float inv = 1.0f / std::sqrt(sx * sx + sz * sz);
    sx *= inv;
    sz *= inv;
    ape::Matrix34 frame{};
    frame.xAxis = {sx, 0.0f, sz, 0.0f};
    frame.yAxis = {forward.y * sz, forward.z * sx - forward.x * sz, -forward.y * sx, 0.0f};
    frame.zAxis = {forward.x, forward.y, forward.z, 0.0f};
    frame.translation = {position.x, position.y, position.z, 0.0f};
    return frame;
}

// @func 0x003DAED0 FencingMinigame::PlaceFencersOnTrack
void FencingMinigame::PlaceFencersOnTrack()
{
    if (!track)
        return;
    ape::Vec3 position{}, tangent{};
    track->Evaluate(fencerParam, position, tangent, false);
    // The fencer faces back down the spline, towards the opponent.
    const ape::Vec3 back = {-tangent.x, -tangent.y, -tangent.z, 0.0f};
    fencer->SetTransform(FencerFrame(position, back));
    track->Evaluate(opponentParam, position, tangent, false);
    opponent->SetTransform(FencerFrame(position, tangent));
}

// @func 0x003DB840 FencingMinigame::UpdateDuel
void FencingMinigame::UpdateDuel(float dt)
{
    auto animOf = [](entity::Entity* e) { return static_cast<components::AnimComponent*>(e->GetCharacterComponent()); };
    const bool fencerDone = animOf(fencer)->IsDone(0, true);
    const bool opponentDone = animOf(opponent)->IsDone(0, true);
    auto setBoth = [this](int fencerNext, int opponentNext, uint32_t clip) {
        SetFencerState(fencerNext);
        PlayDuelClip(fencer, clip);
        SetOpponentState(opponentNext);
        PlayDuelClip(opponent, clip);
    };
    auto drawCounter = [this](int minHits, int maxHits) {
        if (fencerTarget < 0.75f)
            counterHits = ape::RandomInt(ape::g_gameRandom, minHits, maxHits);
    };

    if (fencerState == kDuel_Finish) {
        if (fencerDone) {
            GameEvent event{};
            InitEvent0D(event, reinterpret_cast<uintptr_t>(this));
            GetGame()->RecordEvent(0, event);
        }
        return;
    }

    if (fencerState == kDuel_Clash) {
        if (phase == 1) {
            phase = 0;
            ++clashInputs;
        }
        clashTime += dt;
        if (clashTime >= g_mechanicFencingClashDuration) {
            // Too slow: the opponent wins the clash and attacks.
            opponentCombo = 0;
            drawCounter(g_mechanicFencingAttackSmallComboMinHits, g_mechanicFencingAttackSmallComboMaxHits);
            SetOpponentState(kDuel_Attack);
            PlayDuelClip(opponent, kClip_ClashLost);
            SetFencerState(kDuel_Parry);
            PlayDuelClip(fencer, kClip_ClashLost);
        } else if (clashInputs >= static_cast<int32_t>(g_mechanicFencingClashInputsToWin)) {
            opponentCombo = 0;
            if (opponentHits >= static_cast<int32_t>(g_mechanicFencingHitsToWin)) {
                setBoth(kDuel_Finish, kDuel_Finish, kClip_ClashFinish);
            } else {
                drawCounter(g_mechanicFencingAttackLargeComboMinHits, g_mechanicFencingAttackLargeComboMaxHits);
                setBoth(kDuel_Parried, kDuel_Hit, kClip_ClashWon);
            }
        }
        return;
    }

    if (opponentState == kDuel_Counter && opponentDone) {
        if (phase == 2) {
            // The counter was parried: riposte.
            opponentAttackTime = 0.0f;
            attackVariant = 1;
            SetOpponentState(kDuel_Attack);
            PlayDuelClip(opponent, kClip_OpponentRiposte);
            SetFencerState(kDuel_Parry);
            PlayDuelClip(fencer, kClip_FencerRiposte);
        } else {
            attackVariant = 0;
            opponentAttackTime = animOf(opponent)->LayerTime(false, 0);
            SetOpponentState(kDuel_Parried);
            SetFencerState(kDuel_Hit);
        }
        return;
    }

    if (opponentState == kDuel_Hit) {
        if (!opponentDone)
            return;
        if (phase == 1 && fencerAttacks < static_cast<int32_t>(g_mechanicFencingHitsPerStumble)) {
            // Another hit on the stunned opponent.
            phase = 0;
            ++fencerAttacks;
            SetFencerState(kDuel_Parried);
            SetOpponentState(kDuel_Hit);
        } else {
            SetOpponentState(kDuel_Idle);
            SetFencerState(kDuel_Idle);
            PlayDuelClip(opponent, kClip_Recover);
            PlayDuelClip(fencer, kClip_Recover);
        }
        return;
    }

    // The opponent's next attack: the rest of a counter combo, or when its
    // idle delay ran out.
    if (counterHits > 0 && (flagAD || opponentDone || opponentState == kDuel_Idle)) {
        --counterHits;
        flagAD = false;
        SetOpponentState(kDuel_Attack);
        if (fencerState != kDuel_Idle)
            SetFencerState(kDuel_Idle);
        return;
    }
    if (opponentState == kDuel_Idle) {
        opponentAttackDelay -= dt;
        if (opponentAttackDelay <= 0.0f) {
            SetOpponentState(kDuel_Attack);
            if (fencerState != kDuel_Idle)
                SetFencerState(kDuel_Idle);
            return;
        }
    }
    if (opponentDone)
        SetOpponentState(kDuel_Idle);

    int input = phase;
    if (flagAF && input == 1) {
        fencerAttacks = 0;
        SetOpponentState(kDuel_Hit);
        SetFencerState(kDuel_Parried);
        phase = input = 0;
    }

    // The player acts once the fencer's clip is over (or cancellable).
    if (fencerState == kDuel_Staggered)
        return;
    if (!fencerDone && fencerState != kDuel_Idle && !flagAC)
        return;
    if (std::fabs(fencerTarget - 1.0f) < 1e-5f && g_mechanicFencingAttackPushKnockOff) {
        SetFencerState(kDuel_KnockedOff);
        SetOpponentState(kDuel_KnockedOff);
        return;
    }

    switch (input) {
    case 0:
        if (fencerDone && fencerState != kDuel_Idle)
            SetFencerState(kDuel_Idle);
        return;
    case 1:   // attack
        if (opponentState == kDuel_Attack && !flagAC) {
            if (g_mechanicFencingPunishBadAttackWithDamage)
                SetFencerState(kDuel_Attack);
            return;
        }
        if (opponentCombo > static_cast<int32_t>(g_mechanicFencingComboUntilVulnerable)) {
            SetOpponentState(kDuel_Clash);
            SetFencerState(kDuel_Clash);
        } else if (opponentState == kDuel_Hit) {
            opponentAttackTime = animOf(opponent)->LayerTime(false, 0);
            SetFencerState(kDuel_Hit);
            SetOpponentState(kDuel_Parried);
        } else if (g_mechanicFencingCounterAttack &&
                   ape::RandomUnit(ape::g_gameRandom) < g_mechanicFencingFailAttackRate) {
            SetFencerState(kDuel_Staggered);
            SetOpponentState(kDuel_Counter);
        } else {
            SetFencerState(kDuel_Attack);
            SetOpponentState(kDuel_Parry);
        }
        phase = 0;
        return;
    case 2:   // parry
        if (opponentState == kDuel_Attack && fencerState != kDuel_Parry) {
            const bool pushedOff = track &&
                fencerTarget + g_mechanicFencingAttackPushDistParadox / track->GetSplineDef()->m_spline.GetLength() >= 1.0f;
            if (pushedOff && g_mechanicFencingAttackPushKnockOff) {
                SetFencerState(kDuel_KnockedOff);
                SetOpponentState(kDuel_KnockedOff);
            } else if (fencerParries >= static_cast<int32_t>(g_mechanicFencingParriesUntilVulnerable)) {
                promptTime = 0.0f;
                fencerParries = 0;
                SetOpponentState(kDuel_Staggered);
                SetFencerState(kDuel_Counter);
            } else {
                opponentAttackTime = animOf(opponent)->LayerTime(false, 0);
                SetFencerState(kDuel_Parry);
            }
        } else if (g_mechanicFencingPunishBadParryWithPushBack) {
            opponentAttackTime = 0.0f;
            SetOpponentState(kDuel_Attack);
            SetFencerState(kDuel_Parry);
        } else if (g_mechanicFencingPunishBadParryWithDamage) {
            SetOpponentState(kDuel_Parried);
            SetFencerState(kDuel_Hit);
        }
        phase = 0;
        return;
    default:
        return;
    }
}

// @func 0x003DABB8 FencingMinigame::UpdateCamera
void FencingMinigame::UpdateCamera()
{
    const ape::Matrix34& frame = fencer->transform;
    const ape::Vec3& a = fencer->Position();
    const ape::Vec3& b = opponent->Position();
    const ape::Vec3 mid = {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f, 0.0f};
    const float dist = g_mechanicFencingCameraDist +
                       (g_mechanicFencingCameraZoomDist - g_mechanicFencingCameraDist) * zoom;
    const float offset = g_mechanicFencingCameraXOffset * (1.0f - zoom);
    const ape::Vec3 eye = {
        mid.x - frame.xAxis.x * dist + frame.zAxis.x * offset,
        mid.y - frame.xAxis.y * dist + frame.zAxis.y * offset + g_mechanicFencingCameraHeight,
        mid.z - frame.xAxis.z * dist + frame.zAxis.z * offset,
        0.0f};
    const ape::Vec3 target = {mid.x, mid.y + g_mechanicFencingCameraTargetHeight, mid.z, 0.0f};

    auto normalized = [](float x, float y, float z) {
        const float inv = 1.0f / std::sqrt(x * x + y * y + z * z);
        return ape::Vec3{x * inv, y * inv, z * inv, 0.0f};
    };
    const ape::Vec3 fwd = normalized(target.x - eye.x, target.y - eye.y, target.z - eye.z);
    const ape::Vec3& up = ape::kSplineDefaultTangent;
    const ape::Vec3 side = normalized(up.y * fwd.z - up.z * fwd.y, up.z * fwd.x - up.x * fwd.z,
                                      up.x * fwd.y - up.y * fwd.x);
    ape::Matrix34 view{};
    view.xAxis = {side.x, side.y, side.z, 0.0f};
    view.yAxis = {fwd.y * side.z - fwd.z * side.y, fwd.z * side.x - fwd.x * side.z,
                  fwd.x * side.y - fwd.y * side.x, 0.0f};
    view.zAxis = {fwd.x, fwd.y, fwd.z, 0.0f};
    view.translation = eye;

    if (cameraMode) {
        static_cast<camera::FixedCameraMode*>(cameraMode)->transform = view;
        return;
    }
    cameraMode = new camera::FixedCameraMode(camera, view, g_mechanicFencingCameraFOV, nullptr);
    camera->PushMode(g_mechanicFencingCameraInterp, cameraMode, false);
}

// @func 0x003DB140 FencingMinigame::UpdateAfterPrompt
void FencingMinigame::UpdateAfterPrompt(float dt)
{
    if (opponentHits >= static_cast<int32_t>(g_mechanicFencingHitsToWin)) {
        GameEvent event{};
        InitEvent0D(event, reinterpret_cast<uintptr_t>(this));
        GetGame()->RecordEvent(0, event);
    }
    field_B1 = true;

    if (fencer && opponent) {
        // The fencer stands 4 units in front of the opponent, turned to face it.
        const ape::Matrix34& o = opponent->transform;
        ape::Matrix34 placed = o;
        placed.xAxis = {-o.xAxis.x, -o.xAxis.y, -o.xAxis.z, 0.0f};
        placed.zAxis = {-o.zAxis.x, -o.zAxis.y, -o.zAxis.z, 0.0f};
        placed.translation = {o.translation.x + o.zAxis.x * 4.0f, o.translation.y + o.zAxis.y * 4.0f,
                              o.translation.z + o.zAxis.z * 4.0f, 0.0f};
        fencer->SetTransform(placed);
    }

    if (++framesBeforeTrack >= 5) {
        if (!track) {
            float distance = 0.0f;
            track = ape::world::FindClosestSpline(opponent->Position(), nullptr, &distance, nullptr, nullptr);
            if (distance > 5.0f)
                track = nullptr;
            if (track) {
                if (opponent->attachParent)
                    opponent->attachParent->DetachChild(opponent);
                const float span = 4.0f / track->GetSplineDef()->m_spline.GetLength();
                const float start = 0.5f - span * 0.5f;
                opponentParam = opponentTarget = start;
                fencerParam = fencerTarget = std::clamp(start + span, 0.0f, 1.0f);
            }
        }
        if (track) {
            const float k = g_mechanicFencingAttackPushInterp;
            fencerParam += (fencerTarget - fencerParam) * k;
            opponentParam += (opponentTarget - opponentParam) * k;
            PlaceFencersOnTrack();
        }
    }

    auto setSpeeds = [this](float speed) {
        static_cast<components::AnimComponent*>(opponent->GetCharacterComponent())->SetLayerSpeed(speed, 0);
        static_cast<components::AnimComponent*>(fencer->GetCharacterComponent())->SetLayerSpeed(speed, 0);
    };
    if (promptTime > 0.0f) {
        promptTime -= dt;
        if (g_mechanicFencingCameraZoomDuringParryWindow)
            zoom = std::min(zoom + dt / g_mechanicFencingCameraZoomInterpTime, 1.0f);
        setSpeeds(std::max(static_cast<float>(g_mechanicFencingAttackTellTimeScale), 0.01f));
    } else {
        setSpeeds(1.0f);
        if (zoom > 0.0f && fencerState != kDuel_Hit)
            zoom = std::max(zoom - dt / g_mechanicFencingCameraZoomInterpTime, 0.0f);
    }

    UpdateCamera();
    if (static_cast<entity::ScriptedEntity*>(fencer)->health <= 0.0f) {
        GameEvent event{};
        InitEvent0E(event, reinterpret_cast<uintptr_t>(this));
        g_game->RecordEvent(0, event);
        duelOver = true;
    }
}

// @func 0x003DC860 FencingMinigame::OnMessage
bool FencingMinigame::OnMessage(const Message& message)
{
    if (message.type != kMsg_Update)
        return true;
    auto ready = [](const entity::Entity* e) { return e && (e->flags & entity::kEnt_Alive) != 0; };
    if (!ready(fencer) || !ready(opponent) || duelOver)
        return true;
    UpdateDuel(message.dt);
    UpdateButtonPrompt();
    UpdateAfterPrompt(message.dt);
    return true;
}

// The fencing goal's configuration (GoalFencing +0xA14).
struct FencingConfig {
    int32_t field_00;      // XML 0x04B8CADE
    uint32_t cameraVariant;   // XML 0x922D3BD1 picks the camera's opening clip
};

// @func 0x003DA570 FencingMinigame::Reset
void FencingMinigame::Reset()
{
    constexpr uint32_t kEntity_Opponent = ape::NameHash("Paradox");  // NOTE: name not recovered
    constexpr uint32_t kState_FencerStart = ape::NameHash("SwapCaneToLeftHand");
    constexpr uint32_t kMsg_DuelStart = ape::NameHash("DisableAI");
    constexpr uint32_t kListenGroup = ape::NameHash("Fencing");
    constexpr uint32_t kVariant_B = ape::NameHash("Spline_RailRound3");
    constexpr uint32_t kCameraClipB = ape::NameHash("Camera_Fencing_End"), kCameraClipA = ape::NameHash("Camera_Fencing");
    constexpr float kFencerBounds = 20.0f;

    if (opponent)
        return;
    entity::Entity* found = entity::FindEntity(kEntity_Opponent);
    opponent = found && found->HasTypeBit(1) ? found : nullptr;
    if (!opponent)
        return;
    track = nullptr;
    entity::Entity* player = g_game->PlayerCharacter(0);
    fencer = player && player->HasTypeBit(3) ? player : nullptr;
    if (fencer) {
        fencer->AddRef();
        fencer->SetActive(true);
        fencer->SetScriptState(kState_FencerStart);
    }

    if (fencer && opponent) {
        fencer->object->SetBoundingRadius(kFencerBounds);
        opponent->object->SetBoundingRadius(kFencerBounds);
        PostGameMessage(opponent, opponent, kMsg_DuelStart, 0, true);

        // The game camera rides on the fencer and opens with a clip.
        camera = g_game->camera;
        camera->RestartBlend(-1.0f);
        camera->resetTimer = 0.1f;
        entity::EntityChildLink link;
        link.offset = {0.0f, 0.0f, 0.0f, 0.0f};
        link.rotation = {0.0f, 0.0f, 0.0f, 1.0f};
        link.flags = entity::kChild_ForwardAnim;
        link.child = camera;
        fencer->AttachChild(link);
        camera->SetActiveVisual(true);
        const auto* cfg = static_cast<const FencingConfig*>(config);
        camera->PlayClipByHash(1.0f, 0.25f, 0.0f, cfg->cameraVariant == kVariant_B ? kCameraClipB : kCameraClipA,
                               0, false);
        hud::SetContext(opponent, kEntity_Opponent);
        phase = 0;
        SetFencerState(kDuel_Idle);
        SetOpponentState(kDuel_Idle);
    }

    RegisterListener(static_cast<MinigameListener*>(this), kListenGroup, false);
    if (script)
        script->Update(1.0f / 60.0f);

    opponentAttackTime = 0.0f;
    opponentCombo = 0;
    counterHits = 0;
    opponentAttackDelay = g_mechanicFencingAttackStartTime;
    attackVariant = 0;
    flagAC = flagAD = promptHit = flagAF = duelOver = field_B1 = false;
    opponentHits = 0;
    promptTime = 0.0f;
    cameraMode = nullptr;
    framesBeforeTrack = 0;
    zoom = 0.0f;
    fencerAttacks = 0;
    fencerParries = 0;
    // NOTE: the console also clears +0xB4..+0xC0, which nothing reads yet.
}

// @func 0x003DAA70 FencingMinigame::CleanUp
void FencingMinigame::CleanUp()
{
    if (fencer && camera) {
        fencer->DetachChild(camera);
        camera->SetActiveVisual(false);
    }
    UnregisterListener(static_cast<MinigameListener*>(this), false);
    if (cameraMode) {
        camera->RemoveMode(1.0f, cameraMode);
        cameraMode = nullptr;
        camera = nullptr;
    }
    if (fencer) {
        fencer->SetScriptState(kState_FencerDone);
        fencer->SetActive(false);
        fencer->Release(false);
        fencer = nullptr;
    }
    opponent = nullptr;
}

// @func 0x003DC91C FencingMinigame::OnGamePaused
void FencingMinigame::OnGamePaused(bool /*paused*/) {}
// @func 0x003DA550 FencingMinigame::PrepareRender
void FencingMinigame::PrepareRender() {}
// @func 0x0077EB9C FencingMinigame::DrivesHud
bool FencingMinigame::DrivesHud() { return false; }

// @func 0x003DC924 CrowdSeparation::Reset
void CrowdSeparation::Reset()
{
    lists[0].clear();
    lists[1].clear();
    current = 0;
    previous = 1;
}

// @func 0x003DC940 CrowdSeparation::Add
void CrowdSeparation::Add(const ape::Vec3& position)
{
    lists[current].push_back(position);
}

// @func 0x003DC9F8 CrowdSeparation::Separation
ape::Vec3 CrowdSeparation::Separation(const ape::Vec3& position) const
{
    constexpr float kMinDistance = 0.0001f;   // the unit itself
    ape::Vec3 sum = {0.0f, 0.0f, 0.0f, 0.0f};
    uint32_t neighbours = 0;
    for (const ape::Vec3& other : lists[previous]) {
        const float dx = position.x - other.x;
        const float dy = position.y - other.y;
        const float dz = position.z - other.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (distance >= kRadius || distance <= kMinDistance)
            continue;
        const float weight = (kRadius - distance) / kRadius * kStrength / distance;
        sum.x += dx * weight;
        sum.y += dy * weight;
        sum.z += dz * weight;
        ++neighbours;
    }
    if (neighbours == 0)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    const float scale = 1.0f / static_cast<float>(neighbours);
    return {sum.x * scale, sum.y * scale, sum.z * scale, 0.0f};
}

// @func 0x003DCCB4 SystemCrackerGame::SystemCrackerGame
// NOTE: the console also clears the global 0x00F65818 here and empties a
// free list of 20 nodes (+0x94..+0xF8) that nothing reads yet.
SystemCrackerGame::SystemCrackerGame(SlyGame* gameIn, const uint32_t* desc, void* ownerIn)
    : Minigame(gameIn, 0, 0, ownerIn), descWord(desc[0])
{
    constexpr uint32_t kListenGroup = ape::NameHash("SystemCrackerLevelFinish");
    flags1C |= 0x100u;
    levelEffectsPending = true;
    crowd.Reset();
    RegisterListener(static_cast<GameEventListener*>(this), kListenGroup, false);
    CreateLayerViews();
}

// @func 0x003DE47C SystemCrackerGame::RememberFigure
void SystemCrackerGame::RememberFigure(uint32_t model, float health)
{
    figureHealth[model] = health;
}

// @func 0x003DE790 SystemCrackerGame::OpenOverlay
void SystemCrackerGame::OpenOverlay()
{
    constexpr uint32_t kHud_PauseOverlay = ape::NameHash("ScoreMenu");
    constexpr uint32_t kHud_C0E4A7C9 = ape::NameHash("AlterEgo_BentleyPOW");
    constexpr uint32_t kHud_A9A7866C = ape::NameHash("PointCounter");
    constexpr ape::xml::Color8 kWhite{0xFF, 0xFF, 0xFF, 0xFF};
    if (overlayShown)
        return;
    const float intro = g_gamePauseScreenBlurOutroDuration.Get();
    g_game->blur.Start(0.0f, g_gamePauseScreenBlurIntensity.Get(), intro, uint32_t(g_gamePauseScreenBlurDepth.Get()),
                       false);
    backdropSlot = uint8_t(g_game->desaturation.Set(0.0f, 1.0f, intro, kWhite, g_gamePauseScreenDesatColor.Get(), 2,
                                                    0, false, -1));
    hud::ShowTextByName(-1.0f, kHud_PauseOverlay, nullptr, true, false);

    auto hideVisible = [this](hud::HudObject* element) {
        if (!element || !element->object || !element->object->IsVisible())
            return;
        element->SetActive(false);
        overlayItems.PushBack(element);
    };
    for (uint32_t name : {kHud_C0E4A7C9, kHud_A9A7866C}) {
        hud::HudObject** found = hud::Hud().objects.Find(name);
        hideVisible(found ? *found : nullptr);
    }
    hideVisible(hud::Hud().meterB);
    overlayShown = true;
}

// @func 0x003DEBF8 SystemCrackerGame::CloseOverlay
void SystemCrackerGame::CloseOverlay()
{
    constexpr uint32_t kHud_PauseOverlay = ape::NameHash("ScoreMenu");
    constexpr ape::xml::Color8 kWhite{0xFF, 0xFF, 0xFF, 0xFF};
    if (overlayShown) {
        hud::ShowByName(kHud_PauseOverlay, false, true, false);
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

// @func 0x003DDBB8 SystemCrackerGame::EnterHighScore
bool SystemCrackerGame::EnterHighScore()
{
    constexpr uint32_t kHud_HighScores = ape::NameHash("ScoreMenu");  // NOTE: element name not recovered
    constexpr uint32_t kLevelFlag_Arcade = 1u << 21;
    constexpr int kRows = 5;
    // HUD text fields of table row `row`: score and initials.
    auto scoreField = [](int row) { return static_cast<uint32_t>(5 + row * 3); };
    auto initialsField = [](int row) { return static_cast<uint32_t>(6 + row * 3); };

    newHighScore = false;
    const LevelParams* level = g_game ? g_game->levelParams : nullptr;
    if (!level || (level->flags & kLevelFlag_Arcade) == 0)
        return false;

    auto& table = g_game->progress.arcade[level->field_15CC];
    highScoreRank = 0;
    hud::HudObject* board = hud::Find(kHud_HighScores);
    const uint32_t score = field_64;
    // From the bottom up, every entry the score beats moves down a row.
    for (int row = kRows - 1; row >= 0; --row) {
        if (score <= static_cast<uint32_t>(table.scores[row]))
            continue;
        highScoreRank = row;
        newHighScore = true;
        if (row + 1 >= kRows)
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
        std::memset(initials, ' ', 4);
        initials[4] = '\0';
        initialsCursor = 0;
        std::memcpy(table.initials[highScoreRank], initials, 4);
        table.scores[highScoreRank] = static_cast<int32_t>(score);
        // The initials are shown with the first (blank) letter as a dot.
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
    stickDir = ape::Vec3{};
    return newHighScore;
}

// @func 0x003DE1C0 SystemCrackerGame::OnGameMessage
// @func 0x003DE454 SystemCrackerGame::OnGameMessage (thunk, +0x38)
void SystemCrackerGame::OnGameMessage(const entity::EntityMessage& msg)
{
    constexpr uint32_t kEvent_RoundEnded = ape::NameHash("ChangeScriptState");  // NOTE: name not recovered
    constexpr uint32_t kRoundEndedArgument = 0x14FBCu;
    constexpr uint32_t kLevelFlag_Bit21 = 1u << 21;      // NOTE: attribute name unknown
    if (msg.id != kEvent_RoundEnded || msg.argument != kRoundEndedArgument)
        return;
    auto levelFlagSet = [] {
        return g_game && g_game->levelParams && (g_game->levelParams->flags & kLevelFlag_Bit21) != 0;
    };
    if (!levelFlagSet()) {
        SetState(0, 7);
        return;
    }
    if (g_game->levelParams->field_15C8 != 0)
        return;
    if (EnterHighScore()) {
        field_8C = true;
        playing = false;
        initialsCursor = 0;
        blinkTime = 0.0f;
        SetState(0, 5);
        return;
    }
    if (!levelFlagSet())
        return;
    ForgetFigures();
    SetState(0, 6);
}

// @func 0x003DDA78 SystemCrackerGame::ForgetFigures
void SystemCrackerGame::ForgetFigures()
{
    figureHealth.clear();
}

// @func 0x003DE5F0 SystemCrackerGame::RememberedFigure
float SystemCrackerGame::RememberedFigure(uint32_t model) const
{
    auto it = figureHealth.find(model);
    return it != figureHealth.end() ? it->second : 0.0f;
}

// @func 0x003DD22C SystemCrackerGame::Slot11
bool SystemCrackerGame::Slot11() { return true; }
// @func 0x003DD234 SystemCrackerGame::PrepareRender
void SystemCrackerGame::PrepareRender() {}
// @func 0x0077ED00 SystemCrackerGame::AllowsSpawning
bool SystemCrackerGame::AllowsSpawning() { return g_value10854AC <= 0.0f; }

// @func 0x00787E74 SparkRunnerGame::SparkRunnerGame
// No director script; flags1C bit 0 is set. NOTE: the array at +0x924
// starts with a growth step of 4 (the console's +0x92A).
SparkRunnerGame::SparkRunnerGame(SlyGame* gameIn, void* ownerIn) : Minigame(gameIn, 0, 0, ownerIn)
{
    flags1C |= 1u;
}

// Slots 9, 12, 20 and 21: SparkRunnerGame.cpp.

// @func 0x0077CF7C SparkRunnerGame::~SparkRunnerGame
// @func 0x0077ED4C SparkRunnerGame::~SparkRunnerGame (deleting)
SparkRunnerGame::~SparkRunnerGame() = default;

// @func 0x003E4370 SparkRunnerGame::Slot11
bool SparkRunnerGame::Slot11() { return true; }
// @func 0x0077ED30 SparkRunnerGame::AllowsPause
bool SparkRunnerGame::AllowsPause(bool) { return !roundWon; }

// @func 0x0077D178 AlterEgoGame::~AlterEgoGame
// @func 0x0077EDD8 AlterEgoGame::~AlterEgoGame (deleting)
AlterEgoGame::~AlterEgoGame() = default;

// @func 0x0041F1FC PenguinMontageMinigame::PenguinMontageMinigame
// NOTE: the meaning of flags1C bit 15 is unknown.
PenguinMontageMinigame::PenguinMontageMinigame(SlyGame* gameIn, const Desc* descIn, uint32_t scriptLibrary, void* ownerIn)
    : Minigame(gameIn, scriptLibrary, descIn->scriptName, ownerIn), desc(descIn)
{
    flags1C |= 0x8000u;
}

// @func 0x0077D75C PenguinMontageMinigame::~PenguinMontageMinigame
// @func 0x0077F4E8 PenguinMontageMinigame::~PenguinMontageMinigame (deleting)
PenguinMontageMinigame::~PenguinMontageMinigame() = default;
// @func 0x00421468 PenguinMontageMinigame::PrepareRender
void PenguinMontageMinigame::PrepareRender() {}
// @func 0x00421440 PenguinMontageMinigame::SetHudHidden
void PenguinMontageMinigame::SetHudHidden(bool hidden) { Minigame::SetHudHidden(hidden); }

// -- penguin minigames ---------------------------------------------------------------

// @func 0x0077D220 PenguinMinigame::~PenguinMinigame
// @func 0x0077EEE8 PenguinMinigame::~PenguinMinigame (deleting)
PenguinMinigame::~PenguinMinigame() = default;

namespace {
// The interactable stands the penguin games share. NOTE: names unknown.
constexpr uint32_t kPenguinStands[3] = {ape::NameHash("STeleporter_Sumo"), 0x928F4335u, ape::NameHash("STeleporter_Popper")};
} // namespace

// @func 0x003F61DC PenguinMinigame::Reset
void PenguinMinigame::Reset()
{
    for (int i = 0; i < 3; ++i) {
        standDisabled[i] = false;
        entity::Entity* stand = entity::FindEntity(kPenguinStands[i]);
        if (!stand || !usesStand[i])
            continue;
        entity::EntityComponent* interaction = entity::EntityInteraction(stand);
        if (interaction && interaction->enabled) {
            goals::HintInteractableSetEnabled(stand, false);
            standDisabled[i] = true;
        }
    }
    SlyGame* world = GetGame();
    entity::Entity* player = world ? world->PlayerCharacter() : nullptr;
    if (player && (player->typeBits[0] & 0x8u)) {
        auto* character = static_cast<entity::Character*>(player);
        character->ReleaseCullHandle();
        character->EndScript19C();
    }
}

// @func 0x003F606C PenguinMinigame::CleanUp
void PenguinMinigame::CleanUp()
{
    for (int i = 0; i < 3; ++i) {
        if (!standDisabled[i])
            continue;
        if (entity::Entity* stand = entity::FindEntity(kPenguinStands[i]))
            goals::HintInteractableSetEnabled(stand, true);
    }
    if (inMontage)
        return;
    if (auto* meter = static_cast<hud::HudMeter*>(hud::Hud().meterB)) {
        meter->SetActive(true);
        meter->Refresh();
        meter->Show();
    }
}

namespace {
// HUD and scripts put away when a cutscene interrupts a penguin game.
constexpr uint32_t kHud_PenguinPanelA = ape::NameHash("BalanceCounter");
constexpr uint32_t kHud_PenguinPanelB = ape::NameHash("FX_PS3Controller");
constexpr uint32_t kHud_PenguinStart  = ape::NameHash("CountDown");
constexpr uint32_t kScript_PenguinInterrupted = 0x93330CE9u;
} // namespace

// @func 0x003F63D8 PenguinMinigame::OnMessage
bool PenguinMinigame::OnMessage(const Message& message)
{
    SlyGame* world = GetGame();
    if (hud::HudObject* meter = hud::Hud().meterB) {
        meter->SetEnabled(false, false);
        meter->SetActive(false);
    }
    if (!resultPending)
        return HandleGameMessage(message);

    entity::Entity* player = world->PlayerCharacter();
    if (world->cutsceneQueue.Count() == 0 && !AnySequenceRunning()) {
        if (player)
            player->SetVisible(true, true, true, true);
        if (Slot26() || Slot27()) {
            const bool won = Slot26();
            resultPending = false;
            GameEvent event;
            if (won)
                InitEvent0D(event, reinterpret_cast<uintptr_t>(this));
            else
                InitEvent0E(event, reinterpret_cast<uintptr_t>(this));
            GetGame()->RecordEvent(0, event);
            return HandleGameMessage(message);
        }
    } else {
        hud::ShowByName(kHud_PenguinPanelA, false, true, false);
        RunGlobalScript(kScript_PenguinInterrupted);
        hud::ShowByName(kHud_PenguinPanelB, false, true, false);
        hud::ShowSubtitleByName(kHud_PenguinStart, false, true, false);
        if (hud::HudObject* start = hud::FindSubtitle(kHud_PenguinStart))
            start->Refresh();
        if (player) {
            player->SetVisible(false, true, true, true);
            if (entity::EntityComponent* targeting = entity::EntityTargeting(player))
                targeting->SetOption(false);
            player->SetActive(true);
            if (entity::EntityComponent* body = player->GetComponent00())
                levels::ai::BodySetEnabled(body, false);
        }
    }
    return true;
}

// @func 0x0077EE98 PenguinMinigame::Slot22
bool PenguinMinigame::Slot22() { return false; }
// @func 0x0077EEA0 PenguinMinigame::Slot23
void PenguinMinigame::Slot23() {}
// @func 0x0077EEA4 PenguinMinigame::Slot24
void PenguinMinigame::Slot24() {}
// @func 0x0077EEA8 PenguinMinigame::Slot25
bool PenguinMinigame::Slot25() { return false; }
// @func 0x0077EEB0 PenguinMinigame::Slot26
bool PenguinMinigame::Slot26() { return false; }
// @func 0x0077EEB8 PenguinMinigame::Slot27
bool PenguinMinigame::Slot27() { return false; }
// @func 0x0077EEC0 PenguinMinigame::Slot28
void PenguinMinigame::Slot28(float) {}
// @func 0x0077EEC4 PenguinMinigame::Slot29
bool PenguinMinigame::Slot29() { return field_36 != 0; }
// @func 0x0077EECC PenguinMinigame::Slot30
void PenguinMinigame::Slot30(bool value) { field_36 = value ? 1 : 0; }
// @func 0x0077EED4 PenguinMinigame::Slot31
void PenguinMinigame::Slot31() {}
// @func 0x0077EED8 PenguinMinigame::Slot32
void PenguinMinigame::Slot32() {}
// @func 0x0077EEDC PenguinMinigame::Slot33
void PenguinMinigame::Slot33() {}
// @func 0x0077EEE0 PenguinMinigame::HandleGameMessage
bool PenguinMinigame::HandleGameMessage(const Message&) { return true; }

// @func 0x0077D250 PenguinBalanceMinigame::~PenguinBalanceMinigame
// @func 0x0077F044 PenguinBalanceMinigame::~PenguinBalanceMinigame (deleting)
PenguinBalanceMinigame::~PenguinBalanceMinigame() = default;
// @func 0x003FD8A8 PenguinBalanceMinigame::PrepareRender
void PenguinBalanceMinigame::PrepareRender() {}
// @func 0x003FD880 PenguinBalanceMinigame::SetHudHidden
void PenguinBalanceMinigame::SetHudHidden(bool hidden) { Minigame::SetHudHidden(hidden); }
// @func 0x0077EF40 PenguinBalanceMinigame::Slot25
bool PenguinBalanceMinigame::Slot25() { return flags[0] != 0; }
// @func 0x0077EF48 PenguinBalanceMinigame::Slot26
bool PenguinBalanceMinigame::Slot26() { return flags[1] != 0; }
// @func 0x0077EF50 PenguinBalanceMinigame::Slot27
bool PenguinBalanceMinigame::Slot27() { return flags[2] != 0; }
// @func 0x0077EF58 PenguinBalanceMinigame::Slot22
bool PenguinBalanceMinigame::Slot22() { return flags[3] != 0; }
// Same as the base; the class has its own copy.
// @func 0x0077EF60 PenguinBalanceMinigame::Slot29
bool PenguinBalanceMinigame::Slot29() { return field_36 != 0; }

// @func 0x0077D2C4 PenguinDodgeMinigame::~PenguinDodgeMinigame
// @func 0x0077F0F0 PenguinDodgeMinigame::~PenguinDodgeMinigame (deleting)
PenguinDodgeMinigame::~PenguinDodgeMinigame() = default;
// @func 0x00404438 PenguinDodgeMinigame::PrepareRender
void PenguinDodgeMinigame::PrepareRender() {}
// @func 0x00404410 PenguinDodgeMinigame::SetHudHidden
void PenguinDodgeMinigame::SetHudHidden(bool hidden) { Minigame::SetHudHidden(hidden); }
// @func 0x0077F0D0 PenguinDodgeMinigame::Slot25
bool PenguinDodgeMinigame::Slot25() { return flags[0] != 0; }
// @func 0x0077F0D8 PenguinDodgeMinigame::Slot26
bool PenguinDodgeMinigame::Slot26() { return flags[1] != 0; }
// @func 0x0077F0E0 PenguinDodgeMinigame::Slot27
bool PenguinDodgeMinigame::Slot27() { return flags[2] != 0; }
// @func 0x0077F0E8 PenguinDodgeMinigame::Slot22
bool PenguinDodgeMinigame::Slot22() { return flags[3] != 0; }

// @func 0x0077D338 PenguinPunchMinigame::~PenguinPunchMinigame
// @func 0x0077F19C PenguinPunchMinigame::~PenguinPunchMinigame (deleting)
PenguinPunchMinigame::~PenguinPunchMinigame() = default;
// @func 0x00409ED4 PenguinPunchMinigame::PrepareRender
void PenguinPunchMinigame::PrepareRender() {}
// @func 0x00409EAC PenguinPunchMinigame::SetHudHidden
void PenguinPunchMinigame::SetHudHidden(bool hidden) { Minigame::SetHudHidden(hidden); }
// @func 0x0077F17C PenguinPunchMinigame::Slot25
bool PenguinPunchMinigame::Slot25() { return flags[0] != 0; }
// @func 0x0077F184 PenguinPunchMinigame::Slot26
bool PenguinPunchMinigame::Slot26() { return flags[1] != 0; }
// @func 0x0077F18C PenguinPunchMinigame::Slot27
bool PenguinPunchMinigame::Slot27() { return flags[2] != 0; }
// @func 0x0077F194 PenguinPunchMinigame::Slot22
bool PenguinPunchMinigame::Slot22() { return flags[3] != 0; }

// @func 0x0077D3AC PenguinSlingshotMinigame::~PenguinSlingshotMinigame
// @func 0x0077F248 PenguinSlingshotMinigame::~PenguinSlingshotMinigame (deleting)
PenguinSlingshotMinigame::~PenguinSlingshotMinigame()
{
    for (entity::Entity** spawned : {&flyer.pterodactyl, &flyer.target}) {
        WorldObject* object = reinterpret_cast<WorldObject*>(*spawned);
        ReleaseSpawned(object);
        *spawned = nullptr;
    }
}
// @func 0x0077F228 PenguinSlingshotMinigame::Slot25
bool PenguinSlingshotMinigame::Slot25() { return flags[0] != 0; }
// @func 0x0077F230 PenguinSlingshotMinigame::Slot26
bool PenguinSlingshotMinigame::Slot26() { return flags[1] != 0; }
// @func 0x0077F238 PenguinSlingshotMinigame::Slot27
bool PenguinSlingshotMinigame::Slot27() { return flags[2] != 0; }
// @func 0x0077F240 PenguinSlingshotMinigame::Slot22
bool PenguinSlingshotMinigame::Slot22() { return flags[3] != 0; }
// @func 0x004125F0 PenguinSlingshotMinigame::SetHudHidden
void PenguinSlingshotMinigame::SetHudHidden(bool hidden) { Minigame::SetHudHidden(hidden); }

// @func 0x0077D484 PenguinSumoMinigame::~PenguinSumoMinigame
// @func 0x0077F350 PenguinSumoMinigame::~PenguinSumoMinigame (deleting)
PenguinSumoMinigame::~PenguinSumoMinigame() = default;
// @func 0x00418E90 PenguinSumoMinigame::PrepareRender
void PenguinSumoMinigame::PrepareRender() {}
// @func 0x00418E68 PenguinSumoMinigame::SetHudHidden
void PenguinSumoMinigame::SetHudHidden(bool hidden) { Minigame::SetHudHidden(hidden); }
// @func 0x00419C78 PenguinSumoMinigame::Slot22
bool PenguinSumoMinigame::Slot22() { return roundTime > 2.0f && roundFlag != 0; }
// @func 0x0041A09C PenguinSumoMinigame::Slot31
void PenguinSumoMinigame::Slot31() {}
// @func 0x0041A0A0 PenguinSumoMinigame::Slot32
void PenguinSumoMinigame::Slot32() {}
// @func 0x0077F338 PenguinSumoMinigame::Slot25
bool PenguinSumoMinigame::Slot25() { return flags[0] != 0; }
// @func 0x0077F340 PenguinSumoMinigame::Slot26
bool PenguinSumoMinigame::Slot26() { return flags[1] != 0; }
// @func 0x0077F348 PenguinSumoMinigame::Slot27
bool PenguinSumoMinigame::Slot27() { return flags[2] != 0; }

// @func 0x0077D558 WhackPenguinMinigame::~WhackPenguinMinigame
// @func 0x0077F45C WhackPenguinMinigame::~WhackPenguinMinigame (deleting)
WhackPenguinMinigame::~WhackPenguinMinigame() = default;
// @func 0x0041E690 WhackPenguinMinigame::PrepareRender
void WhackPenguinMinigame::PrepareRender() {}
// @func 0x0041E668 WhackPenguinMinigame::SetHudHidden
void WhackPenguinMinigame::SetHudHidden(bool hidden) { Minigame::SetHudHidden(hidden); }
// @func 0x0077F43C WhackPenguinMinigame::Slot25
bool WhackPenguinMinigame::Slot25() { return flags[0] != 0; }
// @func 0x0077F444 WhackPenguinMinigame::Slot26
bool WhackPenguinMinigame::Slot26() { return flags[1] != 0; }
// @func 0x0077F44C WhackPenguinMinigame::Slot27
bool WhackPenguinMinigame::Slot27() { return flags[2] != 0; }
// @func 0x0077F454 WhackPenguinMinigame::Slot22
bool WhackPenguinMinigame::Slot22() { return flags[3] != 0; }

} // namespace gameplay
} // namespace sly
