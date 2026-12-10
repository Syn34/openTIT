// openTIT - Havok Animation calls made by the animation layer. Havok is
// middleware and not ported: each stub stands for the call named in
// AnimHavok.h and does what the console would do with no Havok objects.
#include "sly/anim/AnimHavok.h"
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

void HkControlUpdate(HkaAnimationControl* control, float dt)
{
    // Ease.
    if (control->easeStatus == HkaAnimationControl::kEase_EasingIn ||
        control->easeStatus == HkaAnimationControl::kEase_EasingOut) {
        control->easeT += dt * control->easeInvDuration;
        if (control->easeT >= 1.0f) {
            control->easeT = 1.0f;
            control->easeStatus = control->easeStatus == HkaAnimationControl::kEase_EasingIn
                                      ? HkaAnimationControl::kEase_EasedIn
                                      : HkaAnimationControl::kEase_EasedOut;
        }
    }
    control->weight = ControlWeight(*control);

    // Time.
    const float duration = control->Duration();
    if (duration <= 0.0f) {
        control->localTime = 0.0f;
        return;
    }
    control->localTime += dt * control->playbackSpeed;
    while (control->localTime >= duration) {
        ++control->overflowCount;
        const bool last = control->maxCycles >= 0 && control->overflowCount >= uint32_t(control->maxCycles);
        control->localTime = last ? duration : control->localTime - duration;
        for (int32_t i = 0; i < control->controlListenerCount; ++i)
            static_cast<AnimControlListener*>(control->controlListeners[i])->OnOverflow(*control);
        if (last || control->localTime >= duration)
            break;
    }
    while (control->localTime < 0.0f) {
        ++control->underflowCount;
        const bool last = control->maxCycles >= 0 && control->underflowCount >= uint32_t(control->maxCycles);
        control->localTime = last ? 0.0f : control->localTime + duration;
        for (int32_t i = 0; i < control->controlListenerCount; ++i)
            static_cast<AnimControlListener*>(control->controlListeners[i])->OnUnderflow(*control);
        if (last)
            break;
    }
}

// Havok hkaAnimatedSkeleton::stepDeltaTime: every control is updated.
void HkSkeletonStepDeltaTime(HkaAnimatedSkeleton* skeleton, float dt)
{
    for (int32_t i = 0; i < skeleton->controlCount; ++i)
        HkControlUpdate(skeleton->controls[i], dt);
}

// hkaAnimatedSkeleton::addAnimationControl (0x00A45478): the skeleton takes
// the control (the port has no reference counts: it owns it from here on).
void HkSkeletonAddControl(HkaAnimatedSkeleton* skeleton, HkaAnimationControl* control)
{
    if (!skeleton || !control)
        return;
    if (skeleton->skeleton)
        EnsureTrackWeights(control, skeleton->skeleton->boneCount);
    skeleton->controlStorage.push_back(control);
    SyncControls(skeleton);
}

// hkaAnimatedSkeleton::removeAnimationControl (0x00A459B8). Every caller
// forgets its own pointer to the control, which is destroyed here.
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

// hkaDefaultAnimationControl::hkaDefaultAnimationControl (0x00A4C600) as the
// game uses it: weight and master weight 1, speed 1, ease time 1 with a
// 0.1 s ease duration, eased in when `started` and eased out (weight 0)
// otherwise; every track weighted fully.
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
// hkaDefaultAnimationControl::addDefaultControlListener (0x00A4CC64).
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
// hkaAnimatedSkeleton::hkaAnimatedSkeleton (0x00A45750).
HkaAnimatedSkeleton* HkNewAnimatedSkeleton(const HkaSkeleton* skeleton)
{
    auto* animated = new HkaAnimatedSkeleton();
    animated->skeleton = skeleton;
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
}

// Model frame of a bone = its local transform followed by its parent's model
// frame (row-vector matrices), built only for the stale part of the chain.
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
// TODO(hkaDefaultAnimationControl::getExtractedMotionDeltaReferenceFrame, Havok
// vtable slot 8): the PC clips carry no extracted motion yet.
bool HkControlExtractedMotionDelta(HkaAnimationControl*, float, ape::Vec3& translation, ape::Vec4& rotation)
{
    translation = {0.0f, 0.0f, 0.0f, 0.0f};
    rotation = {0.0f, 0.0f, 0.0f, 1.0f};
    return false;
}
// TODO(0x007D4EA8 hkReferencedObject::removeReference)
void HkRemoveReference(void*) {}
// Havok hkaPose destructor and heap free.
void HkPoseDelete(HkaPose* pose) { delete pose; }
// hkaPose::getBoneModelSpace (0x00A571A8). Identity for a missing pose or an
// out-of-range bone.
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
// TODO(0x007DFEF8 Havok buffered stream reader): the port reads unbuffered.
HkStreamReader* HkNewBufferedReader(HkStreamReader* inner, int) { return inner; }
// TODO(0x007D48C4 hkReferencedObject::addReference)
void HkAddReference(void*) {}
// TODO(0x00802E08 hkSerializeUtil::load)
void* HkLoadResource(HkStreamReader*) { return nullptr; }
// TODO(0x007FECB8 / 0x00A39858 / 0x00802B08 Havok resource contents)
void* HkResourceRootContainer(void*) { return nullptr; }
HkaAnimationContainer* HkResourceAnimationContainer(void*) { return nullptr; }
HkaAnimationContainer* HkRootFindAnimationContainer(void*) { return nullptr; }
} // namespace anim
} // namespace sly
