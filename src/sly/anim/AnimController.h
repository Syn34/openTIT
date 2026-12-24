// openTIT - The game's animation controller (0x0034A398-0x00351A40).
//
// Every animated world object (entity models, HUD elements, props) gets an
// AnimController (0x78 bytes, vtable 0x00B1F548). It owns the animation
// layers playing on the object (AnimLayer.h), the Havok rig the layers are
// bound to and the pose they are sampled into. All controllers are kept in
// a global list; far away objects only animate every few frames (the
// controllers take turns through a phase counter) and objects that are not
// drawn only animate within their cull distance.
#pragma once

#include "ape/core/ApeString.h"
#include "sly/anim/AnimHavok.h"
#include "sly/anim/AnimIk.h"

#include "ape/container/ApeTSortedMap.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape::world { class ApeObj; struct ApeSkeleton; }
namespace ape::xml { class XmlElement; }

namespace sly {
namespace anim {

class AnimLayer;

// Animation event callback (controller +0x3C): `event` is the annotation
// text pointer with bit 0 cleared.
using AnimEventCallback = void (*)(const char* event, bool fromAnnotation, void* userData);

// Records of the controller's helper arrays (see AnimController::records60..).
// 0xE0-byte records (+0x60): the two-joint IK solvers (<JointTwoSolver>),
// found by name: a chain of three joints (and an effector joint for layer
// targets) bent towards a point held in the record's frame, with a weight
// that moves towards its target. The solve state between +0x50 and +0xB0
// is set up here and used by the pose code (AnimController.cpp).
struct alignas(16) AnimRecordE0 {
    uint32_t name = 0;                // +0x00 solver name hash
    int16_t joints[5] = {-1, -1, -1, -1, -1};   // +0x10 first, second, end joint (bone indices)
    ape::Vec3 axis{};                 // +0x20 bend axis
    float maxAngle = -1.0f;           // +0x30
    float minAngle = 1.0f;            // +0x34
    float gain[3] = {1.0f, 1.0f, 1.0f};   // +0x38
    ape::Vec3 field_50{};             // +0x50
    ape::Vec4 field_60{0.0f, 0.0f, 0.0f, 1.0f};   // +0x60 rotation
    ape::Vec3 field_70{};             // +0x70
    ape::Vec4 field_80{0.0f, 0.0f, 0.0f, 1.0f};   // +0x80 rotation
    bool enabled = true;              // +0x90
    bool targetsLayer = false;        // +0x91 target type 1 (a layer)
    int32_t effector = -1;            // +0xA0 effector joint (layer targets)
    ape::Vec4 field_B0{0.0f, 0.0f, 0.0f, 1.0f};   // +0xB0 rotation
    uint32_t layer = 0;               // +0xC0
    uint32_t targetType = 0;          // +0xC4
    float weight = 1.0f;              // +0xC8 current weight
    float targetWeight = 1.0f;        // +0xCC
    ape::Vec3 localPoint{};           // +0xD0
};
// 0x20-byte records (+0x64): the three-joint IK solvers (<JointThreeSolver>):
// four joints and a bend axis.
struct alignas(16) AnimRecord20 {
    int16_t joints[4] = {-1, -1, -1, -1};   // +0x00 first, second, third, end joint
    ape::Vec3 axis{};                 // +0x10
};
// Object owned by a 0x140-byte record (deleted through its virtual
// destructor, slot 1).
class AnimRecordObject {
public:
    virtual ~AnimRecordObject() = default;
};
// Setup of a foot placement chain (hkaFootPlacementIkSolver::Setup on the
// console): hip, knee and ankle of one leg and how far the ankle may move.
struct alignas(16) AnimFootIkSetup {
    // The library defaults: no bones, all four directions zero (the caller
    // must fill them in), ankle allowed between -0.1 and 0.7 above the
    // ground, any knee angle, and a ground probe from 0.5 above the ankle to
    // 0.8 below it.
    // @func 0x00A3D4C0 hkaFootPlacementIkSolver::Setup::Setup
    AnimFootIkSetup() = default;

