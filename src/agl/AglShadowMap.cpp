// openTIT - Agl shadow maps: cascade settings and the shadow map object.
#include "agl/AglShadowMap.h"

#include "agl/AglEdgeGeometry.h"
#include "agl/AglDrawBucket.h"
#include "agl/AglInit.h"
#include "agl/AglPostProcShaders.h"
#include "agl/AglRenderQueue.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "agl/AglVideo.h"
#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "platform/Platform.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace agl {

namespace {
AglShadowSettings* g_shadowSettings = nullptr;

// Vertex layout of the shadow casters: a float3 position (0x010DD500,
// stream table 0x00F66F98).
AglVertexDecl g_shadowCasterDecl;
const AglVertexStream kShadowCasterStreams[] = {
    { 0, static_cast<uint8_t>(gpu::VertexAttribType::Float), 3, 0, 0, false },
    { 0, 0, 0, 0, 0, false },
};
constexpr uint32_t kShadowCasterStride = 12;
} // namespace

const AglVertexDecl* GetShadowCasterVertexDecl()
{
    return &g_shadowCasterDecl;
}

// @func 0x0052CB34 AglShadowSettings::OnInstall
void AglShadowSettings::OnInstall()
{
    VertexDeclInit(&g_shadowCasterDecl, kShadowCasterStreams, kShadowCasterStride);
    for (uint8_t i = 0; i < cascadeCount; ++i)
        cascades[i]->Install(*this);
}

// @func 0x0052DA10 AglShadowSettings::AglShadowSettings
// The light points straight down by default.
// NOTE: the console initialises the four floats at 0x30 (the hook's sun
// colour) to 0, 0, 0.05, 0.5.
AglShadowSettings::AglShadowSettings()
{
    sunDirection.x = 0.0f;
    sunDirection.y = -1.0f;
    sunDirection.z = 0.0f;
    sunColor[0] = 0.0f;
    sunColor[1] = 0.0f;
    sunColor[2] = 0.05f;
    sunColor[3] = 0.5f;
}

AglShadowSettings& GetShadowSettings()
{
    if (!g_shadowSettings)
        InitShadowSettings();
    return *g_shadowSettings;
}

// @func 0x0052DACC InitShadowSettings
void InitShadowSettings()
{
    static AglShadowSettings settings;
    g_shadowSettings = &settings;
}

// @func 0x0052D018 AglShadowSettings::SetCascades
void AglShadowSettings::SetCascades(AglShadowMap* const* maps, uint8_t count)
{
    cascadeCount = count;
    for (uint8_t i = 0; i < count && i < kMaxCascades; ++i)
        cascades[i] = maps[i];
}

// @func 0x0052DAEC AglShadowSettings::GetDeferredVariant
int AglShadowSettings::GetDeferredVariant(uint32_t variantFlags, int cascade) const
{
    const bool soft = (variantFlags & kVariant_Soft) != 0;
    const int taps = soft ? 2 : 4;
    // Later cascades use fewer filter taps.
    // (The console's unsigned divide yields 0 for a zero split count.)
    const int step = cascadeCount ? static_cast<int>((taps + 1u) / cascadeCount) : 0;
    const int reduced = taps - cascade * step;
    int variant = std::max(reduced, soft ? 1 : 0);
    if (variantFlags & kVariant_NoFilter)
        variant = 10;
    else if (soft)
        variant += 5;
    return variant;
}

// @func 0x007A2278 AglShadowCaster::~AglShadowCaster
// @func 0x007A2288 AglShadowCaster::~AglShadowCaster (deleting)
AglShadowCaster::~AglShadowCaster() = default;

// @func 0x007A22CC AglShadowCaster::Slot4
void AglShadowCaster::Slot4()
{
}

// @func 0x007A22D0 AglShadowCaster::RefineLightFrustum
void AglShadowCaster::RefineLightFrustum(const ape::Vec4* /*corners*/, const ape::Matrix34& /*camera*/)
{
}

namespace {

// The depth surface of a render surface. Surfaces that render into the
// display's depth buffer (flag bit 25) use the depth buffer of the eye
// being drawn.
// NOTE: the console reads that from the render surface's own per-eye
// slots (0x48/0x58 for mono with/without the resolve copy, 0x78/0x7C for
// the left/right eye); the port's display depth images stand in for them.
constexpr uint32_t kSurfaceFlag_DisplayDepth = 1u << 25;
AglSurface* DepthSourceOf(const AglRenderSurface& surface)
{
    if (surface.flags & kSurfaceFlag_DisplayDepth) {
        if (const AglTextureImage* depth = GetEyeDepthImage())
            return depth->surface;
    }
    return surface.depth;
}

// Frees a texture image the cascade created (and its surface unless it is
// a view of someone else's).
void DestroyTextureImage(AglTextureImage*& image)
{
    if (!image)
        return;
    if (!image->isView && image->surface) {
        SurfaceDestroy(image->surface);
        image->surface = nullptr;
    }
    MemBlockFree(&image->mem);
    delete image;
    image = nullptr;
}

} // namespace

// @func 0x00549160 AglShadowMapBase::Install
// Creates the cascade's part of the shared depth target: a surface view at
// the cascade's viewport, a depth-compare texture of it and, for the shadow
// depth formats, a second texture reading the same memory as plain depth.
void AglShadowMapBase::Install(AglShadowSettings& settings)
{
    AglSurface* source = DepthSourceOf(*settings.renderTarget->surface);

    depthImage = new AglTextureImage;
    // NOTE: the console view also takes the viewport's x offset, which the
    // port's surface views do not model (the cascades are stacked vertically).
    depthView = SurfaceCreateView(source, viewport[2], viewport[3], viewport[1]);
    TextureFromSurface(depthImage, depthView);

    const uint32_t format = depthView->format;
    uint32_t plainFormat;
    if (format == kAglFmt_ShadowZ16)
        plainFormat = kAglFmt_Z16;
    else if (format == kAglFmt_ShadowZ24S8)
        plainFormat = kAglFmt_D24S8;
    else
        return;

    // Build the plain depth texture by presenting the view in the plain
    // format for a moment.
    depthView->format = plainFormat;
    rawDepthImage = new AglTextureImage;
    TextureFromSurface(rawDepthImage, depthView);
    depthView->format = format;
    Reset();
}

// @func 0x00548D44 AglShadowMapBase::~AglShadowMapBase
// @func 0x005490F8 AglShadowMapBase::~AglShadowMapBase (deleting)
// The shadow map class's destructor (0x00549140) only runs this one:
// @func 0x00549140 AglShadowMap::~AglShadowMap (body)
// NOTE: the surface view is not released (as on the console).
AglShadowMapBase::~AglShadowMapBase()
{
    DestroyTextureImage(depthImage);
    DestroyTextureImage(rawDepthImage);
}

// @func 0x007A3AD4 AglShadowMapBase::Slot5
void AglShadowMapBase::Slot5()
{
}

// @func 0x00548D14 AglShadowMapBase::AglShadowMapBase
AglShadowMapBase::AglShadowMapBase()
{
    for (uint16_t& v : viewport)
        v = 0;
    depthImage = nullptr;
    rawDepthImage = nullptr;
    debugView = false;
}

