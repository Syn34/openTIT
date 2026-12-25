// openTIT - Agl render thread control.
#include "ape/memory/ApeDebugPrim.h"
#include "agl/AglRenderThread.h"
#include "agl/AglMlaa.h"
#include "agl/AglRenderQueue.h"
#include "agl/AglInit.h"

#include "agl/AglDeferred.h"
#include "agl/AglDisplay.h"
#include "agl/AglDrawBucket.h"
#include "agl/AglDrawList.h"
#include "agl/AglOcclusion.h"
#include "agl/AglOutline.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "agl/AglStencilShadow.h"
#include "agl/AglTypes.h"
#include "agl/AglVideo.h"
#include "agl/gpu/Device.h"

#include "ape/sys/ApeFrameClock.h"
#include "ape/world/ApeInstances.h"

#include "ape/core/ApeThread.h"

#include "platform/Platform.h"
#include "platform/Window.h"

#include <cmath>
#include <atomic>
#include <chrono>
#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <thread>

namespace agl {

namespace {

// Auto-reset event (the console uses LV2 event flags for this).
class Event {
public:
    void Set()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_signaled = true;
        m_cond.notify_one();
    }
    void Wait()
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_cond.wait(lock, [this] { return m_signaled; });
        m_signaled = false;
    }
private:
    std::mutex m_mutex;
    std::condition_variable m_cond;
    bool m_signaled = false;
};

struct RenderThread {
    std::thread thread;
    Event renderStart;      // "WaitRenderStart"
    Event renderComplete;   // "WaitRenderComplete"
    RenderCallback callback = nullptr;
    void* userdata = nullptr;
    // An alternative job can replace the frame callback for one kick
    // (used by loading code on the console; kept for completeness).
    RenderCallback overrideJob = nullptr;
    void* overrideArg = nullptr;
    bool frameInFlight = false;
};

RenderThread* g_renderThread = nullptr;   // 0x010C5A10
AglTextureImage* g_captureTarget = nullptr;        // 0x010C5A08
bool g_capturePending = false;    // 0x010C5A0C

// @func 0x00527F2C RenderThreadMain
void RenderThreadMain(RenderThread* rt)
{
    ape::RegisterRenderThread();
    for (;;) {
        rt->renderStart.Wait();
        if (!rt->overrideArg) {
            if (rt->callback)
                rt->callback(rt->userdata);
        } else if (rt->overrideJob) {
            rt->overrideJob(rt->overrideArg);
        }
        rt->renderComplete.Set();
    }
}

} // namespace

// @func 0x005129BC RenderThreadCreate
void RenderThreadCreate(RenderCallback callback, void* userdata)
{
    RenderThread* rt = new RenderThread();
    rt->callback = callback;
    rt->userdata = userdata;
    rt->thread = std::thread(RenderThreadMain, rt);
    // The thread never exits (as on the console); the process tears it down.
    rt->thread.detach();
    g_renderThread = rt;
}

// @func 0x00512BE0 RenderThreadKick
void RenderThreadKick()
{
    if (!g_renderThread)
        return;
    g_renderThread->renderStart.Set();
    g_renderThread->frameInFlight = true;
}

// @func 0x0051265C RenderThreadWait
void RenderThreadWait()
{
    if (!g_renderThread || !g_renderThread->frameInFlight)
        return;
    g_renderThread->renderComplete.Wait();
    g_renderThread->frameInFlight = false;
}

// @func 0x0051299C ScheduleFrameCapture
void ScheduleFrameCapture(AglTextureImage* target)
{
    g_captureTarget = target;
    g_capturePending = true;
}

AglTextureImage* TakeFrameCapture()
{
    if (!g_capturePending)
        return nullptr;
    g_capturePending = false;
    AglTextureImage* target = g_captureTarget;
    g_captureTarget = nullptr;
    return target;
}

