// openTIT - Agl start-up: the graphics layer's part of SystemInit (flag 4).
#include "agl/AglInit.h"
#include "agl/AglColors.h"
#include "agl/AglSceneDraw.h"
#include "agl/AglRenderQueue.h"

#include "agl/AglDeferred.h"
#include "agl/AglDisplay.h"
#include "agl/AglDrawBucket.h"
#include "agl/AglState.h"
#include "agl/gpu/CommandList.h"
#include "agl/AglDrawList.h"
#include "agl/AglOcclusion.h"
#include "agl/AglParticleProps.h"
#include "agl/AglOutline.h"
#include "agl/AglPostProc.h"
#include "agl/AglPostProcShaders.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglRenderThread.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "agl/AglStandInPrograms.h"
#include "agl/AglStencilShadow.h"
#include "agl/AglTexture.h"
#include "agl/AglVideo.h"
#include "ape/sys/ApeNameBook.h"
#include "agl/gpu/Device.h"

#include "ape/core/ApeSystem.h"
#include "ape/file/ZipArchive.h"
#include "ape/sys/ApeIff.h"
#include "ape/sys/ApePlatform.h"
#include "platform/Platform.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeWorldHooks.h"

#include <algorithm>
#include <atomic>
#include <cstdio>

namespace agl {

namespace {

using ape::iff::MakeId;
using ape::iff::RegisterChunkHandler;

AglPoolSizes g_poolSizes;

const AglTextureImage* g_displayImages[2] = {};   // 0x010F0E74, 0x010F0E84
AglTexture* g_displayTextures[2] = {};            // 0x00F67500, 0x00F67504
// Eye depth images: mono (0x010F0E78), left and right eye of frame packed
// output (0x010F0E88, 0x010F0E8C) and the one used while the back buffer
// is flagged (0x010F0EA4).
const AglTextureImage* g_depthImages[4] = {};

AglParticleGeometry* g_particleGeometry = nullptr;   // 0x010DDBBC
// Cleared when the particle system starts (0x010DDC00, written with an
// atomic store). NOTE: probably the particle job's completion counter.
std::atomic<uint32_t> g_particleJobCounter{0};

// GPU memory budgets: the RSX video memory left to the game and the default
// size of the GPU-visible main memory heap (engine config +0x1D0).
constexpr size_t kVideoMemorySize = 0x0F900000;
constexpr int32_t kMappedHeapSize = 0x01000000;

constexpr const char* kDefaultShaderArchive = "System\\Shaders.Zip";
constexpr const char* kShaderMountPrefix = "System\\Shaders\\";

// Engine configuration sizes: 0 selects the default, negative values none.
int32_t ConfiguredSize(int32_t value, int32_t fallback)
{
    if (value == 0)
        return fallback;
    return value > 0 ? value : 0;
}

// Particle quads: position, texture coordinate and colour (0x00F66EEC).
const AglVertexStream kParticleStreams[] = {
    { 0, static_cast<uint8_t>(gpu::VertexAttribType::Float), 3, 0, 0, false },
    { 8, static_cast<uint8_t>(gpu::VertexAttribType::Float), 2, 16, 0, false },
    { 3, static_cast<uint8_t>(gpu::VertexAttribType::UByteNorm), 4, 12, 0, false },
    { 0, 0, 0, 0, 0, false },
};
constexpr uint32_t kParticleStride = 24;

// @func 0x0054A490 ShadowEdgeChunkHandler
// "MEDG": the geometry segments of the submesh being loaded (its
// platformData): header, section counts, the CPU sections (read as one
// block and split at 16-byte aligned boundaries) and an optional GPU side
// block per segment.
int ShadowEdgeChunkHandler(ape::iff::IffReader* reader, void* arg)
{
    auto* mesh = static_cast<AglSubMesh*>(arg);
    uint32_t count = 0;
    reader->ReadU32(&count);
    delete static_cast<AglMeshEdgeSet*>(mesh->platformData);
    auto* set = new AglMeshEdgeSet;
    mesh->platformData = set;
    // A segment takes 56 bytes at least.
    count = std::min(count, reader->GetChunkRemaining() / 56);
    set->records.resize(count);

    const auto align16 = [](uint32_t size) { return (size + 15u) & ~15u; };
    for (AglMeshEdgeRecord& record : set->records) {
        // Counts at +0x14, +0x16 and +0x20..+0x36.
        reader->ReadU16(&record.counts[0]);
        reader->ReadU16(&record.counts[1]);
        for (int i = 6; i < 18; ++i)
            reader->ReadU16(&record.counts[i]);
        uint32_t gpuSize = 0;
        reader->ReadU32(&gpuSize);
        reader->ReadU32(&record.field_3C);
        reader->ReadU32(&record.field_40);
        reader->Read(record.header, sizeof(record.header));

        const uint16_t* c = record.counts;
        const uint32_t size0 = align16(uint32_t(c[0]) + c[1]);
        const uint32_t size1 = align16(uint32_t(c[6]) + c[7] + c[8]);
        const uint32_t size2 = align16(uint32_t(c[9]) + c[10] + c[11]);
        const uint32_t size3 = uint32_t(c[16]) + c[17];
        record.data.resize(size0 + size1 + size2 + size3);
        if (!record.data.empty())
            reader->Read(record.data.data(), uint32_t(record.data.size()));
        record.sectionOffset[0] = 0;
        record.sectionOffset[1] = size0;
        record.sectionOffset[2] = size0 + size1;
        record.sectionOffset[3] = size0 + size1 + size2;

        gpuSize = std::min(gpuSize, reader->GetChunkRemaining());
        if (gpuSize != 0) {
            record.gpuData.resize(gpuSize);
            reader->Read(record.gpuData.data(), gpuSize);
        }
    }
    return 1;
}

// The world module reaches meshes (topologies) through its render hooks.
// PC only: the console world code calls these functions directly.
ape::world::AglMesh* ToMesh(AglTopology* topology)
{
    return reinterpret_cast<ape::world::AglMesh*>(topology);
}
AglTopology* ToTopology(ape::world::AglMesh* mesh)
{
    return reinterpret_cast<AglTopology*>(mesh);
}

void InstallWorldRenderHooks()
{
    ape::world::ApeWorldRenderHooks& hooks = ape::world::g_worldRenderHooks;
    hooks.findMesh = [](uint32_t nameHash) {
        AglTopology* mesh = FindTopology(nameHash);
        if (!mesh && nameHash != 0)
            ape::ReportNotLoaded("mesh", nameHash);
        return ToMesh(mesh);
    };
    hooks.getDefaultMesh = []() { return ToMesh(GetDefaultMesh()); };
    hooks.createLightLink = []() { return reinterpret_cast<ape::world::AglLightLink*>(CreateLight()); };
    hooks.freeLightLink = [](ape::world::AglLightLink* link) { FreeLight(reinterpret_cast<AglLight*>(link)); };
    hooks.setMeshOwnerName = [](ape::world::AglMesh* mesh, const char* name) { ToTopology(mesh)->SetName(name); };
    hooks.releaseMesh = [](ape::world::AglMesh* mesh) { ToTopology(mesh)->Release(); };
    hooks.enableMeshShadows = [](ape::world::AglMesh* mesh) { ToTopology(mesh)->SetFlags(true, false, false); };
    hooks.drawMesh = [](ape::world::AglMesh* mesh, void* drawParams) {
        QueueMeshDraw(ToTopology(mesh), *static_cast<AglDrawParams*>(drawParams));
    };
    hooks.getMeshPartCount = [](ape::world::AglMesh* mesh) { return ToTopology(mesh)->meshCount; };
    hooks.getMeshPartMaterialFlags = [](ape::world::AglMesh* mesh, int part) {
        const AglMaterial* material = ToTopology(mesh)->meshes[part].material;
        return material ? material->flags : uint8_t(0);
    };
    hooks.releaseParticleDef = [](void* particleDef) { static_cast<AglEmitProperties*>(particleDef)->Release(); };
    // World objects outlive the frame the render thread is still drawing.
    ape::world::g_deferredDestroy = &ScheduleDestroy;
}

} // namespace

const AglPoolSizes& GetPoolSizes()
{
    return g_poolSizes;
}

AglParticleGeometry* GetParticleGeometry()
{
    return g_particleGeometry;
}

// @func 0x0050FE10 FlipParticleGeometry
void FlipParticleGeometry()
{
    AglParticleGeometry* geometry = g_particleGeometry;
    if (!geometry)
        return;
    geometry->frame = (geometry->frame + 1) & 1;
    geometry->vertexBase = static_cast<uint8_t*>(geometry->vertices[geometry->frame].data);
    geometry->indexBase = static_cast<uint16_t*>(geometry->indices[geometry->frame].data);
    geometry->vertexCursor = geometry->vertexBase;
    geometry->indexCursor = geometry->indexBase;
    geometry->vertexEnd = geometry->vertexBase + geometry->vertexBytes;
    geometry->indexEnd = geometry->indexBase + geometry->indexBytes / sizeof(uint16_t);
}

// @func 0x00510554 CloseParticleGeometry
void CloseParticleGeometry()
{
    AglParticleGeometry* geometry = g_particleGeometry;
    if (!geometry)
        return;
    const uint32_t freeVertexBytes = uint32_t(geometry->vertexEnd - geometry->vertexCursor);
    const uint32_t freeIndexBytes = uint32_t(geometry->indexEnd - geometry->indexCursor) * sizeof(uint16_t);
    geometry->minFreeVertexBytes = std::min(geometry->minFreeVertexBytes, freeVertexBytes);
    geometry->minFreeIndexBytes = std::min(geometry->minFreeIndexBytes, freeIndexBytes);
    geometry->vertexEnd = nullptr;
    geometry->indexEnd = nullptr;
    geometry->vertexCursor = nullptr;
    geometry->vertexBase = nullptr;
    geometry->indexCursor = nullptr;
    geometry->indexBase = nullptr;
}

void SetDisplayImages(const AglTextureImage* mono, const AglTextureImage* stereo)
{
    g_displayImages[0] = mono;
    g_displayImages[1] = stereo;
}

// @func 0x00536D28 GetDisplayImage
const AglTextureImage* GetDisplayImage()
{
    return g_displayImages[GetDisplaySettings().stereoOutput ? 1 : 0];
}

void SetDepthImages(const AglTextureImage* mono, const AglTextureImage* left,
                    const AglTextureImage* right, const AglTextureImage* flagged)
{
    g_depthImages[0] = mono;
    g_depthImages[1] = left;
    g_depthImages[2] = right;
    g_depthImages[3] = flagged;
}

// @func 0x00537BB8 GetEyeDepthImage
const AglTextureImage* GetEyeDepthImage()
{
    const AglRenderSurface* backBuffer = GetBackBuffer();
    if (backBuffer && backBuffer->field_94 < 0)
        return g_depthImages[3];
    if (!GetDisplaySettings().stereoOutput)
        return g_depthImages[0];
    return GetStereoMode() == kAglStereo_Left ? g_depthImages[1] : g_depthImages[2];
}

AglTexture* GetDisplayTexture(bool stereo)
{
    return g_displayTextures[stereo ? 1 : 0];
}

// @func 0x00537CB8 GetFrameColorSurface
// NOTE: the console picks the surface from its display record (0x010F0E20):
// the flagged back buffer's own surface, else the current display buffer of
// the output mode; the port's equivalent is the bound colour target.
const AglSurface* GetFrameColorSurface()
{
    return GetRenderState().colorTargets[0];
}

// @func 0x00536C3C CopySurfaceRect
void CopySurfaceRect(const AglTextureImage* image, const AglSurface* source, int32_t x, int32_t y, uint32_t width,
                     uint32_t height)
{
    if (!image || !source)
        return;
    gpu::cmd::CopyImage copy{};
    copy.dst = image->mem.Ptr();
    copy.dstPitch = image->desc.pitch;
    copy.dstX = uint16_t(x);
    copy.dstY = uint16_t(y);
    copy.src = source->Ptr();
    copy.srcPitch = source->pitch;
    copy.srcX = uint16_t(x);
    copy.srcY = uint16_t(source->y + y);
    copy.width = uint16_t(width);
    copy.height = uint16_t(height);
    copy.bytesPerPixel = uint8_t(GetFormatInfo(image->format).bitsPerPixel / 8);
    Cmd().CopyImage(copy);
}

// @func 0x00537C18 GetCaptureSourceSurface
// NOTE: the console picks the surface holding the finished frame from its
// display record: the resolve surface while the back buffer renders
// multisampled (field_94 bit 6), else the current display buffer of the
// output mode (mono, or the left/right image of the stereo layout). On the
// PC the back buffer's colour surface is the finished frame.
const AglSurface* GetCaptureSourceSurface()
{
    const AglRenderSurface* backBuffer = GetBackBuffer();
    return backBuffer ? backBuffer->color : nullptr;
}

// @func 0x00537118 CopySurface
// Same-sized surfaces are copied as they are; otherwise the source is
// stretched over the target with filtering.
void CopySurface(const AglSurface* source, AglSurface* target)
{
    if (!source || !target)
        return;
    const uint8_t bytesPerPixel = uint8_t(GetFormatInfo(target->format).bitsPerPixel / 8);
    if (source->width == target->width && source->height == target->height) {
        gpu::cmd::CopyImage copy{};
        copy.dst = target->Ptr();
        copy.dstPitch = target->pitch;
        copy.src = source->Ptr();
        copy.srcPitch = source->pitch;
        copy.width = source->width;
        copy.height = source->height;
        copy.bytesPerPixel = bytesPerPixel;
        Cmd().CopyImage(copy);
        return;
    }
    gpu::cmd::ScaleImage scale{};
    scale.dst = target->Ptr();
    scale.dstPitch = target->pitch;
    scale.dstWidth = target->width;
    scale.dstHeight = target->height;
    scale.src = source->Ptr();
    scale.srcPitch = source->pitch;
    scale.srcWidth = source->width;
    scale.srcHeight = source->height;
    scale.bytesPerPixel = bytesPerPixel;
    scale.filter = true;
    Cmd().ScaleImage(scale);
}

// @func 0x00536D4C CopyFrameToDisplayImage
const AglTextureImage* CopyFrameToDisplayImage()
{
    const AglTextureImage* image = g_displayImages[GetDisplaySettings().stereoOutput ? 1 : 0];
    // NOTE: the console's source is the render surface record at 0x010F10C4
    // (taken here to be the bound colour target); its source offset is half
    // the surface's offset plus `y` rows.
    const AglSurface* source = GetFrameColorSurface();
    if (!image || !source)
        return image;
    CopySurfaceRect(image, source, 0, 0, source->width, source->height);
    return image;
}

void EnsureRenderSurfacePool()
{
    // Created on first use, by the back buffer or by the Agl start-up.
    static bool created = false;   // 0x00F670D9
    if (created)
        return;
    created = true;
    g_poolSizes.renderTargets = ConfiguredSize(int16_t(ape::g_engineConfig.renderTargetCapacity), 0x400);
}

// @func 0x0053AC38 InitDisplay
// Brings up the GPU device and the display: the GPU memory budgets, the
// video mode, the back buffer with its display views, the display buffers
// and the texture images of the display surfaces.
// NOTE: the console also loads the GCM module, maps an IO area for libgcm
// (engine config +0x1D8, 2 MB by default), creates the command ring buffer,
// the frame label block, SPURS for the GPU-side jobs, the stereo/HUD frame
// memory (two output-sized buffers in a linear allocator) and clears the
// RSX labels 0x7E..0x92. The PC device owns its command submission and has
// no SPUs, so none of that exists here.
bool InitDisplay()
{
    const ape::EngineConfig& config = ape::g_engineConfig;
    // The frame command lists are unbounded on PC (the console's command
    // area was 0x11000 bytes).
    if (!gpu::InitDevice(0)) {
        std::fprintf(stderr, "Error initializing the GPU device\n");
        plat::ExitProcess(-1);
    }

    // GPU memory: video memory and the GPU-visible main memory heap.
    ape::InitHeapA(nullptr, kVideoMemorySize);
    ape::InitHeapB(nullptr, size_t(ConfiguredSize(int32_t(config.field_1D0), kMappedHeapSize)));

    if (gpu::Device* device = gpu::GetDevice())
        device->SetFlipMode(gpu::FlipMode::VSync);
    SelectVideoMode();

    AglDisplaySettings& display = GetDisplaySettings();
    AglVideoOutput& out = GetVideoOutput();
    SetStereoEnabled(display.stereoOutput);
    out.stereoWidth = out.width3D;
    out.stereoHeight = out.height3D;
    out.eyeWidth = out.width3D;
    out.eyeHeight = out.height3D == kStereoFramePackedHeight ? kStereoEyeHeight : out.height3D;
    out.screenSizeInches = 40.0f;
    out.eyeDistanceCm = 6.4f;
    SetStereoSeparation(4.0f);
    SetStereoConvergence(0.01f);
    // NOTE: with a 3D TV the console asks for its screen size here and turns
    // 3D off ("cellVideoOutGetScreenSize: Failed - Not set in UI?") when the
    // user never entered it; the PC display offers no 3D mode.

    InitFrameCommandBuffers(0x01000000);
    InitJobViewContext();
    CreateDisplaySurfaces();
    ConfigureVideoOut(out.resolutionId, false, true);
    CreateDisplayImages();
    Cmd().SetZcullEnable(true, true);
    ResetDisplayFlipState();
    return true;
}

// @func 0x0051DF3C InitTextureSystem
// Texture pool, the name dictionary and the texture record chunks, then the
// built-in textures.
void InitTextureSystem()
{
    g_poolSizes.textures = ConfiguredSize(int16_t(ape::g_engineConfig.textureCapacity), 0x400);
    RegisterChunkHandler(MakeId('T', 'X', 'R', 'F'), TexturePathChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('T', 'E', 'X', 'R'), TextureChunkHandler, 0, nullptr, ape::iff::kChunk_Flag10);
    RegisterChunkHandler(MakeId('T', 'X', 'R', 'H'), TextureHeaderChunkHandler, 0, nullptr, ape::iff::kChunk_Flag10);
    RegisterChunkHandler(MakeId('T', 'I', 'N', 'C'), TextureFileChunkHandler, 0, nullptr, ape::iff::kChunk_Flag10);
    // Image formats this build cannot load use the default image (DXTN is
    // replaced by the real loader in RegisterTextureImageChunks).
    RegisterChunkHandler(MakeId('D', 'X', 'T', 'N'), TextureDefaultChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('T', 'D', 'D', 'S'), TextureDefaultChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('T', 'T', 'G', 'A'), TextureDefaultChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('T', 'B', 'M', 'P'), TextureDefaultChunkHandler, 0, nullptr, 0);
    CreateDefaultTextures();
    CreateDisplayTexture();
}

// @func 0x00542804 CreateDisplayTexture
// Wraps the display image of the current output mode in a texture (once) and
// returns that texture; null while the display set-up has no image.
AglTexture* CreateDisplayTexture()
{
    const int mode = GetDisplaySettings().stereoOutput ? 1 : 0;
    if (!g_displayTextures[mode] && g_displayImages[mode])
        g_displayTextures[mode] = TextureCreateFromImage(*g_displayImages[mode], nullptr);
    return g_displayTextures[mode];
}

// @func 0x00542704 RegisterTextureImageChunks
void RegisterTextureImageChunks()
{
    InitTextureSystem();
    for (int mode = 0; mode < 2; ++mode) {
        if (!g_displayTextures[mode] && g_displayImages[mode])
            g_displayTextures[mode] = TextureCreateFromImage(*g_displayImages[mode], nullptr);
    }
    RegisterChunkHandler(MakeId('T', 'G', 'T', 'F'), TextureGtfChunkHandler, 0, nullptr,
                         ape::iff::kChunk_Flag10 | ape::iff::kChunk_QuietReplace);
    RegisterChunkHandler(MakeId('D', 'X', 'T', 'N'), TextureDdsChunkHandler, 0, nullptr, ape::iff::kChunk_QuietReplace);
    RegisterChunkHandler(MakeId('T', 'B', 'L', 'K'), TextureBlockChunkHandler, 0, nullptr, ape::iff::kChunk_QuietReplace);
}

// @func 0x0050F308 InitMaterialSystem
// Material pool and chunks, then everything that needs the shader archive:
// shader classes, the pass shaders and the built-in materials. The archive
// is unmounted again afterwards.
bool InitMaterialSystem()
{
    g_poolSizes.materials = ConfiguredSize(int16_t(ape::g_engineConfig.materialCapacity), 0x100);
    RegisterChunkHandler(MakeId('M', 'A', 'T', 'L'), MaterialChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('M', 'T', 'L', 'H'), MaterialHeaderChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('M', 'T', 'L', 'C'), MaterialClassChunkHandler, 0, nullptr, 0);

    const ape::EngineConfig& config = ape::g_engineConfig;
    int archive = 0;
    if (config.shaderArchiveStream) {
        archive = ape::file::MountZipStream(static_cast<ape::file::File*>(config.shaderArchiveStream),
                                            kShaderMountPrefix);
    } else {
        const char* path = config.shaderArchivePath ? config.shaderArchivePath : kDefaultShaderArchive;
        archive = ape::file::MountZipArchive(path, kShaderMountPrefix);
    }
    // NOTE: the console stops here without the archive. The PC backend draws
    // with shaders of its own and only needs the programs' names and constant
    // tables, so it goes on with stand-in programs (AglStandInPrograms.h).
    if (archive == 0) {
        plat::Log(plat::LogLevel::Warning, "System\\Shaders.Zip is missing or damaged: using stand-in programs\n");
        EnableStandInPrograms();
    }

    InitShaderClassStatics();
    RegisterShaderClasses();
    LoadResolveShaders();
    LoadCommonPostProcShaders();
    LoadStencilShadowShaders();
    InitShadowMapShaders();
    LogMissingPrograms();
    if (archive != 0)
        ape::file::UnmountZipArchive(archive);
    for (int i = 0; i < 6; ++i)
        GetBuiltinMaterial(i);
    return true;
}

// @func 0x00548BC0 RegisterShadowEdgeChunk
void RegisterShadowEdgeChunk()
{
    RegisterChunkHandler(MakeId('M', 'E', 'D', 'G'), ShadowEdgeChunkHandler, 0, nullptr, 0);
}

// @func 0x0050EF04 InitMeshSystem
// Topology pool and dictionary, the mesh container chunks and the raw
// memory block chunk.
void InitMeshSystem()
{
    g_poolSizes.topologies = ConfiguredSize(int16_t(ape::g_engineConfig.topologyCapacity), 0x400);
    RegisterChunkHandler(MakeId('M', 'S', 'H', 'R'), MeshIncludeChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('M', 'E', 'S', 'H'), MeshChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('M', 'S', 'H', 'H'), TopologyHeaderChunkHandler, 0, nullptr, 0);
    RegisterMemoryBlockChunk();
}

// @func 0x0050ECD4 InitDrawList
// The two debug vertex declarations and the game's draw list.
bool InitDrawList()
{
    GetDebugVertexDecl(false);
    GetDebugVertexDecl(true);
    const ape::EngineConfig& config = ape::g_engineConfig;
    const int32_t packetBytes = ConfiguredSize(int32_t(config.field_150), 0x20000);
    const int32_t vertices = ConfiguredSize(int32_t(config.field_14C), 0x6000);
    CreateMainDrawList(size_t(packetBytes), uint32_t(vertices));
    return true;
}

// @func 0x0050E614 InitParticleSystem
// Emitter property pool and chunks, and the particle quad buffers: room for
// 'n' vertices (n / 4 quads) and 3n / 2 indices per frame in flight.
void InitParticleSystem()
{
    g_poolSizes.emitterProps = ConfiguredSize(int16_t(ape::g_engineConfig.emitterPropsCapacity), 0x400);
    RegisterParticleChunkHandlers();

    const uint32_t vertices = uint32_t(ConfiguredSize(int32_t(ape::g_engineConfig.field_158), 0x5000));
    auto* geometry = new AglParticleGeometry();
    geometry->vertexCapacity = vertices;
    geometry->vertexBytes = vertices * kParticleStride;
    geometry->indexBytes = (vertices * 3) & ~1u;
    geometry->indexCount = vertices * 3 / 2;
    geometry->stride = kParticleStride;
    geometry->minFreeVertexBytes = geometry->vertexBytes;
    geometry->minFreeIndexBytes = geometry->indexBytes;
    VertexDeclInit(&geometry->decl, kParticleStreams, kParticleStride);
    for (int buffer = 0; buffer < 2; ++buffer) {
        MemBlockAlloc(&geometry->vertices[buffer], geometry->vertexBytes, 0x80, gpu::MemoryLocation::Main, 2);
        MemBlockAlloc(&geometry->indices[buffer], geometry->indexBytes, 0x80, gpu::MemoryLocation::Main, 2);
    }
    g_particleGeometry = geometry;
    g_particleJobCounter.store(0);
}

namespace {

// The renderer's draw buckets (static objects 0x010DC84C..0x010DD334 on the
// console), in scene bucket order.
AglOpaqueBucket g_opaqueBucket(0, "Opaque");
AglTranslucentBucket g_panoramaBucket(0, "Panorama");
AglTranslucentBucket g_preShadowBucket(0, "PreShadow");
AglTranslucentBucket g_translucent0Bucket(0, "Translucent0");
AglTranslucentBucket g_translucent1Bucket(0, "Translucent1");
AglTranslucentBucket g_translucent2Bucket(0, "Translucent2");
AglZTranslucentBucket g_zTranslucentBucket(0, "ZTranslucent");
AglScreenEffectBucket g_waterResolveBucket(0, "WaterResolve");
AglScreenEffectBucket g_screenWarpBucket(0, "ScreenWarp");
AglTranslucentBucket g_effects1Bucket(0, "Effects1");
AglOpaqueBucket g_postShadow1Bucket(0, "PostShadow1");
AglOpaqueBucket g_postShadow2Bucket(0, "PostShadow2");
AglTranslucentBucket g_uiBucket(0, "UI");
AglOpaqueBucket g_postPrimBucket(0, "PostPrim");
AglOpaqueBucket g_occluderBucket(0, "Occluder");
AglOpaqueBucket g_motionTrailBucket(0, "MotionTrail");
AglOpaqueBucket g_thermalVisionBucket(0, "ThermalVision");

struct SceneBucketSetup {
    AglDrawBucket* bucket;
    int capacitySlot;          // index into EngineConfig::capacities_1AC
    uint8_t stencilWriteMask;
    const uint8_t* debugColor;  // entry of the engine colour table
};

// NOTE: PostShadow1 and PostShadow2 share capacity slot 10 and Occluder
// reads slot 0 like Opaque; that is how the console reads them.
const SceneBucketSetup kSceneBuckets[] = {
    { &g_opaqueBucket, 0, 0xFF, kColorRed },
    { &g_panoramaBucket, 1, 0, kColorWhite },
    { &g_preShadowBucket, 2, 0, kColorGreen },
    { &g_translucent0Bucket, 3, 0x20, kColorPurple },
    { &g_translucent1Bucket, 4, 0, kColorPurple },
    { &g_translucent2Bucket, 5, 0, kColorPurple },
    { &g_zTranslucentBucket, 6, 0, kColorPink },
    { &g_waterResolveBucket, 7, 0, kColorPurple },
    { &g_screenWarpBucket, 8, 0, kColorPurple },
    { &g_effects1Bucket, 9, 0, kColorPurple },
    { &g_postShadow1Bucket, 10, 0, kColorBlue },
    { &g_postShadow2Bucket, 10, 0, kColorBlue },
    { &g_uiBucket, 11, 0, kColorWhite },
    { &g_postPrimBucket, 12, 0, kColorWhite },
    { &g_occluderBucket, 0, 0, kColorWhite },
    { &g_motionTrailBucket, 13, 0, kColorWhite },
    { &g_thermalVisionBucket, 14, 0, kColorWhite },
};

uint32_t g_largestBucketCapacity = 0;   // 0x010DDAD8

// Sizes InitRenderScratch read from the engine configuration. The PC keeps
// its frame scratch and render stack in growable arenas (AglRenderQueue), so
// they are only recorded.
struct RenderScratchSizes {
    uint32_t frameScratch = 0;        // 0x010DD608: two halves of this size (0x010DD60C/0x010DD610)
    uint32_t ioFrameScratch = 0;      // 0x010DD704: second pair in IO mapped memory (0x010DD708/0x010DD70C)
    uint32_t renderStack = 0;         // stack allocator at 0x010DD718
};
RenderScratchSizes g_renderScratchSizes;

// GPU time monitor of the render thread's stencil shadow pass (0x010DDB88;
// "stereo layout" is a misnomer kept from the first pass).
AglStereoLayout g_renderStereoLayout;
// 0x010DDBB0: lets the stencil shadow pass be skipped while its time stays
// under budget. Cleared at start-up; NOTE: its writer is not identified.
bool g_stencilShadowSkipAllowed = false;

} // namespace

// @func 0x0050D744 CreateSceneBuckets
void CreateSceneBuckets()
{
    for (const SceneBucketSetup& setup : kSceneBuckets) {
        RegisterSceneBucket(setup.bucket);
        const int16_t configured = int16_t(ape::g_engineConfig.capacities_1AC[setup.capacitySlot]);
        const uint32_t capacity = uint32_t(ConfiguredSize(configured, 0x800));
        setup.bucket->SetCapacity(capacity);
        setup.bucket->m_stencilWriteMask = setup.stencilWriteMask;
        std::copy(setup.debugColor, setup.debugColor + 4, setup.bucket->m_debugColor);
        g_largestBucketCapacity = std::max(g_largestBucketCapacity, capacity);
    }
}

// @func 0x0052E164 InitRenderStatics
// The console's static constructor for this unit builds the draw buckets (with
// their names), the shadow volume renderer, the occlusion query pool and the
// stencil shadow group array before main. The port's objects are constructed by
// C++; this puts the buckets back into their freshly constructed state so a
// renderer restart starts from the same point.
void InitRenderStatics()
{
    for (const SceneBucketSetup& setup : kSceneBuckets) {
        AglDrawBucket& bucket = *setup.bucket;
        bucket.Clear();
        bucket.m_flags = 0;
        bucket.m_stencilWriteMask = 0;
        bucket.m_capacity = 0;
        bucket.m_peakCount = 0;
    }
    g_largestBucketCapacity = 0;
}

// @func 0x0052DD00 ShutdownRenderStatics
// The matching static destructor: releases the buckets' item storage (and on the
// console the shadow renderer's and the arrays' blocks).
void ShutdownRenderStatics()
{
    for (const SceneBucketSetup& setup : kSceneBuckets) {
        AglDrawBucket& bucket = *setup.bucket;
        bucket.Clear();
        std::vector<AglBucketEntry>().swap(bucket.m_items);
        bucket.m_capacity = 0;
    }
    g_largestBucketCapacity = 0;
}

// @func 0x0050FB5C AglShutdown
// Releases what AglInit set up, roughly in reverse order: occlusion queries,
// the outline renderer, the render hook, the stencil shadow quad and caster
// group, the post-process buffers, the render scratch and finally the
// platform side (GPU device).
// NOTE: the console also clears a field of the render thread's stereo layout
// (+0x20, beyond the part the port models), frees the zeroed 0x50-byte
// block of InitRenderScratch and the memory of two pools (0x010DDC88
// deferred objects, 0x00F8F11C); the PC pools allocate from the heap.
bool AglShutdown()
{
    ShutdownOcclusionQueries();
    GetOutlineSystem().Shutdown();
    DestroyRenderHook();
    FreeStencilShadowQuad();
    std::vector<AglStencilShadowGroup*>& shadowGroups = GetStencilShadowGroups();
    if (!shadowGroups.empty())
        ReleaseStencilShadowGroup(shadowGroups.front());
    ShutdownPostProcBuffers();
    ReleaseFrameScratch();
    g_renderScratchSizes = RenderScratchSizes();
    ShutdownRenderStatics();
    ShutdownVideoStatics();
    ShutdownShaderClassStatics();
    AglPlatformShutdown();
    return true;
}

uint32_t FrameScratchCapacity()
{
    return g_renderScratchSizes.frameScratch;
}

uint32_t LargestBucketCapacity()
{
    return g_largestBucketCapacity;
}

// @func 0x0050E410 InitRenderScratch
// Render thread memory (frame scratch, render stack), the draw buckets, the
// post-process buffers and the render thread's stereo layout.
// The scene draw's level switches (0x010DDAD4..0x010DDAD6) start cleared.
// NOTE: the console also allocates a zeroed 0x50-byte block (0x00F66FB8) for its SPU jobs.
void InitRenderScratch()
{
    SetSceneSwitches(false, false, false);
    const ape::EngineConfig& config = ape::g_engineConfig;
    g_renderScratchSizes.frameScratch = uint32_t(ConfiguredSize(int32_t(config.field_144), 0x40000));
    g_renderScratchSizes.ioFrameScratch = uint32_t(ConfiguredSize(int32_t(config.field_148), 0));
    g_renderScratchSizes.renderStack = uint32_t(ConfiguredSize(int32_t(config.field_1A8), 0x8000));

    g_stencilShadowSkipAllowed = false;
    CreateSceneBuckets();
    InitPostProcBuffers();
    SetStereoLayout(g_renderStereoLayout, 0x7FA, 0x7FB, 1.5f, 1.25f, 0xF0);
}

AglStereoLayout& GetStencilShadowBudget()
{
    return g_renderStereoLayout;
}

bool IsStencilShadowSkipAllowed()
{
    return g_stencilShadowSkipAllowed;
}

// @func 0x0054BF24 InitStencilShadows
void InitStencilShadows()
{
    InitStencilShadowSystem();
}

// @func 0x0050F520 AglInit
bool AglInit()
{
    InitRenderStatics();
    InitVideoStatics();
    if (!InitDisplay())
        return false;

    AglDisplaySettings& display = GetDisplaySettings();
    display.aspect = display.widescreen ? 16.0f / 9.0f : 4.0f / 3.0f;
    if (display.maxLights == 0)
        display.maxLights = 20;

    const ape::EngineConfig& config = ape::g_engineConfig;
    EnsureRenderSurfacePool();

    RegisterTextureImageChunks();
    if (!InitMaterialSystem())
        return false;
    RegisterShadowEdgeChunk();

    g_poolSizes.subMeshes = ConfiguredSize(int16_t(config.subMeshCapacity), 0x400);
    RegisterChunkHandler(MakeId('S', 'M', 'S', 'H'), SubMeshChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('M', 'V', 'T', 'X'), VertexDataChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('M', 'I', 'D', 'X'), SubMeshIndexChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('V', 'T', 'X', 'D'), VertexDescChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('M', 'P', 'A', 'L'), BoneTableChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('V', 'I', 'N', 'F'), SkinWeightChunkHandler, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('M', 'H', 'D', 'R'), SubMeshHeaderChunkHandler, 0, nullptr, 0);

    InitMeshSystem();
    InitDrawList();

    g_poolSizes.field_10DDC84 = ConfiguredSize(int16_t(config.field_18E), 0x80);
    g_poolSizes.field_F8F11C = 4;
    g_poolSizes.deferredObjects = 0x400;
    StartDeferredDestruction();

    InitParticleSystem();
    InitRenderScratch();
    InitStencilShadows();
    InitOutlines();
    InitOcclusionQueries();
    InstallWorldRenderHooks();

    // NOTE: 0x010C5A72 is set here and 0x010C5A08/0x010C5A0C cleared; their
    // readers are not identified (0x010C5A08 is the deferred release list
    // of AglRenderThread.cpp, already empty at this point).
    return true;
}

} // namespace agl
