// openTIT - Agl post-process chain: the screen effects applied after a render target's scene.
#include "agl/AglPostProc.h"
#include "ape/sys/ApeGeometry.h"
#include "agl/AglPrimitives.h"

#include "agl/AglColors.h"
#include "agl/AglDisplay.h"
#include "agl/AglInit.h"
#include "agl/AglState.h"
#include "agl/AglTexture.h"
#include "agl/AglVideo.h"
#include "agl/AglDrawBucket.h"
#include "agl/AglRenderQueue.h"
#include "agl/AglRenderTarget.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeFrameClock.h"
#include "agl/AglPostProcShaders.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"

#include "ape/core/ApeString.h"

#include <algorithm>
#include <cmath>

namespace agl {

// --- effect base ---------------------------------------------------------

AglPostProcEffect::AglPostProcEffect(const char* effectName)
    : name(effectName), nameHash(effectName ? ape::HashNameNoCase(effectName) : 0)
{
}

// @func 0x007A1668 AglPostProcEffect::~AglPostProcEffect
// @func 0x007A1678 AglPostProcEffect::~AglPostProcEffect (deleting)
AglPostProcEffect::~AglPostProcEffect() = default;

// @func 0x0051F09C AglFadingEffect::SetEnabled
void AglFadingEffect::SetEnabled(bool on)
{
    if (on) {
        enabled = true;
        fadeTimer = 0.0f;
        fadingOut = false;
        fadingIn = true;
        return;
    }
    // Disabling starts the fade-out (once).
    if (!fadingOut && enabled) {
        fadingOut = true;
        fadeTimer = fadeTime;
    }
}

// @func 0x0051F160 AglFadingEffect::UpdateFade
void AglFadingEffect::UpdateFade(float dt)
{
    if (!fadingOut)
        return;
    fadeTimer -= dt;
    if (fadeTimer <= 0.0f) {
        enabled = false;
        fadingOut = false;
    }
}

// @func 0x0051F3C0 AglOwningEffect::~AglOwningEffect
// @func 0x0051F4B0 AglOwningEffect::~AglOwningEffect (copy 2)
// @func 0x0051F42C AglOwningEffect::~AglOwningEffect (deleting)
AglOwningEffect::~AglOwningEffect()
{
    if (resource)
        resource->Release();
}

// --- thermal vision ------------------------------------------------------

// @func 0x0051F708 AglThermalVisionBase::AglThermalVisionBase
AglThermalVisionBase::AglThermalVisionBase()
    : AglPostProcEffect(nullptr)
{
}

// Index of the thermal vision bucket in the scene buckets (creation order of
// CreateSceneBuckets; 0x010DDAD0 on the console).
constexpr int kThermalVisionBucket = 16;

// @func 0x0054664C AglThermalVisionEffect::Apply
void AglThermalVisionEffect::Apply()
{
    if (!IsActive())
        return;
    static bool s_defaultsSet = false;   // 0x00F67A02
    if (!s_defaultsSet) {
        s_defaultsSet = true;
        AglTexture* fallback = GetDefaultTexture(0);
        void** textures[3] = {&field_14, &field_18, &field_1C};
        for (void** texture : textures)
            if (!*texture)
                *texture = fallback;
    }
    AglTexture* display = CreateDisplayTexture();
    field_14 = display;
    if (!display)
        return;
    NextNoiseOffset(noiseOffset);
    DrawPasses();
    // The hot and cool objects glow on top of the tinted frame.
    if (AglDrawBucket* thermalObjects = GetSceneBucket(kThermalVisionBucket))
        thermalObjects->Draw();
    InvalidateRenderState();
}

// @func 0x00545B60 AglThermalVisionEffect::DrawPasses
void AglThermalVisionEffect::DrawPasses()
{
    static const float kZero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };   // 0x01164BC0
    gpu::CommandList& cmd = Cmd();

    // The frame drawn so far becomes the source image.
    AglTexture* frame = static_cast<AglTexture*>(field_14);
    if (const AglSurface* target = GetRenderState().colorTargets[0])
        CopySurfaceRect(&frame->image, target, 0, 0, target->width, target->height);

    const AglPassShaders& shaders = GetPassShaders();
    BindPassPrograms(AglShaderPair{ shaders.thermalVisionVP, shaders.thermalVisionFP[field_20 ? 1 : 0] });
    cmd.SetVertexProgramConstants(0, 4, kZero);
    const float noise[4] = { noiseOffset[0], noiseOffset[1], gridSize[0], gridSize[1] };
    cmd.SetVertexProgramConstants(1, 4, noise);

    constexpr float kByteToUnit = 1.0f / 255.0f;
    const float tint[4] = { color[0] * kByteToUnit, color[1] * kByteToUnit, color[2] * kByteToUnit,
                            color[3] * kByteToUnit };
    const float vision[4] = { field_30, field_34[0], field_34[1], field_34[2] };
    const float noiseParams[4] = { field_50[0], field_50[1], field_58[0], field_58[1] };
    const float scanLines[4] = { field_60[0], field_60[1], field_68, field_6C };
    SetShaderConstant(0, tint);         // gps_vColorTint
    SetShaderConstant(1, vision);       // gps_vVisionParams
    SetShaderConstant(2, noiseParams);  // gps_vNoiseParams
    SetShaderConstant(3, scanLines);    // gps_vScanLineParams

    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::OneMinusSrcAlpha, gpu::BlendFactor::SrcAlpha,
                     gpu::BlendFactor::OneMinusSrcAlpha);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    Begin2DPass(false, 0);

    // Frame and overlay clamp with the second sampler's filter; the noise
    // tiles (repeats in s and t) with the first one's.
    BindTexture(&frame->image, 0, 1);
    if (const AglTexture* noiseTexture = static_cast<const AglTexture*>(field_1C)) {
        BindTexture(&noiseTexture->image, 1, 0);
        cmd.SetTextureAddress(1, gpu::TextureWrap::Wrap, gpu::TextureWrap::Wrap, gpu::TextureWrap::ClampToEdge, 0,
                              0, 0);
    }
    if (const AglTexture* overlay = static_cast<const AglTexture*>(field_18))
        BindTexture(&overlay->image, 2, 1);
    CommitDrawState();
    SetDefault3DState();
}

// --- screen warp -----------------------------------------------------------

// @func 0x0051F1C0 AglScreenWarpEffect::AglScreenWarpEffect
AglScreenWarpEffect::AglScreenWarpEffect()
    : AglOwningEffect("ScreenWarp")
{
    const AglDisplaySettings& display = GetDisplaySettings();
    std::copy(kColorWhite, kColorWhite + 4, color);
    field_166C = 1;
    corner[0] = 0.0f;
    corner[1] = 0.0f;
    const float width = display.width;
    const float height = display.height;
    rect[0] = width;
    rect[1] = 0.0f;
    rect[2] = width;
    rect[3] = height;
    rect[4] = 0.0f;
    rect[5] = height;
    SetGridSize(8, 8);
    field_1650 = 0;
    amplitude[0] = 0.0f;
    amplitude[1] = 0.0f;
    strength[0] = 1.0f;
    strength[1] = 1.0f;
}

// @func 0x0051F520 AglScreenWarpEffect::SetGridSize
void AglScreenWarpEffect::SetGridSize(uint8_t newColumns, uint8_t newRows)
{
    columns = std::min<uint8_t>(newColumns, kMaxGrid);
    rows = std::min<uint8_t>(newRows, kMaxGrid);
    // One triangle strip over the whole grid: each row zig-zags between
    // the vertices of the row above (top) and its own (bottom); rows are
    // joined with two degenerate indices.
    indexCount = 0;
    uint16_t top = static_cast<uint16_t>(columns + 1);
    uint16_t bottom = 0;
    for (uint8_t r = 0; r < rows; ++r) {
        uint16_t lastBottom = bottom;
        for (uint8_t c = 0; c <= columns; ++c) {
            lastBottom = bottom;
            indices[indexCount++] = top++;
            indices[indexCount++] = bottom++;
        }
        indices[indexCount++] = lastBottom;
        indices[indexCount++] = top;
    }
    // The last row needs no join.
    indexCount = static_cast<uint16_t>(indexCount - 2);
}

