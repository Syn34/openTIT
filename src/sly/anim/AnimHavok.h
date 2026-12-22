// openTIT - The parts of Havok Animation (2011.3) that the game's animation
// layer reads or writes directly, and the Havok calls it makes.
//
// The game keeps one hkaAnimatedSkeleton per animation layer and drives it
// through hkaDefaultAnimationControl objects (a main control and optionally
// a secondary one blended on top). Havok itself is middleware and is not
// ported; these stand-ins only name the members the game touches, at their
// console offsets, and AnimHooks.cpp holds TODO stubs for the calls.
#pragma once

#include <memory>
#include <vector>
#include "ape/math/ApeMath.h"

#include <cstdint>

namespace sly {
namespace anim {

// hkaAnimation (the clip data).
class HkStreamReader;
struct HkaSkeletonMapper;

// hkQsTransform: translation, rotation (quaternion x, y, z, w), scale.
struct HkQsTransform {
    ape::Vec3 translation{ 0.0f, 0.0f, 0.0f, 0.0f };
    ape::Vec4 rotation{ 0.0f, 0.0f, 0.0f, 1.0f };
    ape::Vec3 scale{ 1.0f, 1.0f, 1.0f, 0.0f };
};

// One annotation returned by hkaAnimation::getAnnotations (12 bytes).
struct HkaAnnotation {
    uint32_t field_00 = 0;              // +0x00 bone / track index
    float time = 0.0f;                  // +0x04
    const char* text = nullptr;         // +0x08 (the game passes the pointer with bit 0 cleared)
};

struct HkaAnimation {
    enum Type : int32_t {
        // NOTE: the game treats type 4 controls specially when it prunes
        // eased-out controls (read as the mirrored/additive kind).
        kType_Special = 4,
    };
    uint8_t referencedObject[8] = {};   // +0x00 vtable, memory size, reference count
    int32_t type = 0;                   // +0x08 m_type
    float duration = 0.0f;              // +0x0C m_duration
    uint8_t field_10[0x08] = {};        // +0x10 track counts
    void* extractedMotion = nullptr;    // +0x18 m_extractedMotion (hkaAnimatedReferenceFrame), may be null
    void* annotationTracks = nullptr;   // +0x1C m_annotationTracks (data)
    int32_t annotationTrackCount = 0;   // +0x20 m_annotationTracks (size)

    // -- PC clip data ----------------------------------------------------
    // The console clips are Havok compressed animations decoded by Havok's
    // runtime. The port keeps a clip as uniformly spaced key frames of
    // every transform track (Havok's interleaved uncompressed layout:
    // frame-major, `transformTrackCount` transforms per frame) and its
    // annotations as one flat list sorted by time.
    int32_t transformTrackCount = 0;
    int32_t frameCount = 0;
    std::vector<HkQsTransform> frames;
    // Float tracks (m_numberOfFloatTracks +0x14): `floatTrackCount` values
    // per frame, frame-major like `frames` (Havok m_floats).
    int32_t floatTrackCount = 0;
    std::vector<float> floatFrames;
    std::vector<HkaAnnotation> annotations;

    // PC copy of m_annotationTracks: named tracks (the flat list above is
    // rebuilt from them by RebuildAnnotationList).
    struct Track {
        const char* name = nullptr;
        std::vector<HkaAnnotation> annotations;
    };
    std::vector<Track> tracks;
    // m_data of a quantized (type 4) clip, console +0x28: the raw data block
    // with its header (u16 counts at +0x0C/+0x10/+0x12, u16 offsets
    // +0x22/+0x24 of the static value region). NOTE: the PC runtime does not
    // decode quantized clips yet; they sample as the reference pose.
    std::vector<uint8_t> data;

    // PC copy of the extracted root motion (hkaDefaultAnimatedReferenceFrame):
    // evenly spaced samples, a translation with the turn about `up` in w.
    // `extractedMotion` points at it.
    struct ReferenceFrame {
        ape::Vec4 up{0.0f, 1.0f, 0.0f, 0.0f};
        float duration = 0.0f;
        std::vector<ape::Vec4> samples;
    };
    std::shared_ptr<ReferenceFrame> referenceFrame;

