// openTIT - The game's state changes, for the log.
#pragma once

namespace sly {

class SlyGame;

// Compares the game's state with that of the call before and logs what changed: the front end's
// screens, the level asked for and loaded, the level's sub states and the running job. Once a
// frame, on the main thread.
void LogStateChanges(const SlyGame* game);

} // namespace sly
