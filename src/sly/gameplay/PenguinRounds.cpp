// openTIT - Montage round start/end (slots 23/24) of the punch, slingshot,
// sumo and whack penguin games, and the sumo game's slot 33 (see
// MinigameClasses.h). Each round start clears the game's progress flag,
// shows its counter text, runs its start script, shows the stand-in and
// puts the game camera back on top; each round end undoes that.
#include "sly/gameplay/MinigameClasses.h"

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
constexpr uint32_t kPart_Hidden = 0x435538CBu;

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
constexpr uint32_t kPunchCounter = 0xAEF40D0Eu;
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
constexpr uint32_t kSumoCounter = 0x6D7DA1D8u;
constexpr uint32_t kSumoScript = 0x74128921u;
constexpr uint32_t kSumoClip_Finish = 0x21B0C54Eu;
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
    if (ape::world::ApeObj* point = penguin::FindPoint(penguin.startPoint)) {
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
constexpr uint32_t kWhackCounter = 0x251B46E4u;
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
    for (ape::Matrix34& transform : transforms)
        transform = ape::world::kWorldIdentity;
    // NOTE: the meaning of flags1C bit 14 is unknown.
    flags1C |= 0x4000u;
}

} // namespace gameplay
} // namespace sly
