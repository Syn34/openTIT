// openTIT - The visibility walks and the scene's per-view draw (see
// ApeVisibility.h).
#include "ape/sys/ApeJobs.h"
#include "ape/world/ApeVisibility.h"

#include "agl/AglParticleEmitter.h"
#include "agl/AglMlaa.h"
#include "agl/AglPostProc.h"
#include "agl/AglRenderThread.h"
#include "agl/AglShadowMap.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeDrawObject.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeLightLink.h"
#include "ape/world/ApeProjectors.h"
#include "ape/world/ApeRegions.h"
#include "ape/world/ApeScene.h"
#include "ape/world/ApeShadowCasters.h"
#include "ape/world/ApeVisTable.h"
#include "ape/world/ApeWorldInit.h"
#include "ape/world/ApeWorldMath.h"
#include "ape/sys/ApeGeometry.h"

#include "platform/Platform.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace ape::world {

namespace {

ApeVisibilityContext s_geometryContext;   // 0x0117E280
ApeVisibilityContext s_emitterContext;    // 0x0118B180
std::vector<ApeOccluderVolume> s_occluders;   // 0x011930B0 (published at 0x0117F010)
ApeLevelCullBoxes s_levelCullBoxes;           // 0x01193088

// Fades: the near fade range is stored as range / 100 in 0..65535; ranges
// below this are treated as no fade.
constexpr float kFadeRangeScale = 100.0f / 65535.0f;
constexpr float kMinFadeRange = 1e-5f;
// Draws fainter than this are dropped.
constexpr float kMinFadeAlpha = 1.0f / 255.0f;
constexpr size_t kMaxOccluders = 0x40;

Vec4 RecordCenter(const ApeVisRecord& record)
{
    return record.bounds;
}

// The view state both contexts share (console job block +0x000..+0xBB8).
void FillViewPart(ApeVisibilityContext& context)
{
    context.frame = agl::GetFrame();
    const agl::AglRenderTarget* view = agl::GetRenderingView();
    if (!view)
        return;
    context.frustum = view->frustum;
    const agl::AglViewConstants& constants = agl::GetViewConstants();
    context.cameraFrame = constants.viewRotationT;
    context.visibleRegions = g_regionSet ? g_regionSet->visibleMask : 0xFFFFFFFFu;
    context.zoom = constants.zoom;
    context.viewPosition = view->camera.translation;
    // NOTE: the console job blocks also carry the light tables, the light
    // grid, engine configuration values and the shadow state for the SPU
    // jobs; the CPU walks read them directly.
}

// Inside the frustum: sphere test first, the box only when the sphere
// crosses a plane.
bool RecordInFrustum(const agl::AglFrustum& frustum, const ApeVisRecord& record)
{
    const Vec4 sphere = RecordCenter(record);
    const agl::AglFrustumSide side = agl::FrustumTestSphere(frustum, sphere);
    if (side == agl::AglFrustumSide::Outside)
        return false;
    if (side == agl::AglFrustumSide::Inside)
        return true;
    const Vec3 center = { sphere.x, sphere.y, sphere.z, 0.0f };
    return agl::FrustumIntersectsBox(frustum, center, record.halfExtents, record.world);
}

// The tests both walks start with: not a dynamic object (those are drawn
// from the dynamic list), in a visible region, visible with a definition
// and within its draw distance.
bool RecordPassesCheapTests(const ApeVisibilityContext& context, const ApeVisRecord& record,
                            float zoomSq)
{
    if (record.flags & kVisRecord_Dynamic)
        return false;
    if (record.regionMask != 0 && !(record.regionMask & context.visibleRegions))
        return false;
    const Vec3& camera = context.cameraFrame.translation;
    const float dx = camera.x - record.world.translation.x;
    const float dy = camera.y - record.world.translation.y;
    const float dz = camera.z - record.world.translation.z;
    const bool inRange = (dx * dx + dy * dy + dz * dz) * zoomSq < record.drawDistSq;
    return (record.flags & (kVisRecord_Visible | kVisRecord_HasDef)) == (kVisRecord_Visible | kVisRecord_HasDef)
           && inRange;
}

// LOD and fades: the first LOD whose switch distance lies beyond the
// record's (zoomed) distance, the near fade towards the camera and the
// fade over the last fade range before the farthest LOD distance. The
// result is the record's opacity scaled by both; false when no LOD covers
// the distance or the draw would be (almost) transparent.
bool SelectLodAndFade(const ApeVisibilityContext& context, const ApeVisRecord& record,
                      uint8_t& lod, uint8_t& alpha)
{
    alpha = record.byteA8;
    lod = 0xFF;
    const Vec3& camera = context.cameraFrame.translation;
    const float dx = record.world.translation.x - camera.x;
    const float dy = record.world.translation.y - camera.y;
    const float dz = record.world.translation.z - camera.z;
    const float distance = (std::sqrt(dx * dx + dy * dy + dz * dz) - record.bounds.w) * context.zoom;

    uint8_t level = 0;
    while (level < record.lodCount && !(record.lodDist[level] > distance))
        ++level;
    if (level >= record.lodCount)
        return false;
    lod = level;

    const float fadeRange = float(record.nearFadeRange) * kFadeRangeScale;
    if (fadeRange > kMinFadeRange) {
        if (record.nearFadeDist > 0.0f && distance < record.nearFadeDist) {
            const float minAlpha = float(record.minNearFadeAlpha) / 65535.0f;
            const float fade = std::max(minAlpha, std::min(1.0f - (record.nearFadeDist - distance) / fadeRange, 1.0f));
            if (fade <= kMinFadeAlpha)
                return false;
            alpha = uint8_t(int(float(alpha) * fade));
        }
        const float farEnd = record.lodDist[record.lodCount - 1];
        if (distance > farEnd - fadeRange) {
            const float fade = (farEnd - distance) / fadeRange;
            if (fade <= kMinFadeAlpha)
                return false;
            alpha = uint8_t(int(float(alpha) * std::min(fade, 1.0f)));
        }
    }
    return alpha != 0;
}

// The whole record walk shared by geometry and emitters; geometry draws
// that end up visible are also offered to the context's projectors.
void WalkRecords(const ApeVisibilityContext& context, const ApeVisRecord* records, size_t count,
                 std::vector<ApeVisibleDraw>& out, bool geometry)
{
    const float zoomSq = context.zoom * context.zoom;
    out.clear();
    out.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const ApeVisRecord& record = records[i];
        if (!RecordPassesCheapTests(context, record, zoomSq))
            continue;
        if (!RecordInFrustum(context.frustum, record))
            continue;
        if (!s_occluders.empty() && IsOccluded(record))
            continue;
        uint8_t lod = 0;
        uint8_t alpha = 0;
        if (!SelectLodAndFade(context, record, lod, alpha))
            continue;

        ApeVisibleDraw draw;
        draw.obj = record.owner;
        draw.record = &record;
        draw.lod = lod;
        draw.alpha = alpha;
        if (geometry) {
            draw.lightMode = kVisibleDraw_HasDef;
            if (record.lightLink)
                draw.lightMode |= kVisibleDraw_HasLightLink;
            if (record.flags & kVisRecord_Skeleton)
                draw.lightMode |= kVisibleDraw_Skeleton;
        }
        out.push_back(draw);

        // Skinned geometry receives no projections.
        if (!geometry || (record.flags & kVisRecord_Skeleton))
            continue;
        const ApeVisibleDraw* entry = &out.back();
        for (ApeProjectorFrame* projector : context.projectors) {
            if (projector->receivers.size() >= kMaxProjectorReceivers)
                continue;
            if (RecordInFrustum(projector->frustum, record))
                projector->receivers.push_back(entry);
        }
    }
}