namespace {

// Frame numbering shared by the main and render threads (0x010DDA78..0x010DDA88).
struct FrameCounters {
    uint32_t frame = 0;              // advanced by the main thread
    uint32_t renderFrame = 0;        // frame the render thread is drawing
    uint32_t pendingFrame = 0;       // frame handed over at the last end of frame
    uint32_t bufferIndex = 0;        // double buffered per-frame data being written
    uint32_t renderBufferIndex = 0;  // ... and being read by the render thread
};
FrameCounters g_frames;

// Queries whose release waits for the end of the frame (0x010E05D4, count at 0x010E0614).
constexpr int kMaxEndOfFrameReleases = 16;
AglOcclusionQuery* g_endOfFrameReleases[kMaxEndOfFrameReleases] = {};
uint32_t g_endOfFrameReleaseCount = 0;

// Engine services called at the end of a frame that live outside Agl:
// the debug primitive pools (0x0056B4E8 swap, 0x0056B2B8 free) and the SPU
// job dispatcher (0x0056E038, 0x0056E1F0, not connected).
void FlushDebugDraw() { ape::ApeDebug::SwapBuffers(); }
void KickFrameJobs() {}
void DispatchJobs() {}
void ResetDebugDraw() { ape::ApeDebug::FreeCurrent(); }

} // namespace

// @func 0x00527A48 QueueEndOfFrameRelease
void QueueEndOfFrameRelease(AglOcclusionQuery* query)
{
    if (g_endOfFrameReleaseCount < kMaxEndOfFrameReleases)
        g_endOfFrameReleases[g_endOfFrameReleaseCount++] = query;
}

void ResetEndOfFrameReleases()
{
    g_endOfFrameReleaseCount = 0;
}

uint32_t GetRenderFrame()
{
    return g_frames.renderFrame;
}

uint32_t GetFrame()
{
    return g_frames.frame;
}

void AdvanceFrame()
{
    ++g_frames.frame;
}

// Display side helpers of EndDisplayFrame, defined further down.
static void FinishQueuedFrame();

// @func 0x0053BF70 WaitForDisplayFlip
// Outside the frame loop (FlushRendering): when no thread has taken over
// the GPU context, the main thread finishes the queued frame itself (swap
// label, wait for the last flip, GPU frame time) and flips it.
// NOTE: the console runs the label/wait/timing part twice in a row; the
// second pass finds nothing left to wait for.
static void WaitForDisplayFlip()
{
    FinishQueuedFrame();
}

// @func 0x005126E4 FlushRendering
void FlushRendering()
{
    RenderThreadWait();
    WaitForDisplayFlip();
    // Each call advances the destruction frame, so this ends once every
    // queued object's delay has passed.
    while (!ProcessDeferredDestruction()) {
    }
}

// @func 0x005124F4 EndFrame
void EndFrame(int phase)
{
    // Phases: 0 = main thread part, 1 = render thread part, 2 = both
    // (single threaded), 3 = while loading.
    const bool mainPart = phase == 0 || phase == 2;
    const bool renderPart = phase == 1 || phase == 2;

    if (mainPart && g_endOfFrameReleaseCount != 0) {
        for (uint32_t i = 0; i < g_endOfFrameReleaseCount; ++i)
            ReleaseOcclusionQuery(g_endOfFrameReleases[i]);
        g_endOfFrameReleaseCount = 0;
    }
    if (renderPart)
        UpdateOcclusionQueries();
    if (mainPart) {
        AglRenderTarget::UpdateAll();
        FlushDebugDraw();
    }
    if (renderPart) {
        KickFrameJobs();
        DispatchJobs();
        ProcessDeferredDestruction();
        ResetDebugDraw();
        // Hand the frame over: the render thread now works on what the
        // main thread finished, and the double buffered data flips.
        g_frames.renderBufferIndex = g_frames.bufferIndex;
        g_frames.renderFrame = g_frames.pendingFrame;
        g_frames.bufferIndex ^= 1;
        g_frames.pendingFrame = g_frames.frame;
        // The world code's view of the same counters.
        ape::world::g_renderFrameCounter = g_frames.renderFrame;
        ape::world::g_renderWriteBuffer = g_frames.bufferIndex;
        ape::world::g_renderReadBuffer = g_frames.renderBufferIndex;
    }
    if (phase == 3) {
        AglRenderTarget::UpdateAll();
        FlushDebugDraw();
        ResetDebugDraw();
    }
}

