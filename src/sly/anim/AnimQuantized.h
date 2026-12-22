// openTIT - hkaQuantizedAnimation decoding.
//
// A quantized clip keeps one data block (HkaAnimation::data, the console's
// big-endian bytes). Every bone transform is 12 scalars (translation, rotation,
// scale, each 4 wide) and every degree of freedom is either static (one value
// for the whole clip) or dynamic (one 16-bit sample per frame, scaled and
// offset per DOF). Rotations are 48-bit "smallest three" quaternions. Bones
// and float slots whose weight byte is zero are not tracks of the clip.
#pragma once
#include <cstdint>
#include <vector>

namespace sly::anim {

struct HkaAnimation;
struct HkaSkeleton;
struct HkQsTransform;

// The pose at `time`: the two frames around it, blended (rotations by
// normalized lerp). Bones without a weight are skipped, so the output is the
// clip's track list; at most `maxTransformTracks` / `maxFloatTracks` are
// written. Values the clip does not animate come from the skeleton's reference
// pose (identity / zero without a skeleton).
void QuantizedSamplePartialTracks(const HkaAnimation& animation, const HkaSkeleton* skeleton, float time,
                                  uint32_t maxTransformTracks, HkQsTransform* transformsOut,
                                  uint32_t maxFloatTracks, float* floatsOut);
void QuantizedSampleTracks(const HkaAnimation& animation, const HkaSkeleton* skeleton, float time,
                           HkQsTransform* transformsOut, float* floatsOut);

// How many bones the clip's data block describes (0: not a valid block).
int32_t QuantizedBoneCount(const HkaAnimation& animation);

// The pose at `time` of the skeleton's first `numBones` bones and `numFloats` float slots,
// each with the weight of its track: 1, or 0 where the clip has none (the value is then the
// reference one).
void QuantizedSampleBones(const HkaAnimation& animation, const HkaSkeleton* skeleton, float time, int32_t numBones,
                          HkQsTransform* transformsOut, float* boneWeightsOut, int32_t numFloats, float* floatsOut,
                          float* floatWeightsOut);

// Reverses the byte order of every multi-byte value of a quantized data block
// (for blocks written little-endian; the decoder reads big-endian).
void SwapQuantizedEndian(std::vector<uint8_t>& data);

// Readies a quantized clip for sampling: sets its frame and track counts from the
// block and keeps the skeleton for the values the clip does not have. The block stays
// as it is (as key frames a level's clips would take ten times the memory). False,
// and the block is dropped, when it is not a valid one.
bool PrepareQuantizedAnimation(HkaAnimation& animation, const HkaSkeleton* skeleton);

} // namespace sly::anim
