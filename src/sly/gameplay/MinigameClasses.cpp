// openTIT - Minigame destructors and small overrides (see MinigameClasses.h).
#include "sly/gameplay/MinigameClasses.h"

#include <algorithm>
#include <cmath>
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraMode.h"
#include "sly/camera/CameraModes.h"
#include "sly/levels/LevelServices.h"
#include "ape/math/ApeMath.h"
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
#include "sly/game/hud/HudMeter.h"
#include "sly/game/GameEvent.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/entity/ScriptedEntity.h"
#include "ape/level/ApeGui.h"
#include "sly/game/AudioSystem.h"
#include "ape/world/ApeSceneSetup.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/components/ComponentHooks.h"
#include "sly/levels/ai/AIHooks.h"

namespace sly {
namespace gameplay {

namespace {
// Game value 0x010854AC that MinigameB20630's slot 16 tests. NOTE: what
// writes it is not ported; it stays zero here.
float g_value10854AC = 0.0f;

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
    // NOTE: the console also fills the ball record with its defaults
    // (positions from the zero vector 0x01164B40, two scales of 1); the ball
    // record is not modelled.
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

constexpr uint32_t kHud_ScoreA = 0xB94C1CBCu;
constexpr uint32_t kHud_ScoreB = 0xB514C1E5u;
constexpr uint32_t kCamera_Table = 0x8080B444u;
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

    static const uint32_t kTablePoints[5] = {0xFE7A85EFu, 0x4B0DC7B7u, 0x4B0DC7B8u, 0x55CF649Cu, 0x55CF649Du};
    for (int i = 0; i < 5; ++i)
        tablePoints[i] = ape::world::FindObject(kTablePoints[i], ape::world::kObjType_PointInstance);
    SetUpPlayer(0, characters[0], 0x8090CF12u, tablePoints[3], tablePoints[1], tablePoints[2]);
    SetUpPlayer(1, characters[1], 0x8090CF13u, tablePoints[4], tablePoints[2], tablePoints[1]);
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
    constexpr uint32_t kDef_Paddle = 0x32F92454u;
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
    constexpr uint32_t kDef_Ball = 0xBCA1B969u;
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
constexpr uint32_t kClip_Cheer = 0x1E7563B1u;      // point / game won
constexpr uint32_t kClip_Dismay = 0xE1C691BFu;     // point / game lost
constexpr uint32_t kClip_IdleStance = 0xE1C7FA75u;
constexpr uint32_t kBone_BallHand = 0x7E95647Cu;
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
    constexpr uint32_t kClip_StepA = 0xA76CE5BDu;   // moving to higher path parameters
    constexpr uint32_t kClip_StepB = 0xA76CE5B7u;   // moving to lower ones
    const float param = path->FindClosestParam(target, nullptr, nullptr);
    ape::Vec3 point{};
    ape::Vec3 tangent{};
    path->Evaluate(param, point, tangent, false);

    ape::Matrix34 world;
    ape::Matrix34FromRotationTranslation(world, character->transform, point);
    character->SetTransform(world);

