// openTIT - The platform layer of builds without SDL: always headless.
#if !defined(OPENTIT_HAS_SDL)

#include "platform/Window.h"

#include "platform/Platform.h"

namespace plat {

bool StartWindowSystem() { return false; }
void StopWindowSystem() {}
bool OpenGameWindow(const char*, int, int) { return false; }
void SetWindowIcon(const uint8_t*, int, int) {}
void UseMotionSensors(bool) {}
void CloseGameWindow() {}
bool HasGameWindow() { return false; }
void PumpWindowEvents() {}
void AcceptDroppedFiles(bool) {}
std::string TakeDroppedFile() { return std::string(); }
void AcceptTyping(bool) {}
bool AcceptsTyping() { return false; }
std::string TakeTyping() { return std::string(); }
void ShowErrorMessage(const std::string& text) { Log(LogLevel::Error, "%s\n", text.c_str()); }
MessageAnswer AskInWindow(const std::string&, bool, bool) { return MessageAnswer::Unavailable; }
bool IsWindowThread() { return false; }
bool AcquireGlContext() { return false; }
void ReleaseGlContext() {}
void* GetGlFunction(const char*) { return nullptr; }
void SetSwapInterval(int) {}
void SwapGameWindow() {}
bool PaceGameWindow(double) { return false; }
void GetWindowPixelSize(int* width, int* height) { *width = *height = 0; }
bool GetMonitorSize(int*, int*) { return false; }

} // namespace plat

#endif
