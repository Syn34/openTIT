// openTIT - Application lifecycle.
#include "sly/SlyApp.h"
#include "sly/LoadingScreen.h"
#include "sly/frame/FrameServices.h"

#include "ape/core/ApeString.h"
#include "ape/core/ApeSystem.h"
#include "ape/input/ApeInputDevice.h"
#include "ape/input/ApeInputMgr.h"
#include "ape/level/ApeGui.h"
#include "ape/memory/ApeMemStack.h"
#include "ape/tuning/ApeTuning.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "sly/game/FxEffects.h"

namespace sly::entity { void RunListDComponents(); } // EntityRenderLists.cpp

namespace sly {

SlyApp g_app;
int32_t g_appState = kAppState_Starting;
uint32_t g_systemEventFlags = 0;

// Game side teardown before the engine's: the loading screen thread and its
// resources go first (0x000AC03C).
// NOTE: the console also drops the network manager callback of AppInit; the
// PC build has no such service.
static void GameTeardown() { LoadingScreenShutdown(); }

// The GUI renders into the full display (no viewport) and is shut down
// with the application.
static void GuiSystemSetup() { ape::InitGuiRendering(nullptr); }
static void GuiSystemTeardown() { ape::ShutdownGui(); }

// Game teardown, then the engine's own (ape::SystemShutdown, which shuts
// the world down).
static void EngineTeardown()
{
    GameTeardown();
    ape::SystemShutdown();
}


// @func 0x00463000 AppInit
bool AppInit(SlyApp& app)
{
    AppRuntime& rt = GetAppRuntime();
    rt.frameTime = 1.0f / 60.0f;
    GuiSystemSetup();

    for (int i = 0; i < kLocalPlayerCount; ++i) {
        rt.players[i].index = (uint8_t)i;
        rt.players[i].pad = ape::input::ApeInputMgr::CreatePad();
        rt.cursors[i] = ape::FindGuiObject(ape::TempFormat("Common.Cursors.%02d", i + 1), nullptr);
    }

    ape::LoadTuningFile("Scripts/Tuning.xml", !app.optV);
    app.field_04 = 0;
    for (bool& flag : GetSystemOverlay().showsPopup)
        flag = true;

    // The game world (SlyGame::SlyGame builds the views, registrations and
    // managers).
    g_game = new SlyGame;
    app.game = g_game;
    g_game->Begin();

    rt.frameStack = new ape::ApeMemStack(0xE000, 0, false);
    return true;
}

// 0x000D0298 (entity::RunListDComponents): light volumes, then the
// components of render list D.
static void UpdateRegisteredObjects()
{
    entity::RunListDComponents();
}

// 0x002F481C (game::ApplyMotionTrailState): the motion trail switch queued
// during the frame reaches the main view's effect.
static void FlushQueuedWorldValue()
{
    game::ApplyMotionTrailState();
}

// @func 0x00458BAC AppEndFrame
// phase 0: end of the simulation frame, 1: end of the render frame,
// 2: both (single-threaded frame).
void AppEndFrame(SlyGame* game, int phase)
{
    if (phase == 0 || phase == 2) {
        EndFrameHook();
        SwapDebugBuffersIfRequested();
        FlipFrameCounters();
        UpdateRegisteredObjects();
        FlushQueuedWorldValue();
        if (FrameBufferPair* buffers = GetGameFrameBuffers())
            buffers->Swap();
        RunEndOfFrameCallbacks();
    }
    if (phase == 1 || phase == 2) {
        if (game)
            game->ResetFrameLists();
    }
}

// @func 0x00458940 AppShutdown
void AppShutdown(SlyApp& app)
{
    AppRuntime& rt = GetAppRuntime();
    SetAppShuttingDown(true);

    if (rt.frameStack) {
        rt.frameStack->Reset();
        delete rt.frameStack;
        rt.frameStack = nullptr;
    }

    // NOTE: virtual slot 8 of the pad device with argument 0; read as
    // "stop rumble on motor 0". The pads themselves are owned by the input
    // manager.
    for (AppPlayer& player : rt.players) {
        if (player.pad) {
            player.pad->StopRumble(0);
            player.pad = nullptr;
        }
    }

    if (app.game) {
        delete app.game;
        if (g_game == app.game)
            g_game = nullptr;
        app.game = nullptr;
    }

    GuiSystemTeardown();
    EngineTeardown();
}

} // namespace sly
