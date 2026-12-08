// openTIT - Building render items for the scene's draw buckets.
//
// The scene code turns each visible mesh part into an AglRenderItem (world
// transform, geometry, material, lights and the per-draw extras) and hands
// it to one of the renderer's draw buckets. Items and the extra data they
// point at live in per-frame scratch memory that is recycled at the start of
// the next frame (two halves on the console, 0x010DD600 / 0x010DD700, flipped
// by BeginRenderFrame).
#pragma once

#include "ape/math/ApeMath.h"
#include "ape/world/ApeDrawParams.h"

#include <cstddef>
#include <cstdint>

namespace agl {

class AglDrawBucket;
class AglMaterial;
class AglSubMesh;
class AglTopology;
struct AglLightSet;
struct AglRenderItem;

// The per-instance draw request (see ape/world/ApeDrawParams.h).
using AglDrawParams = ape::world::ApeDrawParams;

// Item flag bits 1..4 hold the size of the item's extra data.
constexpr uint8_t kItemFlag_ExtraSizeMask = 0x1E;
inline uint8_t ItemExtraSizeBits(uint32_t size) { return uint8_t((size << 1) & kItemFlag_ExtraSizeMask); }

// --- per-frame scratch memory ---
// Allocates `size` bytes (16-byte aligned) that stay valid until the frame
// after the next FlipFrameScratch.
void* FrameScratchAlloc(size_t size);
// True when `p` points into the scratch memory of the frame being built.
bool FrameScratchContains(const void* p);
// Short-lived render thread memory (draw packets and the like).
void* AllocRenderStack(size_t size);
// Starts a new frame: the half used two frames ago is recycled.
void FlipFrameScratch();
// Frees the scratch memory of both halves (renderer shutdown).
void ReleaseFrameScratch();
// End of render frame statistics of the frame scratch (peak use).
void ReportRenderBufferUse();
// Copies `size` bytes into frame scratch (or returns `data` when it is
// already there).
const void* KeepForFrame(const void* data, size_t size);

// Skinned draws: moves the draw to the skeleton's root bone and stores the
// bone palette (frame scratch, root relative) in the draw request.
void SetDrawBonePalette(AglDrawParams& params, const ape::Matrix34* bones, uint32_t count);
// A new render item for one mesh part drawn with `material` (frame scratch).
AglRenderItem* BuildRenderItem(AglSubMesh* mesh, AglMaterial* material, const AglDrawParams& params);
// Builds the light set of a draw (frame scratch) from its selected lights,
// moved into the instance's object space, and stores it in params.lightSet
// (left alone without lights).
void BuildDrawLightSet(AglDrawParams& params);
// Queues the parts of a mesh for a draw request: one render item per part
// that passes the request's pass mask, in the bucket the request or the
// part's material asks for.
void QueueMeshDraw(AglTopology* mesh, AglDrawParams& params);
// Every part drawn with one material (nothing when the material is not
// drawn in the scene); no pass mask.
void QueueMeshDrawWithMaterial(AglTopology* mesh, AglDrawParams& params, AglMaterial* material);
// Part i drawn with materials[i] (parts without one are skipped); no pass mask.
void QueueMeshDrawWithMaterials(AglTopology* mesh, AglDrawParams& params, AglMaterial* const* materials);

// --- scene buckets ---
// The renderer's draw buckets in creation order (count at 0x010DDA8C,
// pointers after it on the console). Index 0 is the main opaque bucket.
constexpr int kMaxSceneBuckets = 32;
void RegisterSceneBucket(AglDrawBucket* bucket);
AglDrawBucket* GetSceneBucket(int index);
int GetSceneBucketCount();
// Adds a callback run before the items of the scene bucket named 'name'
// (case-insensitive), in priority order; nothing happens when there is no
// such bucket.
void AddSceneBucketCallback(const char* name, void (*fn)(void*), void* arg, uint32_t pass, int8_t priority);

} // namespace agl
