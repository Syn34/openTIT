// openTIT - The wave distortion grid (0x004286D8-0x00429C60, 0x00428F34).
//
// Ripples are drawn as a screen-filling grid of 32 x 18 cells placed on a
// plane in front of the camera, textured with a copy of the frame. Every
// frame the grid starts flat (the screen corners un-projected onto the
// plane) and each active ripple pushes the vertices around its centre along
// one axis with a sine wave that fades with the distance. The grid lives in
// one of three vertex buffers in turn; the draw itself is recorded into a
// small pair of call buffers that the frame's end swaps
// (SwapDebugBuffersIfRequested) and the renderer runs.
//
// A level can switch the grid off (level params +0x15BC bit 0) and choose
// whether the grid is seen through the view's own projection or through a
// fixed 60 degree one (level params +0x15C0).
#include "sly/gameplay/WaveDistortion.h"
#include "ape/core/ApeString.h"

#include "agl/AglDisplay.h"
#include "agl/AglDrawBucket.h"
#include "agl/AglPrimitives.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "agl/AglState.h"
#include "agl/AglTexture.h"
#include "agl/gpu/CommandList.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeCallBuffer.h"
#include "ape/sys/ApeGeometry.h"
#include "sly/frame/FrameServices.h"
#include "sly/game/GameMath.h"
#include "sly/game/LevelParams.h"
#include "sly/game/SlyGame.h"
#include "sly/game/Tween.h"
#include "sly/game/WorldInterface.h"

#include <cmath>
#include <cstring>

