// openTIT - Loading screen thread: while the main thread blocks on a boot
// step or a level load, a thread of its own keeps the screen alive (the
// zooming loading icon over the loading screen GUI) and plays the loading
// music. The GPU context is handed to that thread for as long as it runs.
#include "sly/LoadingScreen.h"

#include "agl/AglRenderThread.h"
#include "ape/core/ApeString.h"
#include "ape/core/ApeSystem.h"
#include "agl/AglVideo.h"
#include "agl/AglInit.h"
#include "agl/AglTexture.h"
#include "agl/AglRenderTarget.h"
#include "ape/level/ApeGui.h"
#include "platform/Platform.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/GameShellHooks.h"
#include "sly/tuning/LoadingScreenTuning.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace sly {

bool g_loadingScreenRequest = false;

namespace {

constexpr uint64_t kFrameSleepUsec = 30000;    // the thread draws about 30 times a second
constexpr float kPumpIntervalSeconds = 1.0f;   // system events are polled once a second
constexpr float kInitialZoom = 0.24f;

struct LoadingScreenState {
    // Loading screen GUI: the screen and its two labels (0x00F558E8..0x00F558F0).
    ape::ApeGuiObject* gui = nullptr;
    ape::ApeGuiObject* hintText = nullptr;
    ape::ApeGuiObject* topText = nullptr;
    audio::SoundBankDefs* bank = nullptr;      // 0x00F5590C the loading music
    audio::LibraryVoiceParams soundParams;     // 0x00F9CED0
    bool guiReady = false;                     // 0x00F9CDE0
    bool drawReady = false;                    // 0x00F9CDE1
    float zoom = kInitialZoom;                 // 0x00F9CEC0 the icon's zoom
    uint64_t startTicks = 0;                   // 0x00F9CEC8 time base at the start
    float pumpSeconds = 0.0f;                  // 0x00F9CDF0 time of the last system poll

    std::thread thread;                        // 0x00F9CDE8
    std::atomic<bool> running{false};          // 0x00F9CDF4
    // The two event flags of the hand-over ("StartLoadingScreen" and
    // "ContinueThread", 0x00F558F4 / 0x00F558F8).
    std::mutex handshake;
    std::condition_variable signal;
    bool threadStarted = false;
    bool mayContinue = false;
};

LoadingScreenState& State()
{
    static LoadingScreenState state;
    return state;
}

float SecondsNow()
{
    return float(double(plat::GetTimeBase()) / double(plat::GetTimeBaseFrequency()));
}

// Polls the system and leaves the application when it must stop: the
// loading thread is stopped first.
void PollOrExit()
{
    LoadingScreenState& s = State();
    if (AppPollSystemState())
        return;
    if (s.thread.joinable()) {
        s.running = false;
        s.thread.join();
    }
    AppExit();
}

// One frame of the loading screen: the icon over the GUI target.
// TODO(0x000ACA50 DrawLoadingScreen): the console draws the textured,
// zooming icon quad straight into the command buffer (once per eye in
// stereo); the port draws nothing yet, so the thread renders no frames.
void DrawLoadingScreen(uint64_t now)
{
    (void)now;
}

} // namespace

// Lazy set-up. The first boot only prepares the drawing; later calls load
// the loading music and find the loading screen GUI and its labels.
// NOTE: the console's draw resources (the icon's vertex declaration, the
// built-in material's shader constants and the screen matrix) belong to
// the unported draw (0x000ACA50) and are not made here.
// @func 0x000ABBE0 LoadingScreenInit
void LoadingScreenInit(bool firstBoot)
{
    LoadingScreenState& s = State();
    if (firstBoot) {
        s.drawReady = true;
        return;
    }
    if (s.guiReady)
        return;
    s.guiReady = true;
    const char* bankPath = g_loadingScreenSoundBank.Get();
    if (bankPath[0] != '\0')
        s.bank = audio::LoadSoundBankFromPath(bankPath);
    s.soundParams = audio::LibraryVoiceParams{};
    s.soundParams.volume = 1.0f;
    s.gui = ape::FindGuiObject("Common.Loading", nullptr);
    s.hintText = ape::FindGuiObject("HintText.Clip.text", s.gui);
    s.topText = ape::FindGuiObject("TopText.Clip.text", s.gui);
}

namespace {
agl::AglRenderTarget* g_guiTarget = nullptr;      // 0x00F558E4
agl::AglTextureImage* g_guiImage = nullptr;       // 0x00F55904
constexpr float kReferenceWidth = 1280.0f;        // the GUI is laid out for 1280 pixels
} // namespace

// NOTE: the console sizes the target from the engine configuration's
// render size (+0x04/+0x06); the port takes the video output's 2D mode.
// @func 0x000AC698 LoadingScreenPrepareGui
void LoadingScreenPrepareGui()
{
    LoadingScreenInit(false);
    LoadingScreenState& s = State();
    if (!s.gui)
        return;
    s.gui->SetVisible(true);
    if (g_guiTarget) {
        g_guiTarget->Release();
        g_guiTarget = nullptr;
    }
    g_guiTarget = agl::AglRenderTarget::CreateForTexture(agl::CreateDisplayTexture());
    ape::StrCopyBounded(g_guiTarget->name, "RenderTarget_LoadingScreenGUI", sizeof(g_guiTarget->name));
    g_guiTarget->SetProjectionType(agl::kAglProjection_Ortho);
    const agl::AglVideoOutput& video = agl::GetVideoOutput();
    const uint16_t viewport[4] = {0, 0, video.width2D, video.height2D};
    g_guiTarget->SetViewport(viewport);
    g_guiTarget->CopyToRenderCopy();
    const float scaleX = ape::g_engineConfig.field_022 ? float(video.width2D) / kReferenceWidth : 1.0f;
    s.gui->SetScale({scaleX, 1.0f, 1.0f, 0.0f});
}

