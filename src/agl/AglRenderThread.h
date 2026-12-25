// openTIT - Agl render thread control.
//
// The game simulates frame N+1 on the main thread while a dedicated
// "AglRenderThread" draws frame N. Two events hand the frame over:
// WaitRenderStart (main -> render) and WaitRenderComplete (render -> main).
#pragma once

#include <thread>

#include <cstdint>

namespace agl {

struct AglTextureImage;

using RenderCallback = void (*)(void* userdata);

// Starts the render thread, which runs `callback(userdata)` once per kicked frame.
void RenderThreadCreate(RenderCallback callback, void* userdata);
// Signals the render thread to start rendering the current frame.
void RenderThreadKick();
// Blocks until the frame kicked last has finished rendering.
void RenderThreadWait();
// The frame being finished is copied into `target` (stretched to its size).
void ScheduleFrameCapture(AglTextureImage* target);
// Target queued by ScheduleFrameCapture (consumed by the renderer).
AglTextureImage* TakeFrameCapture();
// End-of-frame bookkeeping for the graphics layer (phase 0..3).
void EndFrame(int phase);
// Start of a render frame: advances the renderer clocks, resets the GPU
// state and binds the back buffer, starts the draw list's frame.
void BeginRenderFrame();
// End of a render frame: closes the frame's vertex buffers, unbinds every
// texture and vertex attribute, serves a pending frame capture and
// submits the GPU frame.
void EndRenderFrame();
// Main thread end of an overlapped frame: frame pacing and the measured
// frame time.
void FinishDisplayFrame();
// Stereo frames: after the left eye, resolves a multisampled back buffer
// that still needs it, switches the projection to the right eye, binds the
// back buffer (now the right eye's surfaces) and forgets the cached render
// state.
void BeginSecondEye();
// GPU side of the frame start: gamma, render state reset, stereo eye and
// (with 'clearBackBuffer') a full clear of the back buffer.
void BeginGpuFrame(bool clearBackBuffer);
// Ends a frame drawn by the loading screen thread and flips it.
void EndLoadingScreenFrame();
// BeginGpuFrame without the clear, then the back buffer bound (and
// cleared with its own clear settings).
void BeginBackBufferFrame();
// Main thread update of the graphics layer (counts updates, then the
// platform part, which has nothing to do). Always true.
bool AglUpdate();
bool AglPlatformUpdate();
// Platform part of the renderer shutdown (closes the GPU device).
bool AglPlatformShutdown();
// Movie frame memory: the game asks for it while a full screen movie plays
// (0x01163F80); the console sets the memory up at the next flip, but only
// for a mono output of at most 720 lines. The PC renderer needs no such
// memory, the request is only recorded.
void SetMovieMemoryRequested(bool requested);
// True when the request stands and the output allows it.
bool WantsMovieMemory();
// Closes the frame's command list and submits it (end of EndRenderFrame).
void SubmitGpuFrame();
// Prints the GPU state when a flip is overdue.
void ReportGpuStall(uint32_t swapLabel);
// Records the thread that drives the GPU from now on (the calling thread
// for a default id). While none is set, FlushRendering flips the queued
// frame itself.
void SetGpuContextOwner(std::thread::id owner = std::thread::id());
// Display refreshes each frame stays on screen (0x010F0E68; 2 runs at 30 Hz).
void SetDisplayFrameInterval(uint32_t interval);
// PC: frames a second while the game does not ask for fewer (60 on the console).
void SetDisplayFrameRate(float framesPerSecond);
// Display refresh rate in Hz (set by the video mode selection).
void SetDisplayRefreshRate(float hz);
// Clears the flip label count and the pending frame (display start-up).
void ResetDisplayFlipState();
// Value the GPU writes into the flip label at the last queued flip.
int32_t GetFlipLabelValue();
uint32_t GetDisplayFrameInterval();
// GPU time of the previous frame in milliseconds (0 when unknown or above 30).
uint32_t GetGpuFrameTimeMs();
uint32_t GetAglUpdateCount();
// Seconds the renderer has run (0x010DD9E0), the sum of the frame times.
float GetRenderTime();
// Waits until the render thread and the GPU are idle and every deferred
// destruction has run (used before a scene is torn down).
void FlushRendering();
// Releases an occlusion query at the next end of frame (main thread part).
void QueueEndOfFrameRelease(class AglOcclusionQuery* query);
void ResetEndOfFrameReleases();
// Frame the render thread is drawing (materials update animations once per frame).
uint32_t GetRenderFrame();
// Counts the views rendered (0x010DDA78): AglRenderTarget::BeginRender and EndRender both
// advance it, so what is done once per view compares against it.
uint32_t GetFrame();
void AdvanceFrame();

} // namespace agl