// Draw records of each kind: geometry from the front of the table,
// emitters from the record after the next free one to the end.
void GeometryRecords(const ApeVisRecord*& records, size_t& count)
{
    ApeVisTable& table = GetVisTable();
    records = table.records.data();
    count = std::min<size_t>(table.geomCount, table.records.size());
}

void EmitterRecords(const ApeVisRecord*& records, size_t& count)
{
    ApeVisTable& table = GetVisTable();
    const size_t first = size_t(table.emitterNext) + 1;
    if (table.emitterNext == 0xFFFF || first >= table.records.size()) {
        records = nullptr;
        count = 0;
        return;
    }
    records = &table.records[first];
    count = table.records.size() - first;
}

// Applies one occluder volume: wholly inside means hidden.
bool InsideOccluder(const ApeOccluderVolume& volume, const ApeVisRecord& record)
{
    const Vec4 sphere = RecordCenter(record);
    float distance[5];
    bool sphereInside = true;
    bool sphereTouches = true;
    for (int p = 0; p < 5; ++p) {
        const Vec4& plane = volume.planes[p];
        distance[p] = plane.x * sphere.x + plane.y * sphere.y + plane.z * sphere.z + plane.w;
        if (!(distance[p] - sphere.w > 0.0f))
            sphereInside = false;
        if (!(distance[p] + sphere.w > 0.0f))
            sphereTouches = false;
    }
    if (sphereInside)
        return true;
    if (!sphereTouches)
        return false;
    // The box: its extent along each plane normal.
    const Matrix34& m = record.world;
    for (int p = 0; p < 5; ++p) {
        const Vec4& n = volume.planes[p];
        const float extent = std::fabs(n.x * m.xAxis.x + n.y * m.xAxis.y + n.z * m.xAxis.z) * record.halfExtents[0]
                             + std::fabs(n.x * m.yAxis.x + n.y * m.yAxis.y + n.z * m.yAxis.z) * record.halfExtents[1]
                             + std::fabs(n.x * m.zAxis.x + n.y * m.zAxis.y + n.z * m.zAxis.z) * record.halfExtents[2];
        if (!(distance[p] - extent > 0.0f))
            return false;
    }
    return true;
}

