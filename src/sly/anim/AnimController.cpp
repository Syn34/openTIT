// openTIT - The game's animation controller (0x0034A398-0x00351A40).
#include "sly/anim/AnimController.h"

#include "ape/core/ApeString.h"
#include "ape/math/ApeMatrixOps.h"

#include "sly/anim/AnimLayer.h"
#include "sly/anim/AnimStream.h"
#include "sly/anim/AnimIk.h"
#include "sly/game/GameMath.h"
#include "sly/game/SlyGame.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/tuning/PhysicsDebugTuning.h"
#include "sly/entity/EntityHooks.h"

#include "ape/core/ApeString.h"
#include "ape/memory/ApeBucketAlloc.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeInstances.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeSkeleton.h"

#include "ape/spline/ApeSpline.h"
#include <algorithm>
#include <cmath>
#include <vector>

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
                                bool loop, uint32_t listener, int easeCurve, uint32_t weightList)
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
    layer->Play(binding, speed, blendTime, startTime, loop, easeCurve, weightList);
    layer->SetSkeletonMap(listener);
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

namespace {
// hkQsTransform::setFromTransformNoScale (0x007CFB80): an ape frame as a
// rotation and a translation.
HkQsTransform QsFromMatrix(const ape::Matrix34& m)
{
    HkQsTransform t;
    ape::Matrix34 axes = m;
    axes.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    ape::QuatFromMatrix34(t.rotation, axes);
    t.translation = {m.translation.x, m.translation.y, m.translation.z, 0.0f};
    return t;
}

// The foot chains' ground probe (the game's raycast interface 0x01069F9C,
// whose cast is 0x00354C18): with a ground context set (an object of the
// physics world) only that object counts, and both ends of the ray must lie
// within its bounds; otherwise the nearest hit in the world. Surfaces
// steeper than Animation.IK.FootSolver.MaxSlope degrees are ignored.
// @func 0x00354C18 FootGroundRaycaster::CastRay
bool CastFootGroundRay(const ape::Vec3& from, const ape::Vec3& to, void* context, float& fraction,
                       ape::Vec3& normal)
{
    constexpr float kDegToRad = 0.017453292f;
    constexpr uint32_t kFootRayFilter = 13;   // collision layer 13
    physics::World* world = physics::CurrentWorld();
    if (!world)
        return false;
    physics::RayResult hit;
    bool found = false;
    if (auto* ground = static_cast<physics::WorldObject*>(context); ground && ground->GetWorld() == world) {
        const ape::Aabb box = ground->WorldBounds();
        auto inside = [&](const ape::Vec3& p) {
            return p.x >= box.min.x && p.y >= box.min.y && p.z >= box.min.z && p.x <= box.max.x &&
                   p.y <= box.max.y && p.z <= box.max.z;
        };
        if (!inside(from) || !inside(to))
            return false;
        physics::RayResult hits[16];
        const int count = world->CastRayAll(from, to, kFootRayFilter, hits, 16);
        for (int i = 0; i < count && !found; ++i) {
            if (hits[i].object == ground) {
                hit = hits[i];
                found = true;
            }
        }
    } else {
        found = world->CastRayClosest(from, to, kFootRayFilter, hit);
    }
    if (!found)
        return false;
    const float slope = std::acos(std::clamp(hit.normal.y, -1.0f, 1.0f));
    if (!(slope < float(g_animationIKFootSolverMaxSlope) * kDegToRad))
        return false;
    fraction = hit.fraction;
    normal = hit.normal;
    return true;
}
} // namespace

namespace {
// Scratch model-space transforms of a blend (an hkArray<hkQsTransform> on
// Havok's temp allocator on the console): sized for `count` bones, freed at
// the end of the blend.
class ScratchTransforms {
public:
    // @func 0x0076F30C ScratchTransforms::ScratchTransforms
    explicit ScratchTransforms(size_t count) { items.reserve(count); }
    // @func 0x0076F3E0 ScratchTransforms::~ScratchTransforms
    ~ScratchTransforms()
    {
        items.clear();
        items.shrink_to_fit();
    }
    ScratchTransforms(const ScratchTransforms&) = delete;
    ScratchTransforms& operator=(const ScratchTransforms&) = delete;

    std::vector<HkQsTransform> items;
};
} // namespace

