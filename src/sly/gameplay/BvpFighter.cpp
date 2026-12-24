// openTIT - Bentley vs Penelope boss fight fighters (see BvpFighter.h).
#include "sly/gameplay/BvpFighter.h"

#include "sly/gameplay/BvpTuning.h"
#include "sly/gameplay/GameplayWorld.h"
#include "sly/gameplay/PenguinMinigames.h"
#include "sly/objects/Trigger.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/Character.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/hud/HudMeter.h"

#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/GameEvent.h"
#include "sly/game/GameScripts.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"
#include "sly/levels/ai/AIController.h"
#include "ape/world/ApeObj.h"
#include "sly/components/ComponentHooks.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace gameplay {

namespace {

// Clip name formats: the fighter's own actor and the partner actor.
constexpr const char* kClipFormatA = "Clip_%s_%s";
constexpr const char* kClipFormatB = "%s_%s";
constexpr const char* kHockeyFightFormat = "IGC_OperationMousetrap_HockeyFight_%s_%s";

constexpr const char* kIdleMove = "Cbt_Idle_A";
constexpr const char* kWalkMoves[4] = {"Mov_Walk_Left", "Mov_Walk_Right", "Mov_Walk_Forward",
                                       "Mov_Walk_Back"};
constexpr const char* kDodgeMoves[4] = {"Cbt_Dodge_Left", "Cbt_Dodge_Right", "Cbt_Dodge_Back",
                                        "Cbt_Dodge_Forward"};
constexpr const char* kAttackMoves[3] = {"Cbt_Attack_Light_A", "Cbt_Attack_Light_B",
                                         "Cbt_Attack_Heavy"};
constexpr const char* kHitReactMoves[3] = {"Dmg_HitReact_Light", "Dmg_HitReact_Light_B",
                                           "Dmg_HitReact_Heavy"};

// Hints shown when a move cannot be paid for.
constexpr uint32_t kHintNoSuperPower = 0x2BD9DDB4;
constexpr uint32_t kHintNoDodgePower = 0x5E77B5FF;

// Pad buttons read by Bentley.
constexpr uint32_t kButtonDodge = 0x80;
constexpr uint32_t kButton20 = 0x20;
constexpr uint32_t kButtonSuper = 0x10;

// Direction used when the fighters stand on the same spot (console global
// 0x01164B70). NOTE: assumed to be the unit Z axis.
const ape::Vec3 kDefaultDirection = {0.0f, 0.0f, 1.0f, 0.0f};

constexpr float kRadToDeg = 57.2957764f;

float DistanceSq(const ape::Vec3& a, const ape::Vec3& b)
{
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

uint32_t ClipHash(const char* format, const char* prefix, const char* move)
{
    return ape::HashNameNoCase(ape::TempFormat(format, prefix, move));
}

} // namespace

// ---------------------------------------------------------------------------
// BvpBattle
// ---------------------------------------------------------------------------

// @func 0x003B04F8 BvpBattle::BvpBattle
BvpBattle::BvpBattle(SlyGame* gameIn, uint32_t scriptLibrary, void* ownerIn)
    : Minigame(gameIn, scriptLibrary, 0, ownerIn), controlPenelope(g_bvpControlPenelope)
{
    enemies.reserve(0x20);
    SetState(0, kPhase_Intro);
}

// @func 0x003B0630 BvpBattle::~BvpBattle
// @func 0x003B06C8 BvpBattle::~BvpBattle (deleting)
BvpBattle::~BvpBattle() = default;

// @func 0x003B3014 BvpBattle::OnMessage
bool BvpBattle::OnMessage(const Message& message)
{
    constexpr uint8_t kOwnerFinished = 6;
    if ((owner != nullptr && GoalOwnerState(static_cast<const WorldObject*>(owner)) == kOwnerFinished) || stopped)
        return true;
    if (static_cast<uint32_t>(message.type) >= 3)
        return true;

    switch (GetState(0)) {
    case kPhase_Intro:
        if (message.type == kMsg_Update)
            UpdateIntro();
        return true;
    case kPhase_Fight:
        return HandleFight(message);
    case kPhase_HockeyFight:
        return HandleHockeyFight(message);
    default:
        return true;
    }
}

// @func 0x003B3118 BvpBattle::SetHudHidden
void BvpBattle::SetHudHidden(bool hidden)
{
    Minigame::SetHudHidden(hidden);
}

// @func 0x003B0784 BvpBattle::Reset
void BvpBattle::Reset()
{
    dodgeHintShown = false;
    superHintShown = false;
    stopped = false;
    SetState(0, kPhase_Intro);
}

namespace {

entity::Entity* AsBattleEntity(WorldObject* object);

// Arena points.
constexpr uint32_t kPoint_Centre = ape::NameHash("Spawn_Player_Sly2");
constexpr uint32_t kPoint_PlayerStand = ape::NameHash("Spawn_Player_Sly3");
constexpr uint32_t kPoint_BentleyHockey = 0x8D140B9Eu;
constexpr uint32_t kPoint_PenelopeHockey = 0xA2629236u;
constexpr uint32_t kPoint_BentleyStart = ape::NameHash("Spawn_Player_Bentley");
constexpr uint32_t kPoint_PenelopeStart = 0xCD5A1DDEu;
// The two mechs and the parts of them the fighters drive.
constexpr uint32_t kDef_BentleyMech = ape::NameHash("BentleyMech");
constexpr uint32_t kDef_PenelopeMech = ape::NameHash("BlackKnightMech");
constexpr uint32_t kPart_BentleyPilot = ape::NameHash("BentleyNoChair");
constexpr uint32_t kPart_PenelopePilot = ape::NameHash("PenelopeNoChair");
// Components of Penelope's pilot switched off for the fight.
constexpr uint32_t kComp_PilotA = 0xAF05502Fu;
constexpr uint32_t kComp_PilotB = ape::NameHash("CompProcAnim_PenelopeTail");
// The player character turns into this definition for the fight.
constexpr uint32_t kDef_PlayerFight = ape::NameHash("SlyRobin");
constexpr uint32_t kClip_PlayerWatch = ape::NameHash("SlyRobin_Pinned");
constexpr uint32_t kMeter_Bentley = ape::NameHash("BenMech");
// Arena entities that start following Bentley.
constexpr uint32_t kEntity_WatcherA = ape::NameHash("TriggerWeather_AirDebris01");
constexpr uint32_t kEntity_WatcherB = ape::NameHash("TriggerWeather_LightShower01");
// Time the game camera keeps restarting its blend after the cut.
constexpr float kCameraResetTime = 0.1f;

entity::Entity* SpawnMech(uint32_t def, entity::EntityPlacement& placement)
{
    return entity::SpawnEntity(def, placement);
}

// The fighter's victim: the second spawn of the mech's definition (an
// actor), hidden.
WorldObject* HiddenVictim(entity::Entity* spawned)
{
    if (!spawned)
        return nullptr;
    spawned->SetVisible(false, true, true, true);
    return spawned->HasTypeBit(1) ? reinterpret_cast<WorldObject*>(spawned) : nullptr;
}

// A fighter's actor stands at a start point, turned like the point.
void PlaceAtPoint(BvpFighter* fighter, uint32_t pointName)
{
    ape::world::ApeObj* point = penguin::FindPoint(pointName);
    if (!point)
        return;
    entity::Entity* actor = AsBattleEntity(fighter->actor);
    ape::Matrix34 m{};
    ape::Matrix34FromRotationTranslation(m, actor->transform, point->GetWorld().translation);
    actor->SetTransform(m);
    if (actor->object)
        actor->object->MarkDirty();
}

} // namespace

// @func 0x003B07E0 BvpBattle::CleanUp
void BvpBattle::CleanUp()
{
    SetState(0, kPhase_Intro);
    // NOTE: the console requests the screen named by the string at
    // 0x00ADF374 (not readable in the reference); taken as empty here.
    hud::RequestScreen(false, "");
    hud::UpdateMeterB();

    entity::Entity* bentleyActor = bentley ? AsBattleEntity(bentley->actor) : nullptr;
    for (uint32_t name : {kEntity_WatcherA, kEntity_WatcherB}) {
        if (entity::Entity* watcher = entity::FindEntity(name)) {
            auto* trigger = static_cast<objects::TriggerBase*>(watcher);
            trigger->OnExit(bentleyActor);
            trigger->SetEnabled(false);
        }
    }
    if (bentleyActor && bentleyActor->HasTypeBit(1))
        hud::RemoveMeterOf(bentleyActor);

    SlyGame* world = GetGame();
    entity::GameCamera* gameCamera = world->camera;
    if (battleCamera && gameCamera && gameCamera->HasMode(battleCamera)) {
        gameCamera->RemoveMode(-1.0f, battleCamera);
        delete battleCamera;
    }
    // NOTE: the console leaves the pointer as it is; the port clears it.
    battleCamera = nullptr;
    delete bentley;
    bentley = nullptr;
    delete penelope;
    penelope = nullptr;
    enemies.clear();

    if (entity::Entity* player = world->players[0].character) {
        if (entity::EntityComponent* targeting = entity::EntityTargeting(player))
            targeting->SetOption(true);
        player->SetActive(false);
        player->Release(false);   // the reference the intro took
        if (auto* body = static_cast<components::PhysicsComponent*>(player->GetComponent00()))
            body->SetBodyEnabled(true);
    }
}

// @func 0x003B0BA8 BvpBattle::UpdateIntro
// Builds the fight on the first update: the arena points, both mechs
// (each with a hidden twin as the damage victim) and their fighters facing
// each other at the start points, the player character turned into the
// fight's character watching from the side, the health meters, a fixed
// camera replacing the whole camera stack, the arena watchers, no enemies
// left from before and the default battle framing; then the fight starts.
void BvpBattle::UpdateIntro()
{
    centrePoint = penguin::FindPoint(kPoint_Centre);
    bentleyHockeyPoint = penguin::FindPoint(kPoint_BentleyHockey);
    penelopeHockeyPoint = penguin::FindPoint(kPoint_PenelopeHockey);
    if (centrePoint) {
        const ape::Vec3& at = centrePoint->GetLocal().translation;
        centre = {at.x, at.y, at.z, centre.pad};
    }

    // Bentley's mech.
    entity::EntityPlacement bentleyPlacement("", nullptr, nullptr, ape::world::kWorldIdentity,
                                             ape::world::kWorldUnitScale, true, false, 0);
    ape::StrCopy(bentleyPlacement.name, "BentleyMech_01");
    entity::Entity* bentleyMech = SpawnMech(kDef_BentleyMech, bentleyPlacement);
    entity::Entity* bentleyTwin = SpawnMech(kDef_BentleyMech, bentleyPlacement);
    entity::Entity* bentleyPilot = nullptr;
    if (bentleyMech) {
        if (auto* body = static_cast<components::PhysicsComponent*>(bentleyMech->GetComponent00()))
            body->SetBodyEnabled(true);
        bentleyPilot = bentleyMech->FindDescendant(kPart_BentleyPilot);
    }
    // PC: without the level's files (a game folder that is not complete) there are no mechs; the fight then waits
    // instead of taking the game down.
    if (!bentleyMech)
        return;
    auto* newBentley = new BvpBentley(this, reinterpret_cast<WorldObject*>(bentleyMech),
                                      reinterpret_cast<WorldObject*>(bentleyPilot), HiddenVictim(bentleyTwin));
    newBentley->power = 0.5f;
    newBentley->turnRate.Clear();
    newBentley->turnRate.current = g_bvpBentleyTurnSpeed;
    newBentley->turnRate.target = g_bvpBentleyTurnSpeed;
    ape::StrCopy(newBentley->actorPrefixA, "BentleyMech");
    ape::StrCopy(newBentley->actorPrefixB, "BentleyNoChair");
    bentley = newBentley;

    // Penelope's mech; her victim is a hidden second Bentley mech.
    entity::EntityPlacement penelopePlacement("", nullptr, nullptr, ape::world::kWorldIdentity,
                                              ape::world::kWorldUnitScale, true, false, 0);
    ape::StrCopy(penelopePlacement.name, "PenelopeMech_01");
    entity::Entity* penelopeMech = SpawnMech(kDef_PenelopeMech, penelopePlacement);
    entity::Entity* penelopeTwin = SpawnMech(kDef_BentleyMech, bentleyPlacement);
    entity::Entity* penelopePilot = nullptr;
    if (penelopeMech) {
        if (auto* body = static_cast<components::PhysicsComponent*>(penelopeMech->GetComponent00()))
            body->SetBodyEnabled(true);
        penelopePilot = penelopeMech->FindDescendant(kPart_PenelopePilot);
        if (penelopePilot) {
            for (uint32_t id : {kComp_PilotA, kComp_PilotB}) {
                if (entity::EntityComponent* component = penelopePilot->FindComponentById(id))
                    component->SetOption(false);
            }
        }
    }
    auto* newPenelope = new BvpPenelope(this, reinterpret_cast<WorldObject*>(penelopeMech),
                                        reinterpret_cast<WorldObject*>(penelopePilot), HiddenVictim(penelopeTwin));
    newPenelope->power = 0.0f;
    newPenelope->stateTimer = 0.0f;
    newPenelope->dodged = false;
    ape::StrCopy(newPenelope->actorPrefixA, "BlackKnight");
    ape::StrCopy(newPenelope->actorPrefixB, "Penelope");
    newPenelope->nonLethal = true;
    penelope = newPenelope;

    PlaceAtPoint(bentley, kPoint_BentleyStart);
    PlaceAtPoint(penelope, kPoint_PenelopeStart);
    bentley->opponent = penelope;
    penelope->opponent = bentley;
    newBentley->Start();
    newPenelope->Start();
    penelope->FaceOpponent();
    bentley->FaceOpponent();

    // The player character becomes the fight's character and watches from
    // the side (without targeting or body, with an extra reference).
    SlyGame* world = GetGame();
    entity::Entity* player = world->PlayerCharacter();
    if (player && player->HasTypeBit(3)) {
        if (entity::EntityDef* fightDef = entity::FindEntityDef(kDef_PlayerFight))
            static_cast<entity::Character*>(player)->SwapCharacter(fightDef, false);
        // NOTE: the console requests the screen named by the string at
        // 0x00ADF374 (not readable in the reference); taken as empty here.
        hud::RequestScreen(false, "");
        hud::UpdateMeterB();
        player->SetActive(true);
    }
    if ((player = world->PlayerCharacter()) != nullptr) {
        if (entity::EntityComponent* targeting = entity::EntityTargeting(player))
            targeting->SetOption(false);
        player->AddRef();
        player->SetActive(true);
        if (auto* anim = static_cast<components::AnimComponent*>(player->GetCharacterComponent()))
            anim->PlayAnim(1.0f, 0.25f, 0.0f, 0.0f, kClip_PlayerWatch, 0, true, -1);
        ape::Matrix34 stand = player->transform;
        stand.translation = {centre.x, centre.y, centre.z, stand.translation.pad};
        if (ape::world::ApeObj* point = penguin::FindPoint(kPoint_PlayerStand))
            stand = point->GetWorld();
        player->SetTransform(stand);
        if (auto* body = static_cast<components::PhysicsComponent*>(player->GetComponent00()))
            body->SetBodyEnabled(false);
    }

    // Health meters: Bentley's victim gets a meter of its own, Penelope's
    // takes meter A.
    auto victimOf = [](const BvpFighter* fighter) {
        entity::Entity* victim = AsBattleEntity(fighter->victim);
        return victim && victim->HasTypeBit(1) ? victim : nullptr;
    };
    if (bentley->actor && AsBattleEntity(bentley->actor)->HasTypeBit(1)) {
        hud::AddMeterFor(victimOf(bentley), kMeter_Bentley);
        hud::SnapMeterOf(victimOf(bentley));
        hud::SetSecondFillOf(victimOf(bentley), 1.0f);
    }
    if (penelope->actor && AsBattleEntity(penelope->actor)->HasTypeBit(1)) {
        hud::SetContext(nullptr, 0);
        hud::UpdateMeterA();
        hud::SetContextByString(AsBattleEntity(penelope->victim), "Knight");
        hud::SnapMeterA();
    }

    // A fixed camera where the game camera is, alone on the stack.
    camera = world->camera;
    if (camera) {
        camera->ResetObjectTransform();
        camera->RestartBlend(-1.0f);
        camera->resetTimer = kCameraResetTime;
        auto* mode = new camera::FixedCameraMode(camera, camera->transform, g_bvpCamFOV, nullptr);
        mode->dofIterations = 1;
        battleCamera = mode;
        camera->ResetObjectTransform();
        while (camera::CameraMode* top = camera->TopMode())
            camera->RemoveMode(-1.0f, top);
        camera->PushMode(-1.0f, battleCamera, false);
    }

    stopped = false;
    for (uint32_t name : {kEntity_WatcherA, kEntity_WatcherB}) {
        // The watchers are trigger volumes: enabled, with Bentley entered
        // into them straight away.
        if (entity::Entity* watcher = entity::FindEntity(name)) {
            auto* trigger = static_cast<objects::TriggerBase*>(watcher);
            trigger->SetEnabled(true);
            trigger->OnEnter(AsBattleEntity(bentley->actor));
        }
    }
    for (EnemySlot& slot : enemies) {
        entity::Entity* enemy = AsBattleEntity(slot.actor);
        enemy->Release(false);
        if (enemy->flags & entity::kEnt_Alive)
            enemy->Release(true);
    }
    enemies.clear();

    SetDefaultCamera(true);
    SetState(0, kPhase_Fight);
}

namespace {
entity::Entity* AsBattleEntity(WorldObject* object) { return reinterpret_cast<entity::Entity*>(object); }

constexpr uint32_t kScript_FightStart = 0x0102C4E7u;
constexpr uint32_t kScript_DodgeReady = ape::NameHash("ShowDodge");
constexpr uint32_t kScript_SuperReady = ape::NameHash("ShowSuper");
constexpr uint32_t kScript_SuperLost = ape::NameHash("HideSuper");
constexpr uint32_t kScript_DodgeLost = ape::NameHash("HideDodge");
constexpr uint32_t kScript_HockeyStart = 0xE2FFC9CAu;
constexpr uint32_t kScript_HockeyEnd = 0xD5C6317Au;
constexpr uint32_t kScript_HockeyFailed = 0x25B8CAF8u;
constexpr uint32_t kCmd_Attack = ape::NameHash("Attack");  // AI script command "Attack"
constexpr uint32_t kClip_HockeyCamera = 0xE2E56CB8u;
constexpr uint32_t kButtonHockey = 0x20u;
// Fighter states the hockey fight switches to.
constexpr int kFighter_HockeyFight = 9;
constexpr int kPenelope_HockeyWon = 10;
constexpr int kBentley_HockeyLost = 11;
constexpr int kBattle_Won = 3;

} // namespace

// @func 0x003B2718 BvpBattle::HandleFight
// Enter: the fight's start script. Update: keeps ChaseDistMax above
// ChaseDistMin, swaps the fighters' actors when the ControlPenelope tuning
// changes, plays the power lines, runs the fighters, ends the battle when
// Bentley's victim is gone or dead, sends idle enemies at Bentley, blends
// the camera parameters and frames both fighters from behind Bentley.
bool BvpBattle::HandleFight(const Message& message)
{
    if (message.type == kMsg_Enter) {
        StartObjectScript(kScript_FightStart, nullptr, 0, true);
        return true;
    }
    if (message.type != kMsg_Update || stopped)
        return true;
    const float dt = message.dt;

    if (float(g_bvpChaseDistMin) >= float(g_bvpChaseDistMax))
        g_bvpChaseDistMax.SetFloat(float(g_bvpChaseDistMin) + 1.0f);

    // The player switched sides: the fighters trade actors and prefixes.
    const bool controlTuning = bool(g_bvpControlPenelope);
    if (controlTuning != controlPenelope) {
        controlPenelope = controlTuning;
        std::swap(bentley->actor, penelope->actor);
        std::swap(bentley->partnerActor, penelope->partnerActor);
        bentley->opponent = penelope;
        penelope->opponent = bentley;
        char prefix[0x20];
        ape::StrCopy(prefix, bentley->actorPrefixA);
        ape::StrCopy(bentley->actorPrefixA, penelope->actorPrefixA);
        ape::StrCopy(penelope->actorPrefixA, prefix);
        ape::StrCopy(prefix, bentley->actorPrefixB);
        ape::StrCopy(bentley->actorPrefixB, penelope->actorPrefixB);
        ape::StrCopy(penelope->actorPrefixB, prefix);
    }

    // Lines for gaining the dodge / super move power (and losing the latter).
    if (bentley->power >= float(g_bvpBentleyDodgePowerCost) && !dodgeHintShown) {
        StartObjectScript(kScript_DodgeReady, nullptr, 0, true);
        dodgeHintShown = true;
    }
    const bool superReady = bentley->power >= float(g_bvpBentleySuperMovePowerCost);
    if (superReady && !superHintShown) {
        StartObjectScript(kScript_SuperReady, nullptr, 0, true);
        superHintShown = true;
    } else if (!superReady && superHintShown) {
        StartObjectScript(kScript_SuperLost, nullptr, 0, true);
        superHintShown = false;
    }

    if (bentley)
        bentley->Update(dt);
    if (penelope && bool(g_bvpEnablePenelope) && !bool(g_bvpControlPenelope))
        penelope->Update(dt);

    auto* victim = static_cast<entity::ScriptedEntity*>(AsBattleEntity(bentley->victim));
    if (!victim->IsAlive() || victim->IsDead()) {
        GameEvent event;
        InitEvent0E(event, reinterpret_cast<uintptr_t>(this));
        GetGame()->RecordEvent(0, event);
        stopped = true;
        return true;
    }

    // Enemies: the gone ones are released, the others told once to attack
    // Bentley's actor when their AI is running.
    const uint32_t bentleyName = ape::HashNameNoCase(AsBattleEntity(bentley->actor)->GetDebugName());
    for (size_t i = 0; i < enemies.size();) {
        EnemySlot& slot = enemies[i];
        entity::Entity* enemy = AsBattleEntity(slot.actor);
        if (!enemy->IsAlive()) {
            enemy->Release(false);
            slot = enemies.back();
            enemies.pop_back();
            continue;
        }
        if (!slot.commanded) {
            auto* ai = static_cast<levels::ai::AIController*>(enemy->listener);
            if (ai && ai->state != 0) {
                ai->OnScriptCommand(kCmd_Attack, 0, bentleyName, 0.0f);
                slot.commanded = true;
            }
        }
        ++i;
    }

    for (FloatTween& param : cameraParams)
        param.Update(dt);

    // Framing: the parameters blend from their near to their far values with
    // the fighters' distance across the arena.
    const ape::Matrix34 bentleyFrame = EntityTransform(bentley->actor);
    const ape::Vec3 from = bentleyFrame.translation;
    const ape::Vec3 to = EntityPosition(penelope->actor);
    const float baseY = centre.y;
    const ape::Vec3 offset{to.x - from.x, baseY - baseY, to.z - from.z, 0.0f};
    const float distance = std::sqrt(offset.y * offset.y + offset.x * offset.x + offset.z * offset.z);
    float length = distance;
    if (int32_t(g_bvpCamMode) == 1) {
        // NOTE: the console then normalises with the length of Bentley's z axis.
        const ape::Vec3& z = bentleyFrame.zAxis;
        length = std::sqrt(z.x * z.x + z.y * z.y + z.z * z.z);
    }
    const float inv = 1.0f / length;
    const ape::Vec3 dir{offset.x * inv, offset.y * inv, offset.z * inv, 0.0f};
    const float span = float(g_bvpBattlefieldRadius) * 2.0f;
    float t = distance / span;
    // NOTE: as on the console, a value past 1 becomes the span and a
    // negative one the radius.
    if (1.0f - t < 0.0f)
        t = span;
    if (t < 0.0f)
        t = float(g_bvpBattlefieldRadius);
    auto blend = [t](const FloatTween& near, const FloatTween& far) { return t * far.value + (1.0f - t) * near.value; };
    const float height = blend(cameraParams[0], cameraParams[1]);
    const float back = blend(cameraParams[2], cameraParams[3]);
    const float focusHeight = blend(cameraParams[4], cameraParams[5]);
    const float focusAhead = blend(cameraParams[6], cameraParams[7]);

    const ape::Vec3 eye{from.x - dir.x * back, baseY - dir.y * back + height, from.z - dir.z * back, 0.0f};
    const ape::Vec3 focus{from.x + dir.x * focusAhead, baseY + dir.y * focusAhead + focusHeight,
                          from.z + dir.z * focusAhead, 0.0f};
    ape::Vec3 forward{focus.x - eye.x, focus.y - eye.y, focus.z - eye.z, 0.0f};
    const float invForward = 1.0f / std::sqrt(forward.x * forward.x + forward.y * forward.y + forward.z * forward.z);
    forward = {forward.x * invForward, forward.y * invForward, forward.z * invForward, 0.0f};
    // NOTE: the console's up vector is the global axis 0x01164B60 (+y).
    const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
    ape::Matrix34 view;
    ape::Matrix34FromTranslation(view, {0.0f, 0.0f, 0.0f, 0.0f});
    view.zAxis = forward;
    view.xAxis = {up.y * forward.z - up.z * forward.y, up.z * forward.x - up.x * forward.z,
                  up.x * forward.y - up.y * forward.x, 0.0f};
    view.yAxis = {forward.y * view.xAxis.z - forward.z * view.xAxis.y,
                  forward.z * view.xAxis.x - forward.x * view.xAxis.z,
                  forward.x * view.xAxis.y - forward.y * view.xAxis.x, 0.0f};
    ape::Matrix34NormalizeAxes(view);
    view.translation = {eye.x, eye.y, eye.z, view.translation.pad};
    battleCamera->transform.xAxis = {view.xAxis.x, view.xAxis.y, view.xAxis.z, battleCamera->transform.xAxis.pad};
    battleCamera->transform.yAxis = {view.yAxis.x, view.yAxis.y, view.yAxis.z, battleCamera->transform.yAxis.pad};
    battleCamera->transform.zAxis = {view.zAxis.x, view.zAxis.y, view.zAxis.z, battleCamera->transform.zAxis.pad};
    battleCamera->transform.translation = {eye.x, eye.y, eye.z, battleCamera->transform.translation.pad};
    battleCamera->fov = cameraParams[8].value;
    return true;
}

// @func 0x003B1E88 BvpBattle::HandleHockeyFight
// Enter: the default camera at once, the hint flags dropped (with their
// lines), both fighters to their hockey fight state at their marks, every
// enemy removed and the camera's hockey clip. Update: counts the presses of
// the button, runs the fighters and, once both clips are done, hands the
// camera back; enough presses win the battle, too few cost Bentley damage
// and return to the fight. Exit: the end script.
bool BvpBattle::HandleHockeyFight(const Message& message)
{
    if (message.type == kMsg_Exit) {
        StartObjectScript(kScript_HockeyEnd, nullptr, 0, true);
        return true;
    }
    if (message.type == kMsg_Enter) {
        SetDefaultCamera(true);
        if (dodgeHintShown) {
            StartObjectScript(kScript_DodgeLost, nullptr, 0, true);
            dodgeHintShown = false;
        }
        if (superHintShown) {
            StartObjectScript(kScript_SuperLost, nullptr, 0, true);
            superHintShown = false;
        }
        StartObjectScript(kScript_HockeyStart, nullptr, 0, true);
        auto placeAt = [](BvpFighter* fighter, ape::world::ApeObj* mark) {
            fighter->SetState(0, kFighter_HockeyFight);
            if (mark) {
                entity::Entity* actor = AsBattleEntity(fighter->actor);
                actor->SetTransform(mark->GetWorld());
                if (actor->object)
                    actor->object->MarkDirty();
            }
        };
        placeAt(bentley, bentleyHockeyPoint);
        placeAt(penelope, penelopeHockeyPoint);
        for (EnemySlot& slot : enemies) {
            entity::Entity* enemy = AsBattleEntity(slot.actor);
            enemy->Release(false);
            if (enemy->IsAlive())
                enemy->Release(true);
        }
        enemies.clear();
        camera->SetActiveVisual(true);
        camera->flags |= 0x2000u | 0x4000u | 0x8000u;
        camera->PlayClipByHash(1.0f, 0.25f, 0.0f, kClip_HockeyCamera, 0, false);
        return true;
    }
    if (message.type != kMsg_Update)
        return true;

    const float dt = message.dt;
    const AppPlayer& pad = GetAppRuntime().players[GetGame()->players[0].padIndex % kLocalPlayerCount];
    if (pad.inputFlags & pad.inputMask & kButtonHockey)
        ++hockeyPresses;
    bentley->Update(dt);
    penelope->Update(dt);

    for (BvpFighter* fighter : {bentley, penelope}) {
        auto* anim = static_cast<components::AnimComponent*>(AsBattleEntity(fighter->actor)->GetCharacterComponent());
        if (!anim->IsDone(0, false))
            return true;
        fighter->clipDone = true;
    }

    const bool won = hockeyPresses >= int32_t(g_bvpHockeyFightSuccess1);
    // The camera leaves its clip without a blend of its own.
    const float blend = camera->animBlendTime;
    camera->animBlendTime = 0.5f;
    camera->flags &= ~0x2000u;
    camera->SetActiveVisual(false);
    camera->animBlendTime = blend;

    if (won) {
        hud::ResetHudElements(true);
        GameEvent event;
        InitEvent0D(event, reinterpret_cast<uintptr_t>(this));
        GetGame()->RecordEvent(0, event);
        SetState(0, kBattle_Won);
        return true;
    }
    StartObjectScript(kScript_HockeyFailed, nullptr, 0, true);
    bentley->DamageVictim(float(g_bvpPenHockeyAttackDamage));
    bentley->SetState(0, kBentley_HockeyLost);
    penelope->SetState(0, kPenelope_HockeyWon);
    SetDefaultCamera(true);
    SetState(0, kPhase_Fight);
    return true;
}

void BvpBattle::BlendCamera(const float targets[kCameraParamCount], float time, bool snap)
{
    for (int i = 0; i < kCameraParamCount; ++i) {
        FloatTween& param = cameraParams[i];
        param.easing = kEase_Cosine;
        param.from = param.value;
        param.to = targets[i];
        param.elapsed = 0.0f;
        param.SetDuration(time);
        if (snap)
            param.Update(time);
    }
}

// @func 0x003ACE58 BvpBattle::SetDefaultCamera
void BvpBattle::SetDefaultCamera(bool snap)
{
    if (cameraMode == kCamera_Default && !snap)
        return;
    const float targets[kCameraParamCount] = {
        g_bvpCamDefaultCamDistAbovePlayerMin, g_bvpCamDefaultCamDistAbovePlayerMax,
        g_bvpCamDefaultCamDistFromPlayerMin,  g_bvpCamDefaultCamDistFromPlayerMax,
        g_bvpCamDefaultCamFocalDistAboveMin,  g_bvpCamDefaultCamFocalDistAboveMax,
        g_bvpCamDefaultCamFocalDistMin,       g_bvpCamDefaultCamFocalDistMax,
        g_bvpCamFOV,
    };
    BlendCamera(targets, g_bvpCamDefaultTransitionTime, snap);
    cameraMode = kCamera_Default;
}

// @func 0x003ACFDC BvpBattle::SetSuperCamera
void BvpBattle::SetSuperCamera(bool snap)
{
    if (cameraMode == kCamera_Super && !snap)
        return;
    const float targets[kCameraParamCount] = {
        g_bvpCamSuperCamDistAbovePlayerMin, g_bvpCamSuperCamDistAbovePlayerMax,
        g_bvpCamSuperCamDistFromPlayerMin,  g_bvpCamSuperCamDistFromPlayerMax,
        g_bvpCamSuperCamFocalDistAboveMin,  g_bvpCamSuperCamFocalDistAboveMax,
        g_bvpCamSuperCamFocalDistMin,       g_bvpCamSuperCamFocalDistMax,
        g_bvpCamFOVSuper,
    };
    BlendCamera(targets, g_bvpCamSuperTransitionTime, snap);
    cameraMode = kCamera_Super;
}

// ---------------------------------------------------------------------------
// BvpFighter
// ---------------------------------------------------------------------------

// @func 0x003AABBC BvpFighter::BvpFighter
BvpFighter::BvpFighter(BvpBattle* battleIn, WorldObject* actorIn, WorldObject* partnerIn,
                       WorldObject* victimIn)
    : StateMachine(1), battle(battleIn), actor(actorIn), partnerActor(partnerIn), victim(victimIn)
{
    if (actor != nullptr)
        EntityAddRef(actor);
    if (partnerActor != nullptr)
        EntityAddRef(partnerActor);
    if (victim != nullptr)
        EntityAddRef(victim);
}

// @func 0x003AAD78 BvpFighter::~BvpFighter
// @func 0x003AAEF0 BvpFighter::~BvpFighter (deleting)
BvpFighter::~BvpFighter()
{
    // Give the actors back: release, and remove those still in the world.
    WorldObject* const actors[3] = {actor, partnerActor, victim};
    for (WorldObject* entity : actors) {
        if (entity == nullptr)
            continue;
        EntityRelease(entity, false);
        if (EntityIsInWorld(entity))
            EntityRelease(entity, true);
    }
}

// @func 0x003AAF38 BvpFighter::OnMessage
bool BvpFighter::OnMessage(const Message& message)
{
    if (message.type == kMsg_Enter) {
        field_99 = false;
        field_98 = false;
        field_9D = false;
        progress = 0.0f;
        prevProgress = 0.0f;
        field_9E = false;
        field_A1 = true;
    }
    return true;
}

// @func 0x003AAF7C BvpFighter::UpdateExtra
void BvpFighter::UpdateExtra()
{
}

// @func 0x003AAF88 BvpFighter::DamageVictim
void BvpFighter::DamageVictim(float amount)
{
    if (victim == nullptr || !EntityIsInWorld(victim) || !EntityIsActor(victim))
        return;

    const float maxHealth = ActorMaxHealth(victim);
    const float floor = maxHealth * 0.05f;
    if (!nonLethal || floor <= ActorHealth(victim) - amount) {
        ActorDamage(victim, amount, 0);
        return;
    }
    healthCapped = true;
    ActorSetHealth(victim, std::max(0.0f, std::min(floor, maxHealth)));
}

// @func 0x003AB0B8 BvpFighter::PlayClips
bool BvpFighter::PlayClips(float speed, uint32_t clipA, uint32_t clipB, bool loop, bool force)
{
    if (currentClip == clipA && !force)
        return false;
    currentClip = clipA;
    clipDone = false;
    if (actor != nullptr)
        ActorPlayScriptClip(actor, clipA, speed, loop);
    if (partnerActor != nullptr)
        ActorPlayScriptClip(partnerActor, clipB, speed, loop);
    return true;
}

void BvpFighter::PlayMove(const char* move, float speed, bool loop, bool force)
{
    const uint32_t clipA = ClipHash(kClipFormatA, actorPrefixA, move);
    const uint32_t clipB = ClipHash(kClipFormatB, actorPrefixB, move);
    PlayClips(speed, clipA, clipB, loop, force);
}

// @func 0x003AB280 BvpFighter::PlayIdle
void BvpFighter::PlayIdle()
{
    PlayMove(kIdleMove, 1.0f, true, false);
}

// @func 0x003AB350 BvpFighter::PlayWalk
void BvpFighter::PlayWalk()
{
    // The dominant stick axis picks the direction and sets the speed.
    const float x = stick[0];
    const float y = stick[1];
    int direction;
    float amount;
    if (std::fabs(y) < std::fabs(x)) {
        direction = x >= 0.0f ? 1 : 0;
        amount = x;
    } else {
        direction = y < 0.0f ? 2 : 3;
        amount = y;
    }
    const float speed = std::fabs(amount);
    PlayMove(kWalkMoves[direction], speed, true, false);

    if (actor != nullptr)
        ActorSetClipSpeed(actor, speed);
    if (partnerActor != nullptr)
        ActorSetClipSpeed(partnerActor, speed);
}

// @func 0x003AB560 BvpFighter::PlayDodge
void BvpFighter::PlayDodge()
{
    const float x = stick[0];
    const float y = stick[1];
    int direction;
    if (std::fabs(x) <= std::fabs(y) || std::fabs(x) < g_bvpBentleyMoveThresholdDodge)
        direction = y < 0.0f ? 3 : 2;
    else
        direction = x < 0.0f ? 0 : 1;
    PlayMove(kDodgeMoves[direction], 1.0f, false, true);
}

// @func 0x003AB6A0 BvpFighter::PlayAttack
void BvpFighter::PlayAttack(uint32_t index)
{
    if (index > 2)
        index = 0;
    PlayMove(kAttackMoves[index], 1.0f, false, true);
}

// @func 0x003AB764 BvpFighter::PlaySuperAttack
void BvpFighter::PlaySuperAttack()
{
    PlayMove("SuperAttack_A", g_bvpBenSuperAttackSpeed, false, true);
}

// @func 0x003AB810 BvpFighter::PlayHitReact
void BvpFighter::PlayHitReact()
{
    if (hitReact == 3)
        hitReact = 0;
    PlayMove(kHitReactMoves[hitReact], 1.0f, false, true);
}

// @func 0x003AB8F0 BvpFighter::PlayHockeyFightShot
void BvpFighter::PlayHockeyFightShot()
{
    // Both actors use the cutscene clip format here.
    const uint32_t clipA = ClipHash(kHockeyFightFormat, actorPrefixA, "Shot_01");
    const uint32_t clipB = ClipHash(kHockeyFightFormat, actorPrefixB, "Shot_01");
    PlayClips(1.0f, clipA, clipB, false, true);
}

// @func 0x003AB9B8 BvpFighter::PlayHockeyFightSuccess
void BvpFighter::PlayHockeyFightSuccess()
{
    PlayMove("HockeyFight_Success", 1.0f, false, true);
}

// @func 0x003ABA70 BvpFighter::PlayHockeyFightFailure
void BvpFighter::PlayHockeyFightFailure()
{
    PlayMove("HockeyFight_Failure", 1.0f, false, true);
}

// @func 0x003ABB20 BvpFighter::UpdateClipDone
void BvpFighter::UpdateClipDone()
{
    if (ActorClipFinished(actor))
        clipDone = true;
}

// @func 0x003ABD78 BvpFighter::DistanceToOpponent
float BvpFighter::DistanceToOpponent() const
{
    const ape::Vec3 from = EntityPosition(actor);
    const ape::Vec3 to = EntityPosition(opponent->actor);
    const float distanceSq = DistanceSq(to, from);
    return distanceSq != 0.0f ? std::sqrt(distanceSq) : 0.0f;
}

// @func 0x003ABE24 BvpFighter::ClipProgress
float BvpFighter::ClipProgress() const
{
    return EntityAnimTime(actor) / EntityAnimLength(actor);
}

// @func 0x003ABE88 BvpFighter::VictimHealthFraction
float BvpFighter::VictimHealthFraction() const
{
    if (victim != nullptr && EntityIsActor(victim))
        return ActorHealth(victim) / ActorMaxHealth(victim);
    return 1.0f;
}

// @func 0x003ABECC BvpFighter::DamageNearbyEnemies
void BvpFighter::DamageNearbyEnemies(float radiusSq)
{
    const ape::Vec3 centre = EntityPosition(actor);
    for (const BvpBattle::EnemySlot& slot : battle->enemies) {
        WorldObject* enemy = slot.actor;
        if (ActorIsDying(enemy) || !EntityIsInWorld(enemy) || !ActorControllerReady(enemy))
            continue;
        if (DistanceSq(EntityPosition(enemy), centre) <= radiusSq)
            ActorDamage(enemy, ActorMaxHealth(enemy), 0);
    }
}

// @func 0x003AC070 BvpFighter::CanHit
bool BvpFighter::CanHit(float range, float maxAngleDeg, const ape::Vec3& point) const
{
    const ape::Vec3 position = EntityPosition(actor);
    const float reachTotal = range + opponent->reach;
    if (DistanceSq(point, position) > reachTotal * reachTotal)
        return false;

    const ape::Vec3 target = EntityPosition(opponent->actor);
    ape::Vec3 direction = kDefaultDirection;
    const float dx = target.x - position.x;
    const float dy = target.y - position.y;
    const float dz = target.z - position.z;
    if (dx != 0.0f || dy != 0.0f || dz != 0.0f) {
        const float inv = 1.0f / std::sqrt(dx * dx + dy * dy + dz * dz);
        direction = {dx * inv, dy * inv, dz * inv, 0.0f};
    }
    const ape::Vec3 forward = EntityForward(actor);
    const float cosAngle =
        ape::Clamp(direction.x * forward.x + direction.y * forward.y + direction.z * forward.z,
                   -1.0f, 1.0f);
    return std::acos(cosAngle) * kRadToDeg <= maxAngleDeg;
}

// @func 0x003AC244 BvpFighter::CanHitOpponent
bool BvpFighter::CanHitOpponent(float range, float maxAngleDeg) const
{
    return CanHit(range, maxAngleDeg, EntityPosition(opponent->actor));
}

namespace {
// Upright frame at `position` whose z axis is `forward` (in the floor plane).
ape::Matrix34 FloorFrame(const ape::Vec3& forward, const ape::Vec3& position)
{
    const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
    ape::Vec3 side = {up.y * forward.z - up.z * forward.y, up.z * forward.x - up.x * forward.z,
                      up.x * forward.y - up.y * forward.x, 0.0f};
    const float inv = 1.0f / std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
    side = {side.x * inv, side.y * inv, side.z * inv, 0.0f};
    ape::Matrix34 frame;
    frame.xAxis = side;
    frame.yAxis = up;
    frame.zAxis = forward;
    frame.translation = position;
    return frame;
}

// `v` without its height, normalised (unchanged when zero).
ape::Vec3 FlatDirection(const ape::Vec3& v)
{
    ape::Vec3 flat = {v.x, 0.0f, v.z, 0.0f};
    if (flat.x != 0.0f || flat.z != 0.0f) {
        const float inv = 1.0f / std::sqrt(flat.x * flat.x + flat.z * flat.z);
        flat = {flat.x * inv, 0.0f, flat.z * inv, 0.0f};
    }
    return flat;
}

// The actor's frame with a new position (an out-of-line helper taking the
// fighter on the console).
// @func 0x0077ADF8 MoveActorTo
void MoveActorTo(WorldObject* actor, const ape::Vec3& position)
{
    ape::Matrix34 frame;
    ape::Matrix34FromRotationTranslation(frame, EntityTransform(actor), position);
    EntityMoveTo(actor, frame);
}

// The actor's world position (an out-of-line helper taking the fighter on the
// console; it copies the actor's translation).
// The actor's world frame (an out-of-line helper taking the fighter on the
// console; it copies the actor's matrix).
// @func 0x0077AD88 ActorFrame
ape::Matrix34 ActorFrame(const WorldObject* actor)
{
    return EntityTransform(actor);
}

// @func 0x0077AEE0 ActorPosition
ape::Vec3 ActorPosition(const WorldObject* actor)
{
    return EntityPosition(actor);
}
} // namespace

// @func 0x003ABB98 BvpFighter::FaceOpponent
void BvpFighter::FaceOpponent()
{
    const ape::Vec3 position = EntityPosition(actor);
    const ape::Vec3 target = EntityPosition(opponent->actor);
    const ape::Vec3 forward = FlatDirection({target.x - position.x, 0.0f, target.z - position.z, 0.0f});
    ape::Matrix34 frame = FloorFrame(forward, position);
    ape::Matrix34NormalizeAxes(frame);
    frame.translation = position;
    EntityMoveTo(actor, frame);
}

// @func 0x003AC298 BvpFighter::KeepInArena
void BvpFighter::KeepInArena(float radius, const ape::Vec3& centre)
{
    const ape::Vec3 position = EntityPosition(actor);
    if (DistanceSq(position, centre) > radius * radius) {
        const ape::Vec3 out = FlatDirection({position.x - centre.x, 0.0f, position.z - centre.z, 0.0f});
        MoveActorTo(actor, {centre.x + out.x * radius, centre.y, centre.z + out.z * radius, 0.0f});
    }

    // The fighters never overlap: the actor is pushed out of the opponent's
    // reach.
    const ape::Vec3 at = EntityPosition(actor);
    const ape::Vec3 other = EntityPosition(opponent->actor);
    const float minDistance = reach + opponent->reach;
    const float dx = other.x - at.x;
    const float dz = other.z - at.z;
    const float distanceSq = dx * dx + dz * dz;
    if (distanceSq < minDistance * minDistance) {
        const float inv = 1.0f / std::sqrt(distanceSq);
        // NOTE: the console puts the pushed actor at height 1.
        MoveActorTo(actor, {other.x - dx * inv * minDistance, 1.0f, other.z - dz * inv * minDistance, 0.0f});
    }
}

// @func 0x003AC560 BvpFighter::TurnToOpponent
void BvpFighter::TurnToOpponent(float /*dt*/, float blend)
{
    const ape::Matrix34 current = EntityTransform(actor);
    const ape::Vec3 target = EntityPosition(opponent->actor);
    ape::Vec3 forward = {target.x - current.translation.x, 0.0f, target.z - current.translation.z, 0.0f};
    if (forward.x != 0.0f || forward.z != 0.0f) {
        const float inv = 1.0f / std::sqrt(forward.x * forward.x + forward.z * forward.z);
        forward = {forward.x * inv, 0.0f, forward.z * inv, 0.0f};
    }
    ape::Matrix34 wanted = FloorFrame(forward, current.translation);
    ape::Matrix34NormalizeAxes(wanted);

    const float t = std::clamp(blend, 0.0f, 1.0f);
    ape::Quat from;
    ape::Quat to;
    ape::QuatFromMatrix34(from, current);
    ape::QuatFromMatrix34(to, wanted);
    ape::Quat turned;
    ape::QuatSlerp(turned, from, to, t);
    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, turned, current.translation);
    ape::Matrix34NormalizeAxes(frame);
    frame.translation = current.translation;
    if (!ape::Matrix34RotationEqual(1e-5f, frame, current))
        EntityMoveTo(actor, frame);
}

