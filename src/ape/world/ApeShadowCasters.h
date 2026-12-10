// openTIT - The world's shadow casters: which instances cast into the
// cascades of the sun's shadow map this frame.
//
// Each frame the scene fits the cascades to the view being drawn and then
// tests the instance draw records (ApeVisTable.h) against the light frustum
// of every cascade; the casters found are queued in the cascades, which draw
// them when the shadow pass runs (agl/AglShadowMap.h). On the console the
// level scene hands the test to SPU jobs; the PC runs it on the CPU.
#pragma once

#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace agl {
class AglRenderTarget;
class AglShadowMap;
class AglShadowSettings;
}

namespace ape::world {

class ApeRenderObj;
struct ApeVisRecord;

// The shadow map state the world's caster gather works with (0x0118E080).
struct WorldShadowState {
    agl::AglRenderTarget* view = nullptr;        // +0x00 view the casters were gathered for
    agl::AglRenderTarget* target = nullptr;      // +0x04 the shared depth target
    agl::AglShadowSettings* settings = nullptr;  // +0x08
    uint16_t cascadeCount = 0;                   // +0x0C
    uint32_t frame = 0xFFFFFFFFu;                // +0x10 render frame of the last gather
    // +0x14/+0x18: what the gather walks, set by the level scene's draw
    // each frame: instance draw records, or (with 'useObjectList') a list
    // of instances whose records are taken.
    const ApeVisRecord* records = nullptr;
    ApeRenderObj* const* objects = nullptr;
    uint32_t count = 0;
    bool useObjectList = false;                  // +0x20 NOTE: nothing found sets it
    // +0x30: ground plan of the visible opaque geometry (x/z, y fixed to
    // [-1, 10]), set by FinishSceneBounds; the cascades take their depth
    // range from it.
    Aabb worldBounds;
};
WorldShadowState& GetWorldShadowState();
// Most records the level scene's alternate caster list may hold (0x00F88940,
// engine configuration +0x1F8, 256 by default).
uint32_t GetShadowRecordLimit();
void SetShadowRecordLimit(uint32_t limit);

// The cascades one caster test covers and the view values it needs (a
// render stack record on the console, the SPU job's input).
struct ApeShadowCasterJob {
    Vec3 cameraPosition{};       // +0x00
    Vec3 cameraBack{};           // +0x10 the camera's z axis (it looks down -z)
    float zoom = 1.0f;           // +0x20 the view's zoom factor (distances scale with it)
    uint32_t visibleRegions = 0xFFFFFFFFu;   // +0x24 regions visible from the camera
    // +0x30.., +0x110..: the cascades (their light frustums are copied on
    // the console) and their caster lists.
    std::vector<agl::AglShadowMap*> cascades;
};

// Fills a caster test for cascades [cascadesPerJob * jobIndex, +
// cascadesPerJob) of the world's shadow settings with the gathered view.
ApeShadowCasterJob BuildShadowCasterJob(uint32_t cascadesPerJob, uint32_t jobIndex);
// The cascade pass state with the world shadow settings' depth offset.
void BeginWorldShadowCasterState();
// Tests one instance draw record and queues it in every cascade of 'job'
// whose light frustum it reaches.
void AddShadowCaster(const ApeVisRecord* record, const ApeShadowCasterJob& job);

} // namespace ape::world