// @func 0x0034D1A8 AnimController::BuildPose
// Blends the sampled layers into one pose, then runs the IK stages on it:
// the look-at, the two-joint solvers, the foot chains and the IK goals.
//
// Layers: with a single layer its pose is used as it is. Otherwise the
// controller's pose is built up layer by layer: a normal layer (mode 0)
// replaces it, a blend layer (mode 1) with live controls and a positive
// weight is mixed in per bone (translation by map B, rotation by map A,
// scale kept), in local space or, with the layer's space bits set, in model
// space.
//
// Flags: kFlag_20 / kFlag_40 stay set while foot chain 0 / 1 finds ground
// (cleared when an enabled chain's probe misses), kFlag_80 while the
// look-at target is within its limits.
void AnimController::BuildPose(float dt)
{
    flags |= kFlag_20 | kFlag_40 | kFlag_80;
    if (!pose || !IsAnimatedThisFrame())
        return;
    HkaPose* result = pose;
    const uint32_t layerCount = layers ? layers->Count() : 0;
    for (uint32_t i = 0; i < layerCount; ++i) {
        AnimLayer* layer = (*layers)[i];
        if (!layer->pose)
            continue;
        const uint32_t mode = layer->flags >> 30;
        if (mode == 0) {
            if (layerCount == 1)
                result = layer->pose;
            else
                HkPoseCopy(result, layer->pose);
            continue;
        }
        if (mode != 1 || !layer->HasActiveControls() || !(layer->effectiveWeight > 0.0f))
            continue;
        auto* blend = static_cast<AnimBlendLayer*>(layer);
        const int32_t bones = std::min(result->BoneCount(), layer->pose->BoneCount());
        if (((layer->flags >> 28) & 3) == 0) {
            for (int32_t b = 0; b < bones; ++b) {
                const HkQsTransform mixed = HkQsBlendLayer(result->local[size_t(b)], layer->pose->local[size_t(b)],
                                                           blend->BoneWeightB(uint32_t(b)),
                                                           blend->BoneWeightA(uint32_t(b)));
                result->SetBoneLocalSpace(b, mixed);
            }
        } else {
            ScratchTransforms baseScratch(size_t(result->BoneCount()));
            ScratchTransforms layerScratch(size_t(layer->pose->BoneCount()));
            std::vector<HkQsTransform>& baseModel = baseScratch.items;
            std::vector<HkQsTransform>& layerModel = layerScratch.items;
            SyncedPoseModelSpace(*result, baseModel);
            SyncedPoseModelSpace(*layer->pose, layerModel);
            for (int32_t b = 0; b < bones; ++b)
                baseModel[size_t(b)] = HkQsBlendLayer(baseModel[size_t(b)], layerModel[size_t(b)],
                                                      blend->BoneWeightB(uint32_t(b)), blend->BoneWeightA(uint32_t(b)));
            HkPoseSetModelSpaceTransforms(result, baseModel);
        }
    }

    BuildLookAt(*result, dt);
    BuildJointTwoSolvers(*result, dt);
    BuildFootChains(*result);
    BuildIkGoals(*result);
}