// @func 0x003AC8C0 BvpFighter::TurnTowards
void BvpFighter::TurnTowards(const ape::Vec3& direction, float blend)
{
    const ape::Matrix34 current = EntityTransform(actor);
    const ape::Matrix34 wanted = FloorFrame(FlatDirection(direction), current.translation);
    const float t = std::clamp(blend, 0.0f, 1.0f);
    ape::Quat from;
    ape::Quat to;
    ape::QuatFromMatrix34(from, current);
    ape::QuatFromMatrix34(to, wanted);
    ape::Quat turned;
    ape::QuatSlerp(turned, from, to, t);
    ape::Matrix34 frame;
    ape::Matrix34FromQuat(frame, turned, current.translation);
    ape::Matrix34NormalizeAxes(frame);
    frame.translation = current.translation;
    EntityMoveTo(actor, frame);
}

// @func 0x003ACB90 BvpFighter::ApplyRootMotion
void BvpFighter::ApplyRootMotion(float dt, float scale)
{
    const ape::Matrix34 delta = EntityRootMotion(actor, dt);
    const ape::Vec3 step = {delta.translation.x * scale, delta.translation.y * scale,
                            delta.translation.z * scale, 0.0f};
    ape::Matrix34 frame = EntityTransform(actor);
    frame.translation.x += frame.xAxis.x * step.x + frame.yAxis.x * step.y + frame.zAxis.x * step.z;
    frame.translation.y += frame.xAxis.y * step.x + frame.yAxis.y * step.y + frame.zAxis.y * step.z;
    frame.translation.z += frame.xAxis.z * step.x + frame.yAxis.z * step.y + frame.zAxis.z * step.z;
    reinterpret_cast<entity::Entity*>(actor)->SetTransform(frame);
}

