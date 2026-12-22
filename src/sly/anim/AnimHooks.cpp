// openTIT - Havok Animation calls made by the animation layer. Havok is
// middleware and not ported: each stub stands for the call named in
// AnimHavok.h and does what the console would do with no Havok objects.
#include "sly/anim/AnimHavok.h"
#include "middleware/havok/hkFieldAccessors.h"
#include "sly/anim/AnimStream.h"
#include "ape/math/ApeMatrixOps.h"
#include "sly/anim/AnimController.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sly {
namespace anim {

namespace {

// -- small hkQsTransform helpers ------------------------------------------------

float Dot4(const ape::Vec4& a, const ape::Vec4& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }

void NormalizeQuat(ape::Vec4& q)
{
    const float len2 = Dot4(q, q);
    if (len2 > 1e-12f) {
        const float inv = 1.0f / std::sqrt(len2);
        q.x *= inv; q.y *= inv; q.z *= inv; q.w *= inv;
    } else {
        q = {0.0f, 0.0f, 0.0f, 1.0f};
    }
}

// a * b (apply b, then a).
ape::Vec4 MulQuat(const ape::Vec4& a, const ape::Vec4& b)
{
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

// Weighted accumulation of transforms (Havok's blending: translations and
// scales are averaged, rotations summed in one hemisphere and renormalised).
struct BlendAccumulator {
    HkQsTransform sum;
    float weight = 0.0f;

    void Clear()
    {
        sum.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        sum.rotation = {0.0f, 0.0f, 0.0f, 0.0f};
        sum.scale = {0.0f, 0.0f, 0.0f, 0.0f};
        weight = 0.0f;
    }
    void Add(const HkQsTransform& t, float w)
    {
        sum.translation.x += t.translation.x * w;
        sum.translation.y += t.translation.y * w;
        sum.translation.z += t.translation.z * w;
        const float sign = Dot4(sum.rotation, t.rotation) < 0.0f ? -w : w;
        sum.rotation.x += t.rotation.x * sign;
        sum.rotation.y += t.rotation.y * sign;
        sum.rotation.z += t.rotation.z * sign;
        sum.rotation.w += t.rotation.w * sign;
        sum.scale.x += t.scale.x * w;
        sum.scale.y += t.scale.y * w;
        sum.scale.z += t.scale.z * w;
        weight += w;
    }
    HkQsTransform Result() const
    {
        HkQsTransform out = sum;
        const float inv = 1.0f / weight;
        out.translation.x *= inv; out.translation.y *= inv; out.translation.z *= inv;
        out.scale.x *= inv; out.scale.y *= inv; out.scale.z *= inv;
        NormalizeQuat(out.rotation);
        return out;
    }
};

// Blends `delta` (an additive clip's sample) onto `base` with weight `w`.
void ApplyAdditive(HkQsTransform& base, const HkQsTransform& delta, float w)
{
    base.translation.x += delta.translation.x * w;
    base.translation.y += delta.translation.y * w;
    base.translation.z += delta.translation.z * w;
    ape::Vec4 rot = delta.rotation;
    if (rot.w < 0.0f) { rot.x = -rot.x; rot.y = -rot.y; rot.z = -rot.z; rot.w = -rot.w; }
    // nlerp from identity
    rot = {rot.x * w, rot.y * w, rot.z * w, 1.0f - w + rot.w * w};
    NormalizeQuat(rot);
    base.rotation = MulQuat(rot, base.rotation);
    NormalizeQuat(base.rotation);
    base.scale.x *= 1.0f + (delta.scale.x - 1.0f) * w;
    base.scale.y *= 1.0f + (delta.scale.y - 1.0f) * w;
    base.scale.z *= 1.0f + (delta.scale.z - 1.0f) * w;
}

void LerpTransform(const HkQsTransform& a, const HkQsTransform& b, float t, HkQsTransform& out)
{
    const float s = 1.0f - t;
    out.translation = {a.translation.x * s + b.translation.x * t, a.translation.y * s + b.translation.y * t,
                       a.translation.z * s + b.translation.z * t, 0.0f};
    const float bt = Dot4(a.rotation, b.rotation) < 0.0f ? -t : t;
    out.rotation = {a.rotation.x * s + b.rotation.x * bt, a.rotation.y * s + b.rotation.y * bt,
                    a.rotation.z * s + b.rotation.z * bt, a.rotation.w * s + b.rotation.w * bt};
    NormalizeQuat(out.rotation);
    out.scale = {a.scale.x * s + b.scale.x * t, a.scale.y * s + b.scale.y * t, a.scale.z * s + b.scale.z * t, 0.0f};
}

// Cubic Bezier through the four control values of an ease curve.
float EvalEaseCurve(const ape::Vec4& c, float t)
{
    const float s = 1.0f - t;
    return c.x * s * s * s + 3.0f * c.y * t * s * s + 3.0f * c.z * t * t * s + c.w * t * t * t;
}

// Effective blend weight of a control from its ease state.
float ControlWeight(const HkaAnimationControl& c)
{
    float ease = 1.0f;
    switch (c.easeStatus) {
    case HkaAnimationControl::kEase_EasingIn:  ease = EvalEaseCurve(c.easeInCurve, c.easeT); break;
    case HkaAnimationControl::kEase_EasedIn:   ease = 1.0f; break;
    case HkaAnimationControl::kEase_EasingOut: ease = EvalEaseCurve(c.easeOutCurve, c.easeT); break;
    default:                                   ease = 0.0f; break;
    }
    return c.masterWeight * ease;
}

void SyncControls(HkaAnimatedSkeleton* skeleton)
{
    skeleton->controls = skeleton->controlStorage.empty() ? nullptr : skeleton->controlStorage.data();
    skeleton->controlCount = static_cast<int32_t>(skeleton->controlStorage.size());
}

void SyncListeners(HkaAnimationControl* control)
{
    control->controlListeners = control->listenerStorage.empty() ? nullptr : control->listenerStorage.data();
    control->controlListenerCount = static_cast<int32_t>(control->listenerStorage.size());
    control->controlListenerCapacity = static_cast<uint32_t>(control->listenerStorage.capacity());
}

// The per-track weight bytes (0xFF = full) cover at least `count` entries.
void EnsureTrackWeights(HkaAnimationControl* control, int32_t count)
{
    if (count > static_cast<int32_t>(control->trackWeightStorage.size()))
        control->trackWeightStorage.resize(count, 0xFF);
    control->transformTrackWeights = control->trackWeightStorage.empty() ? nullptr : control->trackWeightStorage.data();
}

} // namespace

void HkAnimationSampleTracks(const HkaAnimation* animation, float time, HkQsTransform* out)
{
    const int32_t tracks = animation->transformTrackCount;
    if (tracks <= 0)
        return;
    const int32_t frames = animation->frameCount;
    if (frames <= 0 || static_cast<int32_t>(animation->frames.size()) < frames * tracks) {
        for (int32_t i = 0; i < tracks; ++i)
            out[i] = HkQsTransform{};
        return;
    }
    // Frames are spread evenly over the clip, the last one at its end.
    float frame = 0.0f;
    if (frames > 1 && animation->duration > 0.0f) {
        const float t = std::min(std::max(time, 0.0f), animation->duration);
        frame = t / animation->duration * float(frames - 1);
    }
    int32_t first = static_cast<int32_t>(frame);
    if (first >= frames - 1)
        first = frames - 1;
    const int32_t second = std::min(first + 1, frames - 1);
    const float blend = frame - float(first);
    const HkQsTransform* a = &animation->frames[size_t(first) * tracks];
    const HkQsTransform* b = &animation->frames[size_t(second) * tracks];
    for (int32_t i = 0; i < tracks; ++i)
        LerpTransform(a[i], b[i], blend, out[i]);
}

void HkAnimationSampleFloatTracks(const HkaAnimation* animation, float time, float* out)
{
    const int32_t tracks = animation->floatTrackCount;
    if (tracks <= 0)
        return;
    const int32_t frames = animation->frameCount;
    if (frames <= 0 || static_cast<int32_t>(animation->floatFrames.size()) < frames * tracks) {
        for (int32_t i = 0; i < tracks; ++i)
            out[i] = 0.0f;
        return;
    }
    float frame = 0.0f;
    if (frames > 1 && animation->duration > 0.0f) {
        const float t = std::min(std::max(time, 0.0f), animation->duration);
        frame = t / animation->duration * float(frames - 1);
    }
    const int32_t first = std::min(static_cast<int32_t>(frame), frames - 1);
    const int32_t second = std::min(first + 1, frames - 1);
    const float blend = frame - float(first);
    const float* a = &animation->floatFrames[size_t(first) * tracks];
    const float* b = &animation->floatFrames[size_t(second) * tracks];
    for (int32_t i = 0; i < tracks; ++i)
        out[i] = a[i] + (b[i] - a[i]) * blend;
}

// @func 0x00A59950 hkaInterleavedUncompressedAnimation::sampleTracks
// @func 0x00A5F31C hkaSplineCompressedAnimation::sampleTracks
void HkAnimationSampleAllTracks(const HkaAnimation* animation, float time, HkQsTransform* transformsOut,
                                float* floatsOut)
{
    HkAnimationSamplePartialTracks(animation, time, uint32_t(std::max(animation->transformTrackCount, 0)),
                                   transformsOut, uint32_t(std::max(animation->floatTrackCount, 0)), floatsOut);
}

void HkAnimationSamplePartialTracks(const HkaAnimation* animation, float time, uint32_t maxTransformTracks,
                                   HkQsTransform* transformsOut, uint32_t maxFloatTracks, float* floatsOut)
{
    const uint32_t numTransforms = uint32_t(std::max(animation->transformTrackCount, 0));
    const uint32_t numFloats = uint32_t(std::max(animation->floatTrackCount, 0));
    if (transformsOut && maxTransformTracks > 0) {
        if (maxTransformTracks >= numTransforms) {
            HkAnimationSampleTracks(animation, time, transformsOut);
        } else {
            std::vector<HkQsTransform> all(numTransforms);
            HkAnimationSampleTracks(animation, time, all.data());
            std::copy_n(all.begin(), maxTransformTracks, transformsOut);
        }
    }
    if (floatsOut && maxFloatTracks > 0) {
        if (maxFloatTracks >= numFloats) {
            HkAnimationSampleFloatTracks(animation, time, floatsOut);
        } else {
            std::vector<float> all(numFloats);
            HkAnimationSampleFloatTracks(animation, time, all.data());
            std::copy_n(all.begin(), maxFloatTracks, floatsOut);
        }
    }
}

// @func 0x00A4B180 hkaAnimationControl::sampleTracks
void HkControlSampleTracks(const HkaAnimationControl* control, HkQsTransform* transformsOut, float* floatsOut)
{
    HkAnimationSampleAllTracks(control->binding->animation, control->localTime, transformsOut, floatsOut);
}

// @func 0x00A4B11C hkaAnimationControl::samplePartialTracks
// @func 0x00A4BD10 hkaDefaultAnimationControl::samplePartialTracks
void HkControlSamplePartialTracks(const HkaAnimationControl* control, uint32_t maxTransformTracks,
                                  HkQsTransform* transformsOut, uint32_t maxFloatTracks, float* floatsOut)
{
    HkAnimationSamplePartialTracks(control->binding->animation, control->localTime, maxTransformTracks,
                                   transformsOut, maxFloatTracks, floatsOut);
}

// Time first: the local time runs over the cropped period of the clip, wrapping
// (and counting overflows / underflows) until the control's cycle limit stops it
// at an end with the speed set to 0. Then the ease: easeT advances by the
// absolute step, and the weight is the ease curve's value times the master
// weight. Listeners hear about wraps (once per update) and finished eases.
// @func 0x00A4C090 hkaDefaultAnimationControl::update
void HkControlUpdate(HkaAnimationControl* control, float dt)
{
    HkaAnimationControl& c = *control;
    const bool hasClip = c.binding && c.binding->animation;
    const float period = hasClip ? std::max(c.Duration() - c.cropEndAmount - c.cropStartAmount, 0.0f)
                                 : 3.40282e38f;
    c.localTime = std::max(c.localTime - c.cropStartAmount, 0.0f);
    if (period == 0.0f) {
        c.localTime += c.cropStartAmount;
        return;
    }

    int loops = 0;   // > 0 forward wraps, < 0 backward wraps
    c.localTime += dt * c.playbackSpeed;
    if (c.localTime > period) {
        loops = int(c.localTime / period);
        c.overflowCount += uint32_t(loops);
        c.localTime = std::max(c.localTime - period * float(loops), 0.0f);
    } else if (c.localTime < 0.0f) {
        const int wraps = int(-c.localTime / period) + 1;
        c.underflowCount += uint32_t(wraps);
        loops = -wraps;
        c.localTime = std::min(c.localTime + period * float(wraps), period);
    }
    if (c.maxCycles > 0) {
        if (c.overflowCount >= uint32_t(c.maxCycles)) {
            c.localTime = period;
            c.playbackSpeed = 0.0f;
        } else if (c.underflowCount >= uint32_t(c.maxCycles) + 1) {
            c.localTime = 0.0f;
            c.playbackSpeed = 0.0f;
        }
    }

    bool easeFinished = false;
    if (c.easeT < 1.0f) {
        c.easeT += std::fabs(dt) * c.easeInvDuration;
        if (c.easeT >= 1.0f) {
            c.easeT = 1.0f;
            c.easeStatus = c.easeStatus == HkaAnimationControl::kEase_EasingIn ? HkaAnimationControl::kEase_EasedIn
                                                                                : HkaAnimationControl::kEase_EasedOut;
            easeFinished = true;
        }
    }
    const bool easingIn = c.easeStatus == HkaAnimationControl::kEase_EasingIn ||
                          c.easeStatus == HkaAnimationControl::kEase_EasedIn;
    c.weight = EvalEaseCurve(easingIn ? c.easeInCurve : c.easeOutCurve, c.easeT) * c.masterWeight;

    for (int32_t i = 0; loops != 0 && i < c.controlListenerCount; ++i) {
        auto* listener = static_cast<AnimControlListener*>(c.controlListeners[i]);
        if (loops > 0)
            listener->OnOverflow(c);
        else
            listener->OnUnderflow(c);
    }
    for (int32_t i = 0; easeFinished && i < c.controlListenerCount; ++i) {
        auto* listener = static_cast<AnimControlListener*>(c.controlListeners[i]);
        if (easingIn)
            listener->OnEasedIn(c);
        else
            listener->OnEasedOut(c);
    }
    c.localTime += c.cropStartAmount;
}

namespace {
ape::Vec3 RotateVector(const ape::Vec4& q, const ape::Vec3& v)
{
    const ape::Vec4 p{v.x, v.y, v.z, 0.0f};
    const ape::Vec4 conj{-q.x, -q.y, -q.z, q.w};
    const ape::Vec4 r = MulQuat(MulQuat(q, p), conj);
    return {r.x, r.y, r.z, 0.0f};
}
} // namespace

HkQsTransform HkQsMul(const HkQsTransform& a, const HkQsTransform& b)
{
    HkQsTransform out;
    const ape::Vec3 scaled{b.translation.x * a.scale.x, b.translation.y * a.scale.y, b.translation.z * a.scale.z, 0.0f};
    const ape::Vec3 moved = RotateVector(a.rotation, scaled);
    out.translation = {a.translation.x + moved.x, a.translation.y + moved.y, a.translation.z + moved.z, 0.0f};
    out.rotation = MulQuat(a.rotation, b.rotation);
    NormalizeQuat(out.rotation);
    out.scale = {a.scale.x * b.scale.x, a.scale.y * b.scale.y, a.scale.z * b.scale.z, 0.0f};
    return out;
}

HkQsTransform HkQsMulInverseMul(const HkQsTransform& a, const HkQsTransform& b)
{
    auto safeInv = [](float v) { return std::fabs(v) > 1e-12f ? 1.0f / v : 0.0f; };
    const ape::Vec4 inv{-a.rotation.x, -a.rotation.y, -a.rotation.z, a.rotation.w};
    const ape::Vec3 delta{b.translation.x - a.translation.x, b.translation.y - a.translation.y,
                          b.translation.z - a.translation.z, 0.0f};
    const ape::Vec3 local = RotateVector(inv, delta);
    HkQsTransform out;
    out.translation = {local.x * safeInv(a.scale.x), local.y * safeInv(a.scale.y), local.z * safeInv(a.scale.z), 0.0f};
    out.rotation = MulQuat(inv, b.rotation);
    NormalizeQuat(out.rotation);
    out.scale = {b.scale.x * safeInv(a.scale.x), b.scale.y * safeInv(a.scale.y), b.scale.z * safeInv(a.scale.z), 0.0f};
    return out;
}

HkQsTransform HkQsBlendLayer(const HkQsTransform& base, const HkQsTransform& layer, float translationWeight,
                             float rotationWeight)
{
    HkQsTransform out;
    HkQsTransform lerped;
    LerpTransform(base, layer, translationWeight, lerped);
    out.translation = lerped.translation;
    LerpTransform(base, layer, rotationWeight, lerped);
    out.rotation = lerped.rotation;
    out.scale = base.scale;
    return out;
}

// Each bone's model transform is its parent's model transform times its local one
// (parents come first). The console caches the result in the pose and only redoes
// bones marked dirty; the port recomputes into `out`.
// @func 0x00A56F68 hkaPose::syncModelSpace
void HkPoseModelSpaceTransforms(const HkaPose* pose, std::vector<HkQsTransform>& out)
{
    const int32_t count = pose->BoneCount();
    out.resize(size_t(count));
    for (int32_t i = 0; i < count; ++i) {
        const int32_t parent = pose->ParentOf(i);
        out[size_t(i)] = (parent >= 0 && parent < i) ? HkQsMul(out[size_t(parent)], pose->local[size_t(i)])
                                                     : pose->local[size_t(i)];
    }
}

// @func 0x00A56D28 hkaPose::setPoseModelSpace
void HkPoseSetModelSpaceTransforms(HkaPose* pose, const std::vector<HkQsTransform>& model)
{
    const int32_t count = std::min(pose->BoneCount(), int32_t(model.size()));
    for (int32_t i = 0; i < count; ++i) {
        const int32_t parent = pose->ParentOf(i);
        pose->local[size_t(i)] = (parent >= 0 && parent < i) ? HkQsMulInverseMul(model[size_t(parent)], model[size_t(i)])
                                                             : model[size_t(i)];
        pose->modelDirty[size_t(i)] = 1;
    }
}

// @func 0x0076F618 HkQuatNormalizePositiveW
ape::Vec4 HkQuatNormalizePositiveW(const ape::Vec4& q)
{
    const float lengthSq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    // A zero quaternion stays zero (no division by zero).
    float scale = lengthSq > 0.0f ? 1.0f / std::sqrt(lengthSq) : 0.0f;
    if (q.w < 0.0f)
        scale = -scale;
    return {q.x * scale, q.y * scale, q.z * scale, q.w * scale};
}

// @func 0x0076F6B8 HkQsBlendAddMul
void HkQsBlendAddMul(HkQsTransform& sum, const HkQsTransform& t, float weight)
{
    sum.translation.x += t.translation.x * weight;
    sum.translation.y += t.translation.y * weight;
    sum.translation.z += t.translation.z * weight;
    sum.scale.x += t.scale.x * weight;
    sum.scale.y += t.scale.y * weight;
    sum.scale.z += t.scale.z * weight;
    // Rotations are summed on the same hemisphere as the running sum.
    const float dot = sum.rotation.x * t.rotation.x + sum.rotation.y * t.rotation.y + sum.rotation.z * t.rotation.z +
                      sum.rotation.w * t.rotation.w;
    const float w = dot < 0.0f ? -weight : weight;
    sum.rotation.x += t.rotation.x * w;
    sum.rotation.y += t.rotation.y * w;
    sum.rotation.z += t.rotation.z * w;
    sum.rotation.w += t.rotation.w * w;
}

// @func 0x0076F778 HkQsBlendNormalize
void HkQsBlendNormalize(HkQsTransform& sum, float totalWeight)
{
    constexpr float kEpsilon = 1.1920929e-07f;
    if (std::fabs(totalWeight) < kEpsilon) {
        sum = HkQsTransform();
        return;
    }
    const float inv = 1.0f / totalWeight;
    sum.translation = {sum.translation.x * inv, sum.translation.y * inv, sum.translation.z * inv, 0.0f};
    sum.scale = {sum.scale.x * inv, sum.scale.y * inv, sum.scale.z * inv, 0.0f};
    ape::Vec4& q = sum.rotation;
    const float lengthSq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (lengthSq < kEpsilon) {
        q = {0.0f, 0.0f, 0.0f, 1.0f};
    } else {
        const float invLength = 1.0f / std::sqrt(lengthSq);
        q = {q.x * invLength, q.y * invLength, q.z * invLength, q.w * invLength};
    }
    const ape::Vec3& sc = sum.scale;
    if (sc.x * sc.x + sc.y * sc.y + sc.z * sc.z < kEpsilon)
        sum.scale = {1.0f, 1.0f, 1.0f, 0.0f};
}

namespace {
HkQsTransform ModelTransform(const HkaPose& pose, int32_t bone)
{
    HkQsTransform model = pose.local[size_t(bone)];
    for (int32_t parent = pose.ParentOf(bone); parent >= 0; parent = pose.ParentOf(parent))
        model = HkQsMul(pose.local[size_t(parent)], model);
    return model;
}
} // namespace

// @func 0x0076F9E0 HkaPose::SetBoneModelSpace
void HkaPose::SetBoneModelSpace(int32_t bone, const HkQsTransform& model, bool propagate)
{
    if (bone < 0 || bone >= BoneCount())
        return;
    // Without propagation the direct children keep their model frames.
    std::vector<std::pair<int32_t, HkQsTransform>> children;
    if (!propagate) {
        for (int32_t child = bone + 1; child < BoneCount(); ++child)
            if (ParentOf(child) == bone)
                children.emplace_back(child, ModelTransform(*this, child));
    }
    const int32_t parent = ParentOf(bone);
    SetBoneLocalSpace(bone, parent >= 0 ? HkQsMulInverseMul(ModelTransform(*this, parent), model) : model);
    for (const auto& child : children)
        SetBoneLocalSpace(child.first, HkQsMulInverseMul(model, child.second));
}

// @func 0x0076FF30 HkCcdIkSolver::AddConstraint
void HkCcdIkSolver::AddConstraint(const Constraint& constraint)
{
    constraints.push_back(constraint);
}

// @func 0x0076EE7C HkPoseCopy
void HkPoseCopy(HkaPose* dst, const HkaPose* src)
{
    if (!dst || !src || dst == src)
        return;
    dst->skeleton = src->skeleton;
    dst->local = src->local;
    dst->model = src->model;
    dst->modelDirty = src->modelDirty;
    dst->floats = src->floats;
}

// Havok hkaAnimatedSkeleton::stepDeltaTime: every control is updated (the console
// brackets this with "StepDelta" timer markers).
// @func 0x00A45630 hkaAnimatedSkeleton::stepDeltaTime
void HkSkeletonStepDeltaTime(HkaAnimatedSkeleton* skeleton, float dt)
{
    for (int32_t i = 0; i < skeleton->controlCount; ++i)
        HkControlUpdate(skeleton->controls[i], dt);
}

// hkaAnimatedSkeleton::addAnimationControl: the skeleton takes the control (the port
// has no reference counts: it owns it from here on).
// @func 0x00A45478 hkaAnimatedSkeleton::addAnimationControl
void HkSkeletonAddControl(HkaAnimatedSkeleton* skeleton, HkaAnimationControl* control)
{
    if (!skeleton || !control)
        return;
    if (skeleton->skeleton)
        EnsureTrackWeights(control, skeleton->skeleton->boneCount);
    skeleton->controlStorage.push_back(control);
    SyncControls(skeleton);
}

// hkaAnimatedSkeleton::removeAnimationControl. Every caller forgets its own pointer
// to the control, which is destroyed here.
// @func 0x00A459B8 hkaAnimatedSkeleton::removeAnimationControl
void HkSkeletonRemoveControl(HkaAnimatedSkeleton* skeleton, HkaAnimationControl* control)
{
    auto& list = skeleton->controlStorage;
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i] == control) {
            list.erase(list.begin() + std::ptrdiff_t(i));
            SyncControls(skeleton);
            delete control;
            return;
        }
    }
}