// @func 0x00545A38 AglScreenWarpEffect::Apply
void AglScreenWarpEffect::Apply()
{
    if (!enabled || field_166C)
        return;
    // The area spanned from the bottom left corner must not be empty.
    const float acrossX = rect[2] - rect[4];
    const float acrossY = rect[3] - rect[5];
    const float upX = corner[0] - rect[4];
    const float upY = corner[1] - rect[5];
    if (std::fabs(std::sqrt(acrossX * acrossX + acrossY * acrossY) * std::sqrt(upX * upX + upY * upY)) < 1e-5f)
        return;
    static bool s_gridBuilt = false;   // 0x01151A00
    if (!s_gridBuilt) {
        // The GPU grid is twice as wide and one and a half times as tall.
        columns = uint8_t(columns * 2);
        lastColumn = uint8_t(columns - 1);
        rows = uint8_t((rows * 6) >> 2);
        lastRow = uint8_t(rows - 1);
        BuildGrid();
        s_gridBuilt = true;
    }
    UpdateGrid();
    DrawGrid();
    bufferIndex ^= 1;
}

namespace {

// One grid vertex (0x18 bytes): screen position, colour and frame copy
// coordinates, the layout of the debug vertex declaration.
struct WarpVertex {
    float position[3];
    uint8_t color[4];
    float uv[2];
};
static_assert(sizeof(WarpVertex) == 0x18, "warp vertices use the debug vertex layout");

// The engine's quick sine for angles in [-pi, pi]: a parabola refined once.
float WarpSin(float angle)
{
    float y = angle * 1.27323954f - 0.405284735f * angle * std::fabs(angle);
    return 0.225f * (y * std::fabs(y) - y) + y;
}

float WrapToPi(float angle)
{
    constexpr float kPi = 3.14159265f;
    constexpr float kTwoPi = 6.28318531f;
    const float offset = angle >= 0.0f ? kPi : -kPi;
    const float shifted = angle + offset;
    return shifted - std::trunc(shifted / kTwoPi) * kTwoPi - offset;
}

} // namespace

// @func 0x00544B4C AglScreenWarpEffect::BuildGrid
// The index buffer is one triangle strip: each row of quads zig-zags
// between the vertices of the next row and its own, and rows are joined
// with two degenerate indices.
void AglScreenWarpEffect::BuildGrid()
{
    if (gridBuilt)
        return;
    gridBuilt = true;
    gridVertexCount = uint32_t(columns) * rows;
    const uint32_t vertexBytes = gridVertexCount * uint32_t(sizeof(WarpVertex));
    MemBlockAlloc(&blocks[0], vertexBytes, 0x80, gpu::MemoryLocation::Main, 2);
    MemBlockAlloc(&blocks[1], vertexBytes, 0x80, gpu::MemoryLocation::Main, 2);
    gridIndexCount = 2u * columns * rows + 2u * rows - 2u * columns - 4u;
    MemBlockAlloc(&blocks[2], gridIndexCount * 2, 0x80, gpu::MemoryLocation::Main, 2);

    auto* out = static_cast<uint16_t*>(blocks[2].data);
    uint16_t next = columns;   // first vertex of the next row
    uint16_t own = 0;          // first vertex of this row
    for (uint32_t row = 0; row < lastRow; ++row) {
        for (uint32_t c = 0; c < columns; ++c) {
            *out++ = next++;
            *out++ = own++;
        }
        if (row != uint32_t(lastRow) - 1) {
            *out++ = uint16_t(own - 1);
            *out++ = next;
        }
    }
}

// @func 0x00544E08 AglScreenWarpEffect::UpdateGrid
// Positions run from the top left corner across to rect[0] and down to
// rect[5] (screen pixels, at the near plane); the frame copy coordinates do
// the same in display units. Inner vertices move their coordinates by
// amplitude / grid size times the quick sine of
// (row fraction * pi + column fraction) * time * strength.x across, and the
// quick cosine of (column fraction * pi + row fraction) * time * strength.y
// down.
void AglScreenWarpEffect::UpdateGrid()
{
    auto* vertex = static_cast<WarpVertex*>(blocks[bufferIndex & 1].data);
    const AglDisplaySettings& display = GetDisplaySettings();
    const float width = display.width;
    const float height = display.height;
    const float stepX = (rect[0] - corner[0]) / float(lastColumn);
    const float stepY = (rect[5] - corner[1]) / float(lastRow);
    const float u0 = corner[0] / width;
    const float v0 = corner[1] / height;
    const float stepU = (rect[0] / width - u0) / float(lastColumn);
    const float stepV = (rect[5] / height - v0) / float(lastRow);
    const float depth = -GetRenderingView()->zNear;
    const float swayX = amplitude[0] / float(columns);
    const float swayY = amplitude[1] / float(rows);
    const float time = GetAnimationClock().time;
    constexpr float kPi = 3.14159265f;
    constexpr float kHalfPi = 1.57079633f;
    constexpr float kTwoPi = 6.28318531f;

    for (uint32_t r = 0; r < rows; ++r) {
        for (uint32_t c = 0; c < columns; ++c, ++vertex) {
            vertex->position[0] = corner[0] + float(c) * stepX;
            vertex->position[1] = corner[1] + float(r) * stepY;
            vertex->position[2] = depth;
            float du = 0.0f;
            float dv = 0.0f;
            if (c != 0 && r != 0 && c != lastColumn && r != lastRow) {
                const float across = float(c) / float(lastColumn);
                const float down = float(r) / float(lastRow);
                du = swayX * WarpSin(WrapToPi((down * kPi + across) * time * strength[0]));
                float angle = WrapToPi((across * kPi + down) * time * strength[1]) + kHalfPi;
                if (angle > kPi)
                    angle -= kTwoPi;
                dv = swayY * WarpSin(angle);
            }
            vertex->uv[0] = u0 + float(c) * stepU + du;
            vertex->uv[1] = v0 + float(r) * stepV + dv;
            std::copy(color, color + 4, vertex->color);
        }
    }
}

// @func 0x0054522C AglScreenWarpEffect::DrawGrid
// The warp programs draw the grid with an orthographic projection of the
// view's viewport, without blending, depth or culling, over the frame copy
// (linear filtered).
void AglScreenWarpEffect::DrawGrid()
{
    BindPassPrograms(GetPassShaders().warp);
    const AglRenderTarget* view = GetRenderingView();
    const uint16_t* viewport = view->viewport;
    ape::Matrix44 ortho;
    ape::MatrixOrtho(float(viewport[0]), float(viewport[0]) + float(viewport[2]),
                     float(viewport[1]) + float(viewport[3]), float(viewport[1]), view->zNear, view->zFar, ortho);
    float constants[16];
    for (int row = 0; row < 4; ++row) {
        const float* m = &ortho.rows[row].x;
        for (int col = 0; col < 4; ++col)
            constants[col * 4 + row] = m[col];
    }
    gpu::CommandList& cmd = Cmd();
    cmd.SetVertexProgramConstants(0, 16, constants);
    cmd.SetBlendEnable(false);
    cmd.SetDepthTestEnable(false);
    cmd.SetDepthMask(false);
    cmd.SetAlphaTestEnable(false);
    cmd.SetCullFaceEnable(false);

    BindTexture(CopyFrameToDisplayImage(), 0, 1);
    BindVertexArrays(GetDebugVertexDecl(true), blocks[bufferIndex & 1].Ptr());
    CommitFragmentProgram();
    cmd.DrawIndexArray(gpu::PrimitiveType::TriangleStrip, gridIndexCount, gpu::IndexType::U16, blocks[2].Ptr());
}

