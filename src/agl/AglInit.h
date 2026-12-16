// openTIT - Agl start-up: the graphics layer's part of SystemInit (flag 4).
#pragma once

#include "agl/AglPrimitives.h"
#include "agl/AglTypes.h"

#include <cstdint>

namespace agl {

// Brings up the graphics layer: display, texture/material/mesh systems,
// shaders, draw list, particle and outline systems, deferred destruction
// and occlusion queries. Returns false when a required step fails.
bool AglInit();

// The steps, in the order AglInit runs them.
bool InitDisplay();
void InitTextureSystem();
void RegisterTextureImageChunks();
class AglTexture;
// The display image of the current output mode as a texture (created once).
AglTexture* CreateDisplayTexture();
bool InitMaterialSystem();
void RegisterShadowEdgeChunk();
void InitMeshSystem();
bool InitDrawList();
void InitParticleSystem();
void InitRenderScratch();
// GPU time monitor of the stencil shadow pass (0x010DDB88), and whether the
// pass may be skipped while it stays under budget (0x010DDBB0).
struct AglStereoLayout;
AglStereoLayout& GetStencilShadowBudget();
bool IsStencilShadowSkipAllowed();
// Configured size of one half of the render thread's frame scratch.
uint32_t FrameScratchCapacity();
void InitStencilShadows();
bool InitOutlines();
// Sizes the render surface pool from the engine configuration (once).
void EnsureRenderSurfacePool();
// Releases the renderer's global resources (engine shutdown).
bool AglShutdown();
// Explicit forms of the unit's static constructor / destructor (draw buckets).
void InitRenderStatics();
void ShutdownRenderStatics();

// Pool sizes the start-up read from the engine configuration. The PC
// resource classes allocate from the heap, so these are informational.
struct AglPoolSizes {
    int32_t renderTargets = 0;    // 0x00F8F110
    int32_t materials = 0;        // 0x00F8F114
    int32_t textures = 0;         // 0x00F8F118
    int32_t field_F8F11C = 0;     // 0x00F8F11C (fixed 4)
    int32_t subMeshes = 0;        // 0x00F8F120
    int32_t topologies = 0;       // 0x00F8F124
    int32_t emitterProps = 0;     // 0x00F8F128
    int32_t field_10DDC84 = 0;    // 0x010DDC84
    int32_t deferredObjects = 0;  // 0x010DDC88 (fixed 0x400)
};
const AglPoolSizes& GetPoolSizes();

// The display images (0x010F0E74 mono, 0x010F0E84 frame packed stereo) that
// the display set-up provides and CreateDisplayTexture wraps in textures.
struct AglTextureImage;
class AglTexture;
void SetDisplayImages(const AglTextureImage* mono, const AglTextureImage* stereo);
AglTexture* GetDisplayTexture(bool stereo);
// The display image of the current output mode.
const AglTextureImage* GetDisplayImage();
// Depth images the display set-up provides: mono, left and right eye of
// frame packed output, and the one used while the back buffer has the
// sign bit of field_94 set.
void SetDepthImages(const AglTextureImage* mono, const AglTextureImage* left,
                    const AglTextureImage* right, const AglTextureImage* flagged);
// The depth image of the eye being drawn.
const AglTextureImage* GetEyeDepthImage();
// Copies the colour target into the display image of the current output
// mode and returns that image (null without display images).
const AglTextureImage* CopyFrameToDisplayImage();
// The colour surface frame copies read from (the frame being drawn).
struct AglSurface;
const AglSurface* GetFrameColorSurface();
// The surface holding the finished frame (frame captures read it).
const AglSurface* GetCaptureSourceSurface();
// Copies 'source' into 'target', stretching it when the sizes differ.
void CopySurface(const AglSurface* source, AglSurface* target);
// Copies a rectangle of 'source' into the same place of 'image'.
void CopySurfaceRect(const AglTextureImage* image, const AglSurface* source, int32_t x, int32_t y, uint32_t width,
                     uint32_t height);

// Double buffered particle quad geometry (0x280-byte console object at
// 0x010DDBBC): vertices of 24 bytes (position, colour, texture coordinate)
// and 16-bit indices, one buffer pair per frame in flight.
struct AglParticleGeometry {
    AglVertexDecl decl;                 // +0x00
    AglMemBlock vertices[2];            // +0x80
    AglMemBlock indices[2];             // +0xA0
    uint32_t vertexBytes = 0;           // +0xC8
    uint32_t indexBytes = 0;            // +0xCC
    uint32_t vertexCapacity = 0;        // +0xD0
    uint32_t indexCount = 0;            // +0xD4
    uint32_t stride = 0;                // +0xD8
    // Lowest free space seen at the end of a frame (start at the buffer
    // sizes; statistics only).
    uint32_t minFreeVertexBytes = 0;    // +0xDC
    uint32_t minFreeIndexBytes = 0;     // +0xE0
    // Fill state of the frame being built (+0xE4..+0xFC).
    uint32_t frame = 0;                 // +0xE4 buffer pair in use
    uint8_t* vertexBase = nullptr;      // +0xE8
    uint16_t* indexBase = nullptr;      // +0xEC
    uint8_t* vertexCursor = nullptr;    // +0xF0 next vertex to write
    uint16_t* indexCursor = nullptr;    // +0xF4 next index to write
    uint32_t drawFirst = 0;             // +0xF8 first index of the last batch
    uint32_t drawCount = 0;             // +0xFC indices of the last batch
    uint32_t field_100 = 1;             // +0x100
    uint8_t* vertexEnd = nullptr;       // +0x180 end of the vertex buffer in use
    uint16_t* indexEnd = nullptr;       // +0x200 end of the index buffer in use
};
// Starts filling the other buffer pair (once per frame).
void FlipParticleGeometry();
// Ends the frame's particle geometry: records the free space left and stops
// filling until the next flip.
void CloseParticleGeometry();
AglParticleGeometry* GetParticleGeometry();

} // namespace agl