// Look-at stage of BuildPose: the weight eases towards its target
// (Animation.IK.LookAt.InterpInc / InterpDec); with some weight the head
// bone turns towards the target, its turn rate capped at
// Animation.IK.LookAt.AngVelocityMax degrees a second against the previous
// frame's head transform (kept in the look-at block).
void AnimController::BuildLookAt(HkaPose& result, float dt)
{
    constexpr float kDegToRad = 0.017453292f;
    constexpr float kMinWeight = 1e-5f;
    if (!lookAt || lookAt->headBone < 0 || lookAt->headBone >= result.BoneCount())
        return;
    AnimLookAt& look = *lookAt;
    const float rate = look.blendTarget >= look.blend ? float(g_animationIKLookAtInterpInc)
                                                      : float(g_animationIKLookAtInterpDec);
    look.blend = std::clamp(ApproachExp(look.blend, look.blendTarget, rate, dt), 0.0f, 1.0f);

    HkQsTransform head = PoseBoneModelQs(result, look.headBone);
    if (look.blend >= kMinWeight) {
        // The limit cone is centred on the model's forward (+Z), with +Y up.
        look.forwardLocal = {0.0f, 0.0f, 1.0f, 0.0f};
        look.upLocal = {0.0f, 1.0f, 0.0f, 0.0f};
        LookAtIkSetup setup;
        setup.forwardLS = look.forward;
        setup.eyePositionLS = look.eyeOffset;
        setup.limitAxisMS = look.forwardLocal;
        setup.limitAngle = look.limitAngle;
        LookAtRangeLimits limits;
        limits.up = look.limitUp;
        limits.down = look.limitDown;
        limits.left = look.limitLeft;
        limits.right = look.limitRight;
        limits.upAxisMS = look.upLocal;
        ape::Vec3 targetMS{};
        ape::Matrix34InvTransformPoint(targetMS, look.target, object->GetWorld());
        targetMS.pad = 0.0f;

        HkQsTransform previous;
        previous.translation = {look.field_60.x, look.field_60.y, look.field_60.z, 0.0f};
        previous.rotation = look.rotation;
        previous.scale = {look.scale.x, look.scale.y, look.scale.z, 0.0f};

        HkQsTransform aimed = head;
        if (SolveLookAtIk(setup, targetMS, look.blend, aimed, &limits))
            flags |= kFlag_80;
        else
            flags &= uint16_t(~kFlag_80);

        // Cap the turn from last frame's head. NOTE: the console measures the angle between
        // the two rotations' axes, not between the rotations.
        const ape::Vec4 a = HkQuatAxis(previous.rotation);
        const ape::Vec4 b = HkQuatAxis(aimed.rotation);
        const float angle = ape::AngleFromCosine(a.x * b.x + a.y * b.y + a.z * b.z);
        const float maxStep = float(g_animationIKLookAtAngVelocityMax) * kDegToRad * dt;
        const float t = angle > maxStep ? maxStep / angle : 1.0f;
        HkQsTransform blended;
        blended.translation = {0.0f, 0.0f, 0.0f, 0.0f};
        blended.rotation = {0.0f, 0.0f, 0.0f, 0.0f};
        blended.scale = {0.0f, 0.0f, 0.0f, 0.0f};
        HkQsBlendAddMul(blended, previous, 1.0f - t);
        HkQsBlendAddMul(blended, aimed, t);
        HkQsBlendNormalize(blended);
        // NOTE: the console draws the head frames here when Debug.Display.IK
        // bit 0 is set (debug display, no PC meaning).
        result.SetBoneModelSpace(look.headBone, blended, true);
        head = blended;
    }
    look.field_60 = {head.translation.x, head.translation.y, head.translation.z, 0.0f};
    look.rotation = head.rotation;
    look.scale = {head.scale.x, head.scale.y, head.scale.z, 0.0f};
}

// Two-joint stage: each solver whose layer exists eases its weight towards
// the target weight (Animation.IK.TwoJointSolver.Interp) and, with some
// weight, uses it as the gain of all three joints. A point target (type 0)
// reaches for the solver's model-space point; a layer target (type 1)
// reaches for the effector bone of that layer's pose, matching its
// rotation, after the first joint takes the layer's model rotation.
void AnimController::BuildJointTwoSolvers(HkaPose& result, float dt)
{
    if (!records60)
        return;
    std::vector<HkQsTransform> layerModel;
    for (AnimRecordE0& solver : *records60) {
        AnimLayer* layer = FindLayer(solver.layer);
        solver.weight = std::clamp(solver.weight, 0.0f, 1.0f);
        solver.weight = ApproachExp(solver.weight, solver.targetWeight, g_animationIKTwoJointSolverInterp, dt);
        if (!layer || !(solver.weight > 0.0f))
            continue;
        if (solver.targetType == 0) {
            solver.field_50 = {solver.localPoint.x, solver.localPoint.y, solver.localPoint.z, 0.0f};
        } else if (solver.targetType == 1) {
            if (!layer->pose || solver.effector < 0 || solver.effector >= layer->pose->BoneCount() ||
                solver.joints[0] >= layer->pose->BoneCount())
                continue;
            SyncedPoseModelSpace(*layer->pose, layerModel);
            const HkQsTransform& effector = layerModel[size_t(solver.effector)];
            solver.field_50 = effector.translation;
            solver.field_60 = effector.rotation;
            solver.field_B0 = layerModel[size_t(solver.joints[0])].rotation;
            HkQsTransform first = PoseBoneModelQs(result, solver.joints[0]);
            first.rotation = solver.field_B0;
            result.SetBoneModelSpace(solver.joints[0], first, true);
        } else {
            continue;
        }
        solver.gain[0] = solver.gain[1] = solver.gain[2] = solver.weight;

        TwoJointsIkSetup setup;
        setup.firstJoint = solver.joints[0];
        setup.secondJoint = solver.joints[1];
        setup.endBone = solver.joints[2];
        setup.firstJointTwist = solver.joints[3];
        setup.secondJointTwist = solver.joints[4];
        setup.hingeAxisLS = solver.axis;
        setup.cosMaxHingeAngle = solver.maxAngle;
        setup.cosMinHingeAngle = solver.minAngle;
        setup.firstJointGain = solver.gain[0];
        setup.secondJointGain = solver.gain[1];
        setup.endJointGain = solver.gain[2];
        setup.endTargetMS = solver.field_50;
        setup.endTargetRotationMS = solver.field_60;
        setup.endBoneOffsetLS = solver.field_70;
        setup.endBoneRotationOffsetLS = solver.field_80;
        setup.enforceEndPosition = solver.enabled;
        setup.enforceEndRotation = solver.targetsLayer;
        // NOTE: for point targets the console then writes the end bone's model
        // rotation back over itself, which changes nothing.
        SolveTwoJointsIk(setup, result);
    }
}