// --- motion trail ------------------------------------------------------------

// @func 0x0051EF28 AglMotionTrailEffect::AglMotionTrailEffect
AglMotionTrailEffect::AglMotionTrailEffect()
    : AglFadingEffect(nullptr)
{
    constexpr float kFrameTime = 0.016f;
    constexpr float kDecay = 0.75f;          // trail intensity kept per frame
    constexpr float kVisible = 0.05f;        // intensity below which the trail is gone
    const float step = std::max(std::min(0.1f, kFrameTime), kFrameTime);
    timeStep = step;
    // The fade-out lasts as many frames as the trail takes to decay.
    uint16_t frames = 0;
    float intensity = 1.0f;
    for (; frames < 60; ++frames) {
        intensity *= kDecay;
        if (intensity < kVisible)
            break;
    }
    fadeTime = static_cast<float>(frames) * timeStep;
    fadeTimer = 0.0f;
    fadingOut = false;
    fadingIn = false;
}

// @func 0x00544870 AglMotionTrailEffect::Apply
// Shows last frame's trail, then turns the time since into fixed steps: the
// trail position moves towards the target one step at a time and every
// step draws the screen motion of that move. Time beyond the longest step
// is dropped by moving the starting point forward first.
void AglMotionTrailEffect::Apply()
{
    if (!IsActive())
        return;
    const float dt = ape::GetFrameClock().deltaTime;
    UpdateFade(dt);
    Init();
    SelectEyeBuffers();
    Render();

    accumulatedTime += dt;
    if (accumulatedTime > field_1C) {
        const float skipped = (accumulatedTime - field_1C) / accumulatedTime;
        for (int i = 0; i < 3; ++i)
            position[i] += (targetPosition[i] - position[i]) * skipped;
    }
    bool firstStep = true;
    while (accumulatedTime > timeStep) {
        const float t = timeStep / accumulatedTime;
        const ape::Vec3 from = { position[0], position[1], position[2], 0.0f };
        const ape::Vec3 to = { position[0] + (targetPosition[0] - position[0]) * t,
                               position[1] + (targetPosition[1] - position[1]) * t,
                               position[2] + (targetPosition[2] - position[2]) * t, 0.0f };
        float screenTo[4];
        float screenFrom[4];
        GetRenderingView()->WorldToScreen(screenTo, to);
        GetRenderingView()->WorldToScreen(screenFrom, from);
        const float delta[4] = { screenTo[0] - screenFrom[0], screenTo[1] - screenFrom[1], 0.0f, 0.0f };
        DrawStep(delta, firstStep);
        firstStep = false;
        accumulatedTime -= timeStep;
        position[0] = to.x;
        position[1] = to.y;
        position[2] = to.z;
    }
    BindViewTargets();
}

// @func 0x00543AAC AglMotionTrailEffect::SelectEyeBuffers
void AglMotionTrailEffect::SelectEyeBuffers()
{
    AglPostProcBuffers& buffers = GetPostProcBuffers();
    const bool rightEye = GetStereoMode() == kAglStereo_Right;
    images[0] = &buffers.eighthImages[rightEye ? 1 : 0];
    targets[0] = buffers.eighthViews[rightEye ? 1 : 0];
    if (!GetDisplaySettings().stereoOutput)
        return;
    if (rightEye) {
        fadingIn = savedRestart;
        std::copy(savedPosition, savedPosition + 3, position);
        std::copy(savedTarget, savedTarget + 3, targetPosition);
        accumulatedTime = savedAccumulated;
    } else {
        savedRestart = fadingIn;
        std::copy(position, position + 3, savedPosition);
        std::copy(targetPosition, targetPosition + 3, savedTarget);
        savedAccumulated = accumulatedTime;
    }
}

// @func 0x00543C44 AglMotionTrailEffect::Render
// A freshly enabled trail first empties its history and starts at the
// target. The history is then blended over the view, scaled by field_70.
void AglMotionTrailEffect::Render()
{
    static const float kZero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };   // 0x01164BC0
    gpu::CommandList& cmd = Cmd();
    if (fadingIn) {
        SetRenderTargets(nullptr, targets[current], 0);
        cmd.SetClearColor(0);
        cmd.SetClearDepthStencil(0xFFFFFF00u);
        cmd.SetStencilMask(0xFF);
        cmd.ClearSurface(gpu::kClear_Color);
        cmd.SetStencilMask(GetRenderState().stencilFront.writeMask);
        std::copy(targetPosition, targetPosition + 3, position);
        fadingIn = false;
    }
    BindViewTargets();
    BindPassPrograms(GetPassShaders().copyScale);
    cmd.SetVertexProgramConstants(0, 4, kZero);
    SetShaderConstant(0, field_70);
    Begin2DPass(false, 0);
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::OneMinusSrcAlpha, gpu::BlendFactor::SrcAlpha,
                     gpu::BlendFactor::OneMinusSrcAlpha);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    BindTexture(images[current], 0, 1);
    CommitDrawState();
    SetDefault3DState();
}

// @func 0x00543F40 AglMotionTrailEffect::CopyDepth
// A point sampled stretch of the eye's depth image into the trail depth.
void AglMotionTrailEffect::CopyDepth()
{
    const AglTextureImage* source = GetEyeDepthImage();
    if (!source || !source->surface || !depth)
        return;
    gpu::cmd::ScaleImage scale{};
    scale.dst = depth->Ptr();
    scale.dstPitch = depth->pitch;
    scale.dstWidth = depth->width;
    scale.dstHeight = depth->height;
    scale.src = source->surface->Ptr();
    scale.srcPitch = source->surface->pitch;
    scale.srcWidth = source->surface->width;
    scale.srcHeight = source->surface->height;
    scale.bytesPerPixel = 4;
    scale.filter = false;
    Cmd().ScaleImage(scale);
}

namespace {

// Index of the motion trail bucket in the scene buckets (creation order of
// CreateSceneBuckets; 0x010DDACC on the console).
constexpr int kMotionTrailBucket = 15;

// The trail passes draw the plain full screen quad over everything and
// sample their history with a transparent border.
void SetTrailPassState(const AglTextureImage* history)
{
    gpu::CommandList& cmd = Cmd();
    cmd.SetBlendEnable(false);
    cmd.SetAlphaTestEnable(false);
    cmd.SetDepthMask(false);
    cmd.SetDepthTestEnable(false);
    cmd.SetStencilTestEnable(false);
    cmd.SetCullFaceEnable(false);
    BindTexture(history, 0, 1);
    cmd.SetTextureAddress(0, gpu::TextureWrap::Border, gpu::TextureWrap::Border, gpu::TextureWrap::ClampToEdge, 0,
                          0, 0);
    CommitDrawState();
    SetDefault3DState();
}

} // namespace