namespace {
float g_renderTime = 0.0f;       // 0x010DD9E0
bool g_frameStarted = false;     // 0x010C5A70
} // namespace

float GetRenderTime()
{
    return g_renderTime;
}

namespace {
uint32_t g_aglUpdateCount = 0;   // 0x010C5A68
} // namespace

uint32_t GetAglUpdateCount()
{
    return g_aglUpdateCount;
}

// @func 0x0053B558 AglPlatformShutdown
// The console stops the renderer's SPU job chain and frees the command
// buffer and IO mapped memory; on the PC the GPU device is closed.
bool AglPlatformShutdown()
{
    GetMlaaHandler().Shutdown();
    gpu::ShutdownDevice();
    return true;
}

// @func 0x0053B650 AglPlatformUpdate
bool AglPlatformUpdate()
{
    return true;
}

// @func 0x0050FDC8 AglUpdate
bool AglUpdate()
{
    ++g_aglUpdateCount;
    AglPlatformUpdate();
    return true;
}

// @func 0x005325D8 BeginGpuFrame
void BeginGpuFrame(bool clearBackBuffer)
{
    // NOTE: the console also waits for the previous flip; the PC device does that itself.
    // Recording moves to the other command list half, and the fragment programs of this frame's
    // draws are patched into the other buffer.
    SwapFrameCommandBuffers();
    ResetShaderPatchBuffer();
    // Gamma may have been set out of range; re-applying clamps and sends it.
    SetDisplayGamma(GetDisplayGamma());
    ResetRenderState();
    SetStereoMode(GetDisplaySettings().stereoOutput ? kAglStereo_Left : kAglStereo_Off);

    AglRenderSurface* backBuffer = GetBackBuffer();
    if (!backBuffer)
        return;
    backBuffer->field_88 = 0;
    if (!clearBackBuffer)
        return;
    const uint16_t* viewport = nullptr;
    const uint16_t* scissor = nullptr;
    backBuffer->GetDefaultRects(&viewport, &scissor);
    SetViewportRect(viewport);
    SetRenderTargets(backBuffer->depth, backBuffer->color, 0);
    gpu::CommandList& cmd = Cmd();
    cmd.SetClearColor(0);
    cmd.SetClearDepthStencil(0xFFFFFF00u);   // depth 1, stencil 0
    cmd.SetStencilMask(0xFF);
    cmd.ClearSurface(gpu::kClear_All);
    cmd.SetStencilMask(GetRenderState().stencilFront.writeMask);
}

// @func 0x0053BBE0 BeginBackBufferFrame
void BeginBackBufferFrame()
{
    BeginGpuFrame(false);
    BindRenderSurface(GetBackBuffer(), true);
}

// @func 0x0051008C BeginRenderFrame
void BeginRenderFrame()
{
    g_renderTime += ape::GetFrameClock().deltaTime;

    // The animated materials advance by the step queued during the frame.
    AglAnimationClock& clock = GetAnimationClock();
    clock.lastStep = clock.pendingStep;
    clock.time += clock.pendingStep;
    clock.field_C = 1.0f;
    clock.pendingStep = 0.0f;
    g_frameStarted = true;

    BeginBackBufferFrame();
    gpu::CommandList& cmd = Cmd();
    cmd.SetCullFaceEnable(true);
    cmd.SetFrontFace(gpu::FrontFace::CCW);

    // The render items of the frame before last are no longer referenced,
    // and the particle quads go to the other buffer pair.
    FlipFrameScratch();
    FlipParticleGeometry();
    GetOutlineSystem().BeginFrame();
    GetDrawList().BeginFrame();
    RefreshOcclusionQueryState();
}

