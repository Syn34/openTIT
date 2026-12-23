// openTIT - <ProcAnim> component (vtable 0x00B1C578).
#include "sly/components/ProcAnim.h"

#include "sly/components/ComponentDescs.h"
#include "sly/components/ComponentHooks.h"
#include "sly/components/ComponentTuning.h"
#include "sly/game/SlyGame.h"

#include "ape/sys/ApeGeometry.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>
#include <algorithm>

namespace sly {
namespace components {

namespace {

// Jobs in flight (console 0x0105CB80, decremented by the SPU job).
std::atomic<int32_t> g_procAnimJobsPending;

// @func 0x0074E97C AtomicClear
// Atomic store of 0 (lwarx/stwcx. loop on the console); the module's static
// initialiser clears the job counter with it.
void AtomicClear(std::atomic<int32_t>& word)
{
    word.store(0);
}

struct ProcAnimStatics {
    ProcAnimStatics() { AtomicClear(g_procAnimJobsPending); }
} s_procAnimStatics;

ape::Vec3 Add(const ape::Vec3& a, const ape::Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
ape::Vec3 Scale(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
float Dot(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(const ape::Vec3& v) { return std::sqrt(Dot(v, v)); }
ape::Vec3 Cross(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
// v * rotation of m.
ape::Vec3 Rotate(const ape::Vec3& v, const ape::Matrix34& m)
{
    return Add(Add(Scale(m.xAxis, v.x), Scale(m.yAxis, v.y)), Scale(m.zAxis, v.z));
}
// p * m.
ape::Vec3 TransformPoint(const ape::Vec3& p, const ape::Matrix34& m) { return Add(Rotate(p, m), m.translation); }
// v * transposed rotation of m (into the frame of m).
ape::Vec3 InvRotate(const ape::Vec3& v, const ape::Matrix34& m)
{
    return {Dot(v, m.xAxis), Dot(v, m.yAxis), Dot(v, m.zAxis), 0.0f};
}
// p into the frame of the rigid transform m.
ape::Vec3 InvTransformPoint(const ape::Vec3& p, const ape::Matrix34& m) { return InvRotate(Sub(p, m.translation), m); }

const ape::Vec3 kAxisX = {1.0f, 0.0f, 0.0f, 0.0f};   // 0x01164B50
const ape::Vec3 kAxisY = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60

} // namespace

// @func 0x0025F150 ProcAnimComponent::ProcAnimComponent
ProcAnimComponent::ProcAnimComponent(const ProcAnimComponentDesc* desc) : EntityComponent(desc)
{
    ape::world::ApeObj* object = owner ? owner->object : nullptr;
    if (!object)
        return;   // no geometry: the defaults stay and there is no chain

    flag31 = desc->flag31;
    flag30 = desc->flag30;
    iterations = desc->iterate;
    spring = desc->spring;
    dampingWorld = desc->dampingWorld;
    dampingLocal = desc->dampingLocal;
    angleMax = desc->angleMax;
    gravity = desc->gravity;
    endOffset = desc->vec50;
    boneCount = desc->bones.Count() & 0x7FFF;
    resetPending = true;
    if (boneCount)
        bones = new ProcAnimBone[boneCount];

    ape::world::ApeSkeleton* skeleton = object->GetSkeleton();
    for (uint32_t i = 0; i < boneCount; ++i) {
        ProcAnimBone& record = bones[i];
        record.bone = int16_t(owner->FindBone(desc->bones[i]));
        if (record.bone < 0 || !skeleton)
            continue;   // unknown bone (the console reports the owner's name and the hash)
        if (i == 0)
            rootBone = skeleton->bones[record.bone].def->parent;
        record.model = skeleton->model[record.bone];
        record.local = skeleton->local[record.bone];
    }

    // Each bone aims at the next one; the last carries on in the direction of
    // the one before it, a lone bone at the description's offset.
    ape::Matrix34 world;
    ape::Matrix34NormalizeAxes(world, object->GetWorld());
    for (uint32_t i = 0; i < boneCount; ++i) {
        ProcAnimBone& record = bones[i];
        if (i + 1 < boneCount) {
            record.tip = InvTransformPoint(bones[i + 1].model.translation, record.model);
        } else if (i == 0) {
            record.tip = endOffset;
        } else {
            const ProcAnimBone& previous = bones[i - 1];
            record.tip = InvRotate(Rotate(previous.tip, previous.model), record.model);
        }
        record.length = Length(record.tip);
        record.position = TransformPoint(TransformPoint(record.tip, record.model), world);
    }
}

// @func 0x002841BC ProcAnimComponent::~ProcAnimComponent
// @func 0x00284318 ProcAnimComponent::~ProcAnimComponent (deleting)
ProcAnimComponent::~ProcAnimComponent()
{
    delete[] bones;
    bones = nullptr;
    DequeueWorldCallback(0, reinterpret_cast<void*>(&WorldCallback), this, owner);
}

// @func 0x00284498 ProcAnimComponent::PostUpdate
void ProcAnimComponent::PostUpdate(float)
{
    if (g_procAnimProcMode.Get() != 0 && enabled)
        QueueWorldCallback(0, reinterpret_cast<void*>(&WorldCallback), this, owner);
}

// @func 0x00286350 ProcAnimComponent::WorldCallback
// NOTE: the console hands the callback the frame time; the port's world
// callbacks do not carry it, so the game's frame time is used.
void ProcAnimComponent::WorldCallback(void*, ProcAnimComponent* component)
{
    component->Simulate(g_game ? g_game->FrameTime() : 0.0f);
}

// @func 0x00285D08 ProcAnimComponent::Simulate
void ProcAnimComponent::Simulate(float dt)
{
    constexpr float kAnchorDistance = 0.1f;
    constexpr float kMinStep = 1e-05f;
    if (!enabled || !(owner->flags & entity::kEnt_Alive))
        return;
    ape::world::ApeObj* object = owner->object;
    if (!object || !(dt > 0.0f) || boneCount == 0)
        return;
    if (!static_cast<const ape::world::ApeRenderObj*>(object)->IsDrawnThisFrame())
        return;
    ape::world::ApeSkeleton* skeleton = object->GetSkeleton();
    if (!skeleton)
        return;

    // The chain hangs from the first bone's bind frame under its parent bone
    // as posed this frame; the anchor sits a little along its x axis.
    const ProcAnimBone& first = bones[0];
    const ape::Matrix34 parent = owner->BoneTransform(rootBone, true, false);
    const ape::Vec3 axis = Rotate(first.local.xAxis, parent);
    const ape::Vec3 root = TransformPoint(first.local.translation, parent);
    anchor = Add(root, Scale(axis, kAnchorDistance * (flag31 ? 1.0f : -1.0f)));
    // A root that moved faster than EntityComp.ProcAnim.CutSpeed (a cut or a
    // teleport) restarts the chain from the pose.
    if (dt >= kMinStep && Length(Sub(root, lastRoot)) > g_procAnimCutSpeed.Get() * dt)
        resetPending = true;

    ProcAnimJob job;
    job.bones = bones;
    job.lastRoot = &lastRoot;
    job.skeletonModel = skeleton->model;
    job.skeletonLocal = skeleton->local;
    job.pending = nullptr;   // the console's SPU job counts itself out here
    job.skeletonParents = skeleton->parents;
    job.skeletonScales = skeleton->scales;
    job.boneCount = boneCount;
    job.skeletonBoneCount = skeleton->numBones;
    job.iterations = iterations;
    job.spring = spring;
    job.dampingWorld = dampingWorld;
    job.dampingLocal = dampingLocal;
    job.angleMax = angleMax;
    job.gravity = gravity;
    job.dt = dt;
    ape::Matrix34NormalizeAxes(job.world, object->GetWorld());
    job.velocity = owner->GetVelocity();
    job.root = root;
    job.anchor = anchor;
    job.rootBone = rootBone;
    job.flags = (resetPending ? ProcAnimJob::kFlag_Reset : 0) | (flag31 ? ProcAnimJob::kFlag_Flag31 : 0) |
                (flag30 ? ProcAnimJob::kFlag_Flag30 : 0) |
                ((skeleton->flags & ape::world::kSkelFlag_HasScale) ? ProcAnimJob::kFlag_HasScale : 0);
    skeleton->Enqueue();
    // Proc mode 2 and up hands the chain to the job system.
    if (g_procAnimProcMode.Get() > 1)
        StartProcAnimJob(job);
    else
        SolveProcAnimJob(job);
    resetPending = false;
}

// @func 0x00456E48 StartProcAnimJob
// The console copies the job block into a descriptor for the SPU solver
// program and counts it in the pending-job word that WaitForProcAnimJobs
// spins on. The PC solves the chain on the calling thread, so the job is
// finished when this returns.
void StartProcAnimJob(ProcAnimJob& job)
{
    SolveProcAnimJob(job);
}

// @func 0x00284528 RotationBetween
float RotationBetween(const ape::Vec3& a, const ape::Vec3& b, ape::Vec3& axis)
{
    constexpr float kEpsilon = 1e-05f;
    const float lengthA = Length(a);
    const float lengthB = Length(b);
    if (lengthA < kEpsilon || lengthB < kEpsilon) {
        axis = kAxisX;
        return 0.0f;
    }
    axis = Cross(a, b);
    float axisLength = Length(axis);
    if (axisLength < kEpsilon) {
        // Parallel: any axis perpendicular to a will do.
        axis = Cross(a, kAxisY);
        if (Length(axis) < kEpsilon)
            axis = Cross(a, kAxisX);
        axisLength = Length(axis);
    }
    axis = Scale(axis, 1.0f / axisLength);
    float cosine = Dot(a, b) / (lengthA * lengthB);
    cosine = cosine > 1.0f ? 1.0f : (cosine < -1.0f ? -1.0f : cosine);
    return std::acos(cosine);
}

// @func 0x00284860 SolveProcAnimJob
// Three steps:
//  1. Bones flagged for a restart (all of them on a reset) put their tips
//     back where the pose has them, moving with the owner.
//  2. The tips are integrated in `iterations` sub-steps while the chain root
//     moves from last frame's position to this frame's: each tip is kept
//     within `angleMax` of the segment before it, pulled toward that
//     segment by the spring, damped in world space and relative to the
//     root, pushed by gravity, and then put back at its bone's length.
//  3. Each found bone is turned to aim at its tip (x axis toward the tip,
//     negated with flag 31, z kept close to the parent's), and with flag 30
//     the bones below the chain follow their new parents. Only the bones that
//     changed are written back into the skeleton.
// The console works on local-store copies of the bones and of the skeleton's
// matrices (an SPU job); the port works on copies of the matrices only.
void SolveProcAnimJob(ProcAnimJob& job)
{
    constexpr float kDegToRad = 0.017453292f;
    ProcAnimBone* chain = job.bones;
    const uint32_t count = job.boneCount;
    const uint32_t skeletonCount = job.skeletonBoneCount;
    std::vector<ape::Matrix34> model(job.skeletonModel, job.skeletonModel + skeletonCount);
    std::vector<ape::Matrix34> local(job.skeletonLocal, job.skeletonLocal + skeletonCount);
    std::vector<uint8_t> changed(skeletonCount, 0);
    const ape::Vec3 previousRoot = *job.lastRoot;
    const bool reset = (job.flags & ProcAnimJob::kFlag_Reset) != 0;

    // 1. Restarts.
    for (uint32_t i = 0; i < count; ++i) {
        ProcAnimBone& bone = chain[i];
        if (!(bone.flags & 0x8000) && !reset)
            break;
        bone.position = TransformPoint(TransformPoint(bone.tip, bone.model), job.world);
        bone.velocity = job.velocity;
        bone.flags &= ~0x8000;
    }

    // 2. Simulation.
    const ape::Vec3 root = count && chain[0].bone < 0 ? job.world.translation : job.root;
    const ape::Vec3 rootVelocity = reset ? job.velocity : Scale(Sub(root, previousRoot), 1.0f / job.dt);
    // Direction the first segment is held to.
    ape::Vec3 restDirection;
    if (count && chain[0].bone > 0)
        restDirection = Sub(root, job.anchor);
    else
        restDirection = Scale(job.world.zAxis, -1.0f);
    const uint32_t iterations = job.iterations;
    if (count && iterations) {
        const float step = job.dt / float(iterations);
        const float maxAngle = job.angleMax * kDegToRad;
        const float keepWorld = 1.0f + std::max(-1.0f, -(job.dampingWorld * step));
        const float keepLocal = std::max(-1.0f, -(job.dampingLocal * step));
        for (uint32_t pass = 0; pass < iterations; ++pass) {
            // Where the root was at this sub-step.
            ape::Vec3 segmentStart = Sub(root, Scale(rootVelocity, step * float(iterations - pass - 1)));
            ape::Vec3 previous = restDirection;
            for (uint32_t i = 0; i < count; ++i) {
                ProcAnimBone& bone = chain[i];
                ape::Vec3 position = bone.position;
                ape::Vec3 segment = Sub(position, segmentStart);
                const ape::Vec3 relativeVelocity = Sub(bone.velocity, rootVelocity);
                ape::Vec3 axis;
                float angle = RotationBetween(segment, previous, axis);
                if (angle > maxAngle) {
                    // Swing the segment back to the angle limit.
                    ape::Matrix34 turn;
                    ape::MatrixAxisAngle(angle - maxAngle, turn, axis);
                    segment = Rotate(segment, turn);
                    angle = maxAngle;
                    position = Add(segmentStart, segment);
                }
                // The spring pulls toward the previous segment.
                const ape::Vec3 pull = Cross(axis, segment);
                ape::Vec3 velocity = Add(Scale(bone.velocity, keepWorld), Scale(relativeVelocity, keepLocal));
                velocity = Add(velocity, Scale(pull, job.spring * angle * step));
                velocity = Add(velocity, Scale(job.gravity, step));
                position = Add(position, Scale(velocity, step));
                ape::Vec3 direction = Sub(position, segmentStart);
                direction = Scale(direction, 1.0f / Length(direction));
                bone.velocity = velocity;
                segmentStart = Add(segmentStart, Scale(direction, bone.length));
                bone.position = segmentStart;
                previous = segment;
            }
        }
    }

    // 3. Bones aimed at their tips.
    if (count) {
        ape::Matrix34 inverseWorld;
        ape::Matrix34InverseRigid(inverseWorld, job.world);
        // NOTE: the console reads the parent's matrix without checking for a
        // root bone (no parent); the identity is used then.
        ape::Matrix34 parent = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f},
                                {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};
        if (job.rootBone >= 0 && uint32_t(job.rootBone) < skeletonCount)
            parent = model[job.rootBone];
        ape::Vec3 joint = TransformPoint(chain[0].local.translation, parent);
        for (uint32_t i = 0; i < count; ++i) {
            const ProcAnimBone& bone = chain[i];
            if (bone.bone < 0 || uint32_t(bone.bone) >= skeletonCount)
                continue;
            const ape::Vec3 tip = TransformPoint(bone.position, inverseWorld);
            ape::Matrix34 aimed;
            aimed.xAxis = Sub(tip, joint);
            if (job.flags & ProcAnimJob::kFlag_Flag31)
                aimed.xAxis = Scale(aimed.xAxis, -1.0f);
            aimed.yAxis = Cross(parent.zAxis, aimed.xAxis);
            aimed.zAxis = Cross(aimed.xAxis, aimed.yAxis);
            aimed.translation = joint;
            ape::Matrix34NormalizeAxes(aimed);
            ape::Matrix34 relative;
            relative.xAxis = InvRotate(aimed.xAxis, parent);
            relative.yAxis = InvRotate(aimed.yAxis, parent);
            relative.zAxis = InvRotate(aimed.zAxis, parent);
            relative.translation = InvTransformPoint(aimed.translation, parent);
            model[bone.bone] = aimed;
            local[bone.bone] = relative;
            changed[bone.bone] = 1;
            parent = aimed;
            joint = tip;
        }
    }
    *job.lastRoot = root;

    // Children of changed bones follow (parents come before their children).
    if (job.flags & ProcAnimJob::kFlag_Flag30) {
        const bool scaled = (job.flags & ProcAnimJob::kFlag_HasScale) != 0;
        for (uint32_t b = 1; b < skeletonCount; ++b) {
            const int16_t p = job.skeletonParents[b];
            if (p < 0 || !changed[p])
                continue;
            const ape::Matrix34& parentModel = model[p];
            ape::Matrix34 m;
            m.xAxis = Rotate(local[b].xAxis, parentModel);
            m.yAxis = Rotate(local[b].yAxis, parentModel);
            m.zAxis = Rotate(local[b].zAxis, parentModel);
            ape::Vec3 offset = local[b].translation;
            if (scaled) {
                const ape::Vec3& s = job.skeletonScales[p];
                offset = {offset.x * s.x, offset.y * s.y, offset.z * s.z, 0.0f};
            }
            m.translation = TransformPoint(offset, parentModel);
            model[b] = m;
            changed[b] = 1;
        }
    }
    for (uint32_t b = 0; b < skeletonCount; ++b) {
        if (!changed[b])
            continue;
        job.skeletonModel[b] = model[b];
        job.skeletonLocal[b] = local[b];
    }
}

// @func 0x00286300 WaitForProcAnimJobs
void WaitForProcAnimJobs()
{
    while (g_procAnimJobsPending.load() != 0)
        std::this_thread::sleep_for(std::chrono::microseconds(300));
}

} // namespace components
} // namespace sly
