// openTIT - The render passes of the world projectors (ApeProjectors.h):
// projected light textures and projected decals, drawn after the
// instances of the main view (DrawWorldAfterInstances).
//
// A light texture is a deferred pass: the projector's box is drawn into
// the stencil buffer to mark the pixels whose depth lies inside it, then
// drawn again with a program that rebuilds each marked pixel's world
// position from the depth image and looks the projector's texture up
// there. A decal draws the receiver geometry the decal job picked again,
// at equal depth, with the projector's texture projected onto it and the
// projector frustum as user clip planes.
#pragma once

#include "ape/math/ApeMath.h"

namespace ape::world {

struct ApeDecalDraw;

// The 14 corners of a triangle strip covering a box given by its eight
// corners (ApeClipVolume / projector corner order) as packed positions.
void BuildBoxStrip(const Vec4 corners[8], float out[14][3]);

// Draws the projected light textures of the frame (light projectors of
// GetProjectorFrames).
void DrawProjectedLightTextures();
// Draws the decal draws of the frame (GetDecalDraws) and empties the list.
void DrawProjectedDecals();

} // namespace ape::world
