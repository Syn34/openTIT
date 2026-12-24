// openTIT - The world's shadow casters (see ApeShadowCasters.h).
#include "ape/sys/ApeJobs.h"
#include "ape/world/ApeShadowCasters.h"

#include "agl/AglRenderTarget.h"
#include "agl/AglRenderThread.h"
#include "agl/AglShadowMap.h"
#include "agl/AglState.h"
#include "agl/AglStencilShadow.h"
#include "agl/gpu/CommandList.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeRegions.h"
#include "ape/world/ApeScene.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeVisTable.h"

#include <algorithm>
#include <cmath>

namespace ape::world {

namespace {

WorldShadowState s_shadowState;
uint32_t s_shadowRecordLimit = 0x100;

// Casters fade out over the last units before their shadow distance.
constexpr float kCasterFadeLength = 5.0f;
// Objects at most this opaque (ApeObj::m_opacity) cast no shadow.
constexpr uint8_t kMinCasterOpacity = 0x80;

// The draw record of an instance, or null when it has none.
const ApeVisRecord* RecordOf(const ApeRenderObj* obj)
{
    if (!obj || obj->m_visSlot == 0xFFFF)
        return nullptr;
    ApeVisTable& table = GetVisTable();
    return obj->m_visSlot < table.records.size() ? &table.records[obj->m_visSlot] : nullptr;
}

} // namespace

WorldShadowState& GetWorldShadowState()
{
    return s_shadowState;
}

uint32_t GetShadowRecordLimit()
{
    return s_shadowRecordLimit;
}

void SetShadowRecordLimit(uint32_t limit)
{
    s_shadowRecordLimit = limit;
}

// @func 0x0058D920 ApeScene::BeginShadowCasterJob
// The view values come from the view the casters are gathered for; the
// visible regions are worked out from its camera position. Every cascade
// of the group starts a new caster list.
// NOTE: the console job record keeps one pair of list pointers per cascade
// at +0x110 + 4 * i and +0x114 + 4 * i, so with more than one cascade per
// job the second cascade's end pointer overwrites the first one's cursor
// pointer. Only the base scene (which the game does not draw shadows with)
// builds such jobs; the level scene asks for one cascade at a time.
ApeShadowCasterJob BuildShadowCasterJob(uint32_t cascadesPerJob, uint32_t jobIndex)
{
    const WorldShadowState& state = s_shadowState;
    ApeShadowCasterJob job;
    const uint32_t first = cascadesPerJob * jobIndex;
    const uint32_t end = std::min<uint32_t>(first + cascadesPerJob, state.cascadeCount);

    if (const agl::AglRenderTarget* view = state.view) {
        job.cameraPosition = view->camera.translation;
        job.cameraBack = view->camera.zAxis;
        job.zoom = view->GetZoom();
    }
    job.visibleRegions = 0xFFFFFFFFu;
    if (g_regionSet) {
        g_regionSet->UpdateVisibleMask(job.cameraPosition);
        job.visibleRegions = g_regionSet->visibleMask;
    }

    for (uint32_t i = first; i < end && state.settings; ++i) {
        agl::AglShadowMap* cascade = state.settings->cascades[i];
        cascade->casterRecords.clear();
        job.cascades.push_back(cascade);
    }
    return job;
}

ApeShadowCasterJob ApeScene::BeginShadowCasterJob(uint32_t cascadesPerJob, uint32_t jobIndex)
{
    return BuildShadowCasterJob(cascadesPerJob, jobIndex);
}

// @func 0x0058D448 BeginWorldShadowCasterState
// The cascade pass state (agl BeginShadowCasterState, inlined on the
// console) with the depth offset of the world's shadow settings.
void BeginWorldShadowCasterState()
{
    if (s_shadowState.settings)
        agl::BeginShadowCasterState(*s_shadowState.settings);
}

// @func 0x0058D6E0 ApeScene::RenderShadowCascades
// Every cascade of the world's shadow settings is drawn into its viewport
// of the shared depth target; afterwards the settings count as rendered
// for this frame.
// Each cascade draws its caster records with the world's caster draw
// (AglShadowMapBase::DrawCasterRecords, 0x0058D088).
void ApeScene::RenderShadowCascades()
{
    WorldShadowState& state = s_shadowState;
    agl::AglShadowSettings* settings = state.settings;
    agl::StartView(state.target);
    BeginWorldShadowCasterState();
    agl::gpu::CommandList& cmd = agl::Cmd();
    for (uint16_t i = 0; i < state.cascadeCount && settings; ++i) {
        agl::AglShadowMap* cascade = settings->cascades[i];
        if (!cascade)
            continue;
        const uint16_t* vp = cascade->viewport;
        const float scale[4] = { float(vp[2]) * 0.5f, float(vp[3]) * -0.5f, 1.0f, 0.0f };
        const float offset[4] = { float(vp[0]) + scale[0], float(vp[1]) + float(vp[3]) * 0.5f, 0.0f, 0.0f };
        cmd.SetViewport(vp[0], vp[1], vp[2], vp[3], 0.0f, 1.0f, scale, offset);
        cmd.SetScissor(vp[0], vp[1], vp[2], vp[3]);
        cascade->DrawCasterRecords();
    }
    agl::EndShadowCasterState();
    agl::InvalidateRenderState();
    agl::FinishView(state.target, nullptr);
    if (settings)
        settings->flags |= agl::AglShadowSettings::kFlag_Rendered;
}

// @func 0x0058C9B0 AddShadowCaster
// A record casts when it is a visible, defined, static instance with a
// shadow mesh, opaque enough, in a region visible from the camera, and
// nearer than both its draw distance and its shadow distance. It goes to
// every cascade whose light frustum holds its bounding sphere, or (when the
// sphere crosses a plane) its oriented box.
void AddShadowCaster(const ApeVisRecord* record, const ApeShadowCasterJob& job)
{
    if (!record)
        return;
    const uint16_t flags = record->flags;
    if ((flags & kVisRecord_Dynamic) || !(flags & kVisRecord_Shadow) || !record->shadowMesh)
        return;
    if (record->regionMask != 0 && !(record->regionMask & job.visibleRegions))
        return;
    if ((flags & (kVisRecord_Visible | kVisRecord_HasDef)) != (kVisRecord_Visible | kVisRecord_HasDef) ||
        record->opacity <= kMinCasterOpacity)
        return;

    // Distance of the sphere's near side along the view direction.
    const Vec4& sphere = record->bounds;
    const Vec3& eye = job.cameraPosition;
    const float along = job.cameraBack.x * (sphere.x - eye.x) + job.cameraBack.y * (sphere.y - eye.y) +
                        job.cameraBack.z * (sphere.z - eye.z);
    const float depth = (-along - sphere.w) * job.zoom;
    const float maxDistance = std::min(std::sqrt(record->drawDistSq), record->shadowZCullDist);
    if (depth > maxDistance)
        return;
    const float fade = std::clamp((maxDistance - depth) / kCasterFadeLength, 0.0f, 1.0f);

    ApeRenderObj* owner = record->owner;
    const ApeDef* def = owner ? owner->GetDef() : nullptr;
    if (!owner || !def)
        return;
    agl::AglShadowCasterRecord caster;
    caster.world = &owner->m_world;
    caster.localBounds = &def->GetBounds();
    caster.mesh = reinterpret_cast<const agl::AglTopology*>(record->shadowMesh);
    caster.fade = fade;
    caster.opacity = record->opacity;
    if (const ApeSkeleton* skeleton = owner->GetSkeleton()) {
        caster.bones = skeleton->skin;
        caster.boneCount = skeleton->numBones;
    }

    const Vec3 center = { sphere.x, sphere.y, sphere.z, 0.0f };
    for (agl::AglShadowMap* cascade : job.cascades) {
        const agl::AglFrustum& frustum = cascade->lightFrustum;
        const agl::AglFrustumSide side = agl::FrustumTestSphere(frustum, sphere);
        if (side == agl::AglFrustumSide::Outside)
            continue;
        if (side == agl::AglFrustumSide::Crossing &&
            !agl::FrustumIntersectsBox(frustum, center, record->halfExtents, owner->m_world))
            continue;
        cascade->AddCaster(caster);
    }
}

// @func 0x0058CD44 ApeScene::GatherShadowCasters (instances)
void ApeScene::GatherShadowCasters(ApeRenderObj* const* objects, uint32_t count)
{
    const ApeShadowCasterJob job = BeginShadowCasterJob(s_shadowState.cascadeCount, 0);
    for (uint32_t i = 0; i < count; ++i)
        AddShadowCaster(RecordOf(objects[i]), job);
}

// @func 0x0058CE24 ApeScene::GatherShadowCasters (records)
void ApeScene::GatherShadowCasters(const ApeVisRecord* records, uint32_t count)
{
    const ApeShadowCasterJob job = BeginShadowCasterJob(s_shadowState.cascadeCount, 0);
    for (uint32_t i = 0; i < count; ++i)
        AddShadowCaster(&records[i], job);
}

// @func 0x00598E60 ApeScene::UpdateShadowCasters
// Runs once per render frame, for main views (render target field_100 bit
// 0) while the shadow settings are the active render hook: the cascades are
// fitted to the view, then (unless the shadow debug view is on) the casters
// are gathered from the records or instances the level scene's draw chose.
void ApeScene::UpdateShadowCasters(agl::AglRenderTarget* view)
{
    WorldShadowState& state = s_shadowState;
    state.view = view;
    agl::AglShadowSettings* settings = state.settings;
    if (!settings || state.cascadeCount == 0 || !agl::IsRenderHookEnabled())
        return;
    if (!view || !(view->field_100 & 1))
        return;
    const uint32_t frame = agl::GetFrame();
    if (state.frame == frame)
        return;
    state.frame = frame;

    if (state.count != 0)
        settings->PrepareView(*view, &state.worldBounds.min);
    if (settings->flags & agl::AglShadowSettings::kFlag_DebugView)
        return;
    if (state.count == 0)
        return;
    if (state.useObjectList)
        GatherShadowCasters(state.objects, state.count);
    else
        GatherShadowCasters(state.records, state.count);
}

// @func 0x0059A49C ApeLevelScene::GatherShadowCasters (instances)
// The instances' draw records are copied into one block (the SPU jobs read
// them from there), which then goes through the record version.
void ApeLevelScene::GatherShadowCasters(ApeRenderObj* const* objects, uint32_t count)
{
    std::vector<ApeVisRecord> records;
    records.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        if (const ApeVisRecord* record = RecordOf(objects[i]))
            records.push_back(*record);
    }
    GatherShadowCasters(records.data(), uint32_t(records.size()));
}