    // Flattens `tracks` into `annotations` (sorted by time, field_00 = the
    // track index) and updates annotationTrackCount.
    void RebuildAnnotationList();
};

// hkaAnimationBinding.
struct HkaAnimationBinding {
    enum BlendHint : int8_t { kBlend_Normal = 0, kBlend_Additive = 1 };
    uint8_t referencedObject[8] = {};
    const char* skeletonName = nullptr; // +0x08 m_originalSkeletonName
    HkaAnimation* animation = nullptr;  // +0x0C m_animation
    uint8_t trackMaps[0x18] = {};       // +0x10 transform/float track index arrays
    int8_t blendHint = kBlend_Normal;   // +0x28 m_blendHint
    // PC: m_transformTrackToBoneIndices (empty: track i drives bone i).
    std::vector<int16_t> trackToBone;
    // PC: m_floatTrackToFloatSlotIndices (empty: float track i drives slot i).
    std::vector<int16_t> floatTrackToSlot;
};


// hkaDefaultAnimationControl.
struct HkaAnimationControl {
    enum EaseStatus : int32_t {
        kEase_EasingIn  = 0,
        kEase_EasedIn   = 1,
        kEase_EasingOut = 2,
        kEase_EasedOut  = 3,
    };
    uint8_t referencedObject[8] = {};
    float localTime = 0.0f;             // +0x08 m_localTime
    float weight = 0.0f;                // +0x0C m_weight
    uint8_t* transformTrackWeights = nullptr;   // +0x10 m_transformTrackWeights (data, one byte per bone)
    uint8_t field_14[0x14] = {};        // +0x14 sizes, float track weights
    HkaAnimationBinding* binding = nullptr;     // +0x28 m_binding
    uint8_t field_2C[0x10] = {};        // +0x2C motion track weight, listeners
    float masterWeight = 1.0f;          // +0x3C m_masterWeight
    float playbackSpeed = 1.0f;         // +0x40 m_playbackSpeed
    uint32_t overflowCount = 0;         // +0x44 m_overflowCount (completed forward loops)
    uint32_t underflowCount = 0;        // +0x48 m_underflowCount
    int32_t maxCycles = -1;             // +0x4C m_maxCycles (-1 = endless)
    // +0x50 / +0x60 m_easeInCurve / m_easeOutCurve: cubic Bezier control
    // values (x..w) of the weight over an ease.
    ape::Vec4 easeInCurve{ 0.0f, 0.0f, 1.0f, 1.0f };
    ape::Vec4 easeOutCurve{ 1.0f, 1.0f, 0.0f, 0.0f };
    float easeInvDuration = 0.0f;       // +0x70 m_easeInvDuration
    float easeT = 0.0f;                 // +0x74 m_easeT
    int32_t easeStatus = kEase_EasedIn; // +0x78 m_easeStatus (EaseStatus)
    float cropStartAmount = 0.0f;       // +0x7C m_cropStartAmount: clip time skipped at the start
    float cropEndAmount = 0.0f;         // +0x80 m_cropEndAmount: clip time skipped at the end
    void** controlListeners = nullptr;  // +0x84 m_defaultListeners (data)
    int32_t controlListenerCount = 0;   // +0x88 (size)
    uint32_t controlListenerCapacity = 0; // +0x8C (capacity | flags)

    // PC storage behind the hkArrays above (kept in step with them).
    std::vector<uint8_t> trackWeightStorage;
    std::vector<void*> listenerStorage;
    // +0x90 mapper data (PC: the skeleton mapper itself).
    HkaSkeletonMapper* mapper = nullptr;

    // Duration of the bound clip (0 without a binding).
    float Duration() const { return binding ? binding->animation->duration : 0.0f; }
};

// hkaSkeleton: only the bone table is used (bone names for weight lists).
struct HkaBone {
    const char* name = nullptr;         // +0x00 hkStringPtr: bit 0 flags an owned copy
    uint32_t lockTranslation = 0;       // +0x04