// The skeleton listens to its controls: one being deleted elsewhere is dropped from
// the list without being destroyed again (hkaAnimationControlListener::
// controlDeletedCallback, also entered through the listener-interface thunk).
// @func 0x00A457A4 hkaAnimatedSkeleton::controlDeletedCallback
// @func 0x00A4579C hkaAnimatedSkeleton::controlDeletedCallback (listener thunk -8)
void HkSkeletonControlDeleted(HkaAnimatedSkeleton* skeleton, HkaAnimationControl* control)
{
    auto& list = skeleton->controlStorage;
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i] == control) {
            list.erase(list.begin() + std::ptrdiff_t(i));
            SyncControls(skeleton);
            return;
        }
    }
}

// hkaAnimatedSkeleton's destructor: the controls it still holds go with it (the
// console stops listening to each and drops its reference; the port owns them).
// @func 0x00A45888 hkaAnimatedSkeleton::~hkaAnimatedSkeleton
// @func 0x00A4587C hkaAnimatedSkeleton::~hkaAnimatedSkeleton (thunk from the control-listener base)
// @func 0x00A45AB0 hkaAnimatedSkeleton::~hkaAnimatedSkeleton (deleting)
// @func 0x00A45AA4 hkaAnimatedSkeleton::~hkaAnimatedSkeleton (deleting, thunk from the control-listener base)
void HkDeleteAnimatedSkeleton(HkaAnimatedSkeleton* skeleton)
{
    if (!skeleton)
        return;
    for (HkaAnimationControl* control : skeleton->controlStorage)
        delete control;
    delete skeleton;
}

