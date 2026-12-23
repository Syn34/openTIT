// openTIT - The HUD module's calls into other systems (see HudHooks.h).
#include "sly/game/Upgrades.h"
#include "ape/core/ApeString.h"
#include "sly/game/hud/HudHooks.h"

#include "sly/game/Upgrades.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/game/LevelParams.h"
#include "sly/game/goals/JobManager.h"

#include "ape/world/ApeObj.h"
#include "ape/world/ApeSceneSetup.h"
#include "sly/entity/Character.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/gameplay/HideoutMinigame.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDrawObject.h"
#include "ape/world/ApeInstances.h"
#include "ape/sys/ApeCallBuffer.h"
#include "sly/frame/FrameServices.h"

namespace sly {
namespace hud {

bool HudPlacementEnabled() { return IsSdHudLayout(); }
void GameWorldRemoveHudCallback(HudObject* element, int list)
{
    if (g_game)
        g_game->RemoveCallback(list, element, nullptr);
}
// The figures standing at the hideout's stations.
entity::Entity* MinigameRacer(gameplay::Minigame* minigame, uint32_t index)
{
    const auto* hideout = static_cast<const gameplay::HideoutMinigame*>(minigame);
    return index < hideout->stations.Count() ? hideout->stations[index].entity : nullptr;
}
void GameWorldAddHudCallback(HudObject* element, int list, void (*callback)(void* unused, void* context))
{
    if (g_game)
        g_game->AddCallback(list, reinterpret_cast<void*>(callback), element, nullptr);
}
bool PlayerHudColorAvailable() { return g_game && g_game->PlayerCharacter(0); }
void PlayerHudColor(uint8_t out[4])
{
    entity::Entity* character = g_game ? g_game->PlayerCharacter(0) : nullptr;
    const entity::CharacterDef* def =
        character && character->HasTypeBit(3) ? static_cast<const entity::CharacterDef*>(character->def) : nullptr;
    const ape::xml::Color8 color = CharacterHudColor(def ? def->characterName : 0, ape::xml::Color8{255, 255, 255, 255});
    out[0] = color.r;
    out[1] = color.g;
    out[2] = color.b;
    out[3] = color.a;
}
// The countdown goal stands still while the element has lines left.
void SetMinigameLinePending(bool pending)
{
    game::JobManager* jobs = game::GetJobManager();
    if (jobs && jobs->timerGoal)
        static_cast<goals::GoalTimer*>(jobs->timerGoal)->paused = pending;
}
audio::SoundName* FindHudSound(uint32_t sound) { return audio::CreateSoundName(sound, 0); }
void PlayHudSound(audio::SoundName* sound)
{
    audio::PlaySound(sound, nullptr, nullptr, 0, false, 0, nullptr, nullptr, nullptr, nullptr);
}
bool ConfirmButtonPressed()
{
    return g_game && (g_game->Player(0).Pad().ButtonsPressed() & 0x80u) != 0;
}
void GameWorldContinue()
{
    if (g_game)
        g_game->ContinueAfterPrompt();
}
ape::world::ApeObj* HudCloneObject(ape::world::ApeObj* object)
{
    ape::world::ApeObj* copy = object->Clone(ape::world::kClone_Children | ape::world::kClone_04);
    if (copy)
        ape::world::AddToDynamicObjects(copy, true);
    return copy;
}
void HudSetObjectLod(ape::world::ApeObj* object, uint32_t lod) { SetHierarchyLod(object, lod); }
ape::ApeRefCounted* ObjectScriptRef(ape::world::ApeObj* object) { return object; }
ape::ApeRefCounted* GameCameraScriptRef() { return g_game && g_game->camera ? g_game->camera->object : nullptr; }
bool HudFrameTimeFrozen() { return g_game && g_game->cutsceneQueue.Count() != 0; }
bool GameWorldInLoadingState() { return game::GameWorldState(1) == 12; }

int ProfileCoinCount(uint8_t profile) { return int(game::ProfileProgress(profile).coins); }
int GameWorldCoins() { return int(game::CurrentProgress().coins); }
bool UpgradeBuy(uint32_t id) { return BuyUpgrade(id); }   // 0x0049E0DC
bool UpgradeAffordable(uint32_t id) { return CanBuyUpgrade(id); }   // 0x0049E268
void GameWorldMarkAbilitiesChanged() { game::CurrentProgress().notifyBits |= 2u; }

} // namespace hud
} // namespace sly

