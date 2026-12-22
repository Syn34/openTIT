// openTIT - Agl's own scene draws.
#include "agl/AglSceneDraw.h"

#include "agl/AglDrawBucket.h"
#include "agl/AglDrawList.h"
#include "agl/AglOutline.h"
#include "agl/AglRenderQueue.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglState.h"
#include "agl/AglOcclusion.h"
#include "agl/AglParticleEmitter.h"
#include "agl/AglPostProc.h"
#include "agl/AglShadowVolume.h"
#include "agl/AglStencilShadow.h"
#include "agl/AglVideo.h"
#include "ape/world/ApeDrawObject.h"

namespace agl {

namespace {

// Scene buckets by index (creation order of CreateSceneBuckets).
enum SceneBucket : int {
    kBucket_Opaque = 0,
    kBucket_Panorama = 1,
    kBucket_PreShadow = 2,
    kBucket_Translucent0 = 3,
    kBucket_Translucent1 = 4,
    kBucket_Translucent2 = 5,
    kBucket_ZTranslucent = 6,
    kBucket_Effects1 = 9,
    kBucket_PostShadow1 = 10,
    kBucket_PostShadow2 = 11,
    kBucket_UI = 12,
    kBucket_PostPrim = 13,
};

void DrawSceneBucket(int index)
{
    if (AglDrawBucket* bucket = GetSceneBucket(index))
        bucket->Draw();
}

constexpr uint32_t kAllPostEffects = 0xFFFFFFFFu;

} // namespace

AglSceneSwitches& GetSceneSwitches()
{
    static AglSceneSwitches s_switches;
    return s_switches;
}

void SetSceneSwitches(bool renderHookEarly, bool outlinesLate, bool emitterGlow)
{
    AglSceneSwitches& switches = GetSceneSwitches();
    switches.renderHookEarly = renderHookEarly;
    switches.outlinesLate = outlinesLate;
    switches.emitterGlow = emitterGlow;
}

namespace {

enum : int {
    kBucket_WaterResolve = 7,
    kBucket_ScreenWarp = 8,
};

// Post-process effects run after the world's late callbacks: depth of
// field, blur, radial blur and desaturation.
constexpr uint32_t kLatePostEffects = (1u << AglPostProcChain::kDoF) | (1u << AglPostProcChain::kBlur) |
                                      (1u << AglPostProcChain::kRadialBlur) |
                                      (1u << AglPostProcChain::kDesaturation);

// The blended buckets drawn with zero depth bias. NOTE: the console
// emits the polygon offset state inline from its cached copy; the result is
// always a zero bias.
void ClearDepthBias()
{
    Cmd().SetPolygonOffset(false, 0.0f, 0.0f);
}

// The additive sprite emitters. With bloom off and the glow switch set they
// go into the half resolution buffer, which is bloomed into itself and then
// laid over the view (the pass may be skipped while it is cheap enough).
void DrawAdditiveEmitters(AglRenderTarget* view)
{
    AglBloomEffect* bloom = nullptr;
    if (view && view->postProc)
        bloom = static_cast<AglBloomEffect*>(view->postProc->effects[AglPostProcChain::kBloom]);
    const bool bloomActive = bloom && bloom->IsActive();
    if (bloomActive || !GetSceneSwitches().emitterGlow) {
        DrawSpriteEmitters(2);
        return;
    }
    BeginStencilShadowPass();
    if (DrawSpriteEmitters(2) && bloom) {
        AglPostProcBuffers& buffers = GetPostProcBuffers();
        AglBloomPass pass;
        for (int i = 0; i < 3; ++i)
            pass.threshold[i] = bloom->threshold[i];
        pass.intensity = bloom->intensity;
        pass.source = &buffers.halfImage;
        pass.target = buffers.halfSurface;
        ApplyBloomPass(pass);
    }
    EndStencilShadowPass();
}

} // namespace

// @func 0x00518610 DrawSceneOutlines
// NOTE: with SPU bucket sorting the console reserves a command buffer slot
// here that 0x00517880 fills later; the PC draws at once.
void DrawSceneOutlines()
{
    GetOutlineSystem().Draw();
}

// The SPU bucket sort of the console. When a view's scene settings ask for it
// (bit 0x20 of the settings byte at +0x6F0) the first bucket is terminated and
// handed to an SPU sort job (StartSceneDrawJob), and the PPU draws are left in
// reserved command blocks that 0x00517880 stitches into the sorted stream
// afterwards. The PC always sorts the buckets on the CPU (BeginRenderView), so
// the sort is never started and there is nothing to stitch: neither function
// is ported.
// TODO(0x0051A6D4 BeginSpuBucketSort)
bool BeginSpuBucketSort()
{
    return false;
}

// TODO(0x00517880 StitchSpuSortedBuckets)
void StitchSpuSortedBuckets()
{
    // Only does work after BeginSpuBucketSort started a sort (never on PC).
}

// @func 0x00518E78 DrawScene
// The renderer's full scene: opaque buckets (with the stencil shadow
// volumes of a back buffer view between them), the instance batches, the
// blended buckets with the outlines (order chosen by the level switch),
// the mesh emitters, the back buffer resolve, the render hook, the effects
// and emitters, the screen space buckets, the draw list, the first
// post-processing pass, the world's late callbacks, the late
// post-processing, the occlusion queries and the UI.
// NOTE: the console can have SPU jobs sort the buckets (0x00F66F94, see
// DrawStencilShadowPass); it then reserves command buffer slots for the
// PPU draws (0x00537DD4) and fills them afterwards (0x00517880, which does
// nothing without SPU sorting). GPU progress labels (0x7E..0x92) are not
// emitted here.
void DrawScene()
{
    AglRenderTarget* view = GetRenderingView();
    const AglSceneSwitches& switches = GetSceneSwitches();
    const bool backBufferView = view && view->surface == GetBackBuffer();

    DrawSceneBucket(kBucket_Opaque);
    DrawSceneBucket(kBucket_Panorama);
    DrawSceneBucket(kBucket_PreShadow);
    if (backBufferView)
        DrawStencilShadowVolumes(1);
    DrawSceneBucket(kBucket_PostShadow1);
    if (backBufferView)
        DrawStencilShadowVolumes(0);
    DrawSceneBucket(kBucket_PostShadow2);

    if (view && (view->field_100 & 0x10))
        ape::world::DrawViewInstanceBatches();
    if (switches.renderHookEarly)
        CallRenderHook();

    if (switches.outlinesLate) {
        ClearDepthBias();
        DrawSceneBucket(kBucket_Translucent0);
        DrawSceneBucket(kBucket_Translucent1);
        ClearDepthBias();
        DrawSceneBucket(kBucket_ZTranslucent);
        DrawSceneOutlines();
        ClearDepthBias();
        DrawSceneBucket(kBucket_Translucent2);
        ClearDepthBias();
    } else {
        ClearDepthBias();
        DrawSceneBucket(kBucket_Translucent0);
        ClearDepthBias();
        DrawSceneOutlines();
        ClearDepthBias();
        DrawSceneBucket(kBucket_Translucent1);
        DrawSceneBucket(kBucket_Translucent2);
        ClearDepthBias();
        DrawSceneBucket(kBucket_ZTranslucent);
        ClearDepthBias();
    }

    DrawMeshEmitters();
    ResolveBackBufferAfterEmitters();
    if (!switches.renderHookEarly)
        CallRenderHook();

    DrawSceneBucket(kBucket_Effects1);
    if (IsSingleSpriteEmitterList()) {
        DrawSpriteEmitters(3);
    } else {
        DrawSpriteEmitters(1);
        DrawAdditiveEmitters(view);
    }
    DrawSceneBucket(kBucket_WaterResolve);
    DrawSceneBucket(kBucket_ScreenWarp);
    ReplayMainDrawList();
    DrawSceneBucket(kBucket_PostPrim);
    if (view)
        view->RunPostProcess(~kLatePostEffects);
    ape::world::DrawWorldAfterInstances();
    if (view)
        view->RunPostProcess(kLatePostEffects);
    DrawOcclusionQueriesForEye();
    DrawSceneBucket(kBucket_UI);
}

// @func 0x005170B8 DrawPassScene
// A view drawing into the back buffer first finishes the back buffer's
// resolve and restores its viewport. Then the opaque buckets, the ink
// outlines, the blended buckets, the UI, the immediate draw list and the
// post primitives, and finally every post-processing effect of the view.
void DrawPassScene()
{
    AglRenderTarget* view = GetRenderingView();
    if (view && view->surface == GetBackBuffer()) {
        FinishBackBufferResolve();
        SetViewportRect(view->viewport);
    }
    DrawSceneBucket(kBucket_Opaque);
    DrawSceneBucket(kBucket_Panorama);
    DrawSceneBucket(kBucket_PreShadow);
    DrawSceneBucket(kBucket_PostShadow1);
    DrawSceneBucket(kBucket_PostShadow2);
    GetOutlineSystem().Draw();
    DrawSceneBucket(kBucket_Translucent0);
    DrawSceneBucket(kBucket_Translucent1);
    DrawSceneBucket(kBucket_Translucent2);
    DrawSceneBucket(kBucket_ZTranslucent);
    DrawSceneBucket(kBucket_Effects1);
    DrawSceneBucket(kBucket_UI);
    ReplayMainDrawList();
    DrawSceneBucket(kBucket_PostPrim);
    if (view)
        view->RunPostProcess(kAllPostEffects);
}

// @func 0x0051A6A0 DrawViewScene
void DrawViewScene()
{
    const AglRenderTarget* view = GetRenderingView();
    if (!view || view->pass == 0)
        DrawScene();
    else
        DrawPassScene();
}

} // namespace agl
