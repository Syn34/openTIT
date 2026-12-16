// openTIT - Agl video output: mode selection, the display surfaces of the
// back buffer and their registration as display buffers.
//
// On the console this is the libgcm / cellVideoOut layer of Agl: the game
// probes the TV for a 3D frame packed 720p mode, falls back to 720p (or the
// mode the system is set to, or SD), creates one back buffer large enough for
// either layout and carves views out of it for every output layout (mono,
// frame packed stereo and each eye). The PC keeps the same structure; the
// "TV" is the window the device presents to, which offers the 2D modes only.
#pragma once

#include <cstdint>

namespace agl {

class AglRenderSurface;
struct AglSurface;
struct AglTextureImage;

// CELL_VIDEO_OUT_RESOLUTION_* ids the game uses.
enum AglVideoResolution : uint8_t {
    kVideoRes_Undefined = 0,
    kVideoRes_1080      = 1,
    kVideoRes_720       = 2,
    kVideoRes_480       = 4,
    kVideoRes_576       = 5,
    kVideoRes_720_3D_FramePacking = 0x81,   // 1280x1470: two 720p images and a 30 row gap
};

// CELL_VIDEO_OUT_ASPECT_*.
enum AglVideoAspect : uint8_t {
    kVideoAspect_Auto = 0,
    kVideoAspect_4_3  = 1,
    kVideoAspect_16_9 = 2,
};

// Height of one eye of the frame packed layout, and the row its right eye
// image starts on (the view starts on the 8-row boundary below and adds the
// remaining rows as its y offset).
constexpr uint16_t kStereoEyeHeight = 720;
constexpr uint16_t kStereoFramePackedHeight = 1470;
constexpr uint32_t kStereoRightEyeViewRow = 744;
constexpr uint16_t kStereoRightEyeYOffset = 6;

// The video output record (the console keeps it in the display globals; note
// 0x010F0E20 itself is the SysAlloc memory statistics block, whose +0xBC/+0xC0/
// +0xDC totals are ape::SysMemoryInUse, not video state).
struct AglVideoOutput {
    uint8_t resolutionId = kVideoRes_720;     // +0x08 mode the display is configured for
    uint8_t aspect = kVideoAspect_16_9;       // +0x0B
    uint16_t refreshRates = 0;                // +0x0E CELL_VIDEO_OUT_REFRESH_RATE_* of the system mode
    uint16_t width2D = 1280;                  // +0x10 2D mode
    uint16_t height2D = 720;                  // +0x12
    uint16_t width3D = 1280;                  // +0x14 frame packed 3D mode
    uint16_t height3D = kStereoFramePackedHeight;   // +0x16
    uint8_t resolution3D = kVideoRes_720_3D_FramePacking;   // +0x18
    uint8_t resolution2D = kVideoRes_Undefined;             // +0x1C
    float screenSizeInches = 40.0f;           // +0xA0 TV size the 3D set-up reported
    float eyeDistanceCm = 6.4f;               // +0xA4
    uint16_t stereoWidth = 0;                 // +0xB0 frame packed surface
    uint16_t stereoHeight = 0;                // +0xB2
    uint16_t eyeWidth = 0;                    // +0xB4 one eye of it
    uint16_t eyeHeight = 0;                   // +0xB6
    // Title safe area: 5% margins of the output (0x010C5A38..0x010C5A3E).
    uint16_t safeX = 0;
    uint16_t safeY = 0;
    uint16_t safeWidth = 0;
    uint16_t safeHeight = 0;
    // Texture images of the display surfaces (+0x54..+0x7C), used by the
    // post-processing and the frame copies.
    AglTextureImage* captureImage = nullptr;      // +0x54 copy of the finished frame (output size)
    AglTextureImage* depthImage = nullptr;        // +0x58 depth of the current layout
    AglTextureImage* colorImages[2] = {};         // +0x5C the two display buffers
    AglTextureImage* stereoCaptureImage = nullptr; // +0x64 one eye of the capture surface
    AglTextureImage* eyeDepthImages[2] = {};      // +0x68 left, right
    AglTextureImage* leftEyeImages[2] = {};       // +0x70 per display buffer
    AglTextureImage* rightEyeImages[2] = {};      // +0x78
    AglTextureImage* resolveImage = nullptr;      // +0x80 resolved frame while the back buffer resolves
};
AglVideoOutput& GetVideoOutput();

// The display views of the back buffer. On the console these are fields
// +0x40..+0x84 of the back buffer's render surface; only the back buffer
// has them, so the PC keeps them beside it. Every entry is a view of the
// back buffer's own surfaces (colour buffers 0/1 and depth) or of its
// multisampled surfaces.
struct AglBackBufferViews {
    AglSurface* monoColor[2] = {};      // +0x40 2D output size
    AglSurface* monoDepth = nullptr;    // +0x48
    AglSurface* msaaColor = nullptr;    // +0x4C multisampled rendering (AA modes above 1)
    AglSurface* msaaDepth = nullptr;    // +0x50
    AglSurface* resolveColor = nullptr; // +0x54 used while field_94 has its sign bit set
    AglSurface* resolveDepth = nullptr; // +0x58
    AglSurface* stereoColor[2] = {};    // +0x5C whole frame packed image
    AglSurface* leftColor[2] = {};      // +0x64
    AglSurface* rightColor[2] = {};     // +0x6C
    AglSurface* stereoDepth = nullptr;  // +0x74
    AglSurface* leftDepth = nullptr;    // +0x78
    AglSurface* rightDepth = nullptr;   // +0x7C
    AglSurface* stereoMsaaColor = nullptr;  // +0x80 one eye, multisampled
    AglSurface* stereoMsaaDepth = nullptr;  // +0x84
};
AglBackBufferViews& GetBackBufferViews();

// Render surface flag bits (AglRenderSurface::flags) of the back buffer.
constexpr uint32_t kSurfaceFlag_Display = 1u << 25;     // has display views (the back buffer)
constexpr uint32_t kSurfaceFlag_HasColor = 1u << 26;
constexpr uint32_t kSurfaceFlag_HasDepth = 1u << 27;
constexpr uint32_t kSurfaceColorCountShift = 28;          // bits 28..29: colour buffers
constexpr uint32_t kSurfaceDisplayIndexShift = 30;        // bits 30..31: buffer being drawn
constexpr uint32_t kSurfaceAAModeShift = 22;              // bits 22..24: antialiasing mode

// CreateBackBuffer flags.
enum AglBackBufferFlags : uint32_t {
    kBackBuffer_Display     = 0x01,
    kBackBuffer_NoSurfaces  = 0x02,   // create the record only
    kBackBuffer_DoubleColor = 0x04,   // two colour buffers (double buffered display)
    kBackBuffer_Color       = 0x08,
    kBackBuffer_Depth       = 0x10,
};

// Number of colour buffers, display buffer being drawn and AA mode of a
// render surface's flags.
uint32_t SurfaceColorCount(const AglRenderSurface& surface);
uint32_t SurfaceDisplayIndex(const AglRenderSurface& surface);
uint32_t SurfaceAAMode(const AglRenderSurface& surface);

// Picks the 2D and 3D video modes and fills the display settings (output
// size, safe area, refresh rate, aspect).
void SelectVideoMode();
// Creates the back buffer render surface (colour buffers of width x height,
// depth of depthWidth x depthHeight; 0 = the colour size) and makes it the
// back buffer. Does nothing when a back buffer exists.
void CreateBackBuffer(uint32_t width, uint32_t height, uint32_t flags, uint32_t depthWidth,
                      uint32_t depthHeight);
// Creates a view of '*source' sized width x height. 'rightEye' moves it to
// the right eye image of the frame packed layout.
AglSurface* CreateDisplayView(const AglSurface* source, uint16_t width, uint16_t height, bool rightEye);
// The frame packed views of the back buffer (only when the TV supports 3D).
void CreateStereoDisplayViews(AglRenderSurface* backBuffer);
// Creates the back buffer and all of its display views.
void CreateDisplaySurfaces();
// Releases the tile and z-cull regions of the back buffer surfaces.
void UnbindDisplayTiles();
// Switches the video output to 'resolution' and registers the display
// buffers of the current layout with the device. Returns false when the
// output cannot be configured.
bool ConfigureVideoOut(uint8_t resolution, bool unbindTiles, bool registerBuffers);
// Switches the output between 2D and frame packed 3D when the stereo
// setting changed (once per frame, after the flip).
void ApplyStereoOutputChange();
// Texture images of the display surfaces.
void CreateDisplayImages();
// Releases 'count' texture images (and the surfaces they own), last first.
void ReleaseTextureImages(AglTextureImage* images, int count);
// Explicit forms of the display images' static constructor / destructor.
void InitVideoStatics();
void ShutdownVideoStatics();
void CreateStereoDisplayImages(AglRenderSurface* backBuffer, AglSurface* captureSurface);
// Texture image of the colour buffer the frame is being drawn into (the
// eye being drawn in frame packed mode, the resolve image while resolving),
// and the depth surface of the layout being drawn.
AglTextureImage* GetFrameImage();
AglSurface* GetFrameDepth();
// The back buffer surfaces of the display buffer and eye being drawn.
void GetBackBufferTargets(AglSurface** color, AglSurface** depth);
void BindBackBufferTargets();
// Multisample anti-aliasing mode of a render surface (flags bits 22..24;
// 1 = one sample).
uint32_t SurfaceAntialias(const AglRenderSurface& surface);
// Resolves the multisampled back buffer ('mask': 1 colour, 2 depth) into
// its single sample copy.
void ResolveBackBuffer(uint32_t mask);
// After a resolve: marks a multisampled back buffer resolved and binds the
// back buffer targets again.
void FinishBackBufferResolve();
// Binds the targets of the surface the view being drawn renders to.
void BindViewTargets();

} // namespace agl
