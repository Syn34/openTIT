// openTIT - Choosing the folder of the game's files when the program starts.
#pragma once

namespace sly {

// Finds the game's files and makes their folder the data root. In this order: a path on the
// command line (which is also what dropping a folder on the program's icon gives; it is taken
// out of the arguments), OPENTIT_DATA, the folder saved in the settings, the program's own
// folder and the current one. When none has the game, or the one asked for is no good, the
// window shows the setup screen until a folder that does is dropped on it. A folder given by
// dropping is saved for the next start.
//
// False when the program should end: the user closed the window, or there is no window to
// draw in. Without a window system (headless) it always returns true.
bool ChooseGameFolder(int& argc, char** argv, bool hasWindowSystem);

} // namespace sly
