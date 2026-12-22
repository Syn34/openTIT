// openTIT - World projectors: textures projected onto the level geometry
// (projected light textures and decals).
//
// The game owns projectors through handles into a pool of 64 records
// (0x011950A0, enabled with the world debug materials, 0x0119509C). Each
// frame the visible projectors are queued (two kinds: light textures and
// decals) and copied into frame records (0x01195120, 0x90 bytes) that the
// visibility walk fills with the geometry each projector reaches (its
// receivers). The decal records are then turned into draw records for the
// render thread (0x230 bytes, 0x00F88970).
#pragma once

#include "agl/AglRenderTarget.h"
#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace agl {
class AglSubMesh;
class AglTexture;
}

namespace ape::world {

struct ApeVisibleDraw;

// A projector record of the pool (0x80 bytes). The layout matches the
// game's RenderProjector (sly/components/ComponentHooks.h).
struct ApeProjector {
    enum Flags : uint8_t {
        kFlag_Shown   = 0x01,
        kFlag_Option  = 0x02,   // projected as a decal (otherwise as a light texture)
        // Set by AllocProjector and by SubmitProjectors for every record,
        // cleared again for the records queued for the frame.
        kFlag_InUse   = 0x04,
    };
    uint8_t flags = 0;                   // +0x00
    int32_t projection = 0;              // +0x04 0 perspective, otherwise orthographic
    Vec3 eye{};                          // +0x10 projection frame (look-at form)
    Vec3 target{};                       // +0x20
    Vec3 up{};                           // +0x30
    Vec3 lightDirection{};               // +0x40
    float nearZ = 0.0f;                  // +0x50
    float farZ = 0.0f;                   // +0x54
    float width = 0.0f;                  // +0x58
    float height = 0.0f;                 // +0x5C
    agl::AglTexture* texture = nullptr;  // +0x60
    uint8_t color[4] = {};               // +0x64 RGBA
    float cullDist = 0.0f;               // +0x68
    float cullRange = 0.0f;              // +0x6C
    float field_70 = 0.0f;               // +0x70 NOTE: depth offset towards the eye (decal near cut)
    float field_74 = 0.0f;               // +0x74 NOTE: depth offset towards the eye (decal far cut)
};

// A projector of the current frame (0x90 bytes on the console): a copy of
// the pool record, the strength it was queued with and the visible draws
// of the geometry it reaches.
struct ApeProjectorFrame {
    ApeProjector projector;                       // +0x00
    float intensity = 0.0f;                       // +0x80
    std::vector<const ApeVisibleDraw*> receivers; // +0x84/+0x88 (at most 512 on the console)
    agl::AglFrustum frustum;                      // the visibility job's copy (job block +0xE0 + i * 0xE0)
};
constexpr uint32_t kMaxProjectorReceivers = 0x200;

// --- pool (main thread) ---
// Takes a cleared record of the pool for a projection kind: shown, in
// use, the default colour. The record index goes to 'handle' (-1 when the
// pool is off or full); the pool keeps a pointer to the handle so it can
// follow the record when another one is released.
void AllocProjector(int32_t projection, int32_t& handle);
// Gives the record back (its texture dropped) and sets the handle to -1.
void ReleaseProjector(int32_t& handle);
// The record behind a handle, null for -1.
ApeProjector* GetProjector(int32_t handle);

// --- frame ---
// The projectors queued for the frame: light textures first, then decals,
// with the strength each was queued with.
struct ApeProjectorQueue {
    struct Entry {
        ApeProjector* projector = nullptr;   // +0x00
        float intensity = 0.0f;              // +0x04
    };
    std::vector<Entry> entries;              // 0x011950B0
    uint16_t lightCount = 0;                 // 0x01195112: entries [0, lightCount) project light
};
ApeProjectorQueue& GetProjectorQueue();
// Main thread, for the main view: queues every shown projector whose
// volume the view sees, with a strength fading out over its cull range
// beyond its cull distance (at most 12 per frame; light textures first).
void SubmitProjectors(const agl::AglRenderTarget* view);
// Copies the queued projectors into the frame records and empties the
// queue (0x005ACDE4).
void BeginProjectorFrame();
// The frame records: [0, LightProjectorCount()) light textures, the rest
// decals.
std::vector<ApeProjectorFrame>& GetProjectorFrames();
uint16_t LightProjectorCount();
uint16_t DecalProjectorCount();

// One piece of receiver geometry a decal is drawn on: a submesh with its
// clip transform and its projector texture transform (object space in,
// both row-vector matrices).
struct ApeDecalPiece {
    const agl::AglSubMesh* mesh = nullptr;
    Matrix44 clipMatrix;     // object -> frame clip space
    Matrix44 textureMatrix;  // object -> projector texture space
    const void* posedVertices = nullptr;   // skinned submeshes: the vertices in this frame's pose
};

// The decal draw record the render thread draws (0x230 bytes on the
// console, filled by the decal SPU job from these inputs).
struct ApeDecalDraw {
    Matrix44 viewProj;                       // +0x10 view-projection of the frame
    std::vector<Matrix44> receiverMatrices;  // +0x50 view-projection * world of every receiver
    // +0x60.. (the projector's view): projection matrix, texture
    // projection, colour, frustum planes.
    Matrix44 projectorViewProj;              // +0x60 look-at * projection
    Matrix44 textureMatrix;                  // +0xA0 projector view-projection * clip-to-texture
    Vec3 lightDirection{};                   // +0xE0
    agl::AglTexture* texture = nullptr;      // +0xF0 (the console keeps the texture's GPU block)
    float color[4] = {};                     // +0x100 RGBA, alpha scaled by the intensity
    float depthRange[4] = {};                // +0x110 near / far cut in clip depth, 0, 0
    Vec4 planes[6];                          // +0x120 frustum planes (normalised)
    float intensity = 0.0f;                  // +0x180
    uint32_t receiverCount = 0;              // +0x188
    const ApeProjectorFrame* source = nullptr;   // +0x230 (relative to the record start)
    // What the decal job produced: the receiver geometry to draw (the
    // console job records it as a command block, +0x00 / +0x04).
    std::vector<ApeDecalPiece> pieces;
};
// The decal draws of the frame (0x00F88970, count 0x01195870).
std::vector<ApeDecalDraw>& GetDecalDraws();
// Builds the decal draw of one projector frame record; false when it has
// no receivers (0x0059AB34).
bool BuildDecalDraw(const ApeProjectorFrame& frame, ApeDecalDraw& out);
// Runs the decal job of a draw on the CPU: collects the receiver geometry
// the projector reaches (0x0056F2C8 submits the SPU job on the console).
void BuildDecalGeometry(ApeDecalDraw& draw);
// Fills the projector part of a decal draw (0x00572D20).
void FillProjectorView(const ApeProjector& projector, float intensity, ApeDecalDraw& out);
// Clip space to texture space ([0, 1], V flipped; 0x0116BEC0).
extern const Matrix44 kClipToTexture;
// The look-at frame and the projection (perspective or orthographic) of a
// projector.
void BuildProjectorMatrices(const ApeProjector& projector, Matrix44& lookAt, Matrix44& projection);
// The frustum a projector covers (look-at frame, perspective or
// orthographic projection).
void BuildProjectorFrustum(const ApeProjector& projector, agl::AglFrustum& out);

} // namespace ape::world
