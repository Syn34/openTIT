// openTIT - The render passes of the world projectors (see
// ApeProjectedLights.h).
#include "ape/world/ApeProjectedLights.h"

#include "agl/AglDrawBucket.h"
#include "agl/AglInit.h"
#include "agl/AglPrimitives.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglShader.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "agl/AglTexture.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeProjectors.h"
#include "ape/world/ApeWorldInit.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ape::world {

namespace {

using agl::gpu::CompareFunc;
using agl::gpu::StencilOp;

// Texture space ([0, 1], V flipped) back to clip space, whose depth runs
// from 0 to 1 too: the inverse of kClipToTexture (0x0116BE80, filled by the
// module's static initialiser at 0x005AD674).
const Matrix34 kTextureToClip = {
    { 2.0f, 0.0f, 0.0f, 0.0f },
    { 0.0f, -2.0f, 0.0f, 0.0f },
    { 0.0f, 0.0f, 1.0f, 0.0f },
    { -1.0f, 1.0f, 0.0f, 0.0f },
};

// The clip space corners of a projector's volume, in the order of
// ApeClipVolume (near face, then far face).
const Vec4 kClipCubeCorners[8] = {
    { -1.0f, -1.0f, 0.0f, 1.0f }, { 1.0f, -1.0f, 0.0f, 1.0f }, { 1.0f, 1.0f, 0.0f, 1.0f },
    { -1.0f, 1.0f, 0.0f, 1.0f },  { -1.0f, -1.0f, 1.0f, 1.0f }, { 1.0f, -1.0f, 1.0f, 1.0f },
    { 1.0f, 1.0f, 1.0f, 1.0f },   { -1.0f, 1.0f, 1.0f, 1.0f },
};

// A light texture's volume this frame (0x01195990, 0x150 bytes each).
struct LightTextureVolume {
    Matrix44 projection;       // +0x000
    Matrix44 viewProj;         // +0x040 look-at * projection
    Vec4 corners[8];           // +0x0C0 world space
    bool clearOfCamera = false; // +0x140 every corner well in front of the view's near plane
};
std::vector<LightTextureVolume> s_lightVolumes;

// Corners closer than this to the view's near plane count as the camera
// being inside or at the volume.
constexpr float kCameraClearance = 5.0f;

// Stencil bits of the light texture passes.
constexpr uint32_t kStencilWriteMask = 0xF7;
constexpr int32_t kStencilMarked = 4;

// Agl's front stencil state, kept in the render state shadow.
void SetStencil(CompareFunc func, int32_t ref, uint32_t mask, uint32_t writeMask, StencilOp fail,
                StencilOp depthFail, StencilOp depthPass)
{
    agl::AglStencilState& front = agl::GetRenderState().stencilFront;
    front.func = func;
    front.ref = ref;
    front.mask = mask;
    front.writeMask = writeMask;
    front.fail = fail;
    front.depthFail = depthFail;
    front.depthPass = depthPass;
    agl::gpu::CommandList& cmd = agl::Cmd();
    cmd.SetStencilOp(fail, depthFail, depthPass);
    cmd.SetStencilMask(writeMask);
    cmd.SetStencilFunc(func, ref, mask);
}

Matrix44 Transposed(const Matrix44& m)
{
    Matrix44 t;
    const float* in = &m.rows[0].x;
    float* out = &t.rows[0].x;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            out[c * 4 + r] = in[r * 4 + c];
    return t;
}

// An affine transform (implicit 0, 0, 0, 1 column) times a full matrix.
Matrix44 AffineTimes(const Matrix34& a, const Matrix44& b)
{
    const Matrix44 a44 = { {
        { a.xAxis.x, a.xAxis.y, a.xAxis.z, 0.0f },
        { a.yAxis.x, a.yAxis.y, a.yAxis.z, 0.0f },
        { a.zAxis.x, a.zAxis.y, a.zAxis.z, 0.0f },
        { a.translation.x, a.translation.y, a.translation.z, 1.0f },
    } };
    Matrix44 out;
    Matrix44Mul(out, a44, b);
    return out;
}

const agl::AglTextureImage* ProjectorImage(const agl::AglTexture* texture)
{
    if (!texture)
        texture = agl::GetDefaultTexture(0);
    return texture ? &texture->image : nullptr;
}

void DrawStrip(const float strip[14][3])
{
    agl::DrawInlineVertices(agl::gpu::PrimitiveType::TriangleStrip, 14, strip, WorldPositionDecl());
}

// The stencil marking passes draw the box with depth testing (less) and
// no colour, with the programs of built-in material 2 and the view's
// view-projection in vertex constants 0..3.
void BeginMarkingPasses(const agl::AglRenderTarget& view)
{
    agl::AglMaterial* builtin = agl::GetBuiltinMaterial(2);
    if (builtin && builtin->shaderClass && builtin->shaderClass->GetTechniqueCount() != 0)
        agl::BindTechniquePrograms(builtin->shaderClass->GetTechnique(0));
    agl::gpu::CommandList& cmd = agl::Cmd();
    cmd.SetVertexProgramConstants(0, 16, &view.viewProjT.rows[0].x);
    cmd.SetDepthTestEnable(agl::GetRenderState().depthEnabled);
    cmd.SetDepthFunc(CompareFunc::Less);
    cmd.SetBlendEnable(false);
    cmd.SetColorMask(0);
    cmd.SetCullFaceEnable(true);
}

// The lighting pass shared by both ways of marking: over the marked pixels
// the box is drawn again (depth ignored) with the light texture program,
// which turns each pixel's screen position and depth into the projector's
// texture coordinates (fragment constants 0..3) and fades by the
// projector's depth cut (constant 4); the projector colour, alpha scaled
// by the intensity, is vertex constant 4.
void DrawLightTexturePass(const agl::AglRenderTarget& view, const ApeProjectorFrame& frame,
                          const LightTextureVolume& volume, const float strip[14][3])
{
    agl::gpu::CommandList& cmd = agl::Cmd();
    agl::AglRenderState& state = agl::GetRenderState();
    const ApeProjector& projector = frame.projector;

    SetStencil(CompareFunc::Equal, kStencilMarked, 0xFF, 0, StencilOp::Keep, StencilOp::Keep, StencilOp::Keep);
    cmd.SetColorMask(agl::gpu::kColorMask_All);

    float color[4];
    for (int i = 0; i < 4; ++i)
        color[i] = float(projector.color[i]) * (1.0f / 255.0f);
    color[3] *= frame.intensity;

    // Screen (texture space of the depth image) -> world -> projector
    // texture space.
    Matrix44 inverseViewProj;
    Matrix44SetInverse(inverseViewProj, view.viewProj);
    const Matrix44 screenToWorld = AffineTimes(kTextureToClip, inverseViewProj);
    Matrix44 projectorToTexture;
    Matrix44Mul(projectorToTexture, volume.viewProj, kClipToTexture);
    Matrix44 screenToTexture;
    Matrix44Mul(screenToTexture, screenToWorld, projectorToTexture);
    screenToTexture = Transposed(screenToTexture);

    // The depth cut: clip depths of the two cut distances, clamped to
    // [0.001, 1]. Without one the second technique skips the fade.
    const bool depthCut = std::fabs(projector.field_70) >= 1e-5f || std::fabs(projector.field_74) >= 1e-5f;
    const auto clipDepth = [&volume](float distance) {
        const Vec3 point = { 0.0f, 0.0f, -distance, 0.0f };
        Vec4 clip;
        Matrix44TransformPoint(clip, point, volume.projection);
        return std::max(std::min(clip.z / clip.w, 1.0f), 0.001f);
    };
    const float cut[4] = { clipDepth(projector.field_70), clipDepth(projector.field_74), 0.0f, 0.0f };

    agl::AglShaderClass* lightClass = WorldLightTextureClass();
    const uint32_t technique = depthCut ? 0u : 1u;
    if (lightClass && technique < lightClass->GetTechniqueCount())
        agl::BindTechniquePrograms(lightClass->GetTechnique(technique));
    cmd.SetVertexProgramConstants(0, 16, &view.viewProjT.rows[0].x);
    cmd.SetVertexProgramConstants(4, 4, color);
    for (uint32_t row = 0; row < 4; ++row)
        agl::SetShaderConstant(row, &screenToTexture.rows[row].x);
    agl::SetShaderConstant(4, cut);

    agl::BindTexture(agl::GetEyeDepthImage(), 0, 0);
    agl::BindTexture(ProjectorImage(projector.texture), 1, 1);
    cmd.SetTextureAddress(1, agl::gpu::TextureWrap::Border, agl::gpu::TextureWrap::Border,
                          agl::gpu::TextureWrap::ClampToEdge, 0, 0, 0);

    using agl::gpu::BlendFactor;
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(BlendFactor::SrcAlpha, BlendFactor::OneMinusSrcAlpha, BlendFactor::SrcAlpha,
                     BlendFactor::OneMinusSrcAlpha);
    cmd.SetBlendEquation(agl::gpu::BlendEquation::Add, agl::gpu::BlendEquation::Add);
    cmd.SetDepthMask(false);
    cmd.SetDepthTestEnable(state.depthEnabled);
    cmd.SetDepthFunc(CompareFunc::Always);
    cmd.SetCullFaceEnable(true);
    cmd.SetFrontFace(agl::gpu::FrontFace::CCW);
    DrawStrip(strip);
}

// @func 0x00574370 DrawLightTextureFromOutside
// The camera is well clear of the box: one pass over its far faces marks
// the pixels in front of them, one over its near faces unmarks those in
// front of the box, then the lighting pass.
void DrawLightTextureFromOutside(const ApeProjectorFrame& frame, const LightTextureVolume& volume)
{
    const agl::AglRenderTarget* view = agl::GetRenderingView();
    float strip[14][3];
    BuildBoxStrip(volume.corners, strip);
    agl::gpu::CommandList& cmd = agl::Cmd();

    BeginMarkingPasses(*view);
    cmd.SetFrontFace(agl::gpu::FrontFace::CW);
    SetStencil(CompareFunc::NotEqual, 0xC, 0x8, kStencilWriteMask, StencilOp::Keep, StencilOp::Keep,
               StencilOp::Replace);
    DrawStrip(strip);

    cmd.SetCullFaceEnable(true);
    cmd.SetFrontFace(agl::gpu::FrontFace::CCW);
    SetStencil(CompareFunc::NotEqual, 0x8, 0x8, kStencilWriteMask, StencilOp::Keep, StencilOp::Keep,
               StencilOp::Replace);
    DrawStrip(strip);

    DrawLightTexturePass(*view, frame, volume, strip);
}

// @func 0x00573600 DrawLightTextureFromInside
// The camera is inside or close to the box: its near faces may be clipped,
// so the marking counts depth failures instead (three passes), then the
// lighting pass.
void DrawLightTextureFromInside(const ApeProjectorFrame& frame, const LightTextureVolume& volume)
{
    const agl::AglRenderTarget* view = agl::GetRenderingView();
    float strip[14][3];
    BuildBoxStrip(volume.corners, strip);
    agl::gpu::CommandList& cmd = agl::Cmd();

    BeginMarkingPasses(*view);
    cmd.SetFrontFace(agl::gpu::FrontFace::CCW);
    SetStencil(CompareFunc::NotEqual, 0x8, 0x8, kStencilWriteMask, StencilOp::Keep, StencilOp::Replace,
               StencilOp::Replace);
    DrawStrip(strip);

    cmd.SetCullFaceEnable(true);
    cmd.SetFrontFace(agl::gpu::FrontFace::CCW);
    SetStencil(CompareFunc::NotEqual, 0xC, 0x8, kStencilWriteMask, StencilOp::Keep, StencilOp::Replace,
               StencilOp::Keep);
    DrawStrip(strip);

    cmd.SetCullFaceEnable(true);
    cmd.SetFrontFace(agl::gpu::FrontFace::CW);
    SetStencil(CompareFunc::NotEqual, 0x8, 0x8, kStencilWriteMask, StencilOp::Keep, StencilOp::Replace,
               StencilOp::Keep);
    DrawStrip(strip);

    cmd.SetDepthTestEnable(agl::GetRenderState().depthEnabled);
    DrawLightTexturePass(*view, frame, volume, strip);
}

// @func 0x00572908 BeginDecalPass
// Decals are drawn on the receivers' own triangles, without depth writes,
// alpha blended, the six user clip planes on (constants 0x21..0x26
// hold the projector's planes).
void BeginDecalPass()
{
    agl::gpu::CommandList& cmd = agl::Cmd();
    using Clip = agl::gpu::UserClipMode;
    cmd.SetUserClipPlaneControl(Clip::GreaterEqual, Clip::GreaterEqual, Clip::GreaterEqual, Clip::GreaterEqual,
                                Clip::GreaterEqual, Clip::GreaterEqual);
    cmd.SetDepthMask(false);
    cmd.SetDepthTestEnable(agl::GetRenderState().depthEnabled);
    // NOTE: the console tests for equal depth. A PC's graphics card does not promise the same depth for the same
    // triangle from two different programs (the decal came out in stripes that crawl with the camera), so the
    // decal's fragment program compares with the depth image itself, with a little room (BindDecalConstants).
    cmd.SetDepthFunc(CompareFunc::Always);
    using agl::gpu::BlendFactor;
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(BlendFactor::SrcAlpha, BlendFactor::OneMinusSrcAlpha, BlendFactor::SrcAlpha,
                     BlendFactor::OneMinusSrcAlpha);
    cmd.SetBlendEquation(agl::gpu::BlendEquation::Add, agl::gpu::BlendEquation::Add);
}

// @func 0x00572728 BindDecalConstants
// The decal's texture on unit 0 (border addressing outside the projection),
// the depth image on unit 1 (PC: see BeginDecalPass) and its vertex
// constants: colour (8), depth cut (9) and the projector's planes in the
// frame's clip space (0x21..0x26).
void BindDecalConstants(const ApeDecalDraw& draw)
{
    agl::gpu::CommandList& cmd = agl::Cmd();
    agl::BindTexture(ProjectorImage(draw.texture), 0, 0);
    agl::BindTexture(agl::GetEyeDepthImage(), 1, 0);
    cmd.SetTextureAddress(0, agl::gpu::TextureWrap::Border, agl::gpu::TextureWrap::Border,
                          agl::gpu::TextureWrap::ClampToEdge, 0, 0, 0);
    cmd.SetVertexProgramConstants(8, 4, draw.color);
    cmd.SetVertexProgramConstants(9, 4, draw.depthRange);
    for (uint32_t i = 0; i < 6; ++i)
        cmd.SetVertexProgramConstants(0x21 + i, 4, &draw.planes[i].x);
}

// What the console's decal command block does: the decal programs, then
// every receiver piece with its clip transform (vertex constants 0..3) and
// projector texture transform (4..7).
// NOTE: the SPU program writes this block and is not decoded; the
// technique (the first) and the constant registers are this port's choice.
void DrawDecalPieces(const ApeDecalDraw& draw)
{
    agl::AglMaterial* material = WorldDecalMaterial();
    if (!material || !material->shaderClass || material->shaderClass->GetTechniqueCount() == 0)
        return;
    agl::gpu::CommandList& cmd = agl::Cmd();
    agl::AglRenderState& state = agl::GetRenderState();
    // The recorded program block binds the programs behind the state
    // shadow, so the shadow is brought in line with it.
    const agl::AglTechnique* technique = material->shaderClass->GetTechnique(0);
    cmd.Call(WorldDecalProgramBlock(0));
    state.vertexProgram = technique->vertexProgram;
    state.vertexProgramBlock = technique->vertexProgram ? &technique->vertexProgram->commands : nullptr;
    state.fragmentProgram = technique->fragmentProgram;
    state.fragmentProgramDirty = false;
    state.boundVertexBuffer = nullptr;
    for (const ApeDecalPiece& piece : draw.pieces) {
        const agl::AglSubMesh* mesh = piece.mesh;
        const Matrix44 clip = Transposed(piece.clipMatrix);
        const Matrix44 texture = Transposed(piece.textureMatrix);
        cmd.SetVertexProgramConstants(0, 16, &clip.rows[0].x);
        cmd.SetVertexProgramConstants(4, 16, &texture.rows[0].x);
        agl::BindVertexArrays(mesh->vertexDecl, piece.posedVertices
                                                    ? agl::gpu::GpuPtr{ piece.posedVertices, mesh->vertices.location }
                                                    : mesh->vertices.Ptr());
        agl::CommitFragmentProgram();
        const auto primitive = static_cast<agl::gpu::PrimitiveType>(mesh->primitive);
        if (mesh->indices.data && mesh->indexCount != 0)
            cmd.DrawIndexArray(primitive, mesh->indexCount, static_cast<agl::gpu::IndexType>(mesh->field_3C),
                               mesh->indices.Ptr());
        else
            cmd.DrawArrays(primitive, 0, mesh->vertexCount);
    }
}

} // namespace

