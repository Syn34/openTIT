// hkaMirroredSkeleton: turns a local-space pose into its left / right mirror image.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace hk::anim {

// The mirror of each bone's frame as a half turn (a pure quaternion about the mirror
// plane's normal); a point p mirrors to -(turn rotated p). Entry 0 belongs to model space,
// the frame root bones live in, entry 1 + i to bone i.
struct MirrorFrames {
    const Quaternion* turns;
    const Quaternion& ofBone(int bone) const { return turns[1 + bone]; }   // bone -1: model space
};

// Mirrors numBones local transforms in place, then swaps the bones that are each other's
// counterpart (pairs[i]: the bone paired with i, or negative).
void mirrorPairedBones(QsTransform* pose, const std::int16_t* parentIndices, const MirrorFrames& frames,
                       const std::int16_t* pairs, int numBones);
// The same for additive transforms, which apply in the parent's frame on both sides.
void mirrorPairedAdditiveBones(QsTransform* pose, const std::int16_t* parentIndices, const MirrorFrames& frames,
                               const std::int16_t* pairs, int numBones);

} // namespace hk::anim