// Havok hkaAnimatedSkeleton::sampleAndCombineAnimations into the local
// space of the pose: the normal controls are averaged by weight (control
// weight times the per-track weight byte), the reference pose fills up to
// the reference pose weight threshold, then additive controls are layered
// on top in order.
void HkSkeletonSampleIntoPose(HkaAnimatedSkeleton* skeleton, HkaPose* pose)
{
    if (!skeleton || !pose)
        return;
    const int32_t boneCount = pose->BoneCount();
    if (boneCount <= 0)
        return;
    std::vector<BlendAccumulator> blend(boneCount);
    for (auto& b : blend)
        b.Clear();
    std::vector<HkQsTransform> samples;

    auto forEachTrack = [&](const HkaAnimationControl& c, float weight, auto&& apply) {
        const HkaAnimationBinding* binding = c.binding;
        const HkaAnimation* animation = binding->animation;
        samples.resize(size_t(std::max(animation->transformTrackCount, 0)));
        if (samples.empty())
            return;
        HkAnimationSampleTracks(animation, c.localTime, samples.data());
        for (int32_t track = 0; track < animation->transformTrackCount; ++track) {
            const int32_t bone = binding->trackToBone.empty()
                                     ? track
                                     : (track < int32_t(binding->trackToBone.size()) ? binding->trackToBone[track] : -1);
            if (bone < 0 || bone >= boneCount)
                continue;
            float w = weight;
            if (c.transformTrackWeights && bone < int32_t(c.trackWeightStorage.size()))
                w *= float(c.transformTrackWeights[bone]) * (1.0f / 255.0f);
            if (w > 0.0f)
                apply(bone, samples[size_t(track)], w);
        }
    };

    for (int32_t i = 0; i < skeleton->controlCount; ++i) {
        const HkaAnimationControl& c = *skeleton->controls[i];
        const float weight = ControlWeight(c);
        if (weight <= 0.0f || !c.binding || !c.binding->animation ||
            c.binding->blendHint == HkaAnimationBinding::kBlend_Additive)
            continue;
        forEachTrack(c, weight, [&](int32_t bone, const HkQsTransform& t, float w) { blend[bone].Add(t, w); });
    }

    const HkaSkeleton* bones = pose->skeleton;
    for (int32_t bone = 0; bone < boneCount; ++bone) {
        BlendAccumulator& b = blend[bone];
        const float fill = skeleton->referencePoseWeightThreshold - b.weight;
        if (fill > 0.0f || b.weight <= 0.0f) {
            const HkQsTransform reference = (bones && bones->referencePose && bone < bones->referenceCount)
                                                ? bones->referencePose[bone]
                                                : HkQsTransform{};
            b.Add(reference, fill > 0.0f ? fill : 1.0f);
        }
        pose->SetBoneLocalSpace(bone, b.Result());
    }

    // Float slots: weighted average of the normal controls' float tracks,
    // the reference value filling up to the threshold like the bones.
    const int32_t slotCount = int32_t(pose->floats.size());
    if (slotCount > 0) {
        std::vector<float> sum(size_t(slotCount), 0.0f), total(size_t(slotCount), 0.0f);
        std::vector<float> values;
        for (int32_t i = 0; i < skeleton->controlCount; ++i) {
            const HkaAnimationControl& c = *skeleton->controls[i];
            const float weight = ControlWeight(c);
            if (weight <= 0.0f || !c.binding || !c.binding->animation ||
                c.binding->blendHint == HkaAnimationBinding::kBlend_Additive)
                continue;
            const HkaAnimation* animation = c.binding->animation;
            if (animation->floatTrackCount <= 0)
                continue;
            values.resize(size_t(animation->floatTrackCount));
            HkAnimationSampleFloatTracks(animation, c.localTime, values.data());
            const auto& map = c.binding->floatTrackToSlot;
            for (int32_t track = 0; track < animation->floatTrackCount; ++track) {
                const int32_t slot = map.empty() ? track : (track < int32_t(map.size()) ? map[track] : -1);
                if (slot < 0 || slot >= slotCount)
                    continue;
                sum[size_t(slot)] += values[size_t(track)] * weight;
                total[size_t(slot)] += weight;
            }
        }
        for (int32_t slot = 0; slot < slotCount; ++slot) {
            const float reference = (bones && bones->referenceFloats && slot < bones->referenceFloatCount)
                                        ? bones->referenceFloats[slot]
                                        : 0.0f;
            float w = total[size_t(slot)];
            float v = sum[size_t(slot)];
            const float fill = skeleton->referencePoseWeightThreshold - w;
            if (fill > 0.0f || w <= 0.0f) {
                const float f = fill > 0.0f ? fill : 1.0f;
                v += reference * f;
                w += f;
            }
            pose->floats[size_t(slot)] = v / w;
        }
    }

    for (int32_t i = 0; i < skeleton->controlCount; ++i) {
        const HkaAnimationControl& c = *skeleton->controls[i];
        const float weight = ControlWeight(c);
        if (weight <= 0.0f || !c.binding || !c.binding->animation ||
            c.binding->blendHint != HkaAnimationBinding::kBlend_Additive)
            continue;
        forEachTrack(c, weight, [&](int32_t bone, const HkQsTransform& t, float w) {
            HkQsTransform local = pose->local[size_t(bone)];
            ApplyAdditive(local, t, std::min(w, 1.0f));
            pose->SetBoneLocalSpace(bone, local);
        });
    }
}

