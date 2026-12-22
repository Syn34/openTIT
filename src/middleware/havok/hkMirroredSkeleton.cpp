// hkaMirroredSkeleton; see hkMirroredSkeleton.h.
#include "middleware/havok/hkMirroredSkeleton.h"

#include <utility>

namespace hk::anim {

namespace {

Quaternion multiply(const Quaternion& a, const Quaternion& b)
{
    const Vector4 &p = a.vec, &q = b.vec;
    Quaternion out;
    out.vec = q * p.w + p * q.w + p.cross(q);
    out.vec.w = p.w * q.w - p.dot3(q);
    return out;
}

Quaternion conjugate(const Quaternion& q)
{
    Quaternion out;
    out.vec = {-q.vec.x, -q.vec.y, -q.vec.z, q.vec.w};
    return out;
}

void mirrorTransform(QsTransform& t, const Quaternion& outer, const Quaternion& inner)
{
    t.rotation = multiply(outer, multiply(t.rotation, conjugate(inner)));
    t.translation = rotatedDir(outer, t.translation) * -1.0f;
}

void swapPairs(QsTransform* pose, const std::int16_t* pairs, int numBones)
{
    for (int bone = 0; bone < numBones; ++bone)
        if (pairs[bone] >= 0 && pairs[bone] < bone)
            std::swap(pose[bone], pose[pairs[bone]]);
}

} // namespace

// @func 0x00A5AD70 hkaMirroredSkeleton::mirrorPairedBones
void mirrorPairedBones(QsTransform* pose, const std::int16_t* parentIndices, const MirrorFrames& frames,
                       const std::int16_t* pairs, int numBones)
{
    for (int bone = 0; bone < numBones; ++bone)
        mirrorTransform(pose[bone], frames.ofBone(parentIndices[bone]), frames.ofBone(bone));
    swapPairs(pose, pairs, numBones);
}

// @func 0x00A5AAA0 hkaMirroredSkeleton::mirrorPairedAdditiveBones
void mirrorPairedAdditiveBones(QsTransform* pose, const std::int16_t* parentIndices, const MirrorFrames& frames,
                               const std::int16_t* pairs, int numBones)
{
    for (int bone = 0; bone < numBones; ++bone) {
        const Quaternion& parent = frames.ofBone(parentIndices[bone]);
        mirrorTransform(pose[bone], parent, parent);
    }
    swapPairs(pose, pairs, numBones);
}

} // namespace hk::anim
