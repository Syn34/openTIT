// openTIT - Minigame destructors and small overrides (see MinigameClasses.h).
#include "sly/gameplay/MinigameClasses.h"
#include "sly/entity/GameCamera.h"
#include "sly/camera/CameraMode.h"
#include "sly/camera/CameraModes.h"
#include "sly/levels/LevelServices.h"
#include "ape/math/ApeMath.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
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
    playerB.field_04 = nullptr;
    playerA.field_04 = nullptr;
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

// @func 0x003D3190 PingPongMinigame::Slot21
void PingPongMinigame::Slot21()
{
    constexpr uint32_t kHud_ScoreA = 0xB94C1CBCu;
    constexpr uint32_t kHud_ScoreB = 0xB514C1E5u;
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

// @func 0x003D2514 PingPongMinigame::UpdatePlayers
void PingPongMinigame::UpdatePlayers(float dt)
{
    auto update = [dt](Player& player) {
        if (!player.field_04 || !player.points[0] || !player.points[1] || !player.points[2] || !player.field_6C)
            return;
        const int32_t before = player.state;
        if (player.human)
            UpdateHuman(player, dt);
        else
            UpdateComputer(player, dt);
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

// TODO(0x003D1AD8 PingPongMinigame::UpdateHuman)
void PingPongMinigame::UpdateHuman(Player& player, float dt) { (void)player; (void)dt; }
// TODO(0x003CF648 PingPongMinigame::UpdateComputer)
void PingPongMinigame::UpdateComputer(Player& player, float dt) { (void)player; (void)dt; }
// @func 0x003D26B8 PingPongMinigame::UpdateCamera
// The table camera follows the level's "table" camera record (hash
// 0x8080B444). Camera records look down -Z, so the X and Z axes flip.
// Without the record the view is the identity with the record's (NOTE:
// then unset) field of view.
void PingPongMinigame::UpdateCamera()
{
    constexpr uint32_t kCamera_Table = 0x8080B444u;
    if (GetGame()->camera == nullptr)
        return;
    auto* mode = static_cast<camera::FixedCameraMode*>(tableCamera);
    float fov = mode->fov;
    ape::Matrix34 view{};
    view.xAxis.x = view.yAxis.y = view.zAxis.z = 1.0f;
    if (const ape::Matrix34* m = CameraObjectMatrix(levels::FindCameraInstance(kCamera_Table), &fov)) {
        view = *m;
        ape::Vec3Scale(view.xAxis, m->xAxis, -1.0f);
        ape::Vec3Scale(view.zAxis, m->zAxis, -1.0f);
    }
    mode->fov = fov;
    mode->transform = view;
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
    const ape::Vec3& previous = entity->transform.translation;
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
    constexpr uint32_t kHud_ScoreA = 0xB94C1CBCu;
    constexpr uint32_t kHud_ScoreB = 0xB514C1E5u;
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

// @func 0x003D8A80 QteMinigame::Slot10
void QteMinigame::Slot10(bool paused)
{
    if (!paused)
        return;
    for (size_t i = 0; i < field_70.Count(); ++i) {
        if (field_70[i].field_00 == 0 && field_70[i].object)
            field_70[i].object->SetVisible(false, true);
    }
}

// @func 0x003DC91C FencingMinigame::Slot10
void FencingMinigame::Slot10(bool /*paused*/) {}
// @func 0x003DA550 FencingMinigame::Slot12
void FencingMinigame::Slot12() {}
// @func 0x0077EB9C FencingMinigame::Slot14
bool FencingMinigame::Slot14() { return false; }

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
