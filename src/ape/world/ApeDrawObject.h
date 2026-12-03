// openTIT - Drawing single render objects outside the visibility table
// walk: the render call buffer, the forced draws of the dynamic objects and
// the special draw matrices of camera-facing objects.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace ape::world {

class ApeRenderObj;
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
// Draw function of the render call buffer (geometry and emitter
// instances): DrawRenderObject without flags.
void DrawObjectCallback(ApeRenderObj* obj);
// Forced draw of the visible dynamic objects, last to first.
void DrawVisibleDynamicObjects();

} // namespace ape::world
