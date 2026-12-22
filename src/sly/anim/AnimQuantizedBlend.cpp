// openTIT - the quantized sample-and-blend job (see AnimQuantizedBlend.h).
#include "sly/anim/AnimQuantizedBlend.h"

#include "sly/anim/AnimQuantized.h"

#include <algorithm>
#include <cmath>

namespace sly::anim {
namespace {

using ape::Vec3;
using ape::Vec4;

Vec3 Lerp(const Vec3& a, const Vec3& b, float t)
{
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 0.0f};
}

// Along the shorter arc; not normalized.
Vec4 LerpRotation(const Vec4& a, const Vec4& b, float t)
{
    const float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    const float s = dot < 0.0f ? t - 1.0f : 1.0f - t, u = t;   // it is a that turns over
    return {a.x * s + b.x * u, a.y * s + b.y * u, a.z * s + b.z * u, a.w * s + b.w * u};
}

// Along the arc itself, at an even pace.
Vec4 SlerpRotation(const Vec4& a, const Vec4& b, float t)
{
    constexpr float kNearlyEqual = 0.99999988f;
    const float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    const float cosine = std::fabs(dot);
    float s = 1.0f - t, u = t;
    if (cosine <= kNearlyEqual) {
        const float angle = std::acos(cosine), inverse = 1.0f / std::sin(angle);
        s = std::sin(s * angle) * inverse;
        u = std::sin(u * angle) * inverse;
    }
    if (dot < 0.0f)
        u = -u;
    return {a.x * s + b.x * u, a.y * s + b.y * u, a.z * s + b.z * u, a.w * s + b.w * u};
}

// How far a value moves towards its new sample, given the weight it has gathered so far
// and the sample's own (0: the clip does not move it). Updates the gathered weight.
// `amount` is the clip's share of all the clips up to now.
float BlendShare(float& gathered, float sampleWeight, float amount)
{
    if (sampleWeight <= 0.0f)
        return gathered <= 0.0f ? amount : 0.0f;
    if (gathered <= 0.0f) {
        gathered = sampleWeight;
        return 1.0f;
    }
    const float share = gathered > sampleWeight ? sampleWeight * amount / gathered
                                                : 1.0f - gathered * (1.0f - amount) / sampleWeight;
    gathered = sampleWeight * share + gathered * (1.0f - share);
    return share;
}

Vec4 Multiply(const Vec4& a, const Vec4& b)
{
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
// The rotation as a matrix would do it. This matters: a rotation blended from several clips
// is not of unit length until the job ends, and other formulas would then scale v as well.
Vec3 Rotate(const Vec4& q, const Vec3& v)
{
    const float along = q.x * v.x + q.y * v.y + q.z * v.z;
    const float keep = 1.0f - 2.0f * (q.x * q.x + q.y * q.y + q.z * q.z);
    return {v.x * keep + 2.0f * (q.x * along + q.w * (q.y * v.z - q.z * v.y)),
            v.y * keep + 2.0f * (q.y * along + q.w * (q.z * v.x - q.x * v.z)),
            v.z * keep + 2.0f * (q.z * along + q.w * (q.x * v.y - q.y * v.x)), 0.0f};
}

// b seen from inside a; a's scale does not reach b's translation.
HkQsTransform Compose(const HkQsTransform& a, const HkQsTransform& b)
{
    const Vec3 moved = Rotate(a.rotation, b.translation);
    HkQsTransform out;
    out.translation = {a.translation.x + moved.x, a.translation.y + moved.y, a.translation.z + moved.z, 0.0f};
    out.rotation = Multiply(a.rotation, b.rotation);
    out.scale = {a.scale.x * b.scale.x, a.scale.y * b.scale.y, a.scale.z * b.scale.z, 0.0f};
    return out;
}

// The transform that b, composed onto it, turns into a.
HkQsTransform TakeAway(const HkQsTransform& a, const HkQsTransform& b)
{
    HkQsTransform out;
    // The inverse with its sign turned over (w negated): the same rotation, but the sign
    // decides which way the blend goes on.
    out.rotation = Multiply(a.rotation, {b.rotation.x, b.rotation.y, b.rotation.z, -b.rotation.w});
    const Vec3 moved = Rotate(out.rotation, b.translation);
    out.translation = {a.translation.x - moved.x, a.translation.y - moved.y, a.translation.z - moved.z, 0.0f};
    out.scale = {a.scale.x / b.scale.x, a.scale.y / b.scale.y, a.scale.z / b.scale.z, 0.0f};
    return out;
}

// @func 0x00A4ED88 hkaBlender::blend (floats, a weight per value)
void BlendValues(float* values, float* gathered, const float* samples, const float* sampleWeights, float amount,
                 int32_t count, QuantizedBlendMode mode)
{
    for (int32_t i = 0; i < count; ++i) {
        if (mode == QuantizedBlendMode::Normal)
            values[i] += (samples[i] - values[i]) * BlendShare(gathered[i], sampleWeights[i], amount);
        else
            values[i] += (mode == QuantizedBlendMode::Additive ? samples[i] : -samples[i]) * sampleWeights[i] * amount;
    }
}

// @func 0x00A4E9A0 hkaSampleBlendJob multiply weights
void MultiplyWeights(float* weights, const float* factors, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
        weights[i] *= factors[i];
}

// @func 0x00A4EB08 hkaSampleBlendJob normalize rotations
void NormalizeRotations(HkQsTransform* transforms, int32_t count)
{
    for (int32_t i = 0; i < count; ++i) {
        Vec4& q = transforms[i].rotation;
        const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        if (length > 0.0f)
            q = {q.x / length, q.y / length, q.z / length, q.w / length};
    }
}

// Parents come before their children, so each parent is in model space already.
// @func 0x00A4E750 hkaSkeletonUtils::transformLocalPoseToModelPose (in place)
void LocalToModel(HkQsTransform* transforms, const int16_t* parents, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
        if (parents[i] >= 0)
            transforms[i] = Compose(transforms[parents[i]], transforms[i]);
}

} // namespace

// The blended rotations are left at whatever length they come out.
// @func 0x00A4F248 hkaBlender::blend (transforms, a weight per bone)
void BlendQuantizedPose(HkQsTransform* pose, float* gathered, const HkQsTransform* samples, const float* sampleWeights,
                        float amount, int32_t count, QuantizedBlendMode mode, bool slerp)
{
    const auto turn = slerp ? SlerpRotation : LerpRotation;
    for (int32_t i = 0; i < count; ++i) {
        HkQsTransform& out = pose[i];
        if (mode == QuantizedBlendMode::Normal) {
            const float share = BlendShare(gathered[i], sampleWeights[i], amount);
            out.translation = Lerp(out.translation, samples[i].translation, share);
            out.rotation = turn(out.rotation, samples[i].rotation, share);
            out.scale = Lerp(out.scale, samples[i].scale, share);
            continue;
        }
        // An offset leaves the gathered weight alone.
        const float share = sampleWeights[i] * amount;
        const HkQsTransform moved =
            mode == QuantizedBlendMode::Additive ? Compose(out, samples[i]) : TakeAway(out, samples[i]);
        out.translation = Lerp(out.translation, moved.translation, share);
        out.rotation = turn(out.rotation, moved.rotation, share);
        out.scale = Lerp(out.scale, moved.scale, share);
    }
}

bool CanUseQuantizedBlendJob(const HkaAnimatedSkeleton& skeleton)
{
    if (skeleton.controlCount == 0 || !skeleton.skeleton)
        return false;
    return std::all_of(skeleton.controls, skeleton.controls + skeleton.controlCount,
                       [&](const HkaAnimationControl* control) {
                           const HkaAnimation* animation = control->binding ? control->binding->animation : nullptr;
                           return animation && animation->type == HkaAnimation::kType_Special && !control->mapper &&
                                  QuantizedBoneCount(*animation) == skeleton.skeleton->boneCount;
                       });
}

// NOTE: the weights a control gives single bones play no part, as on the console.
// @func 0x00A4CEC8 hkaSampleBlendJob::build
// @func 0x00A4CE2C hkaSampleBlendJob::initData
// @func 0x00A4CDF4 hkaSampleBlendJob::destroyData
QuantizedBlendJob BuildQuantizedBlendJob(const HkaAnimatedSkeleton& skeleton, HkQsTransform* transformsOut,
                                         float* floatsOut)
{
    QuantizedBlendJob job;
    job.skeleton = skeleton.skeleton;
    job.transformsOut = transformsOut;
    job.floatsOut = floatsOut;
    for (int32_t i = 0; i < skeleton.controlCount; ++i) {
        const HkaAnimationControl& control = *skeleton.controls[i];
        if (control.weight == 0.0f)
            continue;
        QuantizedBlendJob::Clip clip;
        clip.animation = control.binding->animation;
        clip.time = control.localTime;
        clip.weight = control.weight;
        if (control.binding->blendHint == HkaAnimationBinding::kBlend_Additive)
            clip.mode = QuantizedBlendMode::Additive;
        job.clips.push_back(clip);
    }
    return job;
}

// Clips are blended in one after the other, each by its share of the weights so far, on top
// of the reference pose.
// NOTE: the console samples ahead in a small ring of buffers (its SPU build streams the clip
// data in meanwhile), and can mirror a clip; the game's jobs never ask for that.
// @func 0x00A4D050 hkaSampleBlendJob::process
void RunQuantizedBlendJob(const QuantizedBlendJob& job)
{
    const HkaSkeleton& skeleton = *job.skeleton;
    const int32_t numBones = std::max(skeleton.boneCount, 0);
    const int32_t numFloats = std::max(skeleton.floatSlotCount, 0);

    std::vector<HkQsTransform> pose(size_t(numBones), HkQsTransform{});
    if (skeleton.referencePose)
        std::copy_n(skeleton.referencePose, std::min(numBones, skeleton.referenceCount), pose.data());
    std::vector<float> floats(size_t(numFloats), 0.0f);
    if (skeleton.referenceFloats)
        std::copy_n(skeleton.referenceFloats, std::min(numFloats, skeleton.referenceFloatCount), floats.data());
    std::vector<float> boneWeights(size_t(numBones), 0.0f), floatWeights(size_t(numFloats), 0.0f);

    std::vector<HkQsTransform> samples = pose;
    std::vector<float> floatSamples = floats, sampleWeights(size_t(numBones), 0.0f),
                       floatSampleWeights(size_t(numFloats), 0.0f);
    float totalWeight = 0.0f;
    for (const QuantizedBlendJob::Clip& clip : job.clips) {
        QuantizedSampleBones(*clip.animation, &skeleton, clip.time, numBones, samples.data(), sampleWeights.data(),
                             numFloats, floatSamples.data(), floatSampleWeights.data());
        if (clip.boneWeights)
            MultiplyWeights(sampleWeights.data(), clip.boneWeights, numBones);
        if (clip.floatWeights)
            MultiplyWeights(floatSampleWeights.data(), clip.floatWeights, numFloats);

        totalWeight += clip.weight;
        const float amount = totalWeight != 0.0f ? clip.weight / totalWeight : 0.0f;
        BlendQuantizedPose(pose.data(), boneWeights.data(), samples.data(), sampleWeights.data(), amount, numBones,
                           clip.mode, job.slerpRotations);
        BlendValues(floats.data(), floatWeights.data(), floatSamples.data(), floatSampleWeights.data(), amount,
                    numFloats, clip.mode);
    }

    if (job.normalizeRotations)
        NormalizeRotations(pose.data(), numBones);
    if (job.toModelSpace && skeleton.parentIndices)
        LocalToModel(pose.data(), skeleton.parentIndices, std::min(numBones, skeleton.parentCount));

    if (job.transformsOut)
        std::copy(pose.begin(), pose.end(), job.transformsOut);
    if (job.floatsOut)
        std::copy(floats.begin(), floats.end(), job.floatsOut);
    if (job.boneWeightsOut)
        std::copy(boneWeights.begin(), boneWeights.end(), job.boneWeightsOut);
    if (job.floatWeightsOut)
        std::copy(floatWeights.begin(), floatWeights.end(), job.floatWeightsOut);
}

} // namespace sly::anim
