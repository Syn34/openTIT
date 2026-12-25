// openTIT - The game world's state machine handler (SlyGame::OnMessage,
// vtable slot 9): state entry and exit, the per-state updates of the level
// (main state 1) and the systems every frame runs afterwards. The front end
// (main state 0) and the movie states (2, 3) are in SlyGameFrontEnd.cpp.
//
// Main states (layer 0): 0 front end, 1 level, 2 a job's movies, 3 the end
// of an episode, 4 quit. Level sub states (layer 1): 0 start, 1 loading
// screen down, 2 play, 3 back from a cutscene camera, 5 player down,
// 6 reload, 7 travel, 8 speaker dialog, 9 summary, 10 job failed,
// 11 job finished, 12 modal box (movie pages).
#include "sly/game/SlyGameStates.h"
#include "sly/gameplay/WaveDistortion.h"

#include "agl/AglDisplay.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/level/ApeGui.h"
#include "ape/level/ApeGuiScript.h"
#include "ape/level/ApeLevelDef.h"
#include "ape/level/ApeLevelScene.h"
#include "ape/tuning/ApeTuning.h"
#include "ape/world/ApeRenderPasses.h"
#include "sly/LoadingScreen.h"
#include "sly/SlyApp.h"
#include "sly/anim/AnimController.h"
#include "sly/entity/Character.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/SAISettings.h"
#include "ape/level/ApeGuiFile.h"
#include "sly/components/Binocucom.h"
#include "sly/game/HavokMemory.h"
#include "sly/game/GameScripts.h"
#include "sly/game/Wind.h"
#include "ape/world/ApeBase.h"
#include "sly/game/FileStreaming.h"
#include "sly/game/FxManager.h"
#include "sly/game/GameMessages.h"
#include "sly/game/GameShellHooks.h"
#include "sly/game/GameStateHooks.h"
#include "sly/game/LevelFiles.h"
#include "sly/game/LevelParams.h"
#include "sly/game/Localization.h"
#include "sly/game/ObjectHelpers.h"
#include "ape/world/ApeObj.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/game/SlyGameStateData.h"
#include "sly/game/SoundZones.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/Subtitles.h"
#include "sly/game/SunAnimation.h"
#include "sly/game/goals/Goal.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudHideoutMenu.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/game/hud/HudPrompt.h"
#include "sly/game/hud/HudScreen.h"
#include "sly/components/TargetingComponent.h"
#include "sly/tuning/HudTuning.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/gameplay/Lasers.h"
#include "sly/gameplay/Minigame.h"
#include "sly/gameplay/ReturnTreasure.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/levels/ARServer.h"
#include "sly/levels/ai/AIController.h"
#include "sly/save/SaveGame.h"
#include "sly/tuning/GameTuning.h"

#include <cstring>

