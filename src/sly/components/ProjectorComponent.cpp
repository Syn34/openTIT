// openTIT - <Projector> component (0x0025CF78-0x0025DD58 constructor and mesh
// builders, 0x00289AA8-0x0028BD40 methods, 0x0028BF1C/0x0028D6F8 light
// volume helpers).
#include "ape/world/ApeProjectors.h"
#include "sly/components/ProjectorComponent.h"

#include "sly/components/ComponentHooks.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/EntityDef.h"
#include "sly/anim/AnimController.h"
#include "sly/game/GameEvent.h"
#include "sly/game/SlyGame.h"

#include "agl/AglTexture.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeObj.h"
#include "crt/libc/Libc.h"

#include <cmath>
#include <utility>

namespace sly {
namespace components {

namespace {

constexpr float kDegToRad = 0.0174533f;
constexpr float kEpsilon = 1e-5f;
const ape::Vec3 kZero = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x01164B40
const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};        // 0x01164B60
const ape::Vec3 kForward = {0.0f, 0.0f, 1.0f, 0.0f};   // 0x01164B70 (assumed)

// Render option that sets the record's option flag.
constexpr uint32_t kRenderOption_Flagged = 0xB1DE6A64u;
// Anim event that sets the projection scale.
const char kScaleEvent[] = "Projection_Scale";

constexpr uint32_t kVertexBytes = 24;   // per vertex in each vertex buffer
constexpr uint32_t kBufferAlign = 0x80;
constexpr uint8_t kBufferCategory = 2;

ProjectorComponent* g_drawn[ProjectorComponent::kMaxDrawn];   // 0x01057770
uint32_t g_drawnCount = 0;                                     // 0x01057870

ape::Vec3 Add(const ape::Vec3& a, const ape::Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
ape::Vec3 Scale(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
ape::Vec3 Normalized(const ape::Vec3& v) { return Scale(v, 1.0f / std::sqrt(Dot(v, v))); }

ape::Vec3 TransformPoint(const ape::Vec3& p, const ape::Matrix34& m)
{
    ape::Vec3 out;
    ape::Matrix34TransformPoint(out, p, m);
    return out;
}

void CopyColor(uint8_t out[4], const ape::xml::Color8& color)
{
    out[0] = color.r;
    out[1] = color.g;
    out[2] = color.b;
    out[3] = color.a;
}

// Frame of a part: its sub-object when it has one, else its bone.
ape::Matrix34 PartFrame(const entity::Entity* owner, ape::world::ApeObj* object, int32_t bone)
{
    if (object)
        return object->GetWorld();
    return owner->BoneTransform(bone, true, true);
}

} // namespace

// ===========================================================================
// Light volume meshes
// ===========================================================================

// @func 0x0028D6F8 LightVolumeMesh::FreeBuffers
void LightVolumeMesh::FreeBuffers(void* data)
{
    auto* mesh = static_cast<LightVolumeMesh*>(data);
    agl::MemBlockFree(&mesh->vertices[0]);
    agl::MemBlockFree(&mesh->vertices[1]);
    agl::MemBlockFree(&mesh->indices);
}

// @func 0x0025D114 ProjectorComponent::BuildConeMesh
void ProjectorComponent::BuildConeMesh(LightVolumeMesh& mesh, uint32_t rings, uint32_t segments)
{
    // Vertex 0 is the apex; spoke s holds vertices 1 + s * rings ... + rings - 1,
    // from the apex outwards.
    const uint32_t vertexCount = rings * segments + 1;
    const uint32_t indexCount = 3 * segments * (2 * rings - 1);
    mesh.primitive = LightVolumeMesh::kPrim_TriangleList;
    mesh.vertexCount = static_cast<uint16_t>(vertexCount);
    mesh.field_3C = 0;
    agl::MemBlockAlloc(&mesh.vertices[0], vertexCount * kVertexBytes, kBufferAlign, agl::gpu::MemoryLocation::Main,
                       kBufferCategory);
    agl::MemBlockAlloc(&mesh.vertices[1], vertexCount * kVertexBytes, kBufferAlign, agl::gpu::MemoryLocation::Main,
                       kBufferCategory);
    mesh.field_34 = 1;
    mesh.indexCount = static_cast<uint16_t>(indexCount);
    agl::MemBlockAlloc(&mesh.indices, indexCount * sizeof(uint16_t), kBufferAlign, agl::gpu::MemoryLocation::Local,
                       kBufferCategory);
    auto* out = static_cast<uint16_t*>(mesh.indices.data);
    if (!out)
        return;

    // The same vertex on the next spoke (the last spoke wraps to the first).
    const uint32_t ringVertices = vertexCount - 1;
    auto nextSpoke = [&](uint32_t v) -> uint16_t {
        const uint32_t wraps = (v + rings - 1) / ringVertices;
        return static_cast<uint16_t>(v + rings - wraps * ringVertices);
    };
    uint32_t v = 1;
    for (uint32_t s = 0; s < segments; ++s) {
        // The triangle at the apex, then a quad per ring step.
        *out++ = 0;
        *out++ = nextSpoke(v);
        *out++ = static_cast<uint16_t>(v);
        ++v;
        for (uint32_t k = 1; k < rings; ++k, ++v) {
            const uint16_t inner = static_cast<uint16_t>(v - 1);
            const uint16_t innerNext = nextSpoke(v - 1);
            *out++ = inner;
            *out++ = innerNext;
            *out++ = static_cast<uint16_t>(v);
            *out++ = innerNext;
            *out++ = nextSpoke(v);
            *out++ = static_cast<uint16_t>(v);
        }
    }
}

// @func 0x0025CF78 ProjectorComponent::BuildTubeMesh
void ProjectorComponent::BuildTubeMesh(LightVolumeMesh& mesh, uint32_t rings, uint32_t segments)
{
    const uint32_t vertexCount = (rings + 1) * segments;
    const uint32_t indexCount = 2 * rings * (segments + 1);
    mesh.primitive = LightVolumeMesh::kPrim_TriangleStrip;
    mesh.vertexCount = static_cast<uint16_t>(vertexCount);
    mesh.field_3C = 0;
    agl::MemBlockAlloc(&mesh.vertices[0], vertexCount * kVertexBytes, kBufferAlign, agl::gpu::MemoryLocation::Main,
                       kBufferCategory);
    agl::MemBlockAlloc(&mesh.vertices[1], vertexCount * kVertexBytes, kBufferAlign, agl::gpu::MemoryLocation::Main,
                       kBufferCategory);
    mesh.indexCount = static_cast<uint16_t>(indexCount);
    mesh.field_34 = 1;
    agl::MemBlockAlloc(&mesh.indices, indexCount * sizeof(uint16_t), kBufferAlign, agl::gpu::MemoryLocation::Local,
                       kBufferCategory);
    auto* out = static_cast<uint16_t*>(mesh.indices.data);
    if (!out)
        return;

    // One band per ring step, zig-zagging between two circles and closing
    // on the band's first pair.
    for (uint32_t ring = 0; ring < rings; ++ring) {
        const uint32_t base = ring * segments;
        for (uint32_t s = 0; s < segments; ++s) {
            *out++ = static_cast<uint16_t>(base + s);
            *out++ = static_cast<uint16_t>(base + s + segments);
        }
        *out++ = static_cast<uint16_t>(base);
        *out++ = static_cast<uint16_t>(base + segments);
    }
}

// ===========================================================================
// Construction
// ===========================================================================

// @func 0x0025D370 ProjectorComponent::ProjectorComponent
ProjectorComponent::ProjectorComponent(const ProjectorComponentDesc* desc)
    : EntityComponent(desc)
{
    projection = desc->projection;
    aspect = desc->aspectOrHeight;
    depth = std::fabs(desc->farZ - desc->nearZ);
    extentX = desc->fovOrWidth;
    extentY = desc->aspectOrHeight;
    extra2C = desc->valueBC;
    extra30 = desc->valueC0;
    coneWidthScale = desc->valueC4;
    alertColor = desc->alertColor;
    normColor = desc->normColor;
    sourceAlertColor = desc->sourceAlertColor;
    sourceNormColor = desc->sourceNormColor;

    position = desc->offsetPos;
    baseOffset = desc->offsetPos;
    ape::QuatFromEuler(desc->vec30.x * kDegToRad, desc->vec30.y * kDegToRad, desc->vec30.z * kDegToRad, rotation);
    baseAngles = desc->vec30;
    pivotX = desc->pivotOffset[0];
    pivotY = desc->pivotOffset[1];
    scale = desc->scale;
    poseSet = false;
    useOwnerRotation = desc->flag8C;
    lightOffset = kZero;
    lightTargetOffset = kZero;

    visible = true;
    checkAlert = desc->checkAlert;
    alerted = false;
    flickerEnable = desc->flickerEnable;
    flickerMin = desc->flicker10C;
    flickerMax = desc->flicker110;
    flickerPeriod = desc->flickerPeriod;

    ape::world::AllocProjector(static_cast<int32_t>(desc->projection), recordHandle);
    flickerTimer = 0.0f;
    flickerRate = 0.0f;
    flicker = 1.0f;
    flickerTarget = 1.0f;

    // The pool record: a default frame and the projection's extent.
    color = normColor;
    if (RenderProjector* record = Record()) {
        record->up = kUp;
        record->target = kForward;
        record->nearZ = desc->nearZ;
        record->farZ = desc->farZ;
        if (desc->projection == kProjection_Perspective) {
            const float height = 2.0f * record->nearZ * crt::TanF(desc->fovOrWidth * kDegToRad * 0.5f);
            const float width = height / desc->aspectOrHeight;
            record->height = height;
            record->width = width;
            extentX = width;
            extentY = height;
        } else if (desc->projection == kProjection_Orthographic) {
            extentX = desc->fovOrWidth;
            extentY = desc->aspectOrHeight;
            record->width = extentX;
            record->height = extentY;
        }
        record->cullDist = desc->cullDist;
        record->cullRange = desc->cullRange;
        record->field_70 = desc->valueBC;
        record->field_74 = desc->valueC0;
        CopyColor(record->color, color);
        record->texture = agl::FindTexture(desc->textureName);
        if (!record->texture)
            record->texture = agl::GetDefaultTexture(0);
        if (desc->renderOption == kRenderOption_Flagged)
            record->flags |= RenderProjector::kFlag_Option;
    }

    const entity::Entity* placed = desc->owner;
    bone = placed->FindBone(desc->part);
    partObject = entity::EntityFindObject(placed, desc->part);
    lightBone = placed->FindBone(desc->lightPart);
    lightObject = entity::EntityFindObject(placed, desc->lightPart);
    lightOffset = desc->vec50;
    lightTargetBone = placed->FindBone(desc->hash60);
    lightTargetObject = entity::EntityFindObject(placed, desc->hash60);
    lightTargetOffset = desc->vec70;

    // Light source.
    draw.texture = agl::FindTexture(desc->sourceTexture);
    draw.color = desc->sourceNormColor;
    draw.fadeDist = desc->fadeDist;
    draw.fadeRange = desc->fadeRange;
    if (desc->valueE0 < 12)
        draw.segments = 12;
    else if (desc->valueE0 > 32)
        draw.segments = 32;
    else
        draw.segments = static_cast<uint16_t>(desc->valueE0);
    draw.rings = draw.texture ? 8 : 2;
    self = this;
    sourceKind = desc->sourceKind;
    fadeDist = desc->fadeDist;
    fadeRange = desc->fadeRange;
    sourceFixed = false;
    targetBone = placed->FindBone(desc->targetPart);
    targetObject = entity::EntityFindObject(placed, desc->targetPart);
    switch (sourceKind) {
    case kProjectorSource_Part:
        sourceBone = placed->FindBone(desc->sourcePart);
        sourceObject = entity::EntityFindObject(placed, desc->sourcePart);
        sourceRadius = desc->sourceRadius;
        sourceOffset = desc->sourceOffsetPos;
        sourceVec = desc->sourceVec;
        BuildConeMesh(volume, draw.rings, draw.segments);
        break;
    case kProjectorSource_1:
    case kProjectorSource_2:
        sourceScale = desc->sourceScale;
        sourceFlags |= kFlag_FrameDirty | kFlag_ShapeDirty;
        BuildTubeMesh(volume, draw.rings, draw.segments);
        break;
    default:
        break;
    }

    if (owner) {
        if (auto* controller = static_cast<anim::AnimController*>(owner->animController))
            controller->AddListener(reinterpret_cast<void*>(&AnimEventCallback), this);
    }
}

// @func 0x00289AA8 ProjectorComponent::~ProjectorComponent
// @func 0x00289D7C ProjectorComponent::~ProjectorComponent (deleting)
ProjectorComponent::~ProjectorComponent()
{
    RemoveFromDrawList();
    if (sourceKind != kProjectorSource_None) {
        // The renderer may still draw the volume this frame: its buffers go
        // through the light volume call buffer, the component forgets them.
        QueueLightVolumeCall(&LightVolumeMesh::FreeBuffers, &volume, sizeof(volume));
        volume = LightVolumeMesh{};
    }
    ape::world::ReleaseProjector(recordHandle);
    if (owner) {
        if (auto* controller = static_cast<anim::AnimController*>(owner->animController))
            controller->RemoveListener(reinterpret_cast<void*>(&AnimEventCallback), this);
    }
    agl::MemBlockFree(&draw.mesh.indices);
    agl::MemBlockFree(&draw.mesh.vertices[1]);
    agl::MemBlockFree(&draw.mesh.vertices[0]);
    agl::MemBlockFree(&volume.indices);
    agl::MemBlockFree(&volume.vertices[1]);
    agl::MemBlockFree(&volume.vertices[0]);
}

RenderProjector* ProjectorComponent::Record() const
{
    return ape::world::GetProjector(recordHandle);
}

// ===========================================================================
// Draw list
// ===========================================================================

// @func 0x0028BF1C ProjectorComponent::ResetDrawList
void ProjectorComponent::ResetDrawList()
{
    g_drawnCount = 0;
}

uint32_t ProjectorComponent::DrawnCount() { return g_drawnCount; }
ProjectorComponent* ProjectorComponent::Drawn(uint32_t index)
{
    return index < g_drawnCount ? g_drawn[index] : nullptr;
}

void ProjectorComponent::AddToDrawList()
{
    if (g_drawnCount < kMaxDrawn)
        g_drawn[g_drawnCount++] = this;
}

void ProjectorComponent::RemoveFromDrawList()
{
    // The last entry takes the freed place.
    for (uint32_t i = 0; i < g_drawnCount; ++i) {
        if (g_drawn[i] == this) {
            --g_drawnCount;
            g_drawn[i] = g_drawn[g_drawnCount];
            return;
        }
    }
}

// Part of 0x0028D7B0: the drawn projectors whose pool record the world
// queued this frame move to the front of the list, in queue order, and
// take the strength they were queued with; the others are dropped.
void ProjectorComponent::MatchDrawListToQueue()
{
    const ape::world::ApeProjectorQueue& queue = ape::world::GetProjectorQueue();
    uint32_t placed = 0;
    for (const ape::world::ApeProjectorQueue::Entry& entry : queue.entries) {
        for (uint32_t j = placed; j < g_drawnCount; ++j) {
            if (g_drawn[j]->Record() != entry.projector)
                continue;
            std::swap(g_drawn[placed], g_drawn[j]);
            g_drawn[placed]->PlaceLightVolume(entry.intensity);
            ++placed;
            break;
        }
    }
    g_drawnCount = placed;
}

namespace {
// Frame of a light volume part: its sub-object, its bone, or the origin.
ape::Matrix34 VolumePartFrame(const entity::Entity* owner, ape::world::ApeObj* object, int32_t bone)
{
    if (object)
        return object->GetWorld();
    if (bone >= 0)
        return owner->BoneTransform(bone, true, true);
    ape::Matrix34 identity{};
    identity.xAxis.x = identity.yAxis.y = identity.zAxis.z = 1.0f;
    return identity;
}
} // namespace

// Part of 0x0028D7B0: fills the frame of the light volume the renderer
// draws (see LightVolumeDraw for what the pad lanes carry).
void ProjectorComponent::PlaceLightVolume(float intensity)
{
    draw.alpha = intensity * (flickerEnable ? flicker : 1.0f);

    if (sourceKind == kProjectorSource_1 || sourceKind == kProjectorSource_2) {
        // A tube along the projection: the unit volume scaled to the
        // projection's extent at the near plane and its depth, placed at
        // the near plane of the projector's frame.
        const RenderProjector* record = Record();
        const ape::Vec3 extent = {record->width * sourceScale, record->height * sourceScale,
                                  record->farZ - record->nearZ, 0.0f};
        ape::Matrix34 frame;
        ape::Matrix34FromScale(frame, extent);

        ape::Matrix44 lookAt{};
        ape::MatrixLookAt(lookAt, record->eye, record->target, record->up);
        ape::Matrix34 view{};
        ape::Vec3* rows[4] = {&view.xAxis, &view.yAxis, &view.zAxis, &view.translation};
        for (int i = 0; i < 4; ++i)
            *rows[i] = {lookAt.rows[i].x, lookAt.rows[i].y, lookAt.rows[i].z, 0.0f};
        ape::Matrix34 projector;
        ape::Matrix34InverseRigid(projector, view);
        // The view looks down -z: step forward to the near plane.
        projector.translation = Sub(projector.translation, Scale(projector.zAxis, record->nearZ));
        ape::Matrix34PostMultiply(frame, projector);

        const float farRatio = sourceKind == kProjectorSource_1 ? record->farZ / record->nearZ : 1.0f;
        draw.frame = frame;
        draw.frame.xAxis.pad = farRatio;
        draw.frame.yAxis.pad = record->farZ - record->nearZ;
        return;
    }

    // A cone from the source part's point to the target point: the target
    // part's axes, the target point as the rim centre, the apex in the pads.
    const ape::Vec3 apex = TransformPoint(sourceOffset, VolumePartFrame(self->owner, sourceObject, sourceBone));
    ape::Matrix34 frame;
    if (sourceFixed) {
        frame = fixedTargetFrame;
    } else {
        frame = VolumePartFrame(self->owner, targetObject, targetBone);
        // NOTE: the target point offset is the console's +0x1B4 (sourceVec).
        frame.translation = TransformPoint(sourceVec, frame);
    }
    draw.frame = frame;
    draw.frame.xAxis.pad = apex.x;
    draw.frame.yAxis.pad = apex.y;
    draw.frame.zAxis.pad = apex.z;
    draw.frame.translation.pad = sourceRadius * scale;
}

// @func 0x0028D7B0 InstanceRenderPassDone
void PlaceLightVolumes(const agl::AglRenderTarget* view)
{
    ape::world::SubmitProjectors(view);
    if (ProjectorComponent::DrawnCount() == 0)
        return;
    ProjectorComponent::MatchDrawListToQueue();
}

// ===========================================================================
// Virtual methods
// ===========================================================================

// @func 0x007642A0 ProjectorComponent::OnOwnerSpawned
void ProjectorComponent::OnOwnerSpawned(entity::Entity*)
{
    Update(0.0f);
}

// @func 0x0028BBD0 ProjectorComponent::SetOption
void ProjectorComponent::SetOption(bool value)
{
    enabled = value;
    SetVisible(value, true);
}

// @func 0x0028BB84 ProjectorComponent::SetVisible
void ProjectorComponent::SetVisible(bool show, bool)
{
    visible = show;
    if (RenderProjector* record = Record()) {
        if (show)
            record->flags |= RenderProjector::kFlag_Shown;
        else
            record->flags &= ~RenderProjector::kFlag_Shown;
    }
}

// @func 0x0028BD40 ProjectorComponent::AnimEventCallback
void ProjectorComponent::AnimEventCallback(const char* event, void*, void* context, float value)
{
    auto* projector = static_cast<ProjectorComponent*>(context);
    if (!projector || !event || crt::StrCmp(event, kScaleEvent) != 0)
        return;
    if (projector->scale != value) {
        projector->scale = value;
        projector->sourceFlags |= kFlag_ShapeDirty;
    }
}

// ===========================================================================
// Settings
// ===========================================================================

// @func 0x00289DC4 ProjectorComponent::SetAlert
void ProjectorComponent::SetAlert(bool alert)
{
    color = alert ? alertColor : normColor;
    if (RenderProjector* record = Record())
        CopyColor(record->color, color);
    draw.color = alert ? sourceAlertColor : sourceNormColor;
    alerted = alert;
}

// @func 0x0028BC28 ProjectorComponent::SetConeAngle
void ProjectorComponent::SetConeAngle(float degrees)
{
    if (!(degrees > 0.0f))
        return;
    if (RenderProjector* record = Record()) {
        if (projection == kProjection_Perspective) {
            const float height = 2.0f * record->nearZ * crt::TanF(degrees * kDegToRad * 0.5f);
            const float width = height / aspect;
            record->height = height;
            record->width = width;
            extentX = width;
            extentY = height;
        } else if (projection == kProjection_Orthographic) {
            const float size = degrees * 2.0f;
            extentX = size;
            extentY = size;
            record->width = size;
            record->height = size;
        }
    }
    if (sourceKind == kProjectorSource_1 || sourceKind == kProjectorSource_2)
        sourceFlags |= kFlag_ShapeDirty;
}

// @func 0x0028A590 ProjectorComponent::SetLength
void ProjectorComponent::SetLength(float length)
{
    if (RenderProjector* record = Record())
        record->farZ = record->nearZ + length;
    const float ratio = depth > 0.0f ? length / depth : length;
    draw.fadeDist = fadeDist * ratio;
    draw.fadeRange = fadeRange * ratio;
}

void ProjectorComponent::SetPose(const ape::Vec3& newPosition, const ape::Vec4& newRotation)
{
    position = newPosition;
    rotation = newRotation;
    poseSet = true;
}

void ProjectorComponent::SetScale(float value)
{
    if (scale != value) {
        scale = value;
        sourceFlags |= kFlag_ShapeDirty;
    }
}

void ProjectorComponent::SetColorAlpha(uint8_t alpha)
{
    color.a = alpha;
    if (RenderProjector* record = Record())
        record->color[3] = alpha;
}

// ===========================================================================
// Update
// ===========================================================================

// @func 0x0028AAE0 ProjectorComponent::UpdateFlicker
void ProjectorComponent::UpdateFlicker(float dt)
{
    if (!flickerEnable)
        return;
    if (std::fabs(flicker - flickerTarget) >= kEpsilon) {
        flicker += flickerRate * dt;
        // Stop at the target instead of overshooting it.
        if (flickerRate * (flickerTarget - flicker) < 0.0f)
            flicker = flickerTarget;
    }
    flickerTimer += dt;
    if (flickerTimer > flickerPeriod) {
        flickerTimer = 0.0f;
        flickerTarget = ape::RandomRange(flickerMin, flickerMax, ape::g_gameRandom);
        flickerRate = (flickerTarget - flicker) / flickerPeriod;
    }
}

// @func 0x0028A630 ProjectorComponent::ComputeTransform
ape::Matrix34 ProjectorComponent::ComputeTransform() const
{
    ape::Matrix34 out;
    if (poseSet) {
        ape::Matrix34FromQuat(out, rotation, position);
        return out;
    }
    ape::Matrix34 parent = PartFrame(owner, partObject, bone);
    const ape::Vec3 worldPosition = TransformPoint(position, parent);
    if (useOwnerRotation) {
        parent.xAxis = owner->transform.xAxis;
        parent.yAxis = owner->transform.yAxis;
        parent.zAxis = owner->transform.zAxis;
    }
    parent.translation = kZero;
    ape::Matrix34FromQuat(out, rotation, kZero);
    // Own rotation first, then the part's.
    ape::Matrix34PreMultiply(parent, out);
    parent.translation = worldPosition;
    return parent;
}

// @func 0x0028AC68 ProjectorComponent::Update
void ProjectorComponent::Update(float dt)
{
    RenderProjector* record = Record();
    if (!record)
        return;   // NOTE: no record when the pool was full; the console always has one
    const bool shown = scale > 0.0f && visible;
    if (shown)
        record->flags |= RenderProjector::kFlag_Shown;
    else
        record->flags &= ~RenderProjector::kFlag_Shown;
    if (!shown)
        return;

    UpdateFlicker(dt);
    const ape::Matrix34 frame = ComputeTransform();

    // A cone source reaches as far as the point it tracks on its target part.
    if (!sourceFixed && sourceKind == kProjectorSource_1 && (targetObject || targetBone >= 0)) {
        const ape::Matrix34 targetFrame = PartFrame(self->owner, targetObject, targetBone);
        const ape::Vec3 toTarget = Sub(TransformPoint(targetOffset, targetFrame), frame.translation);
        const float distance = std::sqrt(Dot(toTarget, toTarget));
        record->farZ = record->nearZ + distance;
        const float ratio = depth > 0.0f ? distance / depth : distance;
        draw.fadeDist = fadeDist * ratio;
        draw.fadeRange = fadeRange * ratio;
    }

    // Projection frame: from the projector along its z axis, y up.
    ape::Vec3 eye = frame.translation;
    const ape::Vec3 forward = frame.zAxis;
    const ape::Vec3 up = frame.yAxis;
    ape::Vec3 target = Add(eye, forward);
    if (std::fabs(pivotX) >= kEpsilon || std::fabs(pivotY) >= kEpsilon) {
        // The scale pulls the projector toward the pivot, given in the
        // projection's own x/y axes.
        const ape::Vec3 back = Normalized(Sub(eye, target));
        const ape::Vec3 side = Normalized(Cross(up, back));
        const ape::Vec3 upAxis = Cross(back, side);
        const ape::Vec3 pivot = Add(Add(eye, Scale(side, pivotX)), Scale(upAxis, pivotY));
        eye = Add(pivot, Scale(Sub(eye, pivot), scale));
        target = Add(eye, forward);
    }
    record->eye = eye;
    record->target = target;
    record->up = up;

    // Light direction: from the light target part's point to the light
    // part's point, or against the projection.
    ape::Vec3 direction = Scale(forward, -1.0f);
    if ((lightBone >= 0 || lightObject) && (lightTargetBone >= 0 || lightTargetObject)) {
        const ape::Vec3 from = TransformPoint(lightOffset, PartFrame(owner, lightObject, lightBone));
        const ape::Vec3 to = TransformPoint(lightTargetOffset, PartFrame(owner, lightTargetObject, lightTargetBone));
        direction = Normalized(Sub(from, to));
    }
    record->lightDirection = direction;

    record->width = extentX * scale;
    record->height = extentY * scale;
    record->field_70 = extra2C * scale;
    record->field_74 = extra30 * scale;
    CopyColor(record->color, color);
    if (flickerEnable)
        record->color[3] = static_cast<uint8_t>(static_cast<int64_t>(static_cast<float>(color.a) * flicker));
    sourceFlags |= kFlag_FrameDirty;

    // The sentry light spotting the player.
    if (!alerted && checkAlert && g_game) {
        entity::Entity* player = g_game->Player(0).character;
        if (ContainsEntity(player)) {
            SetAlert(true);
            GameEvent event;
            const uint32_t defName = owner->def ? owner->def->nameHash : 0;
            const uint32_t parentName = owner->attachParent ? owner->attachParent->nameHash : 0;
            InitEvent03(event, nullptr, defName, owner->nameHash, parentName);
            g_game->RecordEvent(0, event);
        }
    }

    if (owner && (owner->flags & entity::kEnt_Alive))
        AddToDrawList();
}

// ===========================================================================
// Light cone
// ===========================================================================

// @func 0x00289EC0 ProjectorComponent::UpdateConeShape
void ProjectorComponent::UpdateConeShape()
{
    const RenderProjector* record = Record();
    if (!record)
        return;
    if (sourceFlags & kFlag_FrameDirty) {
        coneApex = record->eye;
        coneAxis = Normalized(Sub(record->target, record->eye));
        sourceFlags &= ~kFlag_FrameDirty;
    }
    if (sourceFlags & kFlag_ShapeDirty) {
        float width = record->width;
        if (coneWidthScale > 0.0f)
            width *= coneWidthScale;
        const float halfWidth = width * 0.5f;
        const float invLength = 1.0f / std::sqrt(record->nearZ * record->nearZ + halfWidth * halfWidth);
        const float sine = halfWidth * invLength;
        const float cosine = record->nearZ * invLength;
        sourceFlags &= ~kFlag_ShapeDirty;
        coneCos2 = cosine * cosine;
        coneSin2 = sine * sine;
        coneInvSin = 1.0f / sine;
    }
}

// @func 0x0028A0E8 ProjectorComponent::ConeContainsSphere
bool ProjectorComponent::ConeContainsSphere(const ape::Vec4& sphere)
{
    // Only cone sources have a cone (the console notes the misuse once in a
    // flag, 0x01068070).
    if (sourceKind != kProjectorSource_1)
        return false;
    const RenderProjector* record = Record();
    if (!record)
        return false;
    UpdateConeShape();

    const ape::Vec3 centre = {sphere.x, sphere.y, sphere.z, 0.0f};
    const float radius = sphere.w;
    // Against the cone widened by the radius: its apex moved back along the axis.
    const ape::Vec3 widenedApex = Sub(coneApex, Scale(coneAxis, radius * coneInvSin));
    const ape::Vec3 fromWidened = Sub(centre, widenedApex);
    const float along = Dot(fromWidened, coneAxis);
    if (along <= 0.0f || along * along < Dot(fromWidened, fromWidened) * coneCos2)
        return false;
    // Behind the real apex the sphere has to reach the apex itself.
    const ape::Vec3 fromApex = Sub(centre, coneApex);
    const float alongApex = Dot(fromApex, coneAxis);
    const float distanceSq = Dot(fromApex, fromApex);
    if (alongApex < 0.0f && alongApex * alongApex >= distanceSq * coneSin2 && distanceSq > radius * radius)
        return false;
    // And not beyond the far plane.
    const ape::Vec3 farPoint = Add(coneApex, Scale(coneAxis, record->farZ));
    return Dot(coneAxis, Sub(farPoint, centre)) >= -radius;
}

// @func 0x0028A300 ProjectorComponent::ContainsEntity
bool ProjectorComponent::ContainsEntity(entity::Entity* subject)
{
    if (!subject)
        return false;
    if (entity::EntityComponent* body = subject->GetComponent00()) {
        // The collision capsule checked at two heights: a sphere at its top
        // and one at its bottom.
        const auto* physics = static_cast<const PhysicsComponent*>(body);
        const ape::Vec3 size = physics->CollisionSize();
        const ape::Vec3 base = physics->CollisionOffset();
        const float radius = size.x > size.z ? size.x : size.z;
        const ape::Vec3 top = {base.x, base.y + (size.y * 2.0f - radius), base.z, 0.0f};
        const ape::Vec3 topWorld = TransformPoint(top, subject->transform);
        if (ConeContainsSphere({topWorld.x, topWorld.y, topWorld.z, radius}))
            return true;
        const ape::Vec3 bottom = {base.x, base.y + radius, base.z, 0.0f};
        const ape::Vec3 bottomWorld = TransformPoint(bottom, subject->transform);
        return ConeContainsSphere({bottomWorld.x, bottomWorld.y, bottomWorld.z, radius});
    }
    if (subject->object)
        return ConeContainsSphere(subject->object->m_worldBounds);
    return false;
}

} // namespace components
} // namespace sly