    const HkaSkeleton* skeleton = nullptr;   // +0x00
    int16_t hip = -1;                        // +0x04 bone indices
    int16_t knee = -1;                       // +0x06
    int16_t ankle = -1;                      // +0x08
    ape::Vec3 kneeAxis{};                    // +0x10 knee hinge axis, in the knee's frame
    ape::Vec3 footEnd{};                     // +0x20 toe point, in the ankle's frame
    ape::Vec3 worldUp{};                     // +0x30
    ape::Vec3 modelUp{};                     // +0x40
    float originalGroundHeight = 0.0f;       // +0x50 model space
    float footPlantedAnkleHeight = 0.0f;     // +0x54
    float footRaisedAnkleHeight = 0.0f;      // +0x58
    float maxAnkleHeight = 0.7f;             // +0x5C
    float minAnkleHeight = -0.1f;            // +0x60
    float cosMaxKneeAngle = -1.0f;           // +0x64
    float cosMinKneeAngle = 1.0f;            // +0x68
    float raycastDistanceUp = 0.5f;          // +0x6C
    float raycastDistanceDown = 0.8f;        // +0x70
    bool useFootLocking = false;             // +0x74
};
// The solver object of a foot chain (an hkaFootPlacementIkSolver on the
// console; the PC keeps its setup for the pose code).
class AnimFootIkSolver : public AnimRecordObject {
public:
    // A copy of the setup and fresh state: no weight yet, no previous ground.
    // @func 0x00A3D570 hkaFootPlacementIkSolver::hkaFootPlacementIkSolver
    explicit AnimFootIkSolver(const AnimFootIkSetup& s) : setup(s) {}
    AnimFootIkSetup setup;
    FootIkState state;   // PC solver state between frames (on/off weight, smoothed ground)
};
// 0x140-byte records (+0x6C), found by name ("left", "right"): the foot
// IK chains.
struct alignas(16) AnimRecord140 {
    uint32_t name = 0;                    // +0x00
    AnimFootIkSetup setup;                // +0x10
    AnimRecordObject* object = nullptr;   // +0x90 the solver
    uint8_t data_A0[0x60] = {};           // +0xA0 solver input block (Havok)
    bool enabled = false;                 // +0x100
    const void* raycaster = nullptr;      // +0x104 the ground raycast interface (0x01069F9C)
    int32_t rootBone = -1;                // +0x130 "Root" (or "c:b:sk:Root")
    void* groundContext = nullptr;        // +0x134 from the caller (its owner's ground probe)
};
// An IK goal (+0x68, 0x40 bytes): the chain between two bones named in the
// rig's skeleton and the point it reaches for.
struct alignas(16) AnimIkGoal {
    uint32_t name = 0;                // +0x00
    const char* rootBone = nullptr;   // +0x04
    const char* endBone = nullptr;    // +0x08
    int32_t rootIndex = -1;           // +0x0C bone indices, resolved when added
    int32_t endIndex = -1;            // +0x10
    ape::Vec3 target{};               // +0x20
    bool enabled = false;             // +0x30
};
// A bone override (+0x70, 0x30 bytes): a local rotation (and translation)
// applied to one bone of the next pose (consumed by ApplyPose): `mode` 0
// translation, 1 rotation, 2 world frame; `flags` 0 adds to / turns the
// animated bone, 1 replaces it.
struct alignas(16) AnimBoneOverride {
    int32_t bone = -1;                // +0x00
    uint16_t mode = 1;                // +0x04
    uint16_t flags = 0;               // +0x06
    ape::Vec3 translation{};          // +0x10
    ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x20 quaternion
};
// The look-at block (+0x74, 0xB0 bytes; an hkaLookAtIkSolver setup and
// state on the console): the head bone turns its forward axis towards the
// target within the limit cone.
struct alignas(16) AnimLookAt {
    ape::Vec3 forward{};              // +0x00 forward direction (model space, unit)
    ape::Vec3 eyeOffset{};            // +0x10 eye position in the head's frame
    ape::Vec3 forwardLocal{};         // +0x20 forward in the head bone's frame
    float limitAngle = 0.0f;          // +0x30 radians
    float pad_34[3] = {};
    float limitUp = 0.0f;             // +0x40 radians
    float limitDown = 0.0f;           // +0x44
    float limitLeft = 0.0f;           // +0x48
    float limitRight = 0.0f;          // +0x4C
    ape::Vec3 upLocal{};              // +0x50 up (orthogonal to forward) in the head bone's frame
    ape::Vec4 field_60{};             // +0x60
    ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x70 identity quaternion
    ape::Vec4 scale{1.0f, 1.0f, 1.0f, 1.0f};      // +0x80
    ape::Vec3 target{};               // +0x90
    uint32_t field_A0 = 0;            // +0xA0
    int32_t headBone = -1;            // +0xA4
    float blend = 0.0f;               // +0xA8 current weight (cleared for a new target). NOTE: name assumed
    float blendTarget = 0.0f;         // +0xAC weight it moves to (1 while there is a target)
};
// Pivot the controller places on a bone object (0x50 bytes): the animated
// bone transform and its scale.
struct alignas(16) BonePivot {
    ape::Matrix34 transform;   // +0x00 (the object's m_pivot points here)
    ape::Vec3 scale;           // +0x40
};

class AnimController {
public:
    using PoseHook = void (*)(void* arg);