namespace sly {

namespace entity {
void RunEntityUpdates(float dt);
void StartEntityPostUpdateJob();
void RunEntityPostUpdates(float dt);
void StartEntityDeleteJob();
void FinishEntityDeleteJob();
void StartEntitySuspendJob();
void ApplyEntitySuspendJob();
void StartEntityUpdateJob();
} // namespace entity

namespace states {
namespace {

// The game's listener message of pause/level events and its arguments.
constexpr uint32_t kListen_Game = 0x846BF162u;
constexpr uint32_t kGameMsg_LevelLeave = ape::NameHash("OnResetLevel");
constexpr uint32_t kGameMsg_JobFailed = ape::NameHash("PauseEnabled");

// Item wheels of the characters (type 0x400 elements, 0x00F64D2C..0x00F64D38)
// and the other HUD elements the level states use. NOTE: names unknown.
constexpr uint32_t kWheelSly = ape::NameHash("WheelMenu_Costume");
constexpr uint32_t kWheelMurray = ape::NameHash("WheelMenu_Murray");
constexpr uint32_t kWheelBentley = ape::NameHash("WheelMenu_Bentley");
constexpr uint32_t kWheelOther = ape::NameHash("WheelMenu_Carmelita");
constexpr uint32_t kAutosaveElement = 0x39A21479u;   // 0x00F64D44 (the busy element)
constexpr uint32_t kQuickMenuElement = ape::NameHash("MapMenu");  // 0x00F64D48, type 0x10000
constexpr uint32_t kCutsceneScreen = ape::NameHash("RestartWipe");  // 0x00F64CF8
constexpr uint32_t kFailPrompt = ape::NameHash("JobFailScreen");  // 0x00F64D04, type 0x40
constexpr uint32_t kNoCostText = 0x0001447Bu;        // element of "$STR_COST_NOT_AVAILABLE"

// Character definition names (hash of the character's name).
constexpr uint32_t kChar_Sly = 0x00014120u;
constexpr uint32_t kChar_Bentley = ape::NameHash("Bentley");
constexpr uint32_t kChar_Murray = ape::NameHash("Murray");
constexpr uint32_t kChar_DF0611F9 = ape::NameHash("CarmelitaFox");  // NOTE: the fourth character; name unknown
// Bentley's gadget kind that allows his wheel. NOTE: name unknown.
constexpr uint32_t kGadget_CA2B983F = ape::NameHash("Binocucom_Bentley");
// Upgrade slot the item wheel needs (character byte +0x290 + 0x2B).
constexpr uint32_t kWheelUpgrade = 0x2B;
// Ability bit of the definition that allows the item wheel.
constexpr uint32_t kAbility_Wheel = 3;
// Entity type bit of the playable characters.
constexpr uint32_t kType_Character = 3;
// String list of the level definition with the entity files.
constexpr uint32_t kList_EntityFiles = ape::NameHash("Entity");
// Component of Bentley's wheel check.
constexpr uint32_t kComp_24 = 0x24;

// The hideout exit's "abandon the job" warning is up (0x010BB750).
bool g_abandonJobWarned = false;
// The level start is uncovering the screen (0x00F65F14); a reload (0x00F65F18)
// and a travel (0x00F65F19) are covering it.
bool g_levelStartUncovering = false;
bool g_reloadCovering = false;
bool g_travelCovering = false;

template <class T>
T* LayerBlock(SlyGame& game, uint32_t layer)
{
    return reinterpret_cast<T*>(game.StateData(layer));
}

hud::HudScreen* SwitchScreen()
{
    return static_cast<hud::HudScreen*>(hud::FindScreen(kScreen_Switch));
}

void Advance(SlyGame& game, uint32_t layer)
{
    game.ChangeState(layer, uint8_t(game.GetState(layer) + 1));
}

// The character of player block `index` when it is a playable character.
entity::Entity* PlayerCharacterOf(SlyGame& game, uint32_t index)
{
    entity::Entity* character = game.players[index].character;
    return character && character->HasTypeBit(kType_Character) ? character : nullptr;
}

void SetRootGuiVisible(const char* name, bool visible)
{
    if (ape::ApeGuiObject* object = ape::FindGuiObject(name, nullptr))
        object->SetVisible(visible);
}

} // namespace

// @func 0x00787B6C HudObject::IsGone
// @func 0x00787950 HudObject::IsGone (copy 2)
// @func 0x0078761C HudObject::IsGone (copy 3)
bool HudGone(const hud::HudObject* element)
{
    return (element->animState >> 1) == 0;
}

// @func 0x00787D2C HudObject::IsShown
bool HudShown(const hud::HudObject* element)
{
    return (element->animState >> 1) == 3;
}

// @func 0x00787648 HudObject::IsShowing
bool HudShowing(const hud::HudObject* element)
{
    const uint32_t state = element->animState >> 1;
    return state == 3 || state == 2;
}

// @func 0x007875D0 HudObject::IsBusy
bool HudBusy(const hud::HudObject* element)
{
    const uint32_t state = element->animState >> 1;
    return state == 3 || state == 2 || state == 4;
}

// The element's scene object is visible.
// @func 0x0074D8C0 HudObject::ObjectVisible
bool HudObjectVisible(const hud::HudObject* element)
{
    return element->object && hud::ObjectVisible(element->object);
}

// @func 0x0078784C HudObject::ShownFlag
bool HudShownFlag(const hud::HudObject* element)
{
    return (element->stateFlags & hud::HudObject::kState_Shown) != 0;
}

// @func 0x00787864 HudObject::SetShownFlag
void SetHudShownFlag(hud::HudObject* element, bool on)
{
    element->stateFlags = (element->stateFlags & ~hud::HudObject::kState_Shown) |
                          (on ? hud::HudObject::kState_Shown : 0u);
}

// @func 0x00787504 HudHideoutMenu::IsEnabled
bool HideoutMenuEnabled(const hud::HudHideoutMenu* menu)
{
    return (menu->menuFlags & hud::HudHideoutMenu::kM_Enabled) != 0;
}

// NOTE: the bit is the minigame's kRun_HudHidden; the update only runs
// while it is set (the constructor and Begin set it).
// @func 0x007877AC Minigame::UpdateEnabled
bool MinigameActive(const gameplay::Minigame* minigame)
{
    return (minigame->runFlags & gameplay::Minigame::kRun_HudHidden) != 0;
}

// @func 0x0074DC34 Minigame::HasFlag
bool MinigameHasFlag(const gameplay::Minigame* minigame, uint32_t bit)
{
    return (minigame->flags1C & (1u << (bit & 31))) != 0;
}

// Covers the screen for a switch: the switch screen comes in (labels
// emptied), or the fade goes to black.
void CoverScreen(SlyGame& game, float fadeTime)
{
    if (hud::HudScreen* screen = SwitchScreen()) {
        screen->Open();
        ClearSwitchScreenLabels(screen);
    } else {
        game.screenFade.Start(fadeTime, ape::xml::Color8{0, 0, 0, 0}, ape::xml::Color8{0, 0, 0, 0xFF}, false, false);
    }
}

// The reverse: the switch screen leaves, or the fade comes back from black.
void UncoverScreen(SlyGame& game, float fadeTime)
{
    if (hud::HudScreen* screen = SwitchScreen())
        screen->Close();
    else
        game.screenFade.Start(fadeTime, ape::xml::Color8{0, 0, 0, 0xFF}, ape::xml::Color8{0, 0, 0, 0}, true, false);
}

bool ScreenCovered(SlyGame& game)
{
    if (const hud::HudObject* screen = SwitchScreen())
        return HudShown(screen);
    return game.Flag1282A0Clear();
}

bool ScreenUncovered(SlyGame& game)
{
    if (const hud::HudObject* screen = SwitchScreen())
        return HudGone(screen);
    return game.Flag1282A0Clear();
}

// @func 0x004A82DC ClearSwitchScreenLabels
void ClearSwitchScreenLabels(hud::HudScreen* screen)
{
    if (screen)
        screen->ClearLabels();
}

// Writes the profile's notification pair back into the save data.
// NOTE: the console keeps the pair at +0x1029 + 2 * profile, inside the
// pending counter bytes, and addresses the progress record of the profile
// (0xFD8 bytes apart); the port has the one record.
// @func 0x00787964 StoreNotifyPair
void StoreNotifyPair(SlyGame& game, uint8_t profile)
{
    game.progress.SetNotifyPair(&game.pendingCounts[(1 + 2 * profile) & 6]);
}

// The pending counter of the profile is dropped and its notification pair
// is written back into the save data.
void CommitProfileCounters(SlyGame& game)
{
    const uint8_t profile = game.players[0].index & 7;
    game::ClearPendingCount(game.pendingCounts[profile]);
    StoreNotifyPair(game, profile);
}

void RunLevelScript(uint32_t name)
{
    if (ape::ApeAnimScriptInstance* script = StartObjectScript(name, nullptr, 0, true))
        script->Update(1.0f / 60.0f);
}

// @func 0x00465F98 SlyGame::ReadyForMovie
bool ReadyForMovie(SlyGame& game)
{
    (void)game;
    if (!MovieSystemBusy())
        return true;
    if (MovieFramesReleased())
        SetMovieReleased(false);
    return false;
}

// The movie fills the display height and is centred horizontally; the job
// manager unlocks it for the extras menu.
// @func 0x00466008 SlyGame::PlayGuiMovie
void* PlayGuiMovie(SlyGame& game, const char* path, int32_t voLanguage, int32_t volume)
{
    (void)game;
    if (MovieSystemBusy())
        return nullptr;
    if (path)
        game::UnlockByKey(ape::HashNameNoCase(path));
    void* movie = GuiMovieCreate(path, voLanguage, volume);
    if (!movie)
        return nullptr;
    const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
    uint32_t width = 0;
    uint32_t height = 1;
    GuiMovieSize(movie, &width, &height);
    const float scale = float(display.height) / float(height);
    GuiMovieSetPosition(movie, int32_t(-(scale * float(width) - float(display.width)) * 0.5f), 0);
    GuiMovieSetScale(movie, scale);
    return movie;
}

// @func 0x0046617C SlyGame::StopGuiMovie
void StopGuiMovie(SlyGame& game, void* movie, bool more)
{
    (void)game;
    if (movie)
        GuiMovieDestroy(movie);
    ResetMovieMemory();
    if (!more)
        SetMovieReleased(true);
}

} // namespace states

using namespace states;

// -- per-frame systems -----------------------------------------------------------------

// Everything after the state updates: sequencer and cutscenes, AI, gadgets,
// streaming, the minigame, economy, track player, play logic, HUD, job
// manager, entity jobs, spawning, scripts, lasers, animation streaming,
// game messages, subtitles, callbacks, the level world and the deletion of
// dead entities.
static void UpdateFrameSystems(SlyGame& game, float dt)
{
    const uint8_t sub = game.GetState(1);
    const bool noTransition = game.transition == 0;
    const bool levelRunning = noTransition && sub != 6 && sub != 0;
    const uint32_t debugFlags = uint32_t(g_debugModuleFlags.Get());
    const bool entitiesOn = !(debugFlags & 1);
    const bool worldHeld = (game.worldFlags & 2) != 0;

    if (levelRunning) {
        gameplay::UpdateSequencer(dt);
        game.UpdateCutsceneQueue(0.0f);
    }
    levels::ai::GetAIManager()->Tick(dt);
    UpdateGadgetsIdle(dt);
    game::UpdateFileStreaming();

    // The minigame runs while the level plays and no menu is up.
    auto* hideoutMenu = static_cast<hud::HudHideoutMenu*>(hud::FindActiveMenu());
    auto minigameRuns = [&]() {
        return levelRunning && sub != 1 && sub != 0x0C && (!hideoutMenu || !HideoutMenuEnabled(hideoutMenu)) &&
               game.menu == 0 && game.minigame && MinigameActive(game.minigame);
    };
    if (minigameRuns())
        game.minigame->Update(dt);
    UpdateEconomyTimers(dt);
    if (game.trackPlayer)
        TrackPlayerUpdate(game.trackPlayer, dt);
    if (noTransition && game.cutsceneQueue.Count() == 0 && game.GetState(0) == 1 && sub == 2)
        game.UpdatePlay(dt);
    hud::UpdateHud(dt / game.TimeScale());
    game::GetJobManager()->UpdatePendingStart();

    if (entitiesOn) {
        if (!worldHeld) {
            if (game.climbHighlightsEnabled) {
                for (uint32_t i = 0; i < game.localPlayerCount; ++i) {
                    if (entity::Entity* character = PlayerCharacterOf(game, i))
                        CharacterPreUpdate(character);
                }
            }
            entity::RunEntityUpdates(dt);
            entity::StartEntityPostUpdateJob();
        } else {
            UpdateGadgetViewEntities(dt);
        }
    }
    const uint8_t main = game.GetState(0);
    if (noTransition && game.cutsceneQueue.Count() == 0 && (main == 0 || (main == 1 && (sub == 2 || sub == 1)))) {
        JobManagerUpdateGoals(dt);
        JobManagerUpdateGoalHud();
    }
    if (main == 1 && sub != 0 && sub != 1)
        JobManagerCheckJobEnd();
    if (levelRunning)
        g_spawnManager->Update(game.FrameTime());
    if (noTransition && !(debugFlags & 2) && (main != 1 || (sub != 6 && sub != 0))) {
        game.UpdateCutsceneQueue(dt);
        if (!(game.worldFlags & 8))
            ape::ApeAnimScriptInstance::UpdateAll(dt);
    }
    if (noTransition)
        GetLaserManager()->Update(dt);
    if (!(debugFlags & 0x10) && !(game.worldFlags & 4) && game.animStreamer)
        AnimStreamerUpdate(game.animStreamer, dt);
    if (entitiesOn) {
        if (!worldHeld) {
            entity::RunEntityPostUpdates(dt);
            DispatchGameMessages();
            entity::StartEntitySuspendJob();
            entity::StartEntityDeleteJob();
        } else {
            PostUpdateGadgetViewEntities(dt);
        }
    }
    UpdateSubtitle(dt);
    if (game.animStreamer)
        AnimStreamerEndFrame(game.animStreamer);
    if (minigameRuns())
        game.minigame->LateUpdate(dt);
    if (!(debugFlags & 0x10)) {
        anim::AnimFrameHook();
        anim::BuildPendingPoses(dt);
        AnimFinishPoses();
    }
    game.RunCallbacks(0, dt, true);
    game.RunCallbacks(1, dt, true);
    levels::ai::GetAIManager()->PrunePriorityTargets();
    GetLaserManager()->ApplyBeams();
    GetLaserManager()->DispatchBeamQueries();
    FxManagerUpdate(dt);
    game.RunCallbacks(2, dt, true);
    if (game.timeSource)
        ApplyTimeSourceView(*game.timeSource);
    if (sub != 0x0C) {
        const bool showGui = !g_debugNoHUD.Get();
        SetRootGuiVisible("InGame", showGui);
        SetRootGuiVisible("Common", showGui);
    }
    if (!(debugFlags & 8) && game.levelWorld) {
        WaitForPhysicsStep();
        game.levelWorld->Update(dt, nullptr);
    }
    game.RunCallbacks(3, dt, true);
    entity::ApplyEntitySuspendJob();
    entity::FinishEntityDeleteJob();
    if (entitiesOn && !worldHeld)
        entity::StartEntityUpdateJob();
}

// -- level sub states ----------------------------------------------------------------------

namespace {

// The character a local player plays at level start: the level's player
// list (in the level parameters' mode 1), the tracked goal's or running
// job's character, the character of the goal's first checkpoint, the
// pending character name, or the level's list.
uint32_t StartCharacterFor(SlyGame& game, uint32_t index, uint32_t current)
{
    const LevelParams* params = game.levelParams;
    game::JobManager* jobs = game::GetJobManager();
    const game::Episode* job = jobs->instance;
    const goals::Goal* goal = jobs->trackedGoal;
    const char* listed = (params && index < params->PlayerCount()) ? params->Player(index).defName : nullptr;
    if (params && game.LevelParamsMode1() && listed && listed[0])
        return ape::HashNameNoCase(listed);

    const bool checkpointCharacter = goal && (goal->flags & 0x20);
    const bool goalCharacter = goal && !checkpointCharacter && goal->associatedDef != 0;
    const bool jobCharacter = !checkpointCharacter && !goalCharacter && job && job->associatedDef != 0;
    if (goalCharacter || jobCharacter)
        return (goal && goal->associatedDef) ? goal->associatedDef : job->associatedDef;
    if (checkpointCharacter)
        return goal->Checkpoint(0);
    if (game.pendingLevelName[0])
        return ape::HashNameNoCase(game.pendingLevelName);
    if (listed && listed[0])
        return ape::HashNameNoCase(listed);
    return current;
}

// Sub state 0: the level starts (step 0: the level's game mode, camera,
// entities, AI, lasers, scripts, players, spawners, goals, then the screen
// is uncovered) and hands over to sub state 1 (step 1).
void UpdateLevelStart(SlyGame& game)
{
    const int step = game.GetState(2);
    if (step == 1) {
        if (!g_levelStartUncovering)
            return;
        audio::SetPauseAll(false);
        if (const audio::MixState* mix = audio::FindMixState(kScreen_PlainLoading))
            audio::RemoveMixState(mix, 0.1f);
        if ((game.flags1C >> 6) == 1)
            game.stateFlags |= 0x08;
        game::SetPlayersTargeting(true);
        const LevelParams* params = game.levelParams;
        if (!params || !(params->flags & 0x00400000u))
            game.ShowLevelHeadline(false);
        game.flags2D &= ~0x10;
        const uint8_t restarted = game.StateData(1)[0];
        game.ChangeState(1, 1);
        game.StateData(1)[0] = restarted;
        return;
    }
    if (step != 0)
        return;

    LevelParams* params = game.levelParams;
    if (!game.minigame && params) {
        switch (params->field_1544) {
        case LevelParams::kMechanic_SparkRunner: game.SetMinigame(CreateSparkRunnerGame(game)); break;
        case LevelParams::kMechanic_SystemCracker: game.SetMinigame(CreateSystemCrackerGame(game, &params->mechanic)); break;
        case LevelParams::kMechanic_AlterEgo: game.SetMinigame(CreateAlterEgoGame(game, &params->mechanic)); break;
        default: break;
        }
    }
    game.flags2E |= 0xC0;
    game.field_128590 = 0;
    game.timeScaleA = 1.0f;
    game.timeScaleATarget = -1.0f;
    game.timeScaleB = 1.0f;
    game.timeScaleBTarget = -1.0f;
    game.field_12859C = 0;
    game.RequestBlend(0.0f, 0.0f, 0.0f, uint32_t(g_gamePauseScreenBlurDepth.Get()), true);
    game.blur.Update(0.0f);
    game.desaturation.Reset();
    game.screenFade.Stop();
    game.climbHighlightsEnabled = (!game.minigame || !MinigameHasFlag(game.minigame, 1)) ? 1 : 0;
    audio::SetPauseAll(true);
    if (const audio::MixState* mix = audio::FindMixState(kScreen_PlainLoading))
        audio::PushMixState(mix, 0.0f);

    game.camera = CreateDefaultGameCamera(game.mainView);
    if (game.camera)
        game.camera->SetRenderEnabled(true);
    game::LoadStreamGroupNow(game::RunningLevelJobValue());
    entity::SpawnLevelEntities();
    if (!(g_debugModuleFlags.Get() & 1) && !(game.worldFlags & 2))
        entity::StartEntityUpdateJob();
    game.SetWorldFlags(2, false);
    game.SetWorldFlags(4, false);
    GadgetsLevelSetup();
    game.SetListenerCameraWeight(g_audioDefaultListenerPosCameraWeight.Get(), 0.0f, 0.0f);
    GetLaserManager()->StartLevel();
    levels::ai::GetAIManager()->ResolveJumpLinks();
    if (game.trackPlayer)
        TrackPlayerLevelStart(game.trackPlayer);
    RunLevelScript(params ? params->hash1578 : 0);

    for (uint32_t i = 0; i < game.localPlayerCount; ++i)
        game.players[i].characterDef = StartCharacterFor(game, i, game.players[i].characterDef);
    game.SpawnPlayers();
    g_spawnManager->PrepareLevel();
    RunLevelScript(params ? params->hash157C : 0);
    JobManagerStartLevelGoals();
    hud::StartLifetimeScripts();
    g_spawnManager->Start();
    game::JobManager* jobs = game::GetJobManager();
    jobs->PrepareGoalScripts();
    g_abandonJobWarned = false;
    RunLevelScript(params ? params->hash1574 : 0);
    if (game.minigame)
        game.minigame->Begin();
    jobs->SpawnCollectibles();
    if (params && (params->flags & 0x08000000u) && !game.returnTreasure)
        game.returnTreasure = new gameplay::ReturnTreasureMicrogame();
    game.SetUpWindowSilhouettes();
    g_spawnManager->Update(0.0f);
    game.RefreshContextualMarker(0);

    // Uncover the screen: after a reload or a restart (blur fading out) the
    // switch screen leaves; on a first start the pause screen leaves when it
    // is up.
    const uint8_t* data = game.StateData(1);
    const float fadeTime = g_gameLevelFadeTime.Get();
    if (data[1] != 0) {
        UncoverScreen(game, fadeTime);
    } else if (data[2] != 0) {
        game.RequestBlend(g_gameJobFailScreenBlurIntensity.Get(), 0.0f, g_gameJobFailScreenBlurOutroDuration.Get(),
                          uint32_t(g_gameJobFailScreenBlurDepth.Get()), true);
        UncoverScreen(game, fadeTime);
    } else {
        if (hud::HudScreen* screen = SwitchScreen())
            screen->locked = false;
        if (auto* pause = static_cast<hud::HudScreen*>(hud::FindScreen(kScreen_Pause))) {
            pause->Close();
            SwitchScreen()->Refresh();
        } else {
            UncoverScreen(game, fadeTime);
        }
    }
    if ((game.stateFlags & 0x80) && g_game->SubState() == 1)
        g_game->SetSubState(2);
    game.stateFlags &= ~0x02;
    Advance(game, 2);
    g_levelStartUncovering = true;
}

// Sub state 1: the loading screen goes once its thread is done; the
// loading screens (or the switch screen after a reload) leave and play
// starts.
void UpdateLoadingDone(SlyGame& game)
{
    LoadingScreenStop();
    if (LoadingScreenThreadRunning())
        return;
    SetAppLoading(false);
    agl::GetDisplaySettings().postProcessEnabled = true;
    ape::world::SetReflectionPassesEnabled(true);
    if (game.StateData(1)[0] == 0) {
        if (auto* plain = static_cast<hud::HudScreen*>(hud::FindScreen(kScreen_PlainLoading)))
            plain->Close();
        if (auto* loading = static_cast<hud::HudScreen*>(hud::FindScreen(kScreen_Loading)))
            loading->Close();
    } else if (hud::HudScreen* screen = SwitchScreen()) {
        screen->Close();
    }
    game.ChangeState(1, 2);
}

// The item wheel of the player's character, once the button was held long
// enough: Sly's needs his wheel upgrade (a locked one says so), Bentley's
// his hacking gadget idle, the others always open. True when one opened.
bool TryOpenItemWheel(SlyGame& game)
{
    hud::HudObject*& wheel = hud::Hud().openWheel;
    if (wheel && !(HudGone(wheel) && !HudWheelLocked(wheel)))
        return false;
    if (game.menu != 0)
        return false;
    entity::Entity* character = game.players[0].character;
    if (!character)
        return false;
    entity::EntityComponent* gadget = entity::EntityGadget(character);
    if (gadget && GadgetSelection(gadget) != 0)
        return false;
    if (!character->HasTypeBit(kType_Character) || !character->def || !CharacterDefHasAbility(character, kAbility_Wheel))
        return false;

    const uint32_t name = CharacterDefName(character);
    if (name == kChar_Sly || character->HasClass20()) {
        game::JobManager* jobs = game::GetJobManager();
        if (CharacterCanOpenWheel(character) && (!jobs->currentJob || jobs->CountFlaggedJobs() != 0)) {
            if (CharacterUpgradeReady(character, kWheelUpgrade))
                wheel = hud::FindWheel(kWheelSly);
            else if (CharacterUpgradeLocked(character, kWheelUpgrade))
                hud::ShowTextByName(-1.0f, kNoCostText, "$STR_COST_NOT_AVAILABLE", true);
        }
    } else if (name == kChar_Bentley) {
        entity::EntityComponent* busy = character->GetComponent(kComp_24, 0);
        if (gadget && GadgetKind(gadget) == kGadget_CA2B983F && busy && Component24Busy(busy) == 0)
            wheel = hud::FindWheel(kWheelBentley);
    } else if (name == kChar_Murray) {
        wheel = hud::FindWheel(kWheelMurray);
    } else if (name == kChar_DF0611F9) {
        wheel = hud::FindWheel(kWheelOther);
    }
    if (!wheel)
        return false;
    game.previousActivePlayer = game.activePlayer;
    game.activePlayer = 0;
    game.OpenMenu(1, 0);
    return true;
}

// Sub state 2: play. The HUD meters come in once the screen is uncovered
// (and the gadget grid notice shows once), the power meter recharges, a
// restart request reloads the level (sub state 6), a dead player character
// sends the game to sub state 5, and the quick menu or the item wheel open
// on their buttons. False ends the frame (or repeats the update after a
// state change).
bool UpdatePlay(SlyGame& game, float dt, bool& endFrame)
{
    if (g_levelStartUncovering && game.Flag1282A0Clear()) {
        g_levelStartUncovering = false;
        if (game.cutsceneQueue.Count() == 0) {
            hud::HudManagerState& hud = hud::Hud();
            if (hud.meterB)
                static_cast<hud::HudMeter*>(hud.meterB)->Show();
            if (hud.meterA) {
                hud.meterA->EnterStack();
                static_cast<hud::HudMeter*>(hud.meterA)->Show();
            }
        }
        if ((game.progress.notifyBits & 2) && game.levelParams && (game.levelParams->flags & 0x08000000u)) {
            g_game->ShowPrompt(nullptr, "$HUD_PROMPT_GADGET_GRID_PS3", "$BUTTON_X $STR_CONTINUE", nullptr, nullptr,
                               nullptr, nullptr, true, true);
            game.progress.notifyBits &= ~2u;
        }
        game.field_1285A4 = 0;
    }

    if (game.localPlayerCount < 2 || game.players[0].meter > 0.0f) {
        game.players[0].UpdateMeter(dt);
        game.ShowPlayerPower(0);
    } else if (game.players[1].meter > 0.0f) {
        game.players[1].UpdateMeter(dt);
        game.ShowPlayerPower(1);
    }

    game.CheckPauseRequest();
    if (game.stateFlags & 0x40) {
        game.ChangeState(1, 6);
        game.StateData(1)[2] = (game.stateFlags & 0x20) ? 0 : 1;
        game.stateFlags &= ~0x60;
        return false;
    }
    for (uint32_t i = 0; i < game.localPlayerCount; ++i) {
        const entity::Entity* character = game.players[i].character;
        if (character && !(character->flags & entity::kEnt_Alive)) {
            game.ChangeState(1, 5);
            return false;
        }
    }

    if (!game.timeSource && game.cutsceneQueue.Count() == 0 &&
        (!game.minigame || MinigameHasFlag(game.minigame, 1))) {
        const AppPlayer& pad = GetAppRuntime().players[game.players[0].padIndex & 1];
        const bool quickPressed = (pad.inputFlags & 0x8000) && (pad.inputFlags & pad.inputMask & 0x8000);
        if (game.CanOpenMenu(false) && quickPressed) {
            hud::HudObject* quick = hud::FindMap(kQuickMenuElement);
            if (quick && !HudBusy(quick) && !HudObjectVisible(quick) && game.menu == 0) {
                entity::Entity* character = game.players[0].character;
                entity::EntityComponent* gadget = character ? entity::EntityGadget(character) : nullptr;
                const bool characterFree = character && (!gadget || GadgetSelection(gadget) == 0) &&
                                           (EntityStateOf(character, 0) != 0 || EntityStateOf(character, 1) != 7);
                if (characterFree || (game.minigame && MinigameHasFlag(game.minigame, 1))) {
                    game.previousActivePlayer = game.activePlayer;
                    game.activePlayer = 0;
                    game.OpenMenu(2, 0);
                    game.RecordLevelVisit();
                }
            }
        } else {
            entity::Entity* character = PlayerCharacterOf(game, 0);
            if (game.CanOpenMenu(false) && !game.minigame && character && ControlWheelButtonEnabled(character)) {
                game.wheelHoldTime += dt;
                if (g_hudWheelButtonHoldTime.Get() <= game.wheelHoldTime) {
                    game.wheelHoldTime = 0.0f;
                    if (TryOpenItemWheel(game)) {
                        endFrame = true;
                        return true;
                    }
                }
            } else {
                game.wheelHoldTime = 0.0f;
            }
        }
    }
    if (game.returnTreasure)
        game.returnTreasure->Update(dt);
    return true;
}

// Sub state 3: back from a cutscene camera. The cutscene screen comes in
// while the characters lose control, then leaves as they get it back
// (targeting and HUD prompts restored); the camera blends back and play
// resumes.
void UpdateCutsceneReturn(SlyGame& game)
{
    hud::HudScreen* screen = static_cast<hud::HudScreen*>(hud::FindScreen(kCutsceneScreen));
    switch (game.GetState(2)) {
    case 0:
        if (screen)
            screen->Open();
        for (uint32_t i = 0; i < game.localPlayerCount; ++i) {
            if (entity::Entity* character = PlayerCharacterOf(game, i))
                ControlSetEnabled(character, false);
        }
        Advance(game, 2);
        break;
    case 1:
        if (screen && !HudShown(screen))
            break;
        if (screen)
            screen->Close();
        for (uint32_t i = 0; i < game.localPlayerCount; ++i) {
            entity::Entity* character = PlayerCharacterOf(game, i);
            if (!character)
                continue;
            ControlSetEnabled(character, true);
            CharacterResumeFromCutscene(character);
            static_cast<entity::Character*>(character)->ShowHudPrompts(true);
            if (entity::EntityComponent* targeting = entity::EntityTargeting(character)) {
                TargetingSetFlag923(targeting, false);
                TargetingEnable(targeting, true, true);
                TargetingSetCarrying(targeting, false);
            }
        }
        Advance(game, 2);
        break;
    case 2:
        if (game.FramesInState(2) < 3) {
            if (entity::GameCamera* camera = game.camera) {
                camera->RestartBlend(-1.0f);
                camera->resetTimer = 0.1f;
            }
            game.camera->RefreshView();
            if (game.playerCameraMode)
                game.playerCameraMode->Activate();
        }
        if (screen && !HudGone(screen))
            break;
        game.ChangeState(1, 2);
        break;
    default:
        break;
    }
}

// Sub state 5: the player is down. The screen turns grey, then (after a
// moment, unless the data says to hurry) is covered and the level reloads.
void UpdatePlayerDown(SlyGame& game)
{
    const ape::xml::Color8 none{0, 0, 0, 0};
    switch (game.GetState(2)) {
    case 0:
        game.ResetPlayerHud();
        game.desaturation.Set(0.0f, 1.0f, 1.5f, none, none, 2, 0, false, -1);
        if (game.StateData(1)[0] == 0)
            Advance(game, 2);
        else
            game.ChangeState(2, 2);
        break;
    case 1:
        if (game.TimeInState(2) >= 1.5f)
            Advance(game, 2);
        break;
    case 2:
        game.ResetPlayerHud();
        CoverScreen(game, g_gameLevelFadeTime.Get());
        Advance(game, 2);
        break;
    case 3:
        if (ScreenCovered(game)) {
            game.desaturation.Reset();
            game.ChangeState(1, 6);
            game.StateData(1)[0] = 1;
        }
        break;
    default:
        break;
    }
}

// Sub state 6, step 3: everything of the level goes (the minigame, the time
// source, the dialog, the effects, the players' characters, the sequences,
// lasers, AI, sounds, entities, scripts, spawners, game messages); `unload`
// (state flag 0x10) unloads the level data instead of resetting it.
void UnloadLevelForReload(SlyGame& game, bool endMinigame)
{
    const bool unload = (game.stateFlags & 0x10) != 0;
    SlyGame::SetLetterbox(false);
    game.OpenMenu(0, 0);
    if (game.trackPlayer)
        TrackPlayerResetAll(game.trackPlayer);
    delete game.timeSource;
    game.timeSource = nullptr;
    game.ReleaseBorrowedEntities();
    if (game.minigame)
        game.minigame->Stop();
    game.EndSlowMotion();
    game.ClearFlag1282D8();
    game.EndDialog(false);
    RestoreSunLight();
    if (game.returnTreasure) {
        game.returnTreasure->Stop(false);
        game.returnTreasure->Shutdown();
        delete game.returnTreasure;
        game.returnTreasure = nullptr;
    }
    if (endMinigame)
        game.EndMinigame();
    for (ape::ApeTArray<WorldCallback>& list : game.callbackLists)
        list.Clear();
    game.ClearCutsceneQueue();
    game::GetJobManager()->CancelPendingStart();
    game::GetFxManager()->DeleteAll();
    for (GamePlayer& player : game.players)
        player.ReleaseCharacter();
    gameplay::ResetSequencer();
    game.camera = nullptr;
    delete game.playerCameraMode;
    game.playerCameraMode = nullptr;
    UnloadLasers();
    if (!unload)
        levels::ai::GetAIManager()->OnLevelStart();
    else
        levels::ai::GetAIManager()->OnLevelEnd();
    audio::StopForeignSounds();
    ResetEntities(unload);
    audio::ResetLevelAudio();
    game.SetListenerCameraWeight(g_audioDefaultListenerPosCameraWeight.Get(), 0.0f, 0.0f);
    ResetGameMessages();
    GadgetsLevelSetup();
    ape::ApeAnimScriptInstance::DestroyAllInstances();
    hud::DetachAnimScripts();
    hud::BeginFrameAll();
    if (!unload)
        g_spawnManager->Reset();
    else
        g_spawnManager->Unload();
    for (entity::Entity*& paused : game.pausedEntities)
        paused = nullptr;
    SetDarkScreen(0.0f, 1.0f, 1.0f, false);
}

// Sub state 6, step 6: the level comes back (auto-run scripts, HUD,
// streaming, tuning and entity files when unloaded) and starts over in sub
// state 0.
void ReloadLevel(SlyGame& game, uint8_t restartFlagA, uint8_t restartFlagB)
{
    const bool unload = (game.stateFlags & 0x10) != 0;
    if (unload)
        ape::ReloadLevelDirectors();
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0)) {
        library->Scripts().ForEach([](ape::ApeAnimScript* script) {
            if (script->IsAutoRun())
                ape::ApeAnimScriptInstance::Register(new ape::ApeAnimScriptInstance(script));
        });
    }
    if (!unload) {
        hud::ResetHudElements(true);
    } else {
        hud::UnloadHud();
        GadgetsResetDisplay();
    }
    hud::Hud().allEnabled = true;
    game::CancelNonCharacterGroups();
    PhysicsMemoryGarbageCollect();
    ResetWindGlobals();
    if (unload) {
        game::GetJobManager()->ReloadJobScripts();
        ape::LoadTuningFile("Scripts/Tuning.xml", false);
        if (game.levelDef) {
            const uint32_t count = game.levelDef->GetStringListCount(kList_EntityFiles);
            for (uint32_t i = 0; i < count; ++i)
                entity::LoadEntityFile(game.levelDef->GetStringFromList(kList_EntityFiles, i), 0xFE);
        }
        SettingManagerLevelReload();
        g_spawnManager->LinkGroups();   // NOTE: the console passes 1
        levels::ai::GetAIManager()->OnLevelLoaded();   // NOTE: the console passes 1
        hud::BuildHudElements();
    }
    if (hud::HudScreen* screen = SwitchScreen())
        screen->ShowIdle();
    game::GetJobManager()->OnLevelStart();
    game.stateFlags &= ~0x10;
    game.ChangeState(1, 0);
    game.ChangeState(2, 0);
    uint8_t* data = game.StateData(1);
    data[0] = 1;
    data[1] = restartFlagA;
    data[2] = restartFlagB;
}