    if (param > pathParam + 0.001f)
        PlayClip(kClip_StepA, true);
    else if (param < pathParam - 0.001f)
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
    constexpr uint32_t kBone_ServeHand = 0x7E956482u;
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
    const float speed = (field_5E ? 1.4f : moveSpeed) * 0.1f * distance;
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

// @func 0x003D3190 PingPongMinigame::Slot21
void PingPongMinigame::Slot21()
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
    constexpr uint32_t kState_Start = 0xB0520D85u;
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
constexpr uint32_t kScript_BallBounce = 0x1BE27372u;   // the bounce sound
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
    constexpr uint32_t kScript_Normal = 0x87E69C4Eu;
    constexpr uint32_t kScript_Hidden = 0x03C28089u;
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
    constexpr uint32_t kScript_PointWon = 0x3CF9D817u;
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
            StartObjectScript(0x3FE47F12u, nullptr, 0, true);
            StartObjectScript(0xACB71673u, nullptr, 0, true);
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
            StartObjectScript(0xBCA67A7Fu, nullptr, 0, true);
            StartObjectScript(0x25E11BEAu, nullptr, 0, true);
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
    constexpr uint32_t kAward_PingPong = 0x152D006Au;
    // The hideouts with a table (0x00ADF900).
    static const uint32_t kHideoutLevels[6] = {0xC201A536u, 0x74C12935u, 0xC9A34D20u,
                                               0xFE492072u, 0xF69E553Bu, 0x46C660F7u};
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
    constexpr uint32_t kScript_ServePrompt = 0xD886ECC5u;
    constexpr uint32_t kPad_Serve = 0x20u;
    constexpr uint32_t kBone_Hold = 0xB3521F36u;
    constexpr uint32_t kClip_Serve = 0x57C4CC6Eu;
    constexpr uint32_t kAnim_UpperBody = 0xB36A8124u;
    constexpr uint32_t kWeights_UpperBody = 0xC52D311Cu;
    constexpr uint32_t kClip_Serving = 0x04B23AEFu;   // what the serve records as current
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
    constexpr uint32_t kScript_RallyStart = 0xBCA3FF5Cu;
    constexpr uint32_t kScript_HitSound = 0x3FE446C9u;
    constexpr uint32_t kBone_PaddleHand = 0x7E956482u;
    constexpr uint32_t kClip_Backswinging = 0x048C90E5u;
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
    constexpr uint32_t kAnim_UpperBody = 0xB36A8124u;
    constexpr uint32_t kWeights_UpperBody = 0xC52D311Cu;
    constexpr uint32_t kClip_Forehand = 0xB3B370CDu;
    constexpr uint32_t kClip_Backhand = 0x1EAEE1CFu;
    constexpr uint32_t kClip_ReturnSwing = 0x16535B78u;
    constexpr uint32_t kClip_Swinging = 0x04BA46DEu;
    constexpr uint32_t kClip_Backswinging = 0x048C90E5u;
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
    constexpr uint32_t kScript_PointLost = 0x3019063Cu;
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
    constexpr uint32_t kBone_PaddleHand = 0x7E956482u;
    constexpr uint32_t kClip_Forehand = 0xB3B370CDu;
    constexpr uint32_t kClip_Backhand = 0x1EAEE1CFu;
    constexpr uint32_t kClip_ReturnSwing = 0x16535B78u;
    constexpr uint32_t kClip_Swinging = 0x04BA46DEu;   // what the swing records as current
    constexpr uint32_t kPaddle_Fast = 0x0020D05Cu;
    constexpr uint32_t kScript_HitSound = 0x3FE446C9u;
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
    constexpr uint32_t kBone_PaddleHand = 0xAACCC4A2u;
    constexpr uint32_t kBone_Fallback = 0x0408E092u;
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
    if (std::sqrt(x * x + y * y + z * z) > threshold) {
        timer = 0.0f;
        triggered = true;
    } else {
        timer += dt;
    }
}

// @func 0x003D8A80 QteMinigame::Slot10
void QteMinigame::Slot10(bool paused)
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
constexpr uint32_t kHud_QtePrompt = 0x56C50372u;      // NOTE: name not recovered
constexpr uint32_t kHud_QteEnd = 0x3D865D39u;         // NOTE: name not recovered
constexpr uint32_t kState_ScriptEnd = 0x00010CBBu;
constexpr uint32_t kState_SetCompleted = 0x9228EB33u;
constexpr uint64_t kClass_InQte = 0x40000000u;        // NOTE: class bit of the player's character
constexpr uint32_t kQteSoundCategory = 3;
constexpr uint32_t kState_ButtonFailed = 0x0BDE49C8u;   // button object script
constexpr uint32_t kState_ButtonHit = 0xF26658F9u;      // button object script
constexpr uint32_t kState_EventFailed = 0x32510150u;    // director
constexpr uint32_t kState_SetHit = 0x84FCB5A2u;         // director: a hit counted for a set
constexpr uint32_t kState_ButtonHitAlone = 0x32221471u; // director: a hit outside any set

// Director states of the prompt levels (low, medium, high).
constexpr uint32_t kState_LevelEnter[3] = {0x342DE5A9u, 0x56F7EC21u, 0x590FD1DBu};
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

// @func 0x003D4934 QteMinigame::Slot21
void QteMinigame::Slot21()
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
    static constexpr uint32_t kButtonInstance[4] = {0xE200CD93u, 0xE200CD97u, 0xE200CD8Eu, 0xE200CD92u};
    static constexpr uint32_t kButtonScriptInSet[4] = {0xF3098286u, 0x085D802Au, 0x44974E3Eu, 0x2ABE3891u};
    static constexpr uint32_t kButtonScriptAlone[4] = {0xA2579EE6u, 0x348C8FCAu, 0x0781029Eu, 0xEDA7ECF1u};
    static constexpr uint32_t kVar_EventIndex = 0x58203278u;
    static constexpr uint32_t kPromptPart[5] = {0x33977211u, 0x330A7E73u, 0x330A7E74u, 0x330A7E75u, 0x330A7E76u};
    constexpr float kStepTime = 0.0167f;
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};

