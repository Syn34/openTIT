// openTIT - The CPU stencil shadow volume renderer (see AglShadowVolume.h).
#include "agl/AglShadowVolume.h"

#include "agl/AglDisplay.h"
#include "agl/AglDrawBucket.h"
#include "agl/AglPostProcShaders.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglState.h"
#include "ape/math/ApeMatrixOps.h"

#include <algorithm>
#include <cmath>

namespace agl {

namespace {

// Facing values are the cosine between the triangle normal and the light
// direction in 1/127 steps; negative means the triangle faces the light.
constexpr float kFacingScale = 127.0f;
// The tip of a blob caster's cone, in the caster's space.
constexpr ape::Vec3 kBlobApex = { 0.0f, 2.0f, 0.0f, 0.0f };
// Stencil reference the volume passes test against (pixels whose stencil
// equals it are left alone).
constexpr int32_t kVolumeStencilRef = 0x80;
// The shadow quad covers the pixels whose low seven stencil bits are set.
constexpr uint32_t kShadowStencilMask = 0x7F;

ape::Vec3 Pushed(const ape::Vec4& p, const ape::Vec3& offset)
{
    return { p.x + offset.x, p.y + offset.y, p.z + offset.z, 0.0f };
}

ape::Vec3 ToVec3(const ape::Vec4& p)
{
    return { p.x, p.y, p.z, 0.0f };
}

int8_t FacingOf(const ape::Vec3& normal, const ape::Vec3& light)
{
    const float d = normal.x * light.x + normal.y * light.y + normal.z * light.z;
    return static_cast<int8_t>(static_cast<int>(d * kFacingScale));
}

// The console's two-sided stencil switch (engine configuration 0x010C5AB8
// bit 5): the volume passes then also set the back face stencil state.
// NOTE: the port's command list has a single stencil state, so the volumes
// are always drawn in two culled passes and only the cached back state
// follows the switch.
bool TwoSidedStencil()
{
    return (GetDisplaySettings().debugFlags & 0x20) != 0;
}

void SetFrontStencilFunc(gpu::CompareFunc func, int32_t ref, uint32_t mask)
{
    AglStencilState& front = GetRenderState().stencilFront;
    front.func = func;
    front.ref = ref;
    front.mask = mask;
    Cmd().SetStencilFunc(func, ref, mask);
}

void SetFrontStencilOps(gpu::StencilOp fail, gpu::StencilOp depthFail, gpu::StencilOp depthPass)
{
    AglStencilState& front = GetRenderState().stencilFront;
    front.fail = fail;
    front.depthFail = depthFail;
    front.depthPass = depthPass;
    Cmd().SetStencilOp(fail, depthFail, depthPass);
}

void SetStencilWriteMask(uint32_t mask)
{
    AglRenderState& state = GetRenderState();
    state.stencilFront.writeMask = mask;
    if (TwoSidedStencil())
        state.stencilBack.writeMask = mask;
    Cmd().SetStencilMask(mask);
}

} // namespace

AglShadowVolumeRenderer& GetShadowVolumeRenderer()
{
    static AglShadowVolumeRenderer s_renderer;   // 0x010DF8B0
    return s_renderer;
}

// @func 0x00526D18 AglShadowVolumeRenderer::AglShadowVolumeRenderer
// No buffers until the first volume pass; grey shadows, a volume length of
// 5 and z-pass counting. NOTE: the intensity (+0x138, 1.0) lives in the
// stencil shadow settings here.
AglShadowVolumeRenderer::AglShadowVolumeRenderer() = default;

// @func 0x0079ED18 AglShadowVolumeRenderer::~AglShadowVolumeRenderer
// @func 0x007A2194 AglShadowVolumeRenderer::~AglShadowVolumeRenderer (deleting)
// @func 0x0079C414 AglShadowVolumeRenderer::~AglShadowVolumeRenderer (class 0x00B241E8)
// @func 0x007A3BE8 AglShadowVolumeRenderer::~AglShadowVolumeRenderer (deleting, class 0x00B241E8)
// Frees the vertex and facing buffers. NOTE: the console also frees the
// full screen quad here; the port's quad belongs to the stencil shadow
// settings, which free it at shutdown (FreeStencilShadowQuad).
AglShadowVolumeRenderer::~AglShadowVolumeRenderer() = default;

void AglShadowVolumeRenderer::AllocateBuffers()
{
    vertices.assign(kMaxVertices, AglVolumeVertex{ 0.0f, 0.0f, 0.0f });
    facing.assign(kMaxTriangles, 0);
    vertexCount = 0;
}

void AglShadowVolumeRenderer::AddVertex(const ape::Vec3& v)
{
    // NOTE: the console does not check the buffer's end.
    if (vertexCount < vertices.size())
        vertices[vertexCount++] = AglVolumeVertex{ v.x, v.y, v.z };
}

void AglShadowVolumeRenderer::AddTriangle(const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& c)
{
    AddVertex(a);
    AddVertex(b);
    AddVertex(c);
}

// The triangles facing the light are the near cap; unless the volume is
// counted z-pass their copies pushed along the light, wound the other way,
// close it at the far end.
void AglShadowVolumeRenderer::AddCapTriangles(const AglStencilShadowEdgeData& data, const ape::Vec4* positions,
                                              const ape::Vec3& lightDirection)
{
    const ape::Vec3 push = { lightDirection.x * extrusion, lightDirection.y * extrusion,
                             lightDirection.z * extrusion, 0.0f };
    const int triangles = std::min<int>(data.indexCount / 3, int(facing.size()));
    for (int t = 0; t < triangles; ++t) {
        if (facing[size_t(t)] >= 0)
            continue;
        const ape::Vec4& a = positions[data.indices[3 * t + 0]];
        const ape::Vec4& b = positions[data.indices[3 * t + 1]];
        const ape::Vec4& c = positions[data.indices[3 * t + 2]];
        AddTriangle(ToVec3(a), ToVec3(b), ToVec3(c));
        if (zPass)
            continue;
        AddTriangle(Pushed(c, push), Pushed(b, push), Pushed(a, push));
    }
}

// @func 0x00526650 AglShadowVolumeRenderer::BuildCaps
void AglShadowVolumeRenderer::BuildCaps(AglStencilShadowEdges& block, const ape::Vec3& lightDirection)
{
    const AglStencilShadowEdgeData* data = block.data;
    if (!data)
        return;
    if (data->mesh && data->mesh->skinWeights) {
        BuildSkinnedCaps(block, lightDirection);
        return;
    }
    const int triangles = std::min<int>(data->indexCount / 3, int(facing.size()));
    for (int t = 0; t < triangles; ++t)
        facing[size_t(t)] = FacingOf(ToVec3(data->faceNormals[t]), lightDirection);
    AddCapTriangles(*data, data->positions, lightDirection);
}

// @func 0x00526960 TriangleLightFacing
// Facing of one triangle of posed positions: its normal is (p0 - p1) x
// (p2 - p1), normalised.
static int8_t TriangleLightFacing(const uint16_t* corners, const ape::Vec4* positions, const ape::Vec3& light)
{
    const ape::Vec4& p0 = positions[corners[0]];
    const ape::Vec4& p1 = positions[corners[1]];
    const ape::Vec4& p2 = positions[corners[2]];
    const ape::Vec3 a = { p0.x - p1.x, p0.y - p1.y, p0.z - p1.z, 0.0f };
    const ape::Vec3 b = { p2.x - p1.x, p2.y - p1.y, p2.z - p1.z, 0.0f };
    ape::Vec3 n = { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f };
    const float inv = 1.0f / std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    n = { n.x * inv, n.y * inv, n.z * inv, 0.0f };
    return FacingOf(n, light);
}

// @func 0x00526A84 AglShadowVolumeRenderer::BuildSkinnedCaps
void AglShadowVolumeRenderer::BuildSkinnedCaps(AglStencilShadowEdges& block, const ape::Vec3& lightDirection)
{
    block.count = 0;
    const AglStencilShadowEdgeData* data = block.data;
    if (!data || !data->posedPositions)
        return;
    const int triangles = std::min<int>(data->indexCount / 3, int(facing.size()));
    for (int t = 0; t < triangles; ++t)
        facing[size_t(t)] = TriangleLightFacing(&data->indices[3 * t], data->posedPositions, lightDirection);
    AddCapTriangles(*data, data->posedPositions, lightDirection);
}

// @func 0x00526D98 AglShadowVolumeRenderer::BuildVolume
// The caps, then a quad for every edge whose two triangles disagree about
// facing the light: the edge and its copy pushed along the light, wound by
// the facing of the edge's first triangle.
void AglShadowVolumeRenderer::BuildVolume(AglStencilShadowEdges& block, const ape::Vec3& lightDirection,
                                          bool zPassVolume)
{
    const AglStencilShadowEdgeData* data = block.data;
    if (!data)
        return;
    const bool skinned = data->mesh && data->mesh->skinWeights;
    const ape::Vec4* positions = skinned ? data->posedPositions : data->positions;
    zPass = zPassVolume;
    const size_t start = vertexCount;
    BuildCaps(block, lightDirection);

    const ape::Vec3 push = { lightDirection.x * extrusion, lightDirection.y * extrusion,
                             lightDirection.z * extrusion, 0.0f };
    for (uint16_t e = 0; positions && e < data->edgeCount; ++e) {
        const uint32_t edge = data->edges[e];
        const uint32_t firstBase = edge >> 18;
        const uint32_t secondBase = (edge >> 4) & 0x3FFF;
        const uint32_t first = firstBase / 3;
        const uint32_t second = secondBase / 3;
        if (first >= facing.size() || second >= facing.size())
            continue;
        const bool firstLit = facing[first] < 0;
        if (firstLit == (facing[second] < 0))
            continue;
        const ape::Vec4& a = positions[data->indices[firstBase + ((edge >> 2) & 3)]];
        const ape::Vec4& b = positions[data->indices[firstBase + (edge & 3)]];
        const ape::Vec3 pa = ToVec3(a), pb = ToVec3(b);
        const ape::Vec3 ea = Pushed(a, push), eb = Pushed(b, push);
        if (!firstLit) {
            AddTriangle(pa, eb, ea);
            AddTriangle(pa, pb, eb);
        } else {
            AddTriangle(pb, ea, eb);
            AddTriangle(pb, pa, ea);
        }
    }

    block.count = uint16_t((vertexCount - start) / 3);
    vertexCount = start;
}

// @func 0x00518A20 AglShadowVolumeRenderer::BuildBlobVolume
void AglShadowVolumeRenderer::BuildBlobVolume(AglStencilShadowEdges& block, const ape::Vec3& lightDirection,
                                              float size)
{
    const ape::Vec4* circle = GetStencilShadowSettings().circle;
    const ape::Vec3 push = { lightDirection.x * extrusion, lightDirection.y * extrusion,
                             lightDirection.z * extrusion, 0.0f };
    const size_t start = vertexCount;
    for (int i = 0; i < 8; ++i) {
        const ape::Vec4& c0 = circle[i];
        const ape::Vec4& c1 = circle[(i + 1) % 8];
        const ape::Vec3 p0 = { c0.x * size + push.x, c0.y * size + push.y, c0.z * size + push.z, 0.0f };
        const ape::Vec3 p1 = { c1.x * size + push.x, c1.y * size + push.y, c1.z * size + push.z, 0.0f };
        AddTriangle(kBlobApex, p0, p1);
    }
    block.count = uint16_t((vertexCount - start) / 3);
    vertexCount = start;
}

// @func 0x0054B3D8 AglShadowVolumeRenderer::Begin
// The stencil is cleared when an earlier pass left volumes in it. Stencil
// writes on, depth tested (less, no writes), no blending, no colour; the
// volume programs.
void AglShadowVolumeRenderer::Begin()
{
    gpu::CommandList& cmd = Cmd();
    AglRenderState& state = GetRenderState();
    if (clearStencil) {
        clearStencil = false;
        cmd.SetClearColor(0);
        cmd.SetClearDepthStencil(0xFFFFFF00u);
        cmd.SetStencilMask(0xFF);
        cmd.ClearSurface(gpu::kClear_Stencil);
        cmd.SetStencilMask(state.stencilFront.writeMask);
    }
    cmd.SetStencilTestEnable(true);
    SetFrontStencilFunc(state.stencilFront.func, state.stencilFront.ref, 0xFF);
    SetStencilWriteMask(0xFF);
    if (TwoSidedStencil())
        state.stencilBack.mask = 0xFF;
    cmd.SetDepthTestEnable(state.depthEnabled);
    cmd.SetDepthFunc(gpu::CompareFunc::Less);
    cmd.SetDepthMask(false);
    cmd.SetBlendEnable(false);
    cmd.SetAlphaTestEnable(false);
    cmd.SetColorMask(0);
    BindPassPrograms(GetPassShaders().stencilShadow);
}

// @func 0x0054A998 AglShadowVolumeRenderer::DrawVolume
// The caster's object to clip transform goes to the first four vertex
// constants. Pixels whose stencil holds the reference are skipped. A z-pass
// volume counts its faces in front of the scene (back faces up, front faces
// down); a capped volume counts the faces behind it (z-fail, the other way
// round).
void AglShadowVolumeRenderer::DrawVolume(const AglStencilShadowEdges& block, const AglStencilShadowCaster& caster)
{
    gpu::CommandList& cmd = Cmd();
    const AglRenderTarget* view = GetRenderingView();
    if (!view)
        return;

    const ape::Matrix34& w = caster.world;
    ape::Matrix44 world;
    world.rows[0] = { w.xAxis.x, w.xAxis.y, w.xAxis.z, 0.0f };
    world.rows[1] = { w.yAxis.x, w.yAxis.y, w.yAxis.z, 0.0f };
    world.rows[2] = { w.zAxis.x, w.zAxis.y, w.zAxis.z, 0.0f };
    world.rows[3] = { w.translation.x, w.translation.y, w.translation.z, 1.0f };
    ape::Matrix44 clip;
    ape::Matrix44Mul(clip, world, view->viewProj);
    float constants[16];
    const float* m = &clip.rows[0].x;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            constants[c * 4 + r] = m[r * 4 + c];
    cmd.SetVertexProgramConstants(0, 16, constants);

    const uint32_t count = uint32_t(block.count) * 3;
    const AglVertexDecl& decl = GetStencilShadowSettings().quadDecl;
    auto draw = [&] { DrawInlineVertices(gpu::PrimitiveType::Triangles, count, vertices.data(), decl); };

    const AglStencilState& front = GetRenderState().stencilFront;
    cmd.SetCullFaceEnable(true);
    SetFrontStencilFunc(gpu::CompareFunc::NotEqual, kVolumeStencilRef, front.mask);
    using gpu::StencilOp;
    if (zPass) {
        cmd.SetFrontFace(gpu::FrontFace::CW);
        SetFrontStencilOps(StencilOp::Keep, StencilOp::Keep, StencilOp::Incr);
        draw();
        cmd.SetFrontFace(gpu::FrontFace::CCW);
        SetFrontStencilOps(StencilOp::Keep, StencilOp::Keep, StencilOp::Decr);
        draw();
    } else {
        cmd.SetFrontFace(gpu::FrontFace::CCW);
        SetFrontStencilOps(StencilOp::Keep, StencilOp::Incr, StencilOp::Keep);
        draw();
        cmd.SetFrontFace(gpu::FrontFace::CW);
        SetFrontStencilOps(StencilOp::Keep, StencilOp::Decr, StencilOp::Keep);
        draw();
    }
}

// @func 0x0054B6E0 AglShadowVolumeRenderer::DrawShadowQuad
// Over the pixels with a non-zero count: no depth test, no culling, the
// quad programs with the colour in vertex constant 0, blended as asked.
void AglShadowVolumeRenderer::DrawShadowQuad(int blend, const float* quadColor)
{
    gpu::CommandList& cmd = Cmd();
    AglRenderState& state = GetRenderState();
    const AglStencilShadowSettings& settings = GetStencilShadowSettings();

    float c[4];
    for (int i = 0; i < 3; ++i)
        c[i] = float(color[i]) / 255.0f * settings.intensity;
    c[3] = 1.0f;
    if (quadColor)
        std::copy(quadColor, quadColor + 4, c);

    if (TwoSidedStencil())
        state.stencilBack.mask = kShadowStencilMask;
    SetFrontStencilOps(gpu::StencilOp::Keep, gpu::StencilOp::Keep, gpu::StencilOp::Keep);
    SetFrontStencilFunc(gpu::CompareFunc::Less, 0, kShadowStencilMask);

    using gpu::BlendFactor;
    BlendFactor src = BlendFactor::One, dst = BlendFactor::Zero;
    gpu::BlendEquation equation = gpu::BlendEquation::Add;
    switch (blend) {
    case kQuad_Darken:
        src = BlendFactor::SrcAlpha;
        dst = BlendFactor::One;
        equation = gpu::BlendEquation::ReverseSubtract;
        break;
    case kQuad_Add:
        src = BlendFactor::SrcAlpha;
        dst = BlendFactor::One;
        break;
    case kQuad_Blend:
        src = BlendFactor::SrcAlpha;
        dst = BlendFactor::OneMinusSrcAlpha;
        break;
    default:
        break;
    }
    cmd.SetDepthTestEnable(false);
    cmd.SetColorMask(gpu::kColorMask_All);
    cmd.SetCullFaceEnable(false);
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(src, dst, src, dst);
    cmd.SetBlendEquation(equation, equation);

    BindPassPrograms(GetPassShaders().stencilShadowDrawQuad);
    cmd.SetVertexProgramConstants(0, 4, c);
    BindVertexArrays(&settings.quadDecl, settings.quad.Ptr());
    CommitFragmentProgram();
    cmd.DrawArrays(gpu::PrimitiveType::TriangleStrip, 0, 4);
}

// @func 0x0054BD38 AglShadowVolumeRenderer::End
// The view's viewport (the base class's End, ApplyRenderingViewport), the
// stencil test off with full masks, depth tested as the target allows
// (less or equal), back faces culled, colour writes on.
void AglShadowVolumeRenderer::End()
{
    gpu::CommandList& cmd = Cmd();
    AglRenderState& state = GetRenderState();
    ApplyRenderingViewport();
    cmd.SetStencilTestEnable(false);
    SetFrontStencilFunc(state.stencilFront.func, state.stencilFront.ref, 0xFF);
    SetStencilWriteMask(0xFF);
    if (TwoSidedStencil())
        state.stencilBack.mask = 0xFFFFFFFFu;
    cmd.SetDepthTestEnable(state.depthEnabled);
    cmd.SetDepthFunc(gpu::CompareFunc::LEqual);
    cmd.SetCullFaceEnable(true);
    cmd.SetFrontFace(gpu::FrontFace::CCW);
    cmd.SetColorMask(gpu::kColorMask_All);
}

// @func 0x00527150 AglShadowVolumeRenderer::Finish
void AglShadowVolumeRenderer::Finish()
{
    End();
    Slot11();
}

// @func 0x00518748 SkinShadowVolumeBlock
void SkinShadowVolumeBlock(AglStencilShadowEdges& block, const AglStencilShadowCaster& caster)
{
    AglStencilShadowEdgeData* data = block.data;
    if (!data || !data->mesh || !data->posedPositions || !caster.boneMatrices)
        return;
    const AglSubMesh& mesh = *data->mesh;
    // With a bone table the mesh's bone numbers index it (from its second
    // byte); without one they are the caster's bone numbers.
    const auto* boneMap = static_cast<const uint8_t*>(mesh.skinMatrices);
    const float scale = caster.scale;
    for (uint32_t v = 0; v < mesh.vertexCount; ++v) {
        uint32_t bone = mesh.skinWeights[v * 8];
        if (boneMap)
            bone = boneMap[1 + bone];
        const float* m = caster.boneMatrices[bone];
        const ape::Vec4& p = data->positions[v];
        const float x = p.x * scale, y = p.y * scale, z = p.z * scale;
        data->posedPositions[v] = { m[0] * x + m[1] * y + m[2] * z + m[3],
                                    m[4] * x + m[5] * y + m[6] * z + m[7],
                                    m[8] * x + m[9] * y + m[10] * z + m[11], 0.0f };
    }
}

// @func 0x00518B64 DrawStencilShadowVolumes
// Every caster of the pass gets its volume length from its group and the
// light direction in its own space; the volume of each of its blocks is
// built and drawn, then the shadow quad darkens what they cover. The cached
// material state is dropped afterwards.
// NOTE: the console poses a skinned group's meshes again for every block
// of the group; once per caster gives the same result.
void DrawStencilShadowVolumes(int pass)
{
    std::vector<AglStencilShadowCaster>& casters = GetStencilShadowCasters();
    if (casters.empty())
        return;
    AglShadowVolumeRenderer& renderer = GetShadowVolumeRenderer();
    if (!renderer.HasBuffers())
        renderer.AllocateBuffers();
    const bool anyInPass = std::any_of(casters.begin(), casters.end(),
                                       [pass](const AglStencilShadowCaster& c) { return c.pass == pass; });
    if (!anyInPass)
        return;

    renderer.Begin();
    for (const AglStencilShadowCaster& caster : casters) {
        AglStencilShadowGroup* group = caster.group;
        if (caster.pass != pass || !group)
            continue;
        renderer.extrusion = group->extrusion;
        ape::Vec3 light;
        ape::Matrix34InvRotateVector(light, caster.lightDirection, caster.world);
        if (!group->active) {
            for (AglStencilShadowEdges* block = group->edges; block; block = block->next) {
                if (block->data && block->data->mesh && block->data->mesh->skinWeights)
                    SkinShadowVolumeBlock(*block, caster);
            }
        }
        for (AglStencilShadowEdges* block = group->edges; block; block = block->next) {
            if (group->active)
                renderer.BuildBlobVolume(*block, light, caster.scale);
            else
                renderer.BuildVolume(*block, light, caster.zPass);
            if (block->count > 0)
                renderer.DrawVolume(*block, caster);
        }
    }
    renderer.DrawShadowQuad(AglShadowVolumeRenderer::kQuad_Darken, nullptr);
    renderer.End();
    renderer.clearStencil = true;
    InvalidateMaterialStateCache();
}

} // namespace agl