// ---------------------------------------------------------------------------
// BvpBentley
// ---------------------------------------------------------------------------

// @func 0x003ACDCC BvpBentley::~BvpBentley
// @func 0x003ACDF8 BvpBentley::~BvpBentley (deleting)
BvpBentley::~BvpBentley() = default;

// @func 0x003AD168 BvpBentley::HasSuperMovePower
bool BvpBentley::HasSuperMovePower()
{
    if (!superPressed)
        return false;
    if (power >= g_bvpBentleySuperMovePowerCost)
        return true;
    ShowButtonHint(kHintNoSuperPower);
    return false;
}

// @func 0x003AD1EC BvpBentley::HasDodgePower
bool BvpBentley::HasDodgePower()
{
    if (!dodgePressed)
        return false;
    if (power >= g_bvpBentleyDodgePowerCost)
        return true;
    ShowButtonHint(kHintNoDodgePower);
    return false;
}

// @func 0x003AE86C BvpBentley::Start
void BvpBentley::Start()
{
    SetState(0, 1);
}

// @func 0x003AE8B0 BvpBentley::TakeHit
bool BvpBentley::TakeHit(float time, bool heavy, int32_t react)
{
    const int state = GetState(0);
    if (state == 7)
        return false;
    if (state == 3) {
        // Late in a dodge Bentley cannot be hit.
        const float progress = EntityAnimTime(actor) / EntityAnimLength(actor);
        if (g_bvpBentleyDodgeInvulMin <= progress && g_bvpBentleyDodgeInvulMax <= progress)
            return false;
    }
    reactTime = time;
    heavyHit = heavy;
    SetState(0, 8);
    hitReact = react;
    return true;
}