    // The name without the ownership flag (the game's copy of
    // hkStringPtr::cString).
    const char* Name() const;
};
struct HkaSkeleton {
    uint8_t field_00[0x08] = {};        // +0x00 vtable, reference count
    const char* name = nullptr;         // +0x08 m_name
    const int16_t* parentIndices = nullptr;  // +0x0C m_parentIndices (data, -1 = root)
    int32_t parentCount = 0;            // +0x10 m_parentIndices (size)
    int32_t parentCapacity = 0;         // +0x14
    HkaBone* bones = nullptr;           // +0x18 m_bones (data)
    int32_t boneCount = 0;              // +0x1C m_bones (size)
    int32_t boneCapacity = 0;           // +0x20
    const HkQsTransform* referencePose = nullptr;  // +0x24 m_referencePose (data)
    int32_t referenceCount = 0;         // +0x28 m_referencePose (size)
    int32_t referenceCapacity = 0;      // +0x2C
    const float* referenceFloats = nullptr;  // +0x30 m_referenceFloats (data)
    int32_t referenceFloatCount = 0;    // +0x34 (size)
    int32_t referenceFloatCapacity = 0; // +0x38
    // +0x3C m_floatSlots: names of the float tracks (camera depth of field
    // and gameplay values driven by animation).
    const char* const* floatSlots = nullptr;
    int32_t floatSlotCount = 0;         // +0x40 (size)
};

// hkaAnimatedSkeleton: the controls blended into one pose.
struct HkaAnimatedSkeleton {
    uint8_t field_00[0x10] = {};        // +0x00 vtable, reference count, ...
    HkaAnimationControl** controls = nullptr;  // +0x10 m_animationControls (data)
    int32_t controlCount = 0;           // +0x14 m_animationControls (size)
    uint32_t field_18 = 0;
    const HkaSkeleton* skeleton = nullptr;     // +0x1C m_skeleton
    float referencePoseWeightThreshold = 0.0f;  // +0x20 m_referencePoseWeightThreshold
    // +0x24: written with the control count when a special (type 4) control
    // is pruned and cleared otherwise. NOTE: read as the reference pose
    // weight threshold bookkeeping; meaning not confirmed.
    int32_t field_24 = 0;

    // PC storage behind m_animationControls (kept in step with it).
    std::vector<HkaAnimationControl*> controlStorage;
};

// hkaPose (0x38 bytes on the console, allocated from the Havok heap). The
// PC pose keeps the local transforms of every bone and a lazily rebuilt
// model-space cache with one dirty flag per bone (hkaPose's
// F_BONE_MODEL_DIRTY bit), the same contract as the console object.
struct HkaPose {
    const HkaSkeleton* skeleton = nullptr;
    std::vector<HkQsTransform> local;
    std::vector<ape::Matrix34> model;
    std::vector<uint8_t> modelDirty;
    std::vector<float> floats;          // one value per float slot of the skeleton

    int32_t BoneCount() const { return static_cast<int32_t>(local.size()); }
    int32_t ParentOf(int32_t bone) const;
    // Replaces a local transform; the model frames of the bone and of every
    // bone after it (children always follow their parent) go stale.
    void SetBoneLocalSpace(int32_t bone, const HkQsTransform& transform);
    void SetToReferencePose();
    // hkaPose::accessUnsyncedPoseLocalSpace: the local transforms for writing; every
    // model-space frame goes stale.
    std::vector<HkQsTransform>& AccessUnsyncedPoseLocalSpace();
    // hkaPose::setPoseLocalSpace: replaces every local transform (one per bone).
    void SetPoseLocalSpace(const std::vector<HkQsTransform>& poseLocal);
    const ape::Matrix34& BoneModelSpace(int32_t bone);
    // hkaPose::setBoneModelSpace (inlined copy 0x0076F9E0): the bone takes
    // `model` in model space; with `propagate` its descendants move along
    // (they keep their local transforms), otherwise its direct children
    // keep their model-space frames.
    void SetBoneModelSpace(int32_t bone, const HkQsTransform& model, bool propagate);
};

// hkaCcdIkSolver: chains (start bone .. end bone) whose end bone is pulled
// towards a model-space target, `iterations` passes with `gain`
// (constructor 0x00A3CBC0, solve 0x00A3CBE8).
struct HkCcdIkSolver {
    // @func 0x00A3CBC0 hkaCcdIkSolver::hkaCcdIkSolver
    explicit HkCcdIkSolver(int32_t numIterations = 8, float solverGain = 0.5f)
        : iterations(numIterations), gain(solverGain) {}

