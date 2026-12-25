// openTIT - Window and OpenGL context on SDL2.
#if defined(OPENTIT_HAS_SDL)

#include "platform/Window.h"

#include "platform/Platform.h"
#include "platform/sdl/SdlBackends.h"

#if defined(_WIN32)
#include "platform/windows/Taskbar.h"
#include <SDL_syswm.h>
#endif

#include <chrono>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace plat {

namespace {

struct WindowState {
    bool started = false;
    std::thread::id mainThread;
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;
    std::deque<std::string> dropped;
};
WindowState g_window;

bool EnvironmentFlag(const char* name)
{
    const char* value = std::getenv(name);
    return value && *value && std::strcmp(value, "0") != 0;
}

// Message boxes do not break long lines everywhere.
std::string WrapText(const std::string& text)
{
    constexpr size_t kLineLength = 72;
    std::string wrapped;
    size_t lineStart = 0, lastSpace = std::string::npos;
    for (const char c : text) {
        wrapped += c;
        if (c == '\n') {
            lineStart = wrapped.size();
            lastSpace = std::string::npos;
        } else if (c == ' ') {
            lastSpace = wrapped.size() - 1;
        }
        if (wrapped.size() - lineStart > kLineLength && lastSpace != std::string::npos) {
            wrapped[lastSpace] = '\n';
            lineStart = lastSpace + 1;
            lastSpace = std::string::npos;
        }
    }
    return wrapped;
}

void ToggleFullscreen()
{
    const bool fullscreen = (SDL_GetWindowFlags(g_window.window) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
    SDL_SetWindowFullscreen(g_window.window, fullscreen ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
}

} // namespace

namespace {
// Refresh rate of the monitor the window is on; looked up on the window's thread.
std::atomic<int> g_monitorHz{0};
bool g_followMonitor = false;    // the game asked for the monitor's rhythm
int g_swapInterval = -1;         // what the context is set to

void LookUpMonitorRate()
{
    static uint32_t s_nextLook = 0;
    const uint32_t now = SDL_GetTicks();
    if (!g_window.window || int32_t(now - s_nextLook) < 0)
        return;
    s_nextLook = now + 1000;
    SDL_DisplayMode mode{};
    const int display = SDL_GetWindowDisplayIndex(g_window.window);
    if (display < 0 || SDL_GetCurrentDisplayMode(display, &mode) != 0)
        return;
    if (g_monitorHz.exchange(mode.refresh_rate) != mode.refresh_rate)
        Log(LogLevel::Info, "Monitor: %dx%d at %d Hz\n", mode.w, mode.h, mode.refresh_rate);
}

// Only a monitor of the game's own frame rate can time the frames: on any other waiting for it
// gives an uneven picture, and a wrong speed on top.
int g_framesPerSecond = 60;      // what the game is timed to (render thread)
bool MonitorTimesFrames()
{
    return g_followMonitor && std::abs(g_monitorHz.load() - g_framesPerSecond) <= 1;
}
} // namespace

bool StartWindowSystem()
{
    if (g_window.started)
        return true;
    if (EnvironmentFlag("OPENTIT_HEADLESS"))
        return false;
    // The game keeps its own main(), so SDL must not expect to own it; its
    // Ctrl+C handling would replace the game's.
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    // A message box over the full screen window must not make it go away.
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    // Real pixels: Windows would otherwise draw a small window and blow it up on a monitor whose
    // display scale is above 100 %.
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        Log(LogLevel::Warning, "No display (%s): running headless\n", SDL_GetError());
        return false;
    }
#if defined(_WIN32)
    windows::NameForTaskbar();
#endif
    SDL_EventState(SDL_DROPFILE, SDL_DISABLE);   // until AcceptDroppedFiles()
    g_window.started = true;
    g_window.mainThread = std::this_thread::get_id();
    sdl::InstallPads();
    sdl::InstallAudio();
    return true;
}

void StopWindowSystem()
{
    if (!g_window.started)
        return;
    sdl::RemoveAudio();
    sdl::RemovePads();
    CloseGameWindow();
    g_window.started = false;
    SDL_Quit();
}

// The pointer has nothing to do in the game: it hides over the window while the window is the
// active one, except where files are dropped on it.
static void UpdateMousePointer(bool active)
{
    const bool dropping = SDL_EventState(SDL_DROPFILE, SDL_QUERY) == SDL_ENABLE;
    SDL_ShowCursor(active && !dropping ? SDL_DISABLE : SDL_ENABLE);
}

bool OpenGameWindow(const char* title, int width, int height)
{
    if (!g_window.started || g_window.window)
        return g_window.window != nullptr;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);   // the game draws into textures

