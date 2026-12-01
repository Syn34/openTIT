// openTIT - The game world's front end (main state 0) and movie states
// (2: a job's movies, 3: the end of an episode), parts of SlyGame::OnMessage
// (0x00491710).
//
// Front end sub states (layer 1): 0 start, 1 settings load (steps on layer
// 2), 2 to the logos, 3 language choice, 4 first settings save, 5 the Sony
// logo, 6 the developer splash movie, 7 title ("press start"), 8 main menu,
// 9 continue, 10 new game, 11 load game, 12..23 menu pages, 24/25 movie
// lists playing, 27 delete game, 28 prompt.
#include "sly/game/SlyGameStates.h"

#include "agl/AglDisplay.h"
#include "agl/AglResources.h"
#include "agl/AglTexture.h"
#include "ape/anim/ApeAnimScript.h"
#include "ape/core/ApeString.h"
#include "ape/level/ApeGui.h"
#include "ape/xml/ApeStringTable.h"
#include "sly/entity/Entity.h"
#include "sly/entity/GameCamera.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/FileStreaming.h"
#include "sly/game/GameScripts.h"
#include "sly/game/GameStateHooks.h"
#include "sly/game/Localization.h"
#include "sly/game/SlyGameStateData.h"
#include "sly/game/SoundZones.h"
#include "sly/game/SystemMessages.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudElement.h"
#include "sly/game/hud/HudHideoutMenu.h"
#include "sly/game/hud/HudHooks.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/LoadingScreen.h"
#include "sly/game/hud/HudScreen.h"
#include "sly/entity/Awards.h"
#include "sly/game/hud/HudManager.h"
#include "sly/entity/SaveMessages.h"
#include "sly/save/SaveGame.h"
#include "sly/tuning/GameTuning.h"

#include <cstring>