// @func 0x005493F4 AglShadowMapBase::ToggleDebugView
void AglShadowMapBase::ToggleDebugView()
{
    debugView = !debugView;
}

namespace {
// @func 0x0052AA48 AglShadowMapBase::LatchFrame
// Rewinds the caster record cursor to the start of its block.
void LatchFrame(AglShadowMapBase* map)
{
    map->casterRecords.clear();
}
}

// @func 0x005493B0 AglShadowMapBase::Reset
void AglShadowMapBase::Reset()
{
    LatchFrame(this);
    jobBlock = nullptr;
    jobBlockReturn = nullptr;
    casterDraws.clear();
}

bool AglShadowMapBase::HasCasters() const
{
    return (jobBlock && jobBlockReturn) || !casterDraws.empty();
}

void AglShadowMapBase::AddCaster(const AglShadowCasterRecord& record)
{
    constexpr size_t kMaxCasterRecords = 0x1000 / 16;
    if (casterRecords.size() >= kMaxCasterRecords || !record.mesh || !record.world)
        return;
    casterRecords.push_back(record);
    // What the SPU caster job made of the record: a draw of every part of
    // the shadow mesh with the instance's transform (the transform is the
    // change key, so it is uploaded once per instance).
    const AglTopology& mesh = *record.mesh;
    for (uint16_t i = 0; i < mesh.meshCount; ++i) {
        const AglTopology::MeshEntry& part = mesh.meshes[i];
        AglShadowCasterDraw draw;
        draw.world = *record.world;
        draw.mesh = part.mesh;
        draw.material = part.material;
        draw.drawArg = 0;
        draw.matrixKey = record.world;
        draw.bones = record.bones;
        draw.boneCount = record.boneCount;
        casterDraws.push_back(draw);
    }
}

// ---------------------------------------------------------------------------
// Cascade pass

namespace {

constexpr uint32_t kMaxCasterDraws = 512;
// Vertex constant registers of the caster transform (object to light clip).
constexpr uint32_t kCasterMatrixRegister = 0;

ape::Matrix44 Transposed(const ape::Matrix44& m)
{
    const float* a = &m.rows[0].x;
    ape::Matrix44 t;
    float* b = &t.rows[0].x;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            b[c * 4 + r] = a[r * 4 + c];
    return t;
}

// An affine transform (three axes and a translation) followed by 'm'.
ape::Matrix44 AffineTimes(const ape::Matrix34& a, const ape::Matrix44& m)
{
    ape::Matrix44 affine;
    affine.rows[0] = { a.xAxis.x, a.xAxis.y, a.xAxis.z, 0.0f };
    affine.rows[1] = { a.yAxis.x, a.yAxis.y, a.yAxis.z, 0.0f };
    affine.rows[2] = { a.zAxis.x, a.zAxis.y, a.zAxis.z, 0.0f };
    affine.rows[3] = { a.translation.x, a.translation.y, a.translation.z, 1.0f };
    ape::Matrix44 out;
    ape::Matrix44Mul(out, affine, m);
    return out;
}

} // namespace

// @func 0x005495D8 BeginShadowCasterState
// State of the cascade pass: depth offset from the settings (the constant
// bias scaled to the depth format's precision), depth test and writes as
// the depth target allows, no blending, back faces culled, colour writes off.
void BeginShadowCasterState(const AglShadowSettings& settings)
{
    gpu::CommandList& cmd = Cmd();
    const AglRenderState& state = GetRenderState();

    const float factor = settings.field_40;
    float bias = settings.intensity;
    bool offset = !(factor == 0.0f && bias == 0.0f) && state.depthEnabled && state.depthTarget;
    if (offset) {
        switch (state.depthTarget->format) {
        case kAglFmt_ShadowZ16:
        case kAglFmt_Z16:
            bias *= 65536.0f;
            break;
        case kAglFmt_ShadowZ24S8:
        case kAglFmt_D24S8:
            bias *= 16777216.0f;
            break;
        default:
            // NOTE: the console also raises an error flag (0x011DE2C4).
            offset = false;
            break;
        }
    }
    cmd.SetPolygonOffset(offset, factor, bias);

    cmd.SetDepthMask(state.depthEnabled);
    cmd.SetDepthTestEnable(state.depthEnabled);
    cmd.SetDepthFunc(gpu::CompareFunc::LEqual);
    cmd.SetBlendEnable(false);
    cmd.SetCullFaceEnable(true);
    cmd.SetFrontFace(gpu::FrontFace::CCW);
    cmd.SetColorMask(0);
}

// @func 0x00549860 EndShadowCasterState
// @func 0x0058CF08 EndShadowCasterState (copy in the world's shadow pass)
// Colour writes back on, depth offset off.
void EndShadowCasterState()
{
    gpu::CommandList& cmd = Cmd();
    cmd.SetColorMask(gpu::kColorMask_All);
    cmd.SetPolygonOffset(false, 0.0f, 0.0f);
}

// @func 0x0052D938 AglShadowMap::BindCasterPrograms
void AglShadowMapBase::BindCasterPrograms(const AglSubMesh* mesh)
{
    const AglPassShaders& shaders = GetPassShaders();
    const bool skinned = mesh && mesh->platformData && mesh->skinMatrices;
    AglShaderPair pair;
    pair.vertex = skinned ? shaders.shadowDepthSkinnedVP : shaders.shadowDepthVP;
    pair.fragment = shaders.shadowDepthFP;
    BindPassPrograms(pair);
}

// @func 0x005499D8 AglShadowMapBase::DrawCasters
// Draws the queued casters whose material casts shadows: the caster's
// object to light clip transform is uploaded when its matrix changes, then
// the mesh is drawn with whatever vertex layout it has.
// NOTE: meshes drawn through their GPU side buffers go to the platform
// mesh path on the console (with the job record of the current buffer),
// which fed the SPUs; here they draw from their own (or posed) vertices.
void AglShadowMapBase::DrawCasters() const
{
    gpu::CommandList& cmd = Cmd();
    const size_t count = std::min<size_t>(casterDraws.size(), kMaxCasterDraws);
    const void* uploadedKey = nullptr;
    AglDrawParams params;
    for (size_t i = 0; i < count; ++i) {
        const AglShadowCasterDraw& caster = casterDraws[i];
        if (!caster.material || !(caster.material->flags & AglMaterial::kFlag_20))
            continue;
        if (caster.matrixKey != uploadedKey) {
            uploadedKey = caster.matrixKey;
            params = AglDrawParams{};
            params.matrix = caster.world;
            if (caster.bones && caster.boneCount)
                SetDrawBonePalette(params, caster.bones, caster.boneCount);
            const ape::Matrix44 m = Transposed(AffineTimes(params.matrix, lightViewProj));
            cmd.SetVertexProgramConstants(kCasterMatrixRegister, 16, &m.rows[0].x);
        }
        const AglSubMesh* mesh = caster.mesh;
        if (!mesh)
            continue;
        BindVertexArrays(mesh->vertexDecl, DrawVertices(*mesh, params.bonePalette, params.boneCount));
        CommitFragmentProgram();
        const auto prim = static_cast<gpu::PrimitiveType>(mesh->primitive);
        if (mesh->indexCount == 0)
            cmd.DrawArrays(prim, 0, mesh->vertexCount);
        else
            cmd.DrawIndexArray(prim, mesh->indexCount, static_cast<gpu::IndexType>(mesh->field_3C),
                               mesh->indices.Ptr());
    }
}

