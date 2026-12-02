// openTIT - Small per-frame services the game flips at the end of every frame.
#pragma once

#include <cstdint>

namespace ape { class ApeCallBuffer; }

namespace sly {

// The game's two call buffers (0xA000 bytes each, created by the frame
// submission) used alternately: what the game thread recorded last frame
// stays readable for the render thread while the other buffer is refilled.
struct FrameBufferPair {
    ape::ApeCallBuffer* first = nullptr;    // +0x00
    ape::ApeCallBuffer* second = nullptr;   // +0x04
    ape::ApeCallBuffer* current = nullptr;  // +0x08
    ape::ApeCallBuffer* previous = nullptr; // +0x0C

    // Makes the other buffer current and empties it.
    void Swap();
};

// Callbacks queued during the frame and run once at its end.
using EndOfFrameFn = void (*)(void* arg);
void QueueEndOfFrameCallback(EndOfFrameFn fn, void* arg);
void RunEndOfFrameCallbacks();

// The game's global frame buffers (pointer at 0x00F65C90 on the console).
FrameBufferPair* GetGameFrameBuffers();
void SetGameFrameBuffers(FrameBufferPair* pair);

// Double-buffered counter pair (0x01195090) flipped every frame.
void FlipFrameCounters();
// Zeroes both counters (world shutdown).
void ResetFrameCounters();
uint32_t& CurrentFrameCounter();

// Debug-draw style buffers (pointer at 0x010AA614) that are only swapped on
// frames where something requested it. NOTE: the only user is the wave
// distortion grid (gameplay/WaveDistortionGrid.cpp): these are its call
// buffers, and the blend below is its draw blend.
void RequestDebugBufferSwap();
void CancelDebugBufferSwap();
void SetDebugFrameBuffers(FrameBufferPair* pair);
void SwapDebugBuffersIfRequested();

void EndFrameHook();

// Blend state used by the debug draw buffers (0x010AA208), laid out like a
// material's blend words: bit 31 enables blending, bits 15-30 hold the
// source factor; then the equation and the destination factor (GL enums).
struct DebugDrawBlend {
    uint32_t word = 0;          // +0x00
    uint16_t equation = 0;      // +0x04
    uint16_t dstFactor = 0;     // +0x06

    bool Enabled() const { return (word >> 31) != 0; }
    uint16_t SrcFactor() const { return uint16_t((word >> 15) & 0xFFFF); }
};
const DebugDrawBlend& GetDebugDrawBlend();
void SetDebugDrawBlend(bool enable, uint16_t srcFactor, uint16_t dstFactor, uint16_t equation);
// Back to standard alpha blending factors with blending switched off.
void ResetDebugDrawBlend();

} // namespace sly