namespace sly {

extern bool g_settingsLoadFailed;   // see below

namespace states {
namespace {

// Pause and start buttons of the app players (AppPlayer::inputFlags).
constexpr uint32_t kPad_Start = 0x4000;
constexpr uint32_t kPad_Cross = 0x40;
constexpr uint32_t kPad_Circle = 0x80;
constexpr uint32_t kPad_AnyFace = 0x40F0;
// Main menu page (the hideout menu's start page). NOTE: page names unknown.
constexpr uint32_t kPage_Main = 0x0023FDB9u;
// The front end's prompt element (type 0x20000, 0x00F64D4C).
constexpr uint32_t kPromptElement = 0xA6910223u;
// Scripts of the prompt element's answers.
constexpr uint32_t kPromptState_No = 0x72BAA908u;
constexpr uint32_t kPromptState_Yes = 0x760D227Au;
// The title's language variable.
constexpr uint32_t kVar_Language = 0xCE788358u;
// The front end's director script and the characters it shows (their
// object distance is raised).
constexpr uint32_t kFrontEndScript = 0xBFD63062u;
constexpr uint32_t kFrontEndCharacters[] = {0x00014120u, 0x88397820u, 0x1D8C2817u, 0x783F34BAu};
// Job started from the front end prompt. NOTE: name unknown.
constexpr uint32_t kPromptJob = 0x3D264A9Bu;
// The engine colour table (0x01164CA4 transparent, 0x01164CA8 black).
constexpr ape::xml::Color8 kClear{0, 0, 0, 0};
constexpr ape::xml::Color8 kBlack{0, 0, 0, 0xFF};

// Menu page of each front end sub state (0 none) and the GUI the menu's
// scripts run on (table 0x00F65CA4).
struct FrontEndPage {
    uint32_t page;
    const char* gui;
};
constexpr FrontEndPage kPages[0x1B] = {
    {0, ""}, {0, ""}, {0, ""}, {0, "FrontEnd.Menus.Language"}, {0, ""}, {0, ""}, {0, ""},
    {0, "FrontEnd.Menus.Main"},
    {kPage_Main, "FrontEnd.3DElements.MainPauseMenu"}, {0, "FrontEnd.3DElements.MainPauseMenu"},
    {0, "FrontEnd.3DElements.MainPauseMenu"}, {0, "FrontEnd.3DElements.MainPauseMenu"},
    {0x03D3E615u, "Common.3DElements.Cloud"}, {0xE052127Eu, "Common.3DElements.Options"},
    {0x95970201u, "Common.3DElements.Cloud"}, {0x83C0B888u, "Common.3DElements.Cloud"},
    {0x1687C913u, "Common.3DElements.Options_Game"}, {0xD4484357u, "Common.3DElements.Options_Controls"},
    {0xBA25C2B5u, "Common.3DElements.Options_Audio"}, {0xEFE49890u, "Common.3DElements.Options_MoveList"},
    {0x16884C62u, "Common.3DElements.Options_Help"}, {0, ""},
    {0x4D0DB575u, "Common.3DElements.Unlockables"}, {0x7ABDE263u, "Common.3DElements.Extras"},
    {0xA6865016u, "Common.3DElements.Cinematics"}, {0x3BB7AF0Cu, "Common.3DElements.ChalkTalks"}, {0, ""},
};

// The Sony logo: one screen with its wait, fade-in, hold and earliest skip
// times (0x00AE68B8, 16 bytes per screen) and its GUI fade colour
// (0x010BBFA4).
struct LogoTiming {
    float wait;
    float fadeIn;
    float hold;
    float skipAfter;
};
constexpr int kLogoCount = 1;
constexpr LogoTiming kLogoTimings[kLogoCount] = {{0.15f, 1.0f, 5.0f, 2.35f}};
constexpr ape::xml::Color8 kLogoFadeColors[kLogoCount] = {{0, 0, 0, 0}};

// A settings file of another user was found (0x00F65C9D).
bool g_settingsNotYours = false;
// Dark screen switch kept while a movie list plays (0x010BA020).
bool g_darkScreenWasOn = false;

hud::HudHideoutMenu* FrontEndMenu()
{
    return static_cast<hud::HudHideoutMenu*>(hud::FindActiveType200());
}

void Advance(SlyGame& game, uint32_t layer)
{
    game.ChangeState(layer, uint8_t(game.GetState(layer) + 1));
}

// The save transitions fade from "Game.Save.ColorEnd" to ".ColorStart".
void SaveFade(SlyGame& game)
{
    game.screenFade.Start(g_gameSaveTransitionTime.Get(), g_gameSaveColorEnd.Get(), g_gameSaveColorStart.Get(), true,
                          false);
}

const char* FindString(const char* id, const char* fallback)
{
    const ape::StringTable* strings = ape::GetGuiStringTable();
    return strings ? strings->Find(id, fallback, false) : fallback;
}

// The game world's language switch on its own fields (strings +0x24, the
// saved language +0x1050, the dirty flag +0x1054).
void SetGameLanguage(SlyGame& game, int32_t language)
{
    LocalizationState state;
    state.strings = game.strings;
    state.savedLanguage = game.settings.language;
    state.saveDirty = game.field_1054[0] != 0;
    SetLanguage(state, language);
    game.strings = state.strings;
    game.settings.language = state.savedLanguage;
    game.field_1054[0] = state.saveDirty ? 1 : 0;
}

void SetPadsRumble(const SlyGame& game)
{
    for (AppPlayer& player : GetAppRuntime().players)
        player.SetRumblePaused(!(game.settings.flags & GameSettings::kFlag_Vibration));
}

void SetRootGuiVisible(const char* name, bool visible)
{
    if (ape::ApeGuiObject* object = ape::FindGuiObject(name, nullptr))
        object->SetVisible(visible);
}

// The GUI roots hidden for a movie (and shown again after it).
void SetMovieRootsVisible(bool visible)
{
    SetRootGuiVisible("Common", visible);
    SetRootGuiVisible("InGame", visible);
    SetRootGuiVisible("FrontEnd", visible);
    SetRootGuiVisible("LevelEditor", visible);
    SetRootGuiVisible("ArtViewer", visible);
    SetRootGuiVisible("BinkSubtitles", false);
}

// The first frame of the front end: the camera shows its animated view and
// the front end's director script starts, its characters seen from 500 m.
void StartFrontEndScene(SlyGame& game)
{
    if (game.camera)
        game.camera->SetActiveVisual(true);
    ape::ApeAnimScriptInstance* script = StartObjectScript(kFrontEndScript, nullptr, 0, true);
    if (!script)
        return;
    // NOTE: the console sets bit 10 of the instance flags (+0x88); read as
    // the port's keep-alive switch.
    script->SetKeepAlive(true);
    script->Update(1.0f / 60.0f);
    for (uint32_t name : kFrontEndCharacters) {
        if (ape::ApeAnimScriptVar* var = script->FindVar(name))
            ScriptVarObjectSetDistance(var, 500.0f);
    }
}

// Sub state 1: the settings load. Steps: 0 start (straight to the failure
// handling after an earlier failure), 1 load (success applies volumes,
// audio, display, language and rumble), 2 report a failure (corrupt data
// asks to retry; another user's file says so), 3 continue to the first save,
// the language choice or the logos, 4/5 wait for the answer.
bool UpdateSettingsLoad(SlyGame& game)
{
    switch (game.GetState(2)) {
    case 0:
        game.ChangeState(2, g_settingsLoadFailed ? 2 : 1);
        break;
    case 1: {
        const int32_t result = LoadSettings(&g_game->settings);
        if (result == kSave_Success) {
            const GameSettings& settings = g_game->settings;
            audio::g_volumeSettings.sfxScale = settings.volumes[0];
            audio::g_volumeSettings.musicScale = settings.volumes[2];
            audio::g_volumeSettings.masterScale = settings.volumes[1];
            audio::SetDynamicRange(settings.dynamicRange);
            game.ApplyStereoOptions();
            game.ApplyBrightness();
            SetGameLanguage(game, g_game->settings.language);
            SetPadsRumble(game);
            game.ChangeState(1, 5);
        } else if (result == kSave_Failed) {
            const SaveFailReason reason = GetLastSaveFailReason();
            if (reason == kSaveFail_Corrupt) {
                game.ChangeState(2, 2);
            } else if (reason == kSaveFail_NoData) {
                g_settingsNotYours = true;
                game.ChangeState(2, 2);
            } else {
                game.ChangeState(2, 3);
            }
        }
        break;
    }
    case 2: {
        if (!g_settingsLoadFailed && g_gameLanguageSelectEnabled.Get()) {
            g_settingsLoadFailed = true;
            game.ChangeState(1, 3);
            break;
        }
        if (!g_settingsNotYours) {
            const char* text = FindString("STR_LOAD_SETTINGS_FAILED", "[Missing Load Error String]");
            game.ChangeState(2, ShowSystemMessage(text, kMessage_YesNo) ? 4 : 3);
        } else {
            const char* text = FindString("STR_NOT_YOUR_SETTINGS", "[Missing Not Your Settings]");
            game.ChangeState(2, ShowSystemMessage(text, kMessage_Ok) ? 5 : 3);
        }
        break;
    }
    case 3:
        SetGameLanguage(game, CurrentLanguage());
        if (g_settingsLoadFailed)
            game.ChangeState(1, 4);
        else if (g_gameLanguageSelectEnabled.Get())
            game.ChangeState(1, 3);
        else
            game.ChangeState(1, 5);
        break;
    case 4: {
        const int answer = PollSystemMessage();
        if (answer == kSystemMessage_Yes)
            game.ChangeState(2, 0);
        else if (answer == kSystemMessage_None || answer == kSystemMessage_No)
            game.ChangeState(2, 3);
        break;
    }
    case 5:
        if (PollSystemMessage() != kSystemMessage_Open)
            game.ChangeState(2, 3);
        break;
    default:
        break;
    }
    return true;
}

// Sub state 5: the Sony logo, a texture drawn behind the GUI that fades in
// and out (layer 3 steps: 0 set up, 1 wait, 2 fade in, 3 hold (any face
// button skips after a while), 4 fade out, 5 next screen); the textures go
// afterwards. Without start screens the game goes straight to the title.
bool UpdateLogos(SlyGame& game)
{
    const int step = game.GetState(2);
    if (step == 0) {
        if (!g_gameStartScreensEnabled.Get()) {
            audio::SetPauseAll(false);
            game.ChangeState(1, uint8_t(game.GetState(1) + 2));
            return false;
        }
        ReadyForMovie(game);
        audio::SetPauseAll(true);
        game.logoTextures[0] = agl::TextureLoadFile(
            ape::TempFormat("GUI/Screens/Sony_%s.tga", GetLanguageInfo(CurrentLanguage()).code), 0);
        if (agl::AglMaterial* builtin = agl::GetBuiltinMaterial(4))
            game.logoMaterial = agl::AglMaterial::Clone(*builtin);
        game.ChangeState(2, 1);
        return false;
    }
    if (step == 2) {
        for (agl::AglTexture*& texture : game.logoTextures) {
            if (texture) {
                texture->Release();
                texture = nullptr;
            }
        }
        if (game.logoMaterial) {
            game.logoMaterial->Release();
            game.logoMaterial = nullptr;
        }
        game.ChangeState(1, uint8_t(game.GetState(1) + 1));
        return false;
    }
    if (step != 1)
        return true;

    const int index = game.logoIndex;
    const float t = game.TimeInState(3);
    switch (game.GetState(3)) {
    case 0:
        if (game.logoMaterial && game.logoTextures[index])
            game.logoMaterial->SetTexture(game.logoTextures[index], 0);
        ape::SetGuiFadeColor(kLogoFadeColors[index]);
        Advance(game, 3);
        return false;
    case 1:
        game.logoAlpha = 0;
        if (kLogoTimings[index].wait <= t) {
            Advance(game, 3);
            return false;
        }
        break;
    case 2: {
        const uint32_t alpha = uint32_t(t * 255.0f / kLogoTimings[index].fadeIn);
        game.logoAlpha = uint8_t(alpha < 0x100 ? alpha : 0xFF);
        if (kLogoTimings[index].fadeIn <= t)
            Advance(game, 3);
        break;
    }
    case 3: {
        game.logoAlpha = 0xFF;
        bool skipped = false;
        for (const AppPlayer& player : GetAppRuntime().players)
            skipped = skipped || (player.inputFlags & player.inputMask & kPad_AnyFace) != 0;
        const LogoTiming& timing = kLogoTimings[index];
        if (timing.hold - timing.fadeIn < t || (timing.skipAfter < t && skipped)) {
            ape::SetGuiFadeColor(kClear);
            Advance(game, 3);
        }
        break;
    }
    case 4: {
        const float fadeOut = kLogoTimings[index].fadeIn;
        if (t < fadeOut) {
            game.logoAlpha = uint8_t((fadeOut - t) * 255.0f / fadeOut);
        } else {
            game.logoAlpha = 0;
            Advance(game, 3);
        }
        break;
    }
    case 5:
        if (game.logoIndex == -1) {
            game.ChangeState(3, 0);
            ++game.logoIndex;
            return false;
        }
        game.ChangeState(2, 2);
        return false;
    default:
        break;
    }
    return true;
}

// Sub state 6: the developer splash movie (skipped when it cannot play).
bool UpdateSplash(SlyGame& game)
{
    void** movie = reinterpret_cast<void**>(game.StateData(1));
    const int step = game.GetState(2);
    if (step == 0) {
        *movie = PlayGuiMovie(game, "Movies/SanzaruSplash.bik", 0, game.ScaledVolume3());
        if (!*movie) {
            audio::SetPauseAll(false);
            game.ChangeState(1, uint8_t(game.GetState(1) + 1));
            return false;
        }
        agl::GetDisplaySettings().postProcessEnabled = false;
        Advance(game, 2);
    } else if (step == 1 && *movie && GuiMovieFinished(*movie)) {
        agl::GetDisplaySettings().postProcessEnabled = true;
        StopGuiMovie(game, *movie, false);
        audio::SetPauseAll(false);
        game.ChangeState(1, uint8_t(game.GetState(1) + 1));
        // NOTE: the console leaves the last two arguments of the fade to
        // whatever its registers hold; a plain fade in is assumed.
        game.screenFade.Start(1.0f, kBlack, kClear, true, false);
    }
    return true;
}

// Sub state 4: the first settings save, with the "saving" notice up.
void UpdateSettingsSave(SlyGame& game)
{
    const int step = game.GetState(2);
    if (step == 0) {
        if (ape::GetGuiStringTable())
            ShowSystemMessage(FindString("INITIAL_SAVING_SETTINGS", "[Missing savesettings message]"), kMessage_Busy);
        SaveSettings(&g_game->settings);
        game.field_1054[0] = 0;
        game.ChangeState(2, 1);
    } else if (step == 1) {
        const int32_t result = SaveSettings(&g_game->settings);
        if (result == kSave_Success || result == kSave_Failed) {
            CloseSystemMessage();
            game.ChangeState(1, 5);
        }
    }
}

// A save operation's failure (reasons 2..5 of the save layer): the
// system's error text, a refusal text or the corrupt-data question; a yes
// retries (`retryStep`), anything else continues at step 3.
void ReportLoadFailure(SlyGame& game, int retryStep)
{
    const int32_t reason = GetLastSaveFailReason();
    bool retry = false;
    if (reason == 2) {
        retry = ShowSystemErrorMessage(uint32_t(SaveErrorCode()));
    } else if (reason == 3 || reason == 4) {
        retry = ShowSystemMessage(SaveRefusalMessage(SaveErrorCode()), kMessage_Ok);
    } else if (reason == kSaveFail_Corrupt) {
        retry = ShowSystemMessage(FindString("STR_LOAD_SAVE_FAILED", "[Missing Load Error String]"), kMessage_YesNo);
        retryStep = 2;
    }
    game.ChangeState(2, uint8_t(retry ? retryStep : 3));
}

// Sub state 11: load a saved game (0 load; 1 wait for a notice; 2 wait for
// the retry question; 3 back to the main menu).
void UpdateLoadGame(SlyGame& game)
{
    switch (game.GetState(2)) {
    case 0: {
        const int32_t result = LoadGameFromList(&game.progress);
        if (result == kSave_Success) {
            SaveFade(game);
            game.ChangeState(2, 3);
            game.stateFlags |= 0x80;
            game.ResumeSavedGame();
        } else if (result == kSave_Failed) {
            ReportLoadFailure(game, 1);
        }
        break;
    }
    case 1:
        if (PollSystemMessage() != kSystemMessage_Open)
            game.ChangeState(2, 3);
        break;
    case 2: {
        const int answer = PollSystemMessage();
        if (answer == kSystemMessage_Yes)
            game.ChangeState(2, 0);
        else if (answer == kSystemMessage_None || answer == kSystemMessage_No)
            game.ChangeState(2, 3);
        break;
    }
    case 3:
        SaveFade(game);
        game.ChangeState(1, 8);
        break;
    default:
        break;
    }
}

// Sub state 10: a new game (0 ask; 3 fresh profile saved; 4 wait for the
// save; 5 the bumper prompt; 6 back to the main menu).
void UpdateNewGame(SlyGame& game)
{
    switch (game.GetState(2)) {
    case 0:
        game.ChangeState(2, 3);
        break;
    case 3:
        game.progress.Reset();
        SaveGameToList(&game.progress, kSaveGameSize);
        game.ChangeState(2, 4);
        break;
    case 4: {
        const int32_t result = SaveGameToList(&game.progress, kSaveGameSize);
        if (result == kSave_Success) {
            SaveFade(game);
            game.stateFlags |= 0x80;
            game.ChangeState(2, 5);
        } else if (result == kSave_Failed) {
            SaveFade(game);
            game.ChangeState(1, 8);
        }
        break;
    }
    case 5:
        game.StateData(1)[0] = 0;
        g_game->ShowFrontEndPrompt(g_game->players[0].character, "$HUD_PROMPT_BUMPER",
                                   "$BUTTON_X $STR_YES $BUTTON_CIRCLE $STR_NO",
                                   [](void* user) { static_cast<SlyGame*>(user)->AnswerYes(); }, &game,
                                   [](void* user) { static_cast<SlyGame*>(user)->AnswerNo(); }, &game, false, false);
        break;
    case 6:
        SaveFade(game);
        game.ChangeState(1, 8);
        break;
    default:
        break;
    }
}

// Sub states 24/25: a movie list of the extras plays (ModalBoxData layout:
// 1 start the page's movie, 2 wait for its end or a skip, 3 back to 0).
// After the last movie the display and audio come back, the dark screen
// switch is restored and the fade runs back in when asked.
bool UpdateMovieList(SlyGame& game, bool& skipSystems)
{
    auto* data = reinterpret_cast<ModalBoxData*>(game.StateData(1));
    hud::HudHideoutMenu* menu = FrontEndMenu();
    switch (game.GetState(2)) {
    case 1:
        if (ReadyForMovie(game) && game.Flag1282A0Clear()) {
            const char* path = data->pages[data->page];
            if (path && path[0]) {
                data->movie = PlayGuiMovie(game, path, VoiceOverLanguage(), game.ScaledVolume3());
                if (data->movie) {
                    menu->SetActive(false);
                    menu->SetPromptsActive(false);
                    agl::GetDisplaySettings().postProcessEnabled = false;
                    audio::PushMixState(audio::FindMixState(kMix_Movie), 0.5f);
                    audio::SetPauseAll(true);
                }
            }
            game.ChangeState(2, 2);
        }
        break;
    case 2: {
        if (data->movie && !GuiMovieFinished(data->movie) && !AnyPlayerRequestsSkip())
            break;
        menu->SetActive(true);
        menu->SetPromptsActive(true);
        ++data->page;
        const bool more = data->page < data->pageCount;
        StopGuiMovie(game, data->movie, more);
        data->movie = nullptr;
        if (more) {
            game.ChangeState(2, 1);
            break;
        }
        agl::GetDisplaySettings().postProcessEnabled = true;
        audio::RemoveMixState(audio::FindMixState(kMix_Movie), 0.5f);
        audio::SetPauseAll(false);
        g_gameDarkScreenEnabled.SetBool(g_darkScreenWasOn);
        if (data->flags & 0x08000000u) {
            const ape::xml::Color8 from{data->colorA[0], data->colorA[1], data->colorA[2], data->colorA[3]};
            const ape::xml::Color8 to{data->colorB[0], data->colorB[1], data->colorB[2], data->colorB[3]};
            game.screenFade.Start(g_gameLevelFadeTime.Get(), from, to, (data->flags & 0x04000000u) != 0, false);
        }
        game.ChangeState(2, 3);
        skipSystems = true;
        return true;
    }
    case 3:
        game.ChangeState(2, 0);
        break;
    default:
        break;
    }
    return true;
}

// Sub state 28: the front end prompt. The world keeps running; the prompt
// element comes in once the menu is gone, and its answer buttons run the
// prompt's callbacks. A set data byte starts the prompt's job.
void UpdateFrontEndPrompt(SlyGame& game, float dt)
{
    game.UpdateWorld(dt);
    if (auto* prompt = static_cast<hud::HudArElement*>(hud::FindType20000(kPromptElement))) {
        hud::HudHideoutMenu* menu = FrontEndMenu();
        if (!HudShownFlag(prompt) && menu && HudGone(menu)) {
            SetHudShownFlag(prompt, true);
            static const uint8_t kNoTint[4] = {0, 0, 0, 0};
            prompt->ShowTimed(-1.0f, nullptr, false, nullptr, kNoTint);
        }
        if (HudShowing(prompt)) {
            const AppPlayer& pad = GetAppRuntime().players[game.players[0].padIndex & 1];
            const uint32_t pressed = pad.inputFlags & pad.inputMask;
            if (pressed & kPad_Circle) {
                prompt->SetScriptState(kPromptState_No);
                if (prompt->onYes)
                    prompt->onYes(prompt->yesUser);
            } else if (pressed & kPad_Cross) {
                prompt->SetScriptState(kPromptState_Yes);
                if (prompt->onNo)
                    prompt->onNo(prompt->noUser);
            }
        }
    }
    if (game.StateData(1)[0] != 0)
        game::GetJobManager()->StartJobFromHubByName(kPromptJob, 0, true, false, false, true, false);
}

} // namespace

// The front end (main state 0). False repeats the update.
bool UpdateFrontEnd(SlyGame& game, float dt, bool& skipSystems)
{
    uint8_t* mainData = game.StateData(0);
    if (game.FramesInState(0) == 0 && mainData[0] == 0) {
        StartFrontEndScene(game);
        mainData[0] = 1;
    }
    if (game.FramesInState(1) == 0)
        game.activePlayer = 0;

    const uint8_t sub = game.GetState(1);
    switch (sub) {
    case 0:
        game.ChangeState(1, uint8_t(sub + 1));
        return false;
    case 1:
        return UpdateSettingsLoad(game);
    case 2:
        game.ChangeState(1, 5);
        return true;
    case 4:
        UpdateSettingsSave(game);
        return true;
    case 5:
        return UpdateLogos(game);
    case 6:
        return UpdateSplash(game);
    case 7: {
        const AppPlayer& pad = GetAppRuntime().players[0];
        if (!(pad.inputFlags & pad.inputMask & kPad_Start))
            return true;
        ape::SetGuiNavigationMask(3);
        hud::HudObject* title = hud::Find(kFrontEndTitle);
        if (!title) {
            game.ChangeState(1, 8);
            return false;
        }
        if (HudShowing(title)) {
            if (hud::HudHideoutMenu* menu = FrontEndMenu())
                menu->SelectPage(kPage_Main);
            game.ChangeState(1, 8);
            return false;
        }
        return true;
    }
    case 9: {
        const int32_t result = ContinueGame(&game.progress);
        if (result == kSave_Success) {
            SaveFade(game);
            game.stateFlags |= 0x80;
            game.ResumeSavedGame();
        } else if (result == kSave_Failed) {
            SaveFade(game);
            game.ChangeState(1, 8);
        }
        return true;
    }
    case 10:
        UpdateNewGame(game);
        return true;
    case 11:
        UpdateLoadGame(game);
        return true;
    case 0x18:
    case 0x19:
        return UpdateMovieList(game, skipSystems);
    case 0x1B: {
        const int32_t result = DeleteGame();
        if (result == kSave_Success || result == kSave_Failed) {
            SaveFade(game);
            game.ChangeState(1, 8);
        }
        return true;
    }
    case 0x1C:
        UpdateFrontEndPrompt(game, dt);
        return true;
    default:
        return true;
    }
}

// Entering a front end sub state: the active player is the first one, the
// title comes in on the title state (the menu closed), the main menu opens
// on its start page, and the menu GUI and page of the sub state are set.
void EnterFrontEndSubState(SlyGame& game)
{
    game.activePlayer = 0;
    const uint8_t sub = game.GetState(1);
    hud::HudHideoutMenu* menu = FrontEndMenu();
    if (sub == 7) {
        if (menu) {
            if (HudObjectVisible(menu))
                hud::PlayHudSound(game.resumeSound);
            menu->Close(true);
        }
        hud::HudObject* title = hud::Find(kFrontEndTitle);
        if (title && title->animScript)
            SetScriptIntVar(static_cast<ape::ApeAnimScriptInstance*>(title->animScript), kVar_Language,
                            CurrentLanguage());
        if (title) {
            static const uint8_t kNoTint[4] = {0, 0, 0, 0};
            // NOTE: the console's fourth argument is a stale register.
            title->ShowText(-1.0f, nullptr, true, false, menu, kNoTint);
        }
        game::QueueCharacterPackPrefetch();
    } else if (sub == 8) {
        if (menu) {
            if (menu->CurrentPageName() == kPage_Main) {
                hud::PlayHudSound(game.pauseSound);
                menu->Open(true, nullptr);
                GetAppRuntime().players[game.players[game.activePlayer].padIndex & 1].SetMenuHold(true);
            }
            game.hudScreenHash = kPage_Main;
        }
    } else if (sub < 0x1B && kPages[sub].page != 0 && menu) {
        game.hudScreenHash = kPages[sub].page;
    }

    const char* gui = sub < 0x1B ? kPages[sub].gui : "";
    if (menu)
        menu->SetGui(gui);
    if (game.hudScreenHash == 0)
        return;
    FrontEndMenu()->SelectPage(game.hudScreenHash);
    game.hudScreenHash = 0;
    hud::PlayHudSound(game.menuOpenSound);
    hud::PlayHudSound(game.menuPageSound);
}

// -- movie states ---------------------------------------------------------------------------

namespace {

// Step 0 of a movie state: the movies to play (a job's intro, or the
// episode's end movies, the third only with every trophy, then the
// episode's end bookkeeping).
void PrepareMovies(SlyGame& game, MovieStateData& data)
{
    game::JobManager* jobs = game::GetJobManager();
    if (game.GetState(0) == 3) {
        game::Job* episode = jobs->currentJob;
        data.paths[0] = episode->endMovie;
        data.paths[1] = episode->endMovie2;
        data.music = episode->field_358;
        if (TrophyTotal() == CountUnlockedTrophies())
            data.paths[2] = episode->endMovie3;
        if (data.paths[0])
            game::UnlockByKey(ape::HashNameNoCase(data.paths[0]));
        if (data.paths[1])
            game::UnlockByKey(ape::HashNameNoCase(data.paths[1]));
        game.AutoSaveAfterJob();
        audio::StopMusic(false);
    } else {
        data.paths[0] = jobs->currentJob->startMovie;
    }
    data.count = 3;
    for (int i = 0; i < 3; ++i) {
        if (!data.paths[i] || data.paths[i][0] == '\0') {
            data.count = i;
            break;
        }
    }
    data.index = 0;
}

// After the episode's end movies: the next active episode starts in its
// hideout, or (after the last) the game goes back to the front end.
void FinishEpisodeMovies(SlyGame& game)
{
    game::JobManager* jobs = game::GetJobManager();
    game::Job* next = nullptr;
    for (uint32_t i = jobs->currentJob->episode + 1u; !next && i < jobs->jobCount; ++i) {
        if (jobs->jobs[i].active)
            next = &jobs->jobs[i];
    }
    if (!next) {
        g_game->ChangeState(0, 0);
        g_game->ChangeState(1, 7);
        game.transition = 2;
        game.pendingLevel = 0xE4927E12u;   // "FrontEnd"
        SetAppLoading(true);
        g_loadingScreenRequest = true;
    } else if (game.GetState(0) == 3) {
        jobs->StartEpisode(next, true);
        game.transition = 2;
        game.pendingLevel = next->nameHash;
        game.requestedMainState = 1;
        SetAppLoading(true);
        g_loadingScreenRequest = true;
    } else {
        jobs->StartEpisode(next, false);
    }
}

} // namespace

// The movie states (main states 2 and 3): sub state 0 prepares the list,
// 1 starts the current movie (GUI roots and HUD hidden), 2 waits for its end
// (or a skip after the delay), then the next movie or the end: the GUI comes
// back, the episode's music starts, and the game goes on to the job's level
// or the next episode.
void UpdateMovieState(SlyGame& game)
{
    auto* data = reinterpret_cast<MovieStateData*>(game.StateData(0));
    const uint8_t sub = game.GetState(1);
    if (sub == 0) {
        if (!ReadyForMovie(game))
            return;
        PrepareMovies(game, *data);
        game.ChangeState(1, uint8_t(sub + 1));
        return;
    }
    if (sub == 1) {
        const char* path = data->index < 3 ? data->paths[data->index] : nullptr;
        if (!path || path[0] == '\0') {
            data->flags |= 0x80000000u;
        } else {
            data->movie = PlayGuiMovie(game, path, VoiceOverLanguage(), game.ScaledVolume3());
            if (!data->movie) {
                data->flags |= 0x80000000u;
            } else {
                game::UnlockByKey(ape::HashNameNoCase(path));
                SetMovieRootsVisible(false);
                agl::GetDisplaySettings().postProcessEnabled = false;
                hud::SetAllEnabled(false, false);
                hud::RequestScreen(false, "None");
                hud::UpdateMeterB();
                audio::PushMixState(audio::FindMixState(kMix_Movie), 0.5f);
                game.screenFade.Start(0.0f, kBlack, kClear, false, false);
            }
        }
        game.ChangeState(1, uint8_t(sub + 1));
        return;
    }
    if (sub != 2)
        return;

    if (game.GetState(0) == 3) {
        if (auto* plain = hud::FindType2(kScreen_PlainLoading)) {
            static_cast<hud::HudScreen*>(plain)->locked = false;
            plain->Refresh();
        }
        if (auto* screen = hud::FindType2(kScreen_Switch)) {
            static_cast<hud::HudScreen*>(screen)->locked = false;
            screen->Refresh();
        }
        hud::ResetUpdateFlags();
        game.ResetFrameLists();
    }
    if (AnyPlayerRequestsSkip() && g_gameCutSceneSkipDelayTime.Get() < game.TimeInState(1))
        data->flags |= 0x80000000u;
    if (data->movie && !GuiMovieFinished(data->movie) && !(data->flags & 0x80000000u))
        return;

    if (data->index == 0)
        data->flags &= ~0x80000000u;
    ++data->index;
    const bool more = data->index < data->count;
    StopGuiMovie(game, data->movie, more);
    data->movie = nullptr;
    if (more) {
        game.screenFade.Start(0.0f, kClear, kBlack, false, true);
        game.ChangeState(1, 1);
        return;
    }
    game.field_1285A4 = 1;
    SetMovieRootsVisible(true);
    if (game.GetState(0) == 3) {
        audio::SoundName* music = audio::CreateSoundName(data->music, 0);
        if (!audio::SoundNameHasDef(music))
            audio::StopMusic(true);
        else
            audio::SetPendingMusic(music, false, false);
        audio::SoundNameRelease(music);
    }
    audio::RemoveMixState(audio::FindMixState(kMix_Movie), 0.0f);
    if (game.GetState(0) == 3) {
        FinishEpisodeMovies(game);
    } else {
        game::JobManager* jobs = game::GetJobManager();
        const uint32_t hideout = jobs->currentJob ? jobs->currentJob->nameHash : 0;
        if (game.pendingLevelHash == hideout)
            game.RequestLevelRestart(false);
        else
            game.RequestLevel(hideout, false);
    }
}

} // namespace states

// A settings file failed to load (0x00F65C9C): the first save writes a
// fresh one.
bool g_settingsLoadFailed = false;

// TODO(0x0047C8A0 SlyGame::EnterMainState)
void SlyGame::EnterMainState() {}
// TODO(0x0047E578 SlyGame::LeaveMainState)
void SlyGame::LeaveMainState() {}
// TODO(0x0048FCC0 SlyGame::UpdatePlay)
void SlyGame::UpdatePlay(float dt) { (void)dt; }
// TODO(0x0048CF08 SlyGame::UpdateLevelGate)
bool SlyGame::UpdateLevelGate(float dt) { (void)dt; return true; }
// TODO(0x0048A6B0 SlyGame::UpdateSpeakerDialog)
bool SlyGame::UpdateSpeakerDialog(float dt) { (void)dt; return true; }
// TODO(0x0048E6F0 SlyGame::StartModalPage)
void SlyGame::StartModalPage() {}
// TODO(0x00486854 SlyGame::SpawnPlayers)
void SlyGame::SpawnPlayers() {}
// TODO(0x0046B9F8 SlyGame::StartLevelEntities)
void SlyGame::StartLevelEntities() {}

} // namespace sly