namespace {
// @func 0x005393FC DrawCasterSubMesh
// One caster part through the shadow path: its programs and vertex arrays,
// then the draw. NOTE: the console also uploads the part's bone palette
// (registers 0x40.., three rows per bone) here; the PC sets the palette per
// record (SetDrawBonePalette).
void DrawCasterSubMesh(const AglSubMesh& mesh, const float* palette, uint32_t boneCount)
{
    gpu::CommandList& cmd = Cmd();
    AglShadowMapBase::BindCasterPrograms(&mesh);
    BindVertexArrays(mesh.vertexDecl, DrawVertices(mesh, palette, boneCount));
    CommitFragmentProgram();
    const auto prim = static_cast<gpu::PrimitiveType>(mesh.primitive);
    if (mesh.indexCount == 0)
        cmd.DrawArrays(prim, 0, mesh.vertexCount);
    else
        cmd.DrawIndexArray(prim, mesh.indexCount, static_cast<gpu::IndexType>(mesh.field_3C), mesh.indices.Ptr());
}
} // namespace

// @func 0x0058D088 AglShadowMapBase::DrawCasterRecords
// NOTE: the console builds one render item from the shadow mesh's first
// part and draws it once per casting material (from the last part to the
// first) through the material's shadow path; the PC draws each casting
// part with its own mesh.
void AglShadowMapBase::DrawCasterRecords() const
{
    constexpr size_t kMaxRecords = 0x100;
    constexpr float kMinScale = 1e-5f;
    gpu::CommandList& cmd = Cmd();
    const size_t count = std::min(casterRecords.size(), kMaxRecords);
    for (size_t i = 0; i < count; ++i) {
        const AglShadowCasterRecord& record = casterRecords[i];
        // Opacity 0x80..0xFF maps to 0..1.
        const float opacity = float(int(record.opacity) - 0x80) / 127.0f;
        if (std::fabs(opacity) < kMinScale || !record.world || !record.mesh)
            continue;
        AglDrawParams params;
        params.matrix = *record.world;
        if (record.bones && record.boneCount)
            SetDrawBonePalette(params, record.bones, record.boneCount);
        ape::Matrix34ScaleRotation(opacity * record.fade, params.matrix);
        const ape::Matrix44 m = Transposed(AffineTimes(params.matrix, lightViewProj));
        cmd.SetVertexProgramConstants(kCasterMatrixRegister, 16, &m.rows[0].x);

        const AglTopology& mesh = *record.mesh;
        for (int part = int(mesh.meshCount) - 1; part >= 0; --part) {
            const AglTopology::MeshEntry& entry = mesh.meshes[part];
            if (!entry.material || !(entry.material->flags & AglMaterial::kFlag_20) || !entry.mesh)
                continue;
            DrawCasterSubMesh(*entry.mesh, params.bonePalette, params.boneCount);
        }
    }
}

// @func 0x00549F30 AglShadowSettings::RenderCascades
// Waits for the caster jobs, then (when any cascade has casters) clears the
// shared depth target and draws every cascade into its viewport. Marks the
// frame as rendered.
void AglShadowSettings::RenderCascades()
{
    while (field_80.load() != 0)
        plat::SleepUsec(300);

    bool anyCasters = false;
    for (uint8_t i = 0; i < cascadeCount && !anyCasters; ++i)
        anyCasters = cascades[i]->HasCasters();
    if (!anyCasters)
        return;

    gpu::CommandList& cmd = Cmd();
    SetRenderTargets(DepthSourceOf(*renderTarget->renderCopy->surface), nullptr, 0);
    ClearTargets(1.0f, 3 /* depth and stencil */, 0, 0, 0xFF);
    BeginShadowCasterState(*this);

    for (uint8_t i = 0; i < cascadeCount; ++i) {
        AglShadowMap* cascade = cascades[i];
        const uint16_t* vp = cascade->viewport;
        const float scale[4] = { float(vp[2]) * 0.5f, float(vp[3]) * -0.5f, 1.0f, 0.0f };
        const float offset[4] = { float(vp[0]) + scale[0], float(vp[1]) + float(vp[3]) * 0.5f, 0.0f, 0.0f };
        cmd.SetViewport(vp[0], vp[1], vp[2], vp[3], 0.0f, 1.0f, scale, offset);
        cmd.SetScissor(vp[0], vp[1], vp[2], vp[3]);
        cascade->Slot5();
        // NOTE: on the console the SPU caster job records a command block
        // per cascade, which is called here (its end patched to jump back).
        // Nothing records one on the PC.
        cascade->DrawCasters();
        InvalidateRenderState();
    }

    EndShadowCasterState();
    BindViewTargets();
    flags |= kFlag_Rendered;
}

// @func 0x0054A420 AglShadowSettings::OnFrame
void AglShadowSettings::OnFrame()
{
    if (cascadeCount == 0 || !renderTarget)
        return;
    if (!(flags & (kFlag_DebugView | kFlag_Rendered)))
        RenderCascades();
    ComposeShadows();
}

// Part of EndRenderFrame (0x005105E0).
void AglShadowSettings::OnRenderEnd()
{
    flags &= ~kFlag_Rendered;
    for (uint8_t i = 0; i < cascadeCount; ++i) {
        cascades[i]->ToggleDebugView();
        cascades[i]->Reset();
    }
}

// @func 0x0052CC88 AglShadowSettings::ComposeShadows
// Once the cascades are rendered and the view being drawn is a main view
// (render target field_100 bit 0), the deferred shadows are drawn over it;
// the debug view first clears the stencil and draws the caster boxes.
void AglShadowSettings::ComposeShadows()
{
    if (cascadeCount == 0 || !renderTarget)
        return;
    const AglRenderTarget* view = GetRenderingView();
    if (!view || !(view->field_100 & 1))
        return;
    if (!(flags & kFlag_Rendered))
        return;
    if (flags & kFlag_DebugView) {
        ClearTargets(1.0f, 2 /* stencil */, 0, 0, 0xFF);
        DrawDebugView();
    }
    DrawShadows();
    InvalidateRenderState();
}