    // Flag word (+0x28).
    enum Flags : uint16_t {
        kFlag_20         = 1u << 5,    // NOTE: set by the constructor, meaning unknown
        kFlag_40         = 1u << 6,    // NOTE: set by the constructor, meaning unknown
        kFlag_80         = 1u << 7,
        kFlag_PoseDirty  = 1u << 8,    // layers were sampled this frame; the pose needs building
        kFlag_LayerFlag  = 1u << 9,    // handed to the layers' Update
        kFlag_DistanceLod = 1u << 10,  // far away: animate only on the controller's phase
        kFlag_NearHidden = 1u << 11,   // not drawn, but within the cull distance
        kFlag_AlwaysAnimate = 1u << 12,
        kFlag_2000       = 1u << 13,   // NOTE: set by the constructor, meaning unknown
        kFlag_Running    = 1u << 14,
        kFlag_NoLod      = 1u << 15,   // animate even when not drawn and far away (set by the constructor,
                                       // cleared at the end of every frame: the first frame always animates)
    };

    // A (callback, context) pair registered by a component for the
    // controller's events (+0x44, at most 16).
    struct Listener {
        void* callback = nullptr;
        void* context = nullptr;
    };
    static constexpr uint32_t kMaxListeners = 16;

    // 0x0034BDEC: controller for `object`, registered in the global list and
    // given the next update phase.
    explicit AnimController(ape::world::ApeObj* object);
    // 0x0034BF9C: releases the rig, the poses, the layers and the
    // per-bone objects and leaves the global list.
    virtual ~AnimController();