    StopAllSounds();
    comboCount = 0;
    field_1B4 = config->field_10C;
    field_1B8 = config->field_10C;
    promptLevel = 2;
    field_1E8 = -1;
    flags = (flags | kFlag_Running) & ~(0x10000000u | kFlag_AnimsLocked);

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
    constexpr uint32_t kState_SequenceStart = 0x1C2B4DA2u;   // director
    constexpr uint32_t kState_ShakeStart = 0xFEA6543Bu;      // director
    using goals::GoalQteGame;

    const Event& event = config->events[index];
    EventState& state = eventStates[index];

    // NOTE: as on the console, an event of a set whose progress is not
    // kSet_Failed counts as hit at once; only the others run by type.
    bool runByType = true;
    if (event.animSet >= 0) {
        auto it = setProgress.find(event.animSet);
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
            // The prompt HUD shows up when the next waiting event is a button.
            for (uint32_t next = index + 1; next < config->events.Count(); ++next) {
                const int32_t type = config->events[next].type;
                if (type == GoalQteGame::kEvent_Sequence || type == GoalQteGame::kEvent_ShowHud ||
                    type == GoalQteGame::kEvent_EnableInput)
                    break;
                if (type == GoalQteGame::kEvent_Button) {
                    hud::ShowTextByName(-1.0f, kHud_QtePrompt, nullptr, true, false, hud::Find(kHud_QteEnd), kNoTint);
                    break;
                }
            }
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

// @func 0x003D4C70 QteMinigame::OnPromptLevelChanged
// NOTE: the low and medium levels test for "came from 2", the high level for
// "came from 1", as on the console.
void QteMinigame::OnPromptLevelChanged(int previousLevel)
{
    uint32_t state = 0;
    switch (promptLevel) {
    case 0: state = previousLevel == 2 ? 0x35367A84u : 0x31A1BDCEu; break;
    case 1: state = previousLevel == 2 ? 0x580080FCu : 0x3F1C7FBEu; break;
    case 2: state = previousLevel == 1 ? 0x0A16FE56u : 0x757DB1DEu; break;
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

// @func 0x003D5100 QteMinigame::BookEventResult
// NOTE: a failed set also runs 0x003D4E34 on the console (prompt scaling of
// the set's events); its body dereferences a null object, so it is left out.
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
constexpr uint32_t kState_FencerDone = 0xBC1BA9E7u;   // NOTE: name not recovered
} // namespace

// @func 0x003DAA70 FencingMinigame::Slot21
void FencingMinigame::Slot21()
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

// @func 0x003DC91C FencingMinigame::Slot10
void FencingMinigame::Slot10(bool /*paused*/) {}
// @func 0x003DA550 FencingMinigame::Slot12
void FencingMinigame::Slot12() {}
// @func 0x0077EB9C FencingMinigame::Slot14
bool FencingMinigame::Slot14() { return false; }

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

// @func 0x003DCCB4 MinigameB20630::MinigameB20630
// NOTE: the console also clears the global 0x00F65818 here and empties a
// free list of 20 nodes (+0x94..+0xF8) that nothing reads yet.
MinigameB20630::MinigameB20630(SlyGame* gameIn, const uint32_t* desc, void* ownerIn)
    : Minigame(gameIn, 0, 0, ownerIn), descWord(desc[0])
{
    constexpr uint32_t kListenGroup = 0x93BE1B3Fu;
    flags1C |= 0x100u;
    field_135 = 1;
    crowd.Reset();
    RegisterListener(static_cast<GameEventListener*>(this), kListenGroup, false);
    CreateLayerViews();
}

// @func 0x003DD22C MinigameB20630::Slot11
bool MinigameB20630::Slot11() { return true; }
// @func 0x003DD234 MinigameB20630::Slot12
void MinigameB20630::Slot12() {}
// @func 0x0077ED00 MinigameB20630::Slot16
bool MinigameB20630::Slot16() { return g_value10854AC <= 0.0f; }

// @func 0x0077CF7C MinigameB206A8::~MinigameB206A8
// @func 0x0077ED4C MinigameB206A8::~MinigameB206A8 (deleting)
MinigameB206A8::~MinigameB206A8() = default;

// @func 0x003E4370 MinigameB206A8::Slot11
bool MinigameB206A8::Slot11() { return true; }
// @func 0x0077ED30 MinigameB206A8::AllowsPause
bool MinigameB206A8::AllowsPause(bool) { return field_917 == 0; }

// @func 0x0077D178 MinigameB20748::~MinigameB20748
// @func 0x0077EDD8 MinigameB20748::~MinigameB20748 (deleting)
MinigameB20748::~MinigameB20748() = default;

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
// @func 0x00421468 PenguinMontageMinigame::Slot12
void PenguinMontageMinigame::Slot12() {}
// @func 0x00421440 PenguinMontageMinigame::SetHudHidden
void PenguinMontageMinigame::SetHudHidden(bool hidden) { Minigame::SetHudHidden(hidden); }

// -- penguin minigames ---------------------------------------------------------------

// @func 0x0077D220 PenguinMinigame::~PenguinMinigame
// @func 0x0077EEE8 PenguinMinigame::~PenguinMinigame (deleting)
PenguinMinigame::~PenguinMinigame() = default;

namespace {
// The interactable stands the penguin games share. NOTE: names unknown.
constexpr uint32_t kPenguinStands[3] = {0xB225C998u, 0x928F4335u, 0xBA681640u};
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
    if (player && (player->classBits & entity::kClass_Character)) {
        auto* character = static_cast<entity::Character*>(player);
        character->ReleaseCullHandle();
        character->EndScript19C();
    }
}

// @func 0x003F606C PenguinMinigame::Slot21
void PenguinMinigame::Slot21()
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
constexpr uint32_t kHud_PenguinPanelA = 0x811E9BA0u;
constexpr uint32_t kHud_PenguinPanelB = 0x569F957Fu;
constexpr uint32_t kHud_PenguinStart  = 0xF6B16611u;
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
        hud::ShowType4000ByName(kHud_PenguinStart, false, true, false);
        if (hud::HudObject* start = hud::FindType4000(kHud_PenguinStart))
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
// @func 0x003FD8A8 PenguinBalanceMinigame::Slot12
void PenguinBalanceMinigame::Slot12() {}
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
// @func 0x00404438 PenguinDodgeMinigame::Slot12
void PenguinDodgeMinigame::Slot12() {}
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
// @func 0x00409ED4 PenguinPunchMinigame::Slot12
void PenguinPunchMinigame::Slot12() {}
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
// @func 0x00418E90 PenguinSumoMinigame::Slot12
void PenguinSumoMinigame::Slot12() {}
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
// @func 0x0041E690 WhackPenguinMinigame::Slot12
void WhackPenguinMinigame::Slot12() {}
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