// Foot chain stage: every chain with a solver places its ankle on the
// ground under the animated one (object world frame as worldFromModel,
// fixed gains 0.2 on/off, 1 ascending/descending/planted, 0.4 raised).
void AnimController::BuildFootChains(HkaPose& result)
{
    if (!records6C)
        return;
    for (uint32_t i = 0; i < records6C->Count(); ++i) {
        AnimRecord140& chain = (*records6C)[i];
        auto* solver = static_cast<AnimFootIkSolver*>(chain.object);
        if (!solver)
            continue;
        object->UpdateWorld(false, false);
        const AnimFootIkSetup& setup = solver->setup;
        if (setup.ankle < 0 || setup.ankle >= result.BoneCount())
            continue;
        FootIkInput input;
        input.worldFromModel = QsFromMatrix(object->GetWorld());
        input.originalAnkleMS = PoseBoneModelQs(result, setup.ankle);
        input.footPlacementOn = chain.enabled;
        input.footRaisedGain = 0.4f;
        void* context = (g_animationIKFootSolverMode.Get() & 1) ? chain.groundContext : nullptr;
        FootIkOutput output;
        SolveFootPlacementIk(setup, solver->state, input, output, result, CastFootGroundRay, context);
        if (chain.enabled && !output.hitSomething && i < 2)
            flags &= uint16_t(~(kFlag_20 << i));
    }
}