// Sub state 6: the level reloads. Steps: 0 cover the screen (the level-leave
// message, the profile's counters, the AR server), 1 the loading screen GUI
// goes, 2 the loading screen comes up, 3 unload, 4 wait, 5 the animation
// streamer's figures, 6 reload. From step 3 on the frame runs with time
// stopped.
void UpdateReload(SlyGame& game, float& dt)
{
    const uint8_t* data = game.StateData(1);
    const uint8_t flagA = data[0];
    const uint8_t flagB = data[1];
    bool stopTime = true;
    switch (game.GetState(2)) {
    case 0:
        stopTime = false;
        if (flagA || flagB) {
            Advance(game, 2);
        } else if (!g_reloadCovering) {
            PostToListeners(nullptr, kListen_Game, kGameMsg_LevelLeave, 0);
            game.ResetPlayerHud();
            CoverScreen(game, g_gameFadeTime.Get());
            g_reloadCovering = true;
            if (data[2] == 0)
                CommitProfileCounters(game);
            if (game.arServer) {
                levels::ARRequestResend();
                levels::ARResetQueue();
            }
        } else if (ScreenCovered(game)) {
            Advance(game, 2);
            g_reloadCovering = false;
        }
        break;
    case 1:
        stopTime = false;
        Advance(game, 2);
        LoadingScreenGuiHide();
        AppRequestFrameCapture(1, LoadingScreenGuiResource());
        break;
    case 2:
        stopTime = false;
        Advance(game, 2);
        SetAppLoading(true);
        g_loadingScreenRequest = true;
        break;
    case 3:
        UnloadLevelForReload(game, flagB != 0);
        Advance(game, 2);
        break;
    case 4:
        Advance(game, 2);
        break;
    case 5:
        game.animStreamBytes = PhysicsBodyCount(game.animStreamer);
        game.animStreamField118 = PhysicsPhantomCount(game.animStreamer);
        Advance(game, 2);
        break;
    case 6:
        ReloadLevel(game, flagA, flagB);
        break;
    default:
        break;
    }
    if (stopTime)
        dt = 0.0f;
}