// @func 0x00544120 AglMotionTrailEffect::DrawStep
// 1. the current history, shifted back along the motion and scaled by
//    'tint', goes into the other buffer;
// 2. when the motion is long enough the motion trail bucket is drawn into
//    it against the trail depth (filled on the frame's first step);
// 3. the other buffer is smeared along the motion back into the current one.
void AglMotionTrailEffect::DrawStep(const float screenDelta[4], bool firstStep)
{
    const uint32_t other = current ^ 1;
    gpu::CommandList& cmd = Cmd();

    SetRenderTargets(nullptr, targets[other], 0);
    cmd.SetClearColor(0);
    cmd.SetClearDepthStencil(0xFFFFFF00u);
    cmd.SetStencilMask(0xFF);
    cmd.ClearSurface(gpu::kClear_Color);
    cmd.SetStencilMask(GetRenderState().stencilFront.writeMask);
    BindPassPrograms(GetPassShaders().copyScale);
    const float shift[4] = { 0.0f, 0.0f, -screenDelta[0] * field_80, -screenDelta[1] * field_80 };
    cmd.SetVertexProgramConstants(0, 4, shift);
    SetShaderConstant(0, tint);
    SetTrailPassState(images[current]);

    const float moved = screenDelta[0] * screenDelta[0] + screenDelta[1] * screenDelta[1];
    if (moved > field_88) {
        if (firstStep)
            CopyDepth();
        InvalidateRenderState();
        SetRenderTargets(depth, targets[other], 0);
        cmd.InvalidateTextureCache(gpu::TextureCacheKind::Fragment);
        if (AglDrawBucket* trailObjects = GetSceneBucket(kMotionTrailBucket))
            trailObjects->Draw();
    }

    const float velocity[4] = { screenDelta[0] * field_84, screenDelta[1] * field_84, screenDelta[2] * field_84,
                                screenDelta[3] * field_84 };
    SetRenderTargets(nullptr, targets[current], 0);
    BindPassPrograms(GetPassShaders().motionTrailSmear);
    SetShaderConstant(0, velocity);
    SetTrailPassState(images[other]);
}

// @func 0x00543BAC AglMotionTrailEffect::Init
void AglMotionTrailEffect::Init()
{
    static bool initialised = false;
    if (!initialised) {
        initialised = true;
        LoadTuning();
    }
}

// @func 0x00543C04 AglMotionTrailEffect::LoadTuning
// Takes the work buffers: the eighth resolution depth, the first eighth
// buffer and the first quarter buffer viewed at eighth size.
void AglMotionTrailEffect::LoadTuning()
{
    AglPostProcBuffers& buffers = GetPostProcBuffers();
    depth = buffers.eighthDepthView;
    targets[0] = buffers.eighthViews[0];
    images[0] = &buffers.eighthImages[0];
    targets[1] = buffers.eighthOfQuarterView;
    images[1] = &buffers.eighthOfQuarterImage;
}

// --- god rays, blur, depth of field ---------------------------------------

// @func 0x005428B0 AglGodRaysEffect::Init
void AglGodRaysEffect::Init()
{
    static bool initialised = false;
    if (!initialised) {
        initialised = true;
        LoadTuning();
    }
}

// @func 0x00542908 AglGodRaysEffect::LoadTuning
// Takes the work buffers: the quarter resolution depth and quarter buffers
// 0, 2 and 3 with their texture images.
void AglGodRaysEffect::LoadTuning()
{
    AglPostProcBuffers& buffers = GetPostProcBuffers();
    depth = buffers.quarterDepth;
    const int used[3] = { 0, 2, 3 };
    for (int i = 0; i < 3; ++i) {
        targets[i] = buffers.quarterViews[used[i]];
        images[i] = &buffers.quarterImages[used[i]];
    }
}

namespace {
bool g_blurInitialised = false;         // 0x00F679FC
bool g_dofInitialised = false;          // 0x00F679FE
bool g_bloomNoiseTuningLoaded = false;  // 0x00F679FF
}

// @func 0x0053E164 AglBlurEffect::Init
void AglBlurEffect::Init()
{
    g_blurInitialised = true;
}

namespace {

// Starts a full screen pass drawing into 'target' with 'pair' (inlined into
// every effect pass on the console).
void BeginPostPass(const AglSurface* target, const AglShaderPair& pair)
{
    SetColorTarget(target, 0);
    Cmd().InvalidateTextureCache(gpu::TextureCacheKind::Fragment);
    BindPassPrograms(pair);
}

// Draws the full screen quad reading 'source' in texture unit 0.
void DrawPostQuad(const AglTextureImage* source, int sampler, bool disableBlend)
{
    Begin2DPass(disableBlend, 0);
    BindTexture(source, 0, sampler);
    CommitDrawState();
    SetDefault3DState();
}

} // namespace

// @func 0x0053E3B8 AglBlurEffect::Render
// Blurs the frame: a 4x down sample into quarter buffer 1, the 11-tap
// horizontal blur into buffer 0 and the vertical one back into buffer 1,
// then the result is scaled up over the frame with 'amount' as its alpha.
// The depth target is unbound while the passes run and restored after.
// @func 0x0053E190 AglBlurEffect::Compose
// Blends the blurred image over the bound target with 'amount' as its
// alpha (src alpha / one minus src alpha, additive equation). NOTE: on the
// console this is a virtual of the blur classes (vtable slot 7).
void AglBlurEffect::Compose(const AglTextureImage* blurred)
{
    const float blend[4] = { 1.0f, 1.0f, 1.0f, amount };
    SetShaderConstant(0, blend);
    gpu::CommandList& cmd = Cmd();
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::OneMinusSrcAlpha, gpu::BlendFactor::SrcAlpha,
                     gpu::BlendFactor::OneMinusSrcAlpha);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    DrawPostQuad(blurred, 1, false);
}

void AglBlurEffect::Render()
{
    SetDepthTarget(nullptr);
    AglTextureImage* frame = GetFrameImage();
    if (!frame)
        return;
    AglPostProcBuffers& buffers = GetPostProcBuffers();
    const AglPassShaders& shaders = GetPassShaders();

    BeginPostPass(buffers.quarterViews[1], shaders.downSample4x);
    DrawPostQuad(frame, 1, true);

    BeginPostPass(buffers.quarterViews[0], shaders.blur11H);
    UploadBlurKernelH();
    DrawPostQuad(&buffers.quarterImages[1], 0, true);

    BeginPostPass(buffers.quarterViews[1], shaders.blur11V);
    UploadBlurKernelV();
    DrawPostQuad(&buffers.quarterImages[0], 0, true);

    BeginPostPass(frame->surface, shaders.upSample4x);
    Compose(&buffers.quarterImages[1]);

    SetDepthTarget(GetFrameDepth());
    SetColorTarget(frame->surface, 0);
}

// @func 0x0053D1B0 DrawBloomPass
// The depth target is unbound first. Threshold down sample into quarter
// buffer 1, one round of the separable 11-tap blur (through buffer 0), then
// buffer 1 is scaled up and added to the target; the view's targets are
// bound again at the end.
void DrawBloomPass(const AglBloomPass& pass)
{
    if (GetRenderState().depthTarget)
        SetDepthTarget(nullptr);
    AglPostProcBuffers& buffers = GetPostProcBuffers();
    const AglPassShaders& shaders = GetPassShaders();

    BeginPostPass(buffers.quarterViews[1], shaders.bloomDownSample4x);
    const float threshold[4] = { pass.threshold[0] / 255.0f, pass.threshold[1] / 255.0f,
                                 pass.threshold[2] / 255.0f, 0.0f };
    SetShaderConstant(0, threshold);
    DrawPostQuad(pass.source, 1, true);

    BeginPostPass(buffers.quarterViews[0], shaders.blur11H);
    UploadBlurKernelH();
    DrawPostQuad(&buffers.quarterImages[1], 0, true);
    BeginPostPass(buffers.quarterViews[1], shaders.blur11V);
    UploadBlurKernelV();
    DrawPostQuad(&buffers.quarterImages[0], 0, true);

    BeginPostPass(pass.target, shaders.bloomUpSample4x);
    const float weight[4] = { 1.0f, 1.0f, 1.0f, pass.intensity / 6.0f * 0.25f };
    SetShaderConstant(0, weight);
    gpu::CommandList& cmd = Cmd();
    Begin2DPass(false, 0);
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::One, gpu::BlendFactor::SrcAlpha,
                     gpu::BlendFactor::One);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    BindTexture(&buffers.quarterImages[1], 0, 1);
    CommitDrawState();
    SetDefault3DState();
    BindViewTargets();
}