// @func 0x000AC83C LoadingScreenGuiImage
agl::AglTextureImage* LoadingScreenGuiImage()
{
    // NOTE: the console does not check for a missing target.
    const bool ready = g_guiTarget && g_guiTarget->renderCopy && g_guiTarget->renderCopy->texture;
    g_guiImage = ready ? &g_guiTarget->renderCopy->texture->image : nullptr;
    return g_guiImage;
}

// Application shut-down: the music is unloaded and the GUI forgotten.
// NOTE: the console also releases the loading icon texture, which the port
// does not create.
// @func 0x000AC03C LoadingScreenShutdown
void LoadingScreenShutdown()
{
    LoadingScreenState& s = State();
    audio::FreeSoundBank(s.bank);
    s.bank = nullptr;
    s.gui = nullptr;
    s.hintText = nullptr;
    s.topText = nullptr;
}

// The loading screen GUI goes away; its labels are cleared.
// @func 0x000AC39C LoadingScreenGuiHide
void LoadingScreenGuiHide()
{
    LoadingScreenState& s = State();
    if (!s.gui || !s.hintText)
        return;
    s.gui->SetVisible(false);
    s.hintText->SetText("", false);
    if (s.topText)
        s.topText->SetText("", false);
}

// Called while the main thread blocks: once a second the system is polled
// (the application leaves when it must stop).
// @func 0x000AC890 LoadingScreenPump
void LoadingScreenPump()
{
    LoadingScreenState& s = State();
    const float now = SecondsNow();
    if (now - s.pumpSeconds < kPumpIntervalSeconds)
        return;
    s.pumpSeconds = now;
    PollOrExit();
}

// The loading thread: it waits until the GPU context is its own, starts
// the loading music and draws until it is stopped, but always for at least
// Game.LoadingScreen.ZoomSpeed seconds and until the music has ended.
// @func 0x000AD910 LoadingScreenThread
void LoadingScreenThread()
{
    LoadingScreenState& s = State();
    {
        std::unique_lock<std::mutex> lock(s.handshake);
        s.threadStarted = true;
        s.signal.notify_all();
        s.signal.wait(lock, [&s] { return s.mayContinue; });
        s.mayContinue = false;
    }

    audio::SoundHandle music = 0;
    bool hasMusic = false;
    const int32_t soundIndex = g_loadingScreenSoundIndex.Get();
    if (s.bank && soundIndex >= 0) {
        // NOTE: the console starts sound 0 of the bank (0x0044DC1C ignores
        // the index it is handed); the index tuning defaults to 0.
        music = audio::Backend().PlaySound(s.bank->libraryBank, soundIndex, s.soundParams);
        hasMusic = true;
    }

    const uint64_t minTicks =
        uint64_t(double(g_loadingScreenZoomSpeed.Get()) * double(plat::GetTimeBaseFrequency()));
    uint64_t now = plat::GetTimeBase();
    auto minimumShown = [&] { return now - s.startTicks >= minTicks; };
    if (!s.running && minimumShown())
        return;

    for (;;) {
        // NOTE: the console first updates the game's AR debug server
        // (game world +0x1286A4) from this thread; the port leaves it to the
        // main thread, which may be building the game world meanwhile.
        // The console then begins a GPU frame here, binds the back buffer,
        // draws (both eyes in stereo) and ends the frame (0x00532A60).
        DrawLoadingScreen(now);
        plat::SleepUsec(kFrameSleepUsec);
        now = plat::GetTimeBase();

        bool keepGoing = s.running || !minimumShown();
        if (!s.running && hasMusic)
            keepGoing = keepGoing || audio::IsStreamPlaying(music);
        if (!keepGoing)
            break;
    }
}

// @func 0x000AC0F0 LoadingScreenStart
void LoadingScreenStart(bool firstBoot)
{
    LoadingScreenState& s = State();
    if (!g_loadingScreenEnable.Get() || s.running)
        return;
    LoadingScreenInit(firstBoot);
    // NOTE: on the first boot the console also loads the loading icon
    // (MEM:LoadingScreenIcon.tga, built in) for the draw, which the port
    // does not have yet.
    s.running = true;
    s.zoom = kInitialZoom;
    s.startTicks = plat::GetTimeBase();
    s.pumpSeconds = SecondsNow();
    SetLoadingScreenPump(&LoadingScreenPump);

    {
        std::lock_guard<std::mutex> lock(s.handshake);
        s.threadStarted = false;
        s.mayContinue = false;
    }
    s.thread = std::thread(&LoadingScreenThread);
    // Once the thread runs it owns the GPU context, then it may go on.
    std::unique_lock<std::mutex> lock(s.handshake);
    s.signal.wait(lock, [&s] { return s.threadStarted; });
    s.threadStarted = false;
    agl::SetGpuContextOwner(s.thread.get_id());
    s.mayContinue = true;
    s.signal.notify_all();
}

// @func 0x000AC478 LoadingScreenStop
void LoadingScreenStop()
{
    LoadingScreenState& s = State();
    if (!s.thread.joinable())
        return;
    LoadingScreenGuiHide();
    s.running = false;
    s.thread.join();
    if (!AppPollSystemState())
        AppExit();
    // The GPU context goes back to the main thread.
    agl::SetGpuContextOwner(std::this_thread::get_id());
    SetLoadingScreenPump(nullptr);
}

bool LoadingScreenThreadRunning()
{
    return State().thread.joinable();
}

} // namespace sly
