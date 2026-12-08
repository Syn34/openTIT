// openTIT - Penguin balance (PenguinBalanceMinigame): set-up and the montage
// round hooks. The game itself (slots 20/21/28/34 and their helpers,
// 0x003F6920-0x003FEAB0) is not ported yet.
#include "sly/gameplay/MinigameClasses.h"

#include "sly/camera/CameraModes.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/SlyGame.h"
#include "sly/game/hud/HudManager.h"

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
// Configuration words.
constexpr int kConfig_ScriptName = 0;
constexpr int kConfig_Word16 = 16;

void ShowEntity(entity::Entity* entity, bool visible)
{
    if (entity)
        entity->SetVisible(visible, true, true, true);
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

} // namespace gameplay
} // namespace sly
