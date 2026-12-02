// openTIT - Drawing a geometry instance again with a highlight material.
#pragma once

#include <cstdint>

#include "ape/world/ApeDrawParams.h"

namespace ape::world {

class ApeRenderObj;

enum class OutlineStyle {
    Silhouette = 0,   // opaque silhouette pass behind the object (outline shader class)
    Overlay = 1,      // additive colour drawn over everything (no depth test)
};

// Queues every part of the object's first LOD mesh with a shared highlight
// material in the main scene bucket. The draws carry `color` (RGBA) and
// `width` as their extra data (agl::AglOutlineParams layout). Objects that
// are not geometry instances are ignored.
void DrawObjectOutline(ApeRenderObj* object, const ApeDrawParams& params, OutlineStyle style,
                       const uint8_t color[4], const float& width);

} // namespace ape::world