// The number of annotations (over every track) whose time lies in [time, time + dt);
// when that span runs past the end of the clip, those before the wrapped-around end
// count too.
// @func 0x00A64EF8 hkaAnimation::getNumAnnotations
uint32_t HkAnimationGetNumAnnotations(const HkaAnimation* animation, float time, float dt)
{
    const float end = time + dt;
    const float wrappedEnd = end > animation->duration ? end - animation->duration : -3.4028235e38f;
    uint32_t count = 0;
    for (const HkaAnimation::Track& track : animation->tracks) {
        for (const HkaAnnotation& a : track.annotations) {
            if ((time <= a.time && a.time < end) || a.time < wrappedEnd)
                ++count;
        }
    }
    return count;
}

// Havok hkaAnimation::getAnnotations: the annotations whose time lies in the
// span played from `time` over `dt` (wrapping at the clip ends).
uint32_t HkAnimationGetAnnotations(HkaAnimation* animation, float time, float dt, HkaAnnotation* out,
                                   uint32_t max)
{
    uint32_t count = 0;
    const float duration = animation->duration;
    auto collect = [&](float from, float to) {
        for (const HkaAnnotation& a : animation->annotations) {
            if (count >= max)
                return;
            if (a.time >= from && a.time < to)
                out[count++] = a;
        }
    };
    float from = time, to = time + dt;
    if (dt < 0.0f)
        std::swap(from, to);
    collect(from, to);
    if (duration > 0.0f) {
        if (to > duration)
            collect(0.0f, to - duration);
        if (from < 0.0f)
            collect(from + duration, duration);
    }
    return count;
}

