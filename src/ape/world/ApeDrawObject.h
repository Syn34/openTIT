// openTIT - Drawing single render objects outside the visibility table
// walk: the render call buffer, the forced draws of the dynamic objects and
// the special draw matrices of camera-facing objects.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace agl { class AglRenderTarget; struct AglRenderCallbackList; }

namespace ape::world {

class ApeRenderObj;
class ApeEmitterInstance;
struct ApeDrawParams;

// What an object's render callback (ApeRenderObj::SetRenderCallback)
// receives as its context argument after the object was submitted. On the
// console: {0, the callback's context, the draw request}; the port keeps
// the request at +8 for the existing callbacks and adds the context.
struct ApeRenderCallbackArgs {
    uint32_t field_0 = 0;
    uint32_t field_4 = 0;                 // the console's (32-bit) context slot
    const ApeDrawParams* params = nullptr;   // +8
    void* context = nullptr;
};

// One object the visibility walk found visible this frame (16 bytes on the
// console, in the buffer at 0x0116E110 whose end is published at
// 0x01180C1C).
struct ApeVisibleDraw {
    ApeRenderObj* obj = nullptr;   // +0x00 null entries are skipped
    uint32_t field_4 = 0;
    uint8_t lod = 0;               // +0x08 LOD of the definition to draw
    uint8_t alpha = 0xFF;          // +0x09 after the distance fades
    // +0x0A bits 0-1: how the object's lights are refreshed (0/1: full
    // update, 2: only the local light data, 3: not at all).
    uint8_t lightMode = 0;
};
// Light refresh modes of ApeVisibleDraw::lightMode.
enum ApeVisibleLightMode : uint8_t {
    kVisibleLights_Update = 0,
    kVisibleLights_Update1 = 1,
    kVisibleLights_LocalOnly = 2,
    kVisibleLights_None = 3,
};
// The visible objects of the frame. NOTE: filled by the visibility job
// (0x00599864, an SPU job on the console), which is not ported yet.
std::vector<ApeVisibleDraw>& GetVisibleDrawList();
// Draws every object of the visible list with its LOD and alpha.
void DrawVisibleObjects();
// Refreshes the lights of the objects of the visible list.
void UpdateVisibleObjectLights();

// Flags of DrawRenderObject.
enum ApeDrawObjectFlags : uint32_t {
    kDrawObject_Force = 0x02,   // draw even when the object is hidden
};

// World matrix an object is drawn with. Objects with the object flags 0xC0
// face the camera: 1 turns with the camera, 2 only about the vertical
// axis, 3 follows the camera position (objects named "..._Link_NN" move
// with NN percent of it horizontally). The result of the special modes is
// shared scratch storage valid until the next call (0x0116BD20).
const Matrix34& GetDrawMatrix(const ApeRenderObj& obj);

// Draws the object when it is visible (or forced), inside the view frustum
// and within its draw distance: its lights are brought up to date and it
// is submitted (0x00583864).
void DrawRenderObject(ApeRenderObj* obj, uint32_t flags);
// Builds the object's draw request and hands it to its definition, then
// runs the object's render callback (0x0058303C).
void SubmitRenderObject(ApeRenderObj* obj);
// Submits an emitter like SubmitRenderObject (without its render callback)
// unless its bounds lie wholly inside one of its cull boxes.
void SubmitEmitterInstance(ApeEmitterInstance* emitter);
// Draw function of emitters outside the visibility walk: lights brought up
// to date, then SubmitEmitterInstance.
void DrawEmitterCallback(ApeEmitterInstance* emitter);
// Draws a geometry object with LOD 'lod' of its definition, alpha and
// draw bucket given (the visibility job's draws and the motion trail mask).
void DrawObjectLod(ApeRenderObj* obj, uint8_t lod, uint8_t alpha, uint8_t bucket);
// Draw bucket of the motion trail mask.
constexpr uint8_t kMotionTrailMaskBucket = 15;
// Draws the object into the motion trail mask (bucket 15, LOD 0, no ink
// outlines) and centres the view's motion trail effect on it.
void DrawMotionTrailMask(ApeRenderObj* obj);
// Draw function of the render call buffer (geometry and emitter
// instances): DrawRenderObject without flags.
void DrawObjectCallback(ApeRenderObj* obj);
// Start / end of the view 'target' around the dynamic object draws; nothing
// happens when no dynamic object is visible.
void BeginDynamicObjectView(agl::AglRenderTarget* target);
void EndDynamicObjectView(agl::AglRenderTarget* target);
// Forced draw of the visible dynamic objects, last to first.
void DrawVisibleDynamicObjects();

// The world's callbacks run after the instances of the main view
// (0x011957E8), before the debug shapes.
agl::AglRenderCallbackList& WorldDebugRenderCallbacks();
// Render thread, after the world instances of a view: for the main view,
// while world debug drawing is set up, the debug callbacks, the queued
// debug shapes and the light volume callbacks (0x00575C34).
void DrawWorldAfterInstances();

} // namespace ape::world