// @func 0x0052BC9C AglShadowSettings::DrawCasterBox
// The box is drawn as one triangle strip with the first technique of
// built-in material 2, colour writes off and depth tested (less, no
// writes): front faces failing the depth test wrap the stencil up, back
// faces down, so the pixels inside the box keep a non-zero count.
// NOTE: the console draws both sides in one pass with two-sided stencil;
// the port's command list has one stencil state, so it draws the front and
// the back faces in two culled passes. The state left behind is the
// console's (depth test equal with writes, blending on, front face CW).
void AglShadowSettings::DrawCasterBox(const ape::Aabb& box, const ape::Matrix34& transform) const
{
    const ape::Vec3& a = box.min;
    const ape::Vec3& b = box.max;
    // Fourteen corners covering the six faces as a strip.
    const float strip[14][3] = {
        { b.x, b.y, a.z }, { a.x, b.y, a.z }, { b.x, b.y, b.z }, { a.x, b.y, b.z },
        { a.x, a.y, b.z }, { a.x, b.y, a.z }, { a.x, a.y, a.z }, { b.x, b.y, a.z },
        { b.x, a.y, a.z }, { b.x, b.y, b.z }, { b.x, a.y, b.z }, { a.x, a.y, b.z },
        { b.x, a.y, a.z }, { a.x, a.y, a.z },
    };

    const AglRenderTarget* view = GetRenderingView();
    if (!view)
        return;
    const ape::Matrix44 clip = Transposed(AffineTimes(transform, view->viewProj));

    gpu::CommandList& cmd = Cmd();
    AglRenderState& state = GetRenderState();
    AglStencilState& front = state.stencilFront;
    auto setStencil = [&](gpu::StencilOp depthFail, uint32_t writeMask) {
        front.fail = gpu::StencilOp::Keep;
        front.depthFail = depthFail;
        front.depthPass = gpu::StencilOp::Keep;
        front.func = gpu::CompareFunc::Always;
        front.ref = 0;
        front.mask = 0;
        front.writeMask = writeMask;
        cmd.SetStencilOp(front.fail, front.depthFail, front.depthPass);
        cmd.SetStencilFunc(front.func, front.ref, front.mask);
        cmd.SetStencilMask(front.writeMask);
        state.stencilBack = front;
    };

    cmd.SetStencilTestEnable(true);
    cmd.SetDepthTestEnable(state.depthEnabled);
    cmd.SetDepthFunc(gpu::CompareFunc::Less);
    cmd.SetDepthMask(false);
    cmd.SetBlendEnable(false);
    cmd.SetColorMask(0);

    const AglMaterial* material = GetBuiltinMaterial(2);
    if (material && material->shaderClass)
        BindTechniquePrograms(material->shaderClass->GetTechnique(0));
    cmd.SetVertexProgramConstants(0, 16, &clip.rows[0].x);

    cmd.SetCullFaceEnable(true);
    cmd.SetCullFace(gpu::CullFace::Back);
    setStencil(gpu::StencilOp::IncrWrap, 0xFF);
    DrawInlineVertices(gpu::PrimitiveType::TriangleStrip, 14, strip, *GetShadowCasterVertexDecl());
    cmd.SetCullFace(gpu::CullFace::Front);
    setStencil(gpu::StencilOp::DecrWrap, 0xFF);
    DrawInlineVertices(gpu::PrimitiveType::TriangleStrip, 14, strip, *GetShadowCasterVertexDecl());
    cmd.SetCullFace(gpu::CullFace::Back);

    cmd.SetStencilTestEnable(false);
    setStencil(gpu::StencilOp::Keep, 0);
    cmd.SetDepthTestEnable(state.depthEnabled);
    cmd.SetDepthFunc(gpu::CompareFunc::Equal);
    cmd.SetDepthMask(state.depthEnabled);
    cmd.SetBlendEnable(true);
    cmd.SetColorMask(gpu::kColorMask_All);
    cmd.SetCullFaceEnable(true);
    cmd.SetFrontFace(gpu::FrontFace::CW);
}

// @func 0x0052C6B8 AglShadowSettings::DrawDebugView
// Every caster of every cascade as a box seen from the light: the corners
// of its definition's box are turned into the light's orientation (a look
// from the origin along the sun direction, with Y up unless the sun is
// vertical, then X), their bounds taken there and drawn with the
// instance's transform followed by the light's inverse orientation.
// NOTE: as on the console, the box is built from the untransformed corners
// and the instance transform applied before the inverse orientation.
void AglShadowSettings::DrawDebugView()
{
    const ape::Vec3 origin = { 0.0f, 0.0f, 0.0f, 0.0f };
    const ape::Vec3 kUp = { 0.0f, 1.0f, 0.0f, 0.0f };
    const ape::Vec3 kAlternateUp = { 1.0f, 0.0f, 0.0f, 0.0f };
    const float facing = sunDirection.x * kUp.x + sunDirection.y * kUp.y + sunDirection.z * kUp.z;
    const ape::Vec3& up = std::fabs(std::fabs(facing) - 1.0f) < 1e-5f ? kAlternateUp : kUp;
    ape::Matrix44 lightView{};
    ape::MatrixLookAt(lightView, origin, sunDirection, up);
    lightView.rows[0].w = lightView.rows[1].w = lightView.rows[2].w = 0.0f;
    lightView.rows[3].w = 1.0f;

    // The inverse orientation: the transposed rotation with the negated
    // translation turned back.
    ape::Matrix34 lightToWorld{};
    const ape::Vec4* r = lightView.rows;
    lightToWorld.xAxis = { r[0].x, r[1].x, r[2].x, 0.0f };
    lightToWorld.yAxis = { r[0].y, r[1].y, r[2].y, 0.0f };
    lightToWorld.zAxis = { r[0].z, r[1].z, r[2].z, 0.0f };
    const ape::Vec3 t = { -r[3].x, -r[3].y, -r[3].z, 0.0f };
    lightToWorld.translation = { t.x * lightToWorld.xAxis.x + t.y * lightToWorld.yAxis.x + t.z * lightToWorld.zAxis.x,
                                 t.x * lightToWorld.xAxis.y + t.y * lightToWorld.yAxis.y + t.z * lightToWorld.zAxis.y,
                                 t.x * lightToWorld.xAxis.z + t.y * lightToWorld.yAxis.z + t.z * lightToWorld.zAxis.z,
                                 0.0f };

    for (uint8_t c = 0; c < cascadeCount; ++c) {
        for (const AglShadowCasterRecord& caster : cascades[c]->casterRecords) {
            if (!caster.localBounds || !caster.world)
                continue;
            const ape::Aabb& local = *caster.localBounds;
            ape::Aabb box{ { FLT_MAX, FLT_MAX, FLT_MAX, 0.0f }, { -FLT_MAX, -FLT_MAX, -FLT_MAX, 0.0f } };
            for (int i = 0; i < 8; ++i) {
                const float x = (i & 1) ? local.min.x : local.max.x;
                const float y = (i & 2) ? local.min.y : local.max.y;
                const float z = (i & 4) ? local.min.z : local.max.z;
                const float lx = x * r[0].x + y * r[1].x + z * r[2].x + r[3].x;
                const float ly = x * r[0].y + y * r[1].y + z * r[2].y + r[3].y;
                const float lz = x * r[0].z + y * r[1].z + z * r[2].z + r[3].z;
                box.min = { std::min(box.min.x, lx), std::min(box.min.y, ly), std::min(box.min.z, lz), 0.0f };
                box.max = { std::max(box.max.x, lx), std::max(box.max.y, ly), std::max(box.max.z, lz), 0.0f };
            }
            ape::Matrix34 transform{};
            ape::Matrix34MulRotationKeepTranslation(transform, *caster.world, lightToWorld);
            ape::Matrix34TransformPoint(transform.translation, caster.world->translation, lightToWorld);
            DrawCasterBox(box, transform);
        }
    }
}

