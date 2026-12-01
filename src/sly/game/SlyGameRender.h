// openTIT - Render passes of the game world's frame submission (see
// SlyGameRender.cpp).
#pragma once

#include "ape/math/ApeMath.h"
#include "ape/sys/ApeCallBuffer.h"

#include <cstddef>
#include <cstdint>

namespace agl { class AglRenderTarget; class AglDrawList; }

namespace sly {

class SlyGame;

// The two call buffer blocks of a pass (0x20 bytes on the console): the one
// being recorded and last frame's, which the render thread replays.
struct PassBlocks {
    ape::DeferredBlock blocks[2];
    ape::DeferredBlock* current = nullptr;    // +0x18
    ape::DeferredBlock* previous = nullptr;   // +0x1C
};

// Where a pass's view starts in the frame's draw list, this frame and last.
struct PassView {
    agl::AglDrawList* list = nullptr;         // +0x00
    size_t start = 0;                         // +0x04
    agl::AglDrawList* previousList = nullptr; // +0x08
    size_t previousStart = 0;                 // +0x0C
};

// A render pass (0x0C bytes on the console).
struct RenderPass {
    PassBlocks* blocks = nullptr;             // +0x00
    PassView* view = nullptr;                 // +0x04
    bool active = false;                      // +0x08 recorded this frame
    bool wasActive = false;                   // +0x09 recorded last frame

    void Begin(agl::AglRenderTarget* target, uint8_t mask);
    void End();
    // End of frame: the blocks and views move on (queued per used pass).
    void EndFrame();
};

// The camera of one of the binocucom's views: its transform (+0x70) and
// field of view (+0xB0).
struct GadgetCamera {
    ape::Matrix34 transform;
    float fov;
};

// Records the frame's render work (0x0045A9B8).
void SubmitFrame(SlyGame& game);

} // namespace sly
