// openTIT - The application's per-frame tick (AppTick) and the pieces of
// application state it owns: the system notice popup, the pad disconnect
// pause and the movie pause on suspension.
#include "ape/level/ApeGuiMovie.h"
#include "sly/SlyApp.h"

#include "agl/AglDisplay.h"
#include "agl/AglDrawList.h"
#include "agl/AglRenderTarget.h"
#include "ape/core/ApeString.h"
#include "ape/core/ApeSysUtil.h"
#include "ape/input/ApeInputDevice.h"
#include "ape/input/ApeInputMgr.h"
#include "ape/level/ApeGui.h"
#include "ape/memory/ApeMemStack.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/sys/ApePlatform.h"
#include "ape/world/ApeBase.h"
#include "platform/Platform.h"
#include "sly/game/FrameRate.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SlyGameStateData.h"
#include "sly/game/SlyGameRender.h"

#include <cstring>

namespace sly {

namespace entity { void ClearInstanceRenderLists(); }

bool GuiPopupEventFilter(const ape::GuiEvent* event);   // SlyGameMenus.cpp
extern int32_t g_padDialogState;

namespace {

// State of the previous tick (0x00F65BEC).
int32_t g_previousAppState = kAppState_Starting;
// Output width the viewports were last set up for (0x00F65DE8).
uint16_t g_viewportWidth = 0;
// Pad disconnect pause: armed while some pad is connected (0x00F65DEA);
// frames left before pausing once every pad is gone (0x00F65DEC, -1: not
// counting).
bool g_padPauseArmed = true;
int32_t g_padPauseCountdown = -1;
// Debug switch (0x010BB8FC): randomly stalls frames by 16 ms. NOTE: no
// writer is known; off.
bool g_debugFrameStall = false;

// Main and GUI render targets get the output viewport again when the output
// size changes.
void RefreshViewports(SlyGame& game)
{
    const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
    if (g_viewportWidth == display.width)
        return;
    g_viewportWidth = display.width;
    const uint16_t rect[4] = {display.originX, display.originY, display.width, display.height};
    if (game.mainView)
        game.mainView->SetViewport(rect);
    if (game.hud3dView)
        game.hud3dView->SetViewport(rect);
    if (game.postHud3dView)
        game.postHud3dView->SetViewport(rect);
    if (game.postHud2dView)
        game.postHud2dView->SetViewport(rect);
    if (agl::AglRenderTarget* gui = ape::GetGuiRenderTarget()) {
        gui->SetViewport(rect);
        gui->SetViewMatrix(ape::world::kWorldIdentity);
    }
}

void SetGuiVisible(const char* path, ape::ApeGuiObject* parent, bool visible)
{
    if (ape::ApeGuiObject* object = ape::FindGuiObject(path, parent))
        object->SetVisible(visible);
}

// Shows a text child of the notice with the notice's text.
void ShowNoticeText(const char* path, ape::ApeGuiObject* notice, const char* text)
{
    ape::ApeGuiObject* object = ape::FindGuiObject(path, notice);
    if (!object)
        return;
    object->SetVisible(true);
    if (object->GetType() == ape::kGuiObject_Text)
        object->SetText(text, false);
}

// Drops the notices of the one-shot kinds; when the notice goes away the
// popup is taken down. A pending notice of a screen-taking kind suspends
// the game behind the "Common.System_Message" popup.
void UpdateSystemOverlay(AppRuntime& rt)
{
    SystemOverlay& overlay = GetSystemOverlay();
    const int32_t wasPending = overlay.pending;
    if ((overlay.kind >= 0 && overlay.kind < 2) || overlay.kind == 3) {
        overlay.pending = 0;
        overlay.kind = 0;
    }
    // NOTE: the console calls CloseGuiPopup through a pointer AppInit installs.
    if (wasPending && !overlay.pending)
        CloseGuiPopup();
    if (!overlay.pending || overlay.kind < 0 || overlay.kind >= 4 || !overlay.showsPopup[overlay.kind])
        return;

    g_appState = kAppState_Suspended;
    GuiPopupState& popup = GetGuiPopup();
    if (!popup.object) {
        popup.savedFilter = ape::GetGuiFilter(&popup.savedFilterUser);
        popup.savedPadFilter = ape::GetGuiPadFilter(&popup.savedPadUser);
        SetGuiVisible("FrontEnd", nullptr, false);
        SetGuiVisible("InGame", nullptr, false);
        if (ape::ApeGuiObject* fade = ape::FindGuiObject("Common.Fade", nullptr)) {
            popup.fadeWasVisible = fade->IsVisible();
            fade->SetVisible(false);
        }
        if (ape::ApeGuiObject* loading = ape::FindGuiObject("Common.Loading", nullptr)) {
            popup.loadingWasVisible = loading->IsVisible();
            loading->SetVisible(false);
        }
        audio::SetPauseAll(true);
        ape::SetGuiPadFilter(GuiPadFilterForPlayers, nullptr);
        ape::SetGuiFilter(GuiPopupEventFilter, &g_app);
        // NOTE: GUI event 0x0C (popup opened); the object is still null here.
        ape::SendGuiEvent(0x0C, 0xFFFFFFFFu, popup.object, 0);
    }
    const int32_t kind = overlay.kind;
    popup.object = ape::FindGuiObject("Common.System_Message", nullptr);
    if (ape::ApeGuiObject* notice = popup.object) {
        notice->SetVisible(true);
        SetGuiVisible("BG", notice, true);
        ShowNoticeText("Text", notice, overlay.text);
        ShowNoticeText("BG_Text", notice, overlay.text);
        if (kind == 3)
            SetGuiVisible("BG", notice, false);
    }
    for (int i = 0; i < kLocalPlayerCount; ++i) {
        if (!rt.cursors[i])
            rt.cursors[i] = ape::FindGuiObject(ape::TempFormat("Common.Cursors.%02d", i + 1), nullptr);
        if (rt.cursors[i])
            rt.cursors[i]->SetVisible(false);
    }
}

// The pad of each local game player; the game pauses (system flag 0x100)
// four frames after the last pad is gone, and resumes once a pad is back
// after the game handled the pause (pad dialog state 3).
void UpdatePadDisconnectPause(AppRuntime& rt, SlyGame& game)
{
    auto anyPadConnected = [&]() {
        for (int i = 0; i < game.localPlayerCount; ++i) {
            const uint8_t pad = game.Player(i).padIndex;
            if (pad < kLocalPlayerCount && rt.players[pad].IsPadConnected())
                return true;
        }
        return false;
    };
    if (g_padPauseArmed) {
        if (anyPadConnected()) {
            g_padPauseCountdown = -1;
        } else if (g_padPauseCountdown == 0) {
            g_padPauseArmed = false;
            g_systemEventFlags |= kSysFlag_Suspend100;
            g_padDialogState = 0;
        } else {
            g_padPauseCountdown = g_padPauseCountdown < 0 ? 3 : g_padPauseCountdown - 1;
        }
    } else if (g_padDialogState == 3 && anyPadConnected()) {
        g_padPauseCountdown = -1;
        g_systemEventFlags &= ~uint32_t(kSysFlag_Suspend100);
        g_padPauseArmed = true;
        g_padDialogState = 0;
    }
}

void GuiMovieSetPaused(void* movie, bool paused)
{
    if (movie)
        static_cast<ape::GuiMovie*>(movie)->SetPaused(paused);
}

// Empty hooks of the shipping build run between the input update and the
// system callbacks (the second one is given a global word, 0x010C2C28).
// @func 0x004A8AC8 AppInputHook
void AppInputHook() {}
// @func 0x004A8ACC AppInputHookWithArg
void AppInputHookWithArg(uint32_t value) { (void)value; }

} // namespace

// NOTE: SlyGame::Update (0x00469D98) sets it to 3; the meaning of the
// values is not decoded.
int32_t g_padDialogState = 0;

SystemOverlay& GetSystemOverlay()
{
    static SystemOverlay s_overlay;
    return s_overlay;
}

GuiPopupState& GetGuiPopup()
{
    static GuiPopupState s_popup;
    return s_popup;
}

// GetState(0) is already the requested state while a transition runs, but the data still belongs to the
// state being left. After a level the movies of the episode's end play without a change of the main
// state itself: there the end of the transition tells.
// NOTE: the console does not check; it clears the data where it asks for state 3 (RestartLevelState) and
// never asks from the front end, whose data starts with a flag that would pass for a pointer.
bool SlyGame::MovieStateHasData() const
{
    return m_states[0] == GetState(0) || !InTransition();
}

// @func 0x00458D6C SlyGame::HeldFrameObject
// The object behind a held frame (see HoldsFrame): the pointer at the start
// of the holding state's data, or the menu backdrop for menu pages
// 0x0E/0x0F. NOTE: the state data keeps a full pointer on PC.
void* SlyGame::HeldFrameObject()
{
    auto firstPointer = [this](uint32_t layer) -> void* {
        void* object = nullptr;
        if (const uint8_t* data = StateData(layer))
            std::memcpy(&object, data, sizeof object);
        return object;
    };
    if (GetState(1) == 0x0C)
        return firstPointer(1);
    if (GetState(0) == 2 || GetState(0) == 3)
        return MovieStateHasData() ? firstPointer(0) : nullptr;
    if (GetState(0) == 0 && GetState(1) == 6)
        return firstPointer(1);
    if (GetState(0) == 0 && (GetState(1) == 0x19 || GetState(1) == 0x18) && GetState(2) > 0)
        return firstPointer(1);
    if (menu != 0x0F && menu != 0x0E)
        return nullptr;
    if (!field_20)
        return nullptr;
    return g_menuMovies.movie;
}

// @func 0x0045B858 AppTick
// One application frame: viewports, the system notice popup, the frame
// clock, input, system events, the game world update (time stopped while
// suspended), the GUI and audio updates, the render submission and the
// engine services. Returns the new application state.
int32_t AppTick(SlyApp& app)
{
    AppRuntime& rt = GetAppRuntime();
    SlyGame& game = *app.game;
    g_previousAppState = g_appState;
    RefreshViewports(game);
    g_appState = kAppState_Running;
    rt.frameStack->Reset();
    UpdateSystemOverlay(rt);

    ape::BeginClockFrame();
    // This frame's list of the frame ring is open until SubmitFrame is done.
    if (SlyGame::FrameRing* ring = game.frameRing) {
        ring->field_14 = 1;
        ring->current->BeginFrame();
    }
    if (g_debugFrameStall && (ape::g_gameRandom.seed & 1)) {
        RandomUnit(ape::g_gameRandom);
        plat::SleepUsec(16000);
    }
    ape::input::ApeInputMgr::Update();
    UpdatePadDisconnectPause(rt, game);

    const float dt = ape::GetFrameClock().deltaTime;
    for (AppPlayer& player : rt.players)
        player.UpdateInput(dt);
    AppInputHook();
    AppInputHookWithArg(0);
    ape::SysUtilCheckCallbacks();

    if (g_systemEventFlags & kSysFlag_ExitGame)
        g_appState = kAppState_Quit;
    else if (g_systemEventFlags & (kSysFlag_SystemMenu | kSysFlag_Suspend80 | kSysFlag_Suspend100))
        g_appState = kAppState_Suspended;
    else if (g_systemEventFlags & kSysFlag_ResumeRequest)
        g_appState = kAppState_Running;

    entity::ClearInstanceRenderLists();
    if (g_appState == kAppState_Suspended) {
        game.Update(0.0f);
    } else {
        game.Update(dt);
        if (game.GetState(0) == 4)
            g_appState = kAppState_Quit;
    }
    UpdateFrameRateTyping(game.menuFocus, dt);   // PC
    if (g_appState != kAppState_Suspended)
        ape::UpdateGui(dt);
    audio::UpdateAudio(dt, game.listener);
    SubmitFrame(game);
    if (SlyGame::FrameRing* ring = game.frameRing) {
        ring->field_14 = 0;
        ring->current->CloseVertexArea();
    }
    ape::EngineUpdate();

    // Entering or leaving the suspension pauses the audio (unless the game
    // had paused it already) and the held movie.
    const int32_t state = g_appState;
    if (g_previousAppState != state && (g_previousAppState != kAppState_Starting || state != kAppState_Running)) {
        void* movie = game.HeldFrameObject();
        if (state == kAppState_Suspended) {
            const bool alreadyPaused = audio::IsPauseAll();
            game.flags2D = uint8_t((game.flags2D & ~0x40) | (alreadyPaused ? 0x40 : 0));
            if (!alreadyPaused)
                audio::SetPauseAll(true);
            if (movie)
                GuiMovieSetPaused(movie, true);
        } else {
            if (!(game.flags2D & 0x40))
                audio::SetPauseAll(false);
            if (movie)
                GuiMovieSetPaused(movie, false);
        }
    }
    return g_appState;
}

} // namespace sly
