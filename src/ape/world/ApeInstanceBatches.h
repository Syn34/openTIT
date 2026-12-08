// openTIT - Instance batches: simple geometry instances that share a
// definition (one mesh piece, at most two LODs, the batchable shader
// class, no hierarchy, no skinning) are taken out of the world when a
// scene finishes loading and drawn as one batch per definition, with a
// distance fade and LOD choice per instance (table 0x0116BF00, at most 32
// batches, count 0x0116E100).
//
// The scene's set-up builds them (BuildInstanceBatches, ApeSceneSetup.h)
// and DestroyScene releases them (ReleaseInstanceBatches); views that ask
// for it draw them after the opaque buckets (DrawViewInstanceBatches,
// ApeDrawObject.h).
#pragma once

#include "agl/gpu/GpuTypes.h"
#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace agl {
class AglSubMesh;
class AglTechnique;
class AglTexture;
}

namespace ape::world {

class ApeGeomDef;
class ApeGeomInstance;

// One absorbed instance (0x50 bytes): its world transform (scale applied
// to the axes) and world bounding sphere.
struct ApeBatchInstance {
    Matrix34 world;     // +0x00
    Sphere bounds;      // +0x40
};

// A batch (0x110 bytes on the console).
struct ApeInstanceBatch {
    float fadeDistance = 0.0f;      // +0x00 the last LOD's switch distance
    float invFadeRange = 0.0f;      // +0x04 1 / the definition's near fade range
    float maxDistanceSq = 0.0f;     // +0x08
    float nearFadeDistance = 0.0f;  // +0x0C the definition's near fade distance
    Sphere bounds;                  // +0x10 the definition's local sphere
    char name[32] = {};             // +0x20 the definition's name
    std::vector<ApeBatchInstance> instances;   // +0x40 count, +0x44 filled, +0x48 array

    // Render state from the material of the definition's mesh.
    agl::gpu::CompareFunc depthFunc = agl::gpu::CompareFunc::LEqual;   // +0x4C
    bool depthWrite = false;                                           // +0x50
    uint16_t cullFrontFace = 0x900;                                    // +0x54 (0: no culling)
    bool blendEnable = false;                                          // +0x58
    agl::gpu::BlendFactor blendSrc = agl::gpu::BlendFactor::One;       // +0x5C
    agl::gpu::BlendFactor blendDst = agl::gpu::BlendFactor::Zero;      // +0x60
    agl::gpu::BlendEquation blendEquation = agl::gpu::BlendEquation::Add; // +0x64
    uint32_t alphaRef = 0;          // +0x68 the raw first material constant; 0 disables the alpha test
    uint8_t fogLayer = 0;           // +0x6C fog group of the first instance
    uint8_t fogVariant = 0;         // +0x70 material flag 0x20
    float uvParams[3][4] = {};      // +0x80 material constants 1..6, w of row 0 = animation time
    const agl::AglTexture* texture = nullptr;      // +0xB0 (its image and sampling values)
    const agl::AglTechnique* technique = nullptr;  // +0xC8 / +0xCC its programs

    // LODs: the submesh and the squared switch distance of each.
    static constexpr int kMaxLods = 2;
    int lodCount = 0;                                // +0xD0
    const agl::AglSubMesh* lodMeshes[kMaxLods] = {}; // +0xD8 (+ stream, vertex and index data)
    float lodDistanceSq[kMaxLods] = {};              // +0xE0
};
constexpr int kMaxInstanceBatches = 32;

std::vector<ApeInstanceBatch>& GetInstanceBatches();

// True when a geometry instance can be drawn as part of a batch
// (0x0059578C).
bool IsInstanceBatchCandidate(ApeGeomInstance& instance);

// Draws every batch for the view being drawn (0x00575D18).
void DrawInstanceBatches();

} // namespace ape::world
