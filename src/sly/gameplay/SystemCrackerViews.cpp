// openTIT - The System Cracker hacking game's layer views (SystemCrackerGame).
//
// The game draws its board in three views: the top layer renders the scene
// into a screen sized texture, the bottom layer and the composite layer are
// extra views of render pass 2 on the back buffer. Before its buckets the
// top layer lays a horizontal "virtual plane" into the depth buffer
// (Mechanic.SystemCracker.CamToVirtPlaneDist below the camera), so nothing
// beneath the board shows through.
#include "sly/gameplay/MinigameClasses.h"
#include "agl/AglColors.h"

#include "agl/AglDisplay.h"
#include "agl/AglDrawBucket.h"
#include "agl/AglOutline.h"
#include "agl/AglParticleEmitter.h"
#include "agl/AglPostProc.h"
#include "agl/AglPrimitives.h"
#include "agl/AglRenderQueue.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglSceneDraw.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "agl/AglStencilShadow.h"
#include "agl/AglDrawList.h"
#include "agl/AglTexture.h"
#include "agl/gpu/CommandList.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/game/GameMath.h"
#include "sly/game/GameStateHooks.h"
#include "sly/gameplay/BvpTuning.h"
#include "sly/gameplay/WaveDistortion.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SlyGameRender.h"
#include "sly/frame/FrameServices.h"
#include "ape/level/ApeLevelDef.h"
#include "ape/math/ApeMath.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace sly {
namespace gameplay {

namespace {

// Scene buckets in creation order (see agl CreateSceneBuckets).
enum SceneBucket {
    kBucket_Opaque = 0,
    kBucket_Panorama = 1,
    kBucket_PreShadow = 2,
    kBucket_Translucent0 = 3,
    kBucket_Translucent1 = 4,
    kBucket_Translucent2 = 5,
    kBucket_ZTranslucent = 6,
    kBucket_ScreenWarp = 8,
    kBucket_Effects1 = 9,
    kBucket_PostShadow1 = 10,
    kBucket_PostShadow2 = 11,
    kBucket_UI = 12,
    kBucket_PostPrim = 13,
};

void DrawBucket(int index)
{
    if (agl::AglDrawBucket* bucket = agl::GetSceneBucket(index))
        bucket->Draw();
}

// The polygon offset (depth bias) back to zero before a group of buckets.
void ClearDepthBias()
{
    agl::Cmd().SetPolygonOffset(false, 0.0f, 0.0f);
}

// Post effects run in a second pass after the others: blur, radial blur
// and desaturation.
constexpr uint32_t kLatePostEffects = (1u << agl::AglPostProcChain::kBlur) |
                                      (1u << agl::AglPostProcChain::kRadialBlur) |
                                      (1u << agl::AglPostProcChain::kDesaturation);

// Vertex of the built-in debug layout (position, colour, uv).
struct PlaneVertex {
    float position[3];
    uint8_t color[4];
    float uv[2];
};
static_assert(sizeof(PlaneVertex) == 24, "debug vertex layout");

// The plane's normal (0x01089F60, set up on first use): world up.
const ape::Vec3 kVirtualPlaneNormal = {0.0f, 1.0f, 0.0f, 0.0f};

} // namespace

// @func 0x003E2E38 DrawSystemCrackerVirtualPlane
// Depth only: the four rays from the camera through the corners of the near
// plane are cut with the horizontal plane CamToVirtPlaneDist below the
// camera, and that quad is drawn with the debug material, colour writes,
// blending and culling off (depth writes only with a depth target).
static void DrawSystemCrackerVirtualPlane(const agl::AglRenderTarget& view)
{
    const ape::Vec3& eye = view.camera.translation;
    const ape::Vec3& n = kVirtualPlaneNormal;
    const float distance = g_mechanicSystemCrackerCamToVirtPlaneDist;
    const ape::Vec3 onPlane = {eye.x - n.x * distance, eye.y - n.y * distance, eye.z - n.z * distance, 0.0f};
    const ape::Vec4 plane = {n.x, n.y, n.z, -(n.x * onPlane.x + n.y * onPlane.y + n.z * onPlane.z)};

    // Near plane corners in world space.
    ape::Vec4 corners[4] = {
        {-1.0f, -1.0f, 0.0f, 1.0f},
        { 1.0f, -1.0f, 0.0f, 1.0f},
        { 1.0f,  1.0f, 0.0f, 1.0f},
        {-1.0f,  1.0f, 0.0f, 1.0f},
    };
    ape::Matrix44 clipToWorld;
    ape::Matrix44SetInverse(clipToWorld, view.viewProj);
    for (ape::Vec4& corner : corners) {
        ape::Vec4MulMatrix44InPlace(corner, clipToWorld);
        const float invW = 1.0f / corner.w;
        corner = {corner.x * invW, corner.y * invW, corner.z * invW, corner.w * invW};
    }

    agl::AglMaterial* material = agl::GetDebugMaterial(0);
    agl::BindTechniquePrograms(material->shaderClass->GetTechnique(0));

    agl::gpu::CommandList& cmd = agl::Cmd();
    cmd.SetCullFaceEnable(false);
    cmd.SetBlendEnable(false);
    cmd.SetDepthMask(agl::GetRenderState().depthEnabled);
    cmd.SetColorMask(0);

    PlaneVertex quad[4];
    for (int i = 0; i < 4; ++i) {
        const ape::Vec3 through = {corners[i].x, corners[i].y, corners[i].z, 0.0f};
        ape::Vec3 hit = {0.0f, 0.0f, 0.0f, 0.0f};   // stays at the origin for a ray along the plane
        SegmentPlaneIntersection(plane, eye, through, hit);
        quad[i] = {{hit.x, hit.y, hit.z}, {0xFF, 0x00, 0x00, 0xFF}, {0.0f, 0.0f}};
    }

    cmd.SetVertexProgramConstants(0, 16, &view.viewProjT.rows[0].x);
    // The inline draw copies the vertices; the bound layout only supplies
    // the attribute formats.
    const agl::AglVertexDecl* decl = agl::GetDebugVertexDecl(false);
    agl::BindVertexArrays(decl, agl::gpu::GpuPtr{quad, agl::gpu::MemoryLocation::Main});
    agl::CommitFragmentProgram();
    cmd.DrawInlineArray(agl::gpu::PrimitiveType::TriangleFan, sizeof(quad) / 4, quad);

    cmd.SetColorMask(agl::gpu::kColorMask_All);
    agl::InvalidateRenderState();
}

// @func 0x003E3428 DrawSystemCrackerTopLayer
// Like the game's full scene, with the virtual plane laid down first, the
// depth bias cleared before each translucent group, the mesh emitters and
// the screen warp bucket added, and the UI bucket drawn last (after the
// post-processing). The additive sprite emitters do not write alpha while
// the bloom runs (it reads alpha) or without the level's emitter glow
// switch; otherwise they go into the half resolution buffer, which is
// bloomed into itself with the bloom effect's threshold and intensity.
void DrawSystemCrackerTopLayer()
{
    agl::AglRenderTarget* view = agl::GetRenderingView();
    if (!view)
        return;

    agl::ClearTargets(1.0f, agl::gpu::kClear_Depth | agl::gpu::kClear_Stencil | agl::gpu::kClear_Color, 0, 0, 0xFF);
    agl::SceneDrawBeginHook();
    agl::SceneDrawSetupHook();
    DrawSystemCrackerVirtualPlane(*view);

    DrawBucket(kBucket_Opaque);
    DrawBucket(kBucket_Panorama);
    DrawBucket(kBucket_PreShadow);
    DrawBucket(kBucket_PostShadow1);
    DrawBucket(kBucket_PostShadow2);

    agl::AglOutlineSystem& outlines = agl::GetOutlineSystem();
    if (LevelOutlinesLate()) {
        ClearDepthBias();
        DrawBucket(kBucket_Translucent0);
        DrawBucket(kBucket_Translucent1);
        ClearDepthBias();
        DrawBucket(kBucket_ZTranslucent);
        outlines.Draw();
        ClearDepthBias();
        DrawBucket(kBucket_Translucent2);
        ClearDepthBias();
    } else {
        ClearDepthBias();
        DrawBucket(kBucket_Translucent0);
        ClearDepthBias();
        outlines.Draw();
        ClearDepthBias();
        DrawBucket(kBucket_Translucent1);
        DrawBucket(kBucket_Translucent2);
        ClearDepthBias();
        DrawBucket(kBucket_ZTranslucent);
        ClearDepthBias();
    }

    agl::DrawMeshEmitters();
    agl::ResolveBackBufferAfterEmitters();
    agl::CallRenderHook();
    DrawBucket(kBucket_Effects1);
    agl::DrawSpriteEmitters(1);   // blended list

    agl::AglBloomEffect* bloom = nullptr;
    if (view->postProc)
        bloom = static_cast<agl::AglBloomEffect*>(view->postProc->effects[agl::AglPostProcChain::kBloom]);
    if ((bloom && bloom->IsActive()) || !agl::GetSceneSwitches().emitterGlow) {
        agl::gpu::CommandList& cmd = agl::Cmd();
        cmd.SetColorMask(agl::gpu::kColorMask_RGB);
        agl::DrawSpriteEmitters(2);   // additive list
        cmd.SetColorMask(agl::gpu::kColorMask_All);
    } else {
        agl::BeginStencilShadowPass();
        if (agl::DrawSpriteEmitters(2) && bloom) {
            agl::AglPostProcBuffers& buffers = agl::GetPostProcBuffers();
            agl::AglBloomPass pass;
            for (int i = 0; i < 3; ++i)
                pass.threshold[i] = bloom->threshold[i];
            pass.intensity = bloom->intensity;
            pass.source = &buffers.halfImage;
            pass.target = buffers.halfSurface;
            agl::ApplyBloomPass(pass);
        }
        agl::EndStencilShadowPass();
    }

    DrawBucket(kBucket_ScreenWarp);
    agl::ReplayMainDrawList();
    DrawBucket(kBucket_PostPrim);
    view->RunPostProcess(~kLatePostEffects);
    view->RunPostProcess(kLatePostEffects);
    agl::SceneDrawOpaqueDoneHook();
    DrawBucket(kBucket_UI);
}

// Bottom layer: the renderer's full scene draw (0x00518E78; the console
// goes through the game's one-line wrapper 0x0048C874).
void DrawSystemCrackerBottomLayer()
{
    agl::DrawScene();
}

// @func 0x003E4310 DrawSystemCrackerCompLayer
// The composite layer starts from a cleared colour and depth buffer (depth
// 1.0, white, stencil 0) and then draws the scene like the bottom layer.
void DrawSystemCrackerCompLayer()
{
    agl::ClearTargets(1.0f, 1, 0xFFFFFFFFu, 0, 0xFF);
    DrawSystemCrackerBottomLayer();
}

// -- layer view hand-over between the threads ----------------------------------

namespace {
// The layer views of one frame (0x14 bytes on the console, two of them at
// 0x01089D08 with the write and read pointers after them).
struct SystemCrackerFrameViews {
    agl::AglRenderTarget* view = nullptr;          // +0x00 the frame's main view
    agl::AglRenderTarget* topLayer = nullptr;      // +0x04
    agl::AglRenderTarget* bottomLayer = nullptr;   // +0x08
    agl::AglRenderTarget* compLayer = nullptr;     // +0x0C
    bool layered = false;                          // +0x10 bit 7: draw the three layers
};
SystemCrackerFrameViews g_frameViews[2];
SystemCrackerFrameViews* g_writeViews = &g_frameViews[0];   // 0x01089D30 filled by the main thread
SystemCrackerFrameViews* g_readViews = nullptr;             // 0x01089D34 drawn by the render thread

void ForgetFrameViews()
{
    for (SystemCrackerFrameViews& record : g_frameViews)
        record = {};
    g_readViews = nullptr;
}
} // namespace

// @func 0x003DCB40 SystemCrackerGame::CreateLayerViews
// NOTE: the console also sets bit 4 of the bottom layer's stereo flags
// (+0x6F0, meaning unknown).
void SystemCrackerGame::CreateLayerViews()
{
    ForgetFrameViews();   // an earlier game's views are gone; nothing draws from the records yet
    const agl::AglDisplaySettings& display = agl::GetDisplaySettings();
    agl::AglRenderSurface* backBuffer = agl::GetBackBuffer();
    topLayerTexture = agl::TextureCreateColorTarget(display.width, display.height, 3,
                                                    backBuffer ? backBuffer->depth : nullptr);

    topLayer = agl::AglRenderTarget::CreateForTexture(topLayerTexture);
    if (topLayer) {
        std::snprintf(topLayer->name, sizeof(topLayer->name), "%s", "SystemCracker: TopLayer");
        if (topLayer->surface)
            std::memcpy(topLayer->surface->clearColor, agl::kColorClear, sizeof(agl::kColorClear));   // 0x01164CA4
        topLayer->drawScene = &DrawSystemCrackerTopLayer;
        topLayer->field_100 = 0;   // no screen effects
    }

    bottomLayer = agl::AglRenderTarget::CreatePrimary(2, false);
    if (bottomLayer) {
        std::snprintf(bottomLayer->name, sizeof(bottomLayer->name), "%s", "SystemCracker: BottomLayer");
        bottomLayer->drawScene = &DrawSystemCrackerBottomLayer;
        bottomLayer->field_100 = 0;
    }

    compLayer = agl::AglRenderTarget::CreatePrimary(2, false);
    if (compLayer) {
        std::snprintf(compLayer->name, sizeof(compLayer->name), "%s", "SystemCracker: CompLayer");
        compLayer->field_100 = 0;
        compLayer->drawScene = &DrawSystemCrackerCompLayer;
    }
    layerViewsCreated = true;
}

// @func 0x003DCEB8 SystemCrackerGame::~SystemCrackerGame
// @func 0x003DD170 SystemCrackerGame::~SystemCrackerGame (deleting)
// @func 0x003DD204 SystemCrackerGame::~SystemCrackerGame (thunk, +0x38)
// @func 0x003DD1B8 SystemCrackerGame::~SystemCrackerGame (deleting thunk, +0x38)
// The layer views and their texture go; the crowd lists and the base parts
// clean up after themselves (NOTE: the console also empties its unread
// free list at +0x94).
SystemCrackerGame::~SystemCrackerGame()
{
    // Shared, counted objects of the renderer's pools: released, never deleted.
    if (topLayerTexture)
        topLayerTexture->Release();
    topLayerTexture = nullptr;
    for (agl::AglRenderTarget** layer : {&topLayer, &bottomLayer, &compLayer}) {
        if (*layer)
            (*layer)->Release();
        *layer = nullptr;
    }
    // The frame records stay as they are: the render thread may still be
    // drawing the last frame from them, and released views live for some
    // frames more. CreateLayerViews empties them for the next game.
    layerViewsCreated = false;
}

// @func 0x003DDA50 SystemCrackerEndFrame
// The frame's layer views go to the render thread; the other record is
// filled next.
void SystemCrackerEndFrame()
{
    g_readViews = g_writeViews;
    g_writeViews = g_writeViews == &g_frameViews[0] ? &g_frameViews[1] : &g_frameViews[0];
}

namespace {

agl::AglPostProcEffect* LayerEffect(agl::AglRenderTarget* view, int index)
{
    return view->postProc->effects[index];
}

// Camera of a layer: the main view's lens with its own clip range.
void SetLayerCamera(agl::AglRenderTarget* layer, const agl::AglRenderTarget& view, float zNear, float zFar)
{
    layer->SetFov(view.fov * (180.0f / 3.14159265f));
    layer->SetAspect(view.aspect);
    layer->SetNear(zNear);
    layer->SetFar(zFar);
    layer->SetViewMatrix(view.view);
}

// The level's bloom, desaturation and depth of field settings into one
// layer's effects. NOTE: the bloom threshold goes in as 0..1 here (the
// console scales the bytes by 1/255), the desaturation tint as 0..255.
void ApplyLevelEffects(agl::AglRenderTarget* layer, const ape::ApeLevelDef& level)
{
    auto* bloom = static_cast<agl::AglBloomBase*>(LayerEffect(layer, agl::AglPostProcChain::kBloom));
    bloom->intensity = level.bloomIntensity;
    bloom->threshold[0] = level.bloomThreshold.r / 255.0f;
    bloom->threshold[1] = level.bloomThreshold.g / 255.0f;
    bloom->threshold[2] = level.bloomThreshold.b / 255.0f;

    auto* desat = static_cast<agl::AglDesaturationBase*>(LayerEffect(layer, agl::AglPostProcChain::kDesaturation));
    desat->amount = ape::Clamp(level.desatIntensity, 0.0f, 1.0f);
    desat->blendModeB = uint32_t(level.desatBlendMode);
    desat->color[0] = level.desatTint.r;
    desat->color[1] = level.desatTint.g;
    desat->color[2] = level.desatTint.b;
    desat->blendModeA = uint32_t(level.desatType);

    auto* dof = static_cast<agl::AglDofBase*>(LayerEffect(layer, agl::AglPostProcChain::kDoF));
    dof->intensity = level.dofIntensity;
    dof->quality = uint8_t(std::min(std::max(int(level.dofPasses), 1), 4));
    dof->focusRange = ape::Clamp(level.dofRange, 0.01f, 999.0f);
    dof->focusDistance = level.dofStartingDistance;
}

} // namespace

// @func 0x003DD2A0 SystemCrackerGame::SetupLayerViews
// Main thread, every frame: the frame's view record is filled. With the
// layer views and the level's distortion grid, the three layers follow the
// main view's camera: the top layer (the board, drawn into its texture)
// ends at the depth of field focus plus CamFarZBufferDist and has bloom
// off, desaturation and depth of field on; the bottom layer (the world
// beneath) starts at focus + range, blooms, has no depth of field and
// desaturates only while a desaturation fade runs (taking the main view's
// amount); the composite layer uses the main view's clip range. On a level
// change the level's effect settings are copied in first. Last the ripple
// grid is recorded over the top layer's texture.
void SystemCrackerGame::SetupLayerViews(agl::AglRenderTarget* view)
{
    SystemCrackerFrameViews* record = g_writeViews;
    record->view = view;
    record->topLayer = topLayer;
    record->bottomLayer = bottomLayer;
    record->compLayer = compLayer;
    record->layered = layerViewsCreated && RippleGridEnabled();
    if (!record->layered)
        return;

    const auto* mainDof = static_cast<const agl::AglDofBase*>(LayerEffect(view, agl::AglPostProcChain::kDoF));
    const float focus = mainDof->focusDistance;
    const float range = mainDof->focusRange;

    if (levelEffectsPending) {
        if (const ape::ApeLevelDef* level = g_game->levelDef) {
            ApplyLevelEffects(topLayer, *level);
            ApplyLevelEffects(bottomLayer, *level);
        }
        levelEffectsPending = false;
    }

    SetLayerCamera(topLayer, *view, view->zNear, focus + g_mechanicSystemCrackerCamFarZBufferDist);
    LayerEffect(topLayer, agl::AglPostProcChain::kBloom)->SetEnabled(false);
    LayerEffect(topLayer, agl::AglPostProcChain::kDesaturation)->SetEnabled(true);
    LayerEffect(topLayer, agl::AglPostProcChain::kDoF)->SetEnabled(true);

    SetLayerCamera(bottomLayer, *view, focus + range, view->zFar);
    const bool desaturating = g_game->desaturation.count != 0;
    auto* bottomDesat = static_cast<agl::AglDesaturationBase*>(LayerEffect(bottomLayer, agl::AglPostProcChain::kDesaturation));
    LayerEffect(bottomLayer, agl::AglPostProcChain::kBloom)->SetEnabled(true);
    bottomDesat->SetEnabled(desaturating);
    LayerEffect(bottomLayer, agl::AglPostProcChain::kDoF)->SetEnabled(false);
    if (desaturating) {
        const auto* mainDesat = static_cast<const agl::AglDesaturationBase*>(LayerEffect(view, agl::AglPostProcChain::kDesaturation));
        bottomDesat->amount = ape::Clamp(mainDesat->amount, 0.0f, 1.0f);
    }

    SetLayerCamera(compLayer, *view, view->zNear, view->zFar);

    // The grid is recorded even if the level turned it off meanwhile.
    agl::AglTexture* boardTexture = topLayer->texture;
    const bool wasEnabled = RippleGridEnabled();
    SetRippleGridEnabled(true);
    SetDebugDrawBlend(true, 1, 0x0303, 0x8006);   // ONE, ONE_MINUS_SRC_ALPHA, ADD
    RippleGridUpdate(view, boardTexture, false);
    ResetDebugDrawBlend();
    SetRippleGridEnabled(wasEnabled);
}

// @func 0x003DD974 SystemCrackerRenderViews
// Render thread: without layers this frame the plain scene view of `view`;
// otherwise the scene views of the top and bottom layers,
// then the composite layer runs the ripple grid.
void SystemCrackerRenderViews(agl::AglRenderTarget* view)
{
    const SystemCrackerFrameViews* views = g_readViews;
    if (!g_game)
        return;
    if (!views || !views->layered) {
        DrawSceneView(*g_game, view);
        return;
    }
    // NOTE: the console starts the render copies, whose own copy pointer leads back to
    // themselves; here a view is always started by its owner.
    agl::AglRenderTarget* comp = views->compLayer;
    DrawSceneView(*g_game, views->topLayer);
    DrawSceneView(*g_game, views->bottomLayer);
    agl::StartView(comp);
    RippleGridExecute();
    agl::FinishView(comp, nullptr);
}

} // namespace gameplay
} // namespace sly