    // On a monitor with many pixels the window starts larger, two thirds as wide as the screen.
    SDL_DisplayMode desktop{};
    if (SDL_GetDesktopDisplayMode(0, &desktop) == 0 && desktop.w * 2 / 3 > width) {
        height = desktop.w * 2 / 3 * height / width;
        width = desktop.w * 2 / 3;
    }
    g_window.window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height,
                                       SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!g_window.window) {
        Log(LogLevel::Warning, "Cannot open the game window: %s\n", SDL_GetError());
        return false;
    }
    g_window.context = SDL_GL_CreateContext(g_window.window);
    if (!g_window.context) {
        Log(LogLevel::Warning, "OpenGL 3.3 is not available: %s\n", SDL_GetError());
        CloseGameWindow();
        return false;
    }
    SDL_GL_MakeCurrent(g_window.window, nullptr);
    UpdateMousePointer(true);
    return true;
}

void CloseGameWindow()
{
    if (g_window.context)
        SDL_GL_DeleteContext(g_window.context);
    if (g_window.window)
        SDL_DestroyWindow(g_window.window);
    g_window.context = nullptr;
    g_window.window = nullptr;
}

bool HasGameWindow()
{
    return g_window.window != nullptr;
}

void SetWindowIcon(const uint8_t* rgba, int width, int height)
{
    if (!g_window.window)
        return;
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(const_cast<uint8_t*>(rgba), width, height, 32, width * 4,
                                                              SDL_PIXELFORMAT_RGBA32);
    if (!surface)
        return;
    SDL_SetWindowIcon(g_window.window, surface);
    SDL_FreeSurface(surface);
#if defined(_WIN32)
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(g_window.window, &info))
        windows::SetTaskbarIcon(info.info.win.window, rgba, width, height);
#endif
}

namespace {
std::mutex g_typingLock;
std::string g_typing;
std::atomic<bool> g_acceptsTyping{false};

// True for a key that belongs to the text being typed.
bool KeepTyping(SDL_Scancode key)
{
    if (!g_acceptsTyping)
        return false;
    char typed = 0;
    if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_9)
        typed = char('1' + (key - SDL_SCANCODE_1));
    else if (key >= SDL_SCANCODE_KP_1 && key <= SDL_SCANCODE_KP_9)
        typed = char('1' + (key - SDL_SCANCODE_KP_1));
    else if (key == SDL_SCANCODE_0 || key == SDL_SCANCODE_KP_0)
        typed = '0';
    else if (key == SDL_SCANCODE_BACKSPACE || key == SDL_SCANCODE_DELETE)
        typed = '\b';
    else if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER)
        typed = '\n';
    if (!typed)
        return false;
    std::lock_guard<std::mutex> lock(g_typingLock);
    g_typing += typed;
    return true;
}
} // namespace

void AcceptTyping(bool accept)
{
    if (g_acceptsTyping.exchange(accept) == accept)
        return;
    std::lock_guard<std::mutex> lock(g_typingLock);
    g_typing.clear();
}

bool AcceptsTyping() { return g_acceptsTyping; }

std::string TakeTyping()
{
    std::lock_guard<std::mutex> lock(g_typingLock);
    return std::exchange(g_typing, std::string());
}

void PumpWindowEvents()
{
    if (!g_window.started || std::this_thread::get_id() != g_window.mainThread)
        return;
    LookUpMonitorRate();
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_QUIT:
            PostSystemEvent(kSystemEvent_RequestExitGame);
            break;
        case SDL_KEYDOWN:
            if (!event.key.repeat && g_window.window &&
                (event.key.keysym.sym == SDLK_F11 ||
                 (event.key.keysym.sym == SDLK_RETURN && (event.key.keysym.mod & KMOD_ALT))))
                ToggleFullscreen();
            else if (!KeepTyping(event.key.keysym.scancode))
                sdl::HandlePadEvent(event);
            break;
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)
                UpdateMousePointer(true);
            else if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
                UpdateMousePointer(false);
            sdl::HandlePadEvent(event);
            break;
        case SDL_DROPFILE:
            g_window.dropped.emplace_back(event.drop.file ? event.drop.file : "");
            SDL_free(event.drop.file);
            break;
        default:
            sdl::HandlePadEvent(event);
            break;
        }
    }
}

void AcceptDroppedFiles(bool accept)
{
    SDL_EventState(SDL_DROPFILE, accept ? SDL_ENABLE : SDL_DISABLE);
    g_window.dropped.clear();
    UpdateMousePointer(g_window.window && SDL_GetKeyboardFocus() == g_window.window);
}