namespace {

// GPU time stamp slots of the frame timing, one per display buffer: the
// start of the frame (written after the flip) and its end.
constexpr uint32_t kFrameStartStamp = 0x7FC;
constexpr uint32_t kFrameEndStamp = 0x7FE;
// Label the main thread writes for the GPU ("PPU swap label").
constexpr uint8_t kSwapLabel = 0xFB;
// Label the GPU writes around each flip (AGL_PS3_GCM_LABEL_INDEX_FRAME_FLIP).
constexpr uint8_t kFlipLabel = 0x40;
// Frame times above this are not reported (loading hitches and the like).
constexpr uint32_t kMaxReportedGpuFrameMs = 30;
// A flip that is not shown within this time gets a stall report.
constexpr float kGpuStallSeconds = 2.0f;
constexpr uint64_t kFlipPollUsec = 300;

// Frame hand-over between the render thread and the display.
struct DisplayFrameState {
    bool frameSubmitted = false;       // 0x010F0F98: a frame was submitted and waits for its flip
    uint32_t gpuFrameTimeMs = 0;       // 0x010F0F9C GPU time of the previous frame
    // 0x010F0E04: flip label value. Every flip writes the flip label twice
    // (when the GPU reaches the flip and after it), counting up from 0; the
    // display waits for the GPU to catch up with it before the next flip.
    uint32_t flipLabelValue = 0;
    uint32_t frameInterval = 1;        // 0x010F0E68 display refreshes per frame (2 = 30 Hz)
    uint32_t lastPacedVBlank = 0;      // 0x00F6791C refresh at which the last frame was let through
    uint32_t lastFrameVBlank = 0;      // 0x010F0E64 refresh count when the last frame ended
    uint32_t swapLabelRequested = 0;   // 0x01163FBC
    uint32_t swapLabelWritten = 0;     // 0x01163FC0
    float refreshRate = 60.0f;         // 0x010C5A34 display refresh rate in Hz
    std::atomic<float> frameRate{60.0f};   // PC: frames a second the player chose (60 on the console)
    std::thread::id contextOwner;      // 0x010F0EB8 thread that took the GPU context (none by default)
};
DisplayFrameState g_display;

// The console read the display's vertical blank counter. The PC derives it
// from the system clock at the display refresh rate.
uint32_t VBlankCount()
{
    const double seconds = double(plat::GetSystemTimeUsec()) / 1000000.0;
    return uint32_t(uint64_t(seconds * double(g_display.refreshRate)));
}

// The display buffer the back buffer draws into (bits 30..31 of its flags).
uint32_t CurrentDisplayBuffer()
{
    const AglRenderSurface* backBuffer = GetBackBuffer();
    return backBuffer ? SurfaceDisplayIndex(*backBuffer) : 0;
}

// The main thread's swap label is handed to the GPU when it changed.
void PublishSwapLabel()
{
    if (g_display.swapLabelWritten == g_display.swapLabelRequested)
        return;
    if (gpu::Device* device = gpu::GetDevice())
        device->SetLabel(kSwapLabel, g_display.swapLabelRequested);
    g_display.swapLabelWritten = g_display.swapLabelRequested;
}

// Waits until the GPU has reached the flip queued last (the first of its
// two flip label writes); a wait of more than two seconds is reported (and
// the report repeated every two seconds).
void WaitForQueuedFlip()
{
    gpu::Device* device = gpu::GetDevice();
    if (!device)
        return;
    uint64_t waitStart = plat::GetSystemTimeUsec();
    while (device->GetLabel(kFlipLabel) < g_display.flipLabelValue - 1) {
        plat::SleepUsec(kFlipPollUsec);
        const uint64_t now = plat::GetSystemTimeUsec();
        if (float(now - waitStart) / 1000000.0f > kGpuStallSeconds) {
            ReportGpuStall(g_display.flipLabelValue - 1);
            waitStart = now;
        }
    }
}

// Ends the frame's GPU timing and takes the GPU time of the frame before
// (the other display buffer's stamps, which are complete by now).
void MeasureGpuFrameTime()
{
    Cmd().SetTimeStamp(kFrameEndStamp + CurrentDisplayBuffer());
    gpu::Device* device = gpu::GetDevice();
    if (!device) {
        g_display.gpuFrameTimeMs = 0;
        return;
    }
    const uint32_t previous = CurrentDisplayBuffer() ^ 1u;
    const uint64_t end = device->GetTimeStamp(kFrameEndStamp + previous);
    const uint64_t start = device->GetTimeStamp(kFrameStartStamp + previous);
    const uint64_t elapsedNs = end > start ? end - start : start - end;
    const uint64_t elapsedMs = elapsedNs / 1000000;
    g_display.gpuFrameTimeMs = elapsedMs > kMaxReportedGpuFrameMs ? 0 : uint32_t(elapsedMs);
}

// Before a flip the GPU must have finished the previous one: its flip label
// has to reach the value written last. When it already has, the flip waits
// for the next display refresh so that one refresh never shows two flips. A
// GPU that does not get there within two seconds is reported (repeatedly).
void WaitForPreviousFlip()
{
    const uint32_t expected = g_display.flipLabelValue;
    gpu::Device* device = gpu::GetDevice();
    if (expected == 0 || !device)
        return;
    if (plat::HasGameWindow())
        return;   // PC: the frames are timed after the flip (PaceFlip)
    if (device->GetLabel(kFlipLabel) == expected) {
        // NOTE: the console polls the time of the last flip until it changes.
        const uint32_t refresh = VBlankCount();
        while (VBlankCount() == refresh)
            plat::SleepUsec(kFlipPollUsec);
        return;
    }
    uint64_t waitStart = plat::GetSystemTimeUsec();
    while (device->GetLabel(kFlipLabel) < expected) {
        plat::SleepUsec(kFlipPollUsec);
        const uint64_t now = plat::GetSystemTimeUsec();
        if (float(now - waitStart) / 1000000.0f > kGpuStallSeconds) {
            ReportGpuStall(expected);
            waitStart = now;
        }
    }
}

// PC: how long a frame lasts when the machine keeps up: the player's frame rate, or a number of
// the console's 60 Hz refreshes when the game itself asks for a lower one.
double WantedFrameSeconds()
{
    if (g_display.frameInterval > 1)
        return double(g_display.frameInterval) / double(g_display.refreshRate);
    return 1.0 / double(g_display.frameRate.load());
}

// PC: one flip at most every WantedFrameSeconds(), whatever the monitor does. Every half minute
// the log gets the frame rate.
void PaceFlip()
{
    using Clock = std::chrono::steady_clock;
    static Clock::time_point s_last{}, s_reportStart{};
    static uint32_t s_frames = 0, s_late = 0;
    static double s_worstMs = 0.0, s_busyMs = 0.0;

    const Clock::time_point flipped = Clock::now();
    const double wanted = WantedFrameSeconds();
    if (!plat::PaceGameWindow(wanted))
        return;
    const Clock::time_point now = Clock::now();
    if (s_last != Clock::time_point{}) {
        const auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
        const double frameMs = ms(now - s_last);
        s_busyMs += ms(flipped - s_last);
        s_worstMs = std::max(s_worstMs, frameMs);
        s_late += frameMs > 1500.0 * wanted;
        ++s_frames;
        if (const double reportMs = ms(now - s_reportStart); reportMs >= 30000.0) {
            plat::Log(plat::LogLevel::Info, "Frames: %.1f a second; %.1f ms of work each, the longest took %.0f ms, %u were late\n",
                      1000.0 * s_frames / reportMs, s_busyMs / s_frames, s_worstMs, s_late);
            s_reportStart = now;
            s_frames = s_late = 0;
            s_worstMs = s_busyMs = 0.0;
        }
    } else {
        s_reportStart = now;
    }
    s_last = now;
}

// @func 0x00531A40 FlipDisplayBuffer
// Queues the flip to the display buffer the frame was drawn into, with the
// flip label written when the GPU gets there and again once the flip has
// happened, submits the frame and moves the back buffer to the other
// display buffer, whose GPU timing starts here.
// NOTE: after submitting, the console also swaps the double buffered SPU
// job memory and command ring statistics, and (re)allocates the stereo/HUD
// frame memory when the output layout changed; neither exists on PC.
void FlipDisplayBuffer()
{
    WaitForPreviousFlip();

    gpu::CommandList& cmd = Cmd();
    if (IsMlaaEnabled()) {
        // The frame must be drawn before the pass reads it.
        gpu::Flush(cmd);
        ApplyMlaaToDisplayBuffer(CurrentDisplayBuffer());
    }
    cmd.WriteBackEndLabel(kFlipLabel, ++g_display.flipLabelValue);
    if (!cmd.Flip(uint8_t(CurrentDisplayBuffer())))
        return;
    cmd.WaitFlip();
    cmd.WriteBackEndLabel(kFlipLabel, ++g_display.flipLabelValue);
    gpu::Flush(cmd);
    PaceFlip();

    uint32_t next = CurrentDisplayBuffer() ^ 1u;
    if (AglRenderSurface* backBuffer = GetBackBuffer()) {
        backBuffer->flags = (backBuffer->flags & ~(3u << kSurfaceDisplayIndexShift)) |
                            (next << kSurfaceDisplayIndexShift);
    } else {
        next = 0;
    }
    cmd.SetTimeStamp(kFrameStartStamp + next);
}

// Holds the frame rate to one frame every 'frameInterval' display
// refreshes: waits for the refresh after the last let-through one plus the
// interval minus one.
void PaceToFrameInterval()
{
    const uint32_t interval = g_display.frameInterval;
    if (interval <= 1 || plat::HasGameWindow())
        return;
    const uint32_t target = g_display.lastPacedVBlank + interval - 1;
    uint32_t now = VBlankCount();
    while (now <= target) {
        // Sleep until the counter moves on.
        const uint32_t seen = now;
        while ((now = VBlankCount()) == seen)
            plat::SleepUsec(kFlipPollUsec);
    }
    g_display.lastPacedVBlank = now;
}

// The measured frame time is the number of refreshes since the last frame
// ended, in seconds (one refresh for the first frame).
void PublishMeasuredFrameTime()
{
    if (plat::HasGameWindow()) {
        // PC: counting whole refreshes of a clock that is not the monitor's would call evenly
        // spaced frames now one, now two refreshes long.
        static uint64_t s_lastFrameUsec = 0;
        const uint64_t nowUsec = plat::GetSystemTimeUsec();
        const double passed = s_lastFrameUsec != 0 ? double(nowUsec - s_lastFrameUsec) / 1000000.0 : 0.0;
        s_lastFrameUsec = nowUsec;
        g_display.lastFrameVBlank = VBlankCount();
        if (g_display.frameInterval <= 1 && g_display.frameRate.load() != g_display.refreshRate) {
            // Another rate than the console's: the real time that passed, but an even step while
            // the frames come on time (the rest of the time is made up for later).
            constexpr double kOnTime = 0.15;
            static double s_owed = 0.0;
            const double wanted = WantedFrameSeconds();
            s_owed = std::min(s_owed + passed, 4.0 / double(g_display.refreshRate));
            const double step = std::fabs(s_owed - wanted) < kOnTime * wanted ? wanted : std::max(s_owed, 0.0);
            s_owed -= step;
            ape::g_measuredFrameTime = float(step);
            return;
        }
        const float refreshes = std::max(float(std::max(g_display.frameInterval, 1u)),
                                         float(std::lround(passed * double(g_display.refreshRate))));
        ape::g_measuredFrameTime = refreshes / g_display.refreshRate;
        return;
    }
    const uint32_t now = VBlankCount();
    const float refreshes = g_display.lastFrameVBlank != 0 ? float(now - g_display.lastFrameVBlank) : 1.0f;
    ape::g_measuredFrameTime = refreshes / g_display.refreshRate;
    g_display.lastFrameVBlank = now;
}

bool g_displayFrameActive = false;   // 0x010C5A71

} // namespace

