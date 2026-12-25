// openTIT - The PC platform layer: window, OpenGL context, input and sound output.
//
// Implemented on SDL2 (platform/sdl). In a build without SDL, or when it
// cannot open a display, StartWindowSystem() returns false and the game runs
// headless: the null GPU device, a pad at rest and the clock-driven sound ring.
#pragma once

#include <cstdint>
#include <string>

namespace plat {

// Brings up the window system and installs the keyboard/gamepad backend and
// the sound output. Call once, on the main thread, before anything else in
// this header. False when the game runs headless (no SDL in this build, no
// display, or OPENTIT_HEADLESS set in the environment).
bool StartWindowSystem();
void StopWindowSystem();

// Opens the game window with an OpenGL 3.3 core context (main thread). The
// context is current on no thread afterwards.
bool OpenGameWindow(const char* title, int width, int height);
inline constexpr char kGameWindowTitle[] = "Sly Cooper: Thieves in Time";
void CloseGameWindow();
bool HasGameWindow();
// The picture of the window in its title bar and the task bar: rows from the top, four bytes
// (red, green, blue, opacity) per pixel.
void SetWindowIcon(const uint8_t* rgba, int width, int height);

// Handles the window's events; closing it posts the "exit game" system
// event. Main thread only: other callers return without doing anything.
void PumpWindowEvents();

// Files and folders dropped on the window, while they are accepted (UTF-8 paths, one per
// call, empty when there is none).
void AcceptDroppedFiles(bool accept);
std::string TakeDroppedFile();

// Digits, backspace ('\b') and enter ('\n') typed on the keyboard since the last call, while they
// are asked for; they do not act as pad buttons meanwhile.
void AcceptTyping(bool accept);
bool AcceptsTyping();
std::string TakeTyping();

// Shows a message box and waits for it; only logs the text when that is impossible.
void ShowErrorMessage(const std::string& text);

// A question over the game window; waits for the answer. Only the thread that owns the window
// can ask: elsewhere, and without a window, the result is Unavailable. Closing the box counts
// as "no", or as "ok" when that is the only button.
enum class MessageAnswer { Unavailable, Yes, No };
MessageAnswer AskInWindow(const std::string& text, bool yesNo, bool defaultNo);
bool IsWindowThread();

// Whether the game gets the motion sensors of the pads; without them the left stick stands in.
void UseMotionSensors(bool use);

// OpenGL context of the game window. A context belongs to one thread at a
// time: whoever makes it current must release it again.
bool AcquireGlContext();
void ReleaseGlContext();
void* GetGlFunction(const char* name);
// 1 asks for the monitor's own rhythm. It is used when the monitor has the game's frame rate; on
// any other the frames are timed (PaceGameWindow).
void SetSwapInterval(int interval);
void SwapGameWindow();
// After a swap: waits until 'seconds' have passed since the frame before, unless the monitor has
// done that already. False without a window.
bool PaceGameWindow(double seconds);
void GetWindowPixelSize(int* width, int* height);
// Pixels of the monitor the window is on (the first one without a window); false without any.
bool GetMonitorSize(int* width, int* height);

} // namespace plat
