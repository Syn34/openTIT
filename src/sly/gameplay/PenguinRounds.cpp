// openTIT - Montage round start/end (slots 23/24) of the punch, slingshot,
// sumo and whack penguin games, and the sumo game's slot 33 (see
// MinigameClasses.h). Each round start clears the game's progress flag,
// shows its counter text, runs its start script, shows the stand-in and
// puts the game camera back on top; each round end undoes that.
#include "sly/gameplay/MinigameClasses.h"
#include "ape/core/ApeString.h"

#include "ape/world/ApeBase.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeObj.h"
#include "sly/camera/CameraModes.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudPopup.h"
#include "sly/gameplay/Sequencer.h"

#include <cstring>

namespace sly {
namespace gameplay {

namespace {

// Part of the player hidden while the stand-in plays (NOTE: name unknown).
constexpr uint32_t kPart_Hidden = ape::NameHash("CavemanCooperBone");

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

// The game camera mode goes back on top (blend -1: the default).
void PushCamera(SlyGame* game, camera::CameraMode* mode)
{
    entity::GameCamera* camera = game->camera;
    if (camera && !camera->HasMode(mode))
        camera->PushMode(-1.0f, mode, false);
}

void PopCamera(SlyGame* game, camera::CameraMode* mode)
{
    entity::GameCamera* camera = game->camera;
    if (camera && camera->HasMode(mode))
        camera->RemoveMode(-1.0f, mode);
}

void ShowLifePopup(hud::HudObject* popup)
{
    if (!popup)
        return;
    static_cast<hud::HudPopup*>(popup)->active = true;
    popup->SetEnabled(true, false);
    penguin::SetPopupVariant(popup, 0);
}

} // namespace

// -- punch -----------------------------------------------------------------------

namespace {
constexpr uint32_t kPunchCounter = ape::NameHash("PunchCounter");
constexpr uint32_t kPunchStartScript = 0x5C327C27u;
constexpr uint32_t kPunchEndScript = 0x2A1D0807u;
} // namespace

// @func 0x0040A8E0 PenguinPunchMinigame::Slot23
void PenguinPunchMinigame::Slot23()
{
    flags[3] = 0;
    hud::ShowTextByName(-1.0f, kPunchCounter, nullptr, true);
    RunGlobalScript(kPunchStartScript);
    ShowEntity(standIn, true);
    PushCamera(GetGame(), cameraMode);
    ShowLifePopup(lifePopup);
}

// @func 0x0040AA70 PenguinPunchMinigame::Slot24
void PenguinPunchMinigame::Slot24()
{
    if (!running)
        return;
    GetGame()->RemoveCallback(0, this, nullptr);
    hud::ShowByName(kPunchCounter, false, true, false);
    RunGlobalScript(kPunchEndScript);
    ShowEntity(standIn, false);
    if (cameraMode && GetGame()->camera)
        GetGame()->camera->RemoveMode(-1.0f, cameraMode);
}

// @func 0x0040AB94 PenguinPunchMinigame::FrameCallback
void PenguinPunchMinigame::FrameCallback(void*, void*) {}

// -- slingshot -------------------------------------------------------------------

// @func 0x00412D50 PenguinSlingshotMinigame::Slot23
void PenguinSlingshotMinigame::Slot23()
{
    flags[3] = 0;
    hud::ShowTextByName(-1.0f, 0xBB9F16F3u, nullptr, true);
    ShowEntity(standIn, true);
    RunGlobalScript(0x164A530Cu);
    HidePart(standIn);
    PushCamera(GetGame(), cameraMode);
}

// -- sumo ------------------------------------------------------------------------

namespace {
constexpr uint32_t kSumoCounter = ape::NameHash("SumoCounter");
constexpr uint32_t kSumoScript = 0x74128921u;
constexpr uint32_t kSumoClip_Finish = ape::NameHash("Sumo_Clinch");
} // namespace

// @func 0x00419CB8 PenguinSumoMinigame::Slot23
void PenguinSumoMinigame::Slot23()
{
    roundTime = 0.0f;
    roundFlag = 0;
    hud::ShowTextByName(-1.0f, kSumoCounter, nullptr, true);
    ShowEntity(standIn, true);
    ShowEntity(penguin.entity, true);
    HidePart(standIn);
    RunGlobalScript(kSumoScript);
    SlyGame* world = GetGame();
    entity::GameCamera* camera = world->camera;
    if (camera && !camera->HasMode(cameraMode)) {
        // The round takes the configured field of view again.
        float fov = config.cameraFov;
        if (fov == -1.0f) {
            auto* def = static_cast<ape::world::ApeCameraDef*>(
                ape::world::FindDef(config.cameraName, ape::world::kObjType_CameraDef));
            fov = def ? def->m_fov : fov;
        }
        cameraMode->fov = fov;
        camera->PushMode(-1.0f, cameraMode, false);
    }
    ShowEntity(world->PlayerCharacter(), false);
}

// @func 0x00419F30 PenguinSumoMinigame::Slot24
void PenguinSumoMinigame::Slot24()
{
    if (!running)
        return;
    GetGame()->RemoveCallback(0, this, nullptr);
    hud::ShowByName(kSumoCounter, false, true, false);
    RunGlobalScript(kSumoScript);
    ShowEntity(penguin.entity, false);
    ShowEntity(standIn, false);
    PopCamera(GetGame(), cameraMode);
}

// @func 0x0041A0B0 PenguinSumoMinigame::Slot33
void PenguinSumoMinigame::Slot33()
{
    if (!flags[0])
        return;
    if (GetGame()->cutsceneQueue.Count() == 0 && !AnySequenceRunning()) {
        ShowEntity(standIn, true);
        ShowEntity(penguin.entity, true);
        HidePart(standIn);
        return;
    }
    if (ape::world::ApeObj* point = penguin::FindPoint(penguin.StartPoint())) {
        if (entity::Entity* opponent = penguin.entity) {
            ShowEntity(opponent, true);
            opponent->SetTransform(point->GetLocal());
        }
    }
    penguin::PlayClip(standIn, kSumoClip_Finish);
    ShowEntity(standIn, false);
    ShowEntity(penguin.entity, false);
}

// @func 0x0041A350 PenguinSumoMinigame::FrameCallback
void PenguinSumoMinigame::FrameCallback(void*, void*) {}

// -- whack -----------------------------------------------------------------------

namespace {
constexpr uint32_t kWhackCounter = ape::NameHash("WhackCounter");
} // namespace

// @func 0x0041EF90 WhackPenguinMinigame::Slot23
void WhackPenguinMinigame::Slot23()
{
    flags[3] = 0;
    hud::ShowTextByName(-1.0f, kWhackCounter, nullptr, true);
    RunGlobalScript(0x9DF71241u);
    ShowEntity(standIn, true);
    PushCamera(GetGame(), cameraMode);
}

// @func 0x0041F0C0 WhackPenguinMinigame::Slot24
void WhackPenguinMinigame::Slot24()
{
    if (!running)
        return;
    GetGame()->RemoveCallback(0, this, nullptr);
    hud::ShowByName(kWhackCounter, false, true, false);
    RunGlobalScript(0x20EB352Du);
    ShowEntity(standIn, false);
    PopCamera(GetGame(), cameraMode);
}

// @func 0x0041F1F8 WhackPenguinMinigame::FrameCallback
void WhackPenguinMinigame::FrameCallback(void*, void*) {}

} // namespace gameplay
} // namespace sly