// @func 0x003AEA18 BvpBentley::ChooseMove
void BvpBentley::ChooseMove()
{
    if (stick[0] * stick[0] + stick[1] * stick[1] == 0.0f)
        SetState(0, 1);
    else
        SetState(0, 2);
}

// @func 0x003AEAAC BvpBentley::ReadInput
void BvpBentley::ReadInput()
{
    const int pad = PlayerPadIndex(0);
    dodgePressed = PadPressed(pad, kButtonDodge);
    field_9B = PadPressed(pad, kButton20);
    superPressed = PadPressed(pad, kButtonSuper);
    for (int axis = 0; axis < 4; ++axis)
        stick[axis] = PadAxis(pad, axis);
}

namespace {

constexpr uint32_t kScript_Dodge = ape::NameHash("BentleyDodge");
constexpr uint32_t kScript_SuperHit = 0x86049B32u;
// Hit scripts of the attacks: state + kScript_AttackHitBase (states 4-6).
constexpr uint32_t kScript_AttackHitBase = 0xCF9ECF69u;
constexpr uint32_t kScript_HeavyHit = 0xFAC1D657u;   // extra script of the third attack
constexpr float kAnyAngle = 360.0f;
constexpr float kTurnRateAfterAttack = 0.05f;
constexpr int32_t kCamMode_StickTurn = 2;

// Timing of one of Bentley's combo attacks, in fractions of its clip.
struct BentleyAttackTiming {
    float telegraph;     // the opponent is warned (may dodge) from here
    float window;        // the hit lands when the clip passes this
    float damage;        // handed to the opponent's TakeHit
    float inputStart;    // a press between start and end queues the next attack
    float inputEnd;
    float breakAt;       // a queued attack starts from here
};

BentleyAttackTiming AttackTiming(int state)
{
    switch (state) {
    case BvpBentley::kState_Attack1:
        return {g_bvpBenTelegraphAttack1, g_bvpBenWindowAttack1, g_bvpBenAttackDamage1,
                g_bvpBenInputStartAttack1, g_bvpBenInputEndAttack1, g_bvpBenBreakAttack1};
    case BvpBentley::kState_Attack2:
        return {g_bvpBenTelegraphAttack2, g_bvpBenWindowAttack2, g_bvpBenAttackDamage2,
                g_bvpBenInputStartAttack2, g_bvpBenInputEndAttack2, g_bvpBenBreakAttack2};
    default:   // the last attack of the combo cannot be chained
        return {g_bvpBenTelegraphAttack3, g_bvpBenWindowAttack3, g_bvpBenAttackDamage3, 0.0f, 1.0f, 1.0f};
    }
}

ape::ApeRefCounted* ActorScriptObject(WorldObject* actor)
{
    return components::WorldObjectScriptRef(reinterpret_cast<entity::Entity*>(actor)->object);
}

// The opponent recovers from a heavy hit.
void ReleaseOpponent(BvpFighter* opponent)
{
    opponent->heavyHit = false;
    opponent->field_A0 = false;
}

} // namespace

