// openTIT - The per-frame logic of the menus over a level
// (SlyGame::UpdateLevelGate, 0x0048CF08).
//
// While a menu page is open (SlyGame::menu, see OpenMenu) the level's play
// update hands the frame to this function. It keeps the world running in
// its paused form (UpdateWorld), waits for the open element to finish,
// reads the answers of the item wheel, the quick menu and the prompts, runs
// the save, load and settings pages and the movie lists of the extras, and
// resumes the game when a closing page's element is gone. True lets the
// play update go on as usual.
#include "sly/game/SlyGame.h"
#include "ape/core/ApeString.h"
#include "sly/SlyApp.h"

#include "agl/AglDisplay.h"
#include "sly/entity/Character.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/FileStreaming.h"
#include "sly/game/GameShellHooks.h"
#include "sly/game/GameStateHooks.h"
#include "sly/game/LevelParams.h"
#include "sly/game/Localization.h"
#include "sly/game/SlyGameStateData.h"
#include "sly/game/SlyGameStates.h"
#include "sly/game/SystemMessages.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudCostumeWheel.h"
#include "sly/game/hud/HudElement.h"
#include "sly/game/hud/HudHideoutMenu.h"
#include "sly/game/hud/HudManager.h"
#include "sly/levels/LevelServices.h"
#include "sly/save/GameSettings.h"
#include "sly/save/SaveGame.h"
#include "sly/tuning/GameTuning.h"
#include "ape/level/ApeGui.h"
#include <cstring>
#include "ape/xml/ApeStringTable.h"
#include "sly/entity/Abilities.h"
#include "sly/entity/SaveMessages.h"
#include "sly/game/hud/HudEpisodeElements.h"