    struct Constraint {           // hkaCcdIkSolver::IkConstraint (0x20 bytes)
        int16_t startBone = -1;   // +0x00
        int16_t endBone = -1;     // +0x02
        ape::Vec3 targetMS{};     // +0x10
    };
    int32_t iterations = 8;
    float gain = 0.5f;
    std::vector<Constraint> constraints;
    // hkArray<IkConstraint>::pushBack (inlined copy 0x0076FF30).
    void AddConstraint(const Constraint& constraint);
};

// Inlined Havok math of the pose builder:
// hkQuaternion normalize keeping w >= 0 (0x0076F618).
ape::Vec4 HkQuatNormalizePositiveW(const ape::Vec4& q);
// hkQsTransform::blendAddMul (0x0076F6B8): sum += t * weight, the rotation
// flipped onto the sum's hemisphere first.
void HkQsBlendAddMul(HkQsTransform& sum, const HkQsTransform& t, float weight);
// hkQsTransform::blendNormalize (0x0076F778, called with weight 1):
// divides by the total weight, renormalizes the rotation (identity when
// degenerate) and resets a vanished scale to 1.
void HkQsBlendNormalize(HkQsTransform& sum, float totalWeight = 1.0f);

// -- Havok calls (TODO stubs in AnimHooks.cpp) ----------------------------------

// hkaAnimatedSkeleton virtual slot 4: advances every control by `dt`.
void HkSkeletonStepDeltaTime(HkaAnimatedSkeleton* skeleton, float dt);
// hkaAnimatedSkeleton::addAnimationControl (0x00A45478) / removeAnimationControl (0x00A459B8).
void HkSkeletonAddControl(HkaAnimatedSkeleton* skeleton, HkaAnimationControl* control);
void HkSkeletonRemoveControl(HkaAnimatedSkeleton* skeleton, HkaAnimationControl* control);
// hkaAnimatedSkeleton virtual slot 5 into the local space pose of `pose`
// (hkaPose::accessUnsyncedPoseLocalSpace 0x00A56CC8 and the float slots +0x2C).
void HkSkeletonSampleIntoPose(HkaAnimatedSkeleton* skeleton, HkaPose* pose);
// hkaAnimation virtual slot 16: annotations crossed from `time` over `dt`;
// returns how many were written (at most `max`).
uint32_t HkAnimationGetAnnotations(HkaAnimation* animation, float time, float dt, HkaAnnotation* out,
                                   uint32_t max);
// new hkaDefaultAnimationControl (0x00A4C600) on `binding`, `maxCycles`
// loops (-1 for endless); `started` controls begin eased in at full
// weight, the others eased out (weight 0) until they are eased in.
HkaAnimationControl* HkNewDefaultControl(HkaAnimationBinding* binding, int32_t maxCycles, bool started = true);
// Retargets a control through a skeleton mapper (0x00A4CC64): drops the
// control's previous mapper data (+0x90) and builds a new 0x30-byte mapper
// data object (mapper +0x08 plus three partition arrays). Null clears it.
// NOTE: on PC the mapper is only stored; the sampler does not retarget yet.
void HkControlSetSkeletonMapper(HkaAnimationControl* control, HkaSkeletonMapper* mapper);
// Adds a default control listener (m_defaultListeners).
void HkControlAddListener(HkaAnimationControl* control, void* listener);
// Appends to m_defaultListeners (hkArray growth through 0x007CCD60).
void HkControlPushListener(HkaAnimationControl* control, void* listener);
// new hkaAnimatedSkeleton (0x00A45750) for `skeleton`.
HkaAnimatedSkeleton* HkNewAnimatedSkeleton(const HkaSkeleton* skeleton);
// new hkaPose for `skeleton` (arrays sized to its bones and float slots),
// set to the reference pose (0x00A56E68).
HkaPose* HkNewReferencePose(const HkaSkeleton* skeleton);
// hkaDefaultAnimationControl virtual slot 8
// (getExtractedMotionDeltaReferenceFrame): motion of the clip's extracted
// reference frame over `dt` of the control's playback, as translation and
// rotation (quaternion). False when the control has none.
bool HkControlExtractedMotionDelta(HkaAnimationControl* control, float dt, ape::Vec3& translation,
                                   ape::Vec4& rotation);
// PC clip sampling (Havok hkaAnimation::sampleTracks): every transform
// track of `animation` at `time` (clamped to the clip), blended between the
// two nearest key frames; `out` holds transformTrackCount entries.
void HkAnimationSampleTracks(const HkaAnimation* animation, float time, HkQsTransform* out);
// Samples every float track of the clip at `time` (linear between frames).
void HkAnimationSampleFloatTracks(const HkaAnimation* animation, float time, float* out);
// hkaAnimation::samplePartialTracks: the first `maxTransformTracks` transform tracks and
// the first `maxFloatTracks` float tracks at `time` (either output may be null).
void HkAnimationSamplePartialTracks(const HkaAnimation* animation, float time, uint32_t maxTransformTracks,
                                   HkQsTransform* transformsOut, uint32_t maxFloatTracks, float* floatsOut);
// hkaAnimation::sampleTracks: every transform and float track at `time`.
void HkAnimationSampleAllTracks(const HkaAnimation* animation, float time, HkQsTransform* transformsOut,
                                float* floatsOut);
// hkaAnimationControl::sampleTracks / samplePartialTracks: the bound clip at the
// control's local time.
void HkControlSampleTracks(const HkaAnimationControl* control, HkQsTransform* transformsOut, float* floatsOut);
void HkControlSamplePartialTracks(const HkaAnimationControl* control, uint32_t maxTransformTracks,
                                  HkQsTransform* transformsOut, uint32_t maxFloatTracks, float* floatsOut);
// Havok hkaDefaultAnimationControl::update: advances the ease, the weight
// and the local time (loops, cycle limit, listener callbacks) by `dt`.
void HkControlUpdate(HkaAnimationControl* control, float dt);
// hkQsTransform::setMul (a after b: b's frame expressed in a's parent) and
// setMulInverseMul (b in the frame of a). Scale is treated per axis like
// Havok does (no shear).
HkQsTransform HkQsMul(const HkQsTransform& a, const HkQsTransform& b);
HkQsTransform HkQsMulInverseMul(const HkQsTransform& a, const HkQsTransform& b);
// Blend of the animation layers: translation lerped by `translationWeight`
// (Vec4LerpPerLane), rotation interpolated by `rotationWeight` (the
// shortest way, 0x007D02B0), scale kept from `base`.
HkQsTransform HkQsBlendLayer(const HkQsTransform& base, const HkQsTransform& layer, float translationWeight,
                             float rotationWeight);
// Model-space transforms of every bone of a pose (hkaPose
// getSyncedPoseModelSpace) / replaces the pose from model-space transforms
// (setPoseModelSpace 0x00A56D28).
void HkPoseModelSpaceTransforms(const HkaPose* pose, std::vector<HkQsTransform>& out);
void HkPoseSetModelSpaceTransforms(HkaPose* pose, const std::vector<HkQsTransform>& model);
// hkaPose assignment (0x0076EE7C, inlined into the game): `dst` takes the
// skeleton and every transform of `src`.
void HkPoseCopy(HkaPose* dst, const HkaPose* src);
// hkReferencedObject::removeReference (0x007D4EA8) / addReference (0x007D48C4).
void HkRemoveReference(void* object);
void HkAddReference(void* object);

// hkaAnimationContainer: the skeletons and animations of a loaded file.
struct HkaAnimationContainer {
    uint8_t field_00[8];
    HkaSkeleton** skeletons = nullptr;   // +0x08
    int32_t numSkeletons = 0;            // +0x0C
    uint32_t field_10 = 0;
    void** animations = nullptr;         // +0x14 hkaAnimation*
    int32_t numAnimations = 0;           // +0x18
    uint32_t field_1C = 0;
    HkaAnimationBinding** bindings = nullptr;   // +0x20 m_bindings
    int32_t numBindings = 0;             // +0x24
};
// Loads a Havok resource (packfile or tagfile) from a stream
// (hkSerializeUtil::load 0x00802E08 with its error details 0x007CE648 /
// 0x007CEA58); null on failure. The caller owns a reference. PC: binary
// packfiles only (HavokPackfile.cpp).
void* HkLoadResource(HkStreamReader* stream);
// Contents of a resource (its slot 7) as a root level container (class
// from 0x007FECB8) or directly as an animation container (class from
// 0x00A39858); null when it holds no such object.
void* HkResourceRootContainer(void* resource);
HkaAnimationContainer* HkResourceAnimationContainer(void* resource);
// hkRootLevelContainer::findObjectByType (0x00802B08) for the animation
// container class (0x011F7EA4).
HkaAnimationContainer* HkRootFindAnimationContainer(void* root);
// hkaSkeletonMapper: maps the bones of skeleton A onto skeleton B. Only the
// simple (one bone to one bone) mappings are touched by the game.
struct HkaSimpleMapping {
    int16_t boneA = -1;                 // +0x00
    int16_t boneB = -1;                 // +0x02
    uint8_t pad_04[0x0C] = {};
    HkQsTransform aFromBTransform;      // +0x10
};
// hkaSkeletonMapperData::ChainMapping (0x70 bytes): a run of bones of skeleton A drives a
// run of B with another number of bones.
struct HkaChainMapping {
    int16_t startBoneA = -1;            // +0x00
    int16_t endBoneA = -1;              // +0x02
    int16_t startBoneB = -1;            // +0x04
    int16_t endBoneB = -1;              // +0x06
    HkQsTransform startAFromBTransform; // +0x10
    ape::Vec4 referenceTurn{0.0f, 0.0f, 0.0f, 1.0f};   // +0x40 from B's chain direction to A's in the reference poses
    ape::Vec4 endAFromBRotation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x50
    ape::Vec3 inverseLengthA{1.0f, 1.0f, 1.0f, 0.0f};      // +0x60 1 / length of A's reference chain
};
struct HkaSkeletonMapper {
    uint8_t referencedObject[0x10] = {};
    const HkaSkeleton* skeletonA = nullptr;     // +0x10 m_mapping.m_skeletonA
    const HkaSkeleton* skeletonB = nullptr;     // +0x14 m_mapping.m_skeletonB
    HkaSimpleMapping* simpleMappings = nullptr; // +0x18 (data)
    int32_t simpleMappingCount = 0;             // +0x1C (size)
    HkaChainMapping* chainMappings = nullptr;   // +0x24 (data)
    int32_t chainMappingCount = 0;              // +0x28 (size)
};
// hkRootLevelContainer::findObjectByType (0x00802B08) for the skeleton
// mapper class (0x011F842C).
HkaSkeletonMapper* HkRootFindSkeletonMapper(void* root);
// Destroys a pose (its four hkArrays) and returns the 0x38 bytes to the
// Havok heap of the thread's memory router.
void HkPoseDelete(HkaPose* pose);
// Model-space transform of a bone of the pose (hkaPose::getBoneModelSpace,
// 0x00A571A8: the cached matrix when its "model dirty" flag is clear, else
// rebuilt from the local transforms of the bone's chain).
void HkPoseBoneModelSpace(HkaPose* pose, int32_t bone, ape::Matrix34& out);

} // namespace anim
} // namespace sly
