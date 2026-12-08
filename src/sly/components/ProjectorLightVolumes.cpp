// openTIT - The projectors' light volume renderer (0x0028BDB0-0x0028E320):
// the visible beam of a projector with a light source, drawn as a fading
// cone (part sources) or tube (cone/tube sources) mesh after the world's
// instances.
//
// Each frame QueueLightVolumes copies the draw record of every drawn
// projector (LightVolumeDraw, with a view of the component's mesh whose
// vertex buffer alternates between frames) into the draw call buffer; the
// world renderer's callback then fills each mesh's vertices for the view
// and draws it alpha blended without depth writes.
#include "sly/components/ProjectorComponent.h"

#include "sly/components/ComponentHooks.h"

#include "agl/AglDrawBucket.h"
#include "agl/AglDisplay.h"
#include "agl/AglPrimitives.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "agl/AglTexture.h"
#include "agl/gpu/CommandList.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeCallBuffer.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeProjectors.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sly {
namespace components {

namespace {

// Buffer sizes of the console (0x8A0 / 0x1600 bytes). NOTE: the PC records
// hold 64-bit pointers, so the buffers are made twice as large.
constexpr size_t kDrawBufferBytes = 0x8A0 * 2;
constexpr size_t kReleaseBufferBytes = 0x1600 * 2;

constexpr float kTwoPi = 6.28319f;

ape::ApeCallBuffer* g_draws = nullptr;      // 0x00F64A50 volumes to draw this frame
ape::ApeCallBuffer* g_releases = nullptr;   // 0x00F64A54 buffers to free once drawn

agl::AglRenderCallbackList g_worldCallbacks;   // 0x0119582C (see the header)

// The vertex layout of the volume buffers (the debug primitive layout).
struct VolumeVertex {
    float position[3];
    uint8_t color[4];
    float uv[2];
};
static_assert(sizeof(VolumeVertex) == 24, "light volume vertices are 24 bytes");

VolumeVertex* CurrentVertices(const LightVolumeMesh& mesh)
{
    return static_cast<VolumeVertex*>(mesh.vertices[mesh.field_3C].data);
}

// Fade of the beam at `distance` (in units of the fade values): full until
// fadeDist, falling off with the square to nothing at fadeDist + fadeRange.
float FadeFactor(float distance, float fadeDist, float fadeRange)
{
    const float s = std::clamp((distance - fadeDist) / fadeRange, 0.0f, 1.0f);
    return (1.0f - s) * (1.0f - s);
}

void SetColor(VolumeVertex& v, const ape::xml::Color8& color, float alpha)
{
    v.color[0] = color.r;
    v.color[1] = color.g;
    v.color[2] = color.b;
    v.color[3] = uint8_t(int(alpha * 255.0f));
}

// The right eye of a stereo frame draws the vertices filled for the left one.
bool RefillVertices()
{
    return agl::GetStereoMode() != agl::kAglStereo_Right;
}

ape::Vec3 CameraRotate(const ape::Vec3& v, const ape::Matrix34& view)
{
    ape::Vec3 out = v;
    ape::Matrix34RotateVectorInPlace(out, view);
    return out;
}

// x, y of a vector, normalised.
void Normalize2D(float& x, float& y)
{
    const float scale = 1.0f / std::sqrt(x * x + y * y);
    x *= scale;
    y *= scale;
}

} // namespace

// Fills the vertices of a tube volume in its own frame: rings + 1 circles
// from z = 0 (radius 0.5) to z = -1 (radius frame.xAxis.pad / 2), placed
// at the fade distances relative to the volume's length. With a texture the
// texture's u runs around the tube as seen from the camera.
// @func 0x0028BF58 FillTubeVolume
static void FillTubeVolume(LightVolumeDraw& draw)
{
    const agl::AglRenderTarget* view = agl::GetRenderingView();
    VolumeVertex* out = CurrentVertices(draw.mesh);
    const uint16_t segments = draw.segments;
    const uint16_t rings = draw.rings;
    const float farRadius = draw.frame.xAxis.pad * 0.5f;
    const float length = draw.frame.yAxis.pad;
    const float fadeStart = draw.fadeDist / length;
    const float fadeLength = draw.fadeRange / length;
    const float alpha = float(draw.color.a) / 255.0f * draw.alpha;

    // Ring positions along the tube: evenly up to the fade start, the last
    // ring at the end of the fade (all within the tube).
    std::vector<float> along(size_t(rings) + 1, 0.0f);
    along[rings - 1] = std::min(fadeStart, 1.0f);
    along[rings] = std::min(fadeStart + fadeLength, 1.0f);
    for (int i = 1; i < rings - 1; ++i)
        along[i] = along[i - 1] + fadeStart / float(rings - 1);

    ape::Vec3 eye = {0.0f, 0.0f, 0.0f, 0.0f};
    if (draw.texture)
        ape::Matrix34InvTransformPoint(eye, view->camera.translation, draw.frame);

    std::vector<float> sines(segments), cosines(segments);
    const float step = kTwoPi / float(segments);
    float angle = 0.0f;
    for (uint16_t s = 0; s < segments; ++s, angle += step) {
        sines[s] = ape::FastSin(angle);
        cosines[s] = ape::FastCos(angle);
    }

    for (int ring = 0; ring <= rings; ++ring) {
        const float t = std::min(along[ring], 1.0f);
        const float radius = (1.0f - t) * 0.5f + farRadius * t;
        const float ringAlpha = alpha * FadeFactor(t, fadeStart, fadeLength);
        // Direction across the tube facing the camera (the camera's offset
        // from the ring centre crossed with the tube axis).
        float acrossX = 0.0f, acrossY = 0.0f;
        if (draw.texture) {
            acrossX = -eye.y;
            acrossY = eye.x;
            Normalize2D(acrossX, acrossY);
        }
        for (uint16_t s = 0; s < segments; ++s, ++out) {
            const float x = radius * cosines[s];
            const float y = radius * sines[s];
            out->position[0] = x;
            out->position[1] = y;
            out->position[2] = -t;
            SetColor(*out, draw.color, ringAlpha);
            if (draw.texture) {
                out->uv[0] = (acrossX * x + acrossY * y) / radius * 0.5f + 0.5f;
                out->uv[1] = t;
            }
        }
    }
}

// Fills the vertices of a cone volume in world space: the apex, then for
// each spoke the points from the apex towards the rim. Untextured cones have
// two points per spoke (fully lit at the fade start, gone at its end);
// textured ones `rings` points fading with the distance, the texture's u
// running across the cone between its silhouette edges on screen.
// @func 0x0028C4B8 FillConeVolume
static void FillConeVolume(LightVolumeDraw& draw)
{
    const ape::Matrix34& f = draw.frame;
    const ape::Vec3 apex = {f.xAxis.pad, f.yAxis.pad, f.zAxis.pad, 0.0f};
    const float rimRadius = f.translation.pad;
    const ape::Vec3& centre = f.translation;
    auto unit = [](const ape::Vec3& v) {
        const float s = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        return ape::Vec3{v.x * s, v.y * s, v.z * s, 0.0f};
    };
    const ape::Vec3 axisA = unit(f.xAxis);
    const ape::Vec3 axisB = unit(f.zAxis);
    const uint16_t segments = draw.segments;
    const uint16_t rings = draw.rings;
    const float alpha = float(draw.color.a) / 255.0f * draw.alpha;
    VolumeVertex* out = CurrentVertices(draw.mesh);

    // The apex.
    out->position[0] = apex.x;
    out->position[1] = apex.y;
    out->position[2] = apex.z;
    SetColor(*out, draw.color, alpha);
    out->uv[0] = 0.0f;
    out->uv[1] = 0.0f;
    ++out;

    // Rim points.
    std::vector<ape::Vec3> rim(segments);
    const float step = kTwoPi / float(segments);
    float angle = 0.0f;
    for (uint16_t s = 0; s < segments; ++s, angle += step) {
        const float c = rimRadius * ape::FastCos(angle);
        const float n = rimRadius * ape::FastSin(angle);
        rim[s] = {centre.x + c * axisA.x + n * axisB.x, centre.y + c * axisA.y + n * axisB.y,
                  centre.z + c * axisA.z + n * axisB.z, 0.0f};
    }

    const agl::AglRenderTarget* view = agl::GetRenderingView();
    // Silhouette of the cone from the camera: the run of side faces turned
    // away from it, bounded by spoke `first` (before the run) and spoke
    // `last` (its end). Their directions on screen span the texture's u.
    bool silhouette = false;
    float dirA[2] = {0.0f, 0.0f};
    float dirB[2] = {0.0f, 0.0f};
    if (draw.texture) {
        const ape::Vec3& eye = view->camera.translation;
        auto facesAway = [&](int s) {
            const int prev = (s + segments - 1) % segments;
            const ape::Vec3 edge = {rim[s].x - rim[prev].x, rim[s].y - rim[prev].y, rim[s].z - rim[prev].z, 0.0f};
            const ape::Vec3 toApex = {apex.x - rim[s].x, apex.y - rim[s].y, apex.z - rim[s].z, 0.0f};
            ape::Vec3 normal;
            ape::Vec3Cross(normal, toApex, edge);
            normal = unit(normal);
            const ape::Vec3 toEye =
                unit(ape::Vec3{eye.x - rim[prev].x, eye.y - rim[prev].y, eye.z - rim[prev].z, 0.0f});
            return normal.x * toEye.x + normal.y * toEye.y + normal.z * toEye.z < 0.0f;
        };
        int first = 0, last = 0;
        bool inRun = false, runAtStart = false;
        for (int s = 0; s < segments; ++s) {
            if (facesAway(s)) {
                if (!inRun) {
                    runAtStart = s == 0;
                    first = (s + segments - 1) % segments;
                    inRun = true;
                }
                last = s;
                silhouette = true;
            } else if (inRun) {
                break;
            }
        }
        // A run starting at spoke 0 may continue from the last spokes.
        if (runAtStart) {
            for (int s = segments - 1; s >= 0 && facesAway(s); --s)
                first = (s + segments - 1) % segments;
        }
        if (silhouette) {
            const ape::Vec3 a = CameraRotate(
                ape::Vec3{rim[first].x - apex.x, rim[first].y - apex.y, rim[first].z - apex.z, 0.0f}, view->view);
            const ape::Vec3 b = CameraRotate(
                ape::Vec3{rim[last].x - apex.x, rim[last].y - apex.y, rim[last].z - apex.z, 0.0f}, view->view);
            dirA[0] = a.x;
            dirA[1] = a.y;
            Normalize2D(dirA[0], dirA[1]);
            dirB[0] = b.x;
            dirB[1] = b.y;
            Normalize2D(dirB[0], dirB[1]);
        }
    }

    for (uint16_t s = 0; s < segments; ++s) {
        const ape::Vec3 d = {rim[s].x - apex.x, rim[s].y - apex.y, rim[s].z - apex.z, 0.0f};
        const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (!draw.texture) {
            const float inner = std::min(draw.fadeDist, length) / length;
            const float outer = std::min(draw.fadeDist + draw.fadeRange, length) / length;
            out->position[0] = apex.x + d.x * inner;
            out->position[1] = apex.y + d.y * inner;
            out->position[2] = apex.z + d.z * inner;
            SetColor(*out, draw.color, alpha);
            ++out;
            out->position[0] = apex.x + d.x * outer;
            out->position[1] = apex.y + d.y * outer;
            out->position[2] = apex.z + d.z * outer;
            SetColor(*out, draw.color, 0.0f);
            ++out;
            continue;
        }
        // Where this spoke's screen direction meets the line between the
        // two silhouette directions: 0 on the first, 1 on the second.
        const ape::Vec3 stepVec = {d.x / rings, d.y / rings, d.z / rings, 0.0f};
        const ape::Vec3 c = CameraRotate(stepVec, view->view);
        float dir[2] = {c.x, c.y};
        Normalize2D(dir[0], dir[1]);
        const float across = (dirA[1] * dir[0] - dirA[0] * dir[1]) /
                             ((dirB[0] - dirA[0]) * dir[1] - (dirB[1] - dirA[1]) * dir[0]);
        for (int k = 0; k < rings; ++k, ++out) {
            // The first point sits close to the apex.
            const float position = float(k + 1) * (k == 0 ? 0.1f : 1.0f);
            out->position[0] = apex.x + stepVec.x * position;
            out->position[1] = apex.y + stepVec.y * position;
            out->position[2] = apex.z + stepVec.z * position;
            const float distance = position * length;
            SetColor(*out, draw.color, alpha * FadeFactor(distance, draw.fadeDist, draw.fadeRange));
            out->uv[0] = silhouette ? across : 0.0f;
            out->uv[1] = silhouette ? position / float(rings) : 0.0f;
        }
    }
}

// Draws a light volume mesh: the built-in vertex colour material (or the
// textured one) with `world` times the view-projection.
// @func 0x0028D0FC DrawLightVolume
static void DrawLightVolume(const ape::Matrix34& world, agl::AglTexture* texture, const LightVolumeMesh& mesh)
{
    agl::gpu::CommandList& cmd = agl::Cmd();
    agl::AglMaterial* material = agl::GetBuiltinMaterial(texture ? 4 : 3);
    agl::BindTechniquePrograms(material->shaderClass->GetTechnique(0));

    const agl::AglRenderTarget* view = agl::GetRenderingView();
    ape::Matrix44 world44;
    world44.rows[0] = {world.xAxis.x, world.xAxis.y, world.xAxis.z, 0.0f};
    world44.rows[1] = {world.yAxis.x, world.yAxis.y, world.yAxis.z, 0.0f};
    world44.rows[2] = {world.zAxis.x, world.zAxis.y, world.zAxis.z, 0.0f};
    world44.rows[3] = {world.translation.x, world.translation.y, world.translation.z, 1.0f};
    ape::Matrix44 wvp;
    ape::Matrix44Mul(wvp, world44, view->viewProj);
    float constants[16];
    for (int r = 0; r < 4; ++r) {
        const float* row = &wvp.rows[r].x;
        for (int c = 0; c < 4; ++c)
            constants[c * 4 + r] = row[c];   // transposed for the vertex program
    }
    cmd.SetVertexProgramConstants(0, 16, constants);   // four registers of four floats

    if (texture)
        agl::BindTexture(&texture->image, 0, 0);

    agl::BindVertexArrays(agl::GetDebugVertexDecl(true), mesh.vertices[mesh.field_3C].Ptr());
    agl::CommitFragmentProgram();
    cmd.DrawIndexArray(static_cast<agl::gpu::PrimitiveType>(mesh.primitive), mesh.indexCount,
                       agl::gpu::IndexType::U16, mesh.indices.Ptr());
}

// Draw call of a cone volume (part sources), in world space.
// @func 0x0028D644 DrawConeVolumeCall
static void DrawConeVolumeCall(void* data)
{
    auto* draw = static_cast<LightVolumeDraw*>(data);
    if (RefillVertices())
        FillConeVolume(*draw);
    DrawLightVolume(ape::world::kWorldIdentity, draw->texture, draw->mesh);
}

// Draw call of a tube volume (cone and tube sources), in its frame.
// @func 0x0028D6A0 DrawTubeVolumeCall
static void DrawTubeVolumeCall(void* data)
{
    auto* draw = static_cast<LightVolumeDraw*>(data);
    if (RefillVertices())
        FillTubeVolume(*draw);
    DrawLightVolume(draw->frame, draw->texture, draw->mesh);
}

// Render callback: the queued volumes, alpha blended, depth tested (when
// there is a depth target) without depth writes, both sides.
// @func 0x0028CF58 DrawLightVolumes
static void DrawLightVolumes(void*)
{
    if (!g_draws || g_draws->Count() == 0)
        return;
    agl::gpu::CommandList& cmd = agl::Cmd();
    cmd.SetBlendEnable(true);
    cmd.SetBlendFunc(agl::gpu::BlendFactor::SrcAlpha, agl::gpu::BlendFactor::OneMinusSrcAlpha,
                     agl::gpu::BlendFactor::SrcAlpha, agl::gpu::BlendFactor::OneMinusSrcAlpha);
    cmd.SetBlendEquation(agl::gpu::BlendEquation::Add, agl::gpu::BlendEquation::Add);
    cmd.SetDepthMask(false);
    cmd.SetDepthTestEnable(agl::GetRenderState().depthEnabled);
    cmd.SetDepthFunc(agl::gpu::CompareFunc::LEqual);
    cmd.SetCullFaceEnable(false);
    g_draws->Execute(false);
    agl::InvalidateRenderState();
}

// @func 0x0028BDB0 LightVolumeLevelStart
void LightVolumeLevelStart()
{
    // NOTE: the console inserts the callback every level start into the
    // world renderer's list, which the world empties when a level loads.
    // This list is never emptied, so the callback is added only once.
    static bool s_callbackAdded = false;
    if (!s_callbackAdded) {
        g_worldCallbacks.Insert(&DrawLightVolumes, nullptr, 0, 0);
        s_callbackAdded = true;
    }
    // NOTE: the console allocates fresh buffers every level start from the
    // level heap; the PC keeps the first ones and empties them.
    if (!g_draws) {
        g_draws = new ape::ApeCallBuffer();
        g_draws->Init(new uint8_t[kDrawBufferBytes], kDrawBufferBytes);
    } else {
        g_draws->Rewind();
    }
    if (!g_releases) {
        g_releases = new ape::ApeCallBuffer();
        g_releases->Init(new uint8_t[kReleaseBufferBytes], kReleaseBufferBytes);
    } else {
        g_releases->Rewind();
    }
}

agl::AglRenderCallbackList& LightVolumeRenderCallbacks()
{
    return g_worldCallbacks;
}

// Queues `fn` on a copy of `data` until the next frame start (the renderer
// may still use what it releases).
void QueueLightVolumeCall(void (*fn)(void* data), const void* data, size_t size)
{
    if (g_releases)
        g_releases->PushWithData(fn, data, size);
    else if (fn)
        fn(const_cast<void*>(data));   // no renderer yet: nothing can still use it
}

// @func 0x0028E320 QueueLightVolumes
// The world's queued projectors are first copied into the frame records
// for the render thread. NOTE: the console skips the queueing while bit 6
// of the game flags 0x010B7820 is set (meaning unknown, not modelled).
void QueueLightVolumes()
{
    ape::world::BeginProjectorFrame();
    if (g_releases)
        g_releases->Execute(true);
    if (!g_draws)
        return;
    g_draws->Rewind();

    for (uint32_t i = 0; i < ProjectorComponent::DrawnCount(); ++i) {
        ProjectorComponent* projector = ProjectorComponent::Drawn(i);
        if (!projector || projector->sourceKind == kProjectorSource_None || projector->draw.color.a == 0)
            continue;
        const bool tube = projector->sourceKind == kProjectorSource_1 || projector->sourceKind == kProjectorSource_2;
        if (tube && projector->sourceScale <= 0.0f)
            continue;
        // The renderer draws from the other vertex buffer than last frame.
        LightVolumeMesh& volume = projector->volume;
        volume.field_3C ^= 1;
        LightVolumeDraw& draw = projector->draw;
        draw.mesh.primitive = volume.primitive;
        agl::MemBlockMakeView(&draw.mesh.vertices[0], volume.vertices[0]);
        agl::MemBlockMakeView(&draw.mesh.vertices[1], volume.vertices[1]);
        agl::MemBlockMakeView(&draw.mesh.indices, volume.indices);
        draw.mesh.field_34 = volume.field_34;
        draw.mesh.indexCount = volume.indexCount;
        draw.mesh.vertexCount = volume.vertexCount;
        draw.mesh.field_3C = volume.field_3C;
        g_draws->PushWithData(tube ? &DrawTubeVolumeCall : &DrawConeVolumeCall, &draw, sizeof(draw));
    }
    ProjectorComponent::ResetDrawList();
}

} // namespace components
} // namespace sly