// A world-to-clip transform from a camera's view matrix and a projection.
Matrix44 ViewTimesProjection(const Matrix34& view, const Matrix44& projection)
{
    const Matrix44 view44 = {{
        {view.xAxis.x, view.xAxis.y, view.xAxis.z, 0.0f},
        {view.yAxis.x, view.yAxis.y, view.yAxis.z, 0.0f},
        {view.zAxis.x, view.zAxis.y, view.zAxis.z, 0.0f},
        {view.translation.x, view.translation.y, view.translation.z, 1.0f},
    }};
    Matrix44 out;
    Matrix44Mul(out, view44, projection);
    return out;
}

Vec4 PlaneThrough(const Vec3& normal, const Vec3& point)
{
    return {normal.x, normal.y, normal.z, -(normal.x * point.x + normal.y * point.y + normal.z * point.z)};
}

// Unit normal of (a x b), times 'sign'.
Vec3 UnitCross(const Vec3& a, const Vec3& b, float sign)
{
    Vec3 n = {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
    const float scale = sign / std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    n.x *= scale;
    n.y *= scale;
    n.z *= scale;
    return n;
}

// Bit 0 of an ApeQuad's flags: the quad hides what lies behind it.
constexpr uint16_t kQuadFlag_Occluder = 0x1;

// @func 0x005792F0 BuildOccluderVolumes
// Picks the occluder quads nearest the camera (at most kMaxOccluders) that
// are on screen and turns each into a volume: the quad's plane and the
// four planes through the camera and its edges, all facing away from the
// camera. For a planar reflection view (oblique near plane) the quads
// between the camera and the mirror are skipped: the reflection clips them
// away, so they hide nothing. Candidates are ranked by the squared
// distance from the camera to the quad's centre.
void BuildOccluderVolumes(const Matrix34& camera, const ApeQuadList& quads, std::vector<ApeOccluderVolume>& out)
{
    out.clear();
    g_worldCounter3000 = 0;
    g_worldCounter44B0 = 0;
    const agl::AglRenderTarget* view = agl::GetRenderingView();
    if (!view)
        return;

    const Vec3& eye = camera.translation;
    // The camera looks down -z: the near plane faces forward.
    const Vec3 forward = {-camera.zAxis.x, -camera.zAxis.y, -camera.zAxis.z, 0.0f};
    const Vec3 nearPoint = {eye.x + forward.x * view->zNear, eye.y + forward.y * view->zNear,
                            eye.z + forward.z * view->zNear, 0.0f};
    const Vec4 nearPlane = PlaneThrough(forward, nearPoint);

    // An oblique view is tested against the plain perspective frustum.
    const bool reflection = view->projectionType == agl::kAglProjection_Oblique;
    Matrix44 viewProj;
    agl::AglFrustum frustum;
    if (reflection) {
        Matrix44 projection;
        MatrixPerspectiveFov(view->fov, view->aspect, view->zNear, view->zFar, projection);
        viewProj = ViewTimesProjection(view->view, projection);
        agl::FrustumFromMatrix(&frustum, viewProj);
    } else {
        viewProj = view->screenMatrix;
        frustum = view->frustum;
    }
    // The part of the frustum on the camera's side of the view's own near
    // plane (the mirror plane of a reflection).
    const Vec4& viewNear = view->frustum.planes[4];
    const Vec4 behindNear = {-viewNear.x, -viewNear.y, -viewNear.z, -viewNear.w};
    ApeClipVolume clipped;
    BuildClipVolume(clipped, frustum.planes[0], frustum.planes[1], frustum.planes[2], frustum.planes[3], nearPlane,
                    behindNear);

    // The nearest candidates, sorted by distance (0x01192E00).
    struct Candidate {
        const ApeQuad* quad;
        float distanceSq;
    };
    std::vector<Candidate> candidates;
    candidates.reserve(kMaxOccluders);
    for (uint16_t i = 0; i < quads.count; ++i) {
        const ApeQuad& quad = quads.quads[i];
        if (!(quad.flags & kQuadFlag_Occluder))
            continue;
        const Vec3* c = quad.corners;
        const float cx = eye.x - (c[0].x + c[1].x + c[2].x + c[3].x) * 0.25f;
        const float cy = eye.y - (c[0].y + c[1].y + c[2].y + c[3].y) * 0.25f;
        const float cz = eye.z - (c[0].z + c[1].z + c[2].z + c[3].z) * 0.25f;
        const float distanceSq = cx * cx + cy * cy + cz * cz;
        if (candidates.size() == kMaxOccluders && distanceSq > candidates.back().distanceSq)
            continue;
        if (reflection && QuadIntersectsClipVolume(clipped, quad.corners))
            continue;
        if (!QuadInView(quad.corners, nearPlane, viewProj, frustum.planes))
            continue;
        const auto at = std::lower_bound(candidates.begin(), candidates.end(), distanceSq,
                                         [](const Candidate& entry, float d) { return entry.distanceSq < d; });
        if (at - candidates.begin() >= static_cast<std::ptrdiff_t>(kMaxOccluders))
            continue;
        if (candidates.size() == kMaxOccluders)
            candidates.pop_back();
        candidates.insert(at, Candidate{&quad, distanceSq});
    }
    g_worldCounter3000 = static_cast<uint16_t>(candidates.size());

    for (const Candidate& candidate : candidates) {
        const Vec3* c = candidate.quad->corners;
        ApeOccluderVolume volume;
        const Vec3 e1 = {c[1].x - c[0].x, c[1].y - c[0].y, c[1].z - c[0].z, 0.0f};
        const Vec3 e2 = {c[2].x - c[0].x, c[2].y - c[0].y, c[2].z - c[0].z, 0.0f};
        const Vec3 normal = UnitCross(e1, e2, 1.0f);
        const float facing = (eye.x - c[0].x) * normal.x + (eye.y - c[0].y) * normal.y + (eye.z - c[0].z) * normal.z;
        // Flip so that the inside is the side away from the camera.
        const float sign = facing > 0.0f ? -1.0f : 1.0f;
        volume.planes[0] = PlaneThrough({normal.x * sign, normal.y * sign, normal.z * sign, 0.0f}, c[0]);
        for (int edge = 0; edge < 4; ++edge) {
            const Vec3& a = c[edge];
            const Vec3& b = c[(edge + 1) & 3];
            const Vec3 along = {b.x - a.x, b.y - a.y, b.z - a.z, 0.0f};
            const Vec3 toEye = {eye.x - a.x, eye.y - a.y, eye.z - a.z, 0.0f};
            volume.planes[1 + edge] = PlaneThrough(UnitCross(along, toEye, sign), a);
        }
        out.push_back(volume);
    }
    g_worldCounter44B0 = static_cast<uint16_t>(out.size());
}

// Region mask the god rays of the main view are limited to (0x01194554,
// 0: everywhere) and a callback run before the emitter draws (0x01194558
// with its argument at 0x0119455C). NOTE: nothing in the game installs one.
uint32_t s_godRayRegions = 0;
void (*s_preEmitterCallback)(void*) = nullptr;
void* s_preEmitterArg = nullptr;

// Transforms that follow the camera (0x01193090, count 0x01193094: 0x50
// byte entries with a matrix at +0x10). NOTE: the producer is not known.
std::vector<Matrix34> s_cameraAttached;

// The last render frame the scene's per-view draw ran in (0x00F889F8).
uint32_t s_lastDrawFrame = 0xFFFFFFFFu;

// Whether the level scene's last walks went to the SPU jobs (0x01192780
// geometry, 0x01192781 emitters). The PC never uses jobs.
bool s_geometryJobsUsed = false;
bool s_emitterJobsUsed = false;

} // namespace

