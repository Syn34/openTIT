// openTIT - Agl stencil shadows: shared geometry and settings.
#include "agl/AglStencilShadow.h"

#include "agl/AglDrawBucket.h"
#include "agl/AglDrawList.h"
#include "agl/AglInit.h"
#include "agl/AglParticleEmitter.h"
#include "agl/AglRenderQueue.h"
#include "agl/AglPostProc.h"
#include "agl/AglPostProcShaders.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglShader.h"
#include "agl/AglState.h"
#include "agl/AglVideo.h"
#include "ape/memory/ApeMem.h"

#include <cmath>

namespace agl {

namespace {

AglStencilShadowSettings g_settings;
int32_t g_renderSettingInt = 0;        // 0x00F66FC8
float g_renderSettingFloat = 0.0f;     // 0x00F66FCC
AglRenderHook* g_renderHook = nullptr; // 0x00F66FD0
bool g_renderHookEnabled = false;      // 0x00F66FD4

constexpr float kPi = 3.14159265f;
constexpr float kTwoPi = 6.28318531f;

// Wraps an angle into [-pi, pi).
float WrapAngle(float a)
{
    const float bias = a < 0.0f ? -kPi : kPi;
    const float shifted = bias + a;
    return shifted - static_cast<float>(static_cast<int64_t>(shifted / kTwoPi)) * kTwoPi - bias;
}

// Parabolic sine approximation with one refinement step (valid on [-pi, pi]).
float ParabolicSin(float a)
{
    const float y = a * 1.2732395f - a * 0.40528473f * std::fabs(a);
    return (y * std::fabs(y) - y) * 0.225f + y;
}

} // namespace

AglStencilShadowSettings& GetStencilShadowSettings()
{
    return g_settings;
}

// @func 0x005275C0 SetStencilShadowConeAngle
void SetStencilShadowConeAngle(float degrees)
{
    g_settings.coneCos = ape::FastCos(degrees * 0.017453292f);
}

// @func 0x00527608 SetStencilShadowIntensity
void SetStencilShadowIntensity(float intensity)
{
    g_settings.intensity = intensity < 0.0f ? 0.0f : (intensity > 1.0f ? 1.0f : intensity);
}

// @func 0x005271F8 BuildStencilShadowCircle
void BuildStencilShadowCircle()
{
    for (int i = 0; i < 8; ++i) {
        const float a = WrapAngle(static_cast<float>(i) * 45.0f * 0.017453292f);
        float b = a + 1.5707964f;
        if (b > kPi)
            b -= kTwoPi;
        g_settings.circle[i] = { -ParabolicSin(a) * 0.5f, 0.0f, ParabolicSin(b) * 0.5f, 0.0f };
    }
}

// @func 0x0052730C InitStencilShadowQuad
void InitStencilShadowQuad()
{
    static const AglVertexStream kStreams[] = {
        { 0, static_cast<uint8_t>(gpu::VertexAttribType::Float), 3, 0, 0, false },
        { 0, 0, 0, 0, 0, false },
    };
    VertexDeclInit(&g_settings.quadDecl, kStreams, 12);
    MemBlockAlloc(&g_settings.quad, g_settings.quadDecl.stride * 4, 0x80, gpu::MemoryLocation::Local, 2);
    if (auto* v = static_cast<float*>(g_settings.quad.data)) {
        // Triangle strip over clip space: top left, bottom left, top right, bottom right.
        const float quad[12] = { -1.0f, 1.0f, 0.0f, -1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, -1.0f, 0.0f };
        for (int i = 0; i < 12; ++i)
            v[i] = quad[i];
    }
}

std::vector<AglStencilShadowGroup*>& GetStencilShadowGroups()
{
    static std::vector<AglStencilShadowGroup*> groups;   // 0x010DFA24
    return groups;
}

// @func 0x005084CC ReleaseStencilShadowGroup
void ReleaseStencilShadowGroup(AglStencilShadowGroup* group)
{
    if (--group->refCount > 0)
        return;

    if (!group->active) {
        std::vector<AglStencilShadowGroup*>& groups = GetStencilShadowGroups();
        for (size_t i = 0; i < groups.size(); ++i) {
            if (groups[i] == group) {
                // Unordered removal: the last entry takes the free slot.
                groups[i] = groups.back();
                groups.pop_back();
                break;
            }
        }
    }

    while (AglStencilShadowEdges* block = group->edges) {
        group->edges = block->next;
        if (AglStencilShadowEdgeData* data = block->data) {
            ape::MemFree(data->positions);
            ape::MemFree(data->indices);
            if (data->faceNormals)
                ape::MemFree(data->faceNormals);
            if (data->posedPositions)
                ape::MemFree(data->posedPositions);
            delete data;
            block->data = nullptr;
        }
        delete block;
    }
    delete group;
}

std::vector<AglStencilShadowCaster>& GetStencilShadowCasters()
{
    static std::vector<AglStencilShadowCaster> casters;
    return casters;
}

void FreeStencilShadowQuad()
{
    MemBlockFree(&g_settings.quad);
}

// @func 0x00527484 InitStencilShadowSystem
void InitStencilShadowSystem()
{
    InitStencilShadowQuad();
    BuildStencilShadowCircle();
    auto* group = new AglStencilShadowGroup();
    GetStencilShadowGroups().push_back(group);
    group->active = true;
    group->edges = new AglStencilShadowEdges();
}

// @func 0x00527650 SetRenderSettingInt
void SetRenderSettingInt(int32_t value)
{
    g_renderSettingInt = value;
}

// @func 0x0052765C SetRenderSettingFloat
void SetRenderSettingFloat(float value)
{
    g_renderSettingFloat = value;
}

// @func 0x00527668 SetRenderHook
void SetRenderHook(AglRenderHook* hook)
{
    g_renderHook = hook;
    hook->OnInstall();
}

void SetRenderHookEnabled(bool enabled)
{
    g_renderHookEnabled = enabled;
}

// @func 0x005176F8 CallRenderHook
void CallRenderHook()
{
    if (g_renderHookEnabled && g_renderHook)
        g_renderHook->OnFrame();
}

void EndRenderHookFrame()
{
    if (g_renderHookEnabled && g_renderHook)
        g_renderHook->OnRenderEnd();
}

AglRenderHook* GetRenderHook()
{
    return g_renderHook;
}

void DestroyRenderHook()
{
    delete g_renderHook;
    g_renderHook = nullptr;
}

bool IsRenderHookEnabled()
{
    return g_renderHookEnabled;
}

// @func 0x00517FB8 ComposeStencilShadows
// Lays the half resolution shadow buffer over the view: the copy pass with
// additive colour (source weighted one, destination by the source alpha),
// alpha left alone.
void ComposeStencilShadows()
{
    BindViewTargets();
    gpu::CommandList& cmd = Cmd();
    cmd.InvalidateTextureCache(gpu::TextureCacheKind::Fragment);
    BindPassPrograms(GetPassShaders().copy);
    ApiBegin2DPass(false, 0);
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::One, gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::One,
                     gpu::BlendFactor::SrcAlpha);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    cmd.SetColorMask(gpu::kColorMask_RGB);
    ApiBindTexture(&GetPostProcBuffers().halfImage, 0, 1);
    ApiCommitDrawState();
    ApiSetDefault3DState();
    cmd.SetColorMask(gpu::kColorMask_All);
}