// hkaDefaultAnimationControl::hkaDefaultAnimationControl as the game uses it: weight
// and master weight 1, speed 1, ease time 1 with a 0.1 s ease duration, eased in when
// `started` and eased out (weight 0) otherwise; every track weighted fully.
// @func 0x00A4C600 hkaDefaultAnimationControl::hkaDefaultAnimationControl
HkaAnimationControl* HkNewDefaultControl(HkaAnimationBinding* binding, int32_t maxCycles, bool started)
{
    auto* control = new HkaAnimationControl();
    control->binding = binding;
    control->maxCycles = maxCycles;
    control->masterWeight = 1.0f;
    control->playbackSpeed = 1.0f;
    control->easeT = 1.0f;
    control->easeInvDuration = 10.0f;
    control->easeStatus = started ? HkaAnimationControl::kEase_EasedIn : HkaAnimationControl::kEase_EasedOut;
    control->weight = started ? 1.0f : 0.0f;
    if (binding && binding->animation)
        EnsureTrackWeights(control, binding->animation->transformTrackCount);
    return control;
}
// Attaches a skeleton mapper to the control (releasing the previous one).
// NOTE: the console wraps the mapper in an hkaDefaultAnimationControlMapperData
// (0x30 bytes) holding the binding's tracks precomputed through the mapper
// (0x00A41E60); the port keeps the mapper itself and maps when it samples.
// @func 0x00A4CC64 hkaDefaultAnimationControl::setSkeletonMapper
void HkControlSetSkeletonMapper(HkaAnimationControl* control, HkaSkeletonMapper* mapper)
{
    if (!control)
        return;
    if (control->mapper)
        HkRemoveReference(control->mapper);
    control->mapper = mapper;
    if (mapper)
        HkAddReference(mapper);
}
// Adds a default control listener.
void HkControlAddListener(HkaAnimationControl* control, void* listener)
{
    if (!control || !listener)
        return;
    control->listenerStorage.push_back(listener);
    SyncListeners(control);
}
// Appends to m_defaultListeners (the hkArray growth 0x007CCD60).
void HkControlPushListener(HkaAnimationControl* control, void* listener)
{
    HkControlAddListener(control, listener);
}
// An animated skeleton over `skeleton` with no controls; the reference pose fills in
// below a total weight of 0.1.
// @func 0x00A45750 hkaAnimatedSkeleton::hkaAnimatedSkeleton
HkaAnimatedSkeleton* HkNewAnimatedSkeleton(const HkaSkeleton* skeleton)
{
    auto* animated = new HkaAnimatedSkeleton();
    animated->skeleton = skeleton;
    animated->referencePoseWeightThreshold = 0.1f;
    animated->field_24 = 0;
    return animated;
}
int32_t HkaPose::ParentOf(int32_t bone) const
{
    if (!skeleton || !skeleton->parentIndices || bone < 0 || bone >= skeleton->parentCount)
        return -1;
    return skeleton->parentIndices[bone];
}

