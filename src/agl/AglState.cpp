// openTIT - Agl render context: the command list being recorded and the GPU state shadow.
#include "agl/AglState.h"
#include "agl/AglDrawBucket.h"
#include "agl/AglTexture.h"

#include "agl/AglDisplay.h"
#include "agl/gpu/Device.h"
#include "agl/AglDrawList.h"
#include "agl/AglPrimitives.h"
#include "agl/AglResources.h"
#include "agl/AglShader.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglVideo.h"

#include "ape/math/ApeMath.h"

namespace agl {

namespace {

AglRenderState g_state;          // 0x010F1020..0x010F1180
gpu::CommandList g_fallbackList{"AglDefault"};

void SetFullTargetViewport(uint16_t width, uint16_t height)
{
    // Clip depth runs from 0 to 1 and goes into the depth buffer as it is.
    const float scale[4] = { width * 0.5f, height * -0.5f, 1.0f, 0.0f };
    const float offset[4] = { width * 0.5f, height * 0.5f, 0.0f, 0.0f };
    Cmd().SetViewport(0, 0, width, height, 0.0f, 1.0f, scale, offset);
    Cmd().SetScissor(0, 0, width, height);
}

void ApplyDepthEnable()
{
    // Depth testing and writing follow the presence of a depth target.
    Cmd().SetDepthTestEnable(g_state.depthEnabled);
    Cmd().SetDepthMask(g_state.depthEnabled);
}

void FillColorTarget(int index, const AglSurface* color)
{
    gpu::SurfaceDesc& s = g_state.surface;
    s.color[index] = color->Ptr();
    s.colorPitch[index] = color->pitch;
    s.colorFormat = static_cast<gpu::SurfaceColorFormat>(color->surfaceFormat);
    s.antialias = static_cast<gpu::SurfaceAntialias>(color->antialias);
    s.swizzled = color->type == kAglSurface_Swizzle;
    s.colorTargets = gpu::kTarget_0;
    s.width = color->width;
    s.height = color->height;
    s.x = color->x;
    s.y = color->y;
}

void FillDepthTarget(const AglSurface* depth)
{
    gpu::SurfaceDesc& s = g_state.surface;
    if (depth) {
        s.depthFormat = static_cast<gpu::SurfaceDepthFormat>(depth->surfaceFormat);
        s.depth = depth->Ptr();
        s.depthPitch = depth->pitch;
    } else {
        s.depthFormat = gpu::SurfaceDepthFormat::Z24S8;
        s.depth = gpu::GpuPtr{};
        s.depthPitch = 0x40;
    }
}

} // namespace

AglRenderState& GetRenderState()
{
    return g_state;
}

namespace {

// The frame's command memory: two halves used on alternate frames, so one
// can be recorded while the GPU still reads the other (AglPs3CmndBuf,
// 0x010F0E08: buffers at +0x10C/+0x110, current half at +0x11C).
struct FrameCommandBuffers {
    gpu::CommandList lists[2] = { gpu::CommandList("AglFrame0"), gpu::CommandList("AglFrame1") };
    uint32_t current = 0;
    size_t budget = 0;
    bool created = false;
};
FrameCommandBuffers g_frameBuffers;

// Commands of one console command word pair (method header + argument).
constexpr size_t kBytesPerCommand = 8;

} // namespace

// @func 0x0052F670 AglPs3CmndBuf::Init
// Sets up both halves with room for 'bytes' of commands (rounded up to a
// word, plus 4 KiB slack) and makes the first one current. Anything
// recorded before the display existed is handed to the GPU first.
void InitFrameCommandBuffers(size_t bytes)
{
    gpu::Flush(g_fallbackList);
    g_frameBuffers.budget = (((bytes + 3) & ~size_t(3)) + 0x1000) / kBytesPerCommand;
    for (gpu::CommandList& list : g_frameBuffers.lists)
        list.Reset(g_frameBuffers.budget, OnFrameCommandOverflow);
    g_frameBuffers.current = 0;
    g_frameBuffers.created = true;
    g_state.cmd = &g_frameBuffers.lists[0];
}

// @func 0x005DF950 CurrentCommandPosition
// Write position of the active command buffer (libgcm's current context
// pointer); here the number of commands recorded into it so far.
size_t CurrentCommandPosition()
{
    return Cmd().GetCommandCount();
}

// @func 0x0052F780 AglPs3CmndBuf::Swap
// Start of a GPU frame: recording moves to the other half, emptied for the
// new frame (the console jumps from the old half's end into the new one and
// points the libgcm context at it).
void SwapFrameCommandBuffers()
{
    if (!g_frameBuffers.created)
        return;
    // Whatever the old half still holds goes to the GPU first.
    gpu::CommandList& previous = g_frameBuffers.lists[g_frameBuffers.current];
    if (CurrentCommandPosition() != 0)
        gpu::Flush(previous);
    g_frameBuffers.current ^= 1;
    gpu::CommandList& list = g_frameBuffers.lists[g_frameBuffers.current];
    list.Reset(g_frameBuffers.budget, OnFrameCommandOverflow);
    g_state.cmd = &list;
}

// @func 0x0052F778 SetCommandTarget
void SetCommandTarget(gpu::CommandList* list)
{
    g_state.cmd = list;
}

gpu::CommandList& Cmd()
{
    return g_state.cmd ? *g_state.cmd : g_fallbackList;
}

// @func 0x0053170C AglRenderState::Reset
void ResetRenderState()
{
    gpu::CommandList& cmd = Cmd();
    cmd.SetFrontFace(gpu::FrontFace::CW);
    cmd.SetCullFace(gpu::CullFace::Back);
    cmd.SetCullFaceEnable(true);
    cmd.SetDepthFunc(gpu::CompareFunc::LEqual);
    cmd.SetDepthTestEnable(true);
    cmd.SetRestartIndex(0xFFFF);
    cmd.SetRestartIndexEnable(true);
    cmd.SetColorMask(gpu::kColorMask_All);
    // Then everything off: passes enable what they need.
    cmd.SetCullFaceEnable(false);
    cmd.SetDepthTestEnable(false);
    cmd.SetAlphaTestEnable(false);
    cmd.SetBlendEnable(false);
    cmd.SetRenderEnable(false, 0); // unconditional rendering

    g_state.inlineLayout = nullptr;
    g_state.streamCount = 0;
    g_state.vertexStride = 0;
    g_state.fragmentProgram = nullptr;
    g_state.enabledAttributes = 0xFFFF;
    g_state.fragmentProgramDirty = false;
    for (auto& texture : g_state.textures)
        texture = nullptr;
    g_state.fogLayer = -1;
    g_state.samplerMinFilter[0] = g_state.samplerMinFilter[1] = 0;

    g_state.stencilFront = AglStencilState();
    g_state.stencilBack = AglStencilState();
    for (auto& target : g_state.colorTargets)
        target = nullptr;
    g_state.depthTarget = nullptr;

    // Default surface: one 64x64 A8R8G8B8 target, no depth.
    gpu::SurfaceDesc& s = g_state.surface;
    s = gpu::SurfaceDesc();
    s.colorFormat = gpu::SurfaceColorFormat::A8R8G8B8;
    s.colorTargets = gpu::kTarget_0;
    for (int i = 0; i < gpu::kMaxColorTargets; ++i)
        s.colorPitch[i] = 0x40;
    s.depthFormat = gpu::SurfaceDepthFormat::Z24S8;
    s.depthPitch = 0x40;
    s.width = 0x40;
    s.height = 0x40;
}

// @func 0x00532090 AglRenderState::SetRenderTargets
void SetRenderTargets(const AglSurface* depth, const AglSurface* color, int index)
{
    if (g_state.colorTargets[index] == color && g_state.depthTarget == depth)
        return;
    g_state.colorTargets[index] = color;

    gpu::SurfaceDesc& s = g_state.surface;
    if (color) {
        FillColorTarget(index, color);
    } else {
        // Depth-only rendering.
        if (index == 0)
            s.colorTargets = gpu::kTarget_None;
        s.color[index] = gpu::GpuPtr{};
        s.colorPitch[index] = 0x40;
        if (depth) {
            s.width = depth->width;
            s.height = depth->height;
            s.x = depth->x;
            s.y = depth->y;
        }
    }
    FillDepthTarget(depth);
    g_state.depthTarget = depth;
    Cmd().SetSurface(s);

    const AglSurface* sized = color ? color : depth;
    if (sized)
        SetFullTargetViewport(sized->width, sized->height);

    g_state.depthEnabled = depth != nullptr;
    ApplyDepthEnable();
}

// @func 0x005373A8 AglRenderState::SetColorTarget
void SetColorTarget(const AglSurface* color, int index)
{
    if (g_state.colorTargets[index] == color)
        return;
    g_state.colorTargets[index] = color;
    if (!color)
        return;
    FillColorTarget(index, color);
    Cmd().SetSurface(g_state.surface);
    SetFullTargetViewport(color->width, color->height);
}

// @func 0x0053755C AglRenderState::SetDepthTarget
void SetDepthTarget(const AglSurface* depth)
{
    if (g_state.depthTarget == depth)
        return;
    FillDepthTarget(depth);
    g_state.depthTarget = depth;
    Cmd().SetSurface(g_state.surface);
    g_state.depthEnabled = depth != nullptr;
    ApplyDepthEnable();
}

// @func 0x00532450 AglRenderState::SetViewportRect
void SetViewportRect(const uint16_t rect[4])
{
    const uint16_t x = rect[0];
    const uint16_t y = rect[1];
    const uint16_t w = rect[2];
    const uint16_t h = rect[3];
    const float scale[4] = { w * 0.5f, h * -0.5f, 1.0f, 0.0f };
    const float offset[4] = { x + w * 0.5f, y + h * 0.5f, 0.0f, 0.0f };
    Cmd().SetViewport(x, y, w, h, 0.0f, 1.0f, scale, offset);
    Cmd().SetScissor(x, y, w, h);
}

// @func 0x00535294 AglRenderState::SetDefault3DState
void SetDefault3DState()
{
    gpu::CommandList& cmd = Cmd();
    cmd.SetDepthTestEnable(g_state.depthEnabled);
    cmd.SetDepthFunc(gpu::CompareFunc::LEqual);
    cmd.SetDepthMask(g_state.depthEnabled);
    cmd.SetCullFaceEnable(true);
    cmd.SetFrontFace(gpu::FrontFace::CCW);
}

// @func 0x005355D8 AglRenderState::Begin2DPass
void Begin2DPass(bool disableBlend, uint32_t clearConstant)
{
    gpu::CommandList& cmd = Cmd();
    if (disableBlend)
        cmd.SetBlendEnable(false);
    cmd.SetDepthTestEnable(false);
    cmd.SetDepthMask(false);
    cmd.SetAlphaTestEnable(false);
    cmd.SetCullFaceEnable(false);
    // The pass's vertex constant 'clearConstant' starts out as zero.
    const float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    cmd.SetVertexProgramConstants(clearConstant, 4, zero);
}

// @func 0x00536AC0 AglRenderState::BindTexture
void BindTexture(const AglTextureImage* texture, uint32_t unit, int sampler)
{
    gpu::CommandList& cmd = Cmd();
    const uint8_t u = static_cast<uint8_t>(unit);
    if (!texture) {
        g_state.textures[unit] = nullptr;
        cmd.SetTextureControl(u, false, 0, 0, 0);
        return;
    }
    if (g_state.textures[unit] != texture) {
        g_state.textures[unit] = texture;
        cmd.SetTexture(u, texture->desc);
        // All mip levels: max LOD is (levels - 1) in 4.8 fixed point.
        cmd.SetTextureControl(u, true, 0, static_cast<uint16_t>((texture->desc.mipmaps - 1) * 0x100), 0);
    }
    cmd.SetTextureAddress(u, gpu::TextureWrap::ClampToEdge, gpu::TextureWrap::ClampToEdge,
                          gpu::TextureWrap::ClampToEdge, 0, 0, 0);
    const uint8_t minFilter = g_state.samplerMinFilter[sampler & 1];
    const uint8_t magFilter = g_state.samplerMagFilter[sampler & 1];
    cmd.SetTextureFilter(u, 0,
                         minFilter ? static_cast<gpu::TextureMinFilter>(minFilter) : gpu::TextureMinFilter::Linear,
                         magFilter ? static_cast<gpu::TextureMagFilter>(magFilter) : gpu::TextureMagFilter::Linear,
                         1);
}

// @func 0x0079E2B8 SetDepthBias
void SetDepthBias(float factor, float units)
{
    gpu::CommandList& cmd = Cmd();
    if ((factor == 0.0f && units == 0.0f) || !g_state.depthEnabled || !g_state.depthTarget) {
        cmd.SetPolygonOffset(false, 0.0f, 0.0f);
        return;
    }
    float depthRange;
    switch (g_state.depthTarget->format) {
    case kAglFmt_ShadowZ16:
    case kAglFmt_Z16:
        depthRange = 65536.0f;
        break;
    case kAglFmt_ShadowZ24S8:
    case kAglFmt_D24S8:
        depthRange = 16777216.0f;
        break;
    default:
        // NOTE: the console sets a "warned" flag (0x011DE2C4) here; the
        // message itself was stripped.
        cmd.SetPolygonOffset(false, 0.0f, 0.0f);
        return;
    }
    cmd.SetPolygonOffset(true, factor, units * depthRange);
}

// @func 0x0079DF78 BindTextureSampling
// NOTE: the console picks the minification filter from its table by the
// texture's sampler[1] and the magnification filter from a 3-wide table by
// sampler[2] and sampler[1]; the PC state keeps one entry per sampler, so
// sampler[1] selects both.
void BindTextureSampling(const AglTexture& texture, uint32_t unit)
{
    gpu::CommandList& cmd = Cmd();
    const uint8_t u = static_cast<uint8_t>(unit);
    const AglTextureImage* image = &texture.image;
    if (g_state.textures[unit] != image) {
        g_state.textures[unit] = image;
        cmd.SetTexture(u, image->desc);
        cmd.SetTextureControl(u, true, 0, static_cast<uint16_t>((image->desc.mipmaps - 1) * 0x100), 0);
    }
    const int sampler = texture.sampler[1] & 1;
    const uint8_t minFilter = g_state.samplerMinFilter[sampler];
    const uint8_t magFilter = g_state.samplerMagFilter[sampler];
    cmd.SetTextureFilter(u, 0,
                         minFilter ? static_cast<gpu::TextureMinFilter>(minFilter) : gpu::TextureMinFilter::Linear,
                         magFilter ? static_cast<gpu::TextureMagFilter>(magFilter) : gpu::TextureMagFilter::Linear,
                         1);
    cmd.SetTextureAddress(u, static_cast<gpu::TextureWrap>(texture.sampler[3]),
                          static_cast<gpu::TextureWrap>(texture.sampler[4]), gpu::TextureWrap::ClampToEdge, 0, 0, 0);
}

// @func 0x00531F80 AglRenderState::Clear
void ClearTargets(float depth, uint32_t mask, uint32_t color, uint32_t stencil, uint32_t stencilMask)
{
    gpu::CommandList& cmd = Cmd();
    cmd.SetClearColor(color);
    // 24-bit depth; exactly 1.0 maps to the maximum value.
    const uint32_t depth24 = depth != 1.0f ? static_cast<uint32_t>(depth * 16777215.0f) : 0xFFFFFFu;
    cmd.SetClearDepthStencil((depth24 << 8) | (stencil & 0xFF));
    cmd.SetStencilMask(stencilMask);
    cmd.ClearSurface(mask);
    cmd.SetStencilMask(g_state.stencilFront.writeMask);
}

void CommitFragmentProgram()
{
    AglFragmentProgram* fp = g_state.fragmentProgram;
    if (g_state.fragmentProgramDirty) {
        g_state.fragmentProgramDirty = false;
        if (fp) {
            Cmd().SetFragmentProgram(fp->desc);
            UploadFragmentConstants(fp);
        }
    } else if (fp && fp->dirtyMask != 0) {
        UploadFragmentConstants(fp);
    }
}

// Vertex array binding (draw list draws; the port also uses it for meshes):
// the streams of 'decl' that the bound vertex program reads are pointed at
// 'base'; attributes the previous binding enabled and this one does not use
// are disabled.
// NOTE: the console version also takes a byte offset into the buffer and an
// index into a per-buffer stride table at decl+0x78; its only caller (the
// draw list replay) passes 0 for both, which is what 'base' and
// decl->stride express here.
// @func 0x0079E0C0 BindVertexArrays
void BindVertexArrays(const AglVertexDecl* decl, gpu::GpuPtr base)
{
    AglRenderState& state = GetRenderState();
    if (state.boundVertexDecl != decl)
        state.boundVertexBuffer = nullptr;
    state.boundVertexDecl = decl;
    if (!decl || state.boundVertexBuffer == base.data)
        return;
    gpu::CommandList& cmd = Cmd();
    state.boundVertexBuffer = base.data;
    state.inlineLayout = nullptr;
    // Only the attributes both the layout and the bound program use.
    const uint16_t programInputs = state.vertexProgram ? state.vertexProgram->attributeInputMask : 0xFFFF;
    const uint16_t used = uint16_t(programInputs & decl->attributeMask);
    for (const AglVertexStream* stream = decl->streams; stream->size != 0; ++stream) {
        const uint32_t attribute = stream->attribute + stream->attributeOffset;
        if (stream->skip || !(used & (1u << attribute)))
            continue;
        gpu::GpuPtr at = base;
        at.data = static_cast<const uint8_t*>(base.data) + stream->offset;
        cmd.SetVertexAttribute(uint8_t(attribute), 0, uint8_t(decl->stride), stream->size,
                               static_cast<gpu::VertexAttribType>(stream->type), at);
    }
    uint16_t stale = uint16_t((state.meshAttributes | used) ^ used);
    state.meshAttributes = used;
    for (int attribute = gpu::kMaxVertexAttributes - 1; stale != 0 && attribute >= 0; --attribute) {
        if (stale & (1u << attribute)) {
            stale = uint16_t(stale & ~(1u << attribute));
            cmd.DisableVertexAttribute(uint8_t(attribute));
        }
    }
}

namespace {

// The full screen quad every 2D pass draws (0x00F671E4): a quad strip of
// clip space positions (x, y, 0, 1) with their texture coordinates.
struct ScreenQuadVertex {
    float position[4];
    float uv[2];
};
const ScreenQuadVertex kScreenQuad[4] = {
    { { -1.0f, 1.0f, 0.0f, 1.0f }, { 0.0f, 0.0f } },
    { { 1.0f, 1.0f, 0.0f, 1.0f }, { 1.0f, 0.0f } },
    { { -1.0f, -1.0f, 0.0f, 1.0f }, { 0.0f, 1.0f } },
    { { 1.0f, -1.0f, 0.0f, 1.0f }, { 1.0f, 1.0f } },
};

// Its inline vertex layout (0x00F67924, copied to 0x010F1020 by the display
// start-up): position in attribute 0, texture coordinate in attribute 8.
const AglVertexStream kScreenQuadStreams[] = {
    { 0, uint8_t(gpu::VertexAttribType::Float), 4, 0, 0, false },
    { 8, uint8_t(gpu::VertexAttribType::Float), 2, 16, 0, false },
    { 0, 0, 0, 0, 0, false },
};
constexpr uint16_t kScreenQuadAttributes = (1u << 0) | (1u << 8);

} // namespace

// @func 0x0053539C AglRenderState::CommitDrawState
// Draws the full screen quad of a 2D pass with the program and textures set
// up by the caller: the fragment program is committed, the vertex input is
// switched to the quad's inline layout when anything else changed it, and the quad is drawn.
void CommitDrawState()
{
    gpu::CommandList& cmd = Cmd();
    CommitFragmentProgram();

    if (g_state.inlineLayout != kScreenQuadStreams) {
        g_state.boundVertexBuffer = nullptr;
        g_state.inlineLayout = kScreenQuadStreams;
        for (const AglVertexStream* stream = kScreenQuadStreams; stream->size != 0; ++stream) {
            const uint32_t attribute = stream->attribute + stream->attributeOffset;
            if (stream->skip || !(kScreenQuadAttributes & (1u << attribute)))
                continue;
            cmd.SetInlineVertexFormat(uint8_t(attribute), uint8_t(sizeof(ScreenQuadVertex)), stream->size,
                                      static_cast<gpu::VertexAttribType>(stream->type));
        }
        // Attributes the meshes left enabled that the quad does not feed.
        uint16_t stale = uint16_t((g_state.meshAttributes | kScreenQuadAttributes) ^ kScreenQuadAttributes);
        for (int attribute = gpu::kMaxVertexAttributes - 1; stale != 0 && attribute >= 0; --attribute) {
            if (stale & (1u << attribute)) {
                stale = uint16_t(stale & ~(1u << attribute));
                cmd.DisableVertexAttribute(uint8_t(attribute));
            }
        }
        g_state.meshAttributes = kScreenQuadAttributes;
    }
    cmd.DrawInlineArray(gpu::PrimitiveType::QuadStrip, uint32_t(sizeof(kScreenQuad) / 4), kScreenQuad);
}

// @func 0x007A31CC DrawInlineVertices
void DrawInlineVertices(gpu::PrimitiveType primitive, uint32_t vertexCount, const void* vertices,
                        const AglVertexDecl& decl)
{
    gpu::CommandList& cmd = Cmd();
    CommitFragmentProgram();

    if (g_state.inlineLayout != &decl) {
        g_state.boundVertexBuffer = nullptr;
        g_state.inlineLayout = &decl;
        const uint16_t attributes = decl.attributeMask;
        for (const AglVertexStream* stream = decl.streams; stream->size != 0; ++stream) {
            const uint32_t attribute = stream->attribute + stream->attributeOffset;
            if (stream->skip || !(attributes & (1u << attribute)))
                continue;
            cmd.SetInlineVertexFormat(uint8_t(attribute), uint8_t(decl.stride), stream->size,
                                      static_cast<gpu::VertexAttribType>(stream->type));
        }
        uint16_t stale = uint16_t((g_state.meshAttributes | attributes) ^ attributes);
        for (int attribute = gpu::kMaxVertexAttributes - 1; stale != 0 && attribute >= 0; --attribute) {
            if (stale & (1u << attribute)) {
                stale = uint16_t(stale & ~(1u << attribute));
                cmd.DisableVertexAttribute(uint8_t(attribute));
            }
        }
        g_state.meshAttributes = attributes;
    }
    cmd.DrawInlineArray(primitive, vertexCount * decl.stride / 4, vertices);
}

// @func 0x00537B7C FindVertexStream
const AglVertexStream* FindVertexStream(const AglVertexStream* streams, uint32_t attribute,
                                        uint32_t attributeOffset)
{
    for (; streams->size != 0; ++streams) {
        if (streams->attribute == attribute && streams->attributeOffset == attributeOffset)
            return streams;
    }
    return nullptr;
}

// @func 0x0053C7EC AglRenderer::BindTexture
void ApiBindTexture(const AglTextureImage* texture, uint32_t unit, int sampler)
{
    BindTexture(texture, unit, sampler);
}

// @func 0x0053C80C AglRenderer::Begin2DPass
void ApiBegin2DPass(bool disableBlend, uint32_t clearConstant)
{
    Begin2DPass(disableBlend, clearConstant);
}

// @func 0x0053C830 AglRenderer::SetDefault3DState
// @func 0x0054338C AglRenderer::SetDefault3DState (copy 2)
void ApiSetDefault3DState()
{
    SetDefault3DState();
}

// @func 0x0053C850 AglRenderer::CommitDrawState
void ApiCommitDrawState()
{
    CommitDrawState();
}

// @func 0x0051279C InvalidateRenderState
void InvalidateRenderState()
{
    AglRenderState& st = g_state;
    st.field_10A4 = 0;
    st.boundVertexBuffer = nullptr;
    st.inlineLayout = nullptr;
    st.boundVertexDecl = nullptr;
    st.vertexProgram = nullptr;
    st.vertexProgramBlock = nullptr;
    st.material = nullptr;
    st.meshAttributes = 0xFFFF;
    st.field_10F8 = 0;
    for (auto& texture : st.textures)
        texture = nullptr;
    st.fogLayer = -1;
    st.samplerMinFilter[0] = st.samplerMinFilter[1] = 0;
    st.materialDirty = false;
    st.stencilFront = AglStencilState();
    st.stencilBack = AglStencilState();
    GetDrawList().InvalidateCache();
    // The blend, depth and cull state last taken from a material: whoever
    // sets these directly (the ink outlines, full screen passes) ends here,
    // and the next material must not take its own state for being set.
    InvalidateMaterialStateCache();
}

// @func 0x004FCC34 UploadViewSpaceMatrix
void UploadViewSpaceMatrix(const ape::Matrix34& viewSpace)
{
    const ape::Matrix44& p = GetViewConstants().projection;
    const ape::Vec3* rows[4] = { &viewSpace.xAxis, &viewSpace.yAxis, &viewSpace.zAxis, &viewSpace.translation };
    float m[4][4];
    for (int i = 0; i < 4; ++i) {
        // The axes are directions; the translation row carries w = 1.
        const ape::Vec3& r = *rows[i];
        const float w = i == 3 ? 1.0f : 0.0f;
        m[i][0] = r.x * p.rows[0].x + r.y * p.rows[1].x + r.z * p.rows[2].x + w * p.rows[3].x;
        m[i][1] = r.x * p.rows[0].y + r.y * p.rows[1].y + r.z * p.rows[2].y + w * p.rows[3].y;
        m[i][2] = r.x * p.rows[0].z + r.y * p.rows[1].z + r.z * p.rows[2].z + w * p.rows[3].z;
        m[i][3] = r.x * p.rows[0].w + r.y * p.rows[1].w + r.z * p.rows[2].w + w * p.rows[3].w;
    }
    float transposed[16];
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            transposed[c * 4 + r] = m[r][c];
    Cmd().SetVertexProgramConstants(0, 16, transposed);
}

// @func 0x005011A0 ApplyParticleStencilMask
void ApplyParticleStencilMask(bool masked)
{
    if (!masked)
        return;
    gpu::CommandList& cmd = Cmd();
    cmd.SetStencilTestEnable(true);
    AglStencilState& front = g_state.stencilFront;
    front.fail = front.depthFail = front.depthPass = gpu::StencilOp::Keep;
    front.func = gpu::CompareFunc::Equal;
    front.ref = 0x20;
    front.mask = 0x20;
    front.writeMask = 0xFF;
    cmd.SetStencilOp(front.fail, front.depthFail, front.depthPass);
    cmd.SetStencilMask(front.writeMask);
    cmd.SetStencilFunc(front.func, front.ref, front.mask);
}

// @func 0x0053B668 AglRenderSurface::Bind
// The back buffer binds the surfaces of the display buffer (and eye) being
// drawn, or its multisampled pair in AA modes 2 and 4 while the frame is
// not being resolved; other surfaces bind their colour buffer and depth
// with multisampling off.
void BindRenderSurface(const AglRenderSurface* surface, bool clear)
{
    if (!surface)
        return;
    if (surface == GetBackBuffer()) {
        const uint32_t aaMode = SurfaceAAMode(*surface);
        if (aaMode == 2 || aaMode == 4) {
            if (surface->field_88 == 0 && surface->field_89 != 0 && surface->field_8A == 0) {
                const AglBackBufferViews& views = GetBackBufferViews();
                const bool stereo = GetDisplaySettings().stereoOutput;
                SetRenderTargets(stereo ? views.stereoMsaaDepth : views.msaaDepth,
                                 stereo ? views.stereoMsaaColor : views.msaaColor, 0);
                Cmd().SetAntiAliasingControl(true, false, false, 0xFFFF);
            } else {
                BindBackBufferTargets();
            }
        } else if (aaMode == 1) {
            BindBackBufferTargets();
        }
        // NOTE: AA modes 0 and 3 leave the targets as they are, as on the console.
    } else {
        Cmd().SetAntiAliasingControl(false, false, false, 0xFFFF);
        const AglSurface* color = SurfaceDisplayIndex(*surface) != 0 ? surface->color2 : surface->color;
        SetRenderTargets(surface->depth, color, 0);
    }
    gpu::CommandList& cmd = Cmd();
    cmd.SetColorMask(surface->colorMask);
    cmd.SetDepthTestEnable(g_state.depthEnabled);
    cmd.SetDepthFunc(gpu::CompareFunc::LEqual);
    const uint16_t rect[4] = { 0, 0, static_cast<uint16_t>(surface->width), static_cast<uint16_t>(surface->height) };
    SetViewportRect(rect);
    if (clear && surface->clearMask != 0) {
        const uint32_t color = 0xFF000000u | (uint32_t(surface->clearColor[0]) << 16) |
                               (uint32_t(surface->clearColor[1]) << 8) | surface->clearColor[2];
        ClearTargets(1.0f, surface->clearMask, color, 0, 0xFF);
    }
}

} // namespace agl