// @func 0x005181E0 DownsampleShadowDepth
// Copies the depth of the eye being drawn into the half resolution depth
// buffer the stencil shadows are drawn against: the depth down sampling
// pass writes depth only (no colour, no blending, no stencil, no culling,
// depth test always).
void DownsampleShadowDepth()
{
    static const float kTexelOffset[4] = { 0.0f, 0.0f, 0.0f, 0.0f };   // 0x010F0C90
    const AglTextureImage* depth = GetEyeDepthImage();
    SetRenderTargets(GetPostProcBuffers().halfDepth, nullptr, 0);
    BindPassPrograms(GetPassShaders().downSampleDepth);

    gpu::CommandList& cmd = Cmd();
    const bool depthBound = GetRenderState().depthEnabled;
    cmd.SetVertexProgramConstants(1, 4, kTexelOffset);
    cmd.SetBlendEnable(false);
    cmd.SetAlphaTestEnable(false);
    cmd.SetDepthMask(depthBound);
    cmd.SetDepthTestEnable(depthBound);
    cmd.SetDepthFunc(gpu::CompareFunc::Always);
    cmd.SetStencilTestEnable(false);
    cmd.SetCullFaceEnable(false);
    cmd.SetColorMask(0);
    ApiBindTexture(depth, 0, 0);
    ApiCommitDrawState();
    ApiSetDefault3DState();
    InvalidateRenderState();
    cmd.SetColorMask(gpu::kColorMask_All);
}