// Sub state 7: travel. A level other than the running one is requested
// (from the running episode's hub with a job running the player is asked
// first); for the running level the screen is covered, the player placed
// (switching character when a name is pending) and play resumes.
void UpdateTravel(SlyGame& game)
{
    auto* data = LayerBlock<TravelDialogData>(game, 1);
    const ape::Matrix34& transform = data->spawnObject ? data->spawnObject->GetWorld() : ape::world::kWorldIdentity;
    switch (game.GetState(2)) {
    case 0:
        if (data->level != 0 && data->level != game.pendingLevelHash) {
            if (data->levelName[0] == '\0')
                game.pendingLevelName[0] = '\0';
            else
                ape::StrNCopy(game.pendingLevelName, data->levelName, 0x40);
            if (game.pendingLevelHash == data->level) {
                game.RequestLevelRestart(false);
            } else if (CurrentHubLevel() != data->level || !game::GetJobManager()->instance) {
                game.RequestLevel(data->level, false);
                game.field_128160 = data->respawnPoint;
                if (data->keepCharacterName && game.pendingLevelName[0] == '\0' && game.pausedEntities[0])
                    ape::StrCopyBounded(game.pendingLevelName, game.pausedEntities[0]->def->name, 0x40);
            } else {
                g_game->ShowPrompt(g_game->players[0].character, "$HUD_PROMPT_HIDEOUT",
                                   "$BUTTON_X $STR_YES $BUTTON_CIRCLE $STR_NO",
                                   [](void*) { SlyGame::AcceptTravel(); }, nullptr,
                                   [](void*) { SlyGame::DeclineTravel(); }, nullptr, true, true);
            }
            break;
        }
        if (!g_travelCovering) {
            game.ResetPlayerHud();
            CoverScreen(game, g_gameFadeTime.Get());
            g_travelCovering = true;
        } else if (ScreenCovered(game)) {
            Advance(game, 2);
            g_travelCovering = false;
        }
        break;
    case 1:
        if (game.pendingLevelName[0] == '\0') {
            game.PlacePlayer(data->spawnSlot, transform);
        } else {
            game.SwitchPlayerCharacter(data->spawnSlot, ape::HashNameNoCase(game.pendingLevelName), &transform, false,
                                       false, false, false);
            game.pendingLevelName[0] = '\0';
        }
        game.AttachCameraToPlayer(0);
        Advance(game, 2);
        g_levelStartUncovering = true;
        break;
    case 2:
        if (g_levelStartUncovering) {
            UncoverScreen(game, g_gameFadeTime.Get());
            g_levelStartUncovering = false;
        } else if (ScreenUncovered(game)) {
            game.ChangeState(1, 2);
        }
        break;
    default:
        break;
    }
}