// @func 0x003AD270 BvpBentley::OnMessage
// Bentley's fight states (updates only): the power regenerates (not during
// the super move) and is shown on the HUD meter; the turn rate approaches
// its target. Idle / walk wait for a dodge (power), an attack or the super
// move (power). The dodge plays its clip and can be chained after
// DodgeCutoff. The three combo attacks warn the opponent at the telegraph
// point, hit it once when the clip passes the window (damage radius and
// angle), queue the next attack from presses inside the input window and
// start it at the break point; the super move hits within the super radius
// and switches the camera to the super framing and back. Hit reacts, the
// hockey fight shot / success / failure clips. Every update ends with the
// root motion (scaled by the state's move scale), the turn towards the
// opponent (or the right stick in camera mode 2), staying inside the arena
// and killing the battle's enemies Bentley runs into.
bool BvpBentley::OnMessage(const Message& message)
{
    if (!BvpFighter::OnMessage(message))
        return false;
    reach = g_bvpBentleyCollisionRadius;
    if (message.type != kMsg_Update)
        return true;
    const float dt = message.dt;
    ReadInput();

    // Power and turning.
    const int entryState = GetState(0);
    if (entryState != kState_SuperAttack)
        power += dt * g_bvpBentleyPowerRegen;
    power = ape::Clamp(power, 0.0f, 1.0f);
    auto* victimEntity = reinterpret_cast<entity::Entity*>(victim);
    hud::SetSecondFillOf(victimEntity && victimEntity->HasTypeBit(1) ? victimEntity : nullptr, power);
    turnRate.Update(dt);
    if (turnRate.rate != g_bvpBentleyTurnSpeedDelta)
        turnRate.rate = g_bvpBentleyTurnSpeedDelta;

    // Leaves for another state; the update runs again in it.
    auto go = [this](int state) {
        SetState(0, state);
        return false;
    };
    // The idle / walk choices; true when a new state was entered.
    auto chooseAction = [this]() {
        if (HasDodgePower())
            return SetState(0, kState_Dodge), true;
        if (field_9B)
            return SetState(0, kState_Attack1), true;
        if (HasSuperMovePower())
            return SetState(0, kState_SuperAttack), true;
        return false;
    };
    auto finishAction = [this]() {
        ChooseMove();
        return false;
    };

    float moveScale = 1.0f;
    const int state = GetState(0);
    switch (state) {
    case kState_Idle:
        if (FramesInState(0) == 0)
            PlayIdle();
        if (chooseAction())
            return false;
        if (stick[0] * stick[0] + stick[1] * stick[1] != 0.0f)
            return go(kState_Walk);
        break;

    case kState_Walk:
        if (stick[0] * stick[0] + stick[1] * stick[1] == 0.0f)
            return go(kState_Idle);
        PlayWalk();
        if (chooseAction())
            return false;
        moveScale = g_bvpBentleyMoveScale;
        break;

    case kState_Dodge:
        if (FramesInState(0) == 0) {
            PlayDodge();
            StartObjectScript(kScript_Dodge, nullptr, 0, true);
            power -= g_bvpBentleyDodgePowerCost;
        }
        progress = ClipProgress();
        if (progress >= g_bvpBentleyDodgeCutoff && chooseAction())
            return false;
        UpdateClipDone();
        if (clipDone)
            return finishAction();
        break;

    case kState_Attack1:
    case kState_Attack2:
    case kState_Attack3: {
        if (FramesInState(0) == 0)
            PlayAttack(uint32_t(state - kState_Attack1));
        if (HasSuperMovePower()) {
            opponent->field_A0 = true;
            return go(kState_SuperAttack);
        }
        prevProgress = progress;
        progress = ClipProgress();
        const float previous = prevProgress;
        const float current = progress;
        const BentleyAttackTiming timing = AttackTiming(state);
        if (current >= timing.telegraph && current < timing.window &&
            CanHitOpponent(g_bvpBentleyTelegraphRadius, kAnyAngle))
            opponent->UpdateExtra();
        if (previous <= timing.window && current >= timing.window && !field_9D &&
            CanHit(g_bvpBentleyDamageRadius, g_bvpBentleyDamageAngle, EntityPosition(opponent->actor))) {
            if (opponent->TakeHit(timing.damage, true, state - kState_Attack1)) {
                StartObjectScript(uint32_t(state) + kScript_AttackHitBase, ActorScriptObject(actor), 0, true);
                if (GetState(0) == kState_Attack3)
                    StartObjectScript(kScript_HeavyHit, nullptr, 0, true);
            }
            field_9D = true;
        }
        if (field_9B && !field_9E && state < kState_Attack3 && current >= timing.inputStart &&
            current <= timing.inputEnd)
            field_9E = true;
        if (field_9E && current >= timing.breakAt)
            field_99 = true;
        if (field_99) {
            // The queued attack follows (after the last one: idle).
            if (field_9D)
                FaceOpponent();
            if (state == kState_Attack3) {
                ReleaseOpponent(opponent);
                return go(kState_Idle);
            }
            SetState(0, state + 1);
            if (!field_9D)
                field_A1 = false;
            return false;
        }
        if (ActorClipFinished(actor)) {
            clipDone = true;
            ReleaseOpponent(opponent);
            turnRate.current = kTurnRateAfterAttack;
            return finishAction();
        }
        if (state == kState_Attack3 && current >= g_bvpBenRecoveryAttack3)
            ReleaseOpponent(opponent);
        moveScale = state == kState_Attack1   ? g_bvpBenLAttack1MoveScale
                  : state == kState_Attack2   ? g_bvpBenLAttack2MoveScale
                                              : g_bvpBenHAttack1MoveScale;
        break;
    }

    case kState_SuperAttack: {
        if (FramesInState(0) == 0) {
            const ape::Vec3 at = EntityPosition(actor);
            MoveActorTo(actor, {at.x, 0.0f, at.z, 0.0f});
            PlaySuperAttack();
            power -= g_bvpBentleySuperMovePowerCost;
        }
        prevProgress = progress;
        progress = ClipProgress();
        const float previous = prevProgress;
        const float current = progress;
        const float window = g_bvpBenWindowSuperAttack1;
        if (previous <= window && current >= window && !field_9D &&
            CanHit(g_bvpBentleyDamageRadiusSuper, kAnyAngle, EntityPosition(opponent->actor)) &&
            opponent->TakeHit(g_bvpBenSuperAttackDamage1, true, 2)) {
            StartObjectScript(kScript_SuperHit, ActorScriptObject(actor), 0, true);
            field_9D = true;
        }
        const float cameraIn = g_bvpCamSuperAnimTransitionInAlpha;
        if (previous <= cameraIn && current >= cameraIn && !field_9D)
            battle->SetSuperCamera(false);
        else if (previous >= g_bvpCamSuperAnimTransitionOutAlpha)
            battle->SetDefaultCamera(false);
        const float recovery = g_bvpBenRecoverySuperAttack;
        if (previous <= recovery && current >= recovery)
            ReleaseOpponent(opponent);
        if (ActorClipFinished(actor)) {
            clipDone = true;
            ChooseMove();
            ReleaseOpponent(opponent);
            return false;
        }
        break;
    }

    case kState_HitReact:
        if (FramesInState(0) == 0) {
            const ape::Vec3 at = EntityPosition(actor);
            MoveActorTo(actor, {at.x, 0.0f, at.z, 0.0f});
            PlayHitReact();
            if (g_bvpEnableBentleyDmg)
                DamageVictim(reactTime);
        }
        if (ActorClipFinished(actor)) {
            clipDone = true;
            if (!heavyHit)
                return finishAction();
        }
        break;

    case kState_HockeyShot:
        if (FramesInState(0) == 0)
            PlayHockeyFightShot();
        break;

    case kState_HockeySuccess:
    case kState_HockeyFailure:
        if (FramesInState(0) == 0) {
            if (state == kState_HockeySuccess)
                PlayHockeyFightSuccess();
            else
                PlayHockeyFightFailure();
        }
        if (ActorClipFinished(actor)) {
            clipDone = true;
            return finishAction();
        }
        break;

    default:
        break;
    }

    // -- movement shared by every state ----------------------------------------
    ApplyRootMotion(dt, moveScale);
    if (int32_t(g_bvpCamMode) != kCamMode_StickTurn) {
        if (field_A1)
            TurnToOpponent(dt, turnRate.current);
    } else {
        const float turn = std::fabs(stick[2]);
        if (turn != 0.0f) {
            const ape::Matrix34 frame = ActorFrame(actor);
            const ape::Vec3 side = stick[2] < 0.0f ? frame.xAxis
                                                   : ape::Vec3{-frame.xAxis.x, -frame.xAxis.y, -frame.xAxis.z, 0.0f};
            TurnTowards(side, g_bvpBentleyTurnSpeed * turn);
        }
    }
    if (GetState(0) != kState_HockeyShot)
        KeepInArena(g_bvpBattlefieldRadius, battle->centre);
    DamageNearbyEnemies(g_bvpBentleyCollisionRadius);
    return true;
}