// @func 0x00518490 BeginStencilShadowPass
// Starts the stencil shadow pass (GPU time stamp 0x7FA): the half
// resolution depth is filled and the half resolution shadow buffer cleared
// to opaque black with blending on. NOTE: while skipping is allowed the
// pass only runs when its GPU time was over budget, as on the console.
void BeginStencilShadowPass()
{
    AglStereoLayout& budget = GetStencilShadowBudget();
    UpdateStereoLayout(budget);
    if (!IsStencilShadowSkipAllowed() || budget.overBudget) {
        DownsampleShadowDepth();
        SetColorTarget(GetPostProcBuffers().halfSurface, 0);
        Cmd().InvalidateTextureCache(gpu::TextureCacheKind::Fragment);
        ClearTargets(1.0f, gpu::kClear_Color, 0xFF000000u, 0, 0xFF);
        Cmd().SetBlendEnable(true);
    }
    Cmd().SetTimeStamp(0x7FA);
}

// @func 0x00518180 EndStencilShadowPass
// Ends the pass (time stamp 0x7FB) and lays the shadows over the view,
// unless the pass was skipped.
void EndStencilShadowPass()
{
    Cmd().SetTimeStamp(0x7FB);
    if (IsStencilShadowSkipAllowed() && !GetStencilShadowBudget().overBudget)
        return;
    ComposeStencilShadows();
    InvalidateRenderState();
}

// @func 0x00518574 ResolveBackBufferAfterEmitters
void ResolveBackBufferAfterEmitters()
{
    const AglRenderTarget* view = GetRenderingView();
    AglRenderSurface* backBuffer = GetBackBuffer();
    // (field_94's sign bit: the frame is being drawn into the resolve copy)
    if (!view || !backBuffer || view->surface != backBuffer || backBuffer->field_94 < 0)
        return;
    ResolveBackBuffer(3);   // colour and depth
    FinishBackBufferResolve();
    SetViewportRect(view->viewport);
    InvalidateMaterialStateCache();
}

// @func 0x0051A918 DrawHudScene
// NOTE: the console waits for the SPU particle jobs (0x010DDC00) before the
// mesh emitters and replays the draw list with an identity transform
// context.
void DrawHudScene()
{
    constexpr int kUiBucket = 12;        // creation order of CreateSceneBuckets
    constexpr int kPostPrimBucket = 13;
    ClearTargets(1.0f, gpu::kClear_Depth, 0xFFFFFFFFu, 0, 0xFF);
    if (AglDrawBucket* ui = GetSceneBucket(kUiBucket))
        ui->Draw();
    DrawMeshEmitters();
    DrawSpriteEmitters(3);
    ReplayMainDrawList();
    if (AglDrawBucket* postPrim = GetSceneBucket(kPostPrimBucket))
        postPrim->Draw();
}

// Hooks of the game's scene draw (0x003E3428) that the shipped build left
// empty. NOTE: their purpose is not known; the first two run right after
// the scene's clear, the third after the opaque buckets.
// @func 0x00518E64 SceneDrawBeginHook
void SceneDrawBeginHook() {}
// @func 0x00518E60 SceneDrawSetupHook
void SceneDrawSetupHook() {}
// @func 0x00517FA8 SceneDrawOpaqueDoneHook
void SceneDrawOpaqueDoneHook() {}

} // namespace agl
