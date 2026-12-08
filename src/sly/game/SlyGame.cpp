// openTIT - Game world object: the parts owned by the game shell.
#include "sly/game/SlyGame.h"
#include "sly/game/EntityModuleApi.h"

#include "ape/core/ApeSystem.h"
#include "ape/level/ApeLevelDef.h"
#include "ape/world/ApeBase.h"
#include "sly/entity/Entity.h"
#include "sly/gameplay/ReturnTreasure.h"
#include "sly/gameplay/Minigame.h"
#include "sly/game/hud/HudManager.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglTexture.h"
#include "ape/level/ApeGui.h"
#include "ape/level/ApeGuiFile.h"
#include "ape/level/ApeGuiScript.h"
#include "ape/world/ApeScene.h"
#include "ape/xml/ApeStringTable.h"
#include "sly/entity/Awards.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/FxManager.h"
#include "sly/game/GameStateHooks.h"
#include "sly/game/HavokMemory.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/SunAnimation.h"
#include "sly/gameplay/DebugNetServer.h"
#include "sly/gameplay/Lasers.h"
#include "sly/levels/ai/AIController.h"
#include "sly/save/GameSettings.h"
#include "sly/trophy/TrophyManager.h"

namespace sly {

SlyGame* g_game = nullptr;

// TODO(0x0045CC18 SlyGame::SlyGame): besides the members (default
// initialisers here), the console constructor creates the render targets
// ("SplitRender%d", "HUD_3D", "PostHUD_3D", "PostHUD_2D"), registers the
// script variables and commands (sly::levels::RegisterLevelScriptCommands),
// the level definition loaders and IFF chunk handlers (GOAF/GOAH/GOAD,
// ENTF/ENTH/ENTD, LVLF/LVLH/LVLD), the stream types, and creates the job,
// effect, GUI and AI managers.
SlyGame::SlyGame(uint8_t initialState)
    : gameplay::StateMachine(4, 0x80, initialState),
      previousMainState(initialState),
      requestedMainState(initialState)
{
    listener = ape::world::kWorldIdentity;
    cutsceneQueue.Init(4, nullptr, true);
}

// @func 0x00466860 SlyGame::~SlyGame
// @func 0x00467004 SlyGame::~SlyGame (deleting)
// Leaves the states (saving "save.dat" first when the state flag asks for
// it), ends any dialog and the return-treasure game, then takes down the
// managers, the GUI, the strings, the render targets and textures, the audio
// and trophy systems and the level definitions.
SlyGame::~SlyGame()
{
    if (void* movie = HeldFrameObject())
        GuiMovieDestroy(movie);
    gameplay::StateMachine::SetState(0, kNoState);
    if (stateFlags & 0x80)
        SaveToLooseFile("save.dat", &progress, 0xFE0);
    EndDialog(false);
    RestoreSunLight();
    if (returnTreasure) {
        returnTreasure->Stop(false);
        returnTreasure->Shutdown();
        delete returnTreasure;
        returnTreasure = nullptr;
    }
    // NOTE: the cursor block 0x010B7834 is freed by its owner in the port.
    entity::ShutDownEntityModule();
    for (ape::ApeTArray<WorldCallback>& list : callbackLists)
        list.Clear();

    if (levels::ai::GetAIManager())
        levels::ai::ShutdownAISystems();
    delete g_spawnManager;
    delete game::GetFxManager();
    delete GetLaserManager();
    delete game::GetJobManager();

    if (guiScene) {
        ape::world::DestroyScene(guiScene);
        guiScene = nullptr;
    }
    ape::StopGuiScripts(0u, nullptr);
    if (guiScreens) {
        guiScreens->Release();
        guiScreens = nullptr;
    }
    if (guiCommon) {
        guiCommon->Release();
        guiCommon = nullptr;
    }
    ape::DestroyGuiObjects();
    field_128208 = 0.0f;
    delete strings;
    strings = nullptr;
    SaveSystemShutdown();
    ReleaseAwards();
    g_fadeObject = nullptr;

    for (agl::AglTexture*& texture : gadgetTextures) {
        if (texture) {
            texture->Release();
            texture = nullptr;
        }
    }
    agl::AglRenderTarget* views[] = {mainView,       hud3dView,      postHud3dView, postHud2dView,
                                     gadgetViews[0], gadgetViews[1], silhouetteView};
    for (agl::AglRenderTarget* view : views)
        if (view)
            view->Release();
    for (agl::AglRenderTarget* view : splitViews)
        if (view)
            view->Release();

    audio::StopAudioSystem();
    if (TrophyManager* trophies = TrophyManager::Instance()) {
        trophies->Shutdown();
        delete trophies;
    }
    ape::ShutdownLevelDefs();
    gameplay::ShutdownDebugNet();
    ClearGameContentDir();
    HavokMemory::Shutdown();

    for (GamePlayer& player : players)
        player.ReleaseCharacter();
}

// @func 0x0046B5DC SlyGame::GetState
uint8_t SlyGame::GetState(uint32_t layer) const
{
    return layer == 0 ? requestedMainState : m_states[layer];
}


void SlyGame::RequestMainState(uint8_t state)
{
    previousMainState = m_states[0];
    if (previousMainState == kNoState) {
        requestedMainState = state;
        previousMainState = state;
        gameplay::StateMachine::SetState(0, state);
        return;
    }
    requestedMainState = state;
    requestedSubState = 0;
    transition = kTransition_Start;
    transitionTime = 0.0f;
}

void SlyGame::RequestSubState(uint8_t state)
{
    previousMainState = m_states[0];
    if (InTransition())
        requestedSubState = state;
    else
        gameplay::StateMachine::SetState(1, state);
}

// @func 0x004665C0 SlyGame::ChangeState
bool SlyGame::ChangeState(uint32_t layer, uint8_t state)
{
    previousMainState = m_states[0];
    if (layer == 0 && previousMainState != kNoState && state != kNoState) {
        requestedMainState = state;
        requestedSubState = 0;
        transition = kTransition_Start;
        transitionTime = 0.0f;
        return true;
    }
    if (layer == 1 && InTransition()) {
        requestedSubState = state;
        return true;
    }
    if (layer == 0) {
        requestedMainState = state;
        previousMainState = state;
    }
    return gameplay::StateMachine::SetState(layer, state);
}

// @func 0x0047C530 SlyGame::SetMinigame
void SlyGame::SetMinigame(gameplay::Minigame* next)
{
    if (minigame) {
        minigame->Stop();
        delete minigame;
    }
    minigame = next;
}

// @func 0x0047C490 SlyGame::EndMinigame
void SlyGame::EndMinigame()
{
    if (!minigame)
        return;
    minigame->Stop();
    delete minigame;
    minigame = nullptr;
}

// @func 0x004897AC SlyGame::SetMinigameHudVisible
void SlyGame::SetMinigameHudVisible(bool visible)
{
    if (minigame)
        minigame->SetHudHidden(!visible);
}

// @func 0x0047BC40 SlyGame::SnapPlayerMeter
void SlyGame::SnapPlayerMeter(uint32_t /*player*/)
{
    hud::SnapMeterB();
}

// @func 0x0047BE60 SlyGame::SetPlayerMeterState
void SlyGame::SetPlayerMeterState(uint32_t /*player*/, bool on)
{
    hud::SetMeterBState(on);
}

// @func 0x0047C1F0 SlyGame::SnapMeterOf
void SlyGame::SnapMeterOf(const entity::Entity* owner)
{
    hud::SnapMeterOf(owner);
}

// @func 0x004896F8 SlyGame::RequestLevelRestart
void SlyGame::RequestLevelRestart(bool flag)
{
    stateFlags = uint8_t((stateFlags & ~0x20) | (flag ? 0x20 : 0) | 0x40);
}

// @func 0x0048A4C0 RequestLevelRestart
void RequestLevelRestart()
{
    g_game->RequestLevelRestart(false);
}

// @func 0x0048C82C SetLodYInfluence
void SetLodYInfluence(float influence)
{
    ape::g_engineConfig.lodYInfluence = influence;
}

// @func 0x0048C840 ApplyLevelLodYInfluence
void ApplyLevelLodYInfluence(const SlyGame& game)
{
    ape::g_engineConfig.lodYInfluence = game.levelDef ? game.levelDef->lodYInfluence : 1.0f;
}

// @func 0x0047C46C SlyGame::CurrentLevelName
const char* SlyGame::CurrentLevelName() const
{
    return levelDef ? levelDef->name : "";
}

// @func 0x00458B50 SlyGame::ResetFrameLists
void SlyGame::ResetFrameLists()
{
    for (int i = 0; i < kFrameListCount; ++i)
        callbackLists[kFirstFrameList + i].Clear();
}

// @func 0x0046B5F8 SlyGame::AddCallback
void SlyGame::AddCallback(int list, void* function, void* context, entity::Entity* owner)
{
    WorldCallback entry;
    entry.function = function;
    entry.context = context;
    entry.owner = owner;
    callbackLists[list].PushBack(entry);
}

// @func 0x0046B7A4 SlyGame::RemoveCallback
void SlyGame::RemoveCallback(int list, void* context, entity::Entity* owner)
{
    ape::ApeTArray<WorldCallback>& callbacks = callbackLists[list];
    for (size_t i = 0; i < callbacks.Count();) {
        if (callbacks[i].owner == owner && callbacks[i].context == context)
            callbacks.RemoveAtSwap(i);   // re-test the entry moved into slot i
        else
            ++i;
    }
}

// @func 0x0045900C SlyGame::RunCallbacks
void SlyGame::RunCallbacks(int list, float dt, bool clear)
{
    // NOTE: the console passes the frame time in a float register next to
    // the context; the port's callbacks take (unused, context) only.
    (void)dt;
    using Fn = void (*)(void* unused, void* context);
    ape::ApeTArray<WorldCallback>& callbacks = callbackLists[list];
    for (size_t i = 0; i < callbacks.Count(); ++i) {
        const WorldCallback& entry = callbacks[i];
        reinterpret_cast<Fn>(entry.function)(nullptr, entry.context);
    }
    if (clear)
        callbacks.Clear();
}

// @func 0x0046B6CC SlyGame::ForgetEntity
void SlyGame::ForgetEntity(entity::Entity* owner)
{
    for (ape::ApeTArray<WorldCallback>& callbacks : callbackLists) {
        for (size_t i = 0; i < callbacks.Count();) {
            if (callbacks[i].owner == owner)
                callbacks.RemoveAtSwap(i);
            else
                ++i;
        }
    }
}

} // namespace sly
