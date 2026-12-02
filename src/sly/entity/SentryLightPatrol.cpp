// openTIT - Sentry light (SoundActorB174C0): patrol stops and aim frames
// (0x001D0450-0x001D2D50; see ActorEntities.h).
#include "sly/entity/ActorEntities.h"
#include "sly/entity/CharacterHooks.h"
#include "ape/world/ApeSkeleton.h"
#include "ape/world/ApeObj.h"
#include "ape/math/ApeMatrixOps.h"

#include "ape/spline/ApeSpline.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"

#include <cmath>

namespace sly {
namespace entity {

namespace {
constexpr uint32_t kLight_PatrolReverse = 0x40000000u;

ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}

ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x * inv, v.y * inv, v.z * inv, 0.0f};
}
} // namespace

// @func 0x001D2D50 SoundActorB174C0::AddPatrolPoint
bool SoundActorB174C0::AddPatrolPoint(ape::ApeTArray<PatrolPoint>* list, ape::world::ApeSplineInstance* spline,
                                      uint32_t id, int pointNumber, float v0C, float v10, float waitFwd,
                                      float waitBack)
{
    if (!list || !spline)
        return false;
    const ape::world::ApeSplineDef* splineDef = spline->GetSplineDef();
    const int index = pointNumber - 1;
    if (!splineDef || index < 0 || index >= int(splineDef->m_spline.GetNumPoints() & 0x7FFF))
        return false;
    PatrolPoint point;
    point.id = id;
    point.index = uint32_t(index);
    point.param = splineDef->m_spline.GetPoint(uint32_t(index)).param;
    point.field_0C = std::fabs(v0C);
    point.field_10 = std::fabs(v10);
    point.waitForward = std::fabs(waitFwd);
    point.waitBackward = std::fabs(waitBack);
    list->PushBack(point);
    return true;
}

// @func 0x001D0450 SoundActorB174C0::AdvancePatrol
bool SoundActorB174C0::AdvancePatrol(bool noWait)
{
    const uint32_t previous = patrolIndex;
    const PatrolPoint& current = patrol[previous];
    uint32_t next = previous;
    bool stoppedAtEnd = false;
    targetParam = current.param;
    patrolWait = 0.0f;
    if (!noWait) {
        float wait;
        if (!(lightFlags & kLight_PatrolReverse))
            wait = waitOverrideForward > 0.0f ? waitOverrideForward : current.waitForward;
        else
            wait = waitOverrideBackward > 0.0f ? waitOverrideBackward : current.waitBackward;
        patrolWait = wait;
        if (wait > 0.0f)
            splineParam = current.param;
    }

    const uint32_t count = patrol.Count();
    if (count > 1) {
        const bool reverse = (lightFlags & kLight_PatrolReverse) != 0;
        const bool atEnd = reverse ? previous == 0 : previous >= count - 1;
        bool step = true;
        if (atEnd) {
            if (patrolMode == 0) {
                lightFlags ^= kLight_PatrolReverse;
            } else if (patrolMode == 1) {
                // Loops: jumps to the other end.
                next = reverse ? count - 1 : 0;
                stoppedAtEnd = true;
                splineParam = patrol[next].param;
                step = false;
            }
        }
        if (step)
            next = (lightFlags & kLight_PatrolReverse) ? next - 1 : next + 1;
    }

    patrolDirection = 0.0f;
    if (next != previous) {
        const uint32_t to = patrol[next].index;
        if (current.index < to)
            patrolDirection = 1.0f;
        else if (to < current.index)
            patrolDirection = -1.0f;
    }
    patrolIndex = next;
    return stoppedAtEnd;
}

// @func 0x001D0B40 SoundActorB174C0::AimAt
ape::Matrix34 SoundActorB174C0::AimAt(const ape::Vec3& target)
{
    const ape::Vec3& aimPoint = targetLocked ? lockedTarget : target;
    ape::Vec3 dir{aimPoint.x - aimFrame.translation.x, aimPoint.y - aimFrame.translation.y,
                  aimPoint.z - aimFrame.translation.z, 0.0f};
    const float lengthSq = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
    if (lengthSq >= 1e-05f)
        dir = Normalized(dir);
    else
        dir = aimFrame.zAxis;
    ape::Matrix34 frame;
    frame.zAxis = dir;
    frame.xAxis = Normalized(Cross(ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f}, frame.zAxis));
    frame.yAxis = Cross(frame.zAxis, frame.xAxis);
    // Stay on the side the previous frame was on.
    const ape::Vec3& oldX = aimFrame.xAxis;
    if (frame.xAxis.x * oldX.x + frame.xAxis.y * oldX.y + frame.xAxis.z * oldX.z <= 0.0f) {
        frame.xAxis = {-frame.xAxis.x, -frame.xAxis.y, -frame.xAxis.z, 0.0f};
        frame.yAxis = {-frame.yAxis.x, -frame.yAxis.y, -frame.yAxis.z, 0.0f};
    }
    frame.translation = aimFrame.translation;
    aimFrame = frame;
    return frame;
}

