// openTIT - Start-up of the world object module: object pools, name maps and
// the level chunk handlers of every definition and instance type.
#include "ape/world/ApeWorldInit.h"
#include "ape/core/ApeString.h"
#include "ape/world/ApeWorldHooks.h"
#include "ape/world/ApeProjectors.h"
#include "ape/world/ApeVisTable.h"
#include "ape/world/ApeSceneSetup.h"
#include "ape/world/ApeShadowCasters.h"

#include "agl/AglPrimitives.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglSceneDraw.h"
#include "agl/AglShadowMap.h"
#include "agl/AglTexture.h"
#include "agl/AglShader.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "ape/core/ApeSystem.h"
#include "ape/memory/ApeTFreeList.h"
#include "ape/sys/ApeIff.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeRegions.h"
#include "ape/world/ApeScene.h"
#include "ape/world/ApeSkeleton.h"

namespace ape::world {

namespace {

using iff::MakeId;
using iff::RegisterChunkHandler;

// Chunks whose handler runs for every nesting level (flag 0x10 of the
// handler table, used by the spline and quad chunks).
constexpr uint32_t kChunkFlag_10 = 0x10;

// Pool size: the configured value, or the module default when unset.
uint32_t PoolSize(uint16_t configured, uint32_t defaultSize)
{
    return configured != 0 ? configured : defaultSize;
}

template <class T>
void SizeDefPool(uint16_t configured, uint32_t defaultSize)
{
    // NOTE: the console also creates the type's name map here with the same
    // capacity; GetDefMap creates it on first use.
    ApeTListAllocator<T>::SetInitialCount(PoolSize(configured, defaultSize));
    (void)ApeTDefList<T>::Map();
}

template <class T>
void SizeInstancePool(uint16_t configured, uint32_t defaultSize)
{
    ApeTListAllocator<T>::SetInitialCount(PoolSize(configured, defaultSize));
    (void)GetInstanceMap(T::kInstanceType);
}

// Projected lights and decals (and the world module's debug shapes): two
// shader classes, a translucent material of the first and a position-only
// vertex layout (0x0119509C / 0x0119509D, 0x00F88964..0x00F8896C, 0x0116BE00).
struct WorldDebugDraw {
    bool initialised = false;
    bool disabled = false;
    agl::AglShaderClass* lineClass = nullptr;
    agl::AglShaderClass* solidClass = nullptr;
    agl::AglMaterial* material = nullptr;
    agl::AglVertexDecl decl;
    // NOTE: the console also sets up the projector pool (0x011950A0, 0x40
    // records) here and clears the frame's projector counters
    // (ApeProjectors.h, kept there).
    uint16_t counts[3] = {};
};
WorldDebugDraw s_worldDebug;

// @func 0x00586DB4 InitWorldDebugMaterials
bool InitWorldDebugMaterials()
{
    WorldDebugDraw& debug = s_worldDebug;
    if (debug.disabled)
        return false;
    if (debug.initialised)
        return true;
    debug.lineClass = agl::GetShaderClass(ape::NameHash("SlyProjTxr"));  // NOTE: class names unknown
    debug.solidClass = agl::GetShaderClass(ape::NameHash("ProjTxr_Deferred"));
    if (!g_engineConfig.projectorsEnabled || !debug.lineClass || !debug.solidClass)
        return false;
    debug.counts[0] = debug.counts[1] = debug.counts[2] = 0;
    agl::AglMaterial* material = agl::AglMaterial::CreateWithClass(debug.lineClass);
    debug.material = material;
    // Drawn over the receivers' own triangles without writes, alpha blended.
    // NOTE: the console tests for equal depth; see BeginDecalPass.
    material->depthTest = false;
    material->depthFunc = agl::gpu::CompareFunc::Always;
    material->blendDst = agl::gpu::BlendFactor::OneMinusSrcAlpha;
    material->blendEnable = true;
    material->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
    material->blendEquation = agl::gpu::BlendEquation::Add;
    static const agl::AglVertexStream kPositionOnly[] = {
        { 0, static_cast<uint8_t>(agl::gpu::VertexAttribType::Float), 3, 0, 0, false },
        { 0, 0, 0, 0, 0, false },
    };
    agl::VertexDeclInit(&debug.decl, kPositionOnly, 12);
    debug.initialised = true;
    return true;
}

agl::gpu::CommandList s_decalProgramBlocks[2] = {
    agl::gpu::CommandList("WorldDecalProgram0"),   // 0x01195900 (size at 0x01195980)
    agl::gpu::CommandList("WorldDecalProgram1"),   // 0x01195940 (size at 0x01195982)
};

// @func 0x00586BF4 RecordWorldDebugPrograms
// Records, for the decal material's first two techniques, a block that
// loads the technique's vertex program and binds its fragment program; the
// decal draws call these instead of binding the programs themselves. The
// console records them by pointing the render context at the blocks
// (agl::SetCommandTarget); the state cache it updates on the way is not kept here.
void RecordWorldDebugPrograms()
{
    agl::AglShaderClass* shaderClass = s_worldDebug.material ? s_worldDebug.material->shaderClass : nullptr;
    agl::gpu::CommandList* const previous = agl::GetRenderState().cmd;
    for (int i = 0; i < 2; ++i) {
        agl::gpu::CommandList& block = s_decalProgramBlocks[i];
        block.Reset();
        if (!shaderClass || uint32_t(i) >= shaderClass->GetTechniqueCount())
            continue;
        agl::SetCommandTarget(&block);
        const agl::AglTechnique* technique = shaderClass->GetTechnique(uint32_t(i));
        agl::gpu::CommandList& cmd = agl::Cmd();
        if (technique->vertexProgram)
            cmd.Call(technique->vertexProgram->commands);
        if (technique->fragmentProgram)
            cmd.SetFragmentProgram(technique->fragmentProgram->desc);
        cmd.Return();
    }
    agl::SetCommandTarget(previous);
}

// Material and box mesh of the world's shadow volume / occluder drawing
// (0x00F88960 and 0x00F8895C on the console). DrawPassBoundsBox uses them.
agl::AglMaterial* s_shadowVolumeMaterial = nullptr;
agl::AglSubMesh* s_shadowVolumeBox = nullptr;

// @func 0x00586B3C InitWorldShadowMaterial
// A copy of built-in material 0 that ignores the depth buffer (always
// passes, no writes), never culls and does not blend; and a solid box mesh
// drawn with the built-in material.
void InitWorldShadowMaterial()
{
    agl::AglMaterial* base = agl::GetBuiltinMaterial(0);
    agl::AglMaterial* material = agl::AglMaterial::Clone(*base);
    s_shadowVolumeMaterial = material;
    material->blendDst = agl::gpu::BlendFactor::Zero;
    material->depthTest = false;
    material->depthFunc = agl::gpu::CompareFunc::Always;
    material->blendEquation = agl::gpu::BlendEquation::Add;
    material->cullFrontFace = 0;
    material->blendEnable = false;
    material->blendSrc = agl::gpu::BlendFactor::One;
    s_shadowVolumeBox = agl::CreateBoxMesh(base, true);
}

// Two shadow cascades share one 1024x2048 depth target: the near quarter
// of the shadow range in the top half, the rest in the bottom half. The
// settings object that owns them becomes the renderer's hook (the level's
// sun light) unless a hook is installed already.
// @func 0x005868D0 InitWorldShadowMaps
void InitWorldShadowMaps()
{
    SetShadowRecordLimit(g_engineConfig.field_1F8 ? g_engineConfig.field_1F8 : 0x100);

    agl::AglShadowSettings* settings = dynamic_cast<agl::AglShadowSettings*>(agl::GetRenderHook());
    if (!settings) {
        constexpr uint16_t kCascadeSize = 0x400;
        agl::AglTexture* depth = agl::TextureCreateDepthTarget(kCascadeSize, 2 * kCascadeSize, 4);
        agl::AglRenderTarget* target = agl::AglRenderTarget::CreateForTexture(depth);
        target->field_100 = 0;
        target->flags |= 0x10;   // NOTE: render target flag 0x10, meaning unknown
        target->drawScene = &agl::DrawScene;

        struct CascadeSetup {
            float splitStart, splitEnd;
            uint16_t y;
        };
        const CascadeSetup kSetups[2] = {
            { 0.0f, 0.25f, 0 },
            { 0.25f, 1.0f, kCascadeSize },
        };
        agl::AglShadowMap* cascades[2] = {};
        for (int i = 0; i < 2; ++i) {
            agl::AglShadowMap* cascade = new agl::AglShadowMap;
            cascade->splitStart = kSetups[i].splitStart;
            cascade->splitEnd = kSetups[i].splitEnd;
            cascade->viewport[0] = 0;
            cascade->viewport[1] = kSetups[i].y;
            cascade->viewport[2] = kCascadeSize;
            cascade->viewport[3] = kCascadeSize;
            cascade->depthMin = -50.0f;
            cascade->depthMax = 150.0f;
            cascade->field_600 = 1.0f;
            cascades[i] = cascade;
        }

        auto* sun = new agl::AglSunShadowSettings;
        sun->SetRange(50.0f);
        sun->renderTarget = target;
        sun->field_58 = 5.0f;
        sun->SetCascades(cascades, 2);
        agl::SetRenderHook(sun);
        settings = sun;
    }

    WorldShadowState& state = GetWorldShadowState();
    state.target = settings ? settings->renderTarget : nullptr;
    state.settings = settings;
    state.cascadeCount = settings ? settings->cascadeCount : 0;
    state.useObjectList = false;
}

} // namespace

agl::AglMaterial* WorldDecalMaterial()
{
    return s_worldDebug.material;
}

agl::AglShaderClass* WorldLightTextureClass()
{
    return s_worldDebug.solidClass;
}

const agl::AglVertexDecl& WorldPositionDecl()
{
    return s_worldDebug.decl;
}

const agl::gpu::CommandList& WorldDecalProgramBlock(int technique)
{
    return s_decalProgramBlocks[technique & 1];
}

agl::AglMaterial* WorldShadowVolumeMaterial()
{
    return s_shadowVolumeMaterial;
}

agl::AglSubMesh* WorldShadowVolumeBox()
{
    return s_shadowVolumeBox;
}

bool WorldDebugDrawReady()
{
    return s_worldDebug.initialised;
}

// The three counters are the frame's projector counts (0x011957E0 all,
// 0x011957E2 light textures, 0x011957E4 decals; ApeProjectors.h).
uint16_t WorldDebugShapeCount(int index)
{
    switch (index) {
    case 0: return uint16_t(GetProjectorFrames().size());
    case 1: return LightProjectorCount();
    case 2: return DecalProjectorCount();
    default: return 0;
    }
}

// @func 0x00588478 InitGeomDefs
void InitGeomDefs()
{
    SizeDefPool<ApeGeomDef>(g_engineConfig.geomDefCapacity, 0x400);
    RegisterChunkHandler(MakeId('G', 'E', 'O', 'B'), &LoadGeomDefChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('G', 'E', 'O', 'H'), &LoadGeomDefRecordChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('G', 'L', 'O', 'D'), &LoadGeomDefLodChunk, 0, nullptr, 0);
}

// @func 0x00588660 InitLightDefs
void InitLightDefs()
{
    SizeDefPool<ApeLightDef>(g_engineConfig.lightDefCapacity, 0x80);
    RegisterChunkHandler(MakeId('L', 'I', 'T', 'B'), &LoadLightDefChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('L', 'I', 'T', 'H'), &LoadLightDefRecordChunk, 0, nullptr, 0);
}

// @func 0x00588240 InitEmitterDefs
void InitEmitterDefs()
{
    SizeDefPool<ApeEmitterDef>(g_engineConfig.emitterDefCapacity, 0x140);
    RegisterChunkHandler(MakeId('E', 'M', 'I', 'T'), &LoadEmitterDefChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('E', 'M', 'I', 'H'), &LoadEmitterDefRecordChunk, 0, nullptr, 0);
}

// @func 0x00588078 InitCameraDefs
void InitCameraDefs()
{
    SizeDefPool<ApeCameraDef>(g_engineConfig.cameraDefCapacity, 0x20);
    RegisterChunkHandler(MakeId('C', 'A', 'M', 'C'), &LoadCameraDefChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('C', 'A', 'M', 'H'), &LoadCameraDefRecordChunk, 0, nullptr, 0);
}

// @func 0x00587E90 InitSplineDefs
void InitSplineDefs()
{
    SizeDefPool<ApeSplineDef>(g_engineConfig.splineDefCapacity, 0x40);
    RegisterChunkHandler(MakeId('S', 'P', 'D', 'S'), &LoadSplineDefChunk, 0, nullptr, kChunkFlag_10);
    RegisterChunkHandler(MakeId('S', 'P', 'D', 'H'), &LoadSplineDefHeaderChunk, 0, nullptr, kChunkFlag_10);
    RegisterChunkHandler(MakeId('S', 'P', 'D', 'P'), &LoadSplineDefPointsChunk, 0, nullptr, kChunkFlag_10);
}

// @func 0x005873AC InitPointDefs
void InitPointDefs()
{
    SizeDefPool<ApePointDef>(g_engineConfig.pointDefCapacity, 0x40);
    RegisterChunkHandler(MakeId('P', 'N', 'D', 'C'), &LoadPointDefChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('P', 'N', 'D', 'H'), &LoadPointDefRecordChunk, 0, nullptr, 0);
}

// @func 0x00587A40 InitGeomInstances
// Geometry instances also bring the skeleton chunks and the queue of posed
// skeletons whose skinning matrices are rebuilt at the end of the frame.
void InitGeomInstances()
{
    constexpr uint32_t kMaxQueuedSkeletons = 0x100;
    SizeInstancePool<ApeGeomInstance>(g_engineConfig.geomInstanceCapacity, 0x400);
    RegisterChunkHandler(MakeId('G', 'I', 'N', 'S'), &LoadGeomInstanceChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('G', 'I', 'N', 'H'), &LoadGeomInstanceRecordChunk, 0, nullptr, 0);
    if (!g_skeletonQueue.items)
        g_skeletonQueue.items = new ApeSkeleton*[kMaxQueuedSkeletons];
    g_skeletonQueue.count = 0;
    g_skeletonQueue.capacity = kMaxQueuedSkeletons;
    RegisterChunkHandler(MakeId('S', 'K', 'E', 'L'), &LoadSkeletonContainerChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('S', 'K', 'H', 'D'), &LoadSkeletonDefChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('B', 'O', 'N', 'S'), &LoadSkeletonBonesChunk, 0, nullptr, 0);
}

// @func 0x00587750 InitLightInstances
void InitLightInstances()
{
    SizeInstancePool<ApeLightInstance>(g_engineConfig.lightInstanceCapacity, 0x80);
    RegisterChunkHandler(MakeId('L', 'I', 'N', 'S'), &LoadLightInstanceChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('L', 'I', 'N', 'H'), &LoadRenderInstanceRecordChunk, 0, nullptr, 0);
    // Light relinking distances of levels that give none.
    if (g_engineConfig.lightNoRescanDist == 0.0f)
        g_engineConfig.lightNoRescanDist = 40.0f;
    if (g_engineConfig.lightNoUpdateDist == 0.0f)
        g_engineConfig.lightNoUpdateDist = 75.0f;
    g_lightNoRescanDist = g_engineConfig.lightNoRescanDist;
    g_lightNoUpdateDist = g_engineConfig.lightNoUpdateDist;
    g_lightNoRescanDistSq = g_lightNoRescanDist * g_lightNoRescanDist;
    g_lightNoUpdateDistSq = g_lightNoUpdateDist * g_lightNoUpdateDist;
}

// @func 0x00587574 InitEmitterInstances
void InitEmitterInstances()
{
    SizeInstancePool<ApeEmitterInstance>(g_engineConfig.emitterInstanceCapacity, 0x200);
    RegisterChunkHandler(MakeId('E', 'I', 'N', 'S'), &LoadEmitterInstanceChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('E', 'I', 'N', 'H'), &LoadRenderInstanceRecordChunk, 0, nullptr, 0);
}

// @func 0x00587CC8 InitCameraInstances
void InitCameraInstances()
{
    SizeInstancePool<ApeCameraInstance>(g_engineConfig.cameraInstanceCapacity, 0x20);
    RegisterChunkHandler(MakeId('C', 'A', 'M', 'I'), &LoadCameraInstanceChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('C', 'M', 'I', 'H'), &LoadCameraInstanceRecordChunk, 0, nullptr, 0);
}

// @func 0x005871E4 InitPointInstances
void InitPointInstances()
{
    SizeInstancePool<ApePointInstance>(g_engineConfig.field_16E, 0x40);
    RegisterChunkHandler(MakeId('P', 'N', 'T', 'C'), &LoadPointInstanceChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('P', 'N', 'T', 'H'), &LoadPointInstanceRecordChunk, 0, nullptr, 0);
}

// @func 0x00586FEC InitSplineInstances
void InitSplineInstances()
{
    SizeInstancePool<ApeSplineInstance>(g_engineConfig.splineInstanceCapacity, 0x40);
    RegisterChunkHandler(MakeId('S', 'P', 'I', 'S'), &LoadSplineInstanceChunk, 0, nullptr, kChunkFlag_10);
    RegisterChunkHandler(MakeId('S', 'P', 'I', 'H'), &LoadSplineInstanceRecordChunk, 0, nullptr, kChunkFlag_10);
}

// @func 0x00588828 InitWorld
bool InitWorld()
{
    // NOTE: the console also sizes the dirty root list (0x800 entries) and
    // allocates the draw record table (0x01193004, EngineConfig +0x154
    // entries of 0x80 bytes, default 0x1000); the port's containers grow on
    // demand and the record table is created on first use (ApeVisTable.h).
    InitLightDefs();
    InitGeomDefs();
    InitEmitterDefs();
    InitCameraDefs();
    InitSplineDefs();
    InitCameraInstances();
    InitGeomInstances();
    InitLightInstances();
    InitEmitterInstances();
    InitPointDefs();
    InitPointInstances();
    InitSplineInstances();

    // Visibility regions ("PVS") and occluder quads ("OCC").
    RegisterChunkHandler(MakeId('P', 'V', 'S', ' '), &ParseNestedChunks, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('P', 'V', 'S', 'H'), &LoadRegionSetChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('P', 'V', 'S', 'R'), &LoadRegionChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('O', 'C', 'C', 'P'), &ParseNestedChunks, 0, nullptr, kChunkFlag_10);
    RegisterChunkHandler(MakeId('O', 'C', 'C', 'H'), &LoadQuadListChunk, 0, nullptr, kChunkFlag_10);
    RegisterChunkHandler(MakeId('O', 'C', 'C', 'V'), &LoadQuadCornersChunk, 0, nullptr, kChunkFlag_10);
    RegisterChunkHandler(MakeId('O', 'C', 'H', 'T'), &LoadQuadNameHashesChunk, 0, nullptr, kChunkFlag_10);
    RegisterChunkHandler(MakeId('O', 'C', 'F', 'T'), &LoadQuadFlagsChunk, 0, nullptr, kChunkFlag_10);
    RegisterChunkHandler(MakeId('O', 'C', 'N', 'T'), &LoadQuadNamesChunk, 0, nullptr, kChunkFlag_10);

    InstallSceneObjectHook();

    if (InitWorldDebugMaterials())
        RecordWorldDebugPrograms();

    // Definition locators.
    RegisterChunkHandler(MakeId('L', 'O', 'C', 'A'), &ParseGeomDefChunks, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('L', 'C', 'R', 'H'), &LoadLocatorListChunk, 0, nullptr, 0);
    RegisterChunkHandler(MakeId('L', 'C', 'R', 'D'), &LoadLocatorChunk, 0, nullptr, 0);

    InitWorldShadowMaterial();
    InitWorldShadowMaps();
    return true;
}

// Releases what InitWorld and the scene loads set up for the whole run.
// @func 0x00588C3C ShutdownWorld
bool ShutdownWorld()
{
    GetVisibleDynamicObjectList().Clear(true);
    // NOTE: the console first releases the object at 0x00F88938 (its
    // creator is not identified) and clears the render node table and
    // animated light list pointers.
    if (s_shadowVolumeBox) {
        s_shadowVolumeBox->Release();
        s_shadowVolumeBox = nullptr;
    }
    delete[] g_skeletonQueue.items;
    g_skeletonQueue = {};
    if (s_worldDebug.initialised && s_worldDebug.material)
        s_worldDebug.material->Release();
    GetLightTable().records.clear();
    GetVisTable().records.clear();
    GetDirtyRootList().Clear(true);
    return true;
}

} // namespace ape::world
