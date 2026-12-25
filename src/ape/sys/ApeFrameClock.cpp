// openTIT - Minimal view of the engine's global frame clock.
#include "ape/sys/ApeFrameClock.h"

#include <cmath>

#include "ape/math/ApeMath.h"
#include "ape/memory/ApeMemStack.h"
#include "platform/CrashReport.h"

namespace ape {

FrameClock& GetFrameClock()
{
    static FrameClock s_clock;
    return s_clock;
}

// An out-of-line copy of the clock getter that returns the frame delta
// (the clock is built on first use).
// @func 0x0074D778 FrameDeltaTime
float FrameDeltaTime()
{
    return GetFrameClock().deltaTime;
}

// @func 0x005DBB60 RunFrameClockProgress
void RunFrameClockProgress()
{
    plat::Heartbeat();
    FrameClock& clock = GetFrameClock();
    if (clock.progressCallback)
        clock.progressCallback(clock.progressArg);
}

float g_measuredFrameTime = 1.0f / 60.0f;

float FrameShare()
{
    const float share = g_measuredFrameTime * 60.0f;
    return share > 0.0f && share < 0.95f ? share : 1.0f;
}

float KeepPerFrame(float keep)
{
    const float share = FrameShare();
    return share < 1.0f ? std::pow(keep, share) : keep;
}

float EasePerFrame(float ease)
{
    return ease < 1.0f && FrameShare() < 1.0f ? 1.0f - KeepPerFrame(1.0f - ease) : ease;
}

// @func 0x005DB6B8 BeginClockFrame
void BeginClockFrame()
{
    RandomUnit(g_gameRandom);
    FrameClock& clock = GetFrameClock();
    ++clock.frame;
    const float longest = 4.0f / clock.refreshRate;
    float dt = g_measuredFrameTime < longest ? g_measuredFrameTime : longest;
    if (dt < 0.0f)
        dt = 0.0f;
    clock.deltaTime = dt;
    clock.totalTime += dt;
    if (!clock.keepScratch && clock.scratchStack)
        clock.scratchStack->Reset();
}

} // namespace ape
