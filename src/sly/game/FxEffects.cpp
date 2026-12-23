// openTIT - FX manager effect kinds (see FxEffects.h).
#include "sly/game/FxEffects.h"

#include "agl/AglDrawList.h"
#include "agl/AglPostProc.h"
#include "agl/AglPrimitives.h"
#include "agl/AglState.h"
#include "agl/AglRenderTarget.h"
#include "agl/AglResources.h"
#include "agl/AglShaderClass.h"
#include "agl/AglTexture.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/memory/ApeBucketAlloc.h"
#include "ape/core/ApeString.h"
#include "ape/sys/ApeCallBuffer.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeDrawObject.h"
#include "ape/world/ApeLightLink.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/components/CombatComponent.h"
#include "sly/entity/Entity.h"
#include "sly/game/SlyGame.h"
#include "sly/frame/FrameServices.h"
#include "sly/tuning/FxTuning.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace sly {
namespace game {

namespace {

constexpr float kDegToRad = 0.017453292f;

// Game world callback list the object shakes tick on.
constexpr int kCallbackList_Shake = 3;

// Shader class whose geometry never goes into the motion trail. NOTE: the
// class name is unknown.
constexpr uint32_t kShaderClass_NoMotionTrail = ape::NameHash("SlyScreenWarp");

// Pending state of the motion trail post-process.
bool g_motionTrailDirty = false;     // 0x01068841
bool g_motionTrailEnabled = false;   // 0x01068840

agl::AglMotionTrailEffect* MainViewMotionTrail()
{
    if (!g_game || !g_game->mainView || !g_game->mainView->postProc)
        return nullptr;
    return static_cast<agl::AglMotionTrailEffect*>(
        g_game->mainView->postProc->effects[agl::AglPostProcChain::kMotionTrail]);
}

// The geometry uses a material of the excluded shader class.
bool HasNoMotionTrailMaterial(ape::world::ApeObj* geom)
{
    auto* def = static_cast<ape::world::ApeGeomDef*>(geom->GetDef());
    if (!def)
        return false;
    for (int lod = 0; lod < def->m_lodCount; ++lod) {
        auto* topology = reinterpret_cast<agl::AglTopology*>(def->m_lods[lod].mesh);
        if (!topology)
            continue;
        for (uint16_t i = 0; i < topology->meshCount; ++i) {
            agl::AglMaterial* material = topology->meshes[i].material;
            if (material->shaderClass && material->shaderClass->GetNameHash() == kShaderClass_NoMotionTrail)
                return true;
        }
    }
    return false;
}

// Callback of the object shakes (list 3, the context is the effect).
// NOTE: the console passes the frame time in f1; the port's callbacks do
// not receive it, so the game's frame time is used.
// @func 0x002F5BE4 FxObjShakeEffect::TickCallback
void ShakeTickCallback(void* unused, void* context)
{
    (void)unused;
    const float dt = g_game ? g_game->FrameTime() : 0.0f;
    static_cast<FxObjShakeEffect*>(context)->Tick(dt);
}

} // namespace

// ===========================================================================
// Object shake

// @func 0x002EF938 FxObjShakeEffect::FxObjShakeEffect
FxObjShakeEffect::FxObjShakeEffect(const FxObjShakeDesc& desc)
{
    value = desc.timeScale;
    attachedTo = desc.object;
    duration = desc.duration;
    magnitude = desc.magnitude;
    startMagnitude = desc.startMagnitude;
    falloffMode = desc.falloffMode;
    falloffStartTime = desc.falloffStartTime;
    for (int i = 0; i < 3; ++i) {
        angles[i] = desc.angles[i] * kDegToRad;
        frequencies[i] = desc.frequencies[i];
        offsets[i] = desc.offsets[i];
    }
    for (int i = 0; i < 8; ++i)
        extra[i] = desc.extra[i];
    field_78 = desc.field_68;
    const float cull = desc.cullDistance < 0.0f ? g_fXObjShakeDefaultCullDist.Get() : desc.cullDistance;
    cullDistanceSq = cull * cull;
    for (int i = 0; i < 4; ++i)
        flags[i] = desc.flags[i];

    if (attachedTo && desc.bone != 0) {
        if (ape::world::ApeSkeleton* skeleton = attachedTo->GetSkeleton()) {
            const int index = skeleton->FindBone(desc.bone);
            if (index >= 0) {
                bone = &skeleton->bones[index];
                // NOTE: the console only takes parents above bone 0.
                const int16_t parent = bone->def->parent;
                if (parent > 0)
                    parentBone = &skeleton->bones[parent];
            }
        }
        // No such bone: shake the child object of that name instead.
        if (!bone && attachedTo->GetFirstChild() && attachedTo->GetNameHash() != desc.bone)
            child = FindInHierarchy(attachedTo, desc.bone);
    }
    if (attachedTo)
        attachedTo->AddRef();
}

// @func 0x002F48A4 FxObjShakeEffect::~FxObjShakeEffect
// @func 0x002F490C FxObjShakeEffect::~FxObjShakeEffect (deleting)
FxObjShakeEffect::~FxObjShakeEffect()
{
    if (attachedTo)
        attachedTo->Release();
}

// @func 0x002F4998 FxObjShakeEffect::Slot2
void FxObjShakeEffect::Slot2(float dt)
{
    (void)dt;
    if (g_game)
        g_game->AddCallback(kCallbackList_Shake, reinterpret_cast<void*>(&ShakeTickCallback), this, nullptr);
}

// @func 0x002F4A38 FxObjShakeEffect::Tick
// The shake (when the object is drawn and near the camera): three rotations
// about the axes, each a sine wave of its frequency times the magnitude (or,
// with the axis flag, a steady spin of `angles[i]` per second), three
// offset waves along the shaken frame's axes and three scale waves on the
// object. extra[0..2] are the offset frequencies, extra[3..5] the scale
// amplitudes, extra[6..7] and field_78 the scale frequencies. A bone is
// shaken in world space and put back into model space (and below its parent
// bone); a child object gets its world transform shaken; otherwise the
// object's own local transform is shaken.
void FxObjShakeEffect::Tick(float dt)
{
    if (!attachedTo) {
        Stop();
        return;
    }
    elapsed += dt;
    if (duration >= 0.0f && elapsed >= duration) {
        elapsed = duration;
        Stop();
    }

    if (g_fXObjShakeDisableIfNotRendered.Get() && attachedTo->GetType() == ape::world::kObjType_GeomInstance &&
        !static_cast<ape::world::ApeRenderObj*>(attachedTo)->IsDrawnThisFrame())
        return;
    if (g_game && g_game->mainView && cullDistanceSq > 0.0f) {
        const ape::Vec3& eye = g_game->mainView->camera.translation;
        const ape::Vec3& at = attachedTo->GetWorld().translation;
        const float dx = eye.x - at.x, dy = eye.y - at.y, dz = eye.z - at.z;
        if (dx * dx + dy * dy + dz * dz > cullDistanceSq)
            return;
    }

    // Magnitude, with the fall-off once its start time has passed.
    const float t = elapsed;
    float mag = magnitude;
    if (falloffStartTime < t && duration > 0.0f) {
        const float progress = (t - falloffStartTime) / (duration - falloffStartTime);
        float fade = 0.0f;
        switch (falloffMode) {
        case kShakeFalloff_Linear:      fade = progress; break;
        case kShakeFalloff_Exponential: fade = progress * progress; break;
        case kShakeFalloff_Smooth:      fade = ape::FastSin(progress * 3.14159265f); break;
        case kShakeFalloff_ToStart:
            mag -= startMagnitude;
            fade = 1.0f - progress;
            break;
        default: break;
        }
        fade = std::clamp(fade, 0.0f, 1.0f);
        mag *= 1.0f - fade;
        if (falloffMode == kShakeFalloff_ToStart)
            mag += startMagnitude;
    }

    const auto wave = [t](float frequency) { return ape::FastSin(frequency * t * 6.28318531f); };
    float angle[3];
    for (int i = 0; i < 3; ++i)
        angle[i] = (flags[i] ? t : wave(frequencies[i]) * mag) * angles[i];
    ape::Matrix34 rx, ry, rz, shake;
    ape::Matrix34RotationX(angle[0], rx);
    ape::Matrix34RotationY(angle[1], ry);
    ape::Matrix34RotationZ(angle[2], rz);
    ape::Matrix34MulRotation(shake, rx, ry);
    ape::Matrix34PostMultiply(shake, rz);
    shake.translation = {0.0f, 0.0f, 0.0f, 1.0f};
    const ape::Vec3 offset{wave(extra[0]) * mag * offsets[0], wave(extra[1]) * mag * offsets[1],
                           wave(extra[2]) * mag * offsets[2], 0.0f};

    // Shakes `frame`: offset along its own axes, rotated by the shake first.
    const auto shakeFrame = [&shake, &offset](ape::Matrix34& frame) {
        const ape::Vec3 moved{
            frame.translation.x + frame.xAxis.x * offset.x + frame.yAxis.x * offset.y + frame.zAxis.x * offset.z,
            frame.translation.y + frame.xAxis.y * offset.x + frame.yAxis.y * offset.y + frame.zAxis.y * offset.z,
            frame.translation.z + frame.xAxis.z * offset.x + frame.yAxis.z * offset.y + frame.zAxis.z * offset.z,
            frame.translation.pad};
        ape::Matrix34PreMultiply(frame, shake);
        frame.translation = moved;
    };

    // The bones and children are shaken from the unscaled pose.
    attachedTo->SetScale(ape::Vec3{1.0f, 1.0f, 1.0f, 0.0f}, flags[3]);
    attachedTo->UpdateWorld(false, false);
    if (ape::world::ApeSkeleton* skeleton = attachedTo->GetSkeleton())
        skeleton->UpdateModel();

    if (bone) {
        const ape::Matrix34& world = attachedTo->GetWorld();
        ape::Matrix34 frame = *bone->model;
        ape::Matrix34PostMultiply(frame, world);
        shakeFrame(frame);
        ape::Matrix34 toModel;
        ape::Matrix34InverseRigid(toModel, world);
        ape::Matrix34PostMultiply(frame, toModel);
        *bone->model = frame;
        *bone->local = frame;
        if (parentBone) {
            ape::Matrix34 toParent;
            ape::Matrix34InverseRigid(toParent, *parentBone->model);
            ape::Matrix34PostMultiply(*bone->local, toParent);
        }
        ape::world::ApeSkeleton* skeleton = attachedTo->GetSkeleton();
        skeleton->flags |= ape::world::kSkelFlag_Dirty;
        skeleton->UpdateModel();
    } else if (child) {
        ape::Matrix34 world = child->GetWorld();
        shakeFrame(world);
        child->SetWorldTransform(world);
        ape::Matrix34 local = world;
        if (ape::world::ApeObj* parent = child->GetParent()) {
            ape::Matrix34 toParent;
            ape::Matrix34InverseRigid(toParent, parent->GetWorld());
            ape::Matrix34PostMultiply(local, toParent);
        }
        child->SetLocal(local);
        child->MarkDirty();
    } else {
        ape::Matrix34 local = attachedTo->GetLocal();
        shakeFrame(local);
        attachedTo->SetLocal(local);
        attachedTo->MarkDirty();
    }

    // The scale waves.
    const ape::Vec3 scale{1.0f + wave(extra[6]) * extra[3], 1.0f + wave(extra[7]) * extra[4],
                          1.0f + wave(field_78) * extra[5], 0.0f};
    attachedTo->SetScale(scale, flags[3]);
    attachedTo->MarkDirty();
    attachedTo->UpdateWorld(false, false);
}

// @func 0x00767BC4 FxObjShakeEffect::KillIfAttachedTo
void FxObjShakeEffect::KillIfAttachedTo(ape::world::ApeObj* object)
{
    if (attachedTo == object)
        Stop();
}
// @func 0x00767C0C FxObjShakeEffect::SetValueIfAttachedTo
void FxObjShakeEffect::SetValueIfAttachedTo(ape::world::ApeObj* object, float newValue)
{
    if (attachedTo == object)
        value = newValue;
}

// ===========================================================================
// Trail

namespace {

// Trails created so far; staggers their work over four frames (0x01068B64).
uint32_t g_trailSerial = 0;

constexpr float kTrailEpsilon = 1e-5f;

bool IsZero(const ape::Vec3& v)
{
    return std::fabs(v.x) < kTrailEpsilon && std::fabs(v.y) < kTrailEpsilon && std::fabs(v.z) < kTrailEpsilon;
}

ape::Matrix44 ToMatrix44(const ape::Matrix34& m)
{
    ape::Matrix44 out;
    out.rows[0] = {m.xAxis.x, m.xAxis.y, m.xAxis.z, 0.0f};
    out.rows[1] = {m.yAxis.x, m.yAxis.y, m.yAxis.z, 0.0f};
    out.rows[2] = {m.zAxis.x, m.zAxis.y, m.zAxis.z, 0.0f};
    out.rows[3] = {m.translation.x, m.translation.y, m.translation.z, 1.0f};
    return out;
}

// Edge point `offset` (scaled by the bone's scale) placed by the unit frame.
ape::Vec4 PlaceEdgePoint(const ape::Vec3& offset, const ape::Vec3& scale, const ape::Matrix34& frame)
{
    const ape::Vec4 local = {offset.x * scale.x, offset.y * scale.y, offset.z * scale.z, 1.0f};
    ape::Vec4 out;
    ape::Vec4MulMatrix44(out, local, ToMatrix44(frame));
    return out;
}

ape::Vec3 ScaledPoint(const ape::Vec3& p, const ape::Vec3& scale, const ape::Matrix34& frame)
{
    const ape::Vec3 local = {p.x * scale.x, p.y * scale.y, p.z * scale.z, 0.0f};
    ape::Vec3 out;
    ape::Matrix34TransformPoint(out, local, frame);
    return out;
}

} // namespace

// @func 0x002EFBF0 FxTrailEffect::EdgeFrame
ape::Matrix34 FxTrailEffect::EdgeFrame(const ape::Matrix34& world, int edge) const
{
    const bool objectSpace = (flags & kFlag_ObjectSpace) != 0;
    ape::Matrix34 frame = ape::world::kWorldIdentity;
    if (boneObject[edge]) {
        frame = boneObject[edge]->GetWorld();
        if (objectSpace) {
            ape::Matrix34 toObject;
            ape::Matrix34InverseRigid(toObject, world);
            ape::Matrix34PostMultiply(frame, toObject);
        }
    } else if (boneIndex[edge] >= 0) {
        frame = attachedTo->GetSkeleton()->model[boneIndex[edge]];
        if (!objectSpace)
            ape::Matrix34PostMultiply(frame, world);
    } else if (!objectSpace) {
        frame = world;
    }
    return frame;
}

// @func 0x002F0058 FxTrailEffect::FxTrailEffect
FxTrailEffect::FxTrailEffect(const FxEffectDesc& baseDesc)
{
    const auto& desc = static_cast<const FxTrailDesc&>(baseDesc);
    value = desc.timeScale;
    attachedTo = desc.object;
    flags = uint16_t((1 << kStripsShift) | ((g_trailSerial++ & 3) << 5));

    const float frameRate = desc.frameRate > 0.0f ? desc.frameRate : g_fXTrailFrameRate.Get();
    frameInterval = 1.0f / frameRate;
    lifetime = desc.lifetime >= 0.0f ? desc.lifetime : FLT_MAX;
    for (int i = 0; i < 4; ++i)
        color[i] = desc.color[i];
    if (desc.objectSpace)
        flags |= kFlag_ObjectSpace;
    if (desc.keepWhenHidden)
        flags |= kFlag_KeepWhenHidden;
    for (int e = 0; e < 2; ++e) {
        offsets[e] = desc.offsets[e];
        pivots[e] = desc.pivots[e];
    }

    const float alphaTime = desc.alphaSpeed >= kTrailEpsilon ? 1.0f / desc.alphaSpeed : 1e6f;
    alphaSteps = alphaTime / frameInterval;
    pointAccel = frameInterval * (desc.pointAccelMax >= 0.0f ? desc.pointAccelMax : g_fXTrailPointAccelMax.Get());
    fadeTime = std::max(0.0f, std::min(desc.fadeTime, lifetime));
    wrap = desc.wrap;
    if (lifetime < FLT_MAX && desc.length >= lifetime)
        flags |= kFlag_DetachOnExpiry;
    const int strips = std::clamp(desc.strips, 1, 7);
    flags = uint16_t((flags & ~kFlag_StripsMask) | (strips << kStripsShift));

    // Texture (none with FX.Trail.NoTexture; a missing one falls back to a
    // default texture). Repeating textures clamp across the ribbon.
    agl::AglTexture* texture = nullptr;
    if (g_fXTrailNoTexture.Get() == 0) {
        texture = agl::FindTexture(desc.texture);
        if (texture && wrap > 1.0f)
            texture->SetWrap(uint16_t(agl::gpu::TextureWrap::ClampToEdge), uint16_t(agl::gpu::TextureWrap::Wrap),
                             uint16_t(agl::gpu::TextureWrap::Wrap));
    }
    if (!texture)
        texture = agl::GetDefaultTexture(g_fXTrailNoTexture.Get() == 2 ? agl::kAglTex_White : agl::kAglTex_White2);
    material = agl::CreateSpriteMaterial(texture);

    switch (desc.blendMode) {
    case 4:   // subtractive
        material->blendEnable = true;
        material->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
        material->blendEquation = agl::gpu::BlendEquation::ReverseSubtract;
        material->blendDst = agl::gpu::BlendFactor::One;
        break;
    case 3:   // additive
        material->blendEnable = true;
        material->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
        material->blendEquation = agl::gpu::BlendEquation::Add;
        material->blendDst = agl::gpu::BlendFactor::One;
        break;
    case 2:   // alpha blended
        material->blendEnable = true;
        material->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
        material->blendEquation = agl::gpu::BlendEquation::Add;
        material->blendDst = agl::gpu::BlendFactor::OneMinusSrcAlpha;
        break;
    case 1:   // blending on, replacing
        material->blendEnable = true;
        material->blendSrc = agl::gpu::BlendFactor::One;
        material->blendEquation = agl::gpu::BlendEquation::Add;
        material->blendDst = agl::gpu::BlendFactor::Zero;
        break;
    case 0:   // opaque
        material->blendEnable = false;
        material->blendSrc = agl::gpu::BlendFactor::One;
        material->blendEquation = agl::gpu::BlendEquation::Add;
        material->blendDst = agl::gpu::BlendFactor::Zero;
        break;
    default:
        break;
    }
    material->depthTest = false;   // no depth writes (see AglDrawBucket)
    material->cullFrontFace = 0;   // double sided
    if (desc.noDepthTest)
        material->depthFunc = agl::gpu::CompareFunc::Always;

    // Ring size: the trail length in samples, 2..576.
    const float wanted = desc.length >= 0.0f ? desc.length / frameInterval : float(kMaxPoints);
    capacity = uint16_t(std::clamp<int>(uint16_t(int64_t(wanted)), 2, kMaxPoints));
    points = static_cast<Point*>(ape::BucketAlloc(sizeof(Point) * capacity));

    if (ape::world::ApeSkeleton* skeleton = attachedTo->GetSkeleton()) {
        boneIndex[0] = int16_t(skeleton->FindBone(desc.bones[0]));
        boneIndex[1] = int16_t(skeleton->FindBone(desc.bones[1]));
    }
    for (int e = 0; e < 2; ++e) {
        if (boneIndex[e] < 0)
            boneObject[e] = FindInHierarchy(attachedTo, desc.bones[e]);
    }

    // First sample: both edges at the current pose.
    const ape::Matrix34 world = attachedTo->GetWorld();
    for (int e = 0; e < 2; ++e) {
        ape::Matrix34 frame;
        ape::Vec3 scale;
        ape::Matrix34Decompose(EdgeFrame(world, e), frame, scale);
        ape::QuatFromMatrix34(rotations[e], frame);
        pivotPositions[e] = ScaledPoint(pivots[e], scale, frame);
        points[0].edge[e] = PlaceEdgePoint(offsets[e], scale, frame);
        points[0].edge[e].w = 0.0f;
    }
    edgeSpeed[0] = 0.0f;
    edgeSpeed[1] = 0.0f;
    for (int e = 0; e < 2; ++e)
        hints[e] = desc.hints[e];
    end = 1;
    if (!IsZero(hints[0]))
        flags |= kFlag_Hint0;
    if (!IsZero(hints[1]))
        flags |= kFlag_Hint1;

    attachedTo->AddRef();
    for (ape::world::ApeObj* object : boneObject) {
        if (object)
            object->AddRef();
    }
}

// @func 0x002F2294 FxTrailEffect::~FxTrailEffect
// @func 0x002F23A0 FxTrailEffect::~FxTrailEffect (deleting)
// NOTE: the console tests the two bone objects crosswise (each one is
// released when the other is set); both are released when set here.
FxTrailEffect::~FxTrailEffect()
{
    if (!(flags & kFlag_Detached)) {
        for (ape::world::ApeObj* object : boneObject) {
            if (object)
                object->Release();
        }
        attachedTo->Release();
    }
    material->Release();
    ape::BucketFree(points, sizeof(Point) * capacity);
}

// @func 0x002F24D0 FxTrailEffect::Detach
void FxTrailEffect::Detach()
{
    if (flags & kFlag_Detached)
        return;
    lifetime = float(capacity) * frameInterval;
    if (flags & kFlag_ObjectSpace) {
        const ape::Matrix44 world = ToMatrix44(attachedTo->GetWorld());
        for (uint16_t i = start; i != end;) {
            ape::Vec4MulMatrix44InPlace(points[i].edge[0], world);
            ape::Vec4MulMatrix44InPlace(points[i].edge[1], world);
            if (++i == capacity)
                i = 0;
        }
        flags &= uint16_t(~kFlag_ObjectSpace);
    }
    for (ape::world::ApeObj* object : boneObject) {
        if (object)
            object->Release();
    }
    attachedTo->Release();
    flags |= kFlag_Detached;
}

void FxTrailEffect::PushPoint(const ape::Vec3& a, const ape::Vec3& b)
{
    points[end].edge[0] = {a.x, a.y, a.z, 1.0f};
    points[end].edge[1] = {b.x, b.y, b.z, 1.0f};
    if (++end >= capacity)
        end = 0;
    if (end == start)
        ++start;
    if (start >= capacity)
        start = 0;
}

namespace {

ape::Vec3 Sub3(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f};
}
ape::Vec3 Cross3(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
float Dot3(const ape::Vec3& a, const ape::Vec3& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
ape::Vec3 Lerp3(const ape::Vec3& a, const ape::Vec3& b, float t)
{
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 0.0f};
}

// Spherical interpolation from one bone rotation to the next, set up once per
// update and evaluated for every intermediate sample.
struct TrailSlerp {
    ape::Quat from{};
    ape::Quat perp{};   // unit quaternion orthogonal to `from`, towards the target
    float angle = 0.0f;

    TrailSlerp() = default;
    // Takes the short way from `from` to `to`, unless `hinted` and the bone
    // turned by at least the hint angle with its edge swinging against
    // `hint` (both world directions): then it goes round the other side.
    TrailSlerp(const ape::Quat& fromRotation, ape::Quat to, bool hinted, const ape::Vec3& swing,
               const ape::Vec3& hint)
        : from(fromRotation)
    {
        float cosAngle = from.x * to.x + from.y * to.y + from.z * to.z + from.w * to.w;
        if (cosAngle < 0.0f) {
            to = {-to.x, -to.y, -to.z, -to.w};
            cosAngle = -cosAngle;
        }
        angle = std::acos(std::max(-1.0f, std::min(cosAngle, 1.0f)));
        if (hinted && angle >= g_fXTrailHintAngleMin.Get() * kDegToRad && Dot3(hint, swing) < 0.0f) {
            to = {-to.x, -to.y, -to.z, -to.w};
            cosAngle = -cosAngle;
            angle = kPi - angle;
        }
        perp = {to.x - from.x * cosAngle, to.y - from.y * cosAngle, to.z - from.z * cosAngle,
                to.w - from.w * cosAngle};
        if (angle >= kTrailEpsilon) {
            const float inv = 1.0f / std::sqrt(perp.x * perp.x + perp.y * perp.y + perp.z * perp.z + perp.w * perp.w);
            perp = {perp.x * inv, perp.y * inv, perp.z * inv, perp.w * inv};
        }
    }

    ape::Quat At(float t) const
    {
        const float c = ape::FastCos(t * angle);
        const float s = ape::FastSin(t * angle);
        return {from.x * c + perp.x * s, from.y * c + perp.y * s, from.z * c + perp.z * s, from.w * c + perp.w * s};
    }

    static constexpr float kDegToRad = 0.0174533f;
    static constexpr float kPi = 3.14159f;
};

} // namespace

// @func 0x002F27D0 FxTrailEffect::Slot2
// Samples the two edges at the trail frame rate. While attached, every
// sample between the last update and this one gets its own pose: the bone
// rotation slerped from the previous one (the way the hints ask) and the
// pivot moved linearly, so fast swings still make a smooth ribbon. Each
// edge's travel per sample may change by at most pointAccel, and a point's
// alpha weight grows with that travel (alphaSteps) and falls off over the
// last fadeTime seconds of a finite trail.
void FxTrailEffect::Slot2(float dt)
{
    stepTime += dt;
    int steps = int(stepTime / frameInterval);
    stepTime -= float(steps) * frameInterval;

    if (lifetime <= 0.0f) {
        // Expired: drop one point per sample and end once the ring is empty.
        for (; steps > 0; --steps) {
            if (++start >= capacity)
                start = 0;
            if (start == end) {
                Stop();
                return;
            }
        }
        return;
    }

    if (!(flags & kFlag_Detached) && attachedTo && !attachedTo->IsVisible() && !(flags & kFlag_KeepWhenHidden))
        Detach();

    const uint16_t last = uint16_t((end > 0 ? end : capacity) - 1);
    ape::Vec3 previous[2];
    for (int e = 0; e < 2; ++e) {
        const ape::Vec4& p = points[last].edge[e];
        previous[e] = {p.x, p.y, p.z, 0.0f};
    }
    if (flags & kFlag_Detached) {
        // The trail stays where it was let go and runs out its life.
        sampleCount += uint32_t(steps);
        for (; steps > 0; --steps)
            PushPoint(previous[0], previous[1]);
        lifetime -= dt;
        return;
    }

    // The current pose of both edges.
    attachedTo->UpdateWorld(false, false);
    const ape::Matrix34 world = attachedTo->GetWorld();
    ape::Matrix34 frame[2];
    ape::Vec3 scale[2];
    ape::Quat rotation[2];
    ape::Vec3 pivot[2];
    for (int e = 0; e < 2; ++e) {
        ape::Matrix34Decompose(EdgeFrame(world, e), frame[e], scale[e]);
        ape::QuatFromMatrix34(rotation[e], frame[e]);
        pivot[e] = ScaledPoint(pivots[e], scale[e], frame[e]);
    }

    // How each edge swung about its pivot since the last update (arm from
    // the pivot to the edge point, old pose against new), and the hint
    // directions in world space; together they pick the slerp direction.
    TrailSlerp slerp[2];
    for (int e = 0; e < 2; ++e) {
        const ape::Vec3 arm = Sub3(offsets[e], pivots[e]);
        ape::Matrix34 oldFrame;
        ape::Matrix34FromQuat(oldFrame, rotations[e], pivotPositions[e]);
        const ape::Vec3 oldArm = Sub3(ScaledPoint(arm, scale[e], oldFrame), pivotPositions[e]);
        const ape::Vec4 edgePoint = PlaceEdgePoint(offsets[e], scale[e], frame[e]);
        const ape::Vec3 newArm = Sub3({edgePoint.x, edgePoint.y, edgePoint.z, 0.0f}, pivot[e]);
        ape::Vec3 hint = hints[e];
        ape::Matrix34RotateVectorInPlace(hint, world);
        const bool hinted = (flags & (e == 0 ? kFlag_Hint0 : kFlag_Hint1)) != 0;
        slerp[e] = TrailSlerp(rotations[e], rotation[e], hinted, Cross3(oldArm, newArm), hint);
        rotations[e] = rotation[e];
    }

    // Alpha fade over the end of a finite trail.
    const float stepFraction = steps != 0 ? 1.0f / float(steps) : 1.0f;
    float fade = 1.0f;
    float fadeStep = 0.0f;
    if (std::max(lifetime - dt, 0.0f) < fadeTime) {
        fade = lifetime / fadeTime;
        fadeStep = -(stepFraction * dt) / fadeTime;
    }

    float t = 0.0f;
    for (; steps > 0; --steps) {
        fade += fadeStep;
        const float alpha = std::max(0.0f, std::min(fade, 1.0f));
        t += stepFraction;
        for (int e = 0; e < 2; ++e) {
            ape::Matrix34 sampleFrame;
            ape::Matrix34FromQuat(sampleFrame, slerp[e].At(t), Lerp3(pivotPositions[e], pivot[e], t));
            const ape::Vec3 p = ScaledPoint(Sub3(offsets[e], pivots[e]), scale[e], sampleFrame);

            // Travel per sample, its change limited to pointAccel.
            float change = ape::Vec3Length(Sub3(p, previous[e])) - edgeSpeed[e];
            const float size = std::fabs(change);
            if (size > pointAccel)
                change *= pointAccel / size;
            edgeSpeed[e] += change;
            previous[e] = p;

            const float weight = std::min(edgeSpeed[e] * alphaSteps, 1.0f) * alpha;
            points[end].edge[e] = {p.x, p.y, p.z, weight};
        }
        if (++end >= capacity)
            end = 0;
        if (end == start)
            ++start;
        if (start >= capacity)
            start = 0;
    }
    for (int e = 0; e < 2; ++e)
        pivotPositions[e] = pivot[e];

    lifetime -= dt;
    if (!(flags & kFlag_Detached) && (flags & kFlag_DetachOnExpiry) && lifetime < 0.0f)
        Detach();
}

// @func 0x002F3C60 FxTrailEffect::Update
void FxTrailEffect::Update()
{
    const uint16_t count = PointCount();
    if (count < 2)
        return;
    agl::AglDrawList& list = *g_game->frameRing->current;
    const int strips = StripCount();
    if (!list.HasRoomFor(uint32_t(strips) * 2 * count))
        return;
    list.SetMaterial(material, 0);
    list.SetWorldMatrix((flags & kFlag_ObjectSpace) ? attachedTo->GetWorld() : ape::world::kWorldIdentity, 0);

    // Alpha falls linearly from the newest point to the oldest; a trail
    // running out its life starts lower as it empties.
    const float headAlpha = lifetime >= 0.0f ? 1.0f : float(count) / float(capacity);
    const float alphaStep = 1.0f / float(capacity - 1);
    const float vStep = wrap / float(capacity);
    const float vStart = -float(sampleCount) / float(capacity);
    const float baseAlpha = float(color[3]);

    for (int strip = 0; strip < strips; ++strip) {
        // Strip between fractions t0 and t1 of the way from edge 1 to edge 0.
        const float t0 = float(strip) / float(strips);
        const float t1 = float(strip + 1) / float(strips);
        agl::AglDrawPrimitive primitive;
        list.AllocPrimitive(&primitive, uint8_t(agl::gpu::PrimitiveType::TriangleStrip), uint32_t(count) * 2, 0);
        agl::AglDrawVertex* vertex = primitive.vertices;
        float alpha = headAlpha;
        float v = vStart;
        int i = end - 1 >= 0 ? end - 1 : capacity - 1;
        for (;;) {
            const ape::Vec4& a = points[i].edge[0];
            const ape::Vec4& b = points[i].edge[1];
            const float weight = alpha * baseAlpha;
            const float t[2] = {t0, t1};
            for (float f : t) {
                vertex->position[0] = a.x * f + b.x * (1.0f - f);
                vertex->position[1] = a.y * f + b.y * (1.0f - f);
                vertex->position[2] = a.z * f + b.z * (1.0f - f);
                vertex->color[0] = color[0];
                vertex->color[1] = color[1];
                vertex->color[2] = color[2];
                vertex->color[3] = uint8_t(int64_t(weight * a.w * f + (1.0f - f) * weight * b.w));
                vertex->uv[0] = f;
                vertex->uv[1] = v;
                ++vertex;
            }
            v += vStep;
            alpha -= alphaStep;
            if (i == start)
                break;
            if (--i < 0)
                i = capacity - 1;
        }
        list.EndPrimitive();
    }

    // Debug outline: along edge 0 from the oldest point, back along edge 1
    // and closed at the first point.
    if (!g_fXTrailOutlineEnable.Get())
        return;
    const uint32_t outlineCount = uint32_t(count) * 2 + 1;
    if (!list.HasRoomFor(outlineCount))
        return;
    const ape::xml::Color8 outline = g_fXTrailOutlineColor.Get();
    agl::AglDrawPrimitive primitive;
    list.AllocPrimitive(&primitive, uint8_t(agl::gpu::PrimitiveType::LineStrip), outlineCount, 0);
    agl::AglDrawVertex* vertex = primitive.vertices;
    auto put = [&](const ape::Vec4& p) {
        vertex->position[0] = p.x;
        vertex->position[1] = p.y;
        vertex->position[2] = p.z;
        vertex->color[0] = outline.r;
        vertex->color[1] = outline.g;
        vertex->color[2] = outline.b;
        vertex->color[3] = outline.a;
        ++vertex;
    };
    for (uint16_t i = start; i != end;) {
        put(points[i].edge[0]);
        if (++i == capacity)
            i = 0;
    }
    for (int i = end - 1 >= 0 ? end - 1 : capacity - 1;; ) {
        put(points[i].edge[1]);
        if (i == start)
            break;
        if (--i < 0)
            i = capacity - 1;
    }
    put(points[start].edge[0]);
    list.EndPrimitive();
}

// ===========================================================================
// Geometry display

// @func 0x002EC920 FxGeoDisplayEffect::FxGeoDisplayEffect
FxGeoDisplayEffect::FxGeoDisplayEffect(const FxEffectDesc& baseDesc)
{
    const auto& desc = static_cast<const FxGeoDisplayDesc&>(baseDesc);
    value = desc.timeScale;
    entity = desc.entity;
    if (entity)
        entity->AddRef();
    if (desc.geomDefName) {
        geomDef = ape::world::FindDef(ape::HashNameNoCase(desc.geomDefName), ape::world::kObjType_GeomDef);
        if (geomDef)
            CopyMesh(geomDef);
        // else: "Fail to find geo def %s for FXAnimControlGeoDisplay!" (release build: silent)
    }
    if (desc.offset) {
        offset = *desc.offset;
    } else {
        offset = {};
        offset.xAxis.x = offset.yAxis.y = offset.zAxis.z = 1.0f;
    }
    if (desc.boneName && entity && entity->object) {
        if (ape::world::ApeSkeleton* skeleton = entity->object->GetSkeleton()) {
            const int index = skeleton->FindBone(ape::HashNameNoCase(desc.boneName));
            if (index >= 0) {
                boneFlag = desc.boneFlag;
                bone = &skeleton->bones[index];
            }
            // else: "Fail to find bone (%s) from entity (%s)"
        }
    }
}

namespace {

// The effect's copy of a mesh vertex (32 bytes).
struct FxGeoVertex {
    float position[3];
    float pad;
    uint8_t color[4];
    float uv[2];
    float pad2;
};
static_assert(sizeof(FxGeoVertex) == 32, "geometry display vertices are 32 bytes");

} // namespace

// The triangle list is ordered by the distance of each triangle's centre
// from the mesh origin, so revealing a share of the triangles grows the
// shape outwards.
// @func 0x002EC2F8 FxGeoDisplayEffect::CopyMesh
void FxGeoDisplayEffect::CopyMesh(ape::world::ApeDef* def)
{
    auto* geom = static_cast<ape::world::ApeGeomDef*>(def);
    auto* topology = reinterpret_cast<agl::AglTopology*>(geom->m_lods[0].mesh);
    const agl::AglSubMesh* mesh = topology ? topology->meshes[0].mesh : nullptr;
    if (!mesh)
        return;

    vertexCount = mesh->vertexCount;
    auto* out = static_cast<FxGeoVertex*>(std::malloc(sizeof(FxGeoVertex) * vertexCount));
    vertices = out;
    const agl::AglVertexDecl* decl = mesh->vertexDecl;
    const agl::AglVertexStream* position = agl::FindVertexStream(decl->streams, 0, 0);
    const agl::AglVertexStream* color = agl::FindVertexStream(decl->streams, 3, 0);
    const agl::AglVertexStream* uv = agl::FindVertexStream(decl->streams, 8, 0);
    const auto* in = static_cast<const uint8_t*>(mesh->vertices.data);
    for (uint32_t i = 0; i < vertexCount; ++i, in += decl->stride) {
        std::memcpy(out[i].position, in + position->offset, sizeof(out[i].position));
        std::memcpy(out[i].color, in + color->offset, sizeof(out[i].color));
        std::memcpy(out[i].uv, in + uv->offset, sizeof(out[i].uv));
    }

    // The strip's triangles, sorted by the squared distance of their centre.
    stripLength = mesh->indexCount;
    const uint32_t triangleCount = stripLength > 2 ? stripLength - 2 : 0;
    indices = static_cast<uint16_t*>(std::malloc(sizeof(uint16_t) * 3 * triangleCount));
    const auto* strip = static_cast<const uint16_t*>(mesh->indices.data);
    std::vector<std::pair<float, uint32_t>> order;
    order.reserve(triangleCount);
    for (uint32_t t = 0; t < triangleCount; ++t) {
        float centre[3];
        for (int c = 0; c < 3; ++c)
            centre[c] = (out[strip[t]].position[c] + out[strip[t + 1]].position[c] + out[strip[t + 2]].position[c]) / 3.0f;
        order.emplace_back(centre[0] * centre[0] + centre[1] * centre[1] + centre[2] * centre[2], t);
    }
    std::stable_sort(order.begin(), order.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    for (uint32_t i = 0; i < triangleCount; ++i) {
        const uint32_t t = order[i].second;
        indices[i * 3 + 0] = strip[t];
        indices[i * 3 + 1] = strip[t + 1];
        indices[i * 3 + 2] = strip[t + 2];
    }
}

// @func 0x002ECC14 FxGeoDisplayEffect::~FxGeoDisplayEffect
// @func 0x002ECCB8 FxGeoDisplayEffect::~FxGeoDisplayEffect (deleting)
FxGeoDisplayEffect::~FxGeoDisplayEffect()
{
    if (entity)
        entity->Release(false);
    std::free(vertices);
    vertices = nullptr;
    std::free(indices);
    indices = nullptr;
}

// @func 0x002ECD78 FxGeoDisplayEffect::Slot2
void FxGeoDisplayEffect::Slot2(float)
{
    const auto* combat = static_cast<const components::CombatComponent*>(entity::EntityComponent03(entity));
    if ((combat->field_28 & 0x80000000u) != 0) {
        if (clearFrames < 3) {
            ++clearFrames;
            reveal = 0.0f;
        }
    } else {
        reveal = 0.0f;
        clearFrames = 0;
    }
}

// @func 0x002ECE10 FxGeoDisplayEffect::Update
void FxGeoDisplayEffect::Update()
{
    if (!entity || !geomDef)
        return;
    const int count = int(float(int(stripLength) - 2) * reveal);
    if (count < 1)
        return;

    // One alpha blended, double sided material without depth writes shared
    // by every geometry display (0x01068B70, created on first use).
    static agl::AglMaterial* s_material = nullptr;
    if (!s_material)
        s_material = agl::CreateSpriteMaterial(agl::GetDefaultTexture(agl::kAglTex_White));
    s_material->blendEnable = true;
    s_material->blendSrc = agl::gpu::BlendFactor::SrcAlpha;
    s_material->blendEquation = agl::gpu::BlendEquation::Add;
    s_material->blendDst = agl::gpu::BlendFactor::OneMinusSrcAlpha;
    s_material->cullFrontFace = 0;
    s_material->depthTest = false;

    agl::AglDrawList& list = *g_game->frameRing->current;
    list.SetMaterial(s_material, 0);

    // The offset placed on the bone (its model frame carried by the entity,
    // at the entity's position when boneFlag is set) or on the entity.
    ape::Matrix34 frame = entity->transform;
    if (bone) {
        ape::Matrix34 boneFrame = *bone->model;
        ape::Matrix34PostMultiply(boneFrame, entity->transform);
        if (boneFlag)
            boneFrame.translation = entity->transform.translation;
        frame = boneFrame;
    }
    ape::Matrix34 world = offset;
    ape::Matrix34PostMultiply(world, frame);
    list.SetWorldMatrix(world, 0);

    auto* geom = static_cast<ape::world::ApeGeomDef*>(geomDef);
    const auto* topology = reinterpret_cast<const agl::AglTopology*>(geom->m_lods[0].mesh);
    list.SetTexture(topology->meshes[0].material->textures[0], 0, 0);

    agl::AglDrawPrimitive primitive;
    list.AllocPrimitive(&primitive, uint8_t(agl::gpu::PrimitiveType::Triangles), uint32_t(count) * 3, 0);
    const auto* source = static_cast<const FxGeoVertex*>(vertices);
    agl::AglDrawVertex* out = primitive.vertices;
    for (int i = 0; i < count * 3; ++i, ++out) {
        const FxGeoVertex& v = source[indices[i]];
        out->position[0] = v.position[0];
        out->position[1] = v.position[1];
        out->position[2] = v.position[2];
        out->uv[0] = v.uv[0];
        out->uv[1] = v.uv[1];
        // The console's colour constant 0x01164CA0 is white.
        out->color[0] = out->color[1] = out->color[2] = out->color[3] = 0xFF;
    }
    list.EndPrimitive();
}

// @func 0x002ED6F4 FxDelayEffect::FxDelayEffect
FxDelayEffect::FxDelayEffect(const FxDelayDesc& desc)
{
    value = desc.timeScale;
    for (int i = 0; i < kMaxCopies; ++i)
        copySettings[i] = desc.copies[i];
    copyCount = uint8_t(desc.copyCount & 0x1F);
    hideOriginal = desc.hideOriginal;
    ownGeometry = desc.ownGeometry;
    attachedTo = desc.object;
    if (attachedTo) {
        attachedTo->AddRef();
        if (ape::world::ApeSkeleton* skeleton = attachedTo->GetSkeleton())
            boneCount = skeleton->numBones;
        if (hideOriginal)
            attachedTo->SetVisible(false, false);
        source = attachedTo;
        // Another object may stand in for the copies when its skeleton
        // matches (NOTE: a mismatch only fed a compiled-out warning).
        if (desc.source) {
            ape::world::ApeSkeleton* skeleton = desc.source->GetSkeleton();
            if (skeleton && skeleton->numBones == boneCount)
                source = desc.source;
        }
        source->AddRef();
        if (ownGeometry && source->GetType() == ape::world::kObjType_GeomInstance) {
            auto* def = static_cast<ape::world::ApeGeomDef*>(source->GetDef());
            ownDef = def->Clone();
            ownDef->SetName("", true);
            // NOTE: the console clears byte +0x0B of the block each LOD
            // topology points at (+0x5C); its meaning is unknown and the
            // port's topology does not model it.
        }
    }
    historySize = desc.historySize ? desc.historySize : 1;
    transforms.assign(historySize, ape::Matrix34{});
    poses.assign(size_t(historySize) * boneCount, ape::Matrix34{});
    times.assign(historySize, 0.0f);
    CreateCopies();
}

// @func 0x002ED468 FxDelayEffect::CreateCopies
void FxDelayEffect::CreateCopies()
{
    for (ape::world::ApeObj*& copy : copies) {
        if (copy) {
            copy->Release();
            copy = nullptr;
        }
    }
    if (source) {
        for (int i = 0; i < copyCount; ++i) {
            ape::world::ApeObj* copy =
                ownDef ? ape::world::CreateGeomInstance(ownDef, false) : source->Clone(ape::world::kClone_04 | ape::world::kClone_NoProcAnim);
            if (!copy)
                continue;
            copy->SetName(ape::TempFormat("FXDly%02d_%s", i + 1, source->GetName()), true);
            copy->SetVisible(false, false);
            copy->VirtualSlot13(uint8_t(int(copySettings[i].alpha * 255.0f) & 0xFF), false);
            if (copy->GetType() >= ape::world::kObjType_FirstInstance &&
                copy->GetType() < ape::world::kObjType_EndRenderable) {
                auto* render = static_cast<ape::world::ApeRenderObj*>(copy);
                if (render->m_flags142 & 0x80) {
                    render->m_flags142 &= uint8_t(~0x80);
                    render->OnBoundsChanged();
                }
            }
            copies[i] = copy;
        }
    }
    writeIndex = 0;
    oldestIndex = 0;
    elapsed = 0.0f;
}

// @func 0x002EDB10 FxDelayEffect::~FxDelayEffect
// @func 0x002EDCA8 FxDelayEffect::~FxDelayEffect (deleting)
FxDelayEffect::~FxDelayEffect()
{
    for (int i = 0; i < copyCount; ++i) {
        if (copies[i])
            copies[i]->Release();
    }
    if (!attachedTo)
        return;
    if (ownDef)
        ownDef->Release();
    source->Release();
    if (hideOriginal)
        attachedTo->SetVisible(true, false);
    attachedTo->Release();
}

// @func 0x002EDCF0 FxDelayEffect::Slot2
void FxDelayEffect::Slot2(float dt)
{
    elapsed += dt;
    times[writeIndex] = elapsed;
    if (source) {
        transforms[writeIndex] = source->GetLocal();
        if (ape::world::ApeSkeleton* skeleton = source->GetSkeleton()) {
            for (uint16_t b = 0; b < boneCount; ++b)
                poses[size_t(writeIndex) * boneCount + b] = *skeleton->bones[b].local;
        }
    }
    if (++writeIndex >= historySize)
        writeIndex = 0;
    if (writeIndex == oldestIndex)
        ++oldestIndex;
    if (oldestIndex >= historySize)
        oldestIndex = 0;

    for (int i = 0; i < copyCount; ++i) {
        ape::world::ApeObj* copy = copies[i];
        if (!copy)
            continue;
        // The newest record at least `delay` old (or the oldest one).
        const float target = elapsed - copySettings[i].delay;
        int index = int(writeIndex) - 1;
        float time = 0.0f;
        for (;;) {
            if (index < 0)
                index = historySize - 1;
            time = times[index];
            if (time <= target || index == oldestIndex)
                break;
            --index;
        }
        if (time > target)
            continue;
        copy->SetLocal(transforms[index]);
        copy->MarkDirty();
        if (boneCount) {
            if (ape::world::ApeSkeleton* skeleton = copy->GetSkeleton()) {
                for (uint16_t b = 0; b < boneCount; ++b)
                    *skeleton->bones[b].local = poses[size_t(index) * boneCount + b];
                skeleton->flags |= ape::world::kSkelFlag_Dirty;
            }
        }
        copy->MarkDirty();
        copy->SetVisible(true, false);
    }
}

// @func 0x00767AB0 FxDelayEffect::KillIfAttachedTo
void FxDelayEffect::KillIfAttachedTo(ape::world::ApeObj* object)
{
    if (attachedTo == object)
        Stop();
}
// @func 0x00767AF8 FxDelayEffect::SetValueIfAttachedTo
void FxDelayEffect::SetValueIfAttachedTo(ape::world::ApeObj* object, float newValue)
{
    if (attachedTo == object)
        value = newValue;
}

// @func 0x00767B0C FxTrailEffect::KillIfAttachedTo
void FxTrailEffect::KillIfAttachedTo(ape::world::ApeObj* object)
{
    if (attachedTo == object)
        Stop();
}
// @func 0x00767B54 FxTrailEffect::SetValueIfAttachedTo
void FxTrailEffect::SetValueIfAttachedTo(ape::world::ApeObj* object, float newValue)
{
    if (attachedTo == object)
        value = newValue;
}

// ===========================================================================
// Motion trail

// @func 0x002F0CD8 FxMotionTrailEffect::FxMotionTrailEffect
FxMotionTrailEffect::FxMotionTrailEffect(const FxMotionTrailDesc& desc)
{
    value = desc.timeScale;
    attachedTo = desc.object;
    if (attachedTo) {
        attachedTo->AddRef();
        if (agl::AglMotionTrailEffect* trail = MainViewMotionTrail()) {
            float step = desc.timeStep;
            if (trail->field_1C < step)
                step = trail->field_1C;
            if (step < trail->field_18)
                step = trail->field_18;
            trail->timeStep = step;
            for (int i = 0; i < 3; ++i)
                trail->tint[i] = desc.tint[i];
            trail->tint[3] = desc.alpha;
            for (int i = 0; i < 4; ++i)
                trail->field_70[i] = desc.params[i];
            trail->field_80 = desc.params[4];
            trail->field_84 = desc.params[5];
            trail->field_88 = desc.distance * desc.distance;
        }
        g_motionTrailDirty = true;
        g_motionTrailEnabled = true;
    }
    drawHidden = desc.drawHidden;
    children = desc.children;
}

// @func 0x002F457C FxMotionTrailEffect::~FxMotionTrailEffect
// @func 0x002F45E8 FxMotionTrailEffect::~FxMotionTrailEffect (deleting)
FxMotionTrailEffect::~FxMotionTrailEffect()
{
    if (attachedTo)
        attachedTo->Release();
}

// @func 0x002F466C FxMotionTrailEffect::QueueObject
void FxMotionTrailEffect::QueueObject(ape::world::ApeObj* object)
{
    if ((object->IsVisible() || drawHidden) && !HasNoMotionTrailMaterial(object))
        QueueMotionTrailDraw(object);
    if (!children)
        return;
    for (ape::world::ApeObj* child = object->GetFirstChild(); child;) {
        ape::world::ApeObj* next = child->GetNextSibling();
        if (child->GetType() == ape::world::kObjType_GeomInstance)
            QueueObject(child);
        child = next;
    }
}

// @func 0x002F47C4 FxMotionTrailEffect::Update
void FxMotionTrailEffect::Update()
{
    QueueObject(attachedTo);
}

// @func 0x002F47E8 FxMotionTrailEffect::Stop
void FxMotionTrailEffect::Stop()
{
    if (attachedTo) {
        g_motionTrailDirty = true;
        g_motionTrailEnabled = false;
    }
    finished = true;
}

// @func 0x00767B68 FxMotionTrailEffect::KillIfAttachedTo
void FxMotionTrailEffect::KillIfAttachedTo(ape::world::ApeObj* object)
{
    if (attachedTo == object)
        Stop();
}
// @func 0x00767BB0 FxMotionTrailEffect::SetValueIfAttachedTo
void FxMotionTrailEffect::SetValueIfAttachedTo(ape::world::ApeObj* object, float newValue)
{
    if (attachedTo == object)
        value = newValue;
}

// @func 0x002F481C ApplyMotionTrailState
void ApplyMotionTrailState()
{
    if (!g_motionTrailDirty)
        return;
    if (agl::AglMotionTrailEffect* trail = MainViewMotionTrail())
        trail->SetEnabled(g_motionTrailEnabled);
    g_motionTrailDirty = false;
}

namespace {

// Render-thread side of QueueMotionTrailDraw: the object's lights are
// brought up to date before it is drawn into the mask.
// @func 0x005A1548 DrawObjectIntoMotionTrailMask
void DrawObjectIntoMotionTrailMask(void* arg)
{
    auto* object = static_cast<ape::world::ApeRenderObj*>(arg);
    ape::world::UpdateLightLinks();
    ape::world::UpdateObjectLightLink(object);
    ape::world::DrawMotionTrailMask(object);
}

} // namespace

// Records the mask draw in the call buffer of the open render pass.
void QueueMotionTrailDraw(ape::world::ApeObj* object)
{
    FrameBufferPair* buffers = g_game ? g_game->openPassBuffers : nullptr;
    if (!buffers || !buffers->current)
        return;
    buffers->current->Push(&DrawObjectIntoMotionTrailMask, static_cast<ape::world::ApeRenderObj*>(object));
}

} // namespace game
} // namespace sly