void SetGodRayRegions(uint32_t regionMask)
{
    s_godRayRegions = regionMask;
}

ApeVisibilityContext& GetGeometryVisibilityContext()
{
    return s_geometryContext;
}

ApeVisibilityContext& GetEmitterVisibilityContext()
{
    return s_emitterContext;
}

std::vector<ApeVisibleDraw>& GetVisibleEmitterList()
{
    static std::vector<ApeVisibleDraw> s_list;   // 0x01183100
    return s_list;
}

std::vector<ApeOccluderVolume>& GetOccluderVolumes()
{
    return s_occluders;
}

ApeLevelCullBoxes& GetLevelCullBoxes()
{
    return s_levelCullBoxes;
}

bool IsOccluded(const ApeVisRecord& record)
{
    for (const ApeOccluderVolume& volume : s_occluders) {
        if (InsideOccluder(volume, record))
            return true;
    }
    return false;
}

// @func 0x005894F8 ApeScene::BuildVisibilityContext
// For the main view the decal projectors of the frame (those after the
// light projectors) get their frustum and an empty receiver list.
void BuildGeometryVisibilityContext()
{
    ApeVisibilityContext& context = s_geometryContext;
    FillViewPart(context);
    GetVisibleDrawList().clear();
    context.projectors.clear();

    const agl::AglRenderTarget* view = agl::GetRenderingView();
    if (!view || !(view->field_100 & 2) || !view->mainView)
        return;
    std::vector<ApeProjectorFrame>& frames = GetProjectorFrames();
    for (size_t i = LightProjectorCount(); i < frames.size(); ++i) {
        ApeProjectorFrame& frame = frames[i];
        frame.receivers.clear();
        frame.receivers.reserve(kMaxProjectorReceivers);
        BuildProjectorFrustum(frame.projector, frame.frustum);
        context.projectors.push_back(&frame);
    }
}