// Sub state 10: the job failed. Once no cutscene and no fail script runs,
// the screen turns to the fail colour and blurs, sequences and sounds stop
// and the fail prompt shows the goal's fail text.
bool UpdateJobFailed(SlyGame& game)
{
    if (game.GetState(2) != 0)
        return true;
    const char* failText = nullptr;
    std::memcpy(&failText, game.StateData(1), sizeof failText);
    if (auto* screen = static_cast<hud::HudScreen*>(hud::FindScreen(kCutsceneScreen)); screen && !HudGone(screen))
        screen->Close();
    CommitProfileCounters(game);
    game::JobManager* jobs = game::GetJobManager();
    if (g_game->cutsceneQueue.Count() != 0 || (jobs->failingGoal && !jobs->failingGoal->FailScriptsDone()))
        return true;
    auto* menu = static_cast<hud::HudHideoutMenu*>(hud::FindActiveMenu());
    if (!menu || !menu->SetGui("InGame.Menus.Dummy"))
        return true;

    game.ChangeState(2, 1);
    entity::Entity* character = game.players[0].character;
    entity::EntityComponent* gadget = character ? entity::EntityGadget(character) : nullptr;
    const bool hideCharacter = gadget && !GadgetCanStop(gadget);
    game.ResetPlayerHud();
    if (hideCharacter && game.players[0].character)
        EntitySetVisible(game.players[0].character, false);
    const ape::xml::Color8 none{0, 0, 0, 0};
    game.desaturation.Set(0.0f, 1.0f, 1.5f, none, g_gameJobFailScreenDesatColor.Get(), 2, 0, false, -1);
    game.RequestBlend(0.0f, g_gameJobFailScreenBlurIntensity.Get(), g_gameJobFailScreenBlurOutroDuration.Get(),
                      uint32_t(g_gameJobFailScreenBlurDepth.Get()), false);
    gameplay::ClearSequences();
    audio::StopAllSounds();
    PostToListeners(nullptr, kListen_Game, kGameMsg_JobFailed, 0);
    if (auto* prompt = static_cast<hud::HudPrompt*>(hud::FindFailPrompt(kFailPrompt))) {
        prompt->Show((failText && failText[0]) ? failText : "ADD GOAL FAIL MESSAGE");
        if (game.minigame)
            game.minigame->OnGamePaused(true);
    }
    return false;
}