    // 0x0034CC34: the layer created for `anim`. With `anim` 0 and no layer
    // named 0, the first layer when there are at least two.
    AnimLayer* FindLayer(uint32_t anim) const;
    // 0x0035133C: creates a layer for `anim`, binds it to the rig and
    // appends it to the layer list.
    AnimLayer* AddLayer(uint32_t anim);
    // 0x0034F690: binds the controller to a skeleton (bone objects,
    // per-bone buffers, its own animated skeleton and pose).
    void BindSkeleton(const HkaSkeleton* bones, bool force);
    // 0x00350764: binds the controller (and with `layersToo` every layer)
    // to the skeleton registered as `name`.
    void SetSkeleton(uint32_t name, bool layersToo, bool force);
    // 0x00351898: creates a blend layer for `anim` with the bone weight list
    // named `weightList` (holding its last frame when `holdLastFrame`).
    AnimLayer* AddBlendLayer(uint32_t anim, uint32_t weightList, bool holdLastFrame);
    // 0x00351A40: creates the layers listed by an anim tree.
    void BuildLayers(const struct AnimTree* tree);
    // 0x003514AC: plays `binding` on the first layer (created when there is
    // none; the controller binds the clip's skeleton first if it has no
    // rig) and attaches the control listener named `listener`.
    // `easeCurve` / `weightList` go to AnimLayer::Play (the console passes
    // them in r9 / r10, the listener on the stack).
    AnimLayer* Play(HkaAnimationBinding* binding, float speed, float blendTime, float startTime, bool loop,
                    uint32_t listener, int easeCurve = -1, uint32_t weightList = 0);
    // 0x0034CDB0: the controller animates this frame (running, and drawn,
    // forced, within its cull distance or not a geometry instance).
    bool IsAnimatedThisFrame() const;
    // 0x0034C918: decides whether the layers are sampled this frame
    // (distance LOD, cull distance) and updates them.
    void UpdateLayers(float dt);
    // 0x0034D1A8: blends the sampled layers into one pose and runs the IK stages.
    void BuildPose(float dt);
    // IK stages of BuildPose (inlined there on the console).
    void BuildLookAt(HkaPose& result, float dt);
    void BuildJointTwoSolvers(HkaPose& result, float dt);
    void BuildFootChains(HkaPose& result);
    void BuildIkGoals(HkaPose& result);
    // 0x0034E4C8: writes the built pose into the object (skeleton bones and
    // overrides, camera bone, or bone pivots; float tracks).
    void ApplyPose();
    void ApplyToSkeleton(const HkaPose& source, ape::world::ApeSkeleton& skeleton);
    void ApplyBoneOverrides(ape::world::ApeSkeleton& skeleton);
    // A listener as the float tracks call it (0x0034E4C8): the track name,
    // an unused word, the listener's context and the value.
    using FloatTrackListener = void (*)(const char* track, void* unused, void* context, float value);

    // Installs (or with null clears) the pose hook. NOTE: inlined into its
    // callers on the console (no address of its own).
    void SetPoseHook(PoseHook hook, void* arg)
    {
        poseHook = hook;
        poseHookArg = hook ? arg : nullptr;
    }

    // Adds a two-joint IK solver (0x00351B60) / a three-joint IK solver
    // (0x00351F30) over the joints named in the rig's skeleton; nothing
    // without a rig or when a joint is missing (the effector joint only
    // counts for layer targets, target type 1).
    void AddJointTwoSolver(const char* name, uint32_t targetType, const char* firstJoint, const char* secondJoint,
                           const char* endJoint, const char* effectorJoint, const ape::Vec3& axis, float gain,
                           float minAngle, float maxAngle, uint32_t layer);
    void AddJointThreeSolver(const char* firstJoint, const char* secondJoint, const char* thirdJoint,
                             const char* endJoint, const ape::Vec3& axis);

    // Removes the controls playing `binding` (every control when null) from
    // the layers' skeletons (0x0034A1FC).
    void RemoveClipControls(const HkaAnimationBinding* binding);

    // 0x0034F518 / 0x0034F580: event listeners.
    void AddListener(void* callback, void* context);