// @func 0x0054CB58 AglSunShadowSettings::DrawShadows
// Shadows go where the stencil masks bits 0x50 to zero; with kFlag_Dirty
// a second, half strength pass without filtering covers the pixels whose
// stencil is 0x40.
void AglSunShadowSettings::DrawShadows()
{
    gpu::CommandList& cmd = Cmd();
    AglRenderState& state = GetRenderState();
    cmd.SetStencilTestEnable(true);

    const bool soft = !(std::fabs(field_50) < 1e-5f && std::fabs(field_4C) < 1e-5f);
    auto applyStencil = [&](int32_t ref, uint32_t mask) {
        AglStencilState& front = state.stencilFront;
        front.fail = front.depthFail = front.depthPass = gpu::StencilOp::Keep;
        front.func = gpu::CompareFunc::Equal;
        front.ref = ref;
        front.mask = mask;
        front.writeMask = 0;
        cmd.SetStencilOp(front.fail, front.depthFail, front.depthPass);
        cmd.SetStencilMask(front.writeMask);
        cmd.SetStencilFunc(front.func, front.ref, front.mask);
    };

    applyStencil(0, 0x50);
    DrawDeferredShadowPass(soft ? uint32_t(kVariant_Soft) : 0u, 1.0f);
    if (flags & kFlag_Dirty) {
        applyStencil(0x40, 0xFF);
        DrawDeferredShadowPass(kVariant_NoFilter, 0.5f);
    }
    cmd.SetStencilTestEnable(false);
}

// @func 0x0054C268 AglShadowSettings::DrawDeferredShadowPass
// Full screen passes over the view's depth: each cascade shades the part of
// the depth range its split covers (depth bounds test), projecting the
// view's pixels into its shadow map (vertex constants 2..5) and blending
// the shadow colour over the scene.
void AglShadowSettings::DrawDeferredShadowPass(uint32_t variantFlags, float strength)
{
    static const float kZero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };   // 0x01164870

    const AglRenderTarget* view = GetRenderingView();
    gpu::CommandList& cmd = Cmd();
    AglRenderState& state = GetRenderState();

    // Linear depth from the depth buffer: 1/z = x + depth * y.
    const float camDepthParams[4] = {
        1.0f / view->zNear, (view->zNear - view->zFar) / (view->zFar * view->zNear), 0.0f, 0.0f
    };
    const AglRenderSurface* target = renderTarget->renderCopy->surface;
    const float targetWidth = float(target->width);
    const float targetHeight = float(target->height);
    const AglTextureImage* sceneDepth = GetEyeDepthImage();

    const AglPassShaders& shaders = GetPassShaders();
    if (state.vertexProgram != shaders.deferredShadowVP) {
        state.vertexProgram = shaders.deferredShadowVP;
        state.boundVertexBuffer = nullptr;
        if (shaders.deferredShadowVP && state.vertexProgramBlock != &shaders.deferredShadowVP->commands) {
            state.vertexProgramBlock = &shaders.deferredShadowVP->commands;
            cmd.Call(shaders.deferredShadowVP->commands);
        }
    }
    cmd.SetVertexProgramConstants(1, 4, kZero);

    Begin2DPass(false, 0);
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(gpu::BlendFactor::SrcAlpha, gpu::BlendFactor::OneMinusSrcAlpha, gpu::BlendFactor::SrcAlpha,
                     gpu::BlendFactor::OneMinusSrcAlpha);
    cmd.SetBlendEquation(gpu::BlendEquation::Add, gpu::BlendEquation::Add);
    cmd.InvalidateTextureCache(gpu::TextureCacheKind::Fragment);
    BindTexture(sceneDepth, 0, 1);
    cmd.SetDepthBoundsTestEnable(true);

    // Unit 1 samples the cascades with a depth comparison.
    constexpr uint8_t kShadowUnit = 1;
    constexpr uint8_t kDepthCompareLess = 1;
    cmd.SetTextureAddress(kShadowUnit, gpu::TextureWrap::ClampToEdge, gpu::TextureWrap::ClampToEdge,
                          gpu::TextureWrap::ClampToEdge, 0, kDepthCompareLess, 0);
    const uint8_t minFilter = state.samplerMinFilter[1];
    const uint8_t magFilter = state.samplerMagFilter[1];
    cmd.SetTextureFilter(kShadowUnit, 0,
                         minFilter ? static_cast<gpu::TextureMinFilter>(minFilter) : gpu::TextureMinFilter::Linear,
                         magFilter ? static_cast<gpu::TextureMagFilter>(magFilter) : gpu::TextureMagFilter::Linear,
                         1);

    for (uint8_t i = 0; i < cascadeCount; ++i) {
        const AglShadowMap* cascade = cascades[i];

        // Depth bounds of the cascade's slice.
        ape::Vec4 nearClip, farClip;
        ape::Matrix44TransformPoint(nearClip, ape::Vec3{ 0.0f, 0.0f, -cascade->splitNearDepth, 0.0f },
                                    view->projection);
        ape::Matrix44TransformPoint(farClip, ape::Vec3{ 0.0f, 0.0f, -cascade->splitFarDepth, 0.0f },
                                    view->projection);
        cmd.SetDepthBounds(nearClip.z / nearClip.w, farClip.z / farClip.w);

        AglFragmentProgram* fp = shaders.deferredShadowFP[GetDeferredVariant(variantFlags, i)];
        if (state.fragmentProgram != fp) {
            state.fragmentProgram = fp;
            state.fragmentProgramDirty = true;
        }
        cmd.SetVertexProgramConstants(2, 16, &cascade->screenToShadow.rows[0].x);

        const float shadowColor[4] = { sunColor[0], sunColor[1], sunColor[2], sunColor[3] * strength };
        SetShaderConstant(0, shadowColor);                     // gps_vShadowColor
        SetShaderConstant(2, camDepthParams);                  // gps_vCamDepthParams
        const float shadowParams[4] = { cascade->field_600 / targetWidth, cascade->field_600 / targetHeight,
                                        range - field_58, field_58 };
        SetShaderConstant(1, shadowParams);                    // gps_vShadowParams
        const ape::Matrix44& s = cascade->screenToShadow;
        const float depthRow[4] = { s.rows[0].z, s.rows[1].z, s.rows[2].z, s.rows[3].z };
        SetShaderConstant(3, depthRow);                        // gps_camToLightClipMtxZ

        // The cascade's map on unit 1 (address and filter set above).
        const AglTextureImage* map = cascade->depthImage;
        if (map && state.textures[kShadowUnit] != map) {
            state.textures[kShadowUnit] = map;
            cmd.SetTexture(kShadowUnit, map->desc);
            cmd.SetTextureControl(kShadowUnit, true, 0, uint16_t((map->desc.mipmaps - 1) * 0x100), 0);
        }

        if (variantFlags & (kVariant_Soft | kVariant_NoFilter)) {
            const float extent = cascade->depthExtent;
            const float params1[4] = { field_48 / extent, 0.0f, field_4C / extent, field_50 / extent };
            SetShaderConstant(7, params1);                     // gps_vShadowParams1
            BindTexture(cascade->rawDepthImage, 2, 0);
        }
        CommitDrawState();
    }

    cmd.SetDepthBoundsTestEnable(false);
    SetDefault3DState();
}

