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
    // Unused: no blocks or view yet, nothing recorded.
    // @func 0x007372DC RenderPass::RenderPass
    RenderPass() : blocks(nullptr), view(nullptr), active(false), wasActive(false) {}

    PassBlocks* blocks = nullptr;             // +0x00
    PassView* view = nullptr;                 // +0x04
    bool active = false;                      // +0x08 recorded this frame
    bool wasActive = false;                   // +0x09 recorded last frame

    void Begin(agl::AglRenderTarget* target, uint8_t mask);
    void End();
    // End of frame: the blocks and views move on (queued per used pass).
    void EndFrame();
};
// Queues the end-of-frame flip of a pass that has been opened at least once.
void QueuePassFlip(RenderPass& pass);
// Render thread: last frame's work of `pass`, if it was recorded.
void ReplayPass(const RenderPass& pass);
// Render thread: a view that only shows `pass`.
void DrawPassView(agl::AglRenderTarget* target, const RenderPass& pass);

// The camera of one of the binocucom's views: its transform (+0x70) and
// field of view (+0xB0).
struct GadgetCamera {
    ape::Matrix34 transform;
    float fov;
};

// Records the frame's render work (0x0045A9B8).
void SubmitFrame(SlyGame& game);

// -- render thread: replaying last frame's passes ------------------------------
// The binocucom's two gadget views (0x00458710).
void DrawGadgetViews(SlyGame& game);
// Notes that a frame was drawn (0x004586E8).
void MarkFirstFrameDrawn();
// Every other view of the frame: the split or main scene, the AR view, the
// HUD and post-HUD layers and the GUI (0x00457BFC).
void DrawMainViews(SlyGame& game);
// One scene view: the held frame, or the scene and world passes around the
// level scene (0x0045717C).
void DrawSceneView(SlyGame& game, agl::AglRenderTarget* target);

// drawScene functions of the game's views (run by AglRenderTarget::EndRender
// on the rendering view).
// The full scene: buckets, ink outlines, effects, UI and post-processing (0x0048C948).
void DrawFullScene();
// The renderer's own full scene draw (0x0048C874).
void DrawRendererScene();
// The fixed camera of the 3D HUD views ("UI.3D.*" stereo, FOV and look-at).
void SetHudCamera(SlyGame& game, agl::AglRenderTarget& view);
// HUD layer: cleared, the draw list and the UI bucket (0x0048C8A0).
void DrawHudLayerScene();
// The binocucom halves and window silhouettes (0x0049B008).
void DrawGadgetScene();

// Dark screen pass: blends the frame towards black with the eye depth
// ("Game.DarkScreen.*" distance, ramp, minimum).
void SetupDarkScreenPass(SlyGame& game);
// Work after the main view's post-processing: the dark screen (when
// enabled) and the queued ripple grid draw.
void DrawPostProcessOverlays();

} // namespace sly
