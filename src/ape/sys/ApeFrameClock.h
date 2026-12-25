// openTIT - Minimal view of the engine's global frame clock.
//
// NOTE: on the console this is a lazily constructed static object at
// 0x011DE094 (about 0x200 bytes, with a 400 byte table at +0x5C) owned by
// code outside this module. Only the two fields used by the input and
// controller recording code are reproduced: the frame delta (+0x04) and the
// fixed time step override (+0x08). The owner of the full object should
// replace this header when it is reconstructed.
#pragma once

#include <cstdint>

namespace ape {

struct FrameClock {
    uint32_t frame = 0;       // +0x00 frame number (NOTE: advanced by the clock owner)
    float deltaTime = 0.0f;   // +0x04 seconds elapsed in the current frame
    float fixedStep = 0.0f;   // +0x08 forced frame time (0 = real time)
    float refreshRate = 60.0f; // +0x0C of the display; a frame counts as four refreshes at most
    // +0x14 / +0x18: called while long operations (file loading, chunk
    // parsing) run, so that the loading screen keeps updating.
    float totalTime = 0.0f;   // +0x10 sum of the frame deltas
    void (*progressCallback)(void* arg) = nullptr;
    void* progressArg = nullptr;
    class ApeMemStack* scratchStack = nullptr;   // +0x1C created by SystemInit (EngineConfig +0x1A4 bytes)
    // +0x20 bit 6: the scratch stack is kept across frames.
    bool keepScratch = false;
};

// Duration of the last frame as measured by the engine (0x010C5A64, in the
// engine's runtime block at 0x010C5A20): the display refreshes it took, written by the
// render thread at the flip.
extern float g_measuredFrameTime;

// PC: which part of one of the console's 1/60 s frames this one is; 1 at 60 frames a second and
// below. For code that does something once a frame: KeepPerFrame is what is left of a value the
// console multiplies by `keep` every frame, EasePerFrame how far to go where it goes `ease` of
// the way every frame.
float FrameShare();
float KeepPerFrame(float keep);
float EasePerFrame(float ease);

// Starts a frame (0x005DB6B8): advances the game random generator once and
// the frame counter, takes the measured frame time (at most four frames of
// the clock's rate) as the frame delta, adds it to the total and empties
// the scratch stack.
void BeginClockFrame();

FrameClock& GetFrameClock();
// Seconds elapsed in the current frame (the clock's deltaTime).
float FrameDeltaTime();
// Runs the progress callback, if one is installed.
void RunFrameClockProgress();

} // namespace ape