// ---------------------------------------------------------------------------
// BvpPenelope
// ---------------------------------------------------------------------------

// @func 0x003AEBC0 BvpPenelope::~BvpPenelope
// @func 0x003AEBEC BvpPenelope::~BvpPenelope (deleting)
BvpPenelope::~BvpPenelope() = default;

namespace {

constexpr uint32_t kScript_PenelopeTaunt = 0x0AF62CE4u;
// Hit scripts of Penelope's attacks: state + kScript_PenAttackHitBase (states 3-5).
constexpr uint32_t kScript_PenAttackHitBase = 0x63FC0E37u;
constexpr uint32_t kScript_PenSuperHit = 0x63FC0E3Cu;
constexpr uint32_t kScript_PenHeavyHit = 0x7EDD198Bu;   // extra script of the third attack
constexpr float kPenAnyRange = 999.0f;
constexpr float kPenSuperTurnSpeed = 100.0f;

// Timing of one of Penelope's combo attacks, in fractions of its clip. The last
// attack cannot be chained (input window 0..1, break at the end).
struct PenelopeAttackTiming {
    float window;
    float damage;
    float inputStart;
    float inputEnd;
    float breakAt;
};

PenelopeAttackTiming PenAttackTiming(int state)
{
    switch (state) {
    case BvpPenelope::kState_Attack1:
        return {g_bvpPenWindowAttack1, g_bvpPenAttackDamage1, g_bvpPenInputStartAttack1, g_bvpPenInputEndAttack1,
                g_bvpPenBreakAttack1};
    case BvpPenelope::kState_Attack2:
        return {g_bvpPenWindowAttack2, g_bvpPenAttackDamage2, g_bvpPenInputStartAttack2, g_bvpPenInputEndAttack2,
                g_bvpPenBreakAttack2};
    default:
        return {g_bvpPenWindowAttack3, g_bvpPenAttackDamage3, 0.0f, 1.0f, 1.0f};
    }
}

} // namespace

