// openTIT - combining the animation controls of a skeleton into one pose
// (hkaAnimatedSkeleton::sampleAndCombine..., hkaBlender and the pose
// mapping of hkaSkeletonMapperUtils).
//
// Normal controls are averaged by weight, the reference pose filling up
// to the skeleton's weight threshold; additive controls are then layered
// on top one after the other. A control with a skeleton mapper plays a
// clip made for another skeleton, carried over to this one bone by bone.
#pragma once

#include "sly/anim/AnimHavok.h"

namespace sly {
namespace anim {

// One control's sampled tracks and how to blend them.
struct BlendJob {
    int32_t lastTrack = -1;            // tracks 0..lastTrack are blended
    int32_t numTargets = 0;            // bones (or float slots) there are
    float weight = 0.0f;
    const uint8_t* trackWeights = nullptr;  // 255 = full; null: all full
    const int16_t* trackToTarget = nullptr; // null: track i drives target i; negative: none
};
// Adds the weighted samples to `sums` and the weights used to `weights`
// (may be null). Rotations are summed in the hemisphere of the sum so far.
void BlendNormal(const BlendJob& job, const HkQsTransform* samples, HkQsTransform* sums, float* weights);
void BlendFloats(const BlendJob& job, const float* samples, float* sums, float* weights);
// Moves each target towards (sample * target) by the weight.
void BlendAdditive(const BlendJob& job, const HkQsTransform* samples, HkQsTransform* targets);
// Divides the sums by their weights and normalizes the rotations.
void NormalizeBlend(HkQsTransform* sums, const float* weights, int32_t count);

// Which tracks a mapped control reads and which bones it drives.
struct MapperTracks {
    std::vector<int16_t> trackOfBoneA;  // per bone of skeleton A: the clip's track, or -1
    std::vector<int16_t> trackOfBoneB;  // per bone of skeleton B: its place in bonesB, or -1
    std::vector<int16_t> bonesB;        // the bones of B that get a transform
};
MapperTracks BuildMapperTracks(const HkaSkeletonMapper& mapper, const HkaAnimationBinding& binding);

// Carries local transforms of skeleton A over to skeleton B. poseB must
// hold B's reference transforms. With maps, poseA / poseB hold only the
// tracks they list. Additive poses are taken relative to the reference
// poses. Per-bone weights are carried along when given.
void MapPoseLocalSpace(const HkaSkeletonMapper& mapper, const HkQsTransform* poseA, HkQsTransform* poseB,
                       const int16_t* trackOfBoneA, const int16_t* trackOfBoneB, bool additive,
                       const float* weightsA = nullptr, float* weightsB = nullptr);

// Every track of the control at its local time; with a mapper, one
// transform per bone it drives.
void SampleControlTracks(const HkaAnimationControl& control, std::vector<HkQsTransform>& transforms,
                         std::vector<float>& floats);

// The annotations of every track whose time lies in [time, time + dt), or
// before the end of that span once it has wrapped around the clip's end; at
// most `max` of them. field_00 of each is its track. Returns their number.
uint32_t CollectAnnotations(const HkaAnimation& animation, float time, float dt, HkaAnnotation* out, uint32_t max);

// The first numTransforms bones and numFloats float slots.
// NOTE: controls with a mapper are not supported here (the console samples
// their clip without mapping it).
void SampleAndCombinePartialAnimations(const HkaAnimatedSkeleton& skeleton, HkQsTransform* poseLocal,
                                       int32_t numTransforms, float* floats, int32_t numFloats);
// The whole skeleton. `floats` may be null.
void SampleAndCombineAnimations(const HkaAnimatedSkeleton& skeleton, HkQsTransform* poseLocal, float* floats);
// Only the listed bones / float slots, in the order given.
void SampleAndCombineIndividualBones(const HkaAnimatedSkeleton& skeleton, HkQsTransform* localOut,
                                     const int16_t* bones, int32_t numBones);
void SampleAndCombineIndividualSlots(const HkaAnimatedSkeleton& skeleton, float* floatsOut, const int16_t* slots,
                                     int32_t numSlots);
void SampleAndCombineSingleBone(const HkaAnimatedSkeleton& skeleton, HkQsTransform& localOut, int16_t bone);
void SampleAndCombineSingleSlot(const HkaAnimatedSkeleton& skeleton, float& floatOut, int16_t slot);

} // namespace anim
} // namespace sly
