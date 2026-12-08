// openTIT - The CPU stencil shadow volume renderer.
//
// For every queued stencil shadow caster (AglStencilShadow.h) the renderer
// builds a shadow volume on the CPU: the caster's mesh triangles that face
// the light (near cap), their copies pushed along the light (far cap) and a
// quad for every silhouette edge; blob casters get a cone under a circle
// instead. Each volume is drawn into the stencil buffer only, counting how
// often the view ray enters and leaves volumes, and a full screen quad then
// darkens the pixels whose count is not zero.
//
// On the console the renderer is a static object at 0x010DF8B0 (built by
// the static initialiser 0x0052E164; base class vtable 0x00B236E8, the class
// used vtable 0x00B241E8) that also holds the stencil shadow settings
// (AglStencilShadowSettings: full screen quad +0x0C, its layout +0xB0,
// intensity +0x138, cone cosine +0x150, circle +0x190).
#pragma once

#include "agl/AglStencilShadow.h"
#include "ape/math/ApeMath.h"

#include <cstdint>
#include <vector>

namespace agl {

// A vertex of a volume: a bare position, 12 bytes (the layout of the
// stencil shadow quad, AglStencilShadowSettings::quadDecl).
struct AglVolumeVertex {
    float x, y, z;
};

class AglShadowVolumeRenderer {
public:
    // Blend modes of the shadow quad.
    enum QuadBlend : int {
        kQuad_Opaque = -1,      // replaces the colour
        kQuad_Darken = 0,       // subtracts colour * alpha
        kQuad_Add = 1,          // adds colour * alpha
        kQuad_Blend = 2,        // alpha blending
    };

    AglShadowVolumeRenderer();
    virtual ~AglShadowVolumeRenderer();

    // Slot 0: works out which triangles of a block's mesh face the light
    // (bind pose normals) and adds the caps of the volume.
    virtual void BuildCaps(AglStencilShadowEdges& block, const ape::Vec3& lightDirection);
    // Slot 1: the same from the posed positions of a skinned mesh.
    virtual void BuildSkinnedCaps(AglStencilShadowEdges& block, const ape::Vec3& lightDirection);
    // Slot 4: empty.
    // @func 0x007A2214 AglShadowVolumeRenderer::Slot4
    virtual void Slot4() {}
    // Slot 5: state of the volume passes.
    virtual void Begin();
    // Slot 6: the volume of one block: caps and silhouette quads. The block
    // keeps the triangle count; the vertices are in the vertex buffer.
    virtual void BuildVolume(AglStencilShadowEdges& block, const ape::Vec3& lightDirection, bool zPass);
    // Slot 7: draws the volume last built for 'block' into the stencil
    // buffer with the caster's transform.
    virtual void DrawVolume(const AglStencilShadowEdges& block, const AglStencilShadowCaster& caster);
    // Slot 8: the full screen quad over the pixels inside a volume, in
    // 'color' (null: the shadow colour times the intensity).
    virtual void DrawShadowQuad(int blend, const float* color);
    // Slot 9: puts the default state back.
    virtual void End();
    // Slot 10: End and slot 11.
    void Finish();
    // Slot 11: empty.
    // @func 0x0050F9A0 AglShadowVolumeRenderer::Slot11
    virtual void Slot11() {}

    // The blob volume of a block: a cone from (0, 2, 0) to a circle of
    // 'size' pushed along the light (0x00518A20).
    void BuildBlobVolume(AglStencilShadowEdges& block, const ape::Vec3& lightDirection, float size);

    // Allocates the vertex and facing buffers (first use).
    void AllocateBuffers();
    bool HasBuffers() const { return !vertices.empty(); }

    static constexpr size_t kMaxVertices = 0xC000 / sizeof(AglVolumeVertex);
    static constexpr size_t kMaxTriangles = 0x400;

    std::vector<AglVolumeVertex> vertices;   // +0x04: volume vertices
    size_t vertexCount = 0;            // the console's write pointer
    std::vector<int8_t> facing;        // +0x130: light facing of every triangle (-127..127)
    uint8_t color[4] = { 0xCC, 0xCC, 0xCC, 0xFF };   // +0x134 shadow colour
    float extrusion = 5.0f;            // +0x13C length of the volume along the light
    bool zPass = true;                 // +0x140 no far caps (z-pass counting)
    // 0x010DF8A2: a pass drew volumes, so the next one starts by clearing
    // the stencil.
    bool clearStencil = false;

private:
    void AddVertex(const ape::Vec3& v);
    void AddTriangle(const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& c);
    void AddCapTriangles(const AglStencilShadowEdgeData& data, const ape::Vec4* positions,
                         const ape::Vec3& lightDirection);
};

AglShadowVolumeRenderer& GetShadowVolumeRenderer();

// Poses the vertices of a skinned block with the caster's bone matrices
// (first bone of every vertex, positions scaled by the caster's scale).
void SkinShadowVolumeBlock(AglStencilShadowEdges& block, const AglStencilShadowCaster& caster);

// Draws the queued stencil shadow volumes of pass 'pass' (1 before the
// PostShadow1 bucket, 0 after it).
void DrawStencilShadowVolumes(int pass);

} // namespace agl