namespace sly {
namespace gameplay {

// -- constructors ------------------------------------------------------------------

// @func 0x0040773C PenguinPunchMinigame::PenguinPunchMinigame
PenguinPunchMinigame::PenguinPunchMinigame(SlyGame* gameIn, const void* configWords, uint32_t scriptLibrary,
                                           void* ownerIn)
    : PenguinMinigame(gameIn, scriptLibrary, static_cast<const PenguinPunchConfig*>(configWords)->scriptName,
                      ownerIn)
{
    std::memcpy(&config, configWords, sizeof(config));
    standInStart = ape::world::kWorldIdentity;
    // NOTE: the meaning of flags1C bit 10 is unknown.
    flags1C |= 0x400u;
}

// @func 0x0041BB54 WhackPenguinMinigame::WhackPenguinMinigame
WhackPenguinMinigame::WhackPenguinMinigame(SlyGame* gameIn, const void* configWords, uint32_t scriptLibrary,
                                           void* ownerIn)
    : PenguinMinigame(gameIn, scriptLibrary, static_cast<const WhackPenguinConfig*>(configWords)->scriptName,
                      ownerIn)
{
    std::memcpy(&config, configWords, sizeof(config));
    standInStart = ape::world::kWorldIdentity;
    for (ape::Matrix34& transform : holeTransforms)
        transform = ape::world::kWorldIdentity;
    // NOTE: the meaning of flags1C bit 14 is unknown.
    flags1C |= 0x4000u;
}

} // namespace gameplay
} // namespace sly