// ---------------------------------------------------------------------------
// Fitting the cascades to the view

namespace {

// Clip from screen texture coordinates (0x010F0A50) and texture
// coordinates from clip space (0x010F0A90).
const ape::Matrix44 kClipFromScreen = { { { 2.0f, 0.0f, 0.0f, 0.0f },
                                          { 0.0f, -2.0f, 0.0f, 0.0f },
                                          { 0.0f, 0.0f, 1.0f, 0.0f },
                                          { -1.0f, 1.0f, 0.0f, 1.0f } } };
const ape::Matrix44 kScreenFromClip = { { { 0.5f, 0.0f, 0.0f, 0.0f },
                                          { 0.0f, -0.5f, 0.0f, 0.0f },
                                          { 0.0f, 0.0f, 1.0f, 0.0f },
                                          { 0.5f, 0.5f, 0.0f, 1.0f } } };

constexpr float kFloatMax = 3.40282347e+38f;

ape::Vec3 TransformAffine(const ape::Vec3& p, const ape::Matrix34& m)
{
    return { p.x * m.xAxis.x + p.y * m.yAxis.x + p.z * m.zAxis.x + m.translation.x,
             p.x * m.xAxis.y + p.y * m.yAxis.y + p.z * m.zAxis.y + m.translation.y,
             p.x * m.xAxis.z + p.y * m.yAxis.z + p.z * m.zAxis.z + m.translation.z, 0.0f };
}

ape::Vec3 TransformAffine(const ape::Vec3& p, const ape::Matrix44& m)
{
    return { p.x * m.rows[0].x + p.y * m.rows[1].x + p.z * m.rows[2].x + m.rows[3].x,
             p.x * m.rows[0].y + p.y * m.rows[1].y + p.z * m.rows[2].y + m.rows[3].y,
             p.x * m.rows[0].z + p.y * m.rows[1].z + p.z * m.rows[2].z + m.rows[3].z, 0.0f };
}

// Light view: looking from the origin along the light, with y up unless
// the light is (nearly) vertical, then x up.
ape::Matrix44 LightViewMatrix(const ape::Vec3& lightDirection)
{
    static const ape::Vec3 kOrigin = { 0.0f, 0.0f, 0.0f, 0.0f };   // 0x01164B40
    static const ape::Vec3 kXAxis = { 1.0f, 0.0f, 0.0f, 0.0f };    // 0x01164B50
    static const ape::Vec3 kYAxis = { 0.0f, 1.0f, 0.0f, 0.0f };    // 0x01164B60
    const float d = lightDirection.x * kYAxis.x + lightDirection.y * kYAxis.y + lightDirection.z * kYAxis.z;
    const ape::Vec3& up = std::fabs(std::fabs(d) - 1.0f) < 1e-5f ? kXAxis : kYAxis;
    ape::Matrix44 m;
    ape::MatrixLookAt(m, kOrigin, lightDirection, up);
    m.rows[0].w = m.rows[1].w = m.rows[2].w = 0.0f;
    m.rows[3].w = 1.0f;
    return m;
}

// @func 0x0052B4B8 ShadowSliceCorners
// Camera space corners of the view frustum between the depths zNear and
// zFar: out[0..3] on the near plane, out[4..7] on the far plane (the four
// corners in the order top left, top right, bottom right, bottom left).
void ShadowSliceCorners(const ape::Matrix44& invProjection, float zNear, float zFar, ape::Vec4 out[8])
{
    static const float kCorners[4][2] = { { -1.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, -1.0f }, { -1.0f, -1.0f } };
    for (int i = 0; i < 4; ++i) {
        ape::Vec4 p = { kCorners[i][0], kCorners[i][1], 0.0f, 1.0f };
        ape::Vec4MulMatrix44InPlace(p, invProjection);
        const float w = 1.0f / p.w;
        p = { p.x * w, p.y * w, p.z * w, p.w * w };
        const float toNear = -zNear / p.z;
        const float toFar = -zFar / p.z;
        out[i] = { p.x * toNear, p.y * toNear, p.z * toNear, out[i].w };
        out[i + 4] = { p.x * toFar, p.y * toFar, p.z * toFar, out[i + 4].w };
    }
}

// @func 0x0052B2EC ShadowSliceLightBounds
// Light space box (x, y and depth -z) of the eight slice corners, given in
// camera space.
void ShadowSliceLightBounds(ape::Vec3& boxMin, ape::Vec3& boxMax, const ape::Vec4 corners[8],
                            const ape::Matrix34& camera, const ape::Matrix44& lightView)
{
    boxMin = { kFloatMax, kFloatMax, kFloatMax, boxMin.pad };
    boxMax = { -kFloatMax, -kFloatMax, -kFloatMax, boxMax.pad };
    for (int i = 0; i < 8; ++i) {
        const ape::Vec3 world = TransformAffine(ape::Vec3{ corners[i].x, corners[i].y, corners[i].z, 0.0f }, camera);
        const ape::Vec3 light = TransformAffine(world, lightView);
        const float depth = -light.z;
        boxMin.x = std::min(boxMin.x, light.x);
        boxMin.y = std::min(boxMin.y, light.y);
        boxMin.z = std::min(boxMin.z, depth);
        boxMax.x = std::max(boxMax.x, light.x);
        boxMax.y = std::max(boxMax.y, light.y);
        boxMax.z = std::max(boxMax.z, depth);
    }
}

// @func 0x0052AF78 ShadowSnapToTexels
// Moves the box's x/y edges down onto whole texels of a width x height map
// (stops the shadows from crawling as the camera moves).
void ShadowSnapToTexels(ape::Vec3& boxMin, ape::Vec3& boxMax, uint32_t width, uint32_t height)
{
    const float texelX = (boxMax.x - boxMin.x) / float(width);
    const float texelY = (boxMax.y - boxMin.y) / float(height);
    boxMin.x = std::floor(boxMin.x / texelX) * texelX;
    boxMin.y = std::floor(boxMin.y / texelY) * texelY;
    boxMax.x = std::floor(boxMax.x / texelX) * texelX;
    boxMax.y = std::floor(boxMax.y / texelY) * texelY;
}

// @func 0x0052AA98 ShadowDepthRange
// Depth range of the light projection: rays along the light from the four
// corners of the light space rectangle (at its near depth) are clipped
// against the slabs of the world box; the light space depths of the hit
// points (clamped into the box) give the range. Falls back to the
// rectangle's own depth range when nothing is hit.
void ShadowDepthRange(float& outNear, float& outFar, const ape::Vec3& rectMin, const ape::Vec3& rectMax,
                      const ape::Matrix44& lightView, const ape::Vec3& lightDirection, const ape::Vec3 worldBox[2])
{
    outNear = kFloatMax;
    outFar = -kFloatMax;

    // Light space to world: the inverse of the rigid light view.
    ape::Matrix34 lightToWorld;
    lightToWorld.xAxis = { lightView.rows[0].x, lightView.rows[1].x, lightView.rows[2].x, 0.0f };
    lightToWorld.yAxis = { lightView.rows[0].y, lightView.rows[1].y, lightView.rows[2].y, 0.0f };
    lightToWorld.zAxis = { lightView.rows[0].z, lightView.rows[1].z, lightView.rows[2].z, 0.0f };
    const ape::Vec4& t = lightView.rows[3];
    lightToWorld.translation = { -(t.x * lightToWorld.xAxis.x + t.y * lightToWorld.yAxis.x + t.z * lightToWorld.zAxis.x),
                                 -(t.x * lightToWorld.xAxis.y + t.y * lightToWorld.yAxis.y + t.z * lightToWorld.zAxis.y),
                                 -(t.x * lightToWorld.xAxis.z + t.y * lightToWorld.yAxis.z + t.z * lightToWorld.zAxis.z),
                                 0.0f };

    const ape::Vec3 rectCorners[4] = {
        { rectMin.x, rectMin.y, rectMin.z, 0.0f },
        { rectMin.x, rectMax.y, rectMin.z, 0.0f },
        { rectMax.x, rectMin.y, rectMin.z, 0.0f },
        { rectMax.x, rectMax.y, rectMin.z, 0.0f },
    };
    const float dir[3] = { lightDirection.x, lightDirection.y, lightDirection.z };
    const float boxLo[3] = { worldBox[0].x, worldBox[0].y, worldBox[0].z };
    const float boxHi[3] = { worldBox[1].x, worldBox[1].y, worldBox[1].z };

    auto addHit = [&](const float origin[3], float t) {
        float hit[3];
        for (int k = 0; k < 3; ++k)
            hit[k] = std::max(std::min(origin[k] + t * dir[k], boxHi[k]), boxLo[k]);
        const ape::Vec3 light = TransformAffine(ape::Vec3{ hit[0], hit[1], hit[2], 0.0f }, lightView);
        const float depth = -light.z;
        outNear = std::min(outNear, depth);
        outFar = std::max(outFar, depth);
    };

    for (const ape::Vec3& corner : rectCorners) {
        const ape::Vec3 w = TransformAffine(corner, lightToWorld);
        const float origin[3] = { w.x, w.y, w.z };
        for (int k = 0; k < 3; ++k) {
            if (std::fabs(dir[k]) < 0.001f)
                continue;
            addHit(origin, (boxLo[k] - origin[k]) / dir[k]);
            addHit(origin, (boxHi[k] - origin[k]) / dir[k]);
        }
    }
    if (outNear == kFloatMax)
        outNear = rectMin.z;
    if (outFar == -kFloatMax)
        outFar = rectMax.z;
}

} // namespace