void HkaPose::SetBoneLocalSpace(int32_t bone, const HkQsTransform& transform)
{
    if (bone < 0 || bone >= BoneCount())
        return;
    local[bone] = transform;
    // Children follow their parents in a Havok skeleton, so everything from
    // this bone on may depend on it.
    for (int32_t i = bone; i < BoneCount(); ++i)
        modelDirty[i] = 1;
}

// @func 0x00A56CC8 hkaPose::accessUnsyncedPoseLocalSpace
std::vector<HkQsTransform>& HkaPose::AccessUnsyncedPoseLocalSpace()
{
    modelDirty.assign(local.size(), 1);
    return local;
}

// @func 0x00A56DC8 hkaPose::setPoseLocalSpace
void HkaPose::SetPoseLocalSpace(const std::vector<HkQsTransform>& poseLocal)
{
    std::copy_n(poseLocal.begin(), std::min(poseLocal.size(), local.size()), local.begin());
    modelDirty.assign(local.size(), 1);
}

// @func 0x00A56E68 hkaPose::setToReferencePose
void HkaPose::SetToReferencePose()
{
    const int32_t count = BoneCount();
    for (int32_t i = 0; i < count; ++i)
    {
        local[i] = (skeleton && skeleton->referencePose && i < skeleton->referenceCount)
                       ? skeleton->referencePose[i]
                       : HkQsTransform{};
        modelDirty[i] = 1;
    }
    floats.assign(skeleton ? size_t(std::max(skeleton->floatSlotCount, 0)) : 0u, 0.0f);
    for (size_t i = 0; i < floats.size(); ++i)
        if (skeleton->referenceFloats && int32_t(i) < skeleton->referenceFloatCount)
            floats[i] = skeleton->referenceFloats[i];
}

