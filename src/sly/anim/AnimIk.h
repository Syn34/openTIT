// openTIT - inverse kinematics solvers of the animation controller.
//
// On the console AnimController::BuildPose hands its IK stages to the Havok
// Animation solvers (hkaLookAtIkSolver 0x00A3EB58, hkaTwoJointsIkSolver
// 0x00A3FD00, hkaFootPlacementIkSolver 0x00A3D6B8, hkaCcdIkSolver
// 0x00A3CBC0 / 0x00A3CBE8). Havok is middleware and is not ported; these are
// new solvers that serve the same purpose against the port's HkaPose (local
// transforms with a model-space cache). The setup structures mirror the
// blocks the game fills in (see AnimController.h).
#pragma once

#include "sly/anim/AnimHavok.h"

namespace sly {
namespace anim {

struct AnimFootIkSetup;

// Model-space transform of a bone (the chain of local transforms above it).
HkQsTransform PoseBoneModelQs(const HkaPose& pose, int32_t bone);
// Puts a bone at `model` in model space. Its descendants follow with `propagate`, else
// they stay where they are.
void SetPoseBoneModel(HkaPose& pose, int32_t bone, const HkQsTransform& model, bool propagate);
// The smallest turn taking unit direction `from` onto unit direction `to`.
ape::Vec4 ShortestTurn(const ape::Vec3& from, const ape::Vec3& to);
// Every bone's model transform (computed into `scratch`) / local transform.
const std::vector<HkQsTransform>& SyncedPoseModelSpace(const HkaPose& pose, std::vector<HkQsTransform>& scratch);
const std::vector<HkQsTransform>& SyncedPoseLocalSpace(const HkaPose& pose);
// The bones from `startBone` down to its descendant `endBone`, both included; false when
// `endBone` has no chain to the root.
bool BonesBetween(const HkaSkeleton& skeleton, int16_t startBone, int16_t endBone, std::vector<int16_t>& bones);

// -- look-at -----------------------------------------------------------------------
struct LookAtIkSetup {
    ape::Vec3 forwardLS{0.0f, 0.0f, 1.0f, 0.0f};   // the bone's forward, in its own frame
    ape::Vec3 eyePositionLS{};                      // eye point, in the bone's frame
    ape::Vec3 limitAxisMS{0.0f, 0.0f, 1.0f, 0.0f}; // centre of the limit cone (model space)
    float limitAngle = 3.1415927f;                  // half angle of the cone (radians)
};
// Range of the aim around the limit axis, in radians: the elevation lies in [down, up] and
// the azimuth in [right, left], so down and right are normally negative.
struct LookAtRangeLimits {
    float up = 0.0f, down = 0.0f, left = 0.0f, right = 0.0f;
    ape::Vec3 upAxisMS{0.0f, 1.0f, 0.0f, 0.0f};
};
// Turns `boneModel` (in/out, model space) so that the line of sight through the eye point,
// along the forward axis, passes through `targetMS` - by `gain` (0..1) of the turn. The
// aim is kept within the cone, or within the range limits when given. True when the target
// was within the limits.
bool SolveLookAtIk(const LookAtIkSetup& setup, const ape::Vec3& targetMS, float gain, HkQsTransform& boneModel,
                   const LookAtRangeLimits* limits);

// -- two joints ----------------------------------------------------------------------
// Same layout as the 0xE0-byte <JointTwoSolver> record from +0x10.
struct TwoJointsIkSetup {
    int16_t firstJoint = -1, secondJoint = -1, endBone = -1;
    int16_t firstJointTwist = -1, secondJointTwist = -1;   // twist bones that keep their place on the joints
    ape::Vec3 hingeAxisLS{};                  // knee hinge, in the second joint's frame
    float cosMaxHingeAngle = -1.0f;           // interior angle limits (cosines)
    float cosMinHingeAngle = 1.0f;
    float firstJointGain = 1.0f, secondJointGain = 1.0f, endJointGain = 1.0f;
    ape::Vec3 endTargetMS{};
    ape::Vec4 endTargetRotationMS{0.0f, 0.0f, 0.0f, 1.0f};
    ape::Vec3 endBoneOffsetLS{};
    ape::Vec4 endBoneRotationOffsetLS{0.0f, 0.0f, 0.0f, 1.0f};
    bool enforceEndPosition = true;
    bool enforceEndRotation = false;
};
// Bends the chain so that the end bone (plus its offset) comes as close to the target as
// the hinge limits allow, and points it at the target. Always true (as on the console).
bool SolveTwoJointsIk(const TwoJointsIkSetup& setup, HkaPose& pose);

// -- CCD -----------------------------------------------------------------------------
// Cyclic coordinate descent, one constraint after the other; true when every constraint
// names a proper bone chain.
bool SolveCcdIk(const HkCcdIkSolver& solver, HkaPose& pose);

// -- foot placement -------------------------------------------------------------
// The input block of a foot chain (the 0x140-byte record from +0xA0).
struct FootIkInput {
    // The library defaults: foot placement on, eased in and out at 0.2 per
    // step, every other gain 1 (no smoothing), no raycast interface, no foot
    // locking.
    // @func 0x00A3D484 hkaFootPlacementIkSolver::Input::Input
    FootIkInput() = default;

    HkQsTransform originalAnkleMS;   // +0xA0 the animated ankle
    HkQsTransform worldFromModel;    // +0xD0
    bool footPlacementOn = true;     // +0x100
    const void* raycastInterface = nullptr;   // +0x104
    float onOffGain = 0.2f;          // +0x108
    float groundAscendingGain = 1.0f;    // +0x10C
    float groundDescendingGain = 1.0f;   // +0x110
    float footPlantedGain = 1.0f;    // +0x114
    float footRaisedGain = 1.0f;     // +0x118
    float footUnlockGain = 1.0f;     // +0x11C
    const void* collisionFilterInfo = nullptr; // +0x120 (zeroed; use not recovered)
    bool useFootLocking = false;     // +0x124
};
struct FootIkOutput {
    ape::Vec3 groundNormalWS{};
    float verticalError = 0.0f;   // ground height under the ankle minus the animation's
    bool hitSomething = false;
};
// What a foot solver keeps between frames.
struct FootIkState {
    float currentWeight = 0.0f;              // +0x90
    float previousGroundHeightWS = 0.0f;     // +0x94
    ape::Vec3 previousGroundNormalWS{};      // +0xA0 zero until the first frame (the setup's up then)
    float previousVerticalShift = 0.0f;      // +0xB0 how far the ankle was last moved
    bool footLocked = false;                 // +0xB4
    ape::Vec3 lockedAnkleWS{};               // +0xC0
    ape::Vec3 lockedToeWS{};                 // +0xD0
    ape::Vec3 unlockingOffset{};             // +0xE0 fades out after a lock is released
};
// Ground probe: the ray [fromWS, toWS]; on a hit, the fraction along it and
// the surface normal.
using FootGroundRaycast = bool (*)(const ape::Vec3& fromWS, const ape::Vec3& toWS, void* context, float& fraction,
                                   ape::Vec3& normalWS);
void SolveFootPlacementIk(const AnimFootIkSetup& setup, FootIkState& state, const FootIkInput& input,
                          FootIkOutput& output, HkaPose& pose, FootGroundRaycast raycast, void* context);

} // namespace anim
} // namespace sly