std::string TakeDroppedFile()
{
    if (g_window.dropped.empty())
        return std::string();
    std::string path = std::move(g_window.dropped.front());
    g_window.dropped.pop_front();
    return path;
}

void ShowErrorMessage(const std::string& text)
{
    Log(LogLevel::Error, "%s\n", text.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kGameWindowTitle, text.c_str(), g_window.window);
}

bool IsWindowThread()
{
    return g_window.window && std::this_thread::get_id() == g_window.mainThread;
}

MessageAnswer AskInWindow(const std::string& text, bool yesNo, bool defaultNo)
{
    if (!IsWindowThread())
        return MessageAnswer::Unavailable;
    constexpr int kYes = 1, kNo = 2;
    constexpr Uint32 kReturn = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
    constexpr Uint32 kEscape = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
    const SDL_MessageBoxButtonData ok[] = { { kReturn | kEscape, kYes, "OK" } };
    const SDL_MessageBoxButtonData yesOrNo[] = { { defaultNo ? 0 : kReturn, kYes, "Yes" },
                                                 { defaultNo ? kReturn | kEscape : kEscape, kNo, "No" } };
    const std::string message = WrapText(text);
    SDL_MessageBoxData box = {};
    box.flags = yesNo ? SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_INFORMATION;
    box.flags |= SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;
    box.window = g_window.window;
    box.title = kGameWindowTitle;
    box.message = message.c_str();
    box.numbuttons = yesNo ? 2 : 1;
    box.buttons = yesNo ? yesOrNo : ok;
    int pressed = -1;
    if (SDL_ShowMessageBox(&box, &pressed) != 0) {
        Log(LogLevel::Warning, "Cannot show a message box: %s\n", SDL_GetError());
        return MessageAnswer::Unavailable;
    }
    return pressed == kYes || !yesNo ? MessageAnswer::Yes : MessageAnswer::No;
}

bool AcquireGlContext()
{
    return g_window.context && SDL_GL_MakeCurrent(g_window.window, g_window.context) == 0;
}

void ReleaseGlContext()
{
    if (g_window.window)
        SDL_GL_MakeCurrent(g_window.window, nullptr);
}

void* GetGlFunction(const char* name)
{
    return SDL_GL_GetProcAddress(name);
}

void SetSwapInterval(int interval)
{
    g_followMonitor = interval != 0;
}

void SwapGameWindow()
{
    if (!g_window.window)
        return;
    const int interval = MonitorTimesFrames() ? 1 : 0;
    if (interval != g_swapInterval) {
        g_swapInterval = interval;
        SDL_GL_SetSwapInterval(interval);
    }
    SDL_GL_SwapWindow(g_window.window);
}

bool PaceGameWindow(double seconds)
{
    if (!g_window.window)
        return false;
    using Clock = std::chrono::steady_clock;
    static Clock::time_point s_next{};
    g_framesPerSecond = std::max(60, int(std::lround(1.0 / seconds)));   // half of 60 is still timed by a 60 Hz monitor
    const bool byMonitor = MonitorTimesFrames();
    // The monitor's rhythm is not exactly the clock's: a little less is asked for, so that this
    // wait never makes a frame miss the refresh it was meant for.
    const auto length = std::chrono::duration_cast<Clock::duration>(
        std::chrono::duration<double>(byMonitor ? seconds - 0.001 : seconds));
    Clock::time_point now = Clock::now();
    if (now - s_next > length)
        s_next = now;   // the first frame, or one that came late
    while (now < s_next) {
        const auto left = std::chrono::duration_cast<std::chrono::microseconds>(s_next - now).count();
        if (left > 1200)
            SleepUsec(uint64_t(left - 700));
        else
            std::this_thread::yield();
        now = Clock::now();
    }
    s_next = (byMonitor ? now : s_next) + length;
    return true;
}

void GetWindowPixelSize(int* width, int* height)
{
    *width = *height = 0;
    if (g_window.window)
        SDL_GL_GetDrawableSize(g_window.window, width, height);
}

bool GetMonitorSize(int* width, int* height)
{
    const int display = g_window.window ? SDL_GetWindowDisplayIndex(g_window.window) : 0;
    SDL_DisplayMode mode{};
    if (!g_window.started || SDL_GetDesktopDisplayMode(display < 0 ? 0 : display, &mode) != 0)
        return false;
    *width = mode.w;
    *height = mode.h;
    return true;
}

} // namespace plat

#endif