#include "ape/level/ApeGuiFile.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/Upgrades.h"
#include "sly/gameplay/GameplayWorld.h"
#include "sly/levels/ai/AIHooks.h"

namespace sly {
namespace gameplay {

// -- shared set-up -------------------------------------------------------------------

namespace {

void SetTargeting(entity::Entity* entity, bool enabled)
{
    if (entity::EntityComponent* targeting = entity::EntityTargeting(entity))
        targeting->SetOption(enabled);
}

void SetBody(entity::Entity* entity, bool enabled)
{
    if (entity::EntityComponent* body = entity->GetComponent00())
        levels::ai::BodySetEnabled(body, enabled);
}

// The running job's stored copy of the empty text field is replaced (the
// minigame text is cleared).
void ClearJobText()
{
    if (game::JobManager* jobs = game::GetJobManager()) {
        if (game::Episode* job = jobs->instance) {
            TextField text;
            text.Clear();
            job->StoreText(text);
        }
    }
}

constexpr uint32_t kHud_MissCounter = ape::NameHash("MissCounter");
constexpr uint32_t kHud_Lives5 = 0xD45C946Eu;
constexpr uint32_t kHud_StartText = ape::NameHash("CountDown");

} // namespace

void PenguinMinigame::TakeOverPlayer(entity::Entity*& standIn, const char* placementName)
{
    entity::Entity* player = GetGame()->PlayerCharacter();
    if (!player)
        return;
    if (!inMontage)
        standIn = player;
    else if (player->def && player->def->nameHash)
        standIn = penguin::SpawnActor(player->def->nameHash, placementName, player->transform);
    if (entity::EntityComponent* targeting = entity::EntityTargeting(player)) {
        game::TargetingClearTargets(targeting);
        targeting->SetOption(false);
    }
    player->AddRef();
    player->SetActive(true);
    SetBody(player, false);
    if (standIn) {
        SetTargeting(standIn, false);
        standIn->SetActive(true);
        SetBody(standIn, false);
    }
}

void PenguinMinigame::OpenCamera(uint32_t cameraName, float fov, float blend)
{
    entity::GameCamera* camera = GetGame()->camera;
    if (!camera)
        return;
    cameraMode = penguin::CreateCamera(camera, cameraName, fov);
    camera->PushMode(blend, cameraMode, false);
}

void PenguinMinigame::CloseCamera()
{
    if (!cameraMode)
        return;
    if (entity::GameCamera* camera = GetGame()->camera)
        camera->RemoveMode(-1.0f, cameraMode);
    delete cameraMode;
    cameraMode = nullptr;
}

void PenguinMinigame::GivePlayerBack(uint32_t returnPoint)
{
    entity::Entity* player = GetGame()->PlayerCharacter();
    if (!player)
        return;
    SetTargeting(player, true);
    player->SetActive(false);
    player->Release(false);
    SetBody(player, true);
    SetTargeting(player, true);
    if (ape::world::ApeObj* point = penguin::FindPoint(returnPoint)) {
        if (!inMontage)
            player->SetPosition(point->GetLocal().translation);
    }
}

ape::ApeGuiFile* PenguinMinigame::OpenHud()
{
    auto* gui = new ape::ApeGuiFile("UI_Minigame", "Scripts/UI/GettingStronger.xml");
    gui->AddLoadRef();
    return gui;
}

hud::HudObject* PenguinMinigame::FindLifePopup(int32_t lives, hud::HudObject* current)
{
    hud::HudObject* popup = hud::Find(lives == 5 ? kHud_Lives5 : kHud_MissCounter);
    if (!popup)
        return current;
    return (popup->typeFlags & hud::kHud_Popup) ? popup : nullptr;
}

// -- punch set-up ---------------------------------------------------------------------

namespace {
constexpr uint32_t kPoint_PunchPlayerReturn = 0x76A74B1Bu;
} // namespace

// @func 0x004078C8 PenguinPunchMinigame::Reset
void PenguinPunchMinigame::Reset()
{
    countdown = 0.25f;
    field_36 = 0;
    introDone = false;
    usesStand[2] = false;
    goalFailed = false;
    countdownDone = false;
    PenguinMinigame::Reset();
    ClearJobText();
    // NOTE: unlike the other games the previous stand-in is retired even
    // when it was the player itself.
    if (standIn)
        penguin::Retire(standIn);
    TakeOverPlayer(standIn, "PlayerPunchGame");
    OpenCamera(config.cameraName, config.cameraFov, config.cameraBlend);
    SetHudCounterVisible(true);
    placePending = true;
    gui = OpenHud();
    for (PenguinPunchRecord* record : penguins)
        delete record;
    penguins.Clear();
    sent = 0;
    hits = 0;
    spawnTimer = 0.0f;
    startText = nullptr;
    flags[0] = flags[1] = flags[2] = 0;
    running = true;
    lifePopup = FindLifePopup(config.lives, lifePopup);
    demoStarted = false;
}

// @func 0x00408338 PenguinPunchMinigame::CleanUp
void PenguinPunchMinigame::CleanUp()
{
    PenguinMinigame::CleanUp();
    if (!running)
        return;
    running = false;
    if (gui)
        gui->Release();
    gui = nullptr;
    CloseCamera();
    GivePlayerBack(kPoint_PunchPlayerReturn);
    hud::ShowSubtitleByName(kHud_StartText, false, true, false);
    startText = nullptr;
    hits = 0;
    sent = 0;
    for (PenguinPunchRecord* record : penguins)
        delete record;
    penguins.Clear();
    if (standIn && inMontage)
        penguin::Retire(standIn);
    if (lifePopup)
        lifePopup->SetEnabled(false, false);
}

} // namespace gameplay
} // namespace sly