// @func 0x00573410 BuildBoxStrip
void BuildBoxStrip(const Vec4 corners[8], float out[14][3])
{
    static constexpr int kStripOrder[14] = { 2, 3, 6, 7, 4, 3, 0, 2, 1, 6, 5, 4, 1, 0 };
    for (int i = 0; i < 14; ++i) {
        const Vec4& c = corners[kStripOrder[i]];
        out[i][0] = c.x;
        out[i][1] = c.y;
        out[i][2] = c.z;
    }
}

// @func 0x005754E0 DrawProjectedLightTextures
// Each light projector's volume is rebuilt from its look-at frame and
// projection (corners: the clip space cube through the inverse
// view-projection). Volumes the camera is well clear of are drawn first
// with the simple marking, the others afterwards with the depth-fail
// marking. The stencil test is on throughout and depth writes off;
// afterwards the stencil state is reset and the state shadow dropped.
void DrawProjectedLightTextures()
{
    const agl::AglRenderTarget* view = agl::GetRenderingView();
    if (!view)
        return;
    agl::gpu::CommandList& cmd = agl::Cmd();
    cmd.SetStencilTestEnable(true);
    cmd.SetDepthMask(false);

    const std::vector<ApeProjectorFrame>& frames = GetProjectorFrames();
    const size_t count = std::min<size_t>(LightProjectorCount(), frames.size());
    s_lightVolumes.resize(count);
    const Vec4& viewNear = view->frustum.planes[4];
    size_t drawn = 0;
    for (size_t i = 0; i < count; ++i) {
        const ApeProjectorFrame& frame = frames[i];
        LightTextureVolume& volume = s_lightVolumes[i];
        Matrix44 lookAt;
        BuildProjectorMatrices(frame.projector, lookAt, volume.projection);
        Matrix44Mul(volume.viewProj, lookAt, volume.projection);
        Matrix44 inverse;
        Matrix44SetInverse(inverse, volume.viewProj);
        volume.clearOfCamera = true;
        for (int c = 0; c < 8; ++c) {
            Vec4 corner = kClipCubeCorners[c];
            Vec4MulMatrix44InPlace(corner, inverse);
            const float invW = 1.0f / corner.w;
            corner = { corner.x * invW, corner.y * invW, corner.z * invW, corner.w * invW };
            volume.corners[c] = corner;
            const float distance = viewNear.x * corner.x + viewNear.y * corner.y + viewNear.z * corner.z + viewNear.w;
            if (distance < kCameraClearance)
                volume.clearOfCamera = false;
        }
        if (volume.clearOfCamera) {
            DrawLightTextureFromOutside(frame, volume);
            ++drawn;
        }
    }
    if (drawn < count) {
        for (size_t i = 0; i < count; ++i) {
            if (!s_lightVolumes[i].clearOfCamera)
                DrawLightTextureFromInside(frames[i], s_lightVolumes[i]);
        }
    }

    cmd.SetStencilTestEnable(false);
    SetStencil(CompareFunc::Always, 0, 0, 0, StencilOp::Keep, StencilOp::Keep, StencilOp::Keep);
    agl::InvalidateRenderState();
}

// @func 0x0057328C DrawProjectedDecals
// NOTE: the console first waits for the decal jobs of the frame (the
// counter at 0x01195880); the PC builds the decal geometry when the draw
// is made (BuildDecalGeometry).
void DrawProjectedDecals()
{
    std::vector<ApeDecalDraw>& draws = GetDecalDraws();
    if (draws.empty())
        return;
    BeginDecalPass();
    for (const ApeDecalDraw& draw : draws) {
        if (draw.pieces.empty())
            continue;
        BindDecalConstants(draw);
        DrawDecalPieces(draw);
    }
    agl::gpu::CommandList& cmd = agl::Cmd();
    using Clip = agl::gpu::UserClipMode;
    cmd.SetUserClipPlaneControl(Clip::Disable, Clip::Disable, Clip::Disable, Clip::Disable, Clip::Disable,
                                Clip::Disable);
    agl::InvalidateRenderState();
    cmd.SetDepthTestEnable(agl::GetRenderState().depthEnabled);
    cmd.SetDepthFunc(CompareFunc::LEqual);
    draws.clear();
    agl::InvalidateRenderState();
}

} // namespace ape::world
