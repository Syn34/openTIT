// openTIT - Drawing single render objects outside the visibility table
// walk: the render call buffer, the forced draws of the dynamic objects and
// the special draw matrices of camera-facing objects.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace agl { class AglRenderTarget; struct AglRenderCallbackList; class AglMaterial; }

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
struct ApeVisRecord;
struct ApeVisibleDraw {
    ApeRenderObj* obj = nullptr;          // +0x00 null entries are skipped
    const ApeVisRecord* record = nullptr; // +0x04 the draw record it came from
    uint8_t lod = 0;               // +0x08 LOD of the definition to draw
    uint8_t alpha = 0xFF;          // +0x09 after the distance fades
    // +0x0A bits 0-1: how the object's lights are refreshed (0/1: full
    // update, 2: only the local light data, 3: not at all); the upper bits
    // are ApeVisibleDrawFlags.
    uint8_t lightMode = 0;
};
// Upper bits of ApeVisibleDraw::lightMode set by the geometry walk.
enum ApeVisibleDrawFlags : uint8_t {
    kVisibleDraw_HasDef       = 0x04,
    kVisibleDraw_Skeleton     = 0x08,
    kVisibleDraw_HasLightLink = 0x10,
};
// Light refresh modes of ApeVisibleDraw::lightMode.
enum ApeVisibleLightMode : uint8_t {
    kVisibleLights_Update = 0,
    kVisibleLights_Update1 = 1,
    kVisibleLights_LocalOnly = 2,
    kVisibleLights_None = 3,
};
// The visible geometry of the frame, filled by the geometry visibility walk
// (ApeVisibility.h).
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
// How DrawObjectWithMaterials picks the materials of the mesh parts.
enum ApeDrawMaterialMode : uint8_t {
    kDrawMaterials_Own = 0,       // the mesh's own materials (DrawObjectLod)
    kDrawMaterials_Single = 1,    // materials[0] for every part (own ones when null)
    kDrawMaterials_PerPart = 2,   // materials[i] for part i
};
// Flags of DrawObjectWithMaterials.
enum ApeDrawMaterialFlags : uint32_t {
    kDrawMaterials_KeepOutlines = 0x02,   // the ink outlines stay on for the draw
};
// DrawObjectLod with other materials and per-item data (copied to the
// render items): the ink outlines are off unless the flags keep them.
void DrawObjectWithMaterials(ApeRenderObj* obj, uint8_t lod, uint8_t alpha, uint8_t bucket,
                             agl::AglMaterial* const* materials, uint8_t mode, uint32_t flags,
                             const void* extraData, uint8_t extraSize);
// A draw of one object queued on a render call buffer (24 bytes, copied
// into the buffer; run by DrawRequestCallback on the render thread). Used
// by the game for flashes and material overrides of geometry.
struct ApeDrawRequest {
    ApeRenderObj* obj = nullptr;                    // +0x00
    int32_t bucket = 0;                             // +0x04 draw bucket override
    agl::AglMaterial* const* materials = nullptr;   // +0x08
    uint32_t flags = 0;                             // +0x0C ApeDrawMaterialFlags
    uint8_t extraData[4] = {};                      // +0x10 per-item data (e.g. a colour)
    uint8_t lod = 0;                                // +0x14
    uint8_t alpha = 0xFF;                           // +0x15
    uint8_t materialMode = kDrawMaterials_Own;      // +0x16 ApeDrawMaterialMode
    uint8_t extraSize = 0;                          // +0x17 bytes of extraData used
};
// Call buffer function of an ApeDrawRequest: the object's lights are
// brought up to date and it is drawn as the request says.
void DrawRequestCallback(void* request);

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
// PC: the decals of the main view, after the solid world and before anything blended. The console draws them last of
// all, which puts the X on the ground over the symbol and the glow that float above it.
void DrawWorldDecals();
// Instance batch pass of a view that asks for it (render target field_100
// bit 4), called by agl's scene draw (0x00576BB4; ApeInstanceBatches.h).
void DrawViewInstanceBatches();

} // namespace ape::world