    // -- IK and look-at helpers -------------------------------------------------
    // Adds a foot placement chain named `name` over the hip, knee and ankle
    // joints (nothing without a rig, a "Root" bone or one of the joints)
    // (0x00352190).
    void AddFootSolver(const char* name, const char* hipJoint, const char* kneeJoint, const char* ankleJoint,
                       const ape::Vec3& kneeAxis, const ape::Vec3& footEnd, float footPlantedAnkleHeight,
                       float footRaisedAnkleHeight, float minAnkleHeight, float maxAnkleHeight,
                       float raycastDistanceDown, float raycastDistanceUp, void* groundContext);
    // Sets up the look-at solver on `headJoint` (once; nothing without a rig
    // or the joint): forward and up directions, eye offset and the limit
    // angles in degrees (0x003525A0).
    void AddLookAtSolver(const char* headJoint, const ape::Vec3& forward, const ape::Vec3& up,
                         const ape::Vec3& eyeOffset, float limitAngle, float limitLeft, float limitRight,
                         float limitUp, float limitDown);
    // Adds `goal` with its bone indices looked up in the rig's skeleton
    // (nothing without a rig) (0x00352B08).
    void AddIkGoal(const AnimIkGoal& goal);
    // Target (0x00352C6C) and enable flag (0x00352CD8) of the goals named
    // `name`; removes every goal (0x00352D30).
    void SetIkGoalTarget(uint32_t name, const ape::Vec3& target);
    void SetIkGoalEnabled(uint32_t name, bool enabled);
    void ClearIkGoals();
    // Queues a bone override for the next pose (the override array is
    // created on first use; inlined at its callers on the console).
    void AddBoneOverride(const AnimBoneOverride& entry);
    // The look-at target (0x00352DD4).
    void SetLookAtTarget(const ape::Vec3& target);
    // Of the first 0xE0-byte record named `name`: the point `point` taken
    // into `frame` (0x00352E08), the target weight (and the weight too when
    // `immediate`) (0x00352EDC).
    void SetRecordPoint(uint32_t name, const ape::Vec3& point, const ape::Matrix34& frame);
    void SetRecordWeight(uint32_t name, float weight, bool immediate);
    // Enables the foot chains named `name` ("Both": all, "left"/"right" also
    // address the first two) (0x0035327C).
    void SetFootIkEnabled(uint32_t name, bool enabled);
    void RemoveListener(void* callback, void* context);

