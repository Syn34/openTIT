// openTIT - The game's animation controller (0x0034A398-0x00351A40).
#include "sly/anim/AnimController.h"

#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"

#include "sly/anim/AnimLayer.h"
#include "sly/anim/AnimStream.h"
#include "sly/entity/EntityHooks.h"

#include "ape/core/ApeString.h"
#include "ape/memory/ApeBucketAlloc.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"

#include "ape/spline/ApeSpline.h"
#include <cmath>

namespace sly {
namespace anim {

ape::ApeTArray<AnimController*>& AnimControllers()
{
    static ape::ApeTArray<AnimController*> controllers;
    return controllers;
}

AnimSettings& Anim()
{
    static AnimSettings settings;
    return settings;
}

ape::ApeTSortedMap<void*>& AnimClips()
{
    static ape::ApeTSortedMap<void*> clips;
    return clips;
}

ape::ApeTArray<LoadedAnimation>& LoadedAnimations()
{
    static ape::ApeTArray<LoadedAnimation> loaded;
    return loaded;
}

// @func 0x0034A3D4 UnloadAnimation
bool UnloadAnimation(uint32_t name)
{
    ape::ApeTArray<LoadedAnimation>& loaded = LoadedAnimations();
    uint32_t index = 0;
    while (index < loaded.Count() && loaded[index].name != name)
        ++index;
    if (index == loaded.Count())
        return false;

    if (auto* clip = static_cast<const HkaAnimationBinding*>(*AnimClips().Find(name))) {
        for (AnimController* controller : AnimControllers())
            controller->RemoveClipControls(clip);
    }
    LoadedAnimation& record = loaded[index];
    if (record.skeleton && *AnimSkeletons().Find(record.skeletonName) == record.skeleton)
        AnimSkeletons().Remove(record.skeletonName);
    AnimClips().Remove(name);
    HkRemoveReference(record.resource);
    loaded.RemoveAtSwap(index);   // the last record takes the freed slot
    return true;
}

namespace {
int32_t FindBoneNamed(const HkaSkeleton* skeleton, const char* name);   // below
} // namespace

// @func 0x00351B60 AnimController::AddJointTwoSolver
void AnimController::AddJointTwoSolver(const char* name, uint32_t targetType, const char* firstJoint,
                                       const char* secondJoint, const char* endJoint, const char* effectorJoint,
                                       const ape::Vec3& axis, float gain, float minAngle, float maxAngle,
                                       uint32_t layer)
{
    if (!rig || !rig->skeleton)
        return;
    const HkaSkeleton* skeleton = rig->skeleton;
    AnimRecordE0 solver;
    solver.name = ape::HashNameNoCase(name);
    solver.targetType = targetType;
    solver.axis = {axis.x, axis.y, axis.z, 0.0f};
    solver.joints[0] = int16_t(FindBoneNamed(skeleton, firstJoint));
    solver.joints[1] = int16_t(FindBoneNamed(skeleton, secondJoint));
    solver.joints[2] = int16_t(FindBoneNamed(skeleton, endJoint));
    solver.gain[0] = solver.gain[1] = solver.gain[2] = gain;
    solver.minAngle = minAngle;
    solver.maxAngle = maxAngle;
    solver.targetsLayer = targetType == 1;
    solver.effector = FindBoneNamed(skeleton, effectorJoint);
    solver.layer = layer;
    solver.weight = gain;
    solver.targetWeight = gain;
    if (solver.joints[0] == -1 || solver.joints[1] == -1 || solver.joints[2] == -1)
        return;
    if (targetType == 1 && solver.effector == -1)
        return;
    if (!records60)
        records60 = new ape::ApeTArray<AnimRecordE0>();
    records60->PushBack(solver);
}

// @func 0x00351F30 AnimController::AddJointThreeSolver
void AnimController::AddJointThreeSolver(const char* firstJoint, const char* secondJoint, const char* thirdJoint,
                                         const char* endJoint, const ape::Vec3& axis)
{
    if (!rig || !rig->skeleton)
        return;
    const HkaSkeleton* skeleton = rig->skeleton;
    AnimRecord20 solver;
    solver.joints[0] = int16_t(FindBoneNamed(skeleton, firstJoint));
    solver.joints[1] = int16_t(FindBoneNamed(skeleton, secondJoint));
    solver.joints[2] = int16_t(FindBoneNamed(skeleton, thirdJoint));
    solver.joints[3] = int16_t(FindBoneNamed(skeleton, endJoint));
    for (int16_t joint : solver.joints) {
        if (joint == -1)
            return;
    }
    solver.axis = {axis.x, axis.y, axis.z, 0.0f};
    if (!records64)
        records64 = new ape::ApeTArray<AnimRecord20>();
    records64->PushBack(solver);
}

// @func 0x0034A1FC AnimController::RemoveClipControls
void AnimController::RemoveClipControls(const HkaAnimationBinding* binding)
{
    if (!layers)
        return;
    for (AnimLayer* layer : *layers) {
        if (HkaAnimatedSkeleton* skeleton = layer->skeleton) {
            bool sawSpecial = false;
            for (int i = 0; i < skeleton->controlCount; ++i) {
                HkaAnimationControl* control = skeleton->controls[i];
                const HkaAnimationBinding* clip = control->binding;
                if (clip && clip->animation && clip->animation->type == HkaAnimation::kType_Special)
                    sawSpecial = true;
                if (binding && binding != clip)
                    continue;
                if (layer->control == control)
                    layer->control = nullptr;
                if (layer->secondary == control)
                    layer->secondary = nullptr;
                HkSkeletonRemoveControl(skeleton, control);
                --i;
            }
            skeleton->field_24 = (binding && sawSpecial) ? skeleton->controlCount : 0;
        }
        flags &= uint16_t(~kFlag_PoseDirty);
    }
}

// @func 0x0034A398 FindAnimClip
void* FindAnimClip(uint32_t name)
{
    return *AnimClips().Find(name);
}

ape::ApeTSortedMap<void*>& AnimTrees()
{
    static ape::ApeTSortedMap<void*> trees;
    return trees;
}

ape::ApeTSortedMap<void*>& AnimBlendMaps()
{
    static ape::ApeTSortedMap<void*> maps;
    return maps;
}

ape::ApeTSortedMap<void*>& AnimSkeletons()
{
    static ape::ApeTSortedMap<void*> skeletons;
    return skeletons;
}

// @func 0x003482B0 FindAnimTree
void* FindAnimTree(uint32_t name)
{
    return *AnimTrees().Find(name);
}

// @func 0x00348650 FindAnimBlendMap
void* FindAnimBlendMap(uint32_t name)
{
    return *AnimBlendMaps().Find(name);
}

// @func 0x00348ECC FindAnimSkeleton
void* FindAnimSkeleton(uint32_t name)
{
    return *AnimSkeletons().Find(name);
}

// @func 0x003489B0 FindBoneWeightList
BoneWeightList* FindBoneWeightList(uint32_t name)
{
    return *BoneWeightLists().Find(name);
}

namespace {

float DistanceToCamera(const ape::world::ApeObj* object)
{
    const ape::Vec3 camera = entity::GameCameraPosition();
    const ape::Vec3& pos = object->GetWorld().translation;
    const float dx = pos.x - camera.x;
    const float dy = pos.y - camera.y;
    const float dz = pos.z - camera.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

bool IsDrawnGeometry(const ape::world::ApeObj* object)
{
    return static_cast<const ape::world::ApeRenderObj*>(object)->IsDrawnThisFrame();
}

} // namespace

// @func 0x0034BDEC AnimController::AnimController
AnimController::AnimController(ape::world::ApeObj* object_) : object(object_)
{
    flags = kFlag_20 | kFlag_40 | kFlag_LayerFlag | kFlag_2000 | kFlag_Running | kFlag_NoLod;
    // Controllers take turns at the distance LOD updates.
    AnimSettings& anim = Anim();
    const int phases = anim.lodPhases > 1 ? anim.lodPhases : 1;
    phase = uint8_t(anim.nextPhase % phases);
    ++anim.nextPhase;
    lodDistance = anim.defaultLodDistance;
    AnimControllers().PushBack(this);
}

// @func 0x0034BF9C AnimController::~AnimController
// @func 0x0034C8CC AnimController::~AnimController (deleting)
AnimController::~AnimController()
{
    // Bone objects go back to the default pivot.
    if (boneObjects && rig) {
        if (object->GetType() == ape::world::kObjType_CameraInstance) {
            object->m_pivot = &ape::world::kWorldIdentity;
        } else {
            for (int32_t i = 0; i < rig->skeleton->boneCount; ++i) {
                if (boneObjects[i])
                    boneObjects[i]->m_pivot = &ape::world::kWorldIdentity;
            }
        }
    }
    if (boneBuffer) {
        ape::BucketFree(boneBuffer, boneBufferSize);
        boneBuffer = nullptr;
    }
    if (boneObjects) {
        ape::BucketFree(boneObjects, boneObjectsSize);
        boneObjects = nullptr;
    }
    ape::ApeTArray<AnimController*>& all = AnimControllers();
    for (uint32_t i = 0; i < all.Count(); ++i) {
        if (all[i] == this) {
            all.RemoveAtSwap(i);
            break;
        }
    }
    if (pose) {
        HkPoseDelete(pose);
        pose = nullptr;
    }
    if (rig) {
        HkRemoveReference(rig);
        rig = nullptr;
    }
    if (pose2) {
        HkPoseDelete(pose2);
        pose2 = nullptr;
    }
    if (rig2) {
        HkRemoveReference(rig2);
        rig2 = nullptr;
    }
    if (lookAt) {
        ape::BucketFree(lookAt, 0xB0);
        lookAt = nullptr;
    }
    if (records6C) {
        for (AnimRecord140& record : *records6C)
            delete record.object;
    }
    if (layers) {
        for (AnimLayer* layer : *layers)
            delete layer;
    }
    delete boneOverrides;
    delete records6C;
    delete ikGoals;
    delete records64;
    delete records60;
    delete layers;
    boneOverrides = nullptr;
    records6C = nullptr;
    ikGoals = nullptr;
    records64 = nullptr;
    records60 = nullptr;
    layers = nullptr;
    // NOTE: the console's listener pool (+0x44) goes back to its allocator;
    // the port keeps the listeners in place.
}

// @func 0x0034CC34 AnimController::FindLayer
AnimLayer* AnimController::FindLayer(uint32_t anim) const
{
    if (layers) {
        for (AnimLayer* layer : *layers) {
            if (layer->anim == anim)
                return layer;
        }
    }
    if (anim == 0 && layers && layers->Count() >= 2)
        return (*layers)[0];
    return nullptr;
}

// @func 0x0034F690 AnimController::BindSkeleton
void AnimController::BindSkeleton(const HkaSkeleton* bones, bool force)
{
    if ((rig && !force) || !bones)
        return;
    if (rig) {
        HkRemoveReference(rig);
        rig = nullptr;
    }
    if (pose) {
        HkPoseDelete(pose);
        pose = nullptr;
    }
    if (pose2) {
        HkPoseDelete(pose2);
        pose2 = nullptr;
    }
    if (rig2) {
        HkRemoveReference(rig2);
        rig2 = nullptr;
    }
    rig = HkNewAnimatedSkeleton(bones);
    if (rig)
        rig->referencePoseWeightThreshold = 0.01f;
    pose = HkNewReferencePose(bones);

    if (boneObjects) {
        ape::BucketFree(boneObjects, boneObjectsSize);
        boneObjectsSize = 0;
    }
    if (boneBuffer) {
        ape::BucketFree(boneBuffer, boneBufferSize);
        boneBufferSize = 0;
    }
    boneObjects = nullptr;
    boneBuffer = nullptr;
    // Objects with a skeleton of their own are posed through it.
    if (object->GetSkeleton())
        return;

    auto initPivot = [](BonePivot& pivot) {
        pivot.transform = ape::world::kWorldIdentity;
        pivot.scale = ape::world::kWorldUnitScale;
    };
    if (object->GetType() == ape::world::kObjType_CameraInstance) {
        // A camera is posed as a whole.
        boneBufferSize = sizeof(BonePivot);
        auto* pivots = static_cast<BonePivot*>(ape::BucketAlloc(boneBufferSize));
        boneObjectsSize = sizeof(ape::world::ApeObj*);
        boneObjects = static_cast<ape::world::ApeObj**>(ape::BucketAlloc(boneObjectsSize));
        initPivot(pivots[0]);
        boneBuffer = pivots;
        object->m_pivot = &pivots[0].transform;
        boneObjects[0] = object;
        return;
    }
    // One pivot per Havok bone, placed on the object of the same name
    // (bone 0 is the object itself).
    const int32_t count = bones->boneCount;
    boneBufferSize = uint32_t(count) * sizeof(BonePivot);
    auto* pivots = static_cast<BonePivot*>(ape::BucketAlloc(boneBufferSize));
    boneObjectsSize = uint32_t(count) * sizeof(ape::world::ApeObj*);
    boneObjects = static_cast<ape::world::ApeObj**>(ape::BucketAlloc(boneObjectsSize));
    boneBuffer = pivots;
    for (int32_t i = 0; i < count; ++i) {
        const char* name = reinterpret_cast<const char*>(
            reinterpret_cast<uintptr_t>(bones->bones[i].name) & ~uintptr_t(1));
        const char* colon = ape::StrRChr(name, ':');
        if (colon && ape::StrLen(colon) > 1)
            name = colon + 1;
        ape::world::ApeObj* boneObject = i == 0 ? object : FindDescendant(object, ape::HashNameNoCase(name));
        initPivot(pivots[i]);
        boneObjects[i] = boneObject;
        if (boneObject)
            boneObject->m_pivot = &pivots[i].transform;
    }
}

// @func 0x0035133C AnimController::AddLayer
AnimLayer* AnimController::AddLayer(uint32_t anim)
{
    auto* layer = new AnimLayer(this, anim);
    layer->Bind(rig ? rig->skeleton : nullptr, false);
    if (!layers)
        layers = new ape::ApeTArray<AnimLayer*>();
    layers->PushBack(layer);
    return layer;
}

// @func 0x00350764 AnimController::SetSkeleton
void AnimController::SetSkeleton(uint32_t name, bool layersToo, bool force)
{
    auto* bones = static_cast<const HkaSkeleton*>(FindAnimSkeleton(name));
    if (!bones)
        return;   // NOTE: the console formats a (compiled-out) warning with the name
    BindSkeleton(bones, force);
    if (layersToo && layers) {
        for (AnimLayer* layer : *layers)
            layer->Bind(bones, force);
    }
}

// @func 0x00351898 AnimController::AddBlendLayer
AnimLayer* AnimController::AddBlendLayer(uint32_t anim, uint32_t weightList, bool holdLastFrame)
{
    auto* layer = new AnimBlendLayer();
    layer->anim = anim;
    layer->owner = this;
    layer->Bind(rig ? rig->skeleton : nullptr, false);
    layer->holdLastFrame = holdLastFrame;
    layer->SetBoneWeights(FindBoneWeightList(weightList));
    if (layer->weightList)
        layer->defaultWeightList = layer->weightList;
    if (!layers)
        layers = new ape::ApeTArray<AnimLayer*>();
    layers->PushBack(layer);
    return layer;
}

// @func 0x00351A40 AnimController::BuildLayers
void AnimController::BuildLayers(const AnimTree* tree)
{
    if (!tree)
        return;
    for (uint32_t i = 0; i < tree->count; ++i) {
        const AnimTreeLayer& entry = tree->layers[i];
        if (entry.kind == AnimTreeLayer::kKind_Plain)
            AddLayer(entry.anim);
        else if (entry.kind == AnimTreeLayer::kKind_Blend)
            AddBlendLayer(entry.anim, entry.weightList, entry.holdLastFrame);
    }
}

// @func 0x003514AC AnimController::Play
AnimLayer* AnimController::Play(HkaAnimationBinding* binding, float speed, float blendTime, float startTime,
                                bool loop, uint32_t listener)
{
    if (!rig) {
        // The clip names the skeleton it was made for.
        const char* skeletonName = reinterpret_cast<const char*>(
            reinterpret_cast<uintptr_t>(binding->skeletonName) & ~uintptr_t(1));
        auto* bones = static_cast<const HkaSkeleton*>(FindAnimSkeleton(ape::HashNameNoCase(skeletonName)));
        // NOTE: a missing skeleton only fed a compiled-out warning.
        BindSkeleton(bones, false);
    }
    AnimLayer* layer = (layers && layers->Count() != 0) ? (*layers)[0] : AddLayer(0);
    layer->Play(binding, speed, blendTime, startTime, loop);
    layer->AttachListener(listener);
    return layer;
}

// @func 0x0034CDB0 AnimController::IsAnimatedThisFrame
bool AnimController::IsAnimatedThisFrame() const
{
    if (!(flags & kFlag_Running))
        return false;
    if ((flags & (kFlag_AlwaysAnimate | kFlag_NearHidden)) || object->GetType() != ape::world::kObjType_GeomInstance)
        return true;
    return IsDrawnGeometry(object) || (flags & kFlag_NoLod);
}

// @func 0x0034C918 AnimController::UpdateLayers
void AnimController::UpdateLayers(float dt)
{
    AnimSettings& anim = Anim();
    if (!anim.enabled || !(flags & kFlag_Running))
        return;

    // Far away controllers only sample their layers on their turn.
    bool skip = false;
    if (anim.distanceLod && (flags & kFlag_DistanceLod) && !(flags & kFlag_NoLod)) {
        const float distance = lodDistance >= 0.0f ? lodDistance : anim.defaultLodDistance;
        if (distance > 0.0f && distance - DistanceToCamera(object) < 0.0f) {
            const uint32_t step = anim.lodPhases > 1 ? 1u : anim.lodPhases;
            if (step != 0) {
                const int left = int(phase) - int(step);
                if (left < 0) {
                    phase = uint8_t(left + anim.lodPhases);
                } else {
                    phase = uint8_t(left);
                    skip = true;
                }
            }
        }
    }
    flags &= ~(kFlag_PoseDirty | kFlag_NearHidden);

    // Hidden objects keep animating within their cull distance.
    if (!skip && cullDistance > 0.0f && !IsDrawnGeometry(object)) {
        if (cullDistance - DistanceToCamera(object) > 0.0f)
            flags |= kFlag_NearHidden;
    }

    if (layers) {
        const bool layerFlag = (flags & kFlag_LayerFlag) != 0;
        for (AnimLayer* layer : *layers)
            layer->Update(dt, layerFlag, skip);
    }
}

// TODO(0x0034D1A8 AnimController::BuildPose): blends the sampled layers'
// poses (weights, bone overrides, IK) into the object's skeleton.
void AnimController::BuildPose(float dt)
{
    (void)dt;
}

// @func 0x0034E2BC BuildPendingPoses
void BuildPendingPoses(float dt)
{
    if (!Anim().enabled)
        return;
    for (AnimController* controller : AnimControllers()) {
        if (controller->flags & AnimController::kFlag_PoseDirty)
            controller->BuildPose(dt);
    }
}

// @func 0x0034E364 BuildPendingPoses (list)
void BuildPendingPoses(float dt, const ape::ApeTArray<AnimController*>& list)
{
    if (!Anim().enabled)
        return;
    for (AnimController* controller : list) {
        if (controller->flags & AnimController::kFlag_PoseDirty)
            controller->BuildPose(dt);
    }
}

// TODO(0x0034E4C8 AnimController::ApplyPose): copies the Havok pose into
// the object's skeleton (or its bone objects), then runs the pose hook,
// applies the bone overrides (+0x70), IK goals, foot chains and look-at,
// and updates the attached objects. The Havok pose access is not modelled;
// only the pose hook runs, at the point the console runs it.
void AnimController::ApplyPose()
{
    if (!pose || !IsAnimatedThisFrame())
        return;
    if (poseHook)
        poseHook(poseHookArg);
}

namespace {
void FinishPose(AnimController* controller)
{
    if (controller->flags & AnimController::kFlag_PoseDirty)
        controller->ApplyPose();
    controller->flags &= uint16_t(~(AnimController::kFlag_PoseDirty | AnimController::kFlag_NoLod));
}
} // namespace

// @func 0x0034F3A0 FinishPendingPoses
void FinishPendingPoses()
{
    if (!Anim().enabled)
        return;
    for (AnimController* controller : AnimControllers())
        FinishPose(controller);
}

// @func 0x0034F460 FinishPendingPoses (list)
void FinishPendingPoses(const ape::ApeTArray<AnimController*>& list)
{
    if (!Anim().enabled)
        return;
    for (AnimController* controller : list)
        FinishPose(controller);
}

// @func 0x0034F518 AnimController::AddListener
void AnimController::AddListener(void* callback, void* context)
{
    // NOTE: the console's fixed pool writes one entry before its storage
    // when all 16 are taken; the port drops the listener instead.
    if (listenerCount >= kMaxListeners)
        return;
    listeners[listenerCount].callback = callback;
    listeners[listenerCount].context = context;
    ++listenerCount;
}

// @func 0x0034F580 AnimController::RemoveListener
void AnimController::RemoveListener(void* callback, void* context)
{
    for (uint32_t i = 0; i < listenerCount; ++i) {
        if (listeners[i].callback == callback && listeners[i].context == context) {
            // The last entry takes the freed slot.
            listeners[i] = listeners[listenerCount - 1];
            --listenerCount;
            return;
        }
    }
}

// @func 0x0034F600 FindDescendant
ape::world::ApeObj* FindDescendant(ape::world::ApeObj* root, uint32_t name)
{
    if (!root)
        return nullptr;
    for (ape::world::ApeObj* child = root->GetFirstChild(); child; child = child->GetNextSibling()) {
        if (child->GetNameHash() == name)
            return child;
        if (ape::world::ApeObj* found = FindDescendant(child, name))
            return found;
    }
    return nullptr;
}

// ===========================================================================
// IK and look-at helpers

namespace {

// Index of the bone named `name` (case-insensitive, like Havok's
// hkaSkeletonUtils::findBoneWithName 0x00A59468 with its default compare),
// or -1.
int32_t FindBoneNamed(const HkaSkeleton* skeleton, const char* name)
{
    if (!skeleton || !name)
        return -1;
    for (int32_t i = 0; i < skeleton->boneCount; ++i) {
        const char* bone = reinterpret_cast<const char*>(
            reinterpret_cast<uintptr_t>(skeleton->bones[i].name) & ~uintptr_t(1));
        if (bone && ape::StrICmp(name, bone) == 0)
            return i;
    }
    return -1;
}

} // namespace

// @func 0x00352B08 AnimController::AddIkGoal
void AnimController::AddIkGoal(const AnimIkGoal& goal)
{
    if (!rig || !rig->skeleton)
        return;
    AnimIkGoal added = goal;
    added.rootIndex = FindBoneNamed(rig->skeleton, goal.rootBone);
    added.endIndex = FindBoneNamed(rig->skeleton, goal.endBone);
    if (!ikGoals)
        ikGoals = new ape::ApeTArray<AnimIkGoal>();
    ikGoals->PushBack(added);
}

// @func 0x00352C6C AnimController::SetIkGoalTarget
void AnimController::SetIkGoalTarget(uint32_t name, const ape::Vec3& target)
{
    if (!ikGoals)
        return;
    for (AnimIkGoal& goal : *ikGoals) {
        if (goal.name == name) {
            goal.target.x = target.x;
            goal.target.y = target.y;
            goal.target.z = target.z;
        }
    }
}

// @func 0x00352CD8 AnimController::SetIkGoalEnabled
void AnimController::SetIkGoalEnabled(uint32_t name, bool enabled)
{
    if (!ikGoals)
        return;
    for (AnimIkGoal& goal : *ikGoals) {
        if (goal.name == name)
            goal.enabled = enabled;
    }
}

// @func 0x00352D30 AnimController::ClearIkGoals
void AnimController::ClearIkGoals()
{
    while (ikGoals && ikGoals->Count() != 0)
        ikGoals->RemoveAtSwap(ikGoals->Count() - 1u);
}

// @func 0x00352190 AnimController::AddFootSolver
// The skeleton must have a root bone ("Root", or the exporter's
// "c:b:sk:Root"); the chain records it beside the setup. The ankle limits
// and ray lengths come from the <FootSolver> definition; the knee angle
// limits keep their defaults (the definition's min/max angle are not
// passed on). The chain starts disabled with the game's ground raycaster.
void AnimController::AddFootSolver(const char* name, const char* hipJoint, const char* kneeJoint,
                                   const char* ankleJoint, const ape::Vec3& kneeAxis, const ape::Vec3& footEnd,
                                   float footPlantedAnkleHeight, float footRaisedAnkleHeight, float minAnkleHeight,
                                   float maxAnkleHeight, float raycastDistanceDown, float raycastDistanceUp,
                                   void* groundContext)
{
    if (!rig || !rig->skeleton)
        return;
    const HkaSkeleton* skeleton = rig->skeleton;
    AnimRecord140 record;
    record.name = ape::HashNameNoCase(name);
    record.rootBone = FindBoneNamed(skeleton, "Root");
    if (record.rootBone == -1)
        record.rootBone = FindBoneNamed(skeleton, "c:b:sk:Root");
    // NOTE: on a failure the console calls the render object's virtual slot
    // 3 and drops the result (a stripped diagnostic).
    if (record.rootBone == -1)
        return;
    AnimFootIkSetup& setup = record.setup;
    setup.skeleton = skeleton;
    setup.hip = int16_t(FindBoneNamed(skeleton, hipJoint));
    if (setup.hip == -1)
        return;
    setup.knee = int16_t(FindBoneNamed(skeleton, kneeJoint));
    if (setup.knee == -1)
        return;
    setup.ankle = int16_t(FindBoneNamed(skeleton, ankleJoint));
    if (setup.ankle == -1)
        return;
    setup.kneeAxis = {kneeAxis.x, kneeAxis.y, kneeAxis.z, 0.0f};
    setup.footEnd = {footEnd.x, footEnd.y, footEnd.z, 0.0f};
    setup.worldUp = ape::kSplineDefaultTangent;
    setup.modelUp = ape::kSplineDefaultTangent;
    setup.footPlantedAnkleHeight = footPlantedAnkleHeight;
    setup.footRaisedAnkleHeight = footRaisedAnkleHeight;
    setup.minAnkleHeight = minAnkleHeight;
    setup.maxAnkleHeight = maxAnkleHeight;
    setup.raycastDistanceUp = raycastDistanceUp;
    setup.raycastDistanceDown = raycastDistanceDown;
    setup.useFootLocking = false;
    record.object = new AnimFootIkSolver(setup);
    record.enabled = false;
    record.groundContext = groundContext;
    if (!records6C)
        records6C = new ape::ApeTArray<AnimRecord140>();
    records6C->PushBack(record);
}

// @func 0x003525A0 AnimController::AddLookAtSolver
// Only one look-at per controller. The forward and up directions are
// given in model space; the solver keeps them in the head bone's frame
// (from the current pose), the up made orthogonal to the forward. The
// target starts at the origin with no weight.
void AnimController::AddLookAtSolver(const char* headJoint, const ape::Vec3& forward, const ape::Vec3& up,
                                     const ape::Vec3& eyeOffset, float limitAngle, float limitLeft,
                                     float limitRight, float limitUp, float limitDown)
{
    constexpr float kDegToRad = 0.017453292f;
    if (lookAt || !rig || !rig->skeleton)
        return;
    const HkaSkeleton* skeleton = rig->skeleton;
    if (FindBoneNamed(skeleton, headJoint) == -1)
        return;
    auto normalized = [](const ape::Vec3& v) {
        const float lengthSq = v.x * v.x + v.y * v.y + v.z * v.z;
        if (lengthSq <= 0.0f)
            return ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
        const float inv = 1.0f / std::sqrt(lengthSq);
        return ape::Vec3{v.x * inv, v.y * inv, v.z * inv, 0.0f};
    };
    lookAt = new (ape::BucketAlloc(sizeof(AnimLookAt))) AnimLookAt();
    lookAt->target = ape::kSplineDefaultPosition;
    lookAt->forward = normalized(forward);
    lookAt->eyeOffset = {eyeOffset.x, eyeOffset.y, eyeOffset.z, 0.0f};
    lookAt->limitAngle = limitAngle * kDegToRad;
    lookAt->limitLeft = limitLeft * kDegToRad;
    lookAt->limitRight = limitRight * kDegToRad;
    lookAt->limitUp = limitUp * kDegToRad;
    lookAt->limitDown = limitDown * kDegToRad;
    lookAt->headBone = FindBoneNamed(skeleton, headJoint);

    // Up without its forward part: (forward x up) x forward.
    const ape::Vec3 f = normalized(forward);
    const ape::Vec3 u = normalized(up);
    const ape::Vec3 side{f.y * u.z - f.z * u.y, f.z * u.x - f.x * u.z, f.x * u.y - f.y * u.x, 0.0f};
    const ape::Vec3 upOrtho{side.y * f.z - side.z * f.y, side.z * f.x - side.x * f.z, side.x * f.y - side.y * f.x,
                            0.0f};
    ape::Matrix34 head;
    HkPoseBoneModelSpace(pose, lookAt->headBone, head);
    ape::Vec3 local;
    ape::Matrix34InvRotateVector(local, lookAt->forward, head);
    lookAt->forwardLocal = normalized(local);
    ape::Matrix34InvRotateVector(local, normalized(upOrtho), head);
    lookAt->upLocal = local;
    lookAt->blendTarget = 0.0f;
    lookAt->blend = 0.0f;
}

// @func 0x00352DD4 AnimController::SetLookAtTarget
void AnimController::SetLookAtTarget(const ape::Vec3& target)
{
    if (!lookAt)
        return;
    lookAt->target.x = target.x;
    lookAt->target.y = target.y;
    lookAt->target.z = target.z;
}

// @func 0x00352E08 AnimController::SetRecordPoint
void AnimController::SetRecordPoint(uint32_t name, const ape::Vec3& point, const ape::Matrix34& frame)
{
    if (!records60)
        return;
    for (AnimRecordE0& record : *records60) {
        if (record.name == name) {
            ape::Vec3 local{};
            ape::Matrix34InvTransformPoint(local, point, frame);
            record.localPoint.x = local.x;
            record.localPoint.y = local.y;
            record.localPoint.z = local.z;
            return;
        }
    }
}

// @func 0x00352EDC AnimController::SetRecordWeight
void AnimController::SetRecordWeight(uint32_t name, float weight, bool immediate)
{
    if (!records60)
        return;
    for (AnimRecordE0& record : *records60) {
        if (record.name == name) {
            record.targetWeight = weight;
            if (immediate)
                record.weight = weight;
            return;
        }
    }
}

// @func 0x0035327C AnimController::SetFootIkEnabled
void AnimController::SetFootIkEnabled(uint32_t name, bool enabled)
{
    constexpr uint32_t kBoth = 0x001F3381u;                          // "Both"
    static const uint32_t kSides[2] = {0x00239807u, 0x04A5C9FCu};    // "left", "right" (0x00ADC0B8)
    if (!records6C)
        return;
    for (uint32_t i = 0; i < records6C->Count(); ++i) {
        AnimRecord140& record = (*records6C)[i];
        if (name == kBoth || (i < 2 && name == kSides[i]) || name == record.name)
            record.enabled = enabled;
    }
}

// @func 0x0034CC30 AnimFrameHook
void AnimFrameHook() {}

// -- module start and end --------------------------------------------------------------

namespace {
AnimHoldListener* g_holdListener = nullptr;   // 0x00F64C9C

template <class Record, class Free>
void FreeRecords(ape::ApeTSortedMap<Record>& map, Free freeEntries)
{
    for (uint16_t i = 0; i < map.Count(); ++i) {
        if (map.Data()[i].value)
            freeEntries(map.Data()[i].value);
    }
    map.Clear();
}

void ReleaseResources(ape::ApeTArray<void*>& resources)
{
    for (void* resource : resources)
        HkRemoveReference(resource);
    resources.Clear();
}
} // namespace

// @func 0x007718B0 AnimHoldListener::OnOverflow
// @func 0x007718F8 AnimHoldListener::OnOverflow (control listener thunk)
void AnimHoldListener::OnOverflow(HkaAnimationControl& control)
{
    control.playbackSpeed = 0.0f;
    control.localTime = (control.binding && control.binding->animation) ? control.binding->animation->duration : 0.0f;
}

// @func 0x00771938 AnimHoldListener::OnUnderflow
// @func 0x00771948 AnimHoldListener::OnUnderflow (control listener thunk)
void AnimHoldListener::OnUnderflow(HkaAnimationControl& control)
{
    control.playbackSpeed = 0.0f;
    control.localTime = 0.0f;
}

AnimHoldListener* HoldListener() { return g_holdListener; }

// @func 0x00348B54 InitAnimModule
void InitAnimModule()
{
    Anim().enabled = true;
    g_holdListener = new AnimHoldListener();
}

// @func 0x00348BFC ShutDownAnimModule
void ShutDownAnimModule()
{
    delete g_holdListener;
    g_holdListener = nullptr;

    AnimClips().Clear();
    for (LoadedAnimation& record : LoadedAnimations())
        HkRemoveReference(record.resource);
    LoadedAnimations().Clear();

    AnimSkeletons().Clear();
    ReleaseResources(AnimSkeletonResources());
    ControlListeners().Clear();
    ReleaseResources(AnimSkeletonMapResources());

    FreeRecords(AnimTrees(), [](void* p) {
        auto* tree = static_cast<AnimTree*>(p);
        delete[] tree->layers;
        delete tree;
    });
    FreeRecords(AnimBlendMaps(), [](void* p) {
        auto* map = static_cast<AnimBlendMap*>(p);
        delete[] map->transitions;
        delete map;
    });
    FreeRecords(BoneWeightLists(), [](BoneWeightList* list) {
        delete[] list->entries;
        delete list;
    });
    Anim().enabled = false;
}

} // namespace anim
} // namespace sly