// @func 0x001D09B8 SoundActorB174C0::LinkedFrame
ape::Matrix34 SoundActorB174C0::LinkedFrame(const ape::Matrix34& aim, const ape::Matrix34& offset) const
{
    ape::Vec3 forward{aim.zAxis.x, offset.zAxis.y, aim.zAxis.z, 0.0f};
    const float lengthSq = forward.x * forward.x + forward.y * forward.y + forward.z * forward.z;
    forward = lengthSq > 1e-05f ? Normalized(forward) : offset.zAxis;
    ape::Matrix34 frame;
    frame.zAxis = forward;
    frame.yAxis = offset.yAxis;
    frame.xAxis = Normalized(Cross(frame.yAxis, frame.zAxis));
    frame.translation = offset.translation;
    return frame;
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

namespace {
// `world` expressed in the frame `parent` (inverse of a rigid transform).
ape::Matrix34 RelativeTo(const ape::Matrix34& parent, const ape::Matrix34& world)
{
    ape::Matrix34 out;
    ape::Matrix34InvRotateVector(out.xAxis, world.xAxis, parent);
    ape::Matrix34InvRotateVector(out.yAxis, world.yAxis, parent);
    ape::Matrix34InvRotateVector(out.zAxis, world.zAxis, parent);
    ape::Matrix34InvTransformPoint(out.translation, world.translation, parent);
    return out;
}
} // namespace

// @func 0x001D0640 SoundActorB174C0::PlaceObjectAt
void SoundActorB174C0::PlaceObjectAt(ape::world::ApeObj* object, const ape::Matrix34& world)
{
    if (!object)
        return;
    object->m_world = world;
    object->m_flags &= static_cast<uint16_t>(~ape::world::kObjFlag_Dirty);
    if (ape::world::ApeObj* parent = object->GetParent())
        object->m_local = RelativeTo(parent->GetWorld(), world);
    else
        object->m_local = world;
    object->MarkDirty();
}

// @func 0x001D3520 SoundActorB174C0::PoseBoneAt
void SoundActorB174C0::PoseBoneAt(ape::world::ApeSkeletonBone* bone, const ape::world::ApeSkeletonBone* parent,
                                   const ape::Matrix34& world) const
{
    if (!bone)
        return;
    *bone->model = RelativeTo(object->GetWorld(), world);
    *bone->local = *bone->model;
    if (parent)
        *bone->local = RelativeTo(*parent->model, *bone->local);
}

// @func 0x001D0E58 SoundActorB174C0::PoseLight
void SoundActorB174C0::PoseLight()
{
    if (aimBone || linkBone) {
        GameWorldQueueCallback(1, &SoundActorB174C0::PoseLightBonesCallback, this, this);
        return;
    }
    if (!aimObject && !linkObject)
        return;
    const ape::Matrix34 aim = AimAt(aimTarget);
    PlaceObjectAt(aimObject, aim);
    if (linkObject)
        PlaceObjectAt(linkObject, LinkedFrame(aim, linkOffset));
    object->MarkDirty();
    object->UpdateWorld(false, false);
}

// @func 0x001D3810 SoundActorB174C0::PoseLightBones
void SoundActorB174C0::PoseLightBones()
{
    if (!aimBone && !linkBone)
        return;
    const ape::Matrix34 aim = AimAt(aimTarget);
    PoseBoneAt(aimBone, aimParentBone, aim);
    if (linkBone)
        PoseBoneAt(linkBone, linkParentBone, LinkedFrame(aim, linkOffset));
    if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton()) {
        skeleton->flags |= ape::world::kSkelFlag_Dirty;
        skeleton->UpdateModel();
    }
    object->MarkDirty();
    object->UpdateWorld(false, false);
}

// @func 0x001D3944 SoundActorB174C0::PoseLightBonesCallback
void SoundActorB174C0::PoseLightBonesCallback(void* owner, Entity* light)
{
    (void)owner;
    static_cast<SoundActorB174C0*>(light)->PoseLightBones();
}

} // namespace entity
} // namespace sly