// Sub state 12: the modal box plays its movie pages (a skip request after
// the skip delay ends a page; the subtitle GUI runs between its frames).
// After the last page the GUI roots and the HUD come back, the fade runs
// back in when asked, and play resumes (or the front end's pause).
void UpdateModalBox(SlyGame& game)
{
    const int step = game.GetState(2);
    if (step == 0) {
        hud::HudObject* screen = SwitchScreen();
        if (game.Flag1282A0Clear() && screen && HudGone(screen) && ReadyForMovie(game)) {
            game.OpenMenu(0, 0);
            game.StartModalPage();
            Advance(game, 2);
        }
        return;
    }
    if (step != 1)
        return;
    auto* data = LayerBlock<ModalBoxData>(game, 1);
    if (AnyPlayerRequestsSkip() && g_gameCutSceneSkipDelayTime.Get() < game.TimeInState(2))
        data->flags |= 0x40000000u;
    if (data->movie && data->subtitle && data->subtitleGui) {
        const uint32_t frame = GuiMovieFrame(data->movie);
        if (!(data->flags & 0x10000000u)) {
            if (uint32_t(data->subtitle->startFrame) <= frame) {
                ape::PlayGuiScript("Default_Init", data->subtitleGui, true, false);
                data->flags |= 0x10000000u;
            }
        } else if (uint32_t(data->subtitle->endFrame) < frame) {
            ape::PlayGuiScript("Default_Shutdown", data->subtitleGui, true, false);
            data->subtitle = nullptr;
        }
    }
    if (data->movie && !GuiMovieFinished(data->movie) && !(data->flags & 0x40000000u))
        return;

    data->flags &= ~0x40000000u;
    ++data->page;
    const bool more = data->page < data->pageCount;
    StopGuiMovie(game, data->movie, more);
    if (more) {
        game.StartModalPage();
        return;
    }
    SetRootGuiVisible("Common", true);
    SetRootGuiVisible("InGame", true);
    SetRootGuiVisible("FrontEnd", true);
    SetRootGuiVisible("LevelEditor", true);
    SetRootGuiVisible("ArtViewer", true);
    SetRootGuiVisible("BinkSubtitles", false);
    hud::SetAllEnabled(true, false);
    agl::GetDisplaySettings().postProcessEnabled = true;
    if (data->flags & 0x08000000u) {
        const ape::xml::Color8 from{data->colorA[0], data->colorA[1], data->colorA[2], data->colorA[3]};
        const ape::xml::Color8 to{data->colorB[0], data->colorB[1], data->colorB[2], data->colorB[3]};
        game.screenFade.Start(g_gameLevelFadeTime.Get(), from, to, (data->flags & 0x04000000u) != 0, false);
    }
    if (entity::Entity* character = PlayerCharacterOf(game, 0)) {
        if (entity::EntityComponent* body = character->GetComponent00())
            static_cast<components::PhysicsComponent*>(body)->SetBodyEnabled(true);
    }
    game.SetWorldFlags(1, false);
    game.SetWorldFlags(2, false);
    game.SetWorldFlags(4, false);
    audio::SetPauseAll(false);
    if (!(data->flags & 0x20000000u)) {
        if (data->flags & 0x02000000u)
            game.ShowLevelHeadline(true);
        game.ChangeState(1, 2);
    } else {
        game.ChangeState(1, 0x0B);
    }
    game.ChangeState(2, 0);
}

// The autosave indicator of the level: after a job (sub state word 2) the
// resume point is saved and the busy element shown; once the save is done
// (word 3) it goes again.
void UpdateAutosave(SlyGame& game)
{
    if (!(game.stateFlags & 0x80) || !hud::Find(kAutosaveElement))
        return;
    const uint32_t state = game.SubState();
    if (state == 2) {
        // PC: not under an open menu either, its save page may be saving.
        if (game.cutsceneQueue.Count() != 0 || game.menu != 0)
            return;
        game.SetSubState(0);
        if (game.pendingLevelHash != 0) {
            g_game->RecordResumePoint();
            game.AutoSaveAfterJob();
            hud::ShowBusyElement();
            game.SetSubState(3);
        }
    } else if (state == 3) {
        const int32_t result = AutoSaveGame(&game.progress, kSaveGameSize);
        if (result == kSave_Success || result == kSave_Failed) {
            game.SetSubState(0);
            if (game.flags2D & 0x08)
                hud::HideBusyElement();
        }
    }
}

} // namespace