// @func 0x0058B128 BuildEmitterVisibilityContext
void BuildEmitterVisibilityContext()
{
    ApeVisibilityContext& context = s_emitterContext;
    FillViewPart(context);
    GetVisibleEmitterList().clear();
    context.projectors.clear();
}

void CullGeometryRecords()
{
    const ApeVisRecord* records = nullptr;
    size_t count = 0;
    GeometryRecords(records, count);
    WalkRecords(s_geometryContext, records, count, GetVisibleDrawList(), true);
}

void CullEmitterRecords()
{
    BuildEmitterVisibilityContext();
    const ApeVisRecord* records = nullptr;
    size_t count = 0;
    EmitterRecords(records, count);
    WalkRecords(s_emitterContext, records, count, GetVisibleEmitterList(), false);
}

// @func 0x0058C8D8 ApeScene::UpdateEmitterLights
void UpdateVisibleEmitterLights()
{
    for (const ApeVisibleDraw& draw : GetVisibleEmitterList()) {
        if (!draw.obj)
            continue;
        switch (draw.lightMode & 3) {
        case kVisibleLights_LocalOnly:
            FillLocalLightData(*draw.obj);
            break;
        case kVisibleLights_None:
            break;
        default:
            UpdateObjectLightLink(draw.obj);
            break;
        }
    }
}