// Model frame of a bone = its local transform followed by its parent's model
// frame (row-vector matrices), built only for the stale part of the chain.
// (0x0076F498 is the game's out-of-line copy of the inline accessor: cached
// matrix when clean, else the full hkaPose::getBoneModelSpace.)
// @func 0x0076F498 hkaPose::getBoneModelSpace (inline copy)
const ape::Matrix34& HkaPose::BoneModelSpace(int32_t bone)
{
    if (modelDirty[bone])
    {
        const HkQsTransform& t = local[bone];
        ape::Matrix34 m;
        ape::Matrix34FromQuat(m, t.rotation, t.translation);
        ape::Matrix34ScaleAxes(m, t.scale);
        const int32_t parent = ParentOf(bone);
        if (parent >= 0 && parent < BoneCount() && parent != bone)
            ape::Matrix34PostMultiply(m, BoneModelSpace(parent));
        model[bone] = m;
        modelDirty[bone] = 0;
    }
    return model[bone];
}

// Havok hkaPose construction and setToReferencePose 0x00A56E68.
HkaPose* HkNewReferencePose(const HkaSkeleton* skeleton)
{
    auto* pose = new HkaPose();
    pose->skeleton = skeleton;
    const int32_t count = skeleton ? skeleton->boneCount : 0;
    pose->local.resize(count);
    pose->model.resize(count);
    pose->modelDirty.assign(count, 1);
    pose->SetToReferencePose();
    return pose;
}
namespace {
// Where the control's local time will be `dt` from now and how often the
// (cropped) clip wraps on the way; negative wraps run backwards. The cycle
// limit stops it at an end. Same rules as hkaDefaultAnimationControl::getFutureTime.
void ControlFutureTime(const HkaAnimationControl& c, float dt, float& time, int& loops)
{
    time = c.localTime;
    loops = 0;
    const float span = c.Duration() - c.cropEndAmount - c.cropStartAmount;
    if (span <= 0.0f)
        return;
    float t = c.localTime - c.cropStartAmount + dt * c.playbackSpeed;
    if (t > span) {
        loops = int(t / span);
        if (c.maxCycles > 0 && c.overflowCount + uint32_t(loops) >= uint32_t(c.maxCycles)) {
            t = span;
            loops = int(uint32_t(c.maxCycles) - c.overflowCount - 1);
        } else {
            t -= float(loops) * span;
        }
    } else if (t < 0.0f) {
        loops = int(t / span) - 1;
        if (c.maxCycles > 0 && c.underflowCount - uint32_t(loops) >= uint32_t(c.maxCycles + 1)) {
            t = 0.0f;
            loops = int(uint32_t(c.maxCycles) - c.underflowCount);
        } else {
            t -= float(loops) * span;
        }
    }
    time = t + c.cropStartAmount;
}
} // namespace