namespace sly {
namespace gameplay {

// @func 0x00417AF8 PenguinSumoMinigame::CleanUp
void PenguinSumoMinigame::CleanUp()
{
    if (!running)
        return;
    running = false;
    CloseCamera();
    GivePlayerBack(0x7E8623BEu);
    hud::ShowSubtitleByName(ape::NameHash("CountDown"), false, true, false);
    RunGlobalScript(kSumoScript);
    startText = nullptr;
    readyDone = false;
    if (entity::Entity* player = GetGame()->PlayerCharacter())
        if (entity::Entity* part = player->FindDescendant(kPart_Hidden))
            part->SetVisible(true, true, true, true);
    if (standIn && inMontage)
        penguin::Retire(standIn);
}

} // namespace gameplay
} // namespace sly

#include "sly/game/SpawnManager.h"

namespace sly {
namespace gameplay {

// @func 0x0041CA68 WhackPenguinMinigame::CleanUp
void WhackPenguinMinigame::CleanUp()
{
    PenguinMinigame::CleanUp();
    if (!running)
        return;
    running = false;
    if (gui)
        gui->Release();
    gui = nullptr;
    if (targets) {
        targets->SetSpawnerValues(nullptr, nullptr);
        targets->Deactivate(false);
    }
    CloseCamera();
    GivePlayerBack(0x2CE9837Eu);
    hud::ShowSubtitleByName(ape::NameHash("CountDown"), false, true, false);
    startText = nullptr;
    misses = 0;
    sent = 0;
    for (WhackPenguinRecord* record : penguins)
        delete record;
    penguins.Clear();
    if (standIn && inMontage)
        penguin::Retire(standIn);
    if (lifePopup)
        lifePopup->SetEnabled(false, false);
}

} // namespace gameplay
} // namespace sly

#include <cmath>