namespace {
bool g_movieMemoryRequested = false;   // 0x01163F80
}

void SetMovieMemoryRequested(bool requested)
{
    g_movieMemoryRequested = requested;
}

// @func 0x005319CC WantsMovieMemory
bool WantsMovieMemory()
{
    const AglDisplaySettings& display = GetDisplaySettings();
    return g_movieMemoryRequested && !display.stereoOutput && display.height <= 720;
}

static void FinishQueuedFrame()
{
    if (g_display.contextOwner != std::thread::id())
        return;
    PublishSwapLabel();
    if (g_display.flipLabelValue != 0) {
        WaitForQueuedFlip();
        MeasureGpuFrameTime();
    } else {
        g_display.gpuFrameTimeMs = 0;
    }
    FlipDisplayBuffer();
}

namespace {

// @func 0x0053C4A0 EndDisplayFrame
// Display side of a submitted frame: the GPU gets the swap label, the
// previous flip must have been shown, the GPU frame time is measured, the
// new frame is flipped, the frame rate is held to the frame interval and
// the measured frame time published for the next frame.
// After pacing, a pending switch between 2D and 3D output is applied.
void EndDisplayFrame()
{
    if (!g_display.frameSubmitted)
        return;
    g_display.frameSubmitted = false;
    PublishSwapLabel();

    if (g_display.flipLabelValue != 0) {
        WaitForQueuedFlip();
        MeasureGpuFrameTime();
    } else {
        g_display.gpuFrameTimeMs = 0;
    }

    FlipDisplayBuffer();
    PaceToFrameInterval();
    ApplyStereoOutputChange();
    PublishMeasuredFrameTime();
}

} // namespace

