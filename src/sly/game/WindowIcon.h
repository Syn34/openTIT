// openTIT - The picture of the game's window: the Sly mask the player collects.
#pragma once

namespace sly {

// Gives the window the mask's picture out of the player's own game files. Call once the
// common menus are loaded; without the picture the window keeps the system's icon.
void ShowMaskAsWindowIcon();

} // namespace sly
