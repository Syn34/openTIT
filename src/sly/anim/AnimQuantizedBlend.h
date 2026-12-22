// openTIT - sampling and blending a skeleton's controls in one go when all of them play
// quantized clips (hkaSampleBlendJob; the console can hand it to an SPU).
#pragma once

#include <cstdint>
#include <vector>

#include "sly/anim/AnimHavok.h"

namespace sly::anim {

enum class QuantizedBlendMode { Normal = 0, Additive = 1, Subtractive = -1 };

struct QuantizedBlendJob {
    // One clip to play.
    struct Clip {
        const HkaAnimation* animation = nullptr;
        float time = 0.0f;
        float weight = 0.0f;
        const float* boneWeights = nullptr;    // extra weight per bone; null: all 1
        const float* floatWeights = nullptr;   // per float slot
        QuantizedBlendMode mode = QuantizedBlendMode::Normal;
    };
    std::vector<Clip> clips;
    const HkaSkeleton* skeleton = nullptr;
    bool slerpRotations = false;   // blend rotations along the arc; the game keeps to lerp
    bool normalizeRotations = true;
    bool toModelSpace = false;   // walk the results down the bone hierarchy

    // Where the results go; each may be null. The weights tell how much of each bone or
    // slot came from the clips (0: it kept its reference value).
    HkQsTransform* transformsOut = nullptr;
    float* floatsOut = nullptr;
    float* boneWeightsOut = nullptr;
    float* floatWeightsOut = nullptr;
};

// Whether the job can stand in for the general blending: only quantized clips made for
// this skeleton.
bool CanUseQuantizedBlendJob(const HkaAnimatedSkeleton& skeleton);
// A job playing the skeleton's controls that have a weight.
QuantizedBlendJob BuildQuantizedBlendJob(const HkaAnimatedSkeleton& skeleton, HkQsTransform* transformsOut,
                                         float* floatsOut);
void RunQuantizedBlendJob(const QuantizedBlendJob& job);

// Blends one clip's samples into a pose. `gathered` holds the weight each bone has so far
// and is brought up to date; `amount` is the clip's share of all the clips up to now.
void BlendQuantizedPose(HkQsTransform* pose, float* gathered, const HkQsTransform* samples,
                        const float* sampleWeights, float amount, int32_t count, QuantizedBlendMode mode, bool slerp);

} // namespace sly::anim
