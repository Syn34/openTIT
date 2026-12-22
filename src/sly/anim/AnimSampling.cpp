// openTIT - combining the animation controls of a skeleton (see AnimSampling.h).
#include "sly/anim/AnimSampling.h"

#include "middleware/havok/hkAnimationSampling.h"
#include "sly/anim/AnimIk.h"
#include "sly/anim/AnimQuantizedBlend.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace anim {

namespace {

using ape::Vec3;
using ape::Vec4;

constexpr float kMinWeight = 1.1920929e-07f;

const Vec4 kIdentityQuat{0.0f, 0.0f, 0.0f, 1.0f};
const HkQsTransform kZeroTransform{{0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};

Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
Vec3 Scale(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s, 0.0f}; }
Vec3 Scale(const Vec3& a, const Vec3& s) { return {a.x * s.x, a.y * s.y, a.z * s.z, 0.0f}; }
float Length(const Vec3& a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
Vec3 Lerp(const Vec3& a, const Vec3& b, float t) { return Add(Scale(a, 1.0f - t), Scale(b, t)); }
Vec3 Normalized(const Vec3& a)
{
    const float length = Length(a);
    return length > 0.0f ? Scale(a, 1.0f / length) : Vec3{};
}

float Dot(const Vec4& a, const Vec4& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
Vec4 Scale(const Vec4& a, float s) { return {a.x * s, a.y * s, a.z * s, a.w * s}; }
Vec4 Add(const Vec4& a, const Vec4& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
Vec4 Normalized(const Vec4& q)
{
    const float length = std::sqrt(Dot(q, q));
    return length > 0.0f ? Scale(q, 1.0f / length) : kIdentityQuat;
}
Vec4 Conjugate(const Vec4& q) { return {-q.x, -q.y, -q.z, q.w}; }
Vec4 Multiply(const Vec4& a, const Vec4& b)
{
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
Vec3 Rotate(const Vec4& q, const Vec3& v)
{
    const Vec4 r = Multiply(Multiply(q, {v.x, v.y, v.z, 0.0f}), Conjugate(q));
    return {r.x, r.y, r.z, 0.0f};
}

// a followed out from b's frame, without taking a's scale into b's translation (the
// blending code composes local transforms this way).
HkQsTransform Compose(const HkQsTransform& a, const HkQsTransform& b)
{
    HkQsTransform out;
    out.translation = Add(a.translation, Rotate(a.rotation, b.translation));
    out.rotation = Multiply(a.rotation, b.rotation);
    out.scale = Scale(a.scale, b.scale);
    return out;
}

HkQsTransform Inverse(const HkQsTransform& t)
{
    HkQsTransform out;
    out.rotation = Conjugate(t.rotation);
    out.translation = Scale(Rotate(out.rotation, t.translation), -1.0f);
    out.scale = {1.0f / t.scale.x, 1.0f / t.scale.y, 1.0f / t.scale.z, 0.0f};
    return out;
}

// The weighted sum both the controls and the reference pose go into.
void Accumulate(HkQsTransform& sum, const HkQsTransform& sample, float weight)
{
    sum.translation = Add(sum.translation, Scale(sample.translation, weight));
    sum.scale = Add(sum.scale, Scale(sample.scale, weight));
    const float sign = Dot(sum.rotation, sample.rotation) < 0.0f ? -weight : weight;
    sum.rotation = Add(sum.rotation, Scale(sample.rotation, sign));
}

void Layer(HkQsTransform& target, const HkQsTransform& sample, float weight)
{
    const HkQsTransform layered = Compose(sample, target);
    target.translation = Lerp(target.translation, layered.translation, weight);
    target.scale = Lerp(target.scale, layered.scale, weight);
    const float sign = Dot(target.rotation, layered.rotation) < 0.0f ? -weight : weight;
    target.rotation =
        Normalized(Add(Scale(target.rotation, 1.0f - weight), Scale(layered.rotation, sign)));
}

// Calls fn(track, target, weight) for every track of the job that drives something.
template <class Fn>
void ForEachTrack(const BlendJob& job, Fn&& fn)
{
    for (int32_t track = 0; track <= job.lastTrack; ++track) {
        const int32_t target = job.trackToTarget ? job.trackToTarget[track] : track;
        if (target < 0 || target >= job.numTargets)
            continue;
        const float own = job.trackWeights ? float(job.trackWeights[track]) * (1.0f / 255.0f) : 1.0f;
        fn(track, target, job.weight * own);
    }
}

// Whether the control takes part in the pass for clips of the given blend hint.
bool Takes(const HkaAnimationControl& control, int8_t blendHint)
{
    return control.binding && control.binding->animation && control.weight >= kMinWeight
           && control.binding->blendHint == blendHint;
}

const HkQsTransform& ReferenceTransform(const HkaSkeleton* skeleton, int32_t bone)
{
    static const HkQsTransform kIdentity;
    return skeleton && skeleton->referencePose && bone < skeleton->referenceCount ? skeleton->referencePose[bone]
                                                                                : kIdentity;
}

// The reference pose makes up what the normal controls leave below the threshold.
void FillWithReference(const HkaAnimatedSkeleton& skeleton, HkQsTransform* sums, float* weights,
                       const int16_t* bones, int32_t count)
{
    const float threshold = skeleton.referencePoseWeightThreshold;
    for (int32_t i = 0; i < count; ++i) {
        // NOTE: with a zero threshold a bone no control drives has no weight at all; the
        // console divides by zero there, the port falls back to the reference pose.
        float fill = threshold - weights[i];
        if (fill <= 0.0f) {
            if (weights[i] > 0.0f)
                continue;
            fill = 1.0f;
        }
        Accumulate(sums[i], ReferenceTransform(skeleton.skeleton, bones ? bones[i] : i), fill);
        weights[i] += fill;
    }
}

void NormalizeFloats(float* sums, const float* weights, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
        if (weights[i] > 0.0f)
            sums[i] /= weights[i];
}

// Weight bytes cover the control's own tracks; a mapped control may drive more bones.
const uint8_t* TrackWeights(const HkaAnimationControl& control, int32_t numTracks, std::vector<uint8_t>& scratch)
{
    if (!control.transformTrackWeights || int32_t(control.trackWeightStorage.size()) >= numTracks)
        return control.transformTrackWeights;
    scratch.assign(control.trackWeightStorage.begin(), control.trackWeightStorage.end());
    scratch.resize(size_t(numTracks), 0xFF);
    return scratch.data();
}

const int16_t* DataOrNull(const std::vector<int16_t>& map) { return map.empty() ? nullptr : map.data(); }

// The track of a binding's map that drives `target`, or -1.
int32_t TrackDriving(const std::vector<int16_t>& map, int32_t target)
{
    if (map.empty())
        return target;
    if (target < int32_t(map.size()) && map[size_t(target)] == target)
        return target;
    const auto it = std::find(map.begin(), map.end(), int16_t(target));
    return it == map.end() ? -1 : int32_t(it - map.begin());
}

} // namespace

// -- blending ------------------------------------------------------------------------

// @func 0x00A562B8 hkaBlender::blendNormal
void BlendNormal(const BlendJob& job, const HkQsTransform* samples, HkQsTransform* sums, float* weights)
{
    ForEachTrack(job, [&](int32_t track, int32_t bone, float weight) {
        Accumulate(sums[bone], samples[track], weight);
        if (weights)
            weights[bone] += weight;
    });
}

// @func 0x00A55EF0 hkaBlender::blendNormal (float tracks)
void BlendFloats(const BlendJob& job, const float* samples, float* sums, float* weights)
{
    ForEachTrack(job, [&](int32_t track, int32_t slot, float weight) {
        sums[slot] += samples[track] * weight;
        if (weights)
            weights[slot] += weight;
    });
}

// @func 0x00A56700 hkaBlender::blendAdditive
void BlendAdditive(const BlendJob& job, const HkQsTransform* samples, HkQsTransform* targets)
{
    ForEachTrack(job, [&](int32_t track, int32_t bone, float weight) { Layer(targets[bone], samples[track], weight); });
}

void NormalizeBlend(HkQsTransform* sums, const float* weights, int32_t count)
{
    for (int32_t i = 0; i < count; ++i) {
        const float inverse = 1.0f / weights[i];
        sums[i].translation = Scale(sums[i].translation, inverse);
        sums[i].scale = Scale(sums[i].scale, inverse);
        sums[i].rotation = Normalized(sums[i].rotation);
    }
}

// -- skeleton mapping --------------------------------------------------------------------

// Bones of B follow a simple mapping when A's bone is animated, and a chain mapping when
// every bone of A's chain is.
// NOTE: an empty track map means "track i drives bone i" in the port, as it does when
// clips are played without a mapper.
// @func 0x00A41E60 hkaSkeletonMapperUtils::calcMappingTracks (NOTE: name guessed)
MapperTracks BuildMapperTracks(const HkaSkeletonMapper& mapper, const HkaAnimationBinding& binding)
{
    MapperTracks out;
    const int32_t numBonesA = mapper.skeletonA->boneCount;
    const int32_t numBonesB = mapper.skeletonB->boneCount;
    out.trackOfBoneA.assign(size_t(numBonesA), -1);
    if (binding.trackToBone.empty()) {
        for (int32_t i = 0; i < std::min(numBonesA, binding.animation->transformTrackCount); ++i)
            out.trackOfBoneA[size_t(i)] = int16_t(i);
    }
    const size_t numTracks = size_t(std::max(binding.animation->transformTrackCount, 0));
    for (size_t track = 0; track < std::min(binding.trackToBone.size(), numTracks); ++track) {
        const int32_t bone = binding.trackToBone[track];
        if (bone >= 0 && bone < numBonesA)
            out.trackOfBoneA[size_t(bone)] = int16_t(track);
    }

    for (int32_t i = 0; i < mapper.simpleMappingCount; ++i)
        if (out.trackOfBoneA[size_t(mapper.simpleMappings[i].boneA)] >= 0)
            out.bonesB.push_back(mapper.simpleMappings[i].boneB);

    std::vector<int16_t> chainA, chainB;
    for (int32_t i = 0; i < mapper.chainMappingCount; ++i) {
        const HkaChainMapping& chain = mapper.chainMappings[i];
        if (!BonesBetween(*mapper.skeletonA, chain.startBoneA, chain.endBoneA, chainA)
            || !BonesBetween(*mapper.skeletonB, chain.startBoneB, chain.endBoneB, chainB))
            continue;
        const bool animated = std::all_of(chainA.begin(), chainA.end(),
                                          [&](int16_t bone) { return out.trackOfBoneA[size_t(bone)] >= 0; });
        if (animated)
            out.bonesB.insert(out.bonesB.end(), chainB.begin(), chainB.end());
    }

    out.trackOfBoneB.assign(size_t(numBonesB), -1);
    for (size_t track = 0; track < out.bonesB.size(); ++track)
        out.trackOfBoneB[size_t(out.bonesB[track])] = int16_t(track);
    return out;
}

// @func 0x00A425D8 hkaSkeletonMapperUtils::mapPoseLocalSpace
void MapPoseLocalSpace(const HkaSkeletonMapper& mapper, const HkQsTransform* poseA, HkQsTransform* poseB,
                       const int16_t* trackOfBoneA, const int16_t* trackOfBoneB, bool additive, const float* weightsA,
                       float* weightsB)
{
    const HkaSkeleton& skeletonA = *mapper.skeletonA;
    const HkaSkeleton& skeletonB = *mapper.skeletonB;
    const auto placeA = [&](int32_t bone) { return trackOfBoneA ? int32_t(trackOfBoneA[bone]) : bone; };
    const auto placeB = [&](int32_t bone) { return trackOfBoneB ? int32_t(trackOfBoneB[bone]) : bone; };

    // An additive pose is applied to A's reference pose first, and taken off B's at the end.
    std::vector<HkQsTransform> fullA;
    if (additive) {
        int32_t highest = -1;
        for (int32_t bone = 0; bone < skeletonA.boneCount; ++bone)
            highest = std::max(highest, placeA(bone));
        fullA.resize(size_t(highest + 1));
        for (int32_t bone = 0; bone < skeletonA.boneCount; ++bone)
            if (const int32_t at = placeA(bone); at >= 0)
                fullA[size_t(at)] = Compose(poseA[at], ReferenceTransform(&skeletonA, bone));
        poseA = fullA.data();
    }

    for (int32_t i = 0; i < mapper.simpleMappingCount; ++i) {
        const HkaSimpleMapping& mapping = mapper.simpleMappings[i];
        const int32_t a = placeA(mapping.boneA), b = placeB(mapping.boneB);
        if (a < 0 || b < 0)
            continue;
        const HkQsTransform& from = mapping.aFromBTransform;
        poseB[b].translation = Add(from.translation, Scale(poseA[a].translation, from.scale));
        poseB[b].rotation = Multiply(from.rotation, poseA[a].rotation);
        poseB[b].scale = poseA[a].scale;
        if (weightsA && weightsB)
            weightsB[b] = weightsA[a];
    }

    for (int32_t i = 0; i < mapper.chainMappingCount; ++i) {
        const HkaChainMapping& chain = mapper.chainMappings[i];
        // A's chain: its length and where its end lies, seen from the start bone.
        float lengthA = 0.0f;
        Vec3 endInA{}, endInB{};
        bool usable = true;
        for (int32_t bone = chain.endBoneA; bone > chain.startBoneA; bone = skeletonA.parentIndices[bone]) {
            const int32_t at = placeA(bone);
            if (at < 0 || (weightsA && weightsA[at] == 0.0f)) {
                usable = false;
                break;
            }
            endInA = Add(Rotate(poseA[at].rotation, endInA), poseA[at].translation);
            lengthA += Length(poseA[at].translation);
        }
        const int32_t startA = placeA(chain.startBoneA);
        if (!usable || startA < 0 || (weightsA && weightsA[startA] == 0.0f))
            continue;

        // B's chain keeps its shape but takes on A's length.
        const Vec3 stretch = Scale(chain.inverseLengthA, lengthA);
        int32_t numBonesB = 1;
        for (int32_t bone = chain.endBoneB; bone > chain.startBoneB; bone = skeletonB.parentIndices[bone]) {
            HkQsTransform& local = poseB[placeB(bone)];
            local.translation = Scale(local.translation, stretch);
            endInB = Add(Rotate(local.rotation, endInB), local.translation);
            ++numBonesB;
        }

        // The start bone follows A's, turned so that the ends of both chains line up.
        const HkQsTransform& fromStart = chain.startAFromBTransform;
        HkQsTransform& start = poseB[placeB(chain.startBoneB)];
        start.translation = Add(fromStart.translation, Scale(poseA[startA].translation, fromStart.scale));
        start.rotation = Multiply(fromStart.rotation, poseA[startA].rotation);
        start.scale = poseA[startA].scale;
        const Vec4 turn = ShortestTurn(Normalized(endInB), Normalized(endInA));
        start.rotation = Multiply(start.rotation, Multiply(turn, Conjugate(chain.referenceTurn)));
        poseB[placeB(chain.endBoneB)].rotation =
            Multiply(chain.endAFromBRotation, poseA[placeA(chain.endBoneA)].rotation);

        if (weightsA && weightsB) {
            float weight = weightsA[placeA(chain.endBoneA)];
            const float step = numBonesB > 1 ? (weightsA[startA] - weight) / float(numBonesB - 1) : 0.0f;
            for (int32_t bone = chain.endBoneB; bone >= chain.startBoneB; bone = skeletonB.parentIndices[bone]) {
                weightsB[placeB(bone)] = weight;
                weight += step;
            }
        }
    }

    if (additive) {
        for (int32_t bone = 0; bone < skeletonB.boneCount; ++bone)
            if (const int32_t at = placeB(bone); at >= 0)
                poseB[at] = Compose(poseB[at], Inverse(ReferenceTransform(&skeletonB, bone)));
    }
}

// @func 0x00A64FA8 hkaAnimation::getAnnotations
uint32_t CollectAnnotations(const HkaAnimation& animation, float time, float dt, HkaAnnotation* out, uint32_t max)
{
    const float end = time + dt;
    const float wrappedEnd = end > animation.duration ? end - animation.duration : -3.4028235e38f;
    uint32_t count = 0;
    for (size_t track = 0; track < animation.tracks.size(); ++track) {
        for (const HkaAnnotation& a : animation.tracks[track].annotations) {
            if (count == max)
                return count;
            if ((time <= a.time && a.time < end) || a.time < wrappedEnd) {
                out[count] = a;
                out[count++].field_00 = uint32_t(track);
            }
        }
    }
    return count;
}

// -- controls ------------------------------------------------------------------------------

// @func 0x00A4BDEC hkaDefaultAnimationControl::sampleTracks
void SampleControlTracks(const HkaAnimationControl& control, std::vector<HkQsTransform>& transforms,
                         std::vector<float>& floats)
{
    const HkaAnimationBinding& binding = *control.binding;
    const HkaAnimation& animation = *binding.animation;
    transforms.resize(size_t(std::max(animation.transformTrackCount, 0)));
    floats.resize(size_t(std::max(animation.floatTrackCount, 0)));
    HkAnimationSampleAllTracks(&animation, control.localTime, transforms.data(), floats.data());
    if (!control.mapper)
        return;

    const MapperTracks tracks = BuildMapperTracks(*control.mapper, binding);
    std::vector<HkQsTransform> mapped;
    mapped.reserve(tracks.bonesB.size());
    for (int16_t bone : tracks.bonesB)
        mapped.push_back(ReferenceTransform(control.mapper->skeletonB, bone));
    MapPoseLocalSpace(*control.mapper, transforms.data(), mapped.data(), tracks.trackOfBoneA.data(),
                      tracks.trackOfBoneB.data(), binding.blendHint == HkaAnimationBinding::kBlend_Additive);
    transforms = std::move(mapped);
}

namespace {

// The two passes every variant makes: the normal controls, the finishing of their
// average, then the additive controls. `blend(control, additive)` does one control.
template <class BlendFn, class FinishFn>
void CombineControls(const HkaAnimatedSkeleton& skeleton, BlendFn&& blend, FinishFn&& finish)
{
    for (int32_t i = 0; i < skeleton.controlCount; ++i)
        if (Takes(*skeleton.controls[i], HkaAnimationBinding::kBlend_Normal))
            blend(*skeleton.controls[i], false);
    finish();
    for (int32_t i = 0; i < skeleton.controlCount; ++i)
        if (Takes(*skeleton.controls[i], HkaAnimationBinding::kBlend_Additive))
            blend(*skeleton.controls[i], true);
}

void Combine(const HkaAnimatedSkeleton& skeleton, HkQsTransform* pose, int32_t numTransforms, float* floats,
             int32_t numFloats, bool mapControls)
{
    std::fill_n(pose, std::max(numTransforms, 0), kZeroTransform);
    std::fill_n(floats, std::max(numFloats, 0), 0.0f);
    std::vector<float> boneWeights(size_t(std::max(numTransforms, 0)), 0.0f);
    std::vector<float> slotWeights(size_t(std::max(numFloats, 0)), 0.0f);
    std::vector<HkQsTransform> samples;
    std::vector<float> floatSamples;
    std::vector<uint8_t> weightScratch;

    CombineControls(
        skeleton,
        [&](const HkaAnimationControl& control, bool additive) {
            const HkaAnimationBinding& binding = *control.binding;
            MapperTracks mapped;
            const int16_t* trackToBone = DataOrNull(binding.trackToBone);
            BlendJob job;
            job.weight = control.weight;
            job.numTargets = numTransforms;
            if (mapControls) {
                SampleControlTracks(control, samples, floatSamples);
                if (control.mapper) {
                    mapped = BuildMapperTracks(*control.mapper, binding);
                    trackToBone = mapped.bonesB.data();
                }
            } else {
                // Only the tracks up to the last one that matters are decompressed.
                const int32_t numTracks = std::max(binding.animation->transformTrackCount, 0);
                samples.resize(size_t(numTracks));
                floatSamples.resize(size_t(std::max(binding.animation->floatTrackCount, 0)));
                const int32_t used = trackToBone ? std::min(numTracks, int32_t(binding.trackToBone.size())) : numTracks;
                const int32_t last = hk::anim::findLastSampledTrack(
                    trackToBone, TrackWeights(control, used, weightScratch), numTransforms, used);
                samples.resize(size_t(last + 1));
                HkControlSamplePartialTracks(&control, uint32_t(last + 1), samples.data(),
                                             uint32_t(numFloats > 0 ? floatSamples.size() : 0), floatSamples.data());
            }
            job.trackToTarget = trackToBone;
            job.lastTrack = int32_t(samples.size()) - 1;
            if (trackToBone && !(mapControls && control.mapper))
                job.lastTrack = std::min(job.lastTrack, int32_t(binding.trackToBone.size()) - 1);
            job.trackWeights = TrackWeights(control, job.lastTrack + 1, weightScratch);
            if (additive)
                BlendAdditive(job, samples.data(), pose);
            else
                BlendNormal(job, samples.data(), pose, boneWeights.data());

            // Float tracks go by the control's weight alone in the port (it keeps no per-track
            // float weights; the console's start out full and the game never changes them).
            BlendJob floatJob;
            floatJob.weight = control.weight;
            floatJob.numTargets = numFloats;
            floatJob.trackToTarget = DataOrNull(binding.floatTrackToSlot);
            floatJob.lastTrack = int32_t(floatSamples.size()) - 1;
            if (floatJob.trackToTarget)
                floatJob.lastTrack = std::min(floatJob.lastTrack, int32_t(binding.floatTrackToSlot.size()) - 1);
            BlendFloats(floatJob, floatSamples.data(), floats, slotWeights.data());
        },
        [&]() {
            FillWithReference(skeleton, pose, boneWeights.data(), nullptr, numTransforms);
            NormalizeBlend(pose, boneWeights.data(), numTransforms);
            NormalizeFloats(floats, slotWeights.data(), numFloats);
        });
}

} // namespace

// Skeletons playing only quantized clips go through the sample-and-blend job instead.
// @func 0x00A45C30 hkaAnimatedSkeleton::sampleAndCombinePartialAnimations
void SampleAndCombinePartialAnimations(const HkaAnimatedSkeleton& skeleton, HkQsTransform* poseLocal,
                                       int32_t numTransforms, float* floats, int32_t numFloats)
{
    if (!CanUseQuantizedBlendJob(skeleton)) {
        Combine(skeleton, poseLocal, numTransforms, floats, numFloats, false);
        return;
    }
    std::vector<HkQsTransform> pose(size_t(std::max(skeleton.skeleton->boneCount, 0)));
    std::vector<float> slots(size_t(std::max(skeleton.skeleton->floatSlotCount, 0)));
    RunQuantizedBlendJob(BuildQuantizedBlendJob(skeleton, pose.data(), slots.data()));
    std::copy_n(pose.data(), std::clamp(numTransforms, 0, int32_t(pose.size())), poseLocal);
    std::copy_n(slots.data(), std::clamp(numFloats, 0, int32_t(slots.size())), floats);
}

// @func 0x00A46C28 hkaAnimatedSkeleton::sampleAndCombineAnimations
void SampleAndCombineAnimations(const HkaAnimatedSkeleton& skeleton, HkQsTransform* poseLocal, float* floats)
{
    if (CanUseQuantizedBlendJob(skeleton)) {
        RunQuantizedBlendJob(BuildQuantizedBlendJob(skeleton, poseLocal, floats));
        return;
    }
    Combine(skeleton, poseLocal, skeleton.skeleton->boneCount, floats, floats ? skeleton.skeleton->floatSlotCount : 0,
            true);
}

// @func 0x00A48800 hkaAnimatedSkeleton::sampleAndCombineIndividualBones
void SampleAndCombineIndividualBones(const HkaAnimatedSkeleton& skeleton, HkQsTransform* localOut,
                                     const int16_t* bones, int32_t numBones)
{
    std::fill_n(localOut, numBones, kZeroTransform);
    std::vector<float> weights(size_t(numBones), 0.0f);
    std::vector<HkQsTransform> samples;
    CombineControls(
        skeleton,
        [&](const HkaAnimationControl& control, bool additive) {
            const HkaAnimationBinding& binding = *control.binding;
            samples.resize(size_t(std::max(binding.animation->transformTrackCount, 0)));
            HkAnimationSampleTracks(binding.animation, control.localTime, samples.data());
            for (int32_t i = 0; i < numBones; ++i) {
                const int32_t track = TrackDriving(binding.trackToBone, bones[i]);
                if (track < 0 || track >= int32_t(samples.size()))
                    continue;
                float weight = control.weight;
                if (control.transformTrackWeights && track < int32_t(control.trackWeightStorage.size()))
                    weight *= float(control.transformTrackWeights[track]) * (1.0f / 255.0f);
                if (additive)
                    Layer(localOut[i], samples[size_t(track)], weight);
                else
                    Accumulate(localOut[i], samples[size_t(track)], weight);
                weights[size_t(i)] += weight;
            }
        },
        [&]() {
            FillWithReference(skeleton, localOut, weights.data(), bones, numBones);
            NormalizeBlend(localOut, weights.data(), numBones);
        });
}

// @func 0x00A47BE0 hkaAnimatedSkeleton::sampleAndCombineIndividualSlots
void SampleAndCombineIndividualSlots(const HkaAnimatedSkeleton& skeleton, float* floatsOut, const int16_t* slots,
                                     int32_t numSlots)
{
    std::fill_n(floatsOut, numSlots, 0.0f);
    std::vector<float> weights(size_t(numSlots), 0.0f);
    std::vector<float> samples;
    CombineControls(
        skeleton,
        [&](const HkaAnimationControl& control, bool) {
            const HkaAnimationBinding& binding = *control.binding;
            samples.resize(size_t(std::max(binding.animation->floatTrackCount, 0)));
            HkAnimationSampleFloatTracks(binding.animation, control.localTime, samples.data());
            for (int32_t i = 0; i < numSlots; ++i) {
                const int32_t track = TrackDriving(binding.floatTrackToSlot, slots[i]);
                if (track < 0 || track >= int32_t(samples.size()))
                    continue;
                floatsOut[i] += samples[size_t(track)] * control.weight;
                weights[size_t(i)] += control.weight;
            }
        },
        [&]() { NormalizeFloats(floatsOut, weights.data(), numSlots); });
}

// @func 0x00A4A188 hkaAnimatedSkeleton::sampleAndCombineSingleBone
void SampleAndCombineSingleBone(const HkaAnimatedSkeleton& skeleton, HkQsTransform& localOut, int16_t bone)
{
    SampleAndCombineIndividualBones(skeleton, &localOut, &bone, 1);
}

// @func 0x00A497C0 hkaAnimatedSkeleton::sampleAndCombineSingleSlot
void SampleAndCombineSingleSlot(const HkaAnimatedSkeleton& skeleton, float& floatOut, int16_t slot)
{
    SampleAndCombineIndividualSlots(skeleton, &floatOut, &slot, 1);
}

} // namespace anim
} // namespace sly
