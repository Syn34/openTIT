// openTIT - Penguin balance (PenguinBalanceMinigame): set-up and the montage
// round hooks. The game itself (slots 20/21/28/34 and their helpers,
// 0x003F6920-0x003FEAB0) is not ported yet.
#include "sly/gameplay/MinigameClasses.h"

#include "sly/camera/CameraModes.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"
#include "sly/gameplay/PenguinMinigames.h"
#include "sly/game/Upgrades.h"
#include "sly/game/goals/JobManager.h"
#include <cstdio>

namespace sly {
namespace gameplay {

namespace {

// HUD elements. NOTE: names unknown.
constexpr uint32_t kHud_BalanceCounter = 0x811E9BA0u;
constexpr uint32_t kHud_BalanceBanner = 0x569F957Fu;
// Global scripts run when a round starts / ends.
constexpr uint32_t kScript_RoundStart = 0xE3B75305u;
constexpr uint32_t kScript_RoundEnd = 0x93330CE9u;
// Part of the stand-in kept hidden (the same part the other penguin games hide).
constexpr uint32_t kPart_Hidden = 0x435538CBu;
// Result text (counter fields 0 and 1) and the cutscene of a won game.
constexpr uint32_t kHud_ResultText = 0x35B15B25u;
constexpr uint32_t kCutscene_Won = 0x40877911u;
// Job variable counting the balance games won (uint). NOTE: name not recovered.
constexpr uint32_t kVar_BalanceWins = 0x1B2EEF42u;
// Configuration words.
constexpr int kConfig_ScriptName = 0;
constexpr int kConfig_CameraName = 2;
constexpr int kConfig_CameraFov = 4;
constexpr int kConfig_Word16 = 16;

void ShowEntity(entity::Entity* entity, bool visible)
{
    if (entity)
        entity->SetVisible(visible, true, true, true);
}

void SetCounterText(uint32_t element, int32_t value, uint32_t field)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%d", value);
    if (hud::HudObject* object = hud::Find(element))
        object->SetFieldText(text, field);
}

} // namespace

// @func 0x003F834C PenguinBalanceMinigame::PenguinBalanceMinigame
// NOTE: the meaning of flags1C bit 9 is unknown.
PenguinBalanceMinigame::PenguinBalanceMinigame(SlyGame* gameIn, const void* configWords, uint32_t scriptLibraryIn,
                                               void* ownerIn)
    : PenguinMinigame(gameIn, scriptLibraryIn, static_cast<const uint32_t*>(configWords)[kConfig_ScriptName],
                      ownerIn),
      config(static_cast<const uint32_t*>(configWords)), field_110(4)
{
    const float* words = static_cast<const float*>(configWords);
    field_104 = words[kConfig_Word16];
    flags1C |= 0x200u;
}

// @func 0x003FE750 PenguinBalanceMinigame::Slot23
void PenguinBalanceMinigame::Slot23()
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    flags[3] = 0;
    hud::ShowTextByName(-1.0f, kHud_BalanceCounter, nullptr, true, false, nullptr, kNoTint);
    RunGlobalScript(kScript_RoundStart);
    ShowEntity(standIn, true);
    if (standIn) {
        if (entity::Entity* part = standIn->FindDescendant(kPart_Hidden))
            part->SetVisible(false, true, true, true);
    }
    entity::GameCamera* camera = GetGame()->camera;
    if (camera && !camera->HasMode(cameraMode))
        camera->PushMode(-1.0f, cameraMode, false);
    hud::ShowTextByName(-1.0f, kHud_BalanceBanner, nullptr, true, false, nullptr, kNoTint);
}

// @func 0x003FE918 PenguinBalanceMinigame::Slot24
void PenguinBalanceMinigame::Slot24()
{
    if (!running)
        return;
    GetGame()->RemoveCallback(0, this, nullptr);
    hud::ShowByName(kHud_BalanceCounter, false, true, false);
    RunGlobalScript(kScript_RoundEnd);
    ShowEntity(standIn, false);
    entity::GameCamera* camera = GetGame()->camera;
    if (camera && camera->HasMode(cameraMode))
        camera->RemoveMode(-1.0f, cameraMode);
    hud::ShowByName(kHud_BalanceBanner, false, true, false);
}

// @func 0x003FA828 PenguinBalanceMinigame::AimCamera
void PenguinBalanceMinigame::AimCamera()
{
    if (!cameraMode)
        return;
    const float* words = reinterpret_cast<const float*>(config);
    penguin::AimCamera(cameraMode, config[kConfig_CameraName], words[kConfig_CameraFov]);
}

// @func 0x003FA970 PenguinBalanceMinigame::Win
void PenguinBalanceMinigame::Win()
{
    if (inMontage) {
        flags[1] = flags[0] = 1;
    } else {
        resultPending = true;
        if (!field_160[1]) {
            // Outside the montage the job counts the win, the result text
            // shows the count and the won cutscene plays.
            game::JobManager* jobs = game::GetJobManager();
            if (game::Episode* job = jobs ? jobs->instance : nullptr) {
                TextField wins;
                wins.Clear();
                wins.uintValue = 1;
                wins.id = kVar_BalanceWins;
                wins.flagA = kBinding_UInt;
                job->LoadText(wins);
                ++wins.uintValue;
                job->StoreText(wins);
                SetCounterText(kHud_ResultText, static_cast<int32_t>(wins.uintValue), 0);
                SetCounterText(kHud_ResultText, 6, 1);
            }
            GetGame()->QueueCutscene(kCutscene_Won, 0, false, nullptr, 0, 0, nullptr, false, false, false);
        }
    }
    hud::ShowByName(kHud_BalanceCounter, false, true, false);
    RunGlobalScript(kScript_RoundEnd);
    field_160[1] = 1;
    flags[0] = flags[1] = 1;
}

} // namespace gameplay
} // namespace sly

namespace sly {
namespace gameplay {

// @func 0x0077EF68 PenguinBalanceMinigame::Slot30
void PenguinBalanceMinigame::Slot30(bool value)
{
    field_36 = value ? 1 : 0;
    if (!prop)
        return;
    prop->SetVisible(!value, true, true, true);
    if (field_160[3])
        GetGame()->AddCallback(0, reinterpret_cast<void*>(&PenguinBalanceMinigame::FollowCallback), this, nullptr);
}

// @func 0x003FF82C PenguinBalanceMinigame::FollowCallback
void PenguinBalanceMinigame::FollowCallback(void* context, entity::Entity* owner)
{
    (void)owner;
    static_cast<PenguinBalanceMinigame*>(context)->FollowStandIn();
}

// TODO(0x003FEAB0 PenguinBalanceMinigame::FollowStandIn)
void PenguinBalanceMinigame::FollowStandIn() {}

} // namespace gameplay
} // namespace sly
