// openTIT - Per-instance draw request handed from the world objects to their
// definitions and on to the renderer (0x60 bytes on the console).
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace agl {
struct AglLight;
struct AglLightSet;
}

namespace ape::world {

// NOTE: only the fields the world code and the renderer's item builders
// touch are known.
struct ApeDrawParams {
    // 0x00: world matrix of the instance; the translation row (0x30) is
    // its world position.
    Matrix34 matrix;
    const agl::AglLight* light = nullptr;  // 0x40 lights selected for the instance
    int8_t sortBias = 0;                   // 0x44 draw order bias (emitters: 512 sort units each)
    uint8_t alpha = 0xFF;                  // 0x45 0..255, scaled by distance fades
    uint8_t bucket = 0;                    // 0x46 draw bucket override (0: chosen from the material)
    uint8_t itemFlags = 0;                 // 0x47 bits 0x80 / 0x40 / 0x20 go to the render item flags
    uint8_t tint[4] = {0xFF, 0xFF, 0xFF, 0xFF};   // 0x48 RGBA
    // 0x4C: mesh pass mask; a mesh part is drawn when its pass bit is set
    // (all ones: every part whose material has flag 0x20).
    uint32_t passMask = 0xFFFFFFFFu;
    const float* bonePalette = nullptr;    // 0x50 skinning matrices
    const void* extraData = nullptr;       // 0x54 per-class item data (render item +0x40)
    uint8_t boneCount = 0;                 // 0x58 entries of bonePalette (render item +0x46)
    uint8_t extraSize = 0;                 // 0x59 bytes of extraData
    // 0x5C: the instance lights in object space, built by the renderer for
    // the draw.
    const agl::AglLightSet* lightSet = nullptr;
};

} // namespace ape::world