// @func 0x00598A24 PrepareOccluders
// NOTE: the console then regroups the volumes four at a time into
// transposed blocks for its vector tests; the PC tests them one by one.
void PrepareOccluders()
{
    const agl::AglRenderTarget* view = agl::GetRenderingView();
    if (!view) {
        s_occluders.clear();
        return;
    }
    BuildOccluderVolumes(view->camera, g_quads, s_occluders);
    if (s_occluders.size() > kMaxOccluders)
        s_occluders.resize(kMaxOccluders);
}

// @func 0x005843C0 SelectLevelCullBoxes
// Boxes are ranked by the squared distance from the camera to the box
// surface; only those within range and touching the view frustum count.
// The chosen ones are stored as their half sizes and the world-to-box
// transform (rotation transposed, translation brought into box space).
void SelectLevelCullBoxes(ApeLevelCullBoxes& list, const agl::AglRenderTarget& view)
{
    list.volumes.count = 0;
    const size_t limit = std::min<size_t>(list.boxes.size(), 2);
    if (limit == 0)
        return;
    const float rangeSq = list.range * list.range;
    const Vec3& camera = view.camera.translation;

    struct Candidate {
        const ApeWorldCullBox* box;
        float distanceSq;
    };
    Candidate best[2] = {};
    size_t found = 0;
    for (const ApeWorldCullBox& box : list.boxes) {
        const Matrix34& m = box.boxToWorld;
        const float d[3] = { camera.x - m.translation.x, camera.y - m.translation.y, camera.z - m.translation.z };
        const Vec3* axes[3] = { &m.xAxis, &m.yAxis, &m.zAxis };
        float distanceSq = 0.0f;
        for (int a = 0; a < 3; ++a) {
            const float along = axes[a]->x * d[0] + axes[a]->y * d[1] + axes[a]->z * d[2];
            const float half = box.halfExtents[a];
            if (along < -half)
                distanceSq += (along + half) * (along + half);
            else if (along > half)
                distanceSq += (along - half) * (along - half);
        }
        if (distanceSq > rangeSq)
            continue;
        if (found == limit && distanceSq > best[limit - 1].distanceSq)
            continue;
        const Vec3 center = m.translation;
        if (!agl::FrustumIntersectsBox(view.frustum, center, box.halfExtents, m))
            continue;
        // Insertion into the sorted short list.
        size_t slot = found < limit ? found : limit - 1;
        while (slot > 0 && best[slot - 1].distanceSq > distanceSq) {
            best[slot] = best[slot - 1];
            --slot;
        }
        best[slot] = { &box, distanceSq };
        if (found < limit)
            ++found;
    }

    list.selected.resize(found);
    for (size_t i = 0; i < found; ++i) {
        const ApeWorldCullBox& box = *best[i].box;
        agl::AglParticleCullBox& out = list.selected[i];
        std::copy(box.halfExtents, box.halfExtents + 4, out.halfExtents);
        Matrix34InverseRigid(out.worldToBox, box.boxToWorld);
    }
    list.volumes.boxes = list.selected.data();
    list.volumes.count = uint16_t(found);
}

// --- the scene's per-view draw ----------------------------------------------------

