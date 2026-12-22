// openTIT - Per-frame services (end-of-frame flips and callbacks).
#include "sly/frame/FrameServices.h"

#include "ape/world/ApeRenderPasses.h"

#include "ape/sys/ApeCallBuffer.h"

#include <vector>

namespace sly {

// @func 0x0042AD9C StaticInit_FrameServices
// Compiler-generated initialiser of this file: empty (nothing needs dynamic
// construction).

void FrameBufferPair::Swap()
{
    previous = current;
    current = (current == first) ? second : first;
    current->Rewind();
}

namespace {

struct PendingCallback {
    EndOfFrameFn fn;
    void* arg;
};

std::vector<PendingCallback> g_endOfFrameCallbacks;   // 0x010BB854 (count at 0x010BB85C)
FrameBufferPair* g_gameFrameBuffers = nullptr;        // 0x00F65C90
FrameBufferPair* g_debugFrameBuffers = nullptr;       // 0x010AA614
bool g_debugSwapRequested = false;                    // bit 4 of 0x010AA1B0
DebugDrawBlend g_debugDrawBlend;                      // 0x010AA208

} // namespace

void QueueEndOfFrameCallback(EndOfFrameFn fn, void* arg)
{
    g_endOfFrameCallbacks.push_back({ fn, arg });
}

void RunEndOfFrameCallbacks()
{
    // Callbacks may queue more work for the next frame, so run a snapshot.
    std::vector<PendingCallback> pending;
    pending.swap(g_endOfFrameCallbacks);
    for (const PendingCallback& cb : pending) {
        if (cb.fn)
            cb.fn(cb.arg);
    }
}

FrameBufferPair* GetGameFrameBuffers() { return g_gameFrameBuffers; }
void SetGameFrameBuffers(FrameBufferPair* pair) { g_gameFrameBuffers = pair; }

// @func 0x005AC60C FlipFrameCounters
// The view counts of the render passes: the finished bank goes to drawing.
void FlipFrameCounters()
{
    ape::world::ApeRenderPassTable& table = ape::world::GetRenderPassTable();
    table.bank ^= 1;
    table.viewCounts[table.bank] = 0;
}

// @func 0x005AC634 ResetFrameCounters
void ResetFrameCounters()
{
    ape::world::ApeRenderPassTable& table = ape::world::GetRenderPassTable();
    table.viewCounts[0] = table.viewCounts[1] = 0;
}

void RequestDebugBufferSwap() { g_debugSwapRequested = true; }
void CancelDebugBufferSwap() { g_debugSwapRequested = false; }
void SetDebugFrameBuffers(FrameBufferPair* pair) { g_debugFrameBuffers = pair; }

// @func 0x004291C8 SwapDebugBuffersIfRequested
void SwapDebugBuffersIfRequested()
{
    if (g_debugSwapRequested && g_debugFrameBuffers)
        g_debugFrameBuffers->Swap();
    g_debugSwapRequested = false;
}

// @func 0x0042AD98 EndFrameHook
// Empty in the shipped game (a debug hook compiled out).
void EndFrameHook()
{
}

const DebugDrawBlend& GetDebugDrawBlend() { return g_debugDrawBlend; }

// @func 0x0042A218 SetDebugDrawBlend
void SetDebugDrawBlend(bool enable, uint16_t srcFactor, uint16_t dstFactor, uint16_t equation)
{
    g_debugDrawBlend.word = (enable ? 0x80000000u : 0u) | (uint32_t(srcFactor) << 15) | (g_debugDrawBlend.word & 0x7FFFu);
    g_debugDrawBlend.dstFactor = dstFactor;
    g_debugDrawBlend.equation = equation;
}

// @func 0x00428F00 ResetDebugDrawBlend
void ResetDebugDrawBlend()
{
    constexpr uint16_t kSrcAlpha = 0x0302;
    constexpr uint16_t kOneMinusSrcAlpha = 0x0303;
    constexpr uint16_t kFuncAdd = 0x8006;
    SetDebugDrawBlend(false, kSrcAlpha, kOneMinusSrcAlpha, kFuncAdd);
}

} // namespace sly
