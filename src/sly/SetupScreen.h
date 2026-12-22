// openTIT - The picture of the setup screen, drawn without any game files.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sly {

struct SetupScreenText {
    std::string heading;
    std::string body;
    std::string problem;   // shown highlighted; may be empty
    std::string footer;
};

// Draws the screen for a window of the given size: width x height RGBA pixels, top row first.
std::vector<uint8_t> DrawSetupScreen(int width, int height, const SetupScreenText& text);

} // namespace sly