// @func 0x00598B3C ApeScene::DrawView
// Once per render frame while a scene exists: regions, occluders, particle
// cull boxes and god ray regions are brought up to date for the view, then
// the geometry and emitter walks run, the visible emitters are submitted
// and the visible geometry is lit and drawn.
void ApeScene::DrawView()
{
    if (GetSceneCount() == 0)
        return;
    const uint32_t frame = agl::GetFrame();
    if (s_lastDrawFrame == frame)
        return;
    s_lastDrawFrame = frame;

    agl::AglRenderTarget* view = agl::GetRenderingView();
    if (!view)
        return;
    PrepareOccluders();
    SelectLevelCullBoxes(s_levelCullBoxes, *view);
    if (g_regionSet)
        g_regionSet->UpdateVisibleMask(view->camera.translation);

    // The main view's god rays only run inside their regions.
    if (view->postProc) {
        auto* godRays = static_cast<agl::AglGodRaysBase*>(
            view->postProc->effects[agl::AglPostProcChain::kGodRays]);
        if (godRays && godRays->IsActive()) {
            const uint32_t visible = g_regionSet ? g_regionSet->visibleMask : 0xFFFFFFFFu;
            const bool inRegion = s_godRayRegions == 0 || (s_godRayRegions & visible) != 0;
            godRays->flags14 = uint8_t((godRays->flags14 & ~0x40) | (inRegion ? 0x40 : 0));
        }
    }

    UpdateLightLinks();
    CullEmitters();
    CullGeometry();
    WaitForEmitterJobs();
    UpdateEmitterLights();

    for (const ApeVisibleDraw& draw : GetVisibleEmitterList()) {
        if (draw.obj)
            SubmitEmitterInstance(static_cast<ApeEmitterInstance*>(draw.obj));
    }
    for (Matrix34& transform : s_cameraAttached)
        Matrix34PreMultiply(transform, view->camera);

    if (s_preEmitterCallback)
        s_preEmitterCallback(s_preEmitterArg);
    WaitForGeometryJobs();
    UpdateGeometryLights();
    DrawVisibleGeometry();
}

void ApeScene::BuildVisibilityContext()
{
    BuildGeometryVisibilityContext();
}

// @func 0x00589BC8 ApeScene::CullGeometry
void ApeScene::CullGeometry()
{
    BuildVisibilityContext();
    CullGeometryRecords();
}

// @func 0x0058B4B8 ApeScene::CullEmitters
void ApeScene::CullEmitters()
{
    CullEmitterRecords();
}

void ApeScene::UpdateEmitterLights()
{
    UpdateVisibleEmitterLights();
}

void ApeScene::DrawVisibleGeometry()
{
    DrawVisibleObjects();
}

void ApeScene::UpdateGeometryLights()
{
    UpdateVisibleObjectLights();
}

// --- level scene ------------------------------------------------------------------

namespace {

// Context block of a level scene cull job: the scene and which record list
// it walks.
struct LevelCullJobContext {
    ApeLevelScene* scene;
    bool emitters;
};

void LevelCullKernel(const JobDescriptor& job)
{
    const ArrayJobArgs args = GetArrayJobArgs(job);
    const auto& context = *static_cast<const LevelCullJobContext*>(args.context);
    if (context.emitters)
        context.scene->ApeScene::CullEmitters();
    else
        context.scene->ApeScene::CullGeometry();
}

// Cull jobs that have not finished yet.
std::atomic<uint32_t> s_geometryJobsRunning{0};   // 0x0117E200
std::atomic<uint32_t> s_emitterJobsRunning{0};    // 0x0118BF80

void WaitForJobs(const std::atomic<uint32_t>& running)
{
    while (running.load() != 0)
        plat::SleepUsec(300);
}

// Runs one cull job over the whole record list of 'scene'.
void RunLevelCullJob(ApeLevelScene* scene, bool emitters)
{
    static const bool registered = (RegisterJobKernel(JobProgram::VisibilityCull, LevelCullKernel), true);
    (void)registered;
    static const uint32_t kNoElements = 0;
    const LevelCullJobContext context{ scene, emitters };
    StartVisibilityCullJob(ArrayJobArgs{ nullptr, &kNoElements, &kNoElements, &context },
                           emitters ? &s_emitterJobsRunning : &s_geometryJobsRunning);
}

} // namespace

// @func 0x00599804 ApeLevelScene::WaitForGeometryJobs
void ApeLevelScene::WaitForGeometryJobs()
{
    WaitForJobs(s_geometryJobsRunning);
}

// @func 0x00599FA8 ApeLevelScene::WaitForEmitterJobs
void ApeLevelScene::WaitForEmitterJobs()
{
    WaitForJobs(s_emitterJobsRunning);
}

