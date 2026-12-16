// openTIT - Attaching an object to the nearest limb of a character's skeleton.
#include "sly/entity/BoneAttach.h"

#include "sly/entity/Entity.h"
#include "sly/objects/CharacterMoveTuning.h"

#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"

#include <cfloat>
#include <cmath>

namespace sly {
namespace entity {

namespace {
// Bones whose child segments count as limbs (0x00ACA93C): the pelvis, the
// spine and the bones of the arms and legs. NOTE: the bone names are not in
// the executable; 0xB3521F35/36 are the spine bones the AI looks at.
constexpr uint32_t kLimbParentBones[17] = {
    0x8C73DFA9u, 0xB3521F35u, 0xB3521F36u, 0x99736304u, 0x5039FCD2u, 0x72CFB371u,
    0x997362FEu, 0x5039FCCCu, 0x72CFB36Bu, 0xD4B85284u, 0xF74E0923u, 0xF7D389CAu,
    0x7BF1ACC1u, 0xD4B8527Eu, 0xF74E091Du, 0xF7D389C4u, 0x7BF1ACBBu,
};

bool IsLimbParent(uint32_t nameHash)
{
    for (uint32_t hash : kLimbParentBones) {
        if (hash == nameHash)
            return true;
    }
    return false;
}

ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 AddScaled(const ape::Vec3& a, const ape::Vec3& d, float s)
{
    return {a.x + d.x * s, a.y + d.y * s, a.z + d.z * s, 0.0f};
}
} // namespace

ape::Matrix34 FrameFromUpAndForward(const ape::Vec3& up, const ape::Vec3& forward, const ape::Vec3& position)
{
    ape::Matrix34 frame;
    ape::Vec3Cross(frame.xAxis, up, forward);
    ape::Vec3Normalize(frame.xAxis);
    frame.yAxis = up;
    ape::Vec3Cross(frame.zAxis, frame.xAxis, up);
    frame.translation = position;
    return frame;
}

// @func 0x00129F50 AttachToNearestLimb
bool AttachToNearestLimb(Entity& entity, const ape::Matrix34& frame, float radius, int16_t& bone,
                         ape::Vec3& localPoint, ape::Vec4& localRotation)
{
    ape::world::ApeObj* object = entity.object;
    ape::world::ApeSkeleton* skeleton = object ? object->GetSkeleton() : nullptr;
    if (!skeleton)
        return false;

    // The object's position and forward axis in the model space of the skeleton.
    const ape::Matrix34& world = object->GetWorld();
    ape::Vec3 point;
    ape::Matrix34InvTransformPoint(point, frame.translation, world);
    ape::Vec3 forward;
    ape::Matrix34InvRotateVector(forward, frame.zAxis, world);

    // The limb capsule nearest to the object's surface.
    const float thickness = objects::g_characterAttachBoneRadScalar.Get();
    int best = -1;
    float bestGap = FLT_MAX;
    float bestRadius = 0.0f;
    ape::Vec3 bestClosest{};
    for (int i = int(skeleton->numBones) - 1; i >= 0; --i) {
        const int parent = skeleton->bones[i].def->parent;
        if (parent < 0 || !IsLimbParent(skeleton->bones[parent].def->nameHash))
            continue;
        const ape::Vec3& start = skeleton->model[parent].translation;
        const ape::Vec3& end = skeleton->model[i].translation;
        const ape::Vec3 segment = Sub(end, start);
        const float lengthSq = Dot(segment, segment);
        const float length = std::sqrt(lengthSq);
        ape::Vec3 closest;
        if (Dot(Sub(point, end), segment) >= 0.0f) {
            closest = end;
        } else {
            const float along = Dot(Sub(point, start), segment);
            closest = along < 0.0f ? start : AddScaled(start, segment, along / lengthSq);
        }
        const ape::Vec3 offset = Sub(point, closest);
        const float limbRadius = length * thickness;
        const float gap = std::sqrt(Dot(offset, offset)) - radius - limbRadius;
        if (gap < bestGap) {
            bestGap = gap;
            best = parent;
            bestRadius = limbRadius;
            bestClosest = closest;
        }
    }
    if (best < 0)
        return false;

    // Push the object out along the line from the limb (the bone's own y axis
    // when the object sits on the limb's axis).
    const ape::Matrix34& boneModel = skeleton->model[best];
    ape::Vec3 up = Sub(point, bestClosest);
    const float distance = std::sqrt(Dot(up, up));
    if (distance >= 1e-05f)
        up = {up.x / distance, up.y / distance, up.z / distance, 0.0f};
    else
        up = {boneModel.yAxis.x, boneModel.yAxis.y, boneModel.yAxis.z, 0.0f};
    const ape::Matrix34 attached =
        FrameFromUpAndForward(up, forward, AddScaled(bestClosest, up, bestRadius + radius));

    // In the space of the bone.
    ape::Matrix34 toBone;
    ape::Matrix34InverseRigid(toBone, boneModel);
    ape::Matrix34 local = attached;
    ape::Matrix34PostMultiply(local, toBone);
    bone = int16_t(best);
    localPoint = {local.translation.x, local.translation.y, local.translation.z, localPoint.pad};
    ape::QuatFromMatrix34(localRotation, local);
    return true;
}

} // namespace entity
} // namespace sly