namespace sly {

extern bool g_letterboxWasVisible;   // SlyGameMenus.cpp

namespace {

using namespace states;

// Menu pages (OpenMenu).
enum MenuPage : uint8_t {
    kPage_ItemWheel = 1,
    kPage_QuickMenu = 2,
    kPage_Prompt = 3,
    kPage_Settings = 0x0B,   // NOTE: the page whose changes are saved on leaving
    kPage_Cinematics = 0x0E,
    kPage_ChalkTalks = 0x0F,
    kPage_Save = 0x10,
    kPage_Load = 0x11,
    kPage_Upload = 0x13,
    kPage_Download = 0x14,
    kPage_ClosePause = 0x17,
    kPage_CloseWheel = 0x18,
    kPage_CloseQuickMenu = 0x19,
    kPage_ClosePrompt = 0x1A,
    kPage_AutoSave = 0x1B,
};

// What the pause menu asked for before it closed (+0x22).
enum PauseAction : uint8_t {
    kAction_None = 0,
    kAction_QuitToFrontEnd = 1,
    kAction_ReturnToHideout = 2,
    kAction_RestartCheckpoint = 3,
    kAction_SkipCinematic = 4,
    kAction_Saved = 5,
    kAction_Loaded = 6,
};

// HUD elements (console globals 0x00F64D2C..0x00F64D4C). NOTE: names unknown.
constexpr uint32_t kWheelSly = ape::NameHash("WheelMenu_Costume");
constexpr uint32_t kWheelMurray = ape::NameHash("WheelMenu_Murray");
constexpr uint32_t kWheelBentley = ape::NameHash("WheelMenu_Bentley");
constexpr uint32_t kWheelOther = ape::NameHash("WheelMenu_Carmelita");
constexpr uint32_t kQuickMenuElement = ape::NameHash("MapMenu");
constexpr uint32_t kPromptElement = ape::NameHash("HudPrompt_Menu");
constexpr uint32_t kHintElement = 0x0001447Bu;
// Script states of the prompt's two answers.
constexpr uint32_t kPromptState_Yes = ape::NameHash("accept");
constexpr uint32_t kPromptState_No = ape::NameHash("Cancel");
// Pad bits.
constexpr uint32_t kPad_Circle = 0x40;
constexpr uint32_t kPad_Cross = 0x80;
constexpr uint32_t kPad_QuickMenu = 0x8000;
// Sly's character (the wheel's "own character" entry).
constexpr uint32_t kChar_Sly = 0x00014120u;
// Profile notification bit: the gadget grid hint was shown.
constexpr uint32_t kNotify_GadgetGridHint = 0x01;

const uint8_t kClear[4] = {0, 0, 0, 0};
constexpr ape::xml::Color8 kClearColor{0, 0, 0, 0};
constexpr ape::xml::Color8 kBlackColor{0, 0, 0, 0xFF};

const char* const kPromptButtons = "$BUTTON_X $STR_YES $BUTTON_CIRCLE $STR_NO";

const AppPlayer& FirstPad(const SlyGame& game)
{
    return GetAppRuntime().players[game.players[0].padIndex % kLocalPlayerCount];
}

uint32_t Pressed(const AppPlayer& pad) { return pad.inputFlags & pad.inputMask; }

hud::HudHideoutMenu* PauseMenu() { return static_cast<hud::HudHideoutMenu*>(hud::FindActiveType200()); }

entity::Entity* FirstCharacter(SlyGame& game)
{
    entity::Entity* character = game.players[0].character;
    return character && character->HasTypeBit(3) ? character : nullptr;
}

// The save / load results fade "Game.Save.ColorEnd" to ".ColorStart".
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

void SetLetterboxVisible(bool visible)
{
    if (ape::ApeGuiObject* letterbox = ape::FindGuiObject("InGame.Cutscene.Letterbox", nullptr))
        letterbox->SetVisible(visible);
}

// Sets the "available" bit of a character's ability.
// @func 0x00787630 SetAbilityAvailable
void SetAbilityAvailable(entity::Entity* character, int ability, bool available)
{
    uint8_t& state = static_cast<entity::Character*>(character)->abilities.state[ability];
    state = uint8_t((state & ~entity::kAbility_Available) | (available ? entity::kAbility_Available : 0));
}

} // namespace

// The item wheel (page 1): once the button lets go, the chosen entry
// becomes the character (the character wheel streams in the chosen
// character) or the gadget of the wheel's slot.
void SlyGame::UpdateItemWheelPage(float dt)
{
    auto* wheel = static_cast<hud::HudCostumeWheel*>(hud::Hud().openWheel);
    if (!wheel || !HudObjectVisible(wheel))
        return;
    UpdateWorld(dt);
    // NOTE: wheel flag bit 24 reads as "still held" here.
    if ((wheel->wheelFlags & hud::HudCostumeWheel::kW_Hiding) || HudGone(wheel))
        return;
    entity::Entity* character = FirstCharacter(*this);
    if (character && static_cast<entity::Character*>(character)->field_17C) {
        ControlTick(character, dt);
        if (ControlWheelButtonEnabled(character))
            return;
    }
    game::JobManager* jobs = game::GetJobManager();
    if (wheel == hud::FindType400(kWheelSly)) {
        const uint32_t current = game::RunningLevelJobValue();
        const uint32_t chosen = wheel->CurrentItem();
        game::Job* running = jobs->currentJob;
        if (current != chosen && (!running || current != running->disguiseDef)) {
            if (!character) {
                if (game::CancelStreamGroup(current))
                    PhysicsMemoryGarbageCollect();
            } else {
                static_cast<entity::Character*>(character)->field_49C = current;
            }
        }
        game::StartStreamGroup(wheel->CurrentItem());
    } else if (character) {
        // NOTE: the console takes the profile of the first player block's
        // index; the port keeps one profile.
        game::PlayerProgress& profile = progress;
        const uint32_t chosen = wheel->CurrentItem();
        if (wheel == hud::FindType400(kWheelBentley))
            profile.wheelChoice[1] = chosen;
        else if (wheel == hud::FindType400(kWheelMurray))
            profile.wheelChoice[0] = chosen;
        else if (wheel == hud::FindType400(kWheelOther))
            profile.wheelChoice[2] = chosen;
        for (int i = 0; i < wheel->PageCount(); ++i) {
            const uint32_t item = wheel->PageItem(i);
            const int ability = entity::FindAbility(item);
            if (ability >= 0)
                SetAbilityAvailable(character, ability, item == chosen);
        }
    }
    OpenMenu(kPage_CloseWheel, 0);
}

// @func 0x0048CF08 SlyGame::UpdateLevelGate
bool SlyGame::UpdateLevelGate(float dt)
{
    switch (menu) {
    case kPage_ItemWheel:
        UpdateItemWheelPage(dt);
        return false;

    case kPage_QuickMenu: {
        hud::HudObject* quick = hud::FindType10000(kQuickMenuElement);
        if (quick && HudObjectVisible(quick)) {
            UpdateWorld(dt);
            if (HudBusy(quick) && menu != kPage_CloseQuickMenu &&
                (Pressed(FirstPad(*this)) & (kPad_QuickMenu | kPad_Circle)))
                OpenMenu(kPage_CloseQuickMenu, 0);
        }
        return false;
    }

    case kPage_Prompt: {
        auto* prompt = static_cast<hud::HudArElement*>(hud::FindType20000(kPromptElement));
        if (!prompt || !HudObjectVisible(prompt))
            return false;
        UpdateWorld(dt);
        if (!HudShowing(prompt) || menu == kPage_ClosePrompt)
            return false;
        const uint32_t pressed = Pressed(FirstPad(*this));
        if ((pressed & kPad_Cross) && prompt->takesYes) {
            prompt->SetScriptState(kPromptState_Yes);
            field_1285C4 = 1;
            OpenMenu(kPage_ClosePrompt, 0);
        } else if ((pressed & kPad_Circle) && prompt->takesNo) {
            prompt->SetScriptState(kPromptState_No);
            field_1285C4 = 2;
            OpenMenu(kPage_ClosePrompt, 0);
        }
        return false;
    }

    case kPage_Cinematics:
    case kPage_ChalkTalks:
        UpdateMenuMovies(dt);
        return false;

    case kPage_Upload:
        UpdateWorld(dt);
        UpdateCloudUploadPage(false);
        return false;
    case kPage_Download:
        UpdateWorld(dt);
        UpdateCloudDownloadPage(false);
        return false;

    case kPage_ClosePause:
        return ClosePauseMenu(dt);

    case kPage_CloseWheel: {
        UpdateWorld(dt);
        auto* wheel = static_cast<hud::HudCostumeWheel*>(hud::Hud().openWheel);
        if (wheel && HudObjectVisible(wheel))
            return false;
        // The character wheel swaps the player to the chosen character.
        entity::Entity* character = players[0].character;
        if (wheel && wheel == hud::FindType400(kWheelSly) && character && character->HasTypeBit(3)) {
            game::JobManager* jobs = game::GetJobManager();
            uint32_t chosen = wheel->CurrentItem();
            if (character->def && chosen == character->def->nameHash)
                chosen = kChar_Sly;
            else
                jobs->SetRunningJobValue(chosen);
            if (jobs->IsJobValueFlagged(chosen)) {
                if (entity::EntityDef* def = entity::FindEntityDef(chosen))
                    levels::CharacterSwapDef(reinterpret_cast<WorldObject*>(character), def, true);
            }
        }
        hud::Hud().openWheel = nullptr;
        ResumeFromPause();
        // The gadget grid hint, once per profile.
        if (!(progress.notifyBits & kNotify_GadgetGridHint)) {
            hud::ShowTextByName(3.0f, kHintElement, "$HUD_HINT_GADGET_GRID_PS3", true, true, nullptr, kClear);
            progress.notifyBits |= kNotify_GadgetGridHint;
        }
        return false;
    }

    case kPage_CloseQuickMenu: {
        UpdateWorld(dt);
        hud::HudObject* quick = hud::FindType10000(kQuickMenuElement);
        if (quick && HudObjectVisible(quick))
            return false;
        ResumeFromPause();
        return false;
    }

    case kPage_ClosePrompt: {
        UpdateWorld(dt);
        auto* prompt = static_cast<hud::HudArElement*>(hud::FindType20000(kPromptElement));
        if (prompt && HudObjectVisible(prompt))
            return false;
        ResumeFromPause();
        SetLetterboxVisible(g_letterboxWasVisible);
        g_letterboxWasVisible = false;
        if (prompt) {
            // NOTE: the console also hands the prompt's player to the answer.
            if (field_1285C4 == 1 && prompt->onYes)
                prompt->onYes(prompt->yesUser);
            else if (field_1285C4 == 2 && prompt->onNo)
                prompt->onNo(prompt->noUser);
        }
        field_1285C4 = 0;
        return false;
    }

    default:
        break;
    }

    // The pause menu's own pages: nothing to do while the pause menu cannot
    // act; the modal sub state keeps the play update going.
    hud::HudHideoutMenu* pause = PauseMenu();
    if (!pause || !(pause->menuFlags & hud::HudHideoutMenu::kM_Enabled))
        return true;
    if (GetState(1) == 0x0C)
        return true;
    UpdateWorld(dt);
    if (!(pause->menuFlags & hud::HudHideoutMenu::kM_Closed)) {
        switch (menu) {
        case kPage_AutoSave:
            UpdateAutoSavePage();
            break;
        case kPage_Load:
            UpdateLoadPage();
            break;
        case kPage_Save:
            UpdateSavePage();
            break;
        case kPage_Settings:
            UpdateSettingsPage();
            break;
        default:
            break;
        }
    }
    return false;
}

// The pause menu has closed (page 0x17): once its element is gone the game
// resumes and the action chosen in the menu runs, usually behind a prompt.
bool SlyGame::ClosePauseMenu(float dt)
{
    UpdateWorld(dt);
    hud::HudHideoutMenu* pause = PauseMenu();
    if (pause && HudObjectVisible(pause))
        return false;
    ResumeFromPause();
    flags2D |= 0x01;
    const bool letterbox = g_letterboxWasVisible;
    entity::Entity* player = players[0].character;
    game::JobManager* jobs = game::GetJobManager();

    switch (field_22) {
    case kAction_QuitToFrontEnd:
        if (g_game->ShowPrompt(player, "$HUD_PROMPT_FRONTEND", kPromptButtons,
                               [](void*) { g_game->QuitToFrontEnd(); }, nullptr, nullptr, nullptr, true, true))
            return false;
        jobs->EndJob(false);
        SetLetterboxVisible(false);
        ChangeState(0, 0);
        ChangeState(1, 7);
        return true;

    case kAction_ReturnToHideout: {
        const char* text = jobs->instance ? "$HUD_PROMPT_HIDEOUT" : "$HUD_PROMPT_HIDEOUT_NOJOB";
        game::Job* episode = jobs->CurrentEpisode();
        const bool episodeHideout = episode && episode->nameHash != 0;
        const bool levelHideout = levelParams && levelParams->hashes158C[4] != 0;
        if (episodeHideout || levelHideout) {
            if (g_game->ShowPrompt(player, text, kPromptButtons, [](void*) { SlyGame::ReturnToHideout(); }, nullptr,
                                   nullptr, nullptr, true, true))
                return false;
        }
        ReturnToHideout();
        return false;
    }

    case kAction_RestartCheckpoint:
        if (g_game->ShowPrompt(player, "$HUD_PROMPT_CHECKPOINT", kPromptButtons,
                               [](void*) { sly::RequestLevelRestart(); }, nullptr, nullptr, nullptr, true, true))
            return false;
        g_game->RequestLevelRestart(false);
        return false;

    case kAction_SkipCinematic:
        if (g_game->ShowPrompt(player, "$HUD_PROMPT_SKIP_CINEMATIC", kPromptButtons,
                               [](void*) { g_game->OnCinematicSkipped(); }, nullptr, nullptr, nullptr, true, true))
            return false;
        g_game->RequestLevelRestart(false);
        return false;

    default:
        SetLetterboxVisible(letterbox);
        g_letterboxWasVisible = false;
        return false;
    }
}

// Pages 0x0E/0x0F play their movie list (step +0x20: 1 start the next
// movie, 2 wait for its end or a skip, 3 back to 0). The menu goes away
// while a movie plays; after the last one the display comes back and the
// screen fades in from black.
void SlyGame::UpdateMenuMovies(float dt)
{
    UpdateWorld(dt);
    MenuMovieList& list = g_menuMovies;
    hud::HudHideoutMenu* pause = PauseMenu();
    switch (field_20) {
    case 1:
        if (MovieSystemBusy()) {
            if (MovieFramesReleased())
                SetMovieReleased(false);
            break;
        }
        if (!Flag1282A0Clear())
            break;
        if (const char* file = list.files[list.index]; file && file[0]) {
            list.movie = PlayGuiMovie(*this, file, VoiceOverLanguage(), ScaledVolume3());
            if (list.movie) {
                pause->menuFlags &= ~hud::HudHideoutMenu::kM_Enabled;
                pause->SetActive(false);
                pause->SetPromptsActive(false);
                agl::GetDisplaySettings().postProcessEnabled = false;
            }
        }
        field_20 = 2;
        break;
    case 2: {
        const bool finished = !list.movie || GuiMovieFinished(list.movie);
        if (!finished && !AnyPlayerRequestsSkip())
            break;
        pause->menuFlags |= hud::HudHideoutMenu::kM_Enabled;
        pause->SetActive(true);
        pause->SetPromptsActive(true);
        ++list.index;
        const bool last = list.count <= list.index;
        if (list.movie) {
            GuiMovieDestroy(list.movie);
            ResetMovieMemory();
            if (last)
                SetMovieReleased(true);
        }
        list.movie = nullptr;
        if (last) {
            agl::GetDisplaySettings().postProcessEnabled = true;
            g_gameDarkScreenEnabled.SetBool(g_darkScreenWasOn);
            screenFade.Start(g_gameLevelFadeTime.Get(), kBlackColor, kClearColor, true, false);
            field_20 = 3;
        } else {
            field_20 = 1;
        }
        break;
    }
    case 3:
        field_20 = 0;
        break;
    default:
        break;
    }
}

// Page 0x1B: the profile is saved after a settings change (step 0 save,
// 1 back to the page that asked, +0x21).
void SlyGame::UpdateAutoSavePage()
{
    if (field_20 == 0) {
        const int32_t result = AutoSaveGame(&progress, kSaveGameSize);
        if (result == kSave_Success || result == kSave_Failed)
            field_20 = 1;
    } else if (field_20 == 1) {
        hud::HideBusyElement();
        field_1054[2] = 0;
        OpenMenu(menuArg, 0);
    }
}

// Page 0x11: loading a saved game (0 load; 1 wait for a notice; 2 wait for
// the retry question; 3 close the pause menu).
void SlyGame::UpdateLoadPage()
{
    switch (field_20) {
    case 0: {
        const int32_t result = LoadGameFromList(&progress);
        if (result == kSave_Success) {
            SaveFade(*this);
            OpenMenu(kPage_ClosePause, 0);
            field_22 = kAction_Loaded;
            field_23 = 0;
            stateFlags |= 0x80;
            ResumeSavedGame();
            return;
        }
        if (result != kSave_Failed)
            return;
        const int32_t reason = GetLastSaveFailReason();
        if (reason == 2)
            field_20 = ShowSystemErrorMessage(uint32_t(SaveErrorCode())) ? 1 : 3;
        else if (reason == 3)
            field_20 = ShowSystemMessage(SaveRefusalMessage(SaveErrorCode()), kMessage_Ok) ? 1 : 3;
        else if (reason == kSaveFail_Corrupt)
            field_20 = ShowSystemMessage(FindString("STR_LOAD_SAVE_FAILED", "[Missing Load Error String]"),
                                         kMessage_YesNo)
                           ? 2
                           : 3;
        else
            field_20 = 3;
        return;
    }
    case 1:
        if (PollSystemMessage() != kSystemMessage_Open)
            field_20 = 3;
        return;
    case 2: {
        const int answer = PollSystemMessage();
        if (answer == kSystemMessage_Yes)
            field_20 = 0;
        else if (answer == kSystemMessage_None || answer == kSystemMessage_No)
            field_20 = 3;
        return;
    }
    case 3:
        SaveFade(*this);
        OpenMenu(kPage_ClosePause, 0);
        field_22 = kAction_Loaded;
        field_23 = 0;
        return;
    default:
        return;
    }
}

// Page 0x10: saving the game (the resume point first), then the pause menu
// closes.
void SlyGame::UpdateSavePage()
{
    if (field_20 == 0) {
        g_game->RecordResumePoint();
        field_20 = 1;
    }
    const int32_t result = SaveGameToList(&g_game->progress, kSaveGameSize);
    if (result != kSave_Success && result != kSave_Failed)
        return;
    SaveFade(*this);
    if (result == kSave_Success)
        stateFlags |= 0x80;
    OpenMenu(kPage_ClosePause, 0);
    field_22 = kAction_Saved;
    field_23 = 0;
}

// Page 0x0B: the settings are saved on leaving; a pending profile save
// (+0x1055) goes through the autosave page.
void SlyGame::UpdateSettingsPage()
{
    if (field_20 == 0) {
        const int32_t result = SaveSettings(&settings);
        if (result == kSave_Success || result == kSave_Failed)
            field_20 = 4;
    } else if (field_20 == 4) {
        if (field_1054[1] == 1) {
            if (AutoSaveGame(&progress, kSaveGameSize) != kSave_Busy)
                AutoSaveGame(&progress, kSaveGameSize);
            field_1054[1] = 0;
            OpenMenu(kPage_AutoSave, menuArg);
            field_1054[2] = 1;
        } else {
            hud::HideBusyElement();
            OpenMenu(menuArg, 0);
        }
    }
}

namespace {

// Menu pages the cloud pages hand over to.
constexpr int kPage_PauseMain = 0x12;
constexpr int kPage_Loaded = 0x17;
constexpr uint8_t kSubState_FrontEnd = 0x0C;
// Fail reasons of the save system the cloud pages tell apart.
constexpr int32_t kFail_Busy = 1;
constexpr int32_t kFail_Refused = 3;
constexpr int32_t kFail_Refused4 = 4;
constexpr int32_t kFail_SignedOut = 7;

// The progress block downloaded from the online storage (0x010BD6F0).
uint8_t g_cloudBuffer[kSaveGameSize];

// The GUI string table is loaded (0x00F6687C).
bool HasStrings()
{
    return ape::GetGuiStringTable() != nullptr;
}

// A system message with an OK button; false if it could not be shown.
bool ShowOk(const char* text)
{
    return ShowSystemMessage(text, kMessage_Ok);
}

// Signed out: the game update asks the user to sign in.
void RequestSignIn()
{
    if (!(g_systemEventFlags & kSysFlag_Suspend80))
        OnSignInStateChanged(-1);
}

} // namespace

// @func 0x00475F70 SlyGame::UpdateCloudUploadPage
void SlyGame::UpdateCloudUploadPage(bool layered)
{
    auto step = [&]() -> int { return layered ? GetState(2) : field_20; };
    auto go = [&](uint8_t next) {
        if (layered) {
            previousMainState = m_states[0];
            gameplay::StateMachine::SetState(2, next);
        } else {
            field_20 = next;
        }
    };
    // Steps: 0 start, 1 uploading, 2 wait for the message, 3 done.
    switch (step()) {
    case 0:
        if (stateFlags & 0x80) {
            RecordResumePoint();
            hud::ShowBusyElement();
            go(1);
        } else if (HasStrings()) {
            go(ShowOk(FindString("STR_CLOUD_NO_DATA", "[Missing cloud message]")) ? 2 : 3);
        }
        return;
    case 1: {
        const int32_t result = CloudUploadGame(&progress, kSaveGameSize);
        if (result == kSave_Success) {
            hud::HideBusyElement();
            if (!HasStrings())
                go(3);
            else
                go(ShowOk(FindString("STR_CLOUD_UPLOAD_SUCCESS", "[Missing cloud message]")) ? 2 : 3);
        } else if (result == kSave_Failed) {
            hud::HideBusyElement();
            const int32_t reason = GetLastSaveFailReason();
            if (reason == kFail_SignedOut) {
                RequestSignIn();
                go(3);
            } else if (reason == kFail_Refused4 || reason == kFail_Refused) {
                go(ShowOk(SaveRefusalMessage(SaveErrorCode())) ? 2 : 3);
            } else if (reason == kFail_Busy || !HasStrings()) {
                go(3);
            } else {
                go(ShowOk(FindString("STR_CLOUD_UPLOAD_ERROR", "[Missing cloud message]")) ? 2 : 3);
            }
        }
        return;
    }
    case 2:
        if (PollSystemMessage() == kSystemMessage_Open)
            return;
        go(3);
        return;
    case 3:
        SaveFade(*this);
        if (layered) {
            RequestSubState(kSubState_FrontEnd);
        } else {
            field_23 = 0;
            OpenMenu(kPage_PauseMain, 0);
        }
        return;
    default:
        return;
    }
}

// @func 0x00472470 SlyGame::UpdateCloudDownloadPage
void SlyGame::UpdateCloudDownloadPage(bool layered)
{
    auto step = [&]() -> int { return layered ? GetState(2) : field_20; };
    auto go = [&](uint8_t next) {
        if (layered) {
            previousMainState = m_states[0];
            gameplay::StateMachine::SetState(2, next);
        } else {
            field_20 = next;
        }
    };
    // Steps: 0 confirm, 1 wait for the answer, 2 downloading, 3 save the
    // download, 4 wait for the save, 5 resume the downloaded game, 6 wait
    // for a message, 7 back to the menu.
    switch (step()) {
    case 0:
        std::memset(g_cloudBuffer, 0, sizeof(g_cloudBuffer));
        if (layered) {
            go(2);
            hud::ShowBusyElement();
        } else if (HasStrings()) {
            const bool shown = ShowSystemMessage(
                FindString("STR_CLOUD_DOWNLOAD_CONFIRM", "[Missing cloud message]"), kMessage_YesNo);
            go(shown ? 1 : 7);
        }
        return;
    case 1: {
        const int answer = PollSystemMessage();
        if (answer == kSystemMessage_Open)
            return;
        if (answer == kSystemMessage_Yes) {
            hud::ShowBusyElement();
            go(2);
        } else {
            go(7);
        }
        return;
    }
    case 2: {
        const int32_t result = CloudDownloadGame(g_cloudBuffer, sizeof(g_cloudBuffer));
        if (result == kSave_Success) {
            hud::HideBusyElement();
            go(3);
        } else if (result == kSave_Failed) {
            hud::HideBusyElement();
            const int32_t reason = GetLastSaveFailReason();
            if (reason == kFail_SignedOut) {
                RequestSignIn();
                go(7);
            } else if (reason == kFail_Refused4 || reason == kFail_Refused) {
                go(ShowOk(SaveRefusalMessage(SaveErrorCode())) ? 6 : 7);
            } else if (reason == kFail_Busy || !HasStrings()) {
                go(7);
            } else {
                go(ShowOk(FindString("STR_CLOUD_DOWNLOAD_ERROR", "[Missing cloud message]")) ? 6 : 7);
            }
        }
        return;
    }
    case 3:
        // The download becomes the saved game.
        if (SaveGameToList(g_cloudBuffer, kSaveGameSize) != kSave_Busy)
            SaveGameToList(g_cloudBuffer, kSaveGameSize);
        go(4);
        return;
    case 4: {
        const int32_t result = SaveGameToList(&progress, kSaveGameSize);
        if (result == kSave_Success) {
            std::memcpy(&progress, g_cloudBuffer, kSaveGameSize);
            go(5);
        } else if (result == kSave_Failed) {
            go(7);
        }
        return;
    }
    case 5:
        SaveFade(*this);
        stateFlags |= 0x80;
        ResumeSavedGame();
        if (!layered) {
            field_23 = 0;
            OpenMenu(kPage_Loaded, 0);
            field_22 = 6;
        }
        return;
    case 6:
        if (PollSystemMessage() == kSystemMessage_Open)
            return;
        go(7);
        return;
    case 7:
        SaveFade(*this);
        if (layered) {
            RequestSubState(kSubState_FrontEnd);
        } else {
            field_23 = 0;
            OpenMenu(kPage_PauseMain, 0);
        }
        return;
    default:
        return;
    }
}

} // namespace sly
