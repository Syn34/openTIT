// openTIT - OpenGL 3.3 GPU backend.
#pragma once

#include "agl/gpu/Device.h"

#include <cstdint>
#include <memory>

namespace agl::gpu::gl {

// Opens the game window and a device drawing into it. Null when the build
// has no window system, the game runs headless, or OpenGL 3.3 is missing.
//
// Environment (development aids):
//   OPENTIT_SCREENSHOT=<file.bmp>[,<frame>]  writes the picture of that flip
//                                            (default 120) as shown in the window.
std::unique_ptr<Device> CreateGlDevice();

// Fills the game window with a picture (width x height RGBA pixels, top row first). For
// what is shown before the device exists; the window must be open. False on failure.
bool ShowImage(const uint8_t* pixels, int width, int height);

} // namespace agl::gpu::gl