namespace {
bool g_bloomUsed = false;   // 0x00F67948 NOTE: set on first use, never read here
}

// @func 0x0053DF38 ApplyBloomPass
void ApplyBloomPass(const AglBloomPass& pass)
{
    if (pass.intensity < 0.01f)
        return;
    g_bloomUsed = true;
    DrawBloomPass(pass);
}

// @func 0x0053CBD0 AglBloomEffect::AddBlurredImage
void AglBloomEffect::AddBlurredImage()
{
    gpu::CommandList& cmd = Cmd();
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::One, gpu::BlendFactor::SrcAlpha,
                     gpu::BlendFactor::One);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    BindPassPrograms(GetPassShaders().bloomApply);
    const float weight[4] = { 1.0f, 1.0f, 1.0f, intensity / 6.0f * 0.25f };
    SetShaderConstant(0, weight);
    Begin2DPass(false, 0);
    BindTexture(&GetPostProcBuffers().quarterImages[0], 0, 1);
    CommitDrawState();
    SetDefault3DState();
}

// @func 0x0053DF98 AglBloomEffect::Apply
void AglBloomEffect::Apply()
{
    if (!IsActive())
        return;
    AglTextureImage* frame = GetFrameImage();
    if (!frame)
        return;
    AglBloomPass pass;
    for (int i = 0; i < 3; ++i)
        pass.threshold[i] = threshold[i];
    pass.intensity = intensity;
    pass.source = frame;
    pass.target = frame->surface;
    ApplyBloomPass(pass);
}

// @func 0x005402E4 AglDofEffect::Render
// Blurs the frame into the quarter buffers (a 4x down sample, then
// 'quality' rounds of the separable 11-tap blur), restores the targets that
// were bound and composes the blurred image with the frame by depth.
void AglDofEffect::Render()
{
    AglRenderState& state = GetRenderState();
    const AglSurface* savedDepth = state.depthTarget;
    const AglSurface* savedColor = state.colorTargets[0];
    SetDepthTarget(nullptr);
    AglTextureImage* frame = GetFrameImage();
    if (!frame)
        return;
    AglPostProcBuffers& buffers = GetPostProcBuffers();
    const AglPassShaders& shaders = GetPassShaders();

    BeginPostPass(buffers.quarterViews[1], shaders.downSample4x);
    DrawPostQuad(frame, 1, true);
    for (uint8_t round = 0; round < quality; ++round) {
        BeginPostPass(buffers.quarterViews[0], shaders.blur11H);
        DrawPostQuad(&buffers.quarterImages[1], 0, true);
        BeginPostPass(buffers.quarterViews[1], shaders.blur11V);
        DrawPostQuad(&buffers.quarterImages[0], 0, true);
    }

    SetDepthTarget(savedDepth);
    SetColorTarget(savedColor, 0);
    Compose(&buffers.quarterImages[1]);
}

// @func 0x0053F8A8 AglDofEffect::Compose
// Blends 'blurred' over the frame with the DoF program, which weighs it by
// each pixel's depth (frame depth in texture unit 1). With a zero direction
// the plain program gets the focus and the near/far reconstruction terms;
// otherwise the directional program reconstructs view space positions with
// the texture-to-view matrix and gets the direction in view space. The
// '_NB' variants are used while nearBlur is set.
void AglDofEffect::Compose(const AglTextureImage* blurred)
{
    constexpr float kEpsilon = 1e-5f;
    const bool directional = std::fabs(direction[0]) >= kEpsilon || std::fabs(direction[1]) >= kEpsilon ||
                             std::fabs(direction[2]) >= kEpsilon;

    float depthParams[4] = { focusDistance, focusRange, 1.0f, 1.0f };
    float clipToView[4][4] = {};
    float viewDirection[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    if (!directional) {
        depthParams[2] = 1.0f / viewNear;
        depthParams[3] = (viewNear - viewFar) / (viewFar * viewNear);
    } else if (const AglRenderTarget* view = GetRenderingView()) {
        // Texture coordinates (u, v, depth) to clip space (0x01164800).
        static const ape::Matrix44 kTexToClip = { {
            { 2.0f, 0.0f, 0.0f, 0.0f },
            { 0.0f, -2.0f, 0.0f, 0.0f },
            { 0.0f, 0.0f, 1.0f, 0.0f },
            { -1.0f, 1.0f, 0.0f, 1.0f },
        } };
        ape::Matrix44 inverseProjection;
        ape::Matrix44SetInverse(inverseProjection, view->projection);
        ape::Matrix44 texToView;
        ape::Matrix44Mul(texToView, kTexToClip, inverseProjection);
        // The program takes the matrix by columns.
        for (int row = 0; row < 4; ++row) {
            clipToView[row][0] = (&texToView.rows[0].x)[row];
            clipToView[row][1] = (&texToView.rows[1].x)[row];
            clipToView[row][2] = (&texToView.rows[2].x)[row];
            clipToView[row][3] = (&texToView.rows[3].x)[row];
        }

        // The direction the blur runs against, rotated into the camera frame.
        const ape::Matrix34& toCamera = view->view;
        const float dx = -direction[0], dy = -direction[1], dz = -direction[2];
        viewDirection[0] = toCamera.xAxis.x * dx + toCamera.yAxis.x * dy + toCamera.zAxis.x * dz;
        viewDirection[1] = toCamera.xAxis.y * dx + toCamera.yAxis.y * dy + toCamera.zAxis.y * dz;
        viewDirection[2] = toCamera.xAxis.z * dx + toCamera.yAxis.z * dy + toCamera.zAxis.z * dz;
    }

    const AglPassShaders& shaders = GetPassShaders();
    const int variant = (nearBlur ? 1 : 0) | (directional ? 2 : 0);
    BindPassPrograms(AglShaderPair{ shaders.dofVP, shaders.dofFP[variant] });
    const float color[4] = { 1.0f, 1.0f, 1.0f, intensity };
    SetShaderConstant(0, color);
    SetShaderConstant(1, depthParams);
    if (directional) {
        for (int row = 0; row < 4; ++row)
            SetShaderConstant(2 + row, clipToView[row]);
        SetShaderConstant(6, viewDirection);
    }

    gpu::CommandList& cmd = Cmd();
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::OneMinusSrcAlpha, gpu::BlendFactor::SrcAlpha,
                     gpu::BlendFactor::OneMinusSrcAlpha);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    Begin2DPass(false, 0);
    BindTexture(blurred, 0, 1);
    BindTexture(GetEyeDepthImage(), 1, 0);
    CommitDrawState();
    SetDefault3DState();
}

// --- god rays ------------------------------------------------------------------

// @func 0x0051E8E0 AglGodRaysBase::ProjectSun
// The radius is measured to the point one radius along the camera's up
// axis from the centre.
void AglGodRaysBase::ProjectSun(const float sphere[4], float outCenter[4], float* outRadius)
{
    const AglRenderTarget* view = GetRenderingView();
    if (!view)
        return;
    const ape::Matrix44& viewProj = view->viewProj;
    const ape::Vec3& up = view->camera.yAxis;

    ape::Vec4 center = { sphere[0], sphere[1], sphere[2], 1.0f };
    ape::Vec4MulMatrix44InPlace(center, viewProj);
    const float centerScale = 1.0f / center.w;
    const float cx = (center.x * centerScale + 1.0f) * 0.5f;
    const float cy = 1.0f - (center.y * centerScale + 1.0f) * 0.5f;
    outCenter[0] = cx;
    outCenter[1] = cy;
    outCenter[2] = (center.z * centerScale + 1.0f) * 0.5f;
    outCenter[3] = (center.w * centerScale + 1.0f) * 0.5f;

    ape::Vec4 edge = { sphere[0] + up.x * sphere[3], sphere[1] + up.y * sphere[3], sphere[2] + up.z * sphere[3], 1.0f };
    ape::Vec4MulMatrix44InPlace(edge, viewProj);
    const float edgeScale = 1.0f / edge.w;
    const float dx = cx - (edge.x * edgeScale + 1.0f) * 0.5f;
    const float dy = cy - (1.0f - (edge.y * edgeScale + 1.0f) * 0.5f);
    *outRadius = std::sqrt(dx * dx + dy * dy);
}

