// openTIT - HUD module hooks (stubs).
#include "sly/game/Upgrades.h"
#include "sly/game/hud/HudHooks.h"

#include "sly/game/Upgrades.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/SlyGame.h"
#include "sly/game/LevelParams.h"
#include "sly/game/goals/JobManager.h"

#include "ape/world/ApeObj.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDrawObject.h"
#include "ape/world/ApeInstances.h"
#include "ape/sys/ApeCallBuffer.h"
#include "sly/frame/FrameServices.h"

namespace sly {
namespace hud {

// TODO(0x0046C7B0 game world query)
bool HudPlacementEnabled() { return true; }
// TODO(0x0046B7A4 game world callback list)
void GameWorldRemoveHudCallback(HudObject*) {}
// TODO(racing minigame records, minigame +0x68)
entity::Entity* MinigameRacer(gameplay::Minigame*, uint32_t) { return nullptr; }
// TODO(0x0046B5F8 game world callback list)
void GameWorldAddHudCallback(HudObject*, int) {}
// TODO(game world player block +0x1078 / 0x004883C0)
bool PlayerHudColorAvailable() { return false; }
void PlayerHudColor(uint8_t out[4])
{
    out[0] = out[1] = out[2] = out[3] = 0xFF;
}
// TODO(job manager +0x50 object byte +0xA15)
void SetMinigameLinePending(bool) {}
// TODO(0x00446984 sound lookup in the HUD bank)
audio::SoundName* FindHudSound(uint32_t) { return nullptr; }
// TODO(0x0044C474)
void PlayHudSound(audio::SoundName*) {}
// TODO(application pad state)
bool ConfirmButtonPressed() { return false; }
void GameWorldContinue()
{
    if (g_game)
        g_game->ContinueAfterPrompt();
}
// TODO(ApeObj slot 14 clone / 0x00590FEC): world objects cannot be cloned
// yet; the element shares the template.
ape::world::ApeObj* HudCloneObject(ape::world::ApeObj* object)
{
    object->AddRef();
    return object;
}
void HudSetObjectLod(ape::world::ApeObj* object, uint32_t lod) { SetHierarchyLod(object, lod); }
// TODO(world object / script object bridge)
ape::ApeRefCounted* ObjectScriptRef(ape::world::ApeObj*) { return nullptr; }
// TODO(game world +0x1281E0 camera object)
ape::ApeRefCounted* GameCameraScriptRef() { return nullptr; }
// TODO(game world +0x128214)
bool HudFrameTimeFrozen() { return false; }
bool GameWorldInLoadingState() { return game::GameWorldState(1) == 12; }

int ProfileCoinCount(uint8_t profile) { return int(game::ProfileProgress(profile).coins); }
// TODO(game world +0x70)
int GameWorldCoins() { return 0; }
bool UpgradeBuy(uint32_t id) { return BuyUpgrade(id); }   // 0x0049E0DC
bool UpgradeAffordable(uint32_t id) { return CanBuyUpgrade(id); }   // 0x0049E268
// TODO(game world +0x1AC bit 1)
void GameWorldMarkAbilitiesChanged() {}

} // namespace hud
} // namespace sly

namespace sly {
namespace hud {
bool UpgradeUnlocked(uint32_t kind, uint32_t item) { return UpgradeOwned(kind, item); }
// TODO(game world +0x178/+0x17C/+0x180)
uint32_t EquippedUpgrade(uint32_t kind) { (void)kind; return 0; }
bool CostumeChoiceFree()
{
    return !g_game || !g_game->levelParams || (g_game->levelParams->flags & LevelParams::kFlag_FreeRoam) != 0;
}
// TODO(application player block word +0xB4 bit 15)
static bool s_appInputHeld = false;
bool AppInputHeld() { return s_appInputHeld; }
void SetAppInputHeld(bool held) { s_appInputHeld = held; }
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