// @func 0x00599154 ApeLevelScene::BuildVisibilityContext
// The console also packs the view's frustum, inverse camera matrices and the
// occluders into the SPU walk's input block (render stack) here; the PC walk
// reads them from the context, so the base version is all that is needed.
void ApeLevelScene::BuildVisibilityContext()
{
    ApeScene::BuildVisibilityContext();
}

// @func 0x00599864 ApeLevelScene::DrawVisibleGeometry
// After a job walk the console also starts a level draw job over the job lists,
// queues the outlines those found and hands the first bucket to an SPU sort
// (0x0051A6D4); here the walk always fills the visible list, which the base draw
// covers. The queued emitters are built by jobs from here on.
void ApeLevelScene::DrawVisibleGeometry()
{
    ApeScene::DrawVisibleGeometry();
    agl::StartEmitterJobs();
}

// @func 0x005996BC ApeLevelScene::CullGeometry
// The console hands the walk to SPU jobs (128 to 512 records each) when
// jobs are enabled (0x00F88944) and there are at least 512 geometry
// records, and runs the base walk otherwise. The PC runs the base walk as
// one CPU job; the per-record job lists are not used (s_geometryJobsUsed).
void ApeLevelScene::CullGeometry()
{
    s_geometryJobsUsed = false;
    RunLevelCullJob(this, false);
}

// @func 0x00599E40 ApeLevelScene::CullEmitters
// Jobs from 64 emitter records on; the PC runs the base walk as one job.
void ApeLevelScene::CullEmitters()
{
    s_emitterJobsUsed = false;
    RunLevelCullJob(this, true);
}

// @func 0x00599D14 ApeLevelScene::UpdateGeometryLights
// After a job walk the console refreshes the lights of the objects the
// jobs listed; otherwise those of the visible list.
void ApeLevelScene::UpdateGeometryLights()
{
    ApeScene::UpdateGeometryLights();
}

// @func 0x0059A008 ApeLevelScene::UpdateEmitterLights
void ApeLevelScene::UpdateEmitterLights()
{
    ApeScene::UpdateEmitterLights();
}

// @func 0x0059AD20 ApeLevelScene::DrawView
// The base draw, then the shadow casters: unless the cascades were already
// drawn this frame (or the gather uses an instance list), the casters are
// looked for among all geometry draw records (the console uses the SPU
// walk's shorter list, at most 0x00F88940 records, after a job walk), and
// the base caster update (the level scene's own slot is empty) runs for
// the view. Main views then build the decal draws of the frame's decal
// projectors (0x01195870 of them, render thread input of
// 0x0057328C).
void ApeLevelScene::DrawView()
{
    ApeScene::DrawView();

    WorldShadowState& shadows = GetWorldShadowState();
    agl::AglRenderTarget* view = agl::GetRenderingView();
    if (shadows.settings) {
        const bool rendered = (shadows.settings->flags & agl::AglShadowSettings::kFlag_Rendered) != 0;
        if (!shadows.useObjectList && !rendered) {
            ApeVisTable& table = GetVisTable();
            shadows.records = table.records.data();
            shadows.count = std::min<uint32_t>(table.geomCount, uint32_t(table.records.size()));
        }
        if (view)
            ApeScene::UpdateShadowCasters(view);
    }
    // Views marked for it have the frame antialiased (the pass itself runs
    // when the frame is finished, see agl::ApplyMlaaToDisplayBuffer).
    if (view && view->postAntialias)
        agl::RequestFrameMlaa();

    std::vector<ApeDecalDraw>& draws = GetDecalDraws();
    draws.clear();
    if (!view || !WorldDebugDrawReady())
        return;
    if (!(view->field_100 & 2) || !view->mainView)
        return;
    if (DecalProjectorCount() == 0)
        return;
    std::vector<ApeProjectorFrame>& frames = GetProjectorFrames();
    draws.reserve(DecalProjectorCount());
    for (size_t i = LightProjectorCount(); i < frames.size(); ++i) {
        ApeDecalDraw draw;
        if (BuildDecalDraw(frames[i], draw))
            draws.push_back(std::move(draw));
    }
}

} // namespace ape::world
