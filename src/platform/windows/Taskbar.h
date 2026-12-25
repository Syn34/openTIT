// openTIT - The program in the task bar of Windows.
//
// A button in the task bar belongs to a program identity, not to a window. Without one of its own the button takes
// the picture of the program's file, and a pinned button keeps it.
#pragma once

#include <cstdint>

namespace plat::windows {

// Gives the program its identity; before the first window opens.
void NameForTaskbar();
// The picture (rows from the top, red, green, blue, opacity) for the button of a window (an HWND), running or
// pinned. Windows reads it from a file, which goes into the user folder.
void SetTaskbarIcon(void* window, const uint8_t* rgba, int width, int height);

} // namespace plat::windows