// @func 0x0059A6DC ApeLevelScene::GatherShadowCasters (records)
// One caster test per cascade. NOTE: the console clears the settings' job
// counter and splits each cascade's records into SPU jobs of 128 to 192
// records; here one CPU job per cascade tests all records.
namespace {

// Parameters of one shadow caster job: the cascade's job and the records.
struct ShadowCasterJobParams {
    const ApeShadowCasterJob* job;
    uint32_t count;
};

void ShadowCasterKernel(const JobDescriptor& job)
{
    const auto* records = static_cast<const ApeVisRecord*>(job.buffers[0].data);
    const auto& params = *static_cast<const ShadowCasterJobParams*>(job.buffers[1].data);
    for (uint32_t r = 0; r < params.count; ++r)
        AddShadowCaster(&records[r], *params.job);
}

} // namespace

void ApeLevelScene::GatherShadowCasters(const ApeVisRecord* records, uint32_t count)
{
    static const bool registered = (RegisterJobKernel(JobProgram::ShadowCasters, ShadowCasterKernel), true);
    (void)registered;
    agl::AglShadowSettings* settings = s_shadowState.settings;
    if (settings)
        settings->field_80.store(0);
    const uint8_t cascadeCount = uint8_t(s_shadowState.cascadeCount);
    for (uint8_t i = 0; i < cascadeCount; ++i) {
        const ApeShadowCasterJob job = BeginShadowCasterJob(1, i);
        const ShadowCasterJobParams params{ &job, count };
        StartShadowCasterJob(records, &params, nullptr);
    }
}

// @func 0x0059A134 ApeLevelScene::BeginShadowCasterJob
// The base job, and a fresh caster draw list for its cascades. NOTE: the
// console adds the SPU job's inputs here: the light frustum and command
// buffer of every cascade, a 32 KB draw block (cascade +0x400/+0x480, at
// most 512 draws) and the job record of the cascade's current buffer; the
// draws are what AddShadowCaster queues directly on the PC.
ApeShadowCasterJob ApeLevelScene::BeginShadowCasterJob(uint32_t cascadesPerJob, uint32_t jobIndex)
{
    ApeShadowCasterJob job = BuildShadowCasterJob(cascadesPerJob, jobIndex);
    for (agl::AglShadowMap* cascade : job.cascades)
        cascade->casterDraws.clear();
    return job;
}

} // namespace ape::world
