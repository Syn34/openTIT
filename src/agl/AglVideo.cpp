// openTIT - Agl video output: mode selection, the display surfaces of the
// back buffer and their registration as display buffers.
#include "agl/AglVideo.h"

#include "agl/AglDisplay.h"
#include "agl/AglInit.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglRenderThread.h"
#include "agl/AglResources.h"
#include "agl/AglState.h"
#include "agl/AglTypes.h"
#include "agl/AglPostProcShaders.h"
#include "agl/gpu/Device.h"

#include "platform/Platform.h"

#include <algorithm>

namespace agl {

namespace {

AglVideoOutput g_videoOutput;
AglBackBufferViews g_backBufferViews;

// Reference values written by ConfigureVideoOut's GPU finish (0x00F67918).
uint32_t g_finishReference = 0;

// Texture images over the display surfaces (statics 0x01164188..0x01164770).
AglTextureImage g_captureImage;          // 0x01164770
AglTextureImage g_depthImage;            // 0x01164730
AglTextureImage g_colorImages[2];        // 0x01164188
AglTextureImage g_stereoCaptureImage;    // 0x011646E8
AglTextureImage g_eyeDepthImages[2];     // 0x011646A8, 0x01164668
AglTextureImage g_leftEyeImages[2];      // 0x011641F0
AglTextureImage g_rightEyeImages[2];     // 0x01164258
// A further array of five texture images right after the eye images; only its
// static constructor/destructor survive in the video unit (the code that fills
// it was not attributed yet), so the port keeps it as owned, released storage.
AglTextureImage g_extraImages[5];        // 0x011642C0
AglSurface* g_captureSurface = nullptr;      // 0x011647AC
AglSurface* g_captureView = nullptr;         // 0x011647B0
AglSurface* g_stereoCaptureView = nullptr;   // 0x011647A8

struct ResolutionSize {
    uint8_t id;
    uint16_t width;
    uint16_t height;
    const char* name;
};

const ResolutionSize kResolutions[] = {
    { kVideoRes_1080, 1920, 1080, "CELL_VIDEO_OUT_RESOLUTION_1080" },
    { kVideoRes_720, 1280, 720, "CELL_VIDEO_OUT_RESOLUTION_720" },
    { kVideoRes_480, 720, 480, "CELL_VIDEO_OUT_RESOLUTION_480" },
    { kVideoRes_576, 720, 576, "CELL_VIDEO_OUT_RESOLUTION_576" },
    { kVideoRes_720_3D_FramePacking, 1280, kStereoFramePackedHeight,
      "CELL_VIDEO_OUT_RESOLUTION_720_3D_FRAME_PACKING" },
};

const ResolutionSize* FindResolution(uint8_t id)
{
    for (const ResolutionSize& r : kResolutions) {
        if (r.id == id)
            return &r;
    }
    return nullptr;
}

// The PC "TV" is the window the device presents to: every 2D mode can be
// shown, frame packed 3D cannot.
bool IsResolutionAvailable(uint8_t id)
{
    return id != kVideoRes_720_3D_FramePacking && FindResolution(id) != nullptr;
}

// The mode the system is set to (cellVideoOutGetState on the console).
struct SystemVideoMode {
    uint8_t resolutionId = kVideoRes_720;
    uint8_t aspect = kVideoAspect_16_9;
    uint16_t refreshRates = 4;   // 60 Hz
};

void ReportAvailableMode(uint8_t id)
{
    const ResolutionSize* r = FindResolution(id);
    plat::Log(plat::LogLevel::Info, "Display mode %s with aspect ratio %s is available\n",
              r ? r->name : "?", "CELL_VIDEO_OUT_ASPECT_16_9");
}

// Output size, title safe area (5% margins) and aspect of the display
// settings follow the output surface.
void ApplyOutputSize(uint16_t width, uint16_t height)
{
    AglDisplaySettings& display = GetDisplaySettings();
    AglVideoOutput& out = g_videoOutput;
    display.width = width;
    display.height = height;
    out.safeX = uint16_t(width * 5 / 100);
    out.safeY = uint16_t(height * 5 / 100);
    out.safeWidth = uint16_t(width - 2 * out.safeX);
    out.safeHeight = uint16_t(height - 2 * out.safeY);
    display.widescreen = out.aspect != kVideoAspect_4_3;
}

float RefreshRateHz(uint16_t refreshRates)
{
    switch (refreshRates) {
    case 8: return 30.0f;
    case 4: return 60.0f;
    case 2: return 50.0f;
    default: return 59.94f;
    }
}

bool IsDrawingLeftEye()
{
    return GetStereoMode() == kAglStereo_Left;
}

bool ResolvesFrame(const AglRenderSurface& surface)
{
    return surface.field_94 < 0;
}

// The colour buffer 'index' and the depth of the layout being shown.
AglSurface* DisplayColor(const AglRenderSurface& backBuffer, uint32_t index)
{
    const AglBackBufferViews& views = g_backBufferViews;
    if (!(backBuffer.flags & kSurfaceFlag_Display))
        return index == 0 ? backBuffer.color : backBuffer.color2;
    const AglDisplaySettings& display = GetDisplaySettings();
    if (display.stereoAvailable && display.stereoOutput)
        return IsDrawingLeftEye() ? views.leftColor[index] : views.rightColor[index];
    return ResolvesFrame(backBuffer) ? views.resolveColor : views.monoColor[index];
}

AglSurface* DisplayDepth(const AglRenderSurface& backBuffer)
{
    const AglBackBufferViews& views = g_backBufferViews;
    if (!(backBuffer.flags & kSurfaceFlag_Display))
        return backBuffer.depth;
    const AglDisplaySettings& display = GetDisplaySettings();
    if (display.stereoAvailable && display.stereoOutput)
        return IsDrawingLeftEye() ? views.leftDepth : views.rightDepth;
    return ResolvesFrame(backBuffer) ? views.resolveDepth : views.monoDepth;
}

AglTextureImage* MakeImage(AglTextureImage& image, AglSurface* surface)
{
    if (!surface)
        return nullptr;
    TextureFromSurface(&image, surface);
    return &image;
}

void BindTiles(AglSurface* color0, AglSurface* color1, AglSurface* depth)
{
    if (color0)
        SurfaceBindTile(color0, false);
    if (color1)
        SurfaceBindTile(color1, false);
    if (depth) {
        SurfaceBindTile(depth, true);
        SurfaceBindZcull(depth);
    }
}

} // namespace

AglVideoOutput& GetVideoOutput()
{
    return g_videoOutput;
}

AglBackBufferViews& GetBackBufferViews()
{
    return g_backBufferViews;
}

uint32_t SurfaceColorCount(const AglRenderSurface& surface)
{
    return (surface.flags >> kSurfaceColorCountShift) & 3;
}

uint32_t SurfaceDisplayIndex(const AglRenderSurface& surface)
{
    return surface.flags >> kSurfaceDisplayIndexShift;
}

uint32_t SurfaceAAMode(const AglRenderSurface& surface)
{
    return (surface.flags >> kSurfaceAAModeShift) & 7;
}

// @func 0x0052FD2C SelectVideoMode
// Prefers frame packed 3D 720p (when the TV also reports its size), then
// 720p, then the mode the system is set to, then 480 (or 576 when only that
// is offered).
void SelectVideoMode()
{
    AglVideoOutput& out = g_videoOutput;
    AglDisplaySettings& display = GetDisplaySettings();
    out.resolution2D = kVideoRes_Undefined;
    out.resolution3D = kVideoRes_720_3D_FramePacking;

    uint8_t mode = kVideoRes_Undefined;
    if (IsResolutionAvailable(kVideoRes_720_3D_FramePacking)) {
        ReportAvailableMode(kVideoRes_720_3D_FramePacking);
        // NOTE: the console also needs the TV size (cellVideoOutGetScreenSize)
        // for the 3D set-up; a PC display with 3D support would supply it here.
        mode = kVideoRes_720;
        display.stereoAvailable = true;
    } else if (IsResolutionAvailable(kVideoRes_720)) {
        ReportAvailableMode(kVideoRes_720);
        mode = kVideoRes_720;
    } else {
        const SystemVideoMode system;
        out.resolutionId = system.resolutionId;
        out.aspect = system.aspect;
        out.refreshRates = system.refreshRates;
        mode = system.resolutionId;
        if (mode == kVideoRes_Undefined) {
            mode = kVideoRes_480;
            if (!IsResolutionAvailable(kVideoRes_480) && IsResolutionAvailable(kVideoRes_576))
                mode = kVideoRes_576;
        }
    }
    out.resolution2D = mode;

    const ResolutionSize* size2D = FindResolution(mode);
    out.width2D = size2D ? size2D->width : 1280;
    out.height2D = size2D ? size2D->height : 720;
    plat::Log(plat::LogLevel::Info, "2D Video mode configured as %ix%i\n", out.width2D, out.height2D);
    const ResolutionSize* size3D = FindResolution(out.resolution3D);
    out.width3D = size3D->width;
    out.height3D = size3D->height;
    plat::Log(plat::LogLevel::Info, "3D Video mode configured as %ix%i\n", out.width3D, out.height3D);

    out.resolutionId = mode;
    display.originX = 0;
    display.originY = 0;
    ApplyOutputSize(out.width2D, out.height2D);
    SetDisplayRefreshRate(RefreshRateHz(out.refreshRates));
    SetDisplayGamma(1.0f);
}

// @func 0x0051B228 CreateBackBuffer
void CreateBackBuffer(uint32_t width, uint32_t height, uint32_t flags, uint32_t depthWidth,
                      uint32_t depthHeight)
{
    if (GetBackBuffer())
        return;
    EnsureRenderSurfacePool();
    if (depthWidth == 0)
        depthWidth = width;
    if (depthHeight == 0)
        depthHeight = height;

    AglRenderSurface* backBuffer = AglRenderSurface::Create();
    SetBackBuffer(backBuffer);

    const uint32_t colorCount = (flags & kBackBuffer_DoubleColor) ? 2 : 1;
    uint32_t surfaceFlags = backBuffer->flags & ~((3u << kSurfaceDisplayIndexShift) | (3u << kSurfaceColorCountShift) |
                                                  kSurfaceFlag_HasDepth | kSurfaceFlag_HasColor | kSurfaceFlag_Display);
    surfaceFlags |= colorCount << kSurfaceColorCountShift;
    if (flags & kBackBuffer_Depth)
        surfaceFlags |= kSurfaceFlag_HasDepth;
    if (flags & kBackBuffer_Color)
        surfaceFlags |= kSurfaceFlag_HasColor;
    if (flags & kBackBuffer_Display)
        surfaceFlags |= kSurfaceFlag_Display;
    backBuffer->flags = surfaceFlags;
    backBuffer->width = width;
    backBuffer->height = height;

    if (flags & kBackBuffer_Display) {
        const bool allocate = !(flags & kBackBuffer_NoSurfaces);
        if ((surfaceFlags & kSurfaceFlag_HasDepth) && allocate)
            backBuffer->depth = SurfaceCreateDepth(depthWidth, depthHeight, kAglFmt_D24S8, kAglAA_None);
        if ((surfaceFlags & kSurfaceFlag_HasColor) && allocate) {
            for (uint32_t i = 0; i < colorCount; ++i) {
                AglSurface* surface = SurfaceCreate(width, height, kAglFmt_LinA8R8G8B8, kAglAA_None,
                                                    gpu::MemoryLocation::Local);
                (i == 0 ? backBuffer->color : backBuffer->color2) = surface;
            }
        }
    }
    backBuffer->clearMask = (surfaceFlags & kSurfaceFlag_HasDepth) ? uint32_t(gpu::kClear_All)
                                                                  : uint32_t(gpu::kClear_Color);
}

// @func 0x005304D4 CreateDisplayView
// The view shares the source's memory and gets the pitch of its own size.
AglSurface* CreateDisplayView(const AglSurface* source, uint16_t width, uint16_t height, bool rightEye)
{
    if (!source)
        return nullptr;
    AglSurface* view = SurfaceCreateView(source, source->width, source->height, 0);
    const bool tiled = source->tileIndex >= 0;
    uint32_t pitch = 0;
    SurfaceComputeSize(width, height, source->format, source->antialias, tiled, &pitch);
    view->pitch = pitch;
    view->width = width;
    view->height = height;
    if (rightEye) {
        view->pitchOffset += pitch * kStereoRightEyeViewRow;
        view->y = kStereoRightEyeYOffset;
    }
    return view;
}

// @func 0x0053074C CreateStereoDisplayViews
// Each colour buffer becomes a frame packed image with a view per eye; the
// single depth buffer covers one eye plus the right eye's row offset and is
// shared by both eyes.
void CreateStereoDisplayViews(AglRenderSurface* backBuffer)
{
    if (!GetDisplaySettings().stereoAvailable)
        return;
    const AglVideoOutput& out = g_videoOutput;
    AglBackBufferViews& views = g_backBufferViews;
    const uint16_t width = out.width3D;

    views.stereoColor[0] = CreateDisplayView(backBuffer->color, width, out.height3D, false);
    views.stereoColor[1] = CreateDisplayView(backBuffer->color2, width, out.height3D, false);
    for (int i = 0; i < 2; ++i)
        views.leftColor[i] = CreateDisplayView(views.stereoColor[i], width, kStereoEyeHeight, false);
    for (int i = 0; i < 2; ++i)
        views.rightColor[i] = CreateDisplayView(views.stereoColor[i], width, kStereoEyeHeight, true);

    const uint16_t rightEyeY = views.rightColor[0] ? views.rightColor[0]->y : 0;
    const uint16_t depthRows = views.rightColor[0] ? uint16_t(views.rightColor[0]->height + rightEyeY) : kStereoEyeHeight;
    views.stereoDepth = CreateDisplayView(backBuffer->depth, width, depthRows, false);
    views.leftDepth = CreateDisplayView(views.stereoDepth, width, kStereoEyeHeight, false);
    views.rightDepth = CreateDisplayView(views.stereoDepth, width, kStereoEyeHeight, false);
    if (views.rightDepth)
        views.rightDepth->y = rightEyeY;

    if (SurfaceAAMode(*backBuffer) > 1) {
        views.stereoMsaaColor = CreateDisplayView(views.msaaColor, width, kStereoEyeHeight, false);
        views.stereoMsaaDepth = CreateDisplayView(views.msaaDepth, width, kStereoEyeHeight, false);
    }
}

// @func 0x00531084 CreateDisplaySurfaces
// One back buffer serves every layout: colour buffers of the frame packed
// size, depth large enough for the 2D output or one eye.
void CreateDisplaySurfaces()
{
    const AglVideoOutput& out = g_videoOutput;
    const uint16_t depthWidth = std::max(out.width2D, out.eyeWidth);
    const uint16_t depthHeight = std::max(out.height2D, out.eyeHeight);
    CreateBackBuffer(out.width3D, out.height3D,
                     kBackBuffer_Display | kBackBuffer_DoubleColor | kBackBuffer_Color | kBackBuffer_Depth,
                     depthWidth, depthHeight);

    AglRenderSurface* backBuffer = GetBackBuffer();
    const AglDisplaySettings& display = GetDisplaySettings();
    backBuffer->width = display.width;
    backBuffer->height = display.height;

    AglBackBufferViews& views = g_backBufferViews;
    views.monoColor[0] = CreateDisplayView(backBuffer->color, out.width2D, out.height2D, false);
    views.monoColor[1] = CreateDisplayView(backBuffer->color2, out.width2D, out.height2D, false);
    views.monoDepth = CreateDisplayView(backBuffer->depth, out.width2D, out.height2D, false);
    CreateStereoDisplayViews(backBuffer);
}

// @func 0x005311D8 UnbindDisplayTiles
// NOTE: the console releases the tile regions of the back buffer surfaces
// (and the z-cull region of its depth buffers, plus the multisampled pair in
// AA modes above 1) before the output changes layout. Tile and z-cull
// regions are bookkeeping only on PC and are simply rebound afterwards.
void UnbindDisplayTiles()
{
}

namespace {
// Tile (and z-cull) regions of the display surfaces of one output layout.
void BindLayoutTiles(const AglRenderSurface& backBuffer, bool framePacked)
{
    AglBackBufferViews& views = g_backBufferViews;
    if (framePacked) {
        BindTiles(views.stereoColor[0], views.stereoColor[1], views.stereoDepth);
        if (SurfaceAAMode(backBuffer) > 1)
            BindTiles(views.stereoMsaaColor, nullptr, views.stereoMsaaDepth);
    } else {
        BindTiles(views.monoColor[0], views.monoColor[1], views.monoDepth);
        if (SurfaceAAMode(backBuffer) > 1)
            BindTiles(views.msaaColor, nullptr, views.msaaDepth);
    }
}

uint32_t g_tileRebindCountdown = 0;   // 0x00F671E0
} // namespace

// @func 0x005312E4 ConfigureVideoOut
bool ConfigureVideoOut(uint8_t resolution, bool unbindTiles, bool registerBuffers)
{
    AglRenderSurface* backBuffer = GetBackBuffer();
    if (!backBuffer)
        return false;
    const AglDisplaySettings& display = GetDisplaySettings();
    AglBackBufferViews& views = g_backBufferViews;
    const bool framePacked = display.stereoAvailable && display.stereoOutput;

    // The surface whose size the output takes: one eye in frame packed
    // mode, the 2D view (or the resolve surface) otherwise.
    const AglSurface* output = DisplayColor(*backBuffer, 0);

    // Nothing may still be drawing into the buffers being reconfigured.
    gpu::CommandList& cmd = Cmd();
    cmd.WaitFlip();
    gpu::Finish(cmd, g_finishReference++);
    // NOTE: the console now switches the video output to 'resolution' with
    // the output surface's pitch and fails when the TV refuses; the PC
    // window takes the size of whatever is flipped to it.
    (void)resolution;

    if (unbindTiles)
        UnbindDisplayTiles();
    if (registerBuffers)
        BindLayoutTiles(*backBuffer, framePacked);

    gpu::Device* device = gpu::GetDevice();
    if (device) {
        device->SetFlipMode(gpu::FlipMode::VSync);
        AglSurface* const* buffers = framePacked ? views.stereoColor : views.monoColor;
        for (uint8_t id = 0; id < 2; ++id) {
            const AglSurface* surface = buffers[id];
            if (!surface)
                continue;
            gpu::DisplayBuffer buffer;
            buffer.memory = surface->Ptr();
            buffer.pitch = surface->pitch;
            buffer.width = surface->width;
            buffer.height = surface->height;
            device->SetDisplayBuffer(id, buffer);
        }
    }

    if (output && (display.width != output->width || display.height != output->height)) {
        backBuffer->width = output->width;
        backBuffer->height = output->height;
        ApplyOutputSize(output->width, output->height);
    }
    backBuffer->field_89 = 1;
    return true;
}

// @func 0x005333CC CreateDisplayImages
// A capture surface of the output size (frame copies and the post-process
// read it), and texture images of the depth and colour buffers of the
// layout being shown.
void CreateDisplayImages()
{
    AglVideoOutput& out = g_videoOutput;
    const AglDisplaySettings& display = GetDisplaySettings();
    AglRenderSurface* backBuffer = GetBackBuffer();

    g_captureSurface = SurfaceCreate(display.width, display.height, kAglFmt_LinA8R8G8B8, kAglAA_None,
                                     gpu::MemoryLocation::Local);
    g_captureView = SurfaceCreateView(g_captureSurface, display.width, display.height, 0);
    out.captureImage = MakeImage(g_captureImage, g_captureView);
    if (!backBuffer)
        return;

    out.depthImage = MakeImage(g_depthImage, DisplayDepth(*backBuffer));
    for (uint32_t i = 0; i < 2; ++i)
        out.colorImages[i] = MakeImage(g_colorImages[i], DisplayColor(*backBuffer, i));
    CreateStereoDisplayImages(backBuffer, g_captureView);

    SetDisplayImages(out.captureImage, out.stereoCaptureImage);
    SetDepthImages(out.depthImage, out.eyeDepthImages[0], out.eyeDepthImages[1], nullptr);
}

// @func 0x007881DC ReleaseTextureImage
// One image (the AglTextureImage destructor): an image that owns its surface
// gives it back, then the image memory is freed.
void ReleaseTextureImage(AglTextureImage& image)
{
    if (!image.isView && image.surface)
        SurfaceRelease(&image.surface);
    image.surface = nullptr;
    MemBlockFree(&image.mem);
}

// Releases an array of texture images, last first: an image that owns its
// surface gives the surface (tile and memory) back, then the image memory is
// freed. The console emitted one copy per static image array as its static
// destructor.
// @func 0x0054DB44 ReleaseTextureImages (g_colorImages)
// @func 0x0054DD38 ReleaseTextureImages (g_leftEyeImages)
// @func 0x0054DF2C ReleaseTextureImages (g_rightEyeImages)
// @func 0x0054E120 ReleaseTextureImages (g_extraImages)
void ReleaseTextureImages(AglTextureImage* images, int count)
{
    for (int i = count - 1; i >= 0; --i)
        ReleaseTextureImage(images[i]);
}

// @func 0x0054E7D8 InitVideoStatics
// Explicit form of the static constructor that sets up the display images.
// NOTE: the console's block is merged with other units' statics (render state
// shadow 0x010F10A0, shader program maps 0x010F1350/0x010F1368, the thermal
// post-process object 0x011640F0); the port constructs those as C++ objects.
void InitVideoStatics()
{
    for (AglTextureImage* image : { &g_captureImage, &g_depthImage, &g_stereoCaptureImage })
        *image = AglTextureImage();
    for (int i = 0; i < 2; ++i) {
        g_colorImages[i] = AglTextureImage();
        g_eyeDepthImages[i] = AglTextureImage();
        g_leftEyeImages[i] = AglTextureImage();
        g_rightEyeImages[i] = AglTextureImage();
    }
    for (AglTextureImage& image : g_extraImages)
        image = AglTextureImage();
    g_captureSurface = g_captureView = g_stereoCaptureView = nullptr;
}

// @func 0x0054E30C ShutdownVideoStatics
// Explicit form of the matching static destructor: releases the display image
// arrays and the capture surface.
void ShutdownVideoStatics()
{
    ReleaseTextureImages(g_extraImages, 5);
    ReleaseTextureImages(g_rightEyeImages, 2);
    ReleaseTextureImages(g_leftEyeImages, 2);
    ReleaseTextureImages(g_eyeDepthImages, 2);
    ReleaseTextureImages(&g_stereoCaptureImage, 1);
    ReleaseTextureImages(g_colorImages, 2);
    ReleaseTextureImages(&g_depthImage, 1);
    ReleaseTextureImages(&g_captureImage, 1);
    SurfaceRelease(&g_stereoCaptureView);
    SurfaceRelease(&g_captureView);
    SurfaceRelease(&g_captureSurface);
    g_videoOutput.captureImage = nullptr;
    g_videoOutput.depthImage = nullptr;
    g_videoOutput.stereoCaptureImage = nullptr;
    for (int i = 0; i < 2; ++i) {
        g_videoOutput.colorImages[i] = nullptr;
        g_videoOutput.eyeDepthImages[i] = nullptr;
        g_videoOutput.leftEyeImages[i] = nullptr;
        g_videoOutput.rightEyeImages[i] = nullptr;
    }
}

// @func 0x00533054 CreateStereoDisplayImages
void CreateStereoDisplayImages(AglRenderSurface* backBuffer, AglSurface* captureSurface)
{
    if (!GetDisplaySettings().stereoAvailable)
        return;
    AglVideoOutput& out = g_videoOutput;
    const AglBackBufferViews& views = g_backBufferViews;

    g_stereoCaptureView = SurfaceCreateView(captureSurface, out.width3D, kStereoEyeHeight, 0);
    out.stereoCaptureImage = MakeImage(g_stereoCaptureImage, g_stereoCaptureView);
    out.eyeDepthImages[0] = MakeImage(g_eyeDepthImages[0], views.leftDepth);
    out.eyeDepthImages[1] = MakeImage(g_eyeDepthImages[1], views.rightDepth);
    for (int i = 0; i < 2; ++i) {
        out.leftEyeImages[i] = MakeImage(g_leftEyeImages[i], views.leftColor[i]);
        out.rightEyeImages[i] = MakeImage(g_rightEyeImages[i], views.rightColor[i]);
    }
    (void)backBuffer;
}

AglTextureImage* GetFrameImage()
{
    const AglRenderSurface* backBuffer = GetBackBuffer();
    if (!backBuffer)
        return nullptr;
    const AglVideoOutput& out = g_videoOutput;
    if (ResolvesFrame(*backBuffer))
        return out.resolveImage;
    const uint32_t index = SurfaceDisplayIndex(*backBuffer) & 1;
    if (GetDisplaySettings().stereoOutput)
        return IsDrawingLeftEye() ? out.leftEyeImages[index] : out.rightEyeImages[index];
    return out.colorImages[index];
}

AglSurface* GetFrameDepth()
{
    const AglRenderSurface* backBuffer = GetBackBuffer();
    return backBuffer ? DisplayDepth(*backBuffer) : nullptr;
}

// @func 0x005356F4 GetBackBufferTargets
void GetBackBufferTargets(AglSurface** color, AglSurface** depth)
{
    const AglRenderSurface* backBuffer = GetBackBuffer();
    if (!backBuffer) {
        *color = nullptr;
        *depth = nullptr;
        return;
    }
    *color = DisplayColor(*backBuffer, SurfaceDisplayIndex(*backBuffer));
    *depth = DisplayDepth(*backBuffer);
}

// @func 0x00513038 BindViewTargets
// Binds the colour buffer and depth of the surface the view being drawn
// renders to (the back buffer's display views for the back buffer).
void BindViewTargets()
{
    const AglRenderTarget* view = GetRenderingTarget();
    const AglRenderSurface* surface = view ? view->surface : nullptr;
    if (!surface)
        return;
    if (surface == GetBackBuffer()) {
        BindBackBufferTargets();
        return;
    }
    SetRenderTargets(DisplayDepth(*surface), DisplayColor(*surface, SurfaceDisplayIndex(*surface)), 0);
}

// @func 0x0053585C BindBackBufferTargets
void BindBackBufferTargets()
{
    AglSurface* color = nullptr;
    AglSurface* depth = nullptr;
    GetBackBufferTargets(&color, &depth);
    SetRenderTargets(depth, color, 0);
}

uint32_t SurfaceAntialias(const AglRenderSurface& surface)
{
    return (surface.flags >> 22) & 7;
}

namespace {

// Sample offsets of the resolve programs (vertex constant 1): the 2x
// patterns sample left/right of the pixel centre, the 4x patterns rely on
// the doubled texture size and only nudge w.
constexpr float kResolveOffsets2x[4] = { 1.0e-4f, 0.0f, -1.0e-4f, 0.0f };
constexpr float kResolveOffsets4x[4] = { 0.0f, 0.0f, 0.0f, -1.0e-4f };

// The back buffer's multisampled surfaces (the per-eye ones in stereo).
const AglSurface* MsaaColorSurface()
{
    const AglBackBufferViews& views = GetBackBufferViews();
    return IsStereoEnabled() ? views.stereoMsaaColor : views.msaaColor;
}
const AglSurface* MsaaDepthSurface()
{
    const AglBackBufferViews& views = GetBackBufferViews();
    return IsStereoEnabled() ? views.stereoMsaaDepth : views.msaaDepth;
}

// A multisampled surface read as a linear texture holding every sample:
// 2x doubles the width, 4x doubles both dimensions.
gpu::TextureDesc SampleTexture(const AglSurface& surface, gpu::TextureFormat format, uint32_t antialias)
{
    gpu::TextureDesc desc;
    desc.format = static_cast<uint8_t>(static_cast<uint8_t>(format) | gpu::kTexFmt_Linear);
    desc.mipmaps = 1;
    desc.width = static_cast<uint16_t>(surface.width * 2);
    desc.height = antialias == 2 ? surface.height : static_cast<uint16_t>(surface.height * 2);
    desc.pitch = surface.pitch;
    desc.memory = surface.Ptr();
    return desc;
}

// Point sampled, clamped binding of a sample texture to 'unit'. The state
// shadow's texture of the unit is forgotten (it no longer matches).
void BindSampleTexture(uint8_t unit, const gpu::TextureDesc& desc)
{
    gpu::CommandList& cmd = Cmd();
    cmd.SetTextureFilter(unit, 0, gpu::TextureMinFilter::Nearest, gpu::TextureMagFilter::Nearest, 1);
    cmd.SetTextureControl(unit, true, 0, 0, 0);
    cmd.SetTextureAddress(unit, gpu::TextureWrap::ClampToEdge, gpu::TextureWrap::ClampToEdge,
                          gpu::TextureWrap::ClampToEdge, 0, 0, 0);
    cmd.SetTexture(unit, desc);
    GetRenderState().textures[unit] = nullptr;
}

} // namespace

// @func 0x00534F80 BindResolvePrograms
// Picks the resolve programs for the back buffer's sample count: 'mask' 3
// resolves colour (and depth), bit 1 alone resolves depth only; otherwise
// the bound programs stay. The sample offsets go to vertex constant 1.
void BindResolvePrograms(const AglRenderSurface& backBuffer, uint32_t mask)
{
    const AglPassShaders& shaders = GetPassShaders();
    const bool twoSamples = SurfaceAntialias(backBuffer) == 2;
    if ((mask & 3) == 3)
        BindPassPrograms(twoSamples ? shaders.resolve2x : shaders.resolve4x);
    else if (mask & 2)
        BindPassPrograms(twoSamples ? shaders.resolveDepth2x : shaders.resolveDepth4x);
    Cmd().SetVertexProgramConstants(1, 4, twoSamples ? kResolveOffsets2x : kResolveOffsets4x);
}

// @func 0x00534BAC BindResolveColorSamples
void BindResolveColorSamples(const AglRenderSurface& backBuffer, uint8_t unit)
{
    if (const AglSurface* color = MsaaColorSurface())
        BindSampleTexture(unit, SampleTexture(*color, gpu::TextureFormat::A8R8G8B8, SurfaceAntialias(backBuffer)));
}

// @func 0x00534DB4 BindResolveDepthSamples
void BindResolveDepthSamples(const AglRenderSurface& backBuffer, uint8_t unit)
{
    if (const AglSurface* depth = MsaaDepthSurface())
        BindSampleTexture(unit, SampleTexture(*depth, gpu::TextureFormat::D8R8G8B8, SurfaceAntialias(backBuffer)));
}

// @func 0x005358A8 ResolveBackBuffer
// Averages the samples of a multisampled back buffer into the resolve
// surfaces with a full screen pass: colour samples on unit 0, depth samples
// (read as colour) on unit 1, the depth written through the program when
// depth is enabled. The pass drives the GPU behind the state shadow, so the
// shadow is reset afterwards.
void ResolveBackBuffer(uint32_t mask)
{
    AglRenderSurface* backBuffer = GetBackBuffer();
    if (!backBuffer || SurfaceAntialias(*backBuffer) <= 1 || !backBuffer->field_89 || backBuffer->field_8A)
        return;

    LoadResolveShaders();
    gpu::CommandList& cmd = Cmd();
    cmd.SetAntiAliasingControl(false, false, false, 0xFFFF);

    AglSurface* color = nullptr;
    AglSurface* depth = nullptr;
    GetBackBufferTargets(&color, &depth);
    SetRenderTargets(depth, color, 0);

    BindResolvePrograms(*backBuffer, mask);
    Begin2DPass(true, 0);
    BindResolveColorSamples(*backBuffer, 0);
    BindResolveDepthSamples(*backBuffer, 1);

    const bool depthEnabled = GetRenderState().depthEnabled;
    cmd.SetDepthTestEnable(false);
    cmd.SetAlphaTestEnable(false);
    cmd.SetDepthMask(depthEnabled);
    cmd.SetDepthTestEnable(depthEnabled);
    cmd.SetDepthFunc(gpu::CompareFunc::Always);
    cmd.SetStencilTestEnable(false);
    cmd.SetCullFaceEnable(false);
    CommitDrawState();

    SetDefault3DState();
    cmd.SetDepthTestEnable(depthEnabled);
    cmd.SetDepthFunc(gpu::CompareFunc::LEqual);
    InvalidateRenderState();
}

// @func 0x00535C84 FinishBackBufferResolve
void FinishBackBufferResolve()
{
    if (AglRenderSurface* backBuffer = GetBackBuffer()) {
        if (SurfaceAntialias(*backBuffer) > 1)
            backBuffer->field_88 = 1;
    }
    BindBackBufferTargets();
}

// @func 0x00535D28 ApplyStereoOutputChange
// Frame end (after pacing): switches the output between 2D and frame packed
// 3D when the stereo setting no longer matches it. The output is
// reconfigured for the new layout (tiles released); the layout's tile
// regions are bound again a frame later. If the switch fails, the setting
// goes back to the current layout.
// NOTE: the console first waits for the queued flip (reporting GPU
// stalls), flips, finishes the GPU and polls the video output until it is
// ready (giving up after 240 tries, which also cancels the switch);
// ConfigureVideoOut does the PC's waiting.
void ApplyStereoOutputChange()
{
    AglDisplaySettings& display = GetDisplaySettings();
    if (!display.stereoAvailable)
        return;
    if (IsStereoEnabled() == display.stereoOutput) {
        if (g_tileRebindCountdown != 0 && --g_tileRebindCountdown == 0)
            if (AglRenderSurface* backBuffer = GetBackBuffer())
                BindLayoutTiles(*backBuffer, display.stereoOutput);
        return;
    }
    display.stereoOutput = IsStereoEnabled();
    const AglVideoOutput& out = GetVideoOutput();
    const uint8_t resolution = display.stereoOutput ? out.resolution3D : out.resolution2D;
    if (!ConfigureVideoOut(resolution, true, false)) {
        display.stereoOutput = !display.stereoOutput;
        SetStereoEnabled(display.stereoOutput);
        return;
    }
    g_tileRebindCountdown = 1;
}

} // namespace agl
