// openTIT - The platform layer of builds without SDL: always headless.
#if !defined(OPENTIT_HAS_SDL)

#include "platform/Window.h"

namespace plat {

bool StartWindowSystem() { return false; }
void StopWindowSystem() {}
bool OpenGameWindow(const char*, int, int) { return false; }
void CloseGameWindow() {}
bool HasGameWindow() { return false; }
void PumpWindowEvents() {}
bool AcquireGlContext() { return false; }
void ReleaseGlContext() {}
void* GetGlFunction(const char*) { return nullptr; }
void SetSwapInterval(int) {}
void SwapGameWindow() {}
void GetWindowPixelSize(int* width, int* height) { *width = *height = 0; }

} // namespace plat

#endif
