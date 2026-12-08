// openTIT - Light linking: chooses the lights that shade each lit render
// object and fills the object's renderer light state (agl::AglLight).
//
// Every object with a light group mask owns a light link. It holds the
// ambient light, one directional light and up to three local (point)
// lights. Local lights are found through an 8x8 grid over the level
// (UpdateLightLinks), filtered by group mask and range, and ranked by
// priority and distance. Objects re-evaluate their lights when lights were
// added or removed, when their update phase comes round (objects are
// spread over EngineConfig +0x99 frames) or when the camera is close.
#pragma once

#include <cstdint>

namespace ape::world {

class ApeRenderObj;
struct AglLightLink;

// Sorts the active local lights into the light grid; once per light change
// stamp (0x00583518).
void UpdateLightLinks();
// Brings the object's light selection and light data up to date; creates
// the light link on first use (0x005832FC).
void UpdateObjectLightLink(ApeRenderObj* obj);
// Refills the object's local light entries from the light records (the
// selection is kept).
void FillLocalLightData(ApeRenderObj& obj);
// Forces the global light selection of a link to be redone.
void InvalidateLightSelection(AglLightLink* link);

} // namespace ape::world