// @func 0x0052B688 AglShadowMapBase::FitLightFrustum
// Builds the cascade's light projection: the light view looks along the
// light; the slice of the view the cascade covers (its corners, or their
// bounding sphere when 'mode' is non-zero) gives the x/y rectangle, snapped
// to texels; the depth range comes from the world box limited to the
// cascade's depth range around the camera height.
void AglShadowMapBase::FitLightFrustum(const ape::Vec3& lightDirection, int32_t mode,
                                       const AglShadowViewInfo& view, const ape::Vec3* worldBounds)
{
    const ape::Matrix44 lightView = LightViewMatrix(lightDirection);
    ape::Vec4 corners[8] = {};
    ShadowSliceCorners(view.invProjection, splitNearDepth, splitFarDepth, corners);

    ape::Vec3 rectMin{}, rectMax{};
    if (mode == 0) {
        ShadowSliceLightBounds(rectMin, rectMax, corners, view.camera, lightView);
    } else {
        // The sphere around the slice keeps the rectangle's size constant as
        // the camera turns.
        const ape::Vec4 opposite[4] = { corners[0], corners[2], corners[4], corners[6] };
        ape::Sphere sphere{};
        FrustumSliceSphere(splitNearDepth, splitFarDepth, &sphere, opposite);
        ape::SphereTransform(sphere, view.camera, false);
        const ape::Vec3 c = TransformAffine(ape::Vec3{ sphere.x, sphere.y, sphere.z, 0.0f }, lightView);
        const float r = sphere.w;
        rectMin = { c.x - r, c.y - r, -c.z - r, 0.0f };
        rectMax = { c.x + r, c.y + r, -c.z + r, 0.0f };
    }
    ShadowSnapToTexels(rectMin, rectMax, viewport[2], viewport[3]);

    const float cameraHeight = view.cameraPosition.y;
    const ape::Vec3 casterBox[2] = {
        { worldBounds[0].x, cameraHeight + depthMin, worldBounds[0].z, 0.0f },
        { worldBounds[1].x, cameraHeight + depthMax, worldBounds[1].z, 0.0f },
    };
    float zNear = 0.0f, zFar = 0.0f;
    ShadowDepthRange(zNear, zFar, rectMin, rectMax, lightView, lightDirection, casterBox);

    ape::Matrix44 ortho;
    ape::MatrixOrtho(rectMin.x, rectMax.x, rectMin.y, rectMax.y, zNear, zFar, ortho);
    depthExtent = std::fabs(zFar - zNear);
    ape::Matrix44Mul(lightViewProj, lightView, ortho);
    FrustumFromMatrix(&lightFrustum, lightViewProj);
    RefineLightFrustum(corners, view.camera);
}

// @func 0x0052BB60 AglShadowMapBase::UpdateLightMatrices
void AglShadowMapBase::UpdateLightMatrices(const AglShadowSettings& settings, const AglShadowViewInfo& view,
                                           const ape::Vec3* worldBounds)
{
    if (!(settings.flags & AglShadowSettings::kFlag_Rendered)) {
        splitNearDepth = view.zNear + splitStart * view.shadowDepth;
        splitFarDepth = view.zNear + splitEnd * view.shadowDepth;
        FitLightFrustum(settings.sunDirection, settings.fitMode, view, worldBounds);
    }
    // Screen of the view -> world -> light clip -> shadow map texture.
    ape::Matrix44 lightToTexture;
    ape::Matrix44Mul(lightToTexture, lightViewProj, kScreenFromClip);
    ape::Matrix44 screenToTexture;
    ape::Matrix44Mul(screenToTexture, view.screenToWorld, lightToTexture);
    screenToShadow = Transposed(screenToTexture);
}

// @func 0x00549410 AglShadowMapBase::FillJobRecord
void AglShadowMapBase::FillJobRecord()
{
    AglShadowJobRecord& job = jobRecords[debugView ? 1 : 0];
    for (int i = 0; i < 4; ++i)
        job.viewport[i] = viewport[i];
    job.zMin = 0.0f;
    job.zMax = 1.0f;
    job.lightViewProjT = Transposed(lightViewProj);
    const float halfWidth = float(viewport[2]) * 0.5f;
    const float halfHeight = float(viewport[3]) * 0.5f;
    job.viewportScale[0] = halfWidth;
    job.viewportScale[1] = -halfHeight;
    job.viewportScale[2] = 1.0f;
    job.viewportScale[3] = 0.0f;
    job.viewportOffset[0] = float(viewport[0]) + halfWidth;
    job.viewportOffset[1] = float(viewport[1]) + halfHeight;
    job.viewportOffset[2] = 0.0f;
    job.viewportOffset[3] = 0.0f;
    job.field_70 = false;
}