// @func 0x003AECB0 BvpPenelope::OnMessage
// Penelope's fight states. Entering a state clears the dodge flag; updates run
// the state: idle waits a random delay and attacks when Bentley is in her
// damage angle (or chases him when he is too far), the chase walks to him.
// The three combo attacks hit Bentley once when the clip passes the window;
// how far she chains them depends on Bentley's health (the healthier he is, the
// longer the combo); after a combo that landed she dodges away. The super
// move, hit reacts (a light hit makes her dodge, a heavy hit she was warned
// about makes her counter), the dodge (backwards when there is room behind
// her in the arena, otherwise sideways away from the centre; it may chain into
// the super move or, after a hit at capped health, start the hockey fight)
// and the hockey fight clips. Every update ends with root motion, the turn
// towards Bentley, staying inside the arena and running over battle enemies.
bool BvpPenelope::OnMessage(const Message& message)
{
    if (!BvpFighter::OnMessage(message))
        return false;
    reach = g_bvpPenelopeCollisionRadius;
    if (message.type == kMsg_Enter) {
        dodged = false;
        return true;
    }
    if (message.type != kMsg_Update)
        return true;
    const float dt = message.dt;

    stateTimer += dt;
    voTimer += dt;
    if (voTimer >= g_bvpPenelopeVOTimer) {
        // NOTE: the console asks for a state below 3 and above 7 at once, so the
        // taunt never plays.
        const int current = GetState(0);
        if (current < kState_Attack1 && current > kState_HitReact) {
            StartObjectScript(kScript_PenelopeTaunt, nullptr, 0, true);
            voTimer = 0.0f;
        }
    }

    const float distance = DistanceToOpponent();
    auto go = [this](int state) {
        SetState(0, state);
        return false;
    };
    auto clipFinished = [this]() {
        UpdateClipDone();
        return clipDone;
    };
    auto releaseOpponent = [this]() {
        opponent->heavyHit = false;
        opponent->field_A0 = false;
    };

    float moveScale = 1.0f;
    const int state = GetState(0);
    switch (state) {
    case kState_Idle:
        if (FramesInState(0) == 0) {
            PlayIdle();
            power = g_bvpPenelopeAttackDelayBase +
                    ape::RandomRange(0.0f, g_bvpPenelopeAttackDelayRandom, ape::g_gameRandom);
            break;
        }
        if (distance > g_bvpChaseDistMax)
            return go(kState_Chase);
        if (TimeInState(0) >= power && CanHitOpponent(kPenAnyRange, g_bvpPenelopeDamageAngle))
            return go(kState_Attack1);
        break;

    case kState_Chase:
        // Walks straight ahead (the walk clip reads the stick).
        stick[0] = 0.0f;
        stick[1] = -1.0f;
        PlayWalk();
        if (distance <= g_bvpChaseDistMin)
            return go(kState_Idle);
        moveScale = g_bvpPenelopeMoveScale;
        break;

    case kState_Attack1:
    case kState_Attack2:
    case kState_Attack3: {
        if (FramesInState(0) == 0) {
            PlayAttack(uint32_t(state - kState_Attack1));
            if (state != kState_Attack1)
                field_A1 = false;
        }
        prevProgress = progress;
        progress = EntityAnimTime(actor) / EntityAnimLength(actor);
        const float health = VictimHealthFraction();
        const float previous = prevProgress;
        const float current = progress;
        const PenelopeAttackTiming timing = PenAttackTiming(state);

        if (previous <= timing.window && current >= timing.window && !field_9D &&
            CanHitOpponent(g_bvpPenelopeDamageRadius, g_bvpPenelopeDamageAngle)) {
            if (opponent->TakeHit(timing.damage, true, state - kState_Attack1)) {
                StartObjectScript(uint32_t(state) + kScript_PenAttackHitBase, ActorScriptObject(actor), 0, true);
                if (state == kState_Attack3)
                    StartObjectScript(kScript_PenHeavyHit, nullptr, 0, true);
            }
            field_9D = true;
        }
        if (!field_9E && state < kState_Attack3 && current >= timing.inputStart && current <= timing.inputEnd)
            field_9E = true;
        if (field_9E && current >= timing.breakAt) {
            // Whether to chain into the next attack.
            bool chain = false;
            if (field_9D && state != kState_Attack3)
                chain = true;
            else if (health >= 0.66f)
                chain = state <= kState_Attack2;
            else if (health >= 0.33f)
                chain = state == kState_Attack1;
            if (chain)
                field_99 = true;
        }
        if (field_99) {
            if (field_9D)
                FaceOpponent();
            if (state == kState_Attack1)
                return go(kState_Attack2);
            if (state == kState_Attack2)
                return go(kState_Attack3);
            releaseOpponent();
            return go(kState_Idle);
        }
        if (clipFinished()) {
            releaseOpponent();
            stateTimer = 0.0f;
            if (field_9D)
                return go(kState_Dodge);
            ChooseMove();
            return false;
        }
        if (state == kState_Attack3 && current >= g_bvpPenRecoveryAttack3)
            releaseOpponent();
        moveScale = state == kState_Attack1   ? g_bvpPenLAttack1MoveScale
                  : state == kState_Attack2   ? g_bvpPenLAttack2MoveScale
                                              : g_bvpPenHAttack1MoveScale;
        break;
    }

    case kState_SuperAttack: {
        if (FramesInState(0) == 0)
            PlaySuperAttack();
        prevProgress = progress;
        progress = EntityAnimTime(actor) / EntityAnimLength(actor);
        const float window = g_bvpPenWindowSuperAttack1;
        if (prevProgress <= window && progress >= window && !field_9D &&
            CanHitOpponent(g_bvpPenelopeDamageRadius, g_bvpPenelopeDamageAngle) &&
            opponent->TakeHit(g_bvpPenSuperAttackDamage1, true, 2)) {
            StartObjectScript(kScript_PenSuperHit, ActorScriptObject(actor), 0, true);
            field_9D = true;
        }
        if (clipFinished()) {
            ChooseMove();
            releaseOpponent();
            return false;
        }
        break;
    }

    case kState_HitReact:
        if (FramesInState(0) == 0) {
            if (g_bvpEnablePenelopeDmg)
                DamageVictim(reactTime);
            if (healthCapped) {
                // Beaten down: after the dodge the hockey fight starts.
                hockeyPending = true;
                battle->field_1D4 = true;
            }
            PlayHitReact();
            const ape::Vec3 at = ActorPosition(actor);
            MoveActorTo(actor, {at.x, 0.0f, at.z, 0.0f});
        }
        if (clipFinished()) {
            if (!heavyHit)
                return go(kState_Dodge);
            if (field_A0) {
                // Warned of the heavy hit: counter-attack.
                field_A0 = false;
                return go(kState_Attack1);
            }
        }
        break;

    case kState_Dodge:
        if (FramesInState(0) == 0) {
            const ape::Matrix34 frame = ActorFrame(actor);
            const ape::Vec3& position = frame.translation;
            const ape::Vec3& centre = battle->centre;
            stick[0] = 0.0f;
            stick[1] = 0.0f;
            ape::Vec3 away = {position.x - centre.x, position.y - centre.y, position.z - centre.z, 0.0f};
            if (away.x != 0.0f || away.y != 0.0f || away.z != 0.0f)
                ape::Vec3Normalize(away);
            const float back = g_bvpBattlefieldDodgeDist;
            const ape::Vec3 behind = {position.x - frame.zAxis.x * back, position.y - frame.zAxis.y * back,
                                      position.z - frame.zAxis.z * back, 0.0f};
            const ape::Vec3 behindFromCentre = {behind.x - centre.x, behind.y - centre.y, behind.z - centre.z, 0.0f};
            if (!dodged &&
                ape::Vec3Length(behindFromCentre) < g_bvpBattlefieldRadius * g_bvpBattlefieldDodgeBackOK) {
                stick[1] = 1.0f;   // backwards
            } else {
                const float side = away.x * frame.xAxis.x + away.y * frame.xAxis.y + away.z * frame.xAxis.z;
                stick[0] = side > 0.0f ? 1.0f : -1.0f;
            }
            PlayDodge();
        }
        if (clipFinished()) {
            if (hockeyPending) {
                SetState(0, kState_Idle);
                battle->StartHockeyFight();
                hockeyPending = false;
                return false;
            }
            if (dodged && CanHitOpponent(g_bvpBentleyTelegraphRadius, 360.0f))
                return go(kState_SuperAttack);
            ChooseMove();
            return false;
        }
        break;

    case kState_HockeyShot:
        if (FramesInState(0) == 0)
            PlayHockeyFightShot();
        break;

    case kState_HockeySuccess:
    case kState_HockeyFailure:
        if (FramesInState(0) == 0) {
            if (state == kState_HockeySuccess)
                PlayHockeyFightSuccess();
            else
                PlayHockeyFightFailure();
        }
        if (clipFinished()) {
            ChooseMove();
            return false;
        }
        break;

    default:
        break;
    }

    // -- movement shared by every state ----------------------------------------
    ApplyRootMotion(dt, moveScale);
    if (field_A1) {
        const int current = GetState(0);
        float turnSpeed = g_bvpPenelopeTurnSpeed;
        if (current == kState_Attack1)
            turnSpeed = g_bvpPenelopeTurnSpeedAttack1;
        else if (current == kState_SuperAttack)
            turnSpeed = kPenSuperTurnSpeed;
        TurnToOpponent(dt, turnSpeed);
    }
    if (GetState(0) != kState_HockeyShot)
        KeepInArena(g_bvpBattlefieldRadius, battle->centre);
    DamageNearbyEnemies(g_bvpPenelopeCollisionRadius);
    return true;
}