namespace sly {
namespace hud {
bool UpgradeUnlocked(uint32_t kind, uint32_t item) { return UpgradeOwned(kind, item); }
uint32_t EquippedUpgrade(uint32_t kind)
{
    const game::PlayerProgress& progress = game::CurrentProgress();
    switch (kind) {
    case ape::NameHash("Murray"): return progress.wheelChoice[0];  // Murray
    case ape::NameHash("Bentley"): return progress.wheelChoice[1];  // Bentley
    case ape::NameHash("CarmelitaFox"): return progress.wheelChoice[2];
    default: return 0;
    }
}
bool CostumeChoiceFree()
{
    return !g_game || !g_game->levelParams || (g_game->levelParams->flags & LevelParams::kFlag_FreeRoam) != 0;
}
bool AppInputHeld() { return (GetAppRuntime().players[0].padFlags & 0x8000u) != 0; }
void SetAppInputHeld(bool held) { GetAppRuntime().players[0].SetMenuHold(held); }
} // namespace hud
} // namespace sly

namespace sly {
namespace hud {
bool UpgradeIsNew(uint32_t index) { return (UpgradeStateOf(index) & kUpgrade_New) != 0; }
void UpgradeClearNew(uint32_t index) { UpgradeStateOf(index) &= uint8_t(~kUpgrade_New); }
} // namespace hud
} // namespace sly

namespace sly {
namespace hud {
// Geometry and emitter instances are drawn by the renderer when it runs the
// open pass's call buffer; other objects only pass the request on to their
// children.
// @func 0x004A6CF8 HudQueueObjectDraw
void HudQueueObjectDraw(ape::world::ApeObj* object, bool recurse)
{
    if (!object)
        return;
    ape::ApeCallBuffer* calls = (g_game && g_game->openPassBuffers) ? g_game->openPassBuffers->current : nullptr;
    const uint32_t type = object->GetType();
    if (calls && (type == ape::world::kObjType_GeomInstance || type == ape::world::kObjType_EmitterInstance)) {
        calls->Push([](void* obj) { ape::world::DrawObjectCallback(static_cast<ape::world::ApeRenderObj*>(obj)); },
                    object);
    }
    if (!recurse)
        return;
    for (ape::world::ApeObj* child = object->GetFirstChild(); child; child = child->GetNextSibling())
        HudQueueObjectDraw(child, recurse);
}
} // namespace hud
} // namespace sly

namespace sly {
namespace hud {
// Geometry with a non-zero alpha (+0xA8) is queued as a draw request at
// that alpha in its own bucket; emitter instances as emitter draws.
// @func 0x004A6DF0 HudQueueObjectDraw2
void HudQueueObjectDraw2(ape::world::ApeObj* object, bool recurse)
{
    if (!object)
        return;
    ape::ApeCallBuffer* calls = (g_game && g_game->openPassBuffers) ? g_game->openPassBuffers->current : nullptr;
    const uint32_t type = object->GetType();
    if (calls && type == ape::world::kObjType_GeomInstance && int8_t(object->m_byteA8) > 0) {
        auto* renderObj = static_cast<ape::world::ApeRenderObj*>(object);
        ape::world::ApeDrawRequest request;
        request.obj = renderObj;
        request.bucket = renderObj->m_lodField;
        request.materials = nullptr;
        request.flags = 0xFFFFFFFFu;
        request.lod = 0;
        request.alpha = object->m_byteA8;
        request.materialMode = ape::world::kDrawMaterials_Own;
        request.extraSize = 0;
        calls->PushWithData(&ape::world::DrawRequestCallback, &request, sizeof(request));
    } else if (calls && type == ape::world::kObjType_EmitterInstance) {
        calls->Push([](void* obj) {
            ape::world::DrawEmitterCallback(static_cast<ape::world::ApeEmitterInstance*>(obj));
        }, object);
    }
    if (!recurse)
        return;
    for (ape::world::ApeObj* child = object->GetFirstChild(); child; child = child->GetNextSibling())
        HudQueueObjectDraw2(child, recurse);
}
} // namespace hud
} // namespace sly