namespace sly {
namespace gameplay {

namespace {

constexpr uint32_t kGridColumns = 32;
constexpr uint32_t kGridRows = 18;
constexpr uint32_t kCallBufferBytes = 0x80;
// Level params +0x15C0 value that keeps the view's own projection.
// NOTE: the hash's name is unknown.
constexpr uint32_t kViewProjectionMode = ape::NameHash("WorldSpace");

constexpr float kPi = 3.1415927f;
constexpr float kTwoPi = 6.2831855f;

const ape::Vec3 kAxisY = { 0.0f, 1.0f, 0.0f, 0.0f };   // 0x01164B60
const ape::Vec3 kAxisZ = { 0.0f, 0.0f, 1.0f, 0.0f };   // 0x01164B70
// Vertex colour of the grid (0x01164CA0). NOTE: value assumed (white).
const uint8_t kGridColor[4] = { 0xFF, 0xFF, 0xFF, 0xFF };

// One grid vertex (0x18 bytes, the debug vertex layout).
struct GridVertex {
    float position[3];
    uint8_t color[4];
    float uv[2];
};
static_assert(sizeof(GridVertex) == 0x18, "grid vertex layout");

// What the render thread needs to draw the grid (0x50 bytes copied into
// the call buffer).
struct GridDrawParams {
    ape::Matrix44 projection;        // +0x00 vertex constants 0..3 (transposed)
    agl::AglTexture* texture;        // +0x40 null: a copy of the frame
    DebugDrawBlend blend;            // +0x44
    uint8_t buffer;                  // +0x4C vertex buffer drawn
};

struct GridState {
    bool allocated = false;          // 0x010AA1B0 bit 5
    bool levelReady = false;         // bit 6: set up for the level
    bool enabled = false;            // bit 7: the level uses the grid
    bool fixedProjection = false;    // 0x010AA1B4
    uint8_t currentBuffer = 0;       // 0x010AA1FC
    uint16_t vertexCount = 0;        // 0x010AA1FE
    uint16_t indexCount = 0;         // 0x010AA200
    uint16_t columns = 0;            // 0x010AA202
    uint16_t rows = 0;               // 0x010AA204
    ape::Vec4 plane;                 // 0x010AA210 the grid's plane (normal, -distance)
    ape::Vec4 corners[4];            // 0x010AA220 screen corners on the plane
    ape::Vec3 centre;                // 0x010AA260 centre of the screen on the plane
    ape::Vec3 eye;                   // 0x010AA270 camera position
    ape::Matrix44 unproject;         // 0x010AA280 inverse of the projection used
    ape::Matrix44 viewProj;          // 0x010AA2C0 the view's view-projection
    ape::Matrix44 projectionT;       // 0x010AA300 projection for the vertex constants
    GridVertex* vertices = nullptr;  // 0x010AA390 buffer written this frame
    FrameBufferPair* callBuffers = nullptr;   // 0x010AA614
    uint8_t* callBufferMemory[2] = {};
};
GridState g_grid;

// Sine with the engine's parabolic approximation, any angle.
float FastSin(float angle)
{
    const float half = angle < 0.0f ? -kPi : kPi;
    const float shifted = angle + half;
    const float x = shifted - float(int64_t(shifted / kTwoPi)) * kTwoPi - half;
    const float y = x * 1.2732395f + x * -0.4052847f * std::fabs(x);
    return (y * std::fabs(y) - y) * 0.225f + y;
}

FrameBufferPair* CreateCallBuffers()
{
    auto* pair = new FrameBufferPair();
    ape::ApeCallBuffer** slots[2] = { &pair->first, &pair->second };
    for (int i = 0; i < 2; ++i) {
        g_grid.callBufferMemory[i] = new uint8_t[kCallBufferBytes];
        *slots[i] = new ape::ApeCallBuffer();
        (*slots[i])->Init(g_grid.callBufferMemory[i], kCallBufferBytes);
    }
    pair->current = pair->first;
    pair->previous = nullptr;
    return pair;
}

// The frame copy texture (the colour target copied once per bucket draw).
const agl::AglTextureImage* FrameCopyImage() { return agl::FrameCopyImage(); }

// Where a ripple centred on `entity` lies on the grid: the entity seen from
// the camera, projected onto the grid's plane (the screen centre when there
// is no entity or the line misses the plane).
// @func 0x004286D8 RippleCentreOnGrid
ape::Vec3 RippleCentreOnGrid(const WorldObject* entity)
{
    if (!entity)
        return g_grid.centre;
    const ape::Vec3 position = CharacterPosition(entity);
    if (g_grid.fixedProjection) {
        // To the screen with the view's projection, back with the fixed
        // one, then scaled onto the plane's depth.
        ape::Vec4 p = { position.x, position.y, position.z, 1.0f };
        ape::Vec4MulMatrix44InPlace(p, g_grid.viewProj);
        float s = 1.0f / p.w;
        p = { p.x * s, p.y * s, p.z * s, p.w * s };
        ape::Vec4MulMatrix44InPlace(p, g_grid.unproject);
        s = 1.0f / p.w;
        p = { p.x * s, p.y * s, p.z * s, p.w * s };
        const float depth = g_grid.centre.z / p.z;
        return { p.x * depth, p.y * depth, p.z * depth, 0.0f };
    }
    ape::Vec3 hit;
    if (SegmentPlaneIntersection(g_grid.plane, position, g_grid.eye, hit))
        return hit;
    return g_grid.centre;
}

// Displaces the grid by one ripple and advances its clock; the ripple ends
// once its ease-in, hold and ease-out have passed.
// @func 0x004288C8 ApplyRipple
void ApplyRipple(float dt, WaveDistortion& wave)
{
    if (!wave.active)
        return;
    const WaveDistortionDesc& desc = wave.desc;
    const ape::Vec3 centre = RippleCentreOnGrid(desc.entity);
    // The grid moves along the view direction with the fixed projection,
    // vertically otherwise.
    const ape::Vec3& axis = g_grid.fixedProjection ? kAxisZ : kAxisY;
    const float envelope = RampEnvelope(desc.easeIn, desc.duration, desc.easeOut, wave.time);
    const float wave_ = FastSin(desc.frequency * kTwoPi * wave.time + desc.waveOffset);
    const float strength = wave_ * desc.amplitude * envelope;

    GridVertex* vertex = g_grid.vertices;
    for (uint32_t row = 0; row <= g_grid.rows; ++row) {
        for (uint32_t column = 0; column <= g_grid.columns; ++column, ++vertex) {
            const float dx = vertex->position[0] - centre.x;
            const float dy = vertex->position[1] - centre.y;
            const float dz = vertex->position[2] - centre.z;
            const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float push = SmoothFalloff(0.0f, desc.radius, distance) * strength;
            vertex->position[0] += push * axis.x;
            vertex->position[1] += push * axis.y;
            vertex->position[2] += push * axis.z;
        }
    }

    const float time = wave.time + dt;
    wave.time = time;
    if (desc.easeIn + desc.duration + desc.easeOut < time)
        wave.active = false;
}

// Allocates the grid of `columns` x `rows` cells: three vertex buffers, the
// triangle strip that snakes through the rows and the call buffers.
// @func 0x00428B74 CreateRippleGrid
void CreateRippleGrid(uint32_t columns, uint32_t rows)
{
    if (g_grid.allocated || (g_grid.columns == columns && g_grid.rows == rows))
        return;
    g_grid.columns = uint16_t(columns);
    g_grid.rows = uint16_t(rows);
    const uint32_t vertexCount = (columns + 1) * (rows + 1);
    g_grid.currentBuffer = 0;
    g_grid.vertexCount = uint16_t(vertexCount);
    agl::AglMemBlock* buffers = RippleBuffers();
    for (int i = 0; i < 3; ++i)
        agl::MemBlockAlloc(&buffers[i], vertexCount * sizeof(GridVertex), 0x80, agl::gpu::MemoryLocation::Main, 2);

    // Row by row, alternating direction, with one shared index between rows.
    g_grid.indexCount = uint16_t(rows * columns * 2 + rows + 1);
    agl::AglMemBlock& indexBlock = RippleExtraBuffer();
    agl::MemBlockAlloc(&indexBlock, g_grid.indexCount * sizeof(uint16_t), 0x80, agl::gpu::MemoryLocation::Local, 2);
    uint16_t* index = static_cast<uint16_t*>(indexBlock.data);
    *index++ = 0;
    uint16_t at = 0;
    for (uint32_t row = 0; row < rows; ++row) {
        const bool forward = (row % 2) == 0;
        for (uint32_t column = 0; column <= columns; ++column) {
            if (column != 0)
                *index++ = at;
            *index++ = uint16_t(at + columns + 1);
            at = forward ? uint16_t(at + 1) : uint16_t(at - 1);
        }
        at = forward ? uint16_t(at + columns) : uint16_t(at + columns + 2);
    }

    g_grid.callBuffers = CreateCallBuffers();
    SetDebugFrameBuffers(g_grid.callBuffers);
    g_grid.allocated = true;
}

// The flat grid: the plane's four corners interpolated across the cells,
// texture coordinates covering the frame.
// @func 0x00429260 FillFlatGrid
void FillFlatGrid(GridVertex* vertex)
{
    const ape::Vec4* c = g_grid.corners;
    for (uint32_t row = 0; row <= g_grid.rows; ++row) {
        const float v = float(row) / float(g_grid.rows);
        // Left edge from corner 3 towards corner 0, right edge from 2 to 1.
        const float left[3] = { (c[0].x - c[3].x) * v + c[3].x, (c[0].y - c[3].y) * v + c[3].y,
                                (c[0].z - c[3].z) * v + c[3].z };
        const float right[3] = { (c[1].x - c[2].x) * v + c[2].x, (c[1].y - c[2].y) * v + c[2].y,
                                 (c[1].z - c[2].z) * v + c[2].z };
        for (uint32_t column = 0; column <= g_grid.columns; ++column, ++vertex) {
            const float u = float(column) / float(g_grid.columns);
            for (int i = 0; i < 3; ++i)
                vertex->position[i] = (right[i] - left[i]) * u + left[i];
            std::memcpy(vertex->color, kGridColor, sizeof(vertex->color));
            vertex->uv[0] = u;
            vertex->uv[1] = v;
        }
    }
}

// The grid's plane and corners for this frame's view: the screen corners at
// depth 0.5 un-projected through the view's projection (or the fixed one).
// @func 0x004294F8 PlaceRippleGrid
void PlaceRippleGrid(const agl::AglRenderTarget& view)
{
    g_grid.corners[0] = { -1.0f, -1.0f, 0.5f, 1.0f };
    g_grid.corners[1] = { 1.0f, -1.0f, 0.5f, 1.0f };
    g_grid.corners[2] = { 1.0f, 1.0f, 0.5f, 1.0f };
    g_grid.corners[3] = { -1.0f, 1.0f, 0.5f, 1.0f };
    g_grid.viewProj = view.viewProj;
    if (!g_grid.fixedProjection) {
        g_grid.projectionT = view.viewProjT;
        ape::Matrix44SetInverse(g_grid.unproject, view.viewProj);
    } else {
        constexpr float kFov = 1.0471975f;   // 60 degrees
        ape::Matrix44 projection = {};
        ape::MatrixPerspectiveFov(kFov, agl::GetDisplaySettings().aspect, 0.1f, 50.0f, projection);
        for (int r = 0; r < 4; ++r) {
            const float* row = &projection.rows[r].x;
            (&g_grid.projectionT.rows[0].x)[r] = row[0];
            (&g_grid.projectionT.rows[1].x)[r] = row[1];
            (&g_grid.projectionT.rows[2].x)[r] = row[2];
            (&g_grid.projectionT.rows[3].x)[r] = row[3];
        }
        ape::Matrix44SetInverse(g_grid.unproject, projection);
    }
    for (ape::Vec4& corner : g_grid.corners) {
        ape::Vec4MulMatrix44InPlace(corner, g_grid.unproject);
        const float s = 1.0f / corner.w;
        corner = { corner.x * s, corner.y * s, corner.z * s, corner.w * s };
    }
    const ape::Vec4* c = g_grid.corners;
    g_grid.centre = { (c[0].x + c[2].x) * 0.5f, (c[0].y + c[2].y) * 0.5f, (c[0].z + c[2].z) * 0.5f, 0.0f };

    const float ax = c[1].x - c[0].x, ay = c[1].y - c[0].y, az = c[1].z - c[0].z;
    const float bx = c[2].x - c[0].x, by = c[2].y - c[0].y, bz = c[2].z - c[0].z;
    const float nx = ay * bz - az * by;
    const float ny = az * bx - ax * bz;
    const float nz = ax * by - ay * bx;
    const float s = 1.0f / std::sqrt(nx * nx + ny * ny + nz * nz);
    g_grid.plane = { nx * s, ny * s, nz * s, 0.0f };
    g_grid.plane.w = -(g_grid.plane.z * c[0].z + g_grid.plane.x * c[0].x + g_grid.plane.y * c[0].y);

    const ape::Vec3& eye = view.camera.translation;
    g_grid.eye = { eye.x, eye.y, eye.z, 0.0f };
}

// Render thread: the grid with the frame copy over everything, no depth
// test or culling, in the recorded blend.
// @func 0x00429C60 DrawRippleGrid
void DrawRippleGrid(void* arg)
{
    const auto& params = *static_cast<const GridDrawParams*>(arg);
    agl::gpu::CommandList& cmd = agl::Cmd();
    const agl::AglTextureImage* image = params.texture ? &params.texture->image : FrameCopyImage();

    if (params.blend.Enabled()) {
        const auto src = static_cast<agl::gpu::BlendFactor>(params.blend.SrcFactor());
        const auto dst = static_cast<agl::gpu::BlendFactor>(params.blend.dstFactor);
        const auto equation = static_cast<agl::gpu::BlendEquation>(params.blend.equation);
        cmd.SetBlendEnable(true);
        cmd.SetBlendFunc(src, dst, src, dst);
        cmd.SetBlendEquation(equation, equation);
    } else {
        cmd.SetBlendEnable(false);
    }
    cmd.SetDepthMask(false);
    cmd.SetDepthTestEnable(false);
    cmd.SetCullFaceEnable(false);

    agl::AglMaterial* material = agl::GetBuiltinMaterial(4);
    agl::BindTechniquePrograms(material->shaderClass->GetTechnique(0));
    cmd.SetVertexProgramConstants(0, 16, &params.projection.rows[0].x);
    agl::BindTexture(image, 0, 0);

    const agl::AglMemBlock& vertices = RippleBuffers()[params.buffer];
    agl::BindVertexArrays(agl::GetDebugVertexDecl(true), vertices.Ptr());
    agl::CommitFragmentProgram();
    cmd.DrawIndexArray(agl::gpu::PrimitiveType::TriangleStrip, g_grid.indexCount, agl::gpu::IndexType::U16,
                       RippleExtraBuffer().Ptr());
    agl::InvalidateRenderState();
}

} // namespace

// @func 0x00428F34 RippleGridLevelInit
void RippleGridLevelInit()
{
    g_grid.levelReady = true;
    g_grid.enabled = false;
    g_grid.allocated = false;
    g_grid.fixedProjection = true;
    CancelDebugBufferSwap();
    if (const LevelParams* params = g_game->levelParams) {
        g_grid.enabled = params->bool15BC;
        g_grid.fixedProjection = params->hash15C0 != kViewProjectionMode;
    }
    if (!g_grid.enabled)
        return;
    g_grid.plane = {};
    std::memset(g_grid.corners, 0, sizeof(g_grid.corners));
    ResetDebugDrawBlend();
    CreateRippleGrid(kGridColumns, kGridRows);
    for (int i = 0; i < kMaxWaveDistortions; ++i)
        WaveDistortions()[i].active = false;
}

// @func 0x00429090 RippleGridRelease
void RippleGridRelease()
{
    if (!g_grid.allocated)
        return;
    agl::AglMemBlock* buffers = RippleBuffers();
    for (int i = 0; i < 3; ++i)
        agl::MemBlockFree(&buffers[i]);
    agl::MemBlockFree(&RippleExtraBuffer());
    if (FrameBufferPair* pair = g_grid.callBuffers) {
        SetDebugFrameBuffers(nullptr);
        delete pair->first;
        delete pair->second;
        for (uint8_t*& memory : g_grid.callBufferMemory) {
            delete[] memory;
            memory = nullptr;
        }
        delete pair;
        g_grid.callBuffers = nullptr;
    }
    g_grid.allocated = false;
    g_grid.columns = 0;
    g_grid.rows = 0;
}

bool RippleGridEnabled() { return g_grid.enabled; }
void SetRippleGridEnabled(bool enabled) { g_grid.enabled = enabled; }

// @func 0x00429950 RippleGridUpdate
void RippleGridUpdate(agl::AglRenderTarget* view, agl::AglTexture* texture, bool onlyWhenActive)
{
    if (g_grid.callBuffers) {
        RequestDebugBufferSwap();
        g_grid.callBuffers->current->Rewind();
    }
    if (!g_grid.enabled || !view || !g_grid.callBuffers)
        return;
    if (onlyWhenActive) {
        bool any = false;
        for (int i = 0; i < kMaxWaveDistortions && !any; ++i)
            any = WaveDistortions()[i].active;
        if (!any)
            return;
    }

    const agl::AglAnimationClock& clock = agl::GetAnimationClock();
    const float dt = clock.lastStep * clock.field_C;
    PlaceRippleGrid(*view);
    const uint8_t drawn = g_grid.currentBuffer;
    g_grid.vertices = static_cast<GridVertex*>(RippleBuffers()[drawn].data);
    FillFlatGrid(g_grid.vertices);
    for (int i = 0; i < kMaxWaveDistortions; ++i) {
        if (WaveDistortions()[i].active)
            ApplyRipple(dt, WaveDistortions()[i]);
    }
    g_grid.vertices = nullptr;
    g_grid.currentBuffer = uint8_t((drawn + 1) % 3);

    GridDrawParams params;
    params.projection = g_grid.projectionT;
    params.texture = texture;
    params.blend = GetDebugDrawBlend();
    params.buffer = drawn;
    g_grid.callBuffers->current->PushWithData(DrawRippleGrid, &params, sizeof(params));
}

// @func 0x00429C04 RippleGridExecute
void RippleGridExecute()
{
    if (g_grid.levelReady && g_grid.callBuffers && g_grid.callBuffers->previous)
        g_grid.callBuffers->previous->Execute(false);
}

} // namespace gameplay
} // namespace sly