// @func 0x003AEC4C BvpBattle::StartHockeyFight
void BvpBattle::StartHockeyFight()
{
    SetState(0, kPhase_HockeyFight);
}

// @func 0x003B00C0 BvpPenelope::Start
void BvpPenelope::Start()
{
    SetState(0, 1);
}

// @func 0x003B0104 BvpPenelope::TakeHit
bool BvpPenelope::TakeHit(float time, bool heavy, int32_t react)
{
    const int state = GetState(0);
    if (state == 8 || state == 6) {
        const float progress = EntityAnimTime(actor) / EntityAnimLength(actor);
        if (progress <= g_bvpPenelopeDodgeInvul)
            return false;
    }
    reactTime = time;
    heavyHit = heavy;
    SetState(0, 7);
    hitReact = react;
    return true;
}

// @func 0x003B0220 BvpPenelope::ChooseMove
void BvpPenelope::ChooseMove()
{
    if (DistanceToOpponent() > g_bvpChaseDistMax)
        SetState(0, 2);
    else
        SetState(0, 1);
}

// @func 0x003B0360 BvpPenelope::UpdateExtra
void BvpPenelope::UpdateExtra()
{
    const int state = GetState(0);
    if (state == 7 && !heavyHit) {
        SetState(0, 8);
        dodged = true;
        return;
    }

    // The weaker Bentley is, the sooner Penelope dodges.
    const float health = VictimHealthFraction();
    float delay = g_bvpPenDodgeDelay3;
    if (health >= 0.33f) {
        delay = g_bvpPenDodgeDelay2;
        if (health >= 0.66f)
            delay = g_bvpPenDodgeDelay1;
    }
    if (delay <= stateTimer && (state == 1 || state == 2)) {
        SetState(0, 8);
        dodged = true;
    }
}

// @func 0x003B04F4 BvpPenelope::ReadInput
void BvpPenelope::ReadInput()
{
}

} // namespace gameplay
} // namespace sly
