// openTIT - Game world object: the parts owned by the game shell.
#include "sly/game/SlyGame.h"
#include "ape/anim/ApeAnimScriptObjectCommands.h"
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
#include "agl/AglDrawList.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/sys/ApeIff.h"
#include "sly/anim/AnimController.h"
#include "sly/anim/AnimStream.h"
#include "sly/game/FileStreaming.h"
#include "sly/game/GameMessages.h"
#include "sly/game/IffChunkHandlers.h"
#include "sly/game/LevelEditorPieces.h"
#include "sly/game/LevelFiles.h"
#include "sly/game/SAISettings.h"
#include "sly/game/SlyGameRender.h"
#include "sly/game/goals/JobManager.h"
#include "sly/levels/script/ScriptCommands.h"
#include "sly/tuning/GameTuning.h"

#include <cstdio>

namespace sly {

SlyGame* g_game = nullptr;

// sly/entity/EntityUpdateJobs.cpp (0x000CE0A8).
namespace entity { bool EntityModuleLevelStart(); }

namespace {

// IFF chunk handlers of the level files (GOAx goals, ENTx entities, LVLx
// level data) in the reader's handler shape.
template <bool (*Handler)(ape::iff::IffReader*)>
int ChunkAdapter(ape::iff::IffReader* reader, void* /*arg*/)
{
    return Handler(reader) ? 1 : 0;
}

constexpr uint32_t ChunkId(char a, char b, char c, char d)
{
    return (uint32_t(uint8_t(a)) << 24) | (uint32_t(uint8_t(b)) << 16) | (uint32_t(uint8_t(c)) << 8) | uint8_t(d);
}

// Stream types of the streamed files: animations, sound banks and the
// audio streams (which have their own file class).
constexpr uint32_t kStream_Animation = 0x63D1FAAAu;
constexpr uint32_t kStream_SoundBank = 0x3A15BFABu;
constexpr uint32_t kStream_Audio = 0x29B4652Fu;

void OnAnimationStreamed(uint32_t id, const char* name, const void* data, uint32_t size, void* /*user*/)
{
    anim::LoadAnimationFromMemory(id, name, data, int(size), false);
}
void OnAnimationDropped(uint32_t id, const char*, const void*, uint32_t, void*) { anim::UnloadAnimation(id); }
void OnSoundBankStreamed(uint32_t id, const char* name, const void* data, uint32_t size, void* /*user*/)
{
    audio::LoadSoundBank(id, name, const_cast<void*>(data), size);
}
void OnSoundBankDropped(uint32_t id, const char*, const void*, uint32_t, void*) { audio::UnloadSoundBank(id); }

void DrawPostProcessOverlaysCallback(void*) { DrawPostProcessOverlays(); }

// Draw list sizes of the frame ring.
constexpr size_t kFrameListBytes = 0x20000;
constexpr uint32_t kFrameListVertices = 0xC000;

} // namespace

// @func 0x0045CC18 SlyGame::SlyGame
// The game world: the members start out as declared (players, view
// pointers, fades and ramps, callback lists; the autosave timer at
// Game.AutoSaveTimeMin), then the render targets, the anim script
// prototypes, the level definition loaders and chunk handlers, the stream
// types, the game managers and the frame ring are set up.
SlyGame::SlyGame(uint8_t initialState)
    : gameplay::StateMachine(4, 0x80, initialState),
      previousMainState(initialState),
      requestedMainState(initialState)
{
    autoSaveTimer = float(g_gameAutoSaveTimeMin);
    listener = ape::world::kWorldIdentity;
    cutsceneQueue.Init(4, nullptr, true);

    CreateRenderTargets();
    RegisterScriptPrototypes();
    RegisterLevelLoaders();
    CreateManagers();

    frameRing = new FrameRing(kFrameListBytes, kFrameListVertices);
}

SlyGame::FrameRing::FrameRing(size_t bytes, uint32_t vertices)
{
    for (agl::AglDrawList*& list : lists)
        list = new agl::AglDrawList(bytes, vertices, 1, true);
    current = lists[0];
}

DialogState::DialogState()
{
    speakers.Init(6, nullptr, true);
}

// The main view (scene, then the post-process overlays), the four split
// screen views ("SplitRender0".."3", no camera yet), and the three HUD
// views: "HUD_3D" (the HUD camera, also the GUI's 3D projection),
// "PostHUD_3D" (the full scene) and "PostHUD_2D" (the HUD camera).
void SlyGame::CreateRenderTargets()
{
    mainView = agl::AglRenderTarget::CreatePrimary(0, true);
    mainView->drawScene = DrawRendererScene;
    // The script commands on post-process effects work on this view.
    ape::GetAnimScriptObjectHooks().postProcView = mainView;
    mainView->AddRenderCallback(1, DrawPostProcessOverlaysCallback, nullptr, 0);
    // The main view's frame gets the morphological antialiasing pass.
    mainView->SetPostAntialias(true);

    for (int i = 0; i < kSplitViews; ++i) {
        splitViews[i] = agl::AglRenderTarget::CreatePrimary(0, false);
        splitViews[i]->drawScene = DrawRendererScene;
        std::snprintf(splitViews[i]->name, sizeof(splitViews[i]->name), "SplitRender%d", i);
        splitCameras[i] = nullptr;
    }
    for (agl::AglTexture*& texture : gadgetTextures)
        texture = nullptr;
    const float* cameraPos = g_uI3DCameraPos.Get();
    hudCameraPos = {cameraPos[0], cameraPos[1], cameraPos[2], 0.0f};

    hud3dView = agl::AglRenderTarget::CreatePrimary(2, false);
    std::snprintf(hud3dView->name, sizeof(hud3dView->name), "%s", "HUD_3D");
    hud3dView->drawScene = HudViewDrawScene;
    SetHudCamera(*this, *hud3dView);
    hud3dView->lodGroup = 1;
    ape::SetGui3dRenderTarget(hud3dView);

    postHud3dView = agl::AglRenderTarget::CreatePrimary(2, false);
    std::snprintf(postHud3dView->name, sizeof(postHud3dView->name), "%s", "PostHUD_3D");
    postHud3dView->drawScene = DrawFullScene;

    postHud2dView = agl::AglRenderTarget::CreatePrimary(2, false);
    std::snprintf(postHud2dView->name, sizeof(postHud2dView->name), "%s", "PostHUD_2D");
    postHud2dView->drawScene = HudViewDrawScene;
    SetHudCamera(*this, *postHud2dView);
    postHud2dView->lodGroup = 1;

    pendingLevelHash = 0;
    pendingLevel = 0;
    pendingLevelName[0] = '\0';
    field_128160 = 0;
}

// The engine's anim script built-ins and director chunks, then the game's
// script variables and commands (the console adds the 8 variables and 269
// command prototypes inline here).
void SlyGame::RegisterScriptPrototypes()
{
    ape::RegisterBuiltins();
    ape::RegisterDirectorChunkHandlers();
    levels::RegisterLevelScriptCommands();
}

// Level definitions: the engine's loaders and the game's per-level file
// lists (the string arena starts empty), the AR debug socket, the streamed
// file types, a clean game message registry, the entity module, the level
// editor pieces, the IFF chunks of goal, entity and level files, the
// stream/physics/animation chunks and the AI settings.
void SlyGame::RegisterLevelLoaders()
{
    ape::RegisterLevelDefXMLLoaders();
    GetLevelFileLists().ResetArena();
    ape::RegisterLevelDefXMLLoader("LevelData.Level.HavokFile", LoadLevelHavokFile, false);
    ape::RegisterLevelDefXMLLoader("LevelData.Level.HavokSkeletonFile", LoadLevelHavokSkeletonFile, false);
    ape::RegisterLevelDefXMLLoader("LevelData.Level.HavokAnimFile", LoadLevelHavokAnimFile, false);
    ape::RegisterLevelDefXMLLoader("LevelData.Level.HavokSkelMapFile", LoadLevelHavokSkelMapFile, false);
    ape::RegisterLevelDefXMLLoader("LevelData.Level.EntityFile", LoadLevelEntityFile, false);
    ape::RegisterLevelDefXMLLoader("LevelData.Level.GoalFile", LoadLevelGoalFile, false);
    ape::RegisterLevelDefXMLLoader("LevelData.Level.LevelParamsFile", LoadLevelParamsFile, false);

    gameplay::CreateBroadcastSocket();
    game::RegisterStreamType(kStream_Animation, OnAnimationStreamed, OnAnimationDropped, nullptr);
    game::RegisterStreamType(kStream_SoundBank, OnSoundBankStreamed, OnSoundBankDropped, nullptr);
    game::RegisterStreamType(kStream_Audio, nullptr, nullptr, game::AudioStreamFile::Create);
    ResetGameMessages();
    entity::EntityModuleLevelStart();
    ape::RegisterLevelDefXMLLoader("LevelData.Level.LevelEditor", ParseLevelEditorPieces, false);

    using ape::iff::RegisterChunkHandler;
    RegisterChunkHandler(ChunkId('G', 'O', 'A', 'F'), ChunkAdapter<ParseNestedChunk>, 0, nullptr, 0);
    RegisterChunkHandler(ChunkId('G', 'O', 'A', 'H'), ChunkAdapter<ReadGoalHeaderChunk>, 0, nullptr, 0);
    RegisterChunkHandler(ChunkId('G', 'O', 'A', 'D'), ChunkAdapter<IgnoreChunk>, 0, nullptr, 0);
    RegisterChunkHandler(ChunkId('E', 'N', 'T', 'F'), ChunkAdapter<ParseGuiChunkA>, 0, nullptr, 0);
    RegisterChunkHandler(ChunkId('E', 'N', 'T', 'H'), ChunkAdapter<ReadEntityHeaderChunk>, 0, nullptr, 0);
    RegisterChunkHandler(ChunkId('E', 'N', 'T', 'D'), ChunkAdapter<ReadEntityDataChunk>, 0, nullptr, 0);
    RegisterChunkHandler(ChunkId('L', 'V', 'L', 'F'), ChunkAdapter<ParseGuiChunkB>, 0, nullptr, 0);
    RegisterChunkHandler(ChunkId('L', 'V', 'L', 'H'), ChunkAdapter<ReadLevelHeaderChunk>, 0, nullptr, 0);
    RegisterChunkHandler(ChunkId('L', 'V', 'L', 'D'), ChunkAdapter<ReadLevelDataChunk>, 0, nullptr, 0);
    game::RegisterStreamChunkHandlers();
    new SAISettingManager(false);   // registers itself (g_saiSettingManager)
    anim::RegisterPhysicsChunkHandlers();
    anim::RegisterAnimChunkHandlers();
}

// The managers register themselves as the game's single instances.
void SlyGame::CreateManagers()
{
    new levels::ai::AIManager();
    new SpawnManager();
    new game::FxManager();
    new LaserManager();
    new game::JobManager();
    for (entity::Entity*& entity : pausedEntities)
        entity = nullptr;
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

// @func 0x007865FC SlyGame::ResetSaveData
void SlyGame::ResetSaveData()
{
    progress.Reset();
    game::ClearPendingCount(pendingCounts[0]);
    game::ClearNotifyPair(&pendingCounts[1]);
}

} // namespace sly
