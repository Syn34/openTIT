// openTIT - OpenGL 3.3 GPU backend.
#pragma once

#include "agl/gpu/Device.h"

#include <memory>

namespace agl::gpu::gl {

// Opens the game window and a device drawing into it. Null when the build
// has no window system, the game runs headless, or OpenGL 3.3 is missing.
//
// Environment (development aids):
//   OPENTIT_SCREENSHOT=<file.bmp>[,<frame>]  writes the picture of that flip
//                                            (default 120) as shown in the window.
std::unique_ptr<Device> CreateGlDevice();

} // namespace agl::gpu::gl