// @func 0x00549594 AglShadowMapBase::PrepareView
void AglShadowMapBase::PrepareView(const AglShadowSettings& settings, const AglShadowViewInfo& view,
                                   const ape::Vec3* worldBounds)
{
    UpdateLightMatrices(settings, view, worldBounds);
    FillJobRecord();
}

// @func 0x0052CD5C AglShadowSettings::PrepareView
// Starts a new caster list in every cascade and fits the cascades to the
// view (its inverse projection, screen to world transform, camera and the
// shadow range beyond the near plane).
void AglShadowSettings::PrepareView(const AglRenderTarget& view, const ape::Vec3* worldBounds)
{
    for (uint8_t i = 0; i < cascadeCount; ++i)
        cascades[i]->Reset();

    AglShadowViewInfo info;
    ape::Matrix44 invViewProj;
    ape::Matrix44SetInverse(invViewProj, view.viewProj);
    ape::Matrix44SetInverse(info.invProjection, view.projection);
    ape::Matrix44Mul(info.screenToWorld, kClipFromScreen, invViewProj);
    info.camera = view.camera;
    info.cameraPosition = view.camera.translation;
    info.zNear = view.zNear;
    info.shadowDepth = range - view.zNear;

    for (uint8_t i = 0; i < cascadeCount; ++i)
        cascades[i]->PrepareView(*this, info, worldBounds);
}

namespace {

ape::Matrix44 Affine44(const ape::Matrix34& a)
{
    ape::Matrix44 m;
    m.rows[0] = { a.xAxis.x, a.xAxis.y, a.xAxis.z, 0.0f };
    m.rows[1] = { a.yAxis.x, a.yAxis.y, a.yAxis.z, 0.0f };
    m.rows[2] = { a.zAxis.x, a.zAxis.y, a.zAxis.z, 0.0f };
    m.rows[3] = { a.translation.x, a.translation.y, a.translation.z, 1.0f };
    return m;
}

} // namespace

// @func 0x0052D0F0 AglShadowMap::RefineLightFrustum
// The slice corners are projected into the light's clip space. The line
// from the middle of the near end (corners 0 and 2) to the middle of the
// far end (4 and 6) gives the view direction there; the rectangle along
// it that holds all eight points is moved, turned and scaled onto the
// [-1, 1] square (its first side along x), and the light projection takes
// that mapping on. When the view looks along the light (the direction is
// shorter than 0.001) the axis-aligned box of the far corners is used.
void AglShadowMap::RefineLightFrustum(const ape::Vec4 corners[8], const ape::Matrix34& camera)
{
    const ape::Matrix44 cameraToLight = AffineTimes(camera, lightViewProj);
    float px[8], py[8];
    for (int i = 0; i < 8; ++i) {
        ape::Vec4 p = { corners[i].x, corners[i].y, corners[i].z, 1.0f };
        ape::Vec4MulMatrix44InPlace(p, cameraToLight);
        const float inv = 1.0f / p.w;
        px[i] = p.x * inv;
        py[i] = p.y * inv;
    }

    const float nearX = (px[0] + px[2]) * 0.5f, nearY = (py[0] + py[2]) * 0.5f;
    float dx = (px[4] + px[6]) * 0.5f - nearX;
    float dy = (py[4] + py[6]) * 0.5f - nearY;
    const float length = std::sqrt(dx * dx + dy * dy);

    // The rectangle: corner 'origin', 'side' (mapped onto x) and 'span'
    // (from the far corner of the other side back to 'origin').
    float originX, originY, sideX, sideY, spanX, spanY;
    if (std::fabs(length) >= 0.001f) {
        dx /= length;
        dy /= length;
        float minAlong = kFloatMax, maxAlong = -kFloatMax, minAcross = kFloatMax, maxAcross = -kFloatMax;
        for (int i = 0; i < 8; ++i) {
            const float rx = px[i] - nearX, ry = py[i] - nearY;
            const float along = ry * dy + rx * dx;
            const float across = ry * dx - dy * rx;
            minAlong = std::min(minAlong, along);
            maxAlong = std::max(maxAlong, along);
            minAcross = std::min(minAcross, across);
            maxAcross = std::max(maxAcross, across);
        }
        auto pointAt = [&](float along, float across, float& x, float& y) {
            x = nearX + dx * along - dy * across;
            y = nearY + dy * along + dx * across;
        };
        float sideEndX, sideEndY, farX, farY;
        pointAt(minAlong, minAcross, originX, originY);
        pointAt(minAlong, maxAcross, sideEndX, sideEndY);
        pointAt(maxAlong, minAcross, farX, farY);
        sideX = sideEndX - originX;
        sideY = sideEndY - originY;
        spanX = originX - farX;
        spanY = originY - farY;
    } else {
        float minX = kFloatMax, maxX = -kFloatMax, minY = kFloatMax, maxY = -kFloatMax;
        for (int i = 4; i < 8; ++i) {
            minX = std::min(minX, px[i]);
            maxX = std::max(maxX, px[i]);
            minY = std::min(minY, py[i]);
            maxY = std::max(maxY, py[i]);
        }
        originX = maxX;
        originY = maxY;
        sideX = 0.0f;
        sideY = minY - maxY;
        spanX = maxX - minX;
        spanY = 0.0f;
    }
    const float sideLength = std::sqrt(sideX * sideX + sideY * sideY);
    const float spanLength = std::sqrt(spanX * spanX + spanY * spanY);
    const float angle = std::atan2(sideY / sideLength, sideX / sideLength);

    ape::Matrix34 toOrigin{}, turn{}, scale{}, recenter{};
    ape::Matrix34FromTranslation(toOrigin, ape::Vec3{ -originX, -originY, 0.0f, 0.0f });
    ape::Matrix34RotationZ(-angle, turn);
    ape::Matrix34FromScale(scale, ape::Vec3{ 2.0f / sideLength, 2.0f / spanLength, 1.0f, 0.0f });
    ape::Matrix34FromTranslation(recenter, ape::Vec3{ -1.0f, 1.0f, 0.0f, 0.0f });
    ape::Matrix44 fit, step;
    ape::Matrix44Mul(step, Affine44(toOrigin), Affine44(turn));
    ape::Matrix44Mul(fit, step, Affine44(scale));
    ape::Matrix44Mul(step, fit, Affine44(recenter));

    ape::Matrix44 refined;
    ape::Matrix44Mul(refined, lightViewProj, step);
    lightViewProj = refined;
    FrustumFromMatrix(&lightFrustum, lightViewProj);
}

// @func 0x0052D08C AglShadowMap::AglShadowMap
AglShadowMap::AglShadowMap() = default;

} // namespace agl
