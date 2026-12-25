// openTIT - Finding and checking the user's copy of the game.
#pragma once

#include <string>

namespace ape::file {

struct GameFolder {
    bool usable = false;
    std::string root;      // the folder that holds Sly4.psarc (PS3_GAME/USRDIR), UTF-8; see DiscImage.h for images
    std::string problem;   // what is wrong, as sentences for the user, when it is not usable
};

// Looks for Sly4.psarc from `path`: a disc image (.iso) that holds it, the archive itself, a file next to it, its folder, any
// folder above it or a folder inside the game, whatever the case of the names. The archive's
// table of contents is read to see that the copy is good.
GameFolder FindGameFolder(const std::string& path);

} // namespace ape::file