// The level (main state 1). False repeats the update (a state changed);
// `skipSystems` ends the frame without the per-frame systems.
static bool UpdateLevel(SlyGame& game, float& dt, bool& skipSystems)
{
    UpdateAutosave(game);
    const float scaledDt = dt / game.TimeScale();
    if (!game.UpdateLevelGate(scaledDt)) {
        skipSystems = true;
        return true;
    }
    if (hud::HudObject* prompt = hud::FindFailPrompt(kFailPrompt); prompt && HudObjectVisible(prompt)) {
        game.UpdateWorld(dt / game.TimeScale());
        if (!HudGone(prompt)) {
            skipSystems = true;
            return true;
        }
    }

    switch (game.GetState(1)) {
    case 0x0C:
        UpdateModalBox(game);
        return true;
    case 0x0B:
        if (game.GetState(2) != 0)
            return true;
        if (!game::GetJobManager()->instance) {
            game.ChangeState(1, 2);
        } else if (game.cutsceneQueue.Count() == 0) {
            if (game.OnJobFinished()) {
                skipSystems = true;
                return true;
            }
        } else {
            game.CheckPauseRequest();
            if (game.stateFlags & 0x40) {
                game.ChangeState(1, 6);
                game.StateData(1)[2] = (game.stateFlags & 0x20) ? 0 : 1;
                game.stateFlags &= ~0x60;
            }
        }
        return true;
    case 0x0A:
        return UpdateJobFailed(game);
    case 9: {
        auto* menu = static_cast<hud::HudHideoutMenu*>(hud::FindActiveMenu());
        if (!menu || !menu->SetGui("InGame.Menus.Summary")) {
            game.ChangeState(0, 0);
            game.ChangeState(1, 7);
            skipSystems = true;
            return true;
        }
        audio::SetPauseAll(true);
        return false;
    }
    case 8: {
        const float step = dt / game.TimeScale();
        if (!game.UpdateSpeakerDialog(step)) {
            game.UpdateWorld(step);
            skipSystems = true;
        }
        return true;
    }
    case 7:
        UpdateTravel(game);
        return true;
    case 6:
        UpdateReload(game, dt);
        return true;
    case 5:
        UpdatePlayerDown(game);
        return true;
    case 3:
        UpdateCutsceneReturn(game);
        return true;
    case 2: {
        bool endFrame = false;
        const bool done = UpdatePlay(game, dt, endFrame);
        if (endFrame)
            skipSystems = true;
        return done;
    }
    case 1:
        UpdateLoadingDone(game);
        return true;
    case 0:
        UpdateLevelStart(game);
        return true;
    default:
        return true;
    }
}

// -- state entry and exit ---------------------------------------------------------------

// The frame interval follows the player's gadget view (30 Hz while it is
// up) and the debug switches; the gadget is told the view state and checked
// for its cutscene callback.
static void UpdateFrameInterval(SlyGame& game)
{
    uint32_t interval = 0;
    if (entity::Entity* character = game.players[0].character) {
        if (entity::EntityComponent* gadget = entity::EntityGadget(character)) {
            const bool viewUp = GadgetViewActive(gadget);
            interval = DefaultFrameInterval();   // PC: the console has 30 Hz while the view is up
            NotifyGadgetView(viewUp);
            GadgetCheckCutscene(gadget);
        }
    }
    if ((g_debugClockMax30Hz.Get() && game.GetState(0) != 0) || DebugForce30Hz())
        interval = 2;
    SetFrameInterval(interval);
}

static bool OnUpdate(SlyGame& game, float dt)
{
    UpdateFrameInterval(game);
    game.ApplyLevelDof();
    if (game.field_128208 >= 5.0f)
        ape::SendGuiEvent(0x0F, 0xFFFFFFFFu, ActiveHideoutMenuGui(), 0);

    // While a main-state transition runs only the per-frame systems update
    // (the front end keeps running on its way to the "FrontEnd" level).
    bool skipSystems = false;
    const bool skipStates =
        game.transition != 0 && (game.GetState(0) != 0 || game.pendingLevelHash != ape::NameHash("FrontEnd"));
    if (!skipStates) {
        const uint8_t main = game.GetState(0);
        if (main == 0) {
            if (!UpdateFrontEnd(game, dt, skipSystems))
                return false;
        } else if (main == 2 || main == 3) {
            UpdateMovieState(game);
        } else if (main == 1) {
            if (!UpdateLevel(game, dt, skipSystems))
                return false;
        }
    }
    if (!skipSystems)
        UpdateFrameSystems(game, dt);
    return true;
}

// Sub state entry: the front end picks the menu page of the sub state; in
// the level the reload state stops the pads' rumble.
static void OnEnterSubState(SlyGame& game)
{
    if (game.GetState(0) == 0) {
        EnterFrontEndSubState(game);
        return;
    }
    if (game.GetState(0) == 1 && game.GetState(1) == 6) {
        for (AppPlayer& player : GetAppRuntime().players) {
            player.StopRumble();
            player.SetRumblePaused(true);
        }
    }
}

// Leaving a state: the title element of the front end menu goes, the pads
// rumble again after a reload (as the vibration option says), and leaving a
// main state closes the switch screen's input and unloads (0x0047E578).
static void OnExitState(SlyGame& game, uint32_t layer, int oldState)
{
    if (layer < 2) {
        if (game.GetState(0) == 0 && game.GetState(1) == 7) {
            if (hud::HudObject* title = hud::Find(kFrontEndTitle))
                title->Show(false, true, false);
        }
        if (game.GetState(0) == 1 && game.GetState(1) == 6) {
            for (AppPlayer& player : GetAppRuntime().players)
                player.SetRumblePaused(!(game.settings.flags & GameSettings::kFlag_Vibration));
        }
    }
    if (layer != 0)
        return;
    if (hud::HudObject* menu = hud::FindActiveMenu())
        menu->SetActive(false);
    game.LeaveMainState(oldState);
}

// @func 0x00491710 SlyGame::OnMessage
bool SlyGame::OnMessage(const Message& message)
{
    switch (message.type) {
    case kMsg_Enter:
        if (message.layer == 0)
            EnterMainState(message.newState);
        else if (message.layer == 1)
            OnEnterSubState(*this);
        return true;
    case kMsg_Exit:
        OnExitState(*this, message.layer, message.state);
        return true;
    case kMsg_Update:
        return OnUpdate(*this, message.dt);
    default:
        return true;
    }
}

// Starts the modal box's current page: its movie (unlocked for the extras)
// plays over the hidden GUI with the HUD and post effects off, the player
// character's body and the world stopped (world flags 1, 2 and 4), and the
// movie's subtitle goes to the "BinkSubtitles" GUI. A page that cannot play
// is marked skipped.
// @func 0x0048E6F0 SlyGame::StartModalPage
void SlyGame::StartModalPage()
{
    auto* data = reinterpret_cast<ModalBoxData*>(StateData(1));
    const char* path = data->pages[data->page];
    if (path && path[0]) {
        data->movie = PlayGuiMovie(*this, path, VoiceOverLanguage(), ScaledVolume3());
        if (data->movie) {
            SetRootGuiVisible("Common", false);
            SetRootGuiVisible("InGame", false);
            SetRootGuiVisible("FrontEnd", false);
            SetRootGuiVisible("LevelEditor", false);
            SetRootGuiVisible("ArtViewer", false);
            SetRootGuiVisible("BinkSubtitles", false);
            hud::SetAllEnabled(false, false);
            agl::GetDisplaySettings().postProcessEnabled = false;
            if (entity::Entity* character = PlayerCharacterOf(*this, 0)) {
                if (entity::EntityComponent* body = character->GetComponent00())
                    static_cast<components::PhysicsComponent*>(body)->SetBodyEnabled(false);
            }
            worldFlags |= 7;
            const uint32_t key = ape::HashNameNoCase(path);
            data->flags &= ~0x10000000u;
            data->subtitle = game::FindMovieEntry(key);
            data->subtitleGui = ape::FindGuiObject("BinkSubtitles", nullptr);
            if (data->subtitleGui && data->subtitle) {
                ape::ApeGuiObject* text = ape::FindGuiObject("TextFrame.Text", data->subtitleGui);
                if (text && text->GetType() == ape::kGuiObject_Text)
                    text->SetText(data->subtitle->text, false);
            }
            game::UnlockByKey(key);
            return;
        }
    }
    data->flags |= 0x40000000u;
}