// IK goal stage: the enabled goals become CCD constraints (targets taken
// into model space), solved together, 8 passes with gain 0.5.
void AnimController::BuildIkGoals(HkaPose& result)
{
    if (!ikGoals || ikGoals->Count() == 0)
        return;
    HkCcdIkSolver ccd;
    for (const AnimIkGoal& goal : *ikGoals) {
        if (!goal.enabled)
            continue;
        HkCcdIkSolver::Constraint constraint;
        constraint.startBone = int16_t(goal.rootIndex);
        constraint.endBone = int16_t(goal.endIndex);
        ape::Matrix34InvTransformPoint(constraint.targetMS, goal.target, object->GetWorld());
        constraint.targetMS.pad = 0.0f;
        ccd.AddConstraint(constraint);
    }
    if (ccd.constraints.empty())
        return;
    ccd.iterations = 8;
    ccd.gain = 0.5f;
    SolveCcdIk(ccd, result);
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

namespace {
// hkQsTransform::get4x4ColumnMajor (0x007CF6A8) as an ape row matrix:
// rotation, then scale on the axes, then translation.
ape::Matrix34 MatrixFromQs(const HkQsTransform& t)
{
    ape::Matrix34 m;
    ape::Matrix34FromQuat(m, t.rotation, t.translation);
    ape::Matrix34ScaleAxes(m, t.scale);
    return m;
}
} // namespace

namespace {
// Float tracks the controller forwards to the camera's depth of field
// (non-skeleton objects only): slot name hashes.
constexpr uint32_t kTrack_DofNearBlur = ape::NameHash("allowNearBlur");
constexpr uint32_t kTrack_DofRange = ape::NameHash("Range");
constexpr uint32_t kTrack_CameraFov = 0x000110AD;   // camera instances: field of view
constexpr uint32_t kTrack_DofFocus = ape::NameHash("FocalDist");
constexpr uint32_t kTrack_DofIntensity = ape::NameHash("BlendAlpha");
// The camera rig's animated bone (hash of its name without the exporter
// prefix).
constexpr uint32_t kCameraBone = ape::NameHash("Camera");

} // namespace

// @func 0x0076EE48 AnimController::LayerCount
uint32_t AnimController::LayerCount() const
{
    return layers ? uint32_t(layers->Count()) : 0;
}

// @func 0x0076EE64 AnimController::Layer
AnimLayer*& AnimController::Layer(uint32_t i)
{
    return (*layers)[i];
}

// @func 0x0076FFF0 hkStringPtr::cString (game copy)
const char* HkaBone::Name() const
{
    return reinterpret_cast<const char*>(reinterpret_cast<uintptr_t>(name) & ~uintptr_t(1));
}

namespace {

const char* SlotName(const char* const* slots, int32_t i)
{
    // The game clears bit 0 of the name pointers (a flag in Havok strings).
    return reinterpret_cast<const char*>(reinterpret_cast<uintptr_t>(slots[i]) & ~uintptr_t(1));
}

int32_t FindCameraBone(const HkaSkeleton* skeleton)
{
    for (int32_t i = 0; i < skeleton->boneCount; ++i) {
        const char* name = skeleton->bones[i].Name();
        if (name && ape::HashNameNoCase(StripBonePrefix(name)) == kCameraBone)
            return i;
    }
    return -1;
}
} // namespace

// @func 0x0034E4C8 AnimController::ApplyPose
// Writes the built pose (the only layer's, else the controller's) into the
// object:
//  * skinned objects: each geometry bone takes the Havok bone the bone map
//    names, then the pose hook runs, then the bone overrides pushed for this
//    frame are applied (and consumed); the skeleton is rebuilt and the float
//    tracks are handed to the listeners;
//  * camera instances: the rig's camera bone moves the camera pivot;
//  * other objects: each bone's transform goes to its pivot (bone objects
//    other than the root lose their own transform and take the bone's
//    scale).
// The last two then drive the depth of field from the float tracks.
void AnimController::ApplyPose()
{
    if (!pose || !IsAnimatedThisFrame())
        return;
    HkaPose* source = LayerCount() == 1 ? Layer(0)->pose : pose;
    if (!source)
        source = pose;

    if (ape::world::ApeSkeleton* skeleton = object->GetSkeleton()) {
        ApplyToSkeleton(*source, *skeleton);
        return;
    }

    const HkaSkeleton* rigSkeleton = (rig && rig->skeleton) ? rig->skeleton : nullptr;
    if (object->GetType() == ape::world::kObjType_CameraInstance) {
        const int32_t bone = rigSkeleton ? FindCameraBone(rigSkeleton) : -1;
        if (bone >= 0 && bone < source->BoneCount() && boneBuffer) {
            const HkQsTransform& t = source->local[size_t(bone)];
            ape::Matrix34FromQuat(static_cast<BonePivot*>(boneBuffer)[0].transform, t.rotation, t.translation);
        }
        object->MarkDirty();
    } else if (boneBuffer && rigSkeleton) {
        auto* pivots = static_cast<BonePivot*>(boneBuffer);
        const int32_t count = std::min(rigSkeleton->boneCount, source->BoneCount());
        for (int32_t i = 0; i < count; ++i) {
            const HkQsTransform& t = source->local[size_t(i)];
            ape::Matrix34FromQuat(pivots[i].transform, t.rotation, t.translation);
            if (i == 0 || !boneObjects[i])
                continue;
            ape::world::ApeObj* boneObject = boneObjects[i];
            boneObject->m_local = ape::world::kWorldIdentity;
            boneObject->MarkDirty();
            boneObject->SetScale(t.scale, false);
        }
        object->MarkDirty();
    } else {
        object->MarkDirty();
    }

    // Depth of field (and camera field of view) from the float tracks.
    if (!rigSkeleton || !g_game)
        return;
    const int32_t slots = std::min<int32_t>(rigSkeleton->floatSlotCount, int32_t(source->floats.size()));
    for (int32_t i = 0; i < slots; ++i) {
        const float value = source->floats[size_t(i)];
        switch (ape::HashNameNoCase(SlotName(rigSkeleton->floatSlots, i))) {
        case kTrack_DofNearBlur: g_game->SetDofNearBlur(value != 0.0f); break;
        case kTrack_DofRange: g_game->SetDofRange(value); break;
        case kTrack_DofFocus: g_game->SetDofFocus(value); break;
        case kTrack_DofIntensity: g_game->SetDofIntensity(value); break;
        case kTrack_CameraFov:
            if (object->GetType() == ape::world::kObjType_CameraInstance)
                static_cast<ape::world::ApeCameraInstance*>(object)->m_fov = value;
            break;
        default: break;
        }
    }
}

// Skinned part of ApplyPose.
void AnimController::ApplyToSkeleton(const HkaPose& source, ape::world::ApeSkeleton& skeleton)
{
    // Geometry bones take the Havok bone the map names (-1: none), scale
    // included (hkQsTransform::get4x4ColumnMajor).
    if (boneMap) {
        const uint32_t count = std::min<uint32_t>(skeleton.numBones, boneMap[0]);
        for (uint32_t i = 0; i < count; ++i) {
            const int16_t havokBone = int16_t(boneMap[1 + i]);
            if (havokBone < 0 || havokBone >= source.BoneCount())
                continue;
            *skeleton.bones[i].local = MatrixFromQs(source.local[size_t(havokBone)]);
        }
    }
    if (poseHook)
        poseHook(poseHookArg);
    ApplyBoneOverrides(skeleton);

    skeleton.flags |= ape::world::kSkelFlag_Dirty;
    skeleton.UpdateModel();
    object->MarkDirty();

    // Float tracks go to the listeners.
    const HkaSkeleton* rigSkeleton = (rig && rig->skeleton) ? rig->skeleton : nullptr;
    if (!rigSkeleton || listenerCount == 0)
        return;
    const int32_t slots = std::min<int32_t>(rigSkeleton->floatSlotCount, int32_t(source.floats.size()));
    for (int32_t i = 0; i < slots; ++i) {
        const char* name = SlotName(rigSkeleton->floatSlots, i);
        for (uint32_t l = 0; l < listenerCount; ++l) {
            auto callback = reinterpret_cast<FloatTrackListener>(listeners[l].callback);
            if (callback)
                callback(name, nullptr, listeners[l].context, source.floats[size_t(i)]);
        }
    }
}

// The bone overrides of this frame, then the list is emptied. Kinds
// (`mode`): 0 translation (flags 0 adds to the bone's, 1 replaces it),
// 1 rotation (flags 0 turns the bone's local frame further, 1 replaces its
// rotation keeping the translation), 2 a whole world-space frame (flags 1
// only; non-root bones: model and local frames derived from it).
void AnimController::ApplyBoneOverrides(ape::world::ApeSkeleton& skeleton)
{
    if (!boneOverrides)
        return;
    for (const AnimBoneOverride& o : *boneOverrides) {
        if (o.bone < 0 || o.bone >= int32_t(skeleton.numBones))
            continue;
        ape::world::ApeSkeletonBone& bone = skeleton.bones[o.bone];
        ape::Matrix34& local = *bone.local;
        switch (o.mode) {
        case 0:
            if (o.flags == 0) {
                local.translation.x += o.translation.x;
                local.translation.y += o.translation.y;
                local.translation.z += o.translation.z;
            } else if (o.flags == 1) {
                local.translation.x = o.translation.x;
                local.translation.y = o.translation.y;
                local.translation.z = o.translation.z;
            }
            break;
        case 1:
            if (o.flags == 0) {
                ape::Matrix34 turn;
                ape::Matrix34FromQuat(turn, o.rotation, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
                ape::Matrix34PostMultiply(local, turn);
            } else if (o.flags == 1) {
                const ape::Vec3 translation = local.translation;
                ape::Matrix34FromQuat(local, o.rotation, translation);
            }
            break;
        case 2: {
            if (o.flags != 1)
                break;
            const int16_t parent = bone.def->parent;
            if (parent < 0)
                break;
            ape::Matrix34 world;
            ape::Matrix34FromQuat(world, o.rotation, o.translation);
            ape::Matrix34 worldToModel;
            ape::Matrix34InverseRigid(worldToModel, object->GetWorld());
            ape::Matrix34& model = *bone.model;
            model = world;
            ape::Matrix34PostMultiply(model, worldToModel);
            ape::Matrix34 parentInverse;
            ape::Matrix34InverseRigid(parentInverse, *skeleton.bones[parent].model);
            local = model;
            ape::Matrix34PostMultiply(local, parentInverse);
            break;
        }
        default: break;
        }
    }
    boneOverrides->Clear();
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
// @func 0x00A59468 hkaSkeletonUtils::findBoneWithName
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

void AnimController::AddBoneOverride(const AnimBoneOverride& entry)
{
    if (!boneOverrides)
        boneOverrides = new ape::ApeTArray<AnimBoneOverride>();
    boneOverrides->PushBack(entry);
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
    constexpr uint32_t kBoth = ape::NameHash("Both");
    static const uint32_t kSides[2] = {ape::NameHash("left"), ape::NameHash("right")};  // "left", "right" (0x00ADC0B8)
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
    SkeletonMappers().Clear();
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
