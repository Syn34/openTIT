// openTIT - Pieces of the SDL platform layer (internal to platform/sdl).
#pragma once

#include <SDL.h>

namespace plat::sdl {

// Keyboard and game controllers as the engine's pads (SdlPad.cpp).
void InstallPads();
void RemovePads();
void HandlePadEvent(const SDL_Event& event);

// The sound library's output device (SdlAudio.cpp).
void InstallAudio();
void RemoveAudio();

} // namespace plat::sdl