namespace sly {
namespace gameplay {

// @func 0x00413290 PenguinSumoRecord::Init
void PenguinSumoRecord::Init(const void* config, PenguinSumoMinigame* owner)
{
    std::memcpy(configCopy, config, sizeof(configCopy));
    game = owner;
    field_5C = 0;
    timer = 0.0f;
    duration = 0.0f;
    push = 0.0f;
    ape::world::ApeObj* start = penguin::FindPoint(StartPoint());
    if (start) {
        const ape::Matrix34 at = start->GetLocal();
        entity = penguin::SpawnActor(kDef, "PenguinSumoGame", at);
        if (entity) {
            entity->SetVisible(true, true, true, true);
            entity->SetTransform(at);
        }
    }
    state = 0;
    // NOTE: the console reads the penguin's position without checking that
    // it was spawned.
    ape::world::ApeObj* player = penguin::FindPoint(PlayerPoint());
    if (player && start && entity) {
        const ape::Vec3& a = start->GetLocal().translation;
        const ape::Vec3& b = player->GetLocal().translation;
        const float dx = (a.x + b.x) * 0.5f - entity->Position().x;
        const float dz = (a.z + b.z) * 0.5f - entity->Position().z;
        ringRadius = std::sqrt(dz * dz + dx * dx);
    }
}

// @func 0x00417238 PenguinSumoMinigame::Reset
void PenguinSumoMinigame::Reset()
{
    countdown = 0.25f;
    field_36 = 0;
    goalFailed = false;
    countdownDone = false;
    ClearJobText();
    if (standIn && inMontage)
        penguin::Retire(standIn);

    entity::Entity* player = GetGame()->PlayerCharacter();
    if (!player) {
        standIn = nullptr;
    } else {
        SetTargeting(player, false);
        player->AddRef();
        player->SetActive(true);
        SetBody(player, false);
        if (!inMontage)
            standIn = player;
        else if (player->def && player->def->nameHash)
            standIn = penguin::SpawnActor(player->def->nameHash, "PlayerSumoGame", player->transform);
        if (entity::EntityComponent* targeting = entity::EntityTargeting(player)) {
            game::TargetingClearTargets(targeting);
            targeting->SetOption(false);
        }
        if (standIn) {
            if (entity::EntityComponent* body = standIn->GetComponent00())
                body->SetOption(false);
            standIn->SetActive(true);
        }
    }
    OpenCamera(config.cameraName, config.cameraFov, config.cameraBlend);
    SetHudCounterVisible(true);
    placePending = true;
    arena = ape::world::FindInstance(config.arenaName, 0);
    penguin.Init(&config, this);
    startText = nullptr;
    readyDone = false;
    flags[0] = flags[1] = flags[2] = 0;
    running = true;
}

} // namespace gameplay
} // namespace sly

namespace sly {
namespace gameplay {

// @func 0x0041BE68 WhackPenguinMinigame::Reset
void WhackPenguinMinigame::Reset()
{
    PenguinMinigame::Reset();
    field_36 = 0;
    countdown = 0.25f;
    goalFailed = false;
    countdownDone = false;
    if (standIn && inMontage)
        penguin::Retire(standIn);
    ClearJobText();

    if (entity::Entity* player = GetGame()->PlayerCharacter()) {
        SetTargeting(player, false);
        player->AddRef();
        player->SetActive(true);
        SetBody(player, false);
        if (entity::EntityComponent* targeting = entity::EntityTargeting(player)) {
            game::TargetingClearTargets(targeting);
            targeting->SetOption(false);
        }
        if (!inMontage)
            standIn = player;
        else if (player->def && player->def->nameHash)
            // NOTE: the console names the montage's placement "PenguinBalance".
            standIn = penguin::SpawnActor(player->def->nameHash, "PenguinBalance", player->transform);
        if (standIn) {
            SetTargeting(standIn, false);
            if (entity::EntityComponent* body = standIn->GetComponent00())
                body->SetOption(false);
            standIn->SetActive(true);
        }
    }
    if (targets)
        targets->Activate(false);
    OpenCamera(config.cameraName, config.cameraFov, config.cameraBlend);
    SetHudCounterVisible(true);
    placePending = true;
    for (int i = 0; i < 4; ++i) {
        if (ape::world::ApeObj* point = penguin::FindPoint(config.words1to5[i]))
            holeTransforms[i] = point->GetLocal();
    }
    gui = OpenHud();
    startText = nullptr;
    for (WhackPenguinRecord* record : penguins)
        delete record;
    penguins.Clear();
    sent = 0;
    misses = 0;
    whacked = 0;
    flags[0] = flags[1] = flags[2] = 0;
    if (standIn)
        if (entity::Entity* part = standIn->FindDescendant(kPart_Hidden))
            part->SetVisible(true, true, true, true);
    running = true;
    lifePopup = FindLifePopup(config.lives, lifePopup);
    introDone = false;
}

} // namespace gameplay
} // namespace sly

#include "ape/anim/ApeAnimScript.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/game/AppRuntime.h"