// @func 0x0052F91C ReportGpuStall
// Diagnostic printout when a flip has not been shown for two seconds. The
// console dumps the command buffer pointers and the GPU labels; the PC
// prints the equivalent device state.
void ReportGpuStall(uint32_t swapLabel)
{
    std::printf("=== RSX Potential Locks ===================================\n");
    gpu::CommandList& cmd = Cmd();
    std::printf("* Current    GcmCtxt: %s (%zu commands)\n", cmd.GetName(), cmd.GetCommandCount());
    std::printf("PPU Swap Label: %d\n", int(swapLabel));
    if (gpu::Device* device = gpu::GetDevice()) {
        std::printf("RSX reference: %u\n", device->GetReference());
        std::printf("RSX[AGL_PS3_GCM_LABEL_INDEX_FRAME_FLIP]: %d\n", int(device->GetLabel(kFlipLabel)));
        std::printf("RSX swap label: %u\n", device->GetLabel(kSwapLabel));
    }
}

// @func 0x00532A60 EndLoadingScreenFrame
// Frame end of the loading screen thread, which draws without the game's
// render loop: waits for the GPU to reach the flip queued last (reporting
// stalls), takes the GPU frame time and flips the frame it drew.
void EndLoadingScreenFrame()
{
    PublishSwapLabel();
    if (g_display.flipLabelValue != 0) {
        WaitForQueuedFlip();
        MeasureGpuFrameTime();
    } else {
        g_display.gpuFrameTimeMs = 0;   // the very first flip: nothing to wait for
    }
    FlipDisplayBuffer();
}