bool HkControlExtractedMotionDelta(HkaAnimationControl* control, float dt, ape::Vec3& translation, ape::Vec4& rotation)
{
    translation = {0.0f, 0.0f, 0.0f, 0.0f};
    rotation = {0.0f, 0.0f, 0.0f, 1.0f};
    const HkaAnimation* animation = control && control->binding ? control->binding->animation : nullptr;
    if (!animation || !animation->referenceFrame)
        return false;
    const HkaAnimation::ReferenceFrame& source = *animation->referenceFrame;

    std::vector<hk::Vector4> samples;
    samples.reserve(source.samples.size());
    for (const ape::Vec4& s : source.samples)
        samples.push_back({s.x, s.y, s.z, s.w});
    hk::accessors::hkaDefaultAnimatedReferenceFrame frame{};
    frame.m_up = {source.up.x, source.up.y, source.up.z, 0.0f};
    frame.field30 = source.duration;
    frame.m_referenceFrameSamples = samples.data();
    frame.m_numReferenceFrameSamples = int32_t(samples.size());

    float nextTime = 0.0f;
    int loops = 0;
    ControlFutureTime(*control, dt, nextTime, loops);
    hk::QsTransform delta;
    frame.getDeltaReferenceFrame(control->localTime, nextTime, control->cropStartAmount, control->cropEndAmount, loops,
                                 delta);
    translation = {delta.translation.x, delta.translation.y, delta.translation.z, 0.0f};
    rotation = {delta.rotation.vec.x, delta.rotation.vec.y, delta.rotation.vec.z, delta.rotation.vec.w};
    return true;
}
// Havok's reference counting (hkReferencedObject::removeReference, 0x007D4EA8).
// NOTE: the objects passed here are PC types without a count; whoever created
// them (the loaded resource, the layer, the controller) frees them.
void HkRemoveReference(void*) {}
// Havok hkaPose destructor and heap free.
void HkPoseDelete(HkaPose* pose) { delete pose; }
// hkaPose::getBoneModelSpace (0x00A571A8). Identity for a missing pose or an
// out-of-range bone.
// @func 0x00A571A8 hkaPose::getBoneModelSpace
void HkPoseBoneModelSpace(HkaPose* pose, int32_t bone, ape::Matrix34& out)
{
    if (!pose || bone < 0 || bone >= pose->BoneCount())
    {
        out = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};
        return;
    }
    out = pose->BoneModelSpace(bone);
}

} // namespace anim
} // namespace sly

namespace sly {
namespace anim {
// The port reads unbuffered here; Havok's buffered reader is hk::BufferedStreamReader
// (middleware/havok/hkStream.h).
HkStreamReader* HkNewBufferedReader(HkStreamReader* inner, int) { return inner; }
// hkReferencedObject::addReference (0x007D48C4): see HkRemoveReference.
void HkAddReference(void*) {}
// HkLoadResource and the resource content queries: HavokPackfile.cpp.
} // namespace anim
} // namespace sly
