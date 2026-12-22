// openTIT - The visibility walks: which instance draw records the view
// being drawn sees this frame, with their LOD and fade.
//
// The scene's per-view draw (ApeScene::DrawView) brings the visible region
// mask and the occluders up to date, then walks the geometry and emitter
// draw records (ApeVisTable.h) against the view: hidden, out of draw
// distance, outside the visible regions, outside the frustum or behind an
// occluder records are dropped; the rest get a LOD and a distance fade and
// go to the visible draw lists (ApeDrawObject.h). Geometry draws are also
// handed to the projectors whose frustum they reach (ApeProjectors.h).
//
// On the console the level scene hands both walks to SPU jobs once there
// are enough records; the inputs are gathered in job blocks (0x0117E280
// for geometry, 0x0118B180 for emitters). The PC always runs the CPU walks.
#pragma once

#include "agl/AglParticleEmitter.h"
#include "agl/AglRenderTarget.h"
#include "ape/world/ApeEmitterCull.h"
#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace ape::world {

struct ApeVisRecord;
struct ApeVisibleDraw;
struct ApeProjectorFrame;

// What a visibility walk tests against (the job block of the console).
// Region mask the god rays of the main view are limited to (0: everywhere).
// Set from the level's god ray object.
void SetGodRayRegions(uint32_t regionMask);

struct ApeVisibilityContext {
    agl::AglFrustum frustum;              // +0x000 planes, +0x060 grouped planes of the view
    uint32_t frame = 0;                   // +0xBB0 render frame
    Matrix34 cameraFrame;                 // +0xB60 camera axes and position (view constants)
    Vec3 viewPosition{};                  // +0xBA0 the view's camera position
    uint32_t visibleRegions = 0xFFFFFFFFu; // +0xBB4 regions seen from the camera
    float zoom = 1.0f;                    // +0xBB8 distances are scaled by it
    // +0xC88..: projectors whose receivers the geometry walk collects
    // (main views only).
    std::vector<ApeProjectorFrame*> projectors;
};
// The geometry and emitter contexts (0x0117E280, 0x0118B180).
ApeVisibilityContext& GetGeometryVisibilityContext();
ApeVisibilityContext& GetEmitterVisibilityContext();

// Fills the geometry context from the view being drawn and empties the
// visible geometry list; main views also set up the decal projectors
// (base scene slot 2, 0x005894F8).
void BuildGeometryVisibilityContext();
// The same for emitters, without projectors (0x0058B128).
void BuildEmitterVisibilityContext();

// The CPU walks of the base scene (slots 3 and 7).
void CullGeometryRecords();
void CullEmitterRecords();

// The visible emitters of the frame (0x01183100, end published at
// 0x0118BD9C).
std::vector<ApeVisibleDraw>& GetVisibleEmitterList();
// Refreshes the lights of the visible emitters (base scene slot 9).
void UpdateVisibleEmitterLights();

// An occluder volume (0x50 bytes): the four edge planes and the plane of an
// occluder quad as seen from the camera, all facing into the shadowed
// space behind the quad.
struct ApeOccluderVolume {
    Vec4 planes[5];
};
// The occluder volumes of the view (0x011930B0, count 0x011944B0; at most
// 64), rebuilt by PrepareOccluders.
std::vector<ApeOccluderVolume>& GetOccluderVolumes();
// Builds the occluder volumes of the quads facing the view being drawn
// (0x00598A24).
void PrepareOccluders();
// True when the record's box lies wholly inside one of the occluder volumes.
bool IsOccluded(const ApeVisRecord& record);

// The particle cull boxes of the level (0x01193088): boxes placed in the
// level, of which the two nearest the camera that the view sees are handed
// to the weather emitters in box space.
using ApeLevelCullBoxes = ApeEmitterCullList;
ApeLevelCullBoxes& GetLevelCullBoxes();
// Picks the (at most two) boxes nearest the view's camera within range and
// in view, and converts them for the particle cull test (0x005843C0).
void SelectLevelCullBoxes(ApeLevelCullBoxes& list, const agl::AglRenderTarget& view);

} // namespace ape::world