// @func 0x0053BE94 SubmitGpuFrame
// Closes the frame's command list and hands it to the GPU; the display
// side (EndDisplayFrame) flips it.
// NOTE: the console first copies the frame into the stereo/HUD output
// surface (0x0053BC14) and swaps the halves of its double buffered command
// memory; the PC list is simply submitted.
void SubmitGpuFrame()
{
    gpu::Flush(Cmd());
    g_display.frameSubmitted = true;
    // The next frame's views record into the other job view slots.
    AdvanceJobViewFrame();
}

// @func 0x005DBC18 SetGpuContextOwner
void SetGpuContextOwner(std::thread::id owner)
{
    g_display.contextOwner = owner == std::thread::id() ? std::this_thread::get_id() : owner;
}

void SetDisplayRefreshRate(float hz)
{
    g_display.refreshRate = hz;
    ape::GetFrameClock().refreshRate = hz;
}

void ResetDisplayFlipState()
{
    g_display.flipLabelValue = 0;
    g_display.frameSubmitted = false;
}

// @func 0x00533778 GetFlipLabelValue
int32_t GetFlipLabelValue()
{
    return int32_t(g_display.flipLabelValue);
}

void SetDisplayFrameRate(float framesPerSecond)
{
    g_display.frameRate = framesPerSecond;
}

