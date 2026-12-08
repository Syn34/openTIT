// openTIT - Instance render passes and the camera instance list of the world
// module.
//
// Geometry instances with a reflection (or texture warp) tag get their own
// render pass (0x005A9DB0): an off-screen render target, three textures of
// decreasing size and the material that shows the result. The passes live
// in a table (0x01194ED8, 200-byte records, count 0x01194FA0); the views the
// render thread produced are kept per frame (0x01194FB0, two banks of
// 0x70-byte records, counts 0x01195090, current bank 0x01195098).
#pragma once

#include <cstdint>
#include <vector>

#include "agl/AglTypes.h"
#include "ape/math/ApeMath.h"

namespace agl { class AglMaterial; class AglRenderTarget; class AglResource; class AglTexture; }

namespace ape {
namespace world {

class ApeCameraInstance;

class ApeRenderObj;

// What a pass view draws into its target (virtual slot 14 of the console
// object). NOTE: the class is not identified; the pass creator (0x005A9DB0,
// not ported) stores it in the pass.
class ApeRenderPassSource {
public:
    virtual ~ApeRenderPassSource() = default;
    virtual void DrawPass() = 0;
};

struct ApeInstanceRenderPass {
    static constexpr int kMaxTextures = 3;

    // +0x00: non-zero for the texture warp passes, which the reflection
    // update skips. NOTE: named after that use only.
    uint32_t kind = 0;
    ApeRenderPassSource* source = nullptr;      // +0x04 draws the reflection
    ApeRenderObj* object = nullptr;             // +0x08 the reflecting instance
    agl::AglMaterial* material = nullptr;       // +0x0C shows the pass result (texture slot 1)
    float farDistance = 0.0f;                   // +0x10 far plane beyond the face (scaled down with distance)
    float range = 0.0f;                         // +0x14 the pass is updated within this distance
    agl::AglResource* target = nullptr;         // +0x18 the pass render target
    agl::AglTexture* textures[kMaxTextures] = {}; // +0x1C largest first
    uint32_t textureCount = 0;                  // +0x28
    agl::AglTextureImage images[kMaxTextures];  // +0x2C images of the textures (0x34 bytes each)
};

// A view the render thread produced for a pass (0x70 bytes).
struct ApeRenderPassView {
    uint32_t passKey = 0;                       // +0x00 0: the main pass
    void* object = nullptr;                     // +0x04
    ApeRenderPassSource* source = nullptr;      // +0x08 draws the pass
    agl::AglRenderTarget* target = nullptr;     // +0x0C the pass render target
    // The instance's local bounds and transform: only the pixels covered by
    // this box are redrawn by the pass.
    Vec3 boundsMin{};                           // +0x10
    Vec3 boundsMax{};                           // +0x20
    Matrix34 transform{};                       // +0x30
};

struct ApeRenderPassTable {
    static constexpr uint32_t kMaxPasses = 1;

    ApeInstanceRenderPass passes[kMaxPasses];   // 0x01194ED8
    uint32_t passCount = 0;                     // 0x01194FA0
    ApeRenderPassView views[2];                 // 0x01194FB0 one per frame bank
    uint32_t viewCounts[2] = {};                // 0x01195090
    uint32_t bank = 0;                          // 0x01195098 bank being written
};

ApeRenderPassTable& GetRenderPassTable();

struct ApeTagData;
// Gives the reflecting geometry instance 'obj' a reflection pass shown by
// 'material': three textures of decreasing size fitted to the aspect of
// the instance's definition box (the largest as big as the display allows),
// a render target with an oblique projection drawing the scene into the
// first, and two fog layers; distances and fog come from the instance's
// reflection tags. The instance itself is hidden. Null when the table is
// full.
ApeInstanceRenderPass* CreateReflectionPass(ApeRenderPassSource* source, ApeRenderObj* obj,
                                            agl::AglMaterial* material, const ApeTagData* tags);
// Pass creation by kind: 0 makes a reflection pass, other kinds (texture
// warp) make none (0x005AC7AC).
void CreateInstancePass(uint32_t kind, ApeRenderPassSource* source, ApeRenderObj* obj,
                        agl::AglMaterial* material, const ApeTagData* tags);

// Releases every pass (targets, textures, the material's pass texture) and
// forgets the views (level unload, 0x005AC64C).
void ClearRenderPasses();
// Calls fn(view.object, arg) for each view of the last finished frame made
// for pass `passKey` (0x005AC470).
void ForEachPassView(uint32_t passKey, void (*fn)(void* object, bool arg), bool arg);

// Clips the convex polygon 'in' (count points) to the positive side of
// 'plane' (normal, distance) into 'out'; returns the new point count (at
// most count + 1).
uint32_t ClipPolygonToPlane(const Vec4& plane, const Vec3* in, uint32_t count, Vec3* out);
// Points the reflection target 'target' at the mirror image of what 'view'
// sees in the reflecting face of 'obj' (its local z = 0 rectangle) on
// 'plane', fitted to the part of the face inside the view, and records the
// pass view for the render thread. Nothing happens when the face is out of
// view. 'farMargin' is added to the distance of the face for the far plane.
void RecordReflectionPassView(const agl::AglRenderTarget& view, agl::AglRenderTarget& target, const Vec4& plane,
                              ApeRenderObj& obj, ApeRenderPassSource* source, float farMargin);

// The reflection updates run while this is set (0x00F88958, on at start;
// the game turns it off during level transitions and back on when loading
// is done).
void SetReflectionPassesEnabled(bool enabled);
bool AreReflectionPassesEnabled();
// Main thread, once per frame for the main view: starts a new bank of
// pass views and updates every reflection pass whose instance is near
// enough and in view (0x005AC280).
void PrepareReflectionPasses(agl::AglRenderTarget& view);
// Points a reflection pass at the mirror image 'view' sees in its
// instance and picks its target texture (0x005AB908).
void UpdateReflectionPass(agl::AglRenderTarget& view, ApeInstanceRenderPass& pass);

// Render thread: draws the views of the last finished frame made for the
// main pass (key 0) into their pass targets (0x005AC54C).
void RenderInstancePassViews();

// Camera instances of the loaded level (0x01193088, count 0x0119308C).
std::vector<ApeCameraInstance*>& CameraInstanceList();
// Level unload (0x005A5864).
void ClearCameraInstanceList();

} // namespace world
} // namespace ape
