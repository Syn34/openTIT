// openTIT - World projectors (see ApeProjectors.h).
#include "ape/world/ApeProjectors.h"

#include "agl/AglDisplay.h"
#include "agl/AglResources.h"
#include "agl/AglTexture.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeDrawObject.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeVisTable.h"
#include "ape/world/ApeWorldInit.h"

#include <algorithm>
#include <cmath>

namespace ape::world {

namespace {

constexpr int kProjectorCapacity = 0x40;

// The pool (0x011950A0): records packed at the front, each with a pointer
// to the handle that names it.
struct ProjectorPool {
    ApeProjector records[kProjectorCapacity];
    int32_t* handles[kProjectorCapacity] = {};
    uint16_t count = 0;
};
ProjectorPool s_pool;
ApeProjectorQueue s_queue;
std::vector<ApeProjectorFrame> s_frames;    // 0x01195120
uint16_t s_frameLightCount = 0;             // 0x011957E2
std::vector<ApeDecalDraw> s_decalDraws;     // 0x00F88970

// Clip space [-1, 1] to texture space [0, 1] with V flipped. NOTE: the
// console multiplies with the start-up matrix at 0x0116BEC0, assumed to be
// the same bias the projector techniques use.
const Matrix44 kClipToTexture = { {
    { 0.5f, 0.0f, 0.0f, 0.0f },
    { 0.0f, -0.5f, 0.0f, 0.0f },
    { 0.0f, 0.0f, 0.5f, 0.0f },
    { 0.5f, 0.5f, 0.5f, 1.0f },
} };

const Matrix44 kIdentity44 = { {
    { 1.0f, 0.0f, 0.0f, 0.0f },
    { 0.0f, 1.0f, 0.0f, 0.0f },
    { 0.0f, 0.0f, 1.0f, 0.0f },
    { 0.0f, 0.0f, 0.0f, 1.0f },
} };

// Look-at frame and projection of a projector.
void BuildProjectorMatrices(const ApeProjector& projector, Matrix44& lookAt, Matrix44& projection)
{
    lookAt = kIdentity44;
    MatrixLookAt(lookAt, projector.eye, projector.target, projector.up);
    lookAt.rows[0].w = lookAt.rows[1].w = lookAt.rows[2].w = 0.0f;
    lookAt.rows[3].w = 1.0f;
    if (projector.projection == 0) {
        MatrixPerspective(projector.width, projector.height, projector.nearZ, projector.farZ, projection);
    } else {
        MatrixOrtho(-0.5f * projector.width, 0.5f * projector.width, -0.5f * projector.height,
                    0.5f * projector.height, projector.nearZ, projector.farZ, projection);
    }
}

// @func 0x007A9530 RemoveProjectorRecord
// Removes record 'index' by moving the last record (and its handle) into
// its place; the moved record's handle follows it.
void RemoveProjectorRecord(int32_t index)
{
    ProjectorPool& pool = s_pool;
    if (pool.count <= 1) {
        pool.count = 0;
        return;
    }
    const int32_t last = pool.count - 1;
    pool.records[index] = pool.records[last];
    pool.handles[index] = pool.handles[last];
    if (pool.handles[index])
        *pool.handles[index] = index;
    --pool.count;
}

} // namespace

// @func 0x005ACF90 AllocProjector
void AllocProjector(int32_t projection, int32_t& handle)
{
    if (!WorldDebugDrawReady()) {
        handle = -1;
        return;
    }
    ProjectorPool& pool = s_pool;
    if (pool.count >= kProjectorCapacity) {
        handle = -1;
        return;
    }
    const int32_t index = pool.count++;
    pool.handles[index] = &handle;
    ApeProjector& record = pool.records[index];
    record = ApeProjector{};
    record.projection = projection;
    const uint8_t* color = agl::GetDisplaySettings().defaultWarpColor;
    std::copy(color, color + 4, record.color);
    record.flags = ApeProjector::kFlag_InUse | ApeProjector::kFlag_Shown;
    handle = index;
}

// @func 0x005AD0A0 ReleaseProjector
// NOTE: the console also clears the texture of the projector material
// (0x00F8896C) when that material has a texture bound; the PC material
// takes its texture from the draw.
void ReleaseProjector(int32_t& handle)
{
    if (!WorldDebugDrawReady())
        return;
    if (ApeProjector* record = GetProjector(handle)) {
        record->texture = nullptr;
        record->flags &= ~ApeProjector::kFlag_Shown;
        RemoveProjectorRecord(handle);
    }
    handle = -1;
}

ApeProjector* GetProjector(int32_t handle)
{
    if (handle < 0 || handle >= s_pool.count)
        return nullptr;
    return &s_pool.records[handle];
}

ApeProjectorQueue& GetProjectorQueue()
{
    return s_queue;
}

std::vector<ApeProjectorFrame>& GetProjectorFrames()
{
    return s_frames;
}

uint16_t LightProjectorCount()
{
    return s_frameLightCount;
}

uint16_t DecalProjectorCount()
{
    return uint16_t(s_frames.size() - s_frameLightCount);
}

// @func 0x005AC840 SubmitProjectors
// The volume tested is the projector's box: centred half way between its
// near and far distances along its view direction, as wide and high as
// the projection at the far distance (perspective) or its width and
// height (orthographic); a sphere around it first, the box where the
// sphere crosses a plane of the view frustum.
void SubmitProjectors(const agl::AglRenderTarget* view)
{
    if (!WorldDebugDrawReady() || !view || !(view->field_100 & 2))
        return;
    constexpr uint16_t kMaxQueued = 12;
    ApeProjectorQueue& queue = s_queue;
    queue.entries.clear();
    queue.lightCount = 0;
    std::vector<ApeProjectorQueue::Entry> decals;

    for (uint16_t i = 0; i < s_pool.count; ++i) {
        ApeProjector& projector = s_pool.records[i];
        projector.flags |= ApeProjector::kFlag_InUse;
        if (!(projector.flags & ApeProjector::kFlag_Shown))
            continue;

        // The projector's frame: the inverse of its look-at matrix.
        Matrix44 lookAt = kIdentity44;
        MatrixLookAt(lookAt, projector.eye, projector.target, projector.up);
        Matrix34 frame;
        frame.xAxis = { lookAt.rows[0].x, lookAt.rows[1].x, lookAt.rows[2].x, 0.0f };
        frame.yAxis = { lookAt.rows[0].y, lookAt.rows[1].y, lookAt.rows[2].y, 0.0f };
        frame.zAxis = { lookAt.rows[0].z, lookAt.rows[1].z, lookAt.rows[2].z, 0.0f };
        const Vec4& t = lookAt.rows[3];
        frame.translation = { -(t.x * frame.xAxis.x + t.y * frame.yAxis.x + t.z * frame.zAxis.x),
                              -(t.x * frame.xAxis.y + t.y * frame.yAxis.y + t.z * frame.zAxis.y),
                              -(t.x * frame.xAxis.z + t.y * frame.yAxis.z + t.z * frame.zAxis.z), 0.0f };
        const Vec3& position = frame.translation;
        const Vec3& x = frame.xAxis;
        const Vec3& y = frame.yAxis;
        const Vec3& z = frame.zAxis;

        const float middle = (projector.nearZ + projector.farZ) * 0.5f;
        const Vec3 center = { position.x - middle * z.x, position.y - middle * z.y, position.z - middle * z.z, 0.0f };
        float halfExtents[3];
        float radius;
        halfExtents[2] = (projector.farZ - projector.nearZ) * 0.5f;
        if (projector.projection == 0) {
            const float spread = projector.farZ * 0.5f / projector.nearZ;
            halfExtents[0] = projector.width * spread;
            halfExtents[1] = projector.height * spread;
            // Distance from the centre to a corner of the far rectangle.
            const float far = projector.farZ;
            const float cx = position.x - far * z.x - halfExtents[0] * x.x - halfExtents[1] * y.x - center.x;
            const float cy = position.y - far * z.y - halfExtents[0] * x.y - halfExtents[1] * y.y - center.y;
            const float cz = position.z - far * z.z - halfExtents[0] * x.z - halfExtents[1] * y.z - center.z;
            radius = std::sqrt(cx * cx + cy * cy + cz * cz);
        } else {
            halfExtents[0] = projector.width * 0.5f;
            halfExtents[1] = projector.height * 0.5f;
            radius = std::sqrt(halfExtents[0] * halfExtents[0] + halfExtents[1] * halfExtents[1]
                               + halfExtents[2] * halfExtents[2]);
        }

        bool visible = true;
        for (int p = 0; p < 6 && visible; ++p) {
            const Vec4& plane = view->frustum.planes[p];
            const float distance = plane.x * center.x + plane.y * center.y + plane.z * center.z + plane.w;
            if (distance + radius < 0.0f)
                visible = false;
            else if (distance - radius < 0.0f && !agl::FrustumIntersectsBox(view->frustum, center, halfExtents, frame))
                visible = false;
        }
        if (!visible)
            continue;

        // Fade over the cull range beyond the cull distance (view depth).
        const Matrix34& v = view->view;
        const float depth = -(center.x * v.xAxis.z + center.y * v.yAxis.z + center.z * v.zAxis.z + v.translation.z);
        const float beyond = std::max(std::min((depth - projector.cullDist) / projector.cullRange, 1.0f), 0.0f);
        const float intensity = 1.0f - beyond;
        if (!(intensity > 0.0f) || projector.color[3] == 0)
            continue;
        if (queue.entries.size() + decals.size() >= kMaxQueued)
            continue;
        if (projector.flags & ApeProjector::kFlag_Option) {
            decals.push_back({ &projector, intensity });
        } else {
            queue.entries.push_back({ &projector, intensity });
            ++queue.lightCount;
        }
        projector.flags &= ~ApeProjector::kFlag_InUse;
    }
    queue.entries.insert(queue.entries.end(), decals.begin(), decals.end());
}

// @func 0x005ACDE4 BeginProjectorFrame
void BeginProjectorFrame()
{
    ApeProjectorQueue& queue = s_queue;
    s_frames.resize(queue.entries.size());
    s_frameLightCount = queue.lightCount;
    for (size_t i = 0; i < queue.entries.size(); ++i) {
        ApeProjectorFrame& frame = s_frames[i];
        frame.projector = *queue.entries[i].projector;
        frame.intensity = queue.entries[i].intensity;
        frame.receivers.clear();
    }
    queue.entries.clear();
    queue.lightCount = 0;
}

void BuildProjectorFrustum(const ApeProjector& projector, agl::AglFrustum& out)
{
    Matrix44 lookAt;
    Matrix44 projection;
    BuildProjectorMatrices(projector, lookAt, projection);
    Matrix44 viewProj;
    Matrix44Mul(viewProj, lookAt, projection);
    agl::FrustumFromMatrix(&out, viewProj);
}

// @func 0x00572D20 FillProjectorView
// The projector's view-projection and texture matrix, light direction,
// texture, colour (alpha scaled by the intensity), the clip depths of its
// two cut distances (field_70/74, clamped to [0.001, 1]) and its frustum
// planes in the clip space of the frame's view.
void FillProjectorView(const ApeProjector& projector, float intensity, ApeDecalDraw& out)
{
    Matrix44 lookAt;
    Matrix44 projection;
    BuildProjectorMatrices(projector, lookAt, projection);
    Matrix44Mul(out.projectorViewProj, lookAt, projection);
    Matrix44Mul(out.textureMatrix, out.projectorViewProj, kClipToTexture);
    out.lightDirection = projector.lightDirection;
    out.texture = projector.texture ? projector.texture : agl::GetDefaultTexture(0);
    for (int i = 0; i < 4; ++i)
        out.color[i] = float(projector.color[i]) * (1.0f / 255.0f);
    out.color[3] *= intensity;

    const auto clipDepth = [&](float distance) {
        const Vec3 point = { 0.0f, 0.0f, -distance, 0.0f };
        Vec4 clip;
        Matrix44TransformPoint(clip, point, projection);
        return std::max(std::min(clip.z / clip.w, 1.0f), 0.001f);
    };
    out.depthRange[0] = clipDepth(projector.field_70);
    out.depthRange[1] = clipDepth(projector.field_74);
    out.depthRange[2] = 0.0f;
    out.depthRange[3] = 0.0f;

    agl::AglFrustum frustum;
    agl::FrustumFromMatrix(&frustum, out.projectorViewProj);
    const Matrix44& frameViewProj = agl::GetViewConstants().viewProj;
    for (int i = 0; i < 6; ++i) {
        Plane plane = frustum.planes[i];
        PlaneTransform(plane, frameViewProj);
        const float length = std::sqrt(plane.x * plane.x + plane.y * plane.y + plane.z * plane.z);
        const float scale = 1.0f / length;
        out.planes[i] = { plane.x * scale, plane.y * scale, plane.z * scale, plane.w * scale };
    }
}

// @func 0x0059A84C BuildReceiverMatrices
// The view-projection of every receiver: its draw record's world matrix
// (or the object's own when it has no record) times the frame's
// view-projection; empty entries get the identity.
static void BuildReceiverMatrices(const std::vector<const ApeVisibleDraw*>& receivers, size_t count,
                                  std::vector<Matrix44>& out)
{
    const Matrix44& viewProj = agl::GetViewConstants().viewProj;
    ApeVisTable& table = GetVisTable();
    out.assign(count, kIdentity44);
    for (size_t i = 0; i < count; ++i) {
        const ApeVisibleDraw* draw = receivers[i];
        if (!draw || !draw->obj)
            continue;
        const ApeRenderObj* obj = draw->obj;
        const Matrix34& world = obj->m_visSlot != 0xFFFF && obj->m_visSlot < table.records.size()
                                    ? table.records[obj->m_visSlot].world
                                    : obj->GetWorld();
        const Matrix44 world44 = { {
            { world.xAxis.x, world.xAxis.y, world.xAxis.z, 0.0f },
            { world.yAxis.x, world.yAxis.y, world.yAxis.z, 0.0f },
            { world.zAxis.x, world.zAxis.y, world.zAxis.z, 0.0f },
            { world.translation.x, world.translation.y, world.translation.z, 1.0f },
        } };
        Matrix44Mul(out[i], world44, viewProj);
    }
}

// @func 0x0059AB34 BuildDecalDraw
// NOTE: on the console the record is the input of the decal SPU job
// (0x0056F2C8), which clips the receivers against the projector and
// records the draw's command block; that job has no PC version yet, so
// the record carries no geometry.
bool BuildDecalDraw(const ApeProjectorFrame& frame, ApeDecalDraw& out)
{
    const size_t count = std::min<size_t>(frame.receivers.size(), kMaxProjectorReceivers);
    if (!(frame.projector.flags & ApeProjector::kFlag_Shown) || count == 0)
        return false;
    out.viewProj = agl::GetViewConstants().viewProj;
    BuildReceiverMatrices(frame.receivers, count, out.receiverMatrices);
    FillProjectorView(frame.projector, frame.intensity, out);
    out.intensity = frame.intensity;
    out.receiverCount = uint32_t(count);
    out.source = &frame;
    return true;
}

std::vector<ApeDecalDraw>& GetDecalDraws()
{
    return s_decalDraws;
}

} // namespace ape::world