void SetDisplayFrameInterval(uint32_t interval)
{
    g_display.frameInterval = interval;
}

uint32_t GetDisplayFrameInterval()
{
    return g_display.frameInterval;
}

uint32_t GetGpuFrameTimeMs()
{
    return g_display.gpuFrameTimeMs;
}

// @func 0x0051096C FinishDisplayFrame
void FinishDisplayFrame()
{
    g_displayFrameActive = true;
    EndDisplayFrame();
    g_displayFrameActive = false;
}

// @func 0x005105E0 EndRenderFrame
void EndRenderFrame()
{
    // The per-frame vertex buffers are closed (their free space is
    // recorded) and the scratch use reported.
    CloseParticleGeometry();
    GetDrawList().CloseVertexArea();
    ReportRenderBufferUse();
    GetOutlineSystem().EndFrame();

    // Nothing stays bound into the next frame: texture units 0..7 and all
    // vertex attributes are switched off and the binding caches forgotten.
    gpu::CommandList& cmd = Cmd();
    for (uint32_t unit = 0; unit < kMaxBoundTextures; ++unit)
        BindTexture(nullptr, unit, 0);
    for (uint8_t attribute = 0; attribute < gpu::kMaxVertexAttributes; ++attribute)
        cmd.DisableVertexAttribute(attribute);
    AglRenderState& state = GetRenderState();
    state.boundVertexBuffer = nullptr;
    state.inlineLayout = nullptr;
    state.meshAttributes = 0;
    state.field_10A4 = 0;

    // A frame capture requested by the game (ScheduleFrameCapture) is served
    // now that the frame is complete.
    if (AglTextureImage* target = TakeFrameCapture()) {
        if (target->surface)
            CopySurface(GetCaptureSourceSurface(), target->surface);
        else
            CopySurfaceRect(target, GetCaptureSourceSurface(), 0, 0, target->desc.width, target->desc.height);
    }

    SubmitGpuFrame();
    EndRenderHookFrame();
    g_frameStarted = false;
}

// @func 0x0051038C BeginSecondEye
void BeginSecondEye()
{
    AglRenderSurface* backBuffer = GetBackBuffer();
    if (!backBuffer)
        return;
    if (SurfaceAntialias(*backBuffer) != 0 && !backBuffer->field_88 && backBuffer->field_89) {
        ResolveBackBuffer(3);
        FinishBackBufferResolve();
        InvalidateMaterialStateCache();
    }
    backBuffer->field_88 = 0;
    SetStereoMode(kAglStereo_Right);
    BindRenderSurface(backBuffer, true);
    InvalidateRenderState();
}

} // namespace agl