namespace {

// The interaction hint element (0x00F64D08) and the hideout warning
// (0x00F64CCC). NOTE: names unknown.
constexpr uint32_t kInteractHint = ape::NameHash("RightButtonAction");
constexpr uint32_t kAbandonJobWarning = ape::NameHash("Ticker");
// Upgrade slots of the interaction abilities (character bytes +0x2BC and
// +0x2BD): the second only works on entities of type bit 6 whose definition
// allows it.
constexpr uint32_t kUpgrade_Interact = 0x2C;
constexpr uint32_t kUpgrade_InteractAlt = 0x2D;
constexpr uint32_t kTargetKind_Interact = 3;

// The first target of the character's interaction list that it can use
// now, from a frame at its aim point.
entity::Entity* FindInteraction(entity::Entity* character, components::TargetingComponent* targeting, bool altOnly)
{
    ape::Matrix34 frame;
    ape::Matrix34FromRotationTranslation(frame, character->transform, character->GetAimPoint());
    for (entity::Entity* target = targeting->NextTarget(kTargetKind_Interact, nullptr); target;
         target = targeting->NextTarget(kTargetKind_Interact, target)) {
        auto* interaction = static_cast<entity::InteractionComponent*>(entity::EntityInteraction(target));
        if (!interaction)
            continue;
        if (altOnly && !(target->HasTypeBit(6) && DefAllowsAltInteraction(target->def)))
            continue;
        if (interaction->CanInteract(frame, character->GetComponent00()))
            return target;
    }
    return nullptr;
}

} // namespace

// Shows what a player character could interact with: the interaction hint
// with the target's text (the safehouse text for the job manager's exit
// entity), hidden again when nothing is in reach; and the warning that
// leaving through that exit abandons the running job.
// @func 0x0048FCC0 SlyGame::UpdatePlay
void SlyGame::UpdatePlay(float dt)
{
    (void)dt;
    game::JobManager* jobs = game::GetJobManager();
    for (uint32_t i = 0; i < g_game->localPlayerCount; ++i) {
        GamePlayer& player = g_game->players[i];
        entity::Entity* character = player.character;
        if (!character || !character->HasTypeBit(kType_Character) || !(character->classBits & 1))
            continue;
        const bool interact = CharacterUpgradeReady(character, kUpgrade_Interact);
        const bool interactAlt = CharacterUpgradeReady(character, kUpgrade_InteractAlt);
        if (!interact && !interactAlt)
            continue;
        components::TargetingComponent* targeting = CharacterTargetList(character);
        if (!targeting)
            continue;

        entity::Entity* target = nullptr;
        bool searched = false;
        const int state0 = EntityStateOf(character, 0);
        if (CharacterInteractEnabled(character) && (state0 != 0 || EntityStateOf(character, 1) != 6) &&
            (state0 != 7 || EntityStateOf(character, 1) != 8) && !(character->classBits & 0x8000)) {
            searched = true;
            target = FindInteraction(character, targeting, interactAlt && !interact);
        }
        if (!hud::Hud().allEnabled)
            continue;

        if (hud::HudObject* hint = hud::Find(kInteractHint)) {
            if (target && !HudShownFlag(hint)) {
                auto* interaction = static_cast<entity::InteractionComponent*>(entity::EntityInteraction(target));
                hud::SetFieldAnimPeriod(hint, -1.0f);
                const char* text = (interaction && interaction->text) ? interaction->text
                                                                      : g_uIInteractUIInteractMsg.Get();
                if (target == jobs->field_44)
                    text = g_uIInteractUIInteractSafehouseMsg.Get();
                hint->ShowText(-1.0f, text, true);
            } else if (!target && searched) {
                hint->Show(true, false, false);
            }
        }
        if (hud::HudObject* warning = hud::Find(kAbandonJobWarning)) {
            const bool wasWarned = g_abandonJobWarned;
            const bool warn = target && target == jobs->field_44 && jobs->instance;
            g_abandonJobWarned = warn;
            if (!wasWarned && warn) {
                static const uint8_t kNoTint[4] = {0, 0, 0, 0};
                warning->ShowText(0.0f, "$STR_HIDEOUT_ABANDONJOB_WARN", true, true, nullptr, kNoTint);
            } else if (!warn && wasWarned) {
                if (HudShownFlag(warning))
                    warning->Show(true, true, false);
                if (player.character) {
                    if (entity::EntityComponent* aim = entity::EntityTargeting(player.character))
                        TargetingSetFlag921(aim);
                }
            }
        }
    }
}

// Leaving a main state (not the movie states): the level's exit script
// runs, then everything the level held goes: track player, time source,
// borrowed entities, minigame, streaming groups, wind, ramps, dialog, sun,
// return-treasure game, callbacks, cutscenes, level parameters, characters,
// sequences, cameras, lasers, effects, AI, the menu sounds, entities, game
// messages, spawners, subtitles, HUD, GUI screens, animation streaming,
// level files, scripts, level audio, the level world, settings and the
// physics level; the menus close and the pads are released.
// @func 0x0047E578 SlyGame::LeaveMainState
void SlyGame::LeaveMainState(int oldState)
{
    if (oldState == 3 || oldState == 2)
        return;
    RunLevelScript(levelParams ? levelParams->hash1580 : 0);
    if (trackPlayer) {
        TrackPlayerDestroy(trackPlayer);
        trackPlayer = nullptr;
    }
    delete timeSource;
    timeSource = nullptr;
    ReleaseBorrowedEntities();
    if (minigame) {
        minigame->Stop();
        delete minigame;
        minigame = nullptr;
    }
    game::ClearStreamGroups();
    WorldClearLevelObjects();
    ResetWindGlobals();
    timeRamp.active = false;
    audioRamp.active = false;
    EndDialog(false);
    RestoreSunLight();
    if (returnTreasure) {
        returnTreasure->Stop(false);
        returnTreasure->Shutdown();
        delete returnTreasure;
        returnTreasure = nullptr;
    }
    for (ape::ApeTArray<WorldCallback>& list : callbackLists)
        list.Clear();
    ClearCutsceneQueue();
    game::GetJobManager()->CancelPendingStart();
    ReleaseLevelParams();
    for (GamePlayer& player : players)
        player.ReleaseCharacter();
    gameplay::ShutdownSequencer();
    camera = nullptr;
    for (entity::GameCamera*& view : splitCameras)
        view = nullptr;
    delete playerCameraMode;
    playerCameraMode = nullptr;
    GetLaserManager()->Unload();
    game::GetFxManager()->DeleteAll();
    levels::ai::GetAIManager()->Reset();
    ReleaseLevelArrays();
    for (audio::SoundName** sound : {&menuOpenSound, &pauseSound, &resumeSound, &field_1285F8, &menuPageSound,
                                     &field_128600, &toggleSound, &sliderSound, &sliderStopSound}) {
        audio::SoundNameRelease(*sound);
        *sound = nullptr;
    }
    audio::StopForeignSounds();
    ResetEntities(true);
    ResetGameMessages();
    g_spawnManager->Clear();
    ClearSubtitle();
    if (menu == 0x17 && !(flags2D & 1)) {
        ResumeFromPause();
        flags2D |= 1;
    }
    hud::UnloadHud();
    hud::Hud().allEnabled = true;
    components::BinocucomComponent::ForgetPowerMeter();
    field_128208 = 0.0f;
    ape::StopGuiScripts("", nullptr);
    if (guiScreens) {
        guiScreens->Release();
        guiScreens = nullptr;
    }
    AnimStreamingShutdown();
    if (animStreamer) {
        AnimStreamerDestroy(animStreamer);
        animStreamer = nullptr;
    }
    LevelFileLists& files = GetLevelFileLists();
    files.skeletonFiles.Release();
    files.skeletonIds.Release();
    files.skelMapFiles.Release();
    files.skelMapIds.Release();
    files.animFiles.Release();
    files.animIds.Release();
    ape::ApeAnimScriptInstance::DestroyAllInstances();
    ape::ApeAnimScriptLibrary::DestroyAll();
    audio::ShutdownLevelAudio();
    if (levelDef)
        levelDef->ClearStringLists();
    if (levelWorld) {
        levelWorld->Destroy();
        delete levelWorld;
        levelWorld = nullptr;
        levelDef = nullptr;
    }
    if (g_saiSettingManager)
        g_saiSettingManager->Clear();
    files.ResetArena();
    files.entityFiles.Release();
    files.levelParamsFile = nullptr;
    files.havokFiles.Release();
    PhysicsMemoryGarbageCollect();
    SetEngineUpdateMasks(0xFF);
    PhysicsLevelShutdown();
    HavokMemory::LevelShutdown();
    for (int i = 0; i < 2; ++i) {
        savedFocus[i] = nullptr;
        savedFocusPending[i] = 0;
    }
    menuFocus = nullptr;
    menuFocusPad = -1;
    for (AppPlayer& player : GetAppRuntime().players)
        player.SetMenuHold(false);
    SetDarkScreen(0.0f, 1.0f, 1.0f, false);
    gameplay::RippleGridRelease();
    OpenMenu(0, 0);
    audio::OnLevelAudioLeft();
}

} // namespace sly