    ape::world::ApeObj* object = nullptr;     // +0x04
    HkaAnimatedSkeleton* rig = nullptr;       // +0x08 the object's animated skeleton (holds a reference)
    HkaPose* pose = nullptr;                  // +0x0C
    // +0x10 Havok bone of each geometry bone (the entity definition's map,
    // or the FX component's while the owner wears an effect geometry).
    const uint16_t* boneMap = nullptr;
    void* boneBuffer = nullptr;               // +0x14 (size +0x20)
    ape::world::ApeObj** boneObjects = nullptr;   // +0x18 one per bone (size +0x24)
    uint32_t field_1C = 0;
    uint32_t boneBufferSize = 0;              // +0x20
    uint32_t boneObjectsSize = 0;             // +0x24
    uint16_t flags = 0;                       // +0x28 Flags
    uint8_t phase = 0;                        // +0x2A frames left until the next LOD update
    float lodDistance = 0.0f;                 // +0x2C beyond it, animate on the phase only (< 0: default)
    float cullDistance = 0.0f;                // +0x30 hidden objects animate within it (0 = never)
    // +0x34 / +0x38: called with its argument once the pose is in the
    // object's skeleton and before the bone overrides are applied
    // (gameplay code aims bones here). Null when unused.
    PoseHook poseHook = nullptr;
    void* poseHookArg = nullptr;
    AnimEventCallback eventCallback = nullptr;    // +0x3C
    void* eventUserData = nullptr;            // +0x40
    Listener listeners[kMaxListeners] = {};   // +0x44 (a fixed pool on the console)
    uint32_t listenerCount = 0;
    HkaPose* pose2 = nullptr;                 // +0x54 NOTE: second pose, use unknown
    HkaAnimatedSkeleton* rig2 = nullptr;      // +0x58 (holds a reference)
    ape::ApeTArray<AnimLayer*>* layers = nullptr;   // +0x5C created on demand
    // Number of layers (0 before the list exists) and layer `i`.
    uint32_t LayerCount() const;
    AnimLayer*& Layer(uint32_t i);
    // Helper arrays released by the destructor. NOTE: element roles unknown;
    // nothing in the port fills them yet.
    ape::ApeTArray<AnimRecordE0>* records60 = nullptr;     // +0x60 0xE0-byte records
    ape::ApeTArray<AnimRecord20>* records64 = nullptr;     // +0x64 0x20-byte records
    ape::ApeTArray<AnimIkGoal>* ikGoals = nullptr;         // +0x68 created by AddIkGoal
    ape::ApeTArray<AnimRecord140>* records6C = nullptr;    // +0x6C 0x140-byte records owning an object
    // +0x70 bone rotation overrides pushed by gameplay code for the next
    // pose (the shooting component bends the spine with them).
    ape::ApeTArray<AnimBoneOverride>* boneOverrides = nullptr;
    AnimLookAt* lookAt = nullptr;             // +0x74 (bucket allocated)
};

// An anim tree (registry 0x0106BB9C): the layers an Anim component's
// controller starts with.
struct AnimTreeLayer {
    enum Kind : uint32_t {
        kKind_Plain = ape::NameHash("AnimNode"),
        kKind_Blend = ape::NameHash("AnimLayerNode"),
    };
    uint32_t anim = 0;            // +0x00 "name"
    uint32_t kind = 0;            // +0x04 Kind (the element's name)
    float alpha = 0.0f;           // +0x08 "Alpha"
    uint32_t weightList = 0;      // +0x0C "ChannelMap": bone weight list name (blend layers)
    bool holdLastFrame = false;   // +0x10 attribute 0xEDD6EBDF (blend layers)
};
struct AnimTree {
    uint32_t count = 0;
    AnimTreeLayer* layers = nullptr;
};

// A blend map (registry 0x0106BBB4): cross-fade settings between pairs of
// clips (<transition from= to= blend= BlendType=>).
struct AnimBlendTransition {
    enum Curve : uint32_t { kCurve_Smooth = 0, kCurve_Linear = 1, kCurve_Slow = 2 };
    uint32_t from = 0;            // +0x00 "from"
    uint32_t to = 0;              // +0x04 "to"
    float blend = 0.0f;           // +0x08 "blend" (seconds)
    uint32_t curve = 0;           // +0x0C "BlendType" (Curve)
};
struct AnimBlendMap {
    uint32_t count = 0;
    AnimBlendTransition* transitions = nullptr;
};

// An anim map (registry 0x0105AE30, 0x34 bytes): named <set>s of
// <motion>s, each a list of clip <file>s an Anim component picks from.
struct AnimMapMotion {
    enum Find : uint32_t { kFind_Sequential = 0, kFind_Random = 1 };
    enum Repeat : uint32_t { kRepeat_Loop = 0, kRepeat_Hold = 1, kRepeat_Fail = 2 };
    uint32_t name = 0;            // +0x00 "name"
    uint32_t find : 2;            // +0x04 bits 31-30 "find" (Find)
    uint32_t repeat : 2;          // +0x04 bits 29-28 "repeat" (Repeat)
    uint32_t additive : 1;        // +0x04 bit 27 "additive"
    uint32_t unused04 : 27;
    uint32_t fileCount = 0;       // +0x08 (stored shifted left by 4)
    uint32_t* files = nullptr;    // +0x0C clip names
    HkaAnimationBinding** clips = nullptr;  // +0x10 resolved clips (null if not loaded)
    uint32_t motionClass = 0;     // +0x14 "class"
    uint32_t layer = 0;           // +0x18 "layer"
    uint32_t channelMap = 0;      // +0x1C "ChannelMap": bone weight list name
    AnimMapMotion() : find(kFind_Sequential), repeat(kRepeat_Loop), additive(0), unused04(0) {}
};
struct AnimMapSet {
    uint32_t name = 0;            // +0x00 "name"
    uint32_t motionCount = 0;     // +0x04
    uint32_t* motionNames = nullptr;     // +0x08 (parallel to motions, for lookups)
    AnimMapMotion** motions = nullptr;   // +0x0C
};
struct AnimMap {
    char name[0x20] = {};         // +0x00
    uint32_t setCount = 0;        // +0x24
    uint32_t* setNames = nullptr; // +0x28 (parallel to sets)
    AnimMapSet** sets = nullptr;  // +0x2C
};

// Parsers of the <Animation> block of the entity files (0x00347F20,
// 0x003482F8, 0x00348698): each builds a record with one entry per child
// element and registers it under the element's "name". Null without a name
// or without children.
AnimTree* ParseAnimTree(ape::xml::XmlElement* root, ape::xml::XmlElement* element);
AnimBlendMap* ParseAnimBlendMap(ape::xml::XmlElement* root, ape::xml::XmlElement* element);
struct BoneWeightList;
BoneWeightList* ParseBoneWeightList(ape::xml::XmlElement* root, ape::xml::XmlElement* element);

// Frees every anim map of the registry (components::AnimMaps) and empties
// it (0x002888C4, level unload).
void ClearAnimMaps();

// -- module state ---------------------------------------------------------------

// Every live controller (0x0106BC70).
ape::ApeTArray<AnimController*>& AnimControllers();
struct AnimSettings {
    bool enabled = true;          // 0x0106BBE4 animation runs at all
    bool distanceLod = true;      // 0x0106BD64
    uint8_t lodPhases = 2;        // 0x0106BCCC frames between LOD updates ("Animation.LoadBalanceFrames")
    float defaultLodDistance = 45.0f; // 0x0106BD18 (controllers start with it; "Animation.LoadBalanceDistDefault")
    uint8_t nextPhase = 0;        // 0x0106BC6C phase handed to the next controller
};
AnimSettings& Anim();

// 0x0034E2BC: builds the pose of every controller sampled this frame.
void BuildPendingPoses(float dt);
// Per-frame animation hook run before the poses are built; empty in the
// shipped game (0x0034CC30).
void AnimFrameHook();
// 0x0034E364: the same for the controllers of `list`.
void BuildPendingPoses(float dt, const ape::ApeTArray<AnimController*>& list);
// End of the animation frame: every controller whose pose was built
// applies it, and the per-frame flags are cleared (0x0034F3A0 for every
// controller, 0x0034F460 for the controllers of `list`).
void FinishPendingPoses();
void FinishPendingPoses(const ape::ApeTArray<AnimController*>& list);

// A loaded animation file (0x0106BC00, 16-byte records): the clip
// registered under `name`, the file's resource (a counted Havok object) and
// the skeleton binding it registered under `skeletonName`, if any.
struct LoadedAnimation {
    uint32_t name = 0;              // +0x00
    void* resource = nullptr;       // +0x04
    uint32_t skeletonName = 0;      // +0x08
    void* skeleton = nullptr;       // +0x0C
};
ape::ApeTArray<LoadedAnimation>& LoadedAnimations();
// Unloads the animation registered as `name`: every controller stops its
// controls of the clip, the clip (and the skeleton binding it registered)
// leave the registries and the resource is released. False when no such
// animation is loaded (0x0034A3D4).
bool UnloadAnimation(uint32_t name);

// Animation clips by name hash (0x0106BBE8).
ape::ApeTSortedMap<void*>& AnimClips();
// 0x0034A398: the clip registered under `name`, or null.
void* FindAnimClip(uint32_t name);

// Anim trees (0x0106BB9C), blend maps (0x0106BBB4) and skeleton bindings
// (0x0106BC14) by name hash; the lookups return null for unknown names.
ape::ApeTSortedMap<void*>& AnimTrees();
ape::ApeTSortedMap<void*>& AnimBlendMaps();
ape::ApeTSortedMap<void*>& AnimSkeletons();
void* FindAnimTree(uint32_t name);        // 0x003482B0
void* FindAnimBlendMap(uint32_t name);    // 0x00348650
void* FindAnimSkeleton(uint32_t name);    // 0x00348ECC
struct BoneWeightList;
BoneWeightList* FindBoneWeightList(uint32_t name);   // 0x003489B0

// Control listener the animation module keeps one of (0x00F64C9C; 0x10
// bytes, a counted Havok object with two listener interfaces, vtables
// 0x00B1F4F4 / 0x00B1F51C / 0x00B1F530): a control that runs past the end of
// its clip stops there, one that runs back past its start stops at the
// start (playback speed 0 either way).
// Empty Havok animation control listener base (vtable 0x00B1F4B8): every
// notification does nothing. Its last two empty slots are shared with the
// second interface of AnimHoldListener (vtable 0x00B1F528).
class AnimControlListener {
public:
    // @func 0x007706D8 AnimControlListener::~AnimControlListener
    // @func 0x007706E8 AnimControlListener::~AnimControlListener (deleting)
    virtual ~AnimControlListener() = default;
    // @func 0x007706C8 AnimControlListener::OnOverflow
    virtual void OnOverflow(HkaAnimationControl& control) { (void)control; }
    // @func 0x007706CC AnimControlListener::OnUnderflow
    virtual void OnUnderflow(HkaAnimationControl& control) { (void)control; }
    // Havok's easedInCallback / easedOutCallback slots: a control finished easing.
    // @func 0x007706D0 AnimControlListener::OnEasedIn
    virtual void OnEasedIn(HkaAnimationControl& control) { (void)control; }
    // @func 0x007706D4 AnimControlListener::OnEasedOut
    virtual void OnEasedOut(HkaAnimationControl& control) { (void)control; }
};

// Havok animation (event) listener interface, vtable 0x00B1F4D8: its
// destructors only reset the vtable (and free).
class AnimEventListener {
public:
    // @func 0x00770730 AnimEventListener::~AnimEventListener
    // @func 0x00770740 AnimEventListener::~AnimEventListener (deleting)
    virtual ~AnimEventListener() = default;
    virtual void OnAnimationEvent() = 0;
};

class AnimHoldListener : public AnimControlListener, public AnimEventListener {
public:
    // @func 0x0076EB78 AnimHoldListener::~AnimHoldListener
    // @func 0x00771AEC AnimHoldListener::~AnimHoldListener (control listener thunk)
    // @func 0x00771B1C AnimHoldListener::~AnimHoldListener (animation listener thunk)
    // @func 0x00771958 AnimHoldListener::~AnimHoldListener (deleting)
    // @func 0x007719DC AnimHoldListener::~AnimHoldListener (control listener thunk, deleting)
    // @func 0x00771A64 AnimHoldListener::~AnimHoldListener (animation listener thunk, deleting)
    ~AnimHoldListener() override = default;
    // Control listener: the control looped forward / backward.
    void OnOverflow(HkaAnimationControl& control) override;
    void OnUnderflow(HkaAnimationControl& control) override;
    // Animation listener slot: nothing.
    // @func 0x0077072C AnimHoldListener::OnAnimationEvent
    void OnAnimationEvent() override {}
};
// The module's hold listener (null outside InitAnimModule..ShutDownAnimModule).
AnimHoldListener* HoldListener();

// Start of the main game state: animation runs and the hold listener is
// made (0x00348B54).
void InitAnimModule();
// End of the main game state: the hold listener goes, every loaded
// animation, skeleton and skeleton map resource is released, the anim
// trees, blend maps and bone weight lists are freed and the registries
// emptied; animation stops (0x00348BFC).
void ShutDownAnimModule();

// 0x0034F600: depth first search below `root` for the object named `name`.
ape::world::ApeObj* FindDescendant(ape::world::ApeObj* root, uint32_t name);

} // namespace anim
} // namespace sly