// @func 0x0051EB20 AglGodRaysBase::ComputeSunVisibility
// The sun's square on screen (twice the projected radius on each side, in
// pixels) clipped to the visible rectangle, as a fraction of its area.
float AglGodRaysBase::ComputeSunVisibility() const
{
    const AglDisplaySettings& display = GetDisplaySettings();
    const float width = float(display.width);
    const float height = float(display.height);
    const float radius = sunScreenRadius * height;
    const float x = sunScreen[0] * width;
    const float y = sunScreen[1] * height;

    const float left = std::max(x - radius, screenRect[0] * width);
    const float right = std::min(x + radius, screenRect[2] * width);
    const float top = std::max(y - radius, screenRect[1] * height);
    const float bottom = std::min(y + radius, screenRect[3] * height);
    const float visibleWidth = left < right ? right - left : 0.0f;
    const float visibleHeight = top < bottom ? bottom - top : 0.0f;

    const AglRenderTarget* view = GetRenderingView();
    if (!view)
        return 0.0f;
    // The camera looks down its negative Z axis.
    const ape::Vec3& forward = view->camera.zAxis;
    const ape::Vec3& eye = view->camera.translation;
    const float facing = -forward.x * (sun[0] - eye.x) - forward.y * (sun[1] - eye.y) - forward.z * (sun[2] - eye.z);
    if (sunScreen[2] >= 0.0f && sunScreen[2] <= 1.0f && facing > 0.0f)
        return visibleWidth * visibleHeight / (4.0f * radius * radius);
    return 0.0f;
}

// @func 0x0051ED00 AglGodRaysBase::UpdateSunVisibility
// A visible sun counts at least half; the visibility rises at two units
// per second and falls at 0.7.
void AglGodRaysBase::UpdateSunVisibility()
{
    ProjectSun(sun, sunScreen, &sunScreenRadius);
    float target = ComputeSunVisibility();
    bool visible = false;
    if ((flags14 & 0x40) && target > 0.0f) {
        visible = true;
        target = target * 0.5f + 0.5f;
    } else {
        target = 0.0f;
    }
    flags14 = uint8_t(visible ? (flags14 | 0x80) : (flags14 & ~0x80));
    targetVisibility = target;

    const float dt = ape::GetFrameClock().deltaTime;
    if (visibility < target)
        visibility += std::min(target - visibility, dt * 2.0f);
    else if (visibility > target)
        visibility -= std::min(visibility - target, dt * 0.7f);
}

// @func 0x005437F0 AglGodRaysEffect::Apply
// The rays take two frames: one draws the light sources (the sky bucket)
// over the down sampled depth, the next scatters them radially from the
// sun; every frame lays the latest rays over the view.
void AglGodRaysEffect::Apply()
{
    if (!IsActive())
        return;
    Init();
    UpdateSunVisibility();
    if (!(flags14 & 0x80)) {
        flags78 = uint8_t(flags78 & ~0xC0);
        if (visibility > 0.0f)
            Composite(visibility * strength);
        return;
    }
    if (!(flags78 & 0x40)) {
        DownsampleDepth();
        DrawSources(2);
        flags78 = uint8_t(flags78 | 0x40);
    } else {
        BeginScatter();
        CopyBuffer(2, 0);
        CopyBuffer(0, 2);
        CopyBuffer(2, 1);
        ApiSetDefault3DState();
        flags78 = uint8_t((flags78 & ~0x40) | 0x80);
    }
    if (flags78 & 0x80)
        Composite(strength);
    else if (visibility > 0.0f)
        Composite(visibility * strength);
}

// @func 0x00542960 AglGodRaysEffect::DownsampleDepth
// Fills the quarter resolution depth from the depth of the eye being drawn
// (depth only, test always), with buffer 0 bound as colour.
void AglGodRaysEffect::DownsampleDepth()
{
    static const float kTexelOffset[4] = { 0.0f, 0.0f, 0.0f, 0.0f };   // 0x01164850
    const AglTextureImage* source = GetEyeDepthImage();
    SetRenderTargets(depth, targets[0], 0);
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
    BindTexture(source, 0, 0);
    CommitDrawState();
    SetDefault3DState();
    cmd.SetColorMask(gpu::kColorMask_All);
}

// @func 0x00542C50 AglGodRaysEffect::DrawSources
// Clears buffer 'target' to black and draws the sky bucket (scene bucket
// 1) into it against the quarter resolution depth.
void AglGodRaysEffect::DrawSources(int target)
{
    SetColorTarget(targets[target], 0);
    gpu::CommandList& cmd = Cmd();
    cmd.InvalidateTextureCache(gpu::TextureCacheKind::Fragment);
    cmd.SetClearColor(0);
    cmd.SetClearDepthStencil(0xFFFFFF00u);
    cmd.SetStencilMask(0xFF);
    cmd.ClearSurface(gpu::kClear_Color);
    cmd.SetStencilMask(GetRenderState().stencilFront.writeMask);
    if (AglDrawBucket* sky = GetSceneBucket(1))
        sky->Draw();
}

// @func 0x00542D2C AglGodRaysEffect::BlurSmall
// The separable 3-tap blur: buffer 0 into buffer 2 and back.
void AglGodRaysEffect::BlurSmall()
{
    const AglPassShaders& shaders = GetPassShaders();
    BeginPostPass(targets[1], shaders.blur3H);
    DrawPostQuad(images[0], 0, true);
    BeginPostPass(targets[0], shaders.blur3V);
    DrawPostQuad(images[1], 0, true);
}

// @func 0x00542EE8 AglGodRaysEffect::BeginScatter
// Sets up the radial scatter pass the following buffer copies draw with:
// the sun's screen position, the scatter parameters (the last one scaled
// by the visibility) and the ray colour.
void AglGodRaysEffect::BeginScatter()
{
    SetDepthTarget(nullptr);
    BindPassPrograms(GetPassShaders().godRaysScatter);
    SetShaderConstant(0, sunScreen);
    const float params[4] = { scatter[0], scatter[1], scatter[2], scatter[3] * visibility };
    SetShaderConstant(1, params);
    const float tint[4] = { color[0] / 255.0f, color[1] / 255.0f, color[2] / 255.0f, color[3] / 255.0f };
    SetShaderConstant(2, tint);
    Begin2DPass(true, 0);
}

// @func 0x00543304 AglGodRaysEffect::CopyBuffer
// Draws buffer 'source' into buffer 'target' with the current pass.
void AglGodRaysEffect::CopyBuffer(int source, int target)
{
    SetColorTarget(targets[target], 0);
    Cmd().InvalidateTextureCache(gpu::TextureCacheKind::Fragment);
    BindTexture(images[source], 0, 1);
    CommitDrawState();
}

// @func 0x005433AC AglGodRaysEffect::AddRays
// Adds the rays in buffer 2 to the view, weighted by their alpha.
void AglGodRaysEffect::AddRays()
{
    BindViewTargets();
    Cmd().InvalidateTextureCache(gpu::TextureCacheKind::Fragment);
    BindPassPrograms(GetPassShaders().copy);
    Begin2DPass(false, 0);
    gpu::CommandList& cmd = Cmd();
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::One, gpu::BlendFactor::SrcAlpha,
                     gpu::BlendFactor::One);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    BindTexture(images[1], 0, 1);
    CommitDrawState();
    SetDefault3DState();
}