namespace sly {
namespace gameplay {

namespace {
// Band bone of the slingshot and its rest depth.
constexpr uint32_t kBone_SlingshotBand = ape::NameHash("Shot");
constexpr float kBandRestDepth = 0.64f;
// Script state of the slingshot entity when it is put down.
constexpr uint32_t kState_SlingshotIdle = ape::NameHash("Idle");
// The level's slingshot props, shown again after the game.
constexpr uint32_t kSlingshotProps[] = {
    0x13032ED3u, 0x4D62ABFEu, 0x13032ED4u, 0x4D62ABDDu, 0x4D62ABDEu, 0x4D62ABBEu,
    0x4D62ABBFu, 0x4D62ABC0u, 0x13032ED5u, 0x4D62ABFCu, 0x4D62ABFDu,
};
} // namespace

// @func 0x0040DA8C PenguinSlingshotMinigame::Band::Release
void PenguinSlingshotMinigame::Band::Release()
{
    if (entity) {
        if (ape::world::ApeSkeletonBone* bone = entity->GetBoneByName(kBone_SlingshotBand)) {
            bone->local->translation.z = kBandRestDepth;
            bone->local->translation.x = -side;
            bone->local->translation.y = -bone->def->inverseBind.translation.y;
            if (ape::world::ApeObj* object = entity->object) {
                object->MarkDirty();
                if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton())
                    skeleton->flags |= ape::world::kSkelFlag_Dirty;
            }
        }
    }
    entity = nullptr;
}

// @func 0x00410300 PenguinSlingshotMinigame::CleanUp
void PenguinSlingshotMinigame::CleanUp()
{
    PenguinMinigame::CleanUp();
    if (!running)
        return;
    running = false;
    if (gui)
        gui->Release();
    gui = nullptr;
    CloseCamera();
    GivePlayerBack(0x8ECB3553u);
    hud::ShowSubtitleByName(ape::NameHash("CountDown"), false, true, false);
    RunGlobalScript(0xB3000DC2u);
    startText = nullptr;
    introDone = false;
    if (entity::Entity* player = GetGame()->PlayerCharacter())
        if (entity::Entity* part = player->FindDescendant(kPart_Hidden))
            part->SetVisible(true, true, true, true);
    for (PenguinSlingshotRecord* record : penguins)
        delete record;
    penguins.Clear();
    GetGame()->RemoveCallback(0, this, nullptr);
    for (uint32_t prop : kSlingshotProps) {
        if (ape::world::ApeObj* object = ape::world::FindInstance(prop, 0))
            object->SetVisible(true, false);
    }
    if (standIn && inMontage)
        penguin::Retire(standIn);
    if (lifePopup)
        lifePopup->SetEnabled(false, false);
    const uint8_t pad = GetGame()->Player(0).padIndex;
    GetAppRuntime().players[pad < kLocalPlayerCount ? pad : 0].StopRumble();
    if (band.entity)
        if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(band.entity->GetAnimScript()))
            script->SetState(kState_SlingshotIdle);
    band.Release();
}

} // namespace gameplay
} // namespace sly

#include "sly/game/hud/HudMeter.h"

namespace sly {
namespace gameplay {

// @func 0x0041FB9C PenguinMontageMinigame::CleanUp
void PenguinMontageMinigame::CleanUp()
{
    if (entity::Entity* player = GetGame()->PlayerCharacter()) {
        player->SetVisible(true, true, true, true);
        SetTargeting(player, true);
        player->SetActive(false);
        player->Release(false);
        SetBody(player, true);
        SetTargeting(player, true);
    }
    auto* meter = static_cast<hud::HudMeter*>(hud::Hud().meterB);
    if (meter) {
        meter->SetEnabled(true, false);
        meter->SetActive(true);
        meter->Refresh();
        meter->Show();
    }
    for (Round* round : rounds) {
        while (round->games.Count() != 0) {
            PenguinMinigame* game = round->games[0];
            game->CleanUp();
            delete game;
            round->games.RemoveAt(0);
        }
        delete round;
    }
    if (current)
        current->CleanUp();
    delete finished;
    finished = nullptr;
    current = nullptr;
    rounds.Clear();
    if (lifePopup)
        lifePopup->SetEnabled(false, false);
    if (meter)
        meter->Show();
}

} // namespace gameplay
} // namespace sly