// @func 0x00543530 AglGodRaysEffect::Composite
// Scales the rays in buffer 2 up over the view, added with 'intensity' as
// their alpha.
void AglGodRaysEffect::Composite(float intensity)
{
    static const float kZero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };   // 0x01164BC0
    BindViewTargets();
    BindPassPrograms(GetPassShaders().copyScale);
    Cmd().SetVertexProgramConstants(0, 4, kZero);
    const float weight[4] = { 1.0f, 1.0f, 1.0f, intensity };
    SetShaderConstant(0, weight);
    Begin2DPass(false, 0);
    gpu::CommandList& cmd = Cmd();
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::One, gpu::BlendFactor::SrcAlpha,
                     gpu::BlendFactor::One);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    BindTexture(images[1], 0, 1);
    CommitDrawState();
    SetDefault3DState();
}

namespace {

// How the desaturation pass is blended over the view (blendModeB).
void SetDesaturationBlend(uint32_t mode)
{
    gpu::CommandList& cmd = Cmd();
    gpu::BlendFactor dst;
    gpu::BlendEquation equation = gpu::BlendEquation::Add;
    switch (mode) {
    case 2: dst = gpu::BlendFactor::OneMinusSrcAlpha; break;   // alpha blend
    case 3: dst = gpu::BlendFactor::One; break;                // additive
    case 4:                                                     // subtract from the view
        dst = gpu::BlendFactor::One;
        equation = gpu::BlendEquation::ReverseSubtract;
        break;
    default:                                                    // replace
        cmd.SetBlendEnable(false);
        return;
    }
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::SrcAlpha, dst, gpu::BlendFactor::SrcAlpha, dst);
    cmd.SetBlendEquation(equation, equation);
}

} // namespace

// @func 0x0053F050 AglDesaturationEffect::Apply
// One full screen pass. blendModeA picks the pass: 0 monochrome and 1
// inverted monochrome of a copy of the frame, 2 a flat fill; other values
// are not supported (the console only notes that once). The tint colour
// (0..255) and the amount go to vertex constant 1; blendModeB picks how the
// result is blended over the view.
void AglDesaturationEffect::Apply()
{
    if (!IsActive() || blendModeA > 2)
        return;
    const AglPassShaders& shaders = GetPassShaders();
    const AglTextureImage* frame = nullptr;
    if (blendModeA == 2) {
        BindPassPrograms(shaders.fill);
    } else {
        frame = CopyFrameToDisplayImage();
        BindPassPrograms(blendModeA == 0 ? shaders.monochrome : shaders.invMonochrome);
    }
    const float params[4] = { color[0] / 255.0f, color[1] / 255.0f, color[2] / 255.0f, amount };
    Cmd().SetVertexProgramConstants(1, 4, params);
    SetDesaturationBlend(blendModeB);
    Begin2DPass(false, 0);
    if (frame)
        BindTexture(frame, 0, 1);
    CommitDrawState();
    SetDefault3DState();
}

// @func 0x0053F874 AglDofEffect::Init
void AglDofEffect::Init()
{
    g_dofInitialised = true;
}

// @func 0x00540DA4 AglBloomNoiseEffect::LoadTuning
void AglBloomNoiseEffect::LoadTuning()
{
    // Nothing to read: only marks the defaults as loaded.
    g_bloomNoiseTuningLoaded = true;
}

// --- bloom noise -------------------------------------------------------------

namespace {
uint32_t g_noiseSeed = 0x12345678;   // 0x01164890
uint32_t g_noiseValue = 0;           // 0x01164888
}

void NextNoiseOffset(float out[2])
{
    // Two rounds of a rotate/add/xor mix; the previous and the new 16-bit
    // value give the texture offset in [0, 1).
    auto rotl = [](uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
    const uint32_t a = (rotl(g_noiseSeed, 4) + rotl(g_noiseSeed, 16)) ^ 0x87654321u;
    const uint32_t b = (rotl(a, 20) + a) ^ 0x87654321u;
    const float previous = static_cast<float>(g_noiseValue);
    g_noiseSeed = rotl(b, 16);
    g_noiseValue = b & 0xFFFF;
    constexpr float kScale = 1.0f / 65535.0f;
    out[0] = previous * kScale;
    out[1] = static_cast<float>(a & 0xFFFF) * kScale;
}

// @func 0x0051F660 AglBloomNoiseEffect::RandomizeOffset
void AglBloomNoiseEffect::RandomizeOffset()
{
    NextNoiseOffset(noiseOffset);
}

namespace {

// The constants of one noise layer: a 2x3 texture coordinate transform
// (rotated, scaled and scrolled by the time; the scroll offset wraps into
// [0, 1)) in three consecutive slots.
void SetNoiseLayerConstants(const AglBloomNoiseBase::Layer& layer, float time, uint32_t firstSlot)
{
    static const ape::Vec3 kZAxis = { 0.0f, 0.0f, 1.0f, 0.0f };   // 0x01164B70
    const float* v = layer.values;
    ape::Matrix34 m;
    ape::MatrixAxisAngle(v[4], m, kZAxis);
    const float scrollX = v[2] * time;
    const float scrollY = v[3] * time;
    ape::Vec3 offset = { m.xAxis.x * scrollX + m.yAxis.x * scrollY, m.xAxis.y * scrollX + m.yAxis.y * scrollY,
                         m.xAxis.z * scrollX + m.yAxis.z * scrollY, 0.0f };
    offset.x -= std::trunc(offset.x);
    offset.y -= std::trunc(offset.y);
    ape::Matrix34ScaleAxes(m, ape::Vec3{ v[0], v[1], 0.0f, 0.0f });
    const float row0[4] = { m.xAxis.x, m.xAxis.y, m.xAxis.z, 0.0f };
    const float row1[4] = { m.yAxis.x, m.yAxis.y, m.yAxis.z, 0.0f };
    const float row2[4] = { offset.x, offset.y, offset.z, 0.0f };
    SetShaderConstant(firstSlot + 0, row0);
    SetShaderConstant(firstSlot + 1, row1);
    SetShaderConstant(firstSlot + 2, row2);
}

} // namespace

// @func 0x00540DD8 AglBloomNoiseEffect::Render
void AglBloomNoiseEffect::Render()
{
    SetDepthTarget(nullptr);
    AglPostProcBuffers& buffers = GetPostProcBuffers();
    const AglPassShaders& shaders = GetPassShaders();
    gpu::CommandList& cmd = Cmd();

    // The bloom: threshold down sample of the frame into quarter buffer 1
    // and one round of the separable blur (through buffer 0).
    const bool bloom = field_A0 > 0.0f;
    if (bloom) {
        BeginPostPass(buffers.quarterViews[1], shaders.bloomNoiseDownSample);
        const float threshold[4] = { field_90 / 255.0f, field_94 / 255.0f, field_98 / 255.0f, 0.0f };
        SetShaderConstant(0, threshold);
        DrawPostQuad(GetFrameImage(), 1, true);
        BeginPostPass(buffers.quarterViews[0], shaders.blur11H);
        UploadBlurKernelH();
        DrawPostQuad(&buffers.quarterImages[1], 0, true);
        BeginPostPass(buffers.quarterViews[1], shaders.blur11V);
        UploadBlurKernelV();
        DrawPostQuad(&buffers.quarterImages[0], 0, true);
    }

    // The noise pass into quarter buffer 0: rgb = src + dst * src alpha,
    // alpha = src.
    const float time = ape::GetFrameClock().totalTime;
    const float bloomWeight = field_A0 / 6.0f * 0.25f;
    BeginPostPass(buffers.quarterViews[0],
                  AglShaderPair{ shaders.bloomNoiseVP, bloom ? shaders.bloomNoiseFP : shaders.bloomNoiseNoBloomFP });
    Begin2DPass(true, 0);
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::One, gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::One,
                     gpu::BlendFactor::Zero);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    const AglTexture* noiseTextures[2] = { noiseTexture, noiseTexture2 };
    for (uint32_t unit = 0; unit < 2; ++unit) {
        if (!noiseTextures[unit])
            continue;
        BindTexture(&noiseTextures[unit]->image, unit, 1);
        cmd.SetTextureAddress(uint8_t(unit), gpu::TextureWrap::Wrap, gpu::TextureWrap::Wrap,
                              gpu::TextureWrap::ClampToEdge, 0, 0, 0);
    }
    if (bloom)
        BindTexture(&buffers.quarterImages[1], 2, 1);

    constexpr float kByteToUnit = 1.0f / 255.0f;
    const float weights[4] = { layers[0].values[5], layers[1].values[5], layers[2].values[5], bloomWeight };
    const float tint[4] = { field_5C[0] * kByteToUnit * field_60, field_5C[1] * kByteToUnit * field_60,
                            field_5C[2] * kByteToUnit * field_60, field_5C[3] * kByteToUnit * field_64 * pulseAmount };
    const float maskX[4] = { field_7C * pulseAmount, field_6C * pulseAmount, field_74 * time, 0.0f };
    const float maskY[4] = { field_80 * pulseAmount, field_70 * pulseAmount, field_78 * time, 0.0f };
    SetShaderConstant(9, weights);    // gps_vWeights
    SetShaderConstant(10, tint);      // gps_vNoiseColorTint
    SetShaderConstant(11, maskX);     // gps_vMaskParamsX
    SetShaderConstant(12, maskY);     // gps_vMaskParamsY
    for (uint32_t i = 0; i < 3; ++i)
        SetNoiseLayerConstants(layers[i], time, i * 3);   // gps_vIndirectMtx1..3
    CommitDrawState();
    SetDefault3DState();

    // Premultiplied blend of the noise buffer over the view; its targets
    // (depth included) stay bound afterwards.
    BindViewTargets();
    BindPassPrograms(shaders.copy);
    Begin2DPass(false, 0);
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::One, gpu::BlendFactor::OneMinusSrcAlpha, gpu::BlendFactor::One,
                     gpu::BlendFactor::OneMinusSrcAlpha);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    BindTexture(&buffers.quarterImages[0], 0, 1);
    CommitDrawState();
    SetDefault3DState();
}

// --- chain -------------------------------------------------------------------

// @func 0x0051F850 AglPostProcChain::AglPostProcChain
AglPostProcChain::AglPostProcChain()
{
    effects[kThermalVision] = &m_thermalVision;
    effects[kBloom] = &m_bloom;
    effects[kDoF] = &m_dof;
    effects[kBlur] = &m_blur;
    effects[kRadialBlur] = &m_radialBlur;
    effects[kDesaturation] = &m_desaturation;
    effects[kScreenWarp] = &m_screenWarp;
    effects[kGodRays] = &m_godRays;
    effects[kMotionTrail] = &m_motionTrail;
    effects[kBloomNoise] = &m_bloomNoise;
    for (AglPostProcEffect* effect : effects)
        effect->SetEnabled(false);
}

AglPostProcChain::~AglPostProcChain() = default;

// --- start-up ------------------------------------------------------------------

AglPostProcBuffers& GetPostProcBuffers()
{
    static AglPostProcBuffers buffers;
    return buffers;
}

// @func 0x005467DC CreatePostProcBuffers
void CreatePostProcBuffers()
{
    constexpr uint32_t kColorFormat = kAglFmt_LinA8R8G8B8;
    constexpr uint32_t kDepthFormat = 7;
    AglPostProcBuffers& b = GetPostProcBuffers();
    const AglDisplaySettings& display = GetDisplaySettings();
    auto align8 = [](uint32_t v) { return v ? ((v - 1) & ~7u) + 8 : 0u; };

    // Quarter resolution: four buffers stacked vertically.
    const uint16_t qw = uint16_t(display.width >> 2);
    const uint16_t qh = uint16_t(display.height >> 2);
    b.quarterSurface = SurfaceCreate(qw, align8(qh) * 3 + qh, kColorFormat, kAglAA_None, gpu::MemoryLocation::Local);
    for (int i = 0; i < 4; ++i) {
        b.quarterViews[i] = SurfaceCreateView(b.quarterSurface, qw, qh, uint32_t(qh) * uint32_t(i));
        TextureFromSurface(&b.quarterImages[i], b.quarterViews[i]);
    }
    b.quarterDepth = SurfaceCreateDepth(qw, qh, kDepthFormat, kAglAA_None);

    // Eighth resolution: two stacked buffers, plus eighth size views of the
    // first quarter buffer and of the quarter depth buffer.
    const uint16_t ew = uint16_t(qw >> 1);
    const uint16_t eh = uint16_t(qh >> 1);
    b.eighthSurface = SurfaceCreate(ew, align8(eh) + eh, kColorFormat, kAglAA_None, gpu::MemoryLocation::Local);
    for (int i = 0; i < 2; ++i) {
        b.eighthViews[i] = SurfaceCreateView(b.eighthSurface, ew, eh, uint32_t(eh) * uint32_t(i));
        TextureFromSurface(&b.eighthImages[i], b.eighthViews[i]);
    }
    b.eighthOfQuarterView = SurfaceCreateView(b.quarterViews[0], ew, eh, 0);
    TextureFromSurface(&b.eighthOfQuarterImage, b.eighthOfQuarterView);
    b.eighthDepthView = SurfaceCreateView(b.quarterDepth, ew, eh, 0);

    // Half resolution colour target and depth buffer.
    TextureCreate(&b.halfImage, uint16_t(display.width >> 1), uint16_t(display.height >> 1), 1, kColorFormat, true,
                  nullptr, false);
    b.halfSurface = b.halfImage.surface;
    b.halfDepth = SurfaceCreateDepth(display.width >> 1, display.height >> 1, kDepthFormat, kAglAA_None);
}

namespace {
bool g_postProcBuffersCreated = false;   // 0x010DDB84

// @func 0x0051FF18 PreparePostProcSurfaces
// The platform part of the start-up, the counterpart of
// ReleasePostProcSurfaces: empty on the console.
void PreparePostProcSurfaces() {}
}

// @func 0x00546EF4 InitPostProcBuffers
void InitPostProcBuffers()
{
    if (!g_postProcBuffersCreated) {
        PreparePostProcSurfaces();
        CreatePostProcBuffers();
        g_postProcBuffersCreated = true;
    }
}

namespace {
// @func 0x00520028 ReleasePostProcSurfaces
// The platform part of the shutdown: empty on the console (the surfaces
// stay allocated).
void ReleasePostProcSurfaces() {}
} // namespace

// @func 0x00546F3C ShutdownPostProcBuffers
// Lets the next start-up create the buffers again.
void ShutdownPostProcBuffers()
{
    ReleasePostProcSurfaces();
    g_postProcBuffersCreated = false;
}

namespace {

// @func 0x0053EC4C LoadBlurShaders
// Empty in the shipped build. NOTE: named after its place in the loader
// sequence, between depth of field and desaturation, where the blur effects
// sit in the effect list.
void LoadBlurShaders() {}

} // namespace

// @func 0x0051FF1C InitPostProcShaders
void InitPostProcShaders()
{
    LoadThermalVisionShaders();
    LoadBloomShaders();
    LoadDofShaders();
    LoadBlurShaders();
    LoadMonochromeShaders();
    LoadWarpShaders();
    InitGodRaysShaders();
    InitMotionTrailShaders();
    LoadBloomNoiseShaders();
    if (!AreSlyShadersDisabled())
        LoadDarkScreenShaders();
}

} // namespace agl
