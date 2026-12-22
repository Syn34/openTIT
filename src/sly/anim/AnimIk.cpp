// openTIT - inverse kinematics solvers (see AnimIk.h). New PC code standing
// in for the Havok Animation IK solvers the console calls.
#include "sly/anim/AnimIk.h"
#include "sly/anim/AnimController.h"

#include "middleware/havok/hkMath.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace anim {

namespace {

using ape::Vec3;
using ape::Vec4;

constexpr float kEpsilon = 1e-6f;

Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z, 0.0f}; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
Vec3 Scale(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s, 0.0f}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
float Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }
Vec3 Normalized(const Vec3& a)
{
    const float len = Length(a);
    return len > kEpsilon ? Scale(a, 1.0f / len) : Vec3{0.0f, 0.0f, 0.0f, 0.0f};
}
const Vec4 kIdentityQuat{0.0f, 0.0f, 0.0f, 1.0f};

Vec4 QuatMul(const Vec4& a, const Vec4& b)
{
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
Vec4 QuatConjugate(const Vec4& q) { return {-q.x, -q.y, -q.z, q.w}; }
Vec4 QuatNormalized(const Vec4& q)
{
    const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (len <= kEpsilon)
        return kIdentityQuat;
    return {q.x / len, q.y / len, q.z / len, q.w / len};
}
Vec4 QuatAxisAngle(const Vec3& unitAxis, float angle)
{
    const float s = std::sin(angle * 0.5f);
    return {unitAxis.x * s, unitAxis.y * s, unitAxis.z * s, std::cos(angle * 0.5f)};
}
Vec3 Rotate(const Vec4& q, const Vec3& v)
{
    const Vec4 r = QuatMul(QuatMul(q, {v.x, v.y, v.z, 0.0f}), QuatConjugate(q));
    return {r.x, r.y, r.z, 0.0f};
}
// The turn taking unit direction `from` towards unit direction `to` by `gain` (0..1) of the
// way (the cosine is interpolated, not the angle). Directions closer than `threshold`
// need no turn; opposite ones get a half turn about some perpendicular axis.
Vec4 PartialTurn(const Vec3& from, const Vec3& to, float gain, float threshold = 0.999999f)
{
    const float cosine = Dot(from, to);
    const float cosHalfSquared = 0.5f * (2.0f - gain + gain * cosine);
    if (cosHalfSquared <= 0.0f || cosine < -threshold) {
        const hk::Vector4 axis = hk::calculatePerpendicularNormalizedVector(hk::Vector4{from.x, from.y, from.z, 0.0f});
        return {axis.x, axis.y, axis.z, 0.0f};
    }
    if (cosine >= threshold)
        return kIdentityQuat;
    const float cosHalf = std::sqrt(cosHalfSquared);
    const Vec3 v = Scale(Cross(from, to), 0.5f * gain / cosHalf);
    return QuatNormalized({v.x, v.y, v.z, cosHalf});
}
// Spherical interpolation, the shortest way.
Vec4 QuatSlerp(const Vec4& a, Vec4 b, float t)
{
    float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < 0.0f) {
        b = {-b.x, -b.y, -b.z, -b.w};
        d = -d;
    }
    if (d > 0.9995f) {
        return QuatNormalized({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                               a.w + (b.w - a.w) * t});
    }
    const float theta = std::acos(d);
    const float s = std::sin(theta);
    const float wa = std::sin((1.0f - t) * theta) / s, wb = std::sin(t * theta) / s;
    return {a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb};
}
Vec3 TransformPoint(const HkQsTransform& t, const Vec3& p)
{
    const Vec3 scaled{p.x * t.scale.x, p.y * t.scale.y, p.z * t.scale.z, 0.0f};
    return Add(t.translation, Rotate(t.rotation, scaled));
}
Vec3 InverseTransformPoint(const HkQsTransform& t, const Vec3& p)
{
    const Vec3 local = Rotate(QuatConjugate(t.rotation), Sub(p, t.translation));
    auto inv = [](float v) { return std::fabs(v) > kEpsilon ? 1.0f / v : 0.0f; };
    return {local.x * inv(t.scale.x), local.y * inv(t.scale.y), local.z * inv(t.scale.z), 0.0f};
}

Vec4 QuatLerpNormalized(const Vec4& a, const Vec4& b, float t)
{
    return QuatNormalized({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t});
}

// Turns bone `bone` in model space by `rotation` about its own origin; its
// descendants follow.
void RotateBoneModel(HkaPose& pose, int32_t bone, const Vec4& rotation)
{
    HkQsTransform model = PoseBoneModelQs(pose, bone);
    model.rotation = QuatNormalized(QuatMul(rotation, model.rotation));
    SetPoseBoneModel(pose, bone, model, true);
}

bool ValidBone(const HkaPose& pose, int32_t bone) { return bone >= 0 && bone < pose.BoneCount(); }

} // namespace

// -- pose access ---------------------------------------------------------------------

// The port's pose keeps the local transforms up to date at all times and derives model
// space on demand, so nothing ever has to be synchronised before reading either.

// @func 0x00A57EA0 hkaPose::accessBoneModelSpace
void SetPoseBoneModel(HkaPose& pose, int32_t bone, const HkQsTransform& model, bool propagate)
{
    pose.SetBoneModelSpace(bone, model, propagate);
}

// @func 0x00A57508 hkaPose::getSyncedPoseModelSpace
const std::vector<HkQsTransform>& SyncedPoseModelSpace(const HkaPose& pose, std::vector<HkQsTransform>& scratch)
{
    HkPoseModelSpaceTransforms(&pose, scratch);
    return scratch;
}

// @func 0x00A57770 hkaPose::syncLocalSpace
// @func 0x00A58D28 hkaPose::getSyncedPoseLocalSpace
const std::vector<HkQsTransform>& SyncedPoseLocalSpace(const HkaPose& pose) { return pose.local; }

HkQsTransform PoseBoneModelQs(const HkaPose& pose, int32_t bone)
{
    HkQsTransform model = pose.local[size_t(bone)];
    for (int32_t parent = pose.ParentOf(bone); parent >= 0; parent = pose.ParentOf(parent))
        model = HkQsMul(pose.local[size_t(parent)], model);
    return model;
}

Vec4 ShortestTurn(const Vec3& from, const Vec3& to) { return PartialTurn(from, to, 1.0f, 0.99999f); }

// @func 0x00A59590 hkaSkeletonUtils::getBonesBetween
bool BonesBetween(const HkaSkeleton& skeleton, int16_t startBone, int16_t endBone, std::vector<int16_t>& bones)
{
    bones.clear();
    int16_t bone = endBone;
    while (bone > 0 && bone != startBone) {
        bones.push_back(bone);
        bone = skeleton.parentIndices[bone];
    }
    if (bone < 0) {
        bones.clear();
        return false;
    }
    bones.push_back(startBone);
    std::reverse(bones.begin(), bones.end());
    return true;
}

// -- look-at -----------------------------------------------------------------------

// NOTE: the turn is found from its sine alone, so targets more than a right angle away
// from the current forward are not fully reached in one step; the limits keep the aim in
// front in practice.
// @func 0x00A3EB58 hkaLookAtIkSolver::solve
bool SolveLookAtIk(const LookAtIkSetup& setup, const Vec3& targetMS, float gain, HkQsTransform& boneModel,
                   const LookAtRangeLimits* limits)
{
    constexpr float kMinLength = 1e-4f;
    constexpr float kMinSine = 1e-6f;
    constexpr float kUnchanged = 1e-3f;
    bool withinLimits = true;

    // Aim from the bone itself; the eye's offset is dealt with at the end.
    const Vec3 toTarget = Sub(targetMS, boneModel.translation);
    const float distance = Length(toTarget);
    Vec3 aim = distance > 0.0f ? Scale(toTarget, 1.0f / distance) : Vec3{};

    // The cone (with range limits, the smallest one that holds them all).
    const float coneAngle = limits ? std::max({std::fabs(limits->up), std::fabs(limits->down), std::fabs(limits->left),
                                               std::fabs(limits->right)})
                                   : setup.limitAngle;
    if (Dot(aim, setup.limitAxisMS) < std::cos(coneAngle)) {
        aim = Rotate(QuatAxisAngle(Normalized(Cross(setup.limitAxisMS, aim)), coneAngle), setup.limitAxisMS);
        withinLimits = false;
    }

    if (limits) {
        const Vec3& front = setup.limitAxisMS;
        const Vec3& up = limits->upAxisMS;
        const Vec3 left = Cross(up, front);
        const Vec3 local{Dot(aim, front), Dot(aim, left), Dot(aim, up), 0.0f};
        float length = Length(local);
        float azimuth = 0.0f, elevation = 0.0f;
        if (length >= kMinLength) {
            elevation = std::asin(std::clamp(local.z / length, -1.0f, 1.0f));
            azimuth = std::atan2(local.y, local.x);
        } else {
            length = 0.0f;
        }
        azimuth = std::max(std::min(azimuth, limits->left), limits->right);
        elevation = std::max(std::min(elevation, limits->up), limits->down);
        const float flat = length * std::cos(elevation);
        const Vec3 limited = Add(Add(Scale(front, flat * std::cos(azimuth)), Scale(left, flat * std::sin(azimuth))),
                                 Scale(up, length * std::sin(elevation)));
        const Vec3 moved = Sub(limited, aim);
        if (std::fabs(moved.x) > kUnchanged || std::fabs(moved.y) > kUnchanged || std::fabs(moved.z) > kUnchanged)
            withinLimits = false;
        aim = limited;
    }

    const Vec3 forward = Rotate(boneModel.rotation, setup.forwardLS);
    const Vec3 axis = Cross(forward, aim);
    const float sine = Length(axis);
    Vec4 turn = kIdentityQuat;
    if (sine >= kMinSine)
        turn = QuatAxisAngle(Scale(axis, 1.0f / sine), std::asin(std::min(sine, 1.0f)) * gain);

    // An eye beside the bone's forward line looks past the target; tilt back by the angle
    // the offset subtends at the target's distance.
    if (Length(setup.eyePositionLS) > 0.0f) {
        const Vec3 side = Normalized(Cross(setup.forwardLS, setup.eyePositionLS));
        const Vec3 across = Normalized(Cross(side, setup.forwardLS));
        const float offset = Dot(setup.eyePositionLS, across);
        float tilt = 0.0f;
        if (offset != 0.0f && distance > 0.0f)
            tilt = -std::asin(std::clamp(std::fabs(offset) / distance, 0.0f, 1.0f));
        const Vec3 eye = Rotate(boneModel.rotation, setup.eyePositionLS);
        turn = QuatMul(turn, QuatAxisAngle(Normalized(Cross(forward, eye)), tilt));
    }
    boneModel.rotation = QuatMul(turn, boneModel.rotation);
    return withinLimits;
}

// -- two joints ----------------------------------------------------------------------

// @func 0x00A3FD00 hkaTwoJointsIkSolver::solve
bool SolveTwoJointsIk(const TwoJointsIkSetup& setup, HkaPose& pose)
{
    const int32_t first = setup.firstJoint, second = setup.secondJoint, end = setup.endBone;
    if (!setup.enforceEndPosition && !setup.enforceEndRotation)
        return true;
    if (!ValidBone(pose, first) || !ValidBone(pose, second) || !ValidBone(pose, end))
        return false;

    // Where the twist bones sit relative to their joints.
    const auto relativeToJoint = [&](int32_t joint, int32_t twist) {
        return twist >= 0 ? HkQsMulInverseMul(PoseBoneModelQs(pose, joint), PoseBoneModelQs(pose, twist)) : HkQsTransform{};
    };
    const HkQsTransform firstTwist = relativeToJoint(first, setup.firstJointTwist);
    const HkQsTransform secondTwist = relativeToJoint(second, setup.secondJointTwist);

    if (setup.enforceEndPosition) {
        // With a target rotation the end bone's own place follows from it; otherwise the
        // offset point goes along with the end bone as it is.
        Vec3 target = setup.endTargetMS;
        if (setup.enforceEndRotation) {
            const Vec3 offset = Rotate(QuatConjugate(setup.endBoneRotationOffsetLS), setup.endBoneOffsetLS);
            target = Sub(target, Rotate(setup.endTargetRotationMS, offset));
        }
        const auto endPoint = [&]() {
            const HkQsTransform model = PoseBoneModelQs(pose, end);
            return setup.enforceEndRotation ? model.translation : TransformPoint(model, setup.endBoneOffsetLS);
        };

        // The hinge: the interior angle that puts the end at the target's distance. Only
        // the parts of the two bones across the hinge axis change that distance.
        const Vec3 hip = PoseBoneModelQs(pose, first).translation;
        const HkQsTransform knee = PoseBoneModelQs(pose, second);
        const Vec3 hinge = Rotate(QuatNormalized(knee.rotation), setup.hingeAxisLS);
        const Vec3 toTarget = Sub(target, hip);
        const Vec3 upper = Sub(knee.translation, hip), lower = Sub(endPoint(), knee.translation);
        const float upperAlong = Dot(hinge, upper), lowerAlong = Dot(hinge, lower);
        const Vec3 upperAcross = Sub(upper, Scale(hinge, upperAlong));
        const Vec3 lowerAcross = Sub(lower, Scale(hinge, lowerAlong));
        const float along = upperAlong - lowerAlong;
        const float upperLength = Length(upperAcross), lowerLength = Length(lowerAcross);
        float cosWanted = (Dot(upperAcross, upperAcross) + Dot(lowerAcross, lowerAcross) + along * along
                           - Dot(toTarget, toTarget)) / (2.0f * upperLength * lowerLength);
        cosWanted = std::max(std::min(cosWanted, setup.cosMinHingeAngle), setup.cosMaxHingeAngle);
        const float wanted = std::acos(std::clamp(cosWanted, -1.0f, 1.0f));
        const float current = std::acos(std::clamp(-Dot(Normalized(upperAcross), Normalized(lowerAcross)), -1.0f, 1.0f));
        RotateBoneModel(pose, second, QuatAxisAngle(hinge, (wanted - current) * setup.secondJointGain));

        // The first joint swings the whole chain onto the target.
        const Vec3 fromDirection = Normalized(Sub(endPoint(), hip));
        RotateBoneModel(pose, first, PartialTurn(fromDirection, Normalized(toTarget), setup.firstJointGain));
    }

    if (setup.enforceEndRotation) {
        HkQsTransform endModel = PoseBoneModelQs(pose, end);
        const Vec4 wanted = QuatMul(setup.endTargetRotationMS, QuatConjugate(setup.endBoneRotationOffsetLS));
        endModel.rotation = QuatSlerp(endModel.rotation, wanted, setup.endJointGain);
        SetPoseBoneModel(pose, end, endModel, true);
    }

    if (setup.firstJointTwist >= 0)
        SetPoseBoneModel(pose, setup.firstJointTwist, HkQsMul(PoseBoneModelQs(pose, first), firstTwist), true);
    if (setup.secondJointTwist >= 0)
        SetPoseBoneModel(pose, setup.secondJointTwist, HkQsMul(PoseBoneModelQs(pose, second), secondTwist), true);
    return true;
}

// -- CCD -----------------------------------------------------------------------------

// @func 0x00A3CBE8 hkaCcdIkSolver::solve
bool SolveCcdIk(const HkCcdIkSolver& solver, HkaPose& pose)
{
    bool allChainsFound = true;
    std::vector<int16_t> chain;
    for (const HkCcdIkSolver::Constraint& c : solver.constraints) {
        if (!pose.skeleton || !ValidBone(pose, c.endBone)
            || !BonesBetween(*pose.skeleton, c.startBone, c.endBone, chain)) {
            allChainsFound = false;
            continue;
        }
        for (int32_t pass = 0; pass < solver.iterations; ++pass) {
            // From the joint above the end bone up to the start bone.
            for (int32_t i = int32_t(chain.size()) - 2; i >= 0; --i) {
                const int32_t joint = chain[size_t(i)];
                const Vec3 pivot = PoseBoneModelQs(pose, joint).translation;
                const Vec3 toEnd = Normalized(Sub(PoseBoneModelQs(pose, c.endBone).translation, pivot));
                const Vec3 toTarget = Normalized(Sub(c.targetMS, pivot));
                RotateBoneModel(pose, joint, PartialTurn(toEnd, toTarget, solver.gain));
            }
        }
    }
    return allChainsFound;
}

// -- foot placement -------------------------------------------------------------

namespace {

// One ground probe: the ray's fraction and the ground normal of the closer usable hit.
struct GroundHit {
    bool found = false;
    float fraction = 0.0f;
    Vec3 normal{};
};

// Probes straight down through the ankle and through the toe. The toe's ground is carried
// over to the ankle's ray along its own plane; the higher of the two wins.
GroundHit ProbeGround(const AnimFootIkSetup& setup, const Vec3& ankleWS, const Vec3& toeWS, FootGroundRaycast raycast,
                      void* context)
{
    constexpr float kSamePlace = 1e-3f;
    const Vec3 above = Scale(setup.worldUp, setup.raycastDistanceUp);
    const Vec3 below = Scale(setup.worldUp, -setup.raycastDistanceDown);
    GroundHit hit;
    if (!raycast)
        return hit;
    hit.found = raycast(Add(ankleWS, above), Add(ankleWS, below), context, hit.fraction, hit.normal);

    const Vec3 apart = Sub(toeWS, ankleWS);
    if (std::fabs(apart.x) <= kSamePlace && std::fabs(apart.y) <= kSamePlace && std::fabs(apart.z) <= kSamePlace)
        return hit;
    float toeFraction = 0.0f;
    Vec3 toeNormal{};
    const Vec3 toeFrom = Add(toeWS, above), toeTo = Add(toeWS, below);
    if (!raycast(toeFrom, toeTo, context, toeFraction, toeNormal))
        return hit;
    const float slope = Dot(toeNormal, setup.worldUp);
    if (slope <= 0.0f)
        return hit;
    const Vec3 toeGround = Add(toeFrom, Scale(Sub(toeTo, toeFrom), toeFraction));
    const float range = setup.raycastDistanceUp + setup.raycastDistanceDown;
    const float fraction = Dot(toeNormal, Sub(Add(ankleWS, above), toeGround)) / (range * slope);
    if (!hit.found || fraction < hit.fraction)
        hit = GroundHit{true, fraction, toeNormal};
    return hit;
}

} // namespace

// @func 0x00A3D6B8 hkaFootPlacementIkSolver::doFootPlacement
void SolveFootPlacementIk(const AnimFootIkSetup& setup, FootIkState& state, const FootIkInput& input,
                          FootIkOutput& output, HkaPose& pose, FootGroundRaycast raycast, void* context)
{
    constexpr float kMinWeight = 0.01f;
    const Vec3& up = setup.worldUp;
    const HkQsTransform& worldFromModel = input.worldFromModel;
    if (Dot(state.previousGroundNormalWS, state.previousGroundNormalWS) == 0.0f)
        state.previousGroundNormalWS = up;

    const Vec3 upMS = Rotate(QuatConjugate(worldFromModel.rotation), up);
    const float ankleHeightMS = Dot(input.originalAnkleMS.translation, setup.modelUp);
    const HkQsTransform ankleMS = PoseBoneModelQs(pose, setup.ankle);
    Vec3 anklePositionMS = ankleMS.translation;
    Vec3 ankleWS = TransformPoint(worldFromModel, anklePositionMS);
    const auto toeWS = [&]() {
        const HkQsTransform foot{anklePositionMS, ankleMS.rotation, ankleMS.scale};
        return TransformPoint(worldFromModel, TransformPoint(foot, setup.footEnd));
    };

    // Without usable ground the foot keeps last frame's shift while the weight fades out.
    bool placed = false;
    Vec3 normalWS = state.previousGroundNormalWS;
    Vec3 targetMS{};
    float groundHeightWS = 0.0f;
    const auto keepLastPlacement = [&]() {
        placed = false;
        normalWS = state.previousGroundNormalWS;
        targetMS = Add(anklePositionMS, Scale(upMS, state.previousVerticalShift));
        groundHeightWS = Dot(up, ankleWS) + state.previousVerticalShift - ankleHeightMS;
        output.verticalError = 0.0f;
    };

    GroundHit ground;
    const bool wasLocked = state.footLocked;
    if (input.footPlacementOn) {
        // A planted foot stays where it touched down.
        if (setup.useFootLocking) {
            state.footLocked = ankleHeightMS < setup.footPlantedAnkleHeight;
            if (state.footLocked && !wasLocked) {
                state.lockedAnkleWS = ankleWS;
                state.lockedToeWS = toeWS();
            } else if (state.footLocked) {
                ankleWS = state.lockedAnkleWS;
                anklePositionMS = InverseTransformPoint(worldFromModel, ankleWS);
            }
        }
        const bool locked = setup.useFootLocking && state.footLocked;
        ground = ProbeGround(setup, ankleWS, locked ? state.lockedToeWS : toeWS(), raycast, context);
    }

    if (!ground.found) {
        state.footLocked = false;
        keepLastPlacement();
    } else {
        placed = true;
        normalWS = ground.normal;
        const float range = setup.raycastDistanceUp + setup.raycastDistanceDown;
        const Vec3 groundPoint = Add(ankleWS, Scale(up, setup.raycastDistanceUp - ground.fraction * range));
        if (state.footLocked) {
            state.lockedAnkleWS = groundPoint;
            ankleWS = groundPoint;
            anklePositionMS = InverseTransformPoint(worldFromModel, groundPoint);
            state.lockedToeWS = toeWS();
        }
        groundHeightWS = Dot(up, groundPoint);
        output.verticalError = groundHeightWS - (Dot(up, worldFromModel.translation) + setup.originalGroundHeight);

        // The ground height is smoothed, faster for a planted foot than for a raised one.
        const float planted =
            std::clamp(1.0f - (ankleHeightMS - setup.footPlantedAnkleHeight)
                                  / (setup.footRaisedAnkleHeight - setup.footPlantedAnkleHeight),
                       0.0f, 1.0f);
        Vec3 ankleTarget = Sub(groundPoint, Scale(up, groundHeightWS));
        if (state.currentWeight != 0.0f) {
            const float previous = state.previousGroundHeightWS;
            const float gain = (groundHeightWS >= previous ? input.groundAscendingGain : input.groundDescendingGain)
                               * (planted * input.footPlantedGain + (1.0f - planted) * input.footRaisedGain);
            groundHeightWS = previous + (groundHeightWS - previous) * gain;
        }

        // A foot that was just released drifts back from where it was locked.
        if (setup.useFootLocking) {
            if (state.footLocked) {
                state.unlockingOffset = {};
            } else {
                if (wasLocked) {
                    const Vec3 offset = Sub(state.lockedAnkleWS, ankleTarget);
                    state.unlockingOffset = Sub(offset, Scale(up, Dot(offset, up)));
                }
                ankleTarget = Add(ankleTarget, state.unlockingOffset);
                state.unlockingOffset = Scale(state.unlockingOffset, 1.0f - input.footUnlockGain);
            }
        }

        targetMS = Add(InverseTransformPoint(worldFromModel, Add(ankleTarget, Scale(up, groundHeightWS))),
                       Scale(upMS, ankleHeightMS - setup.originalGroundHeight));
        const float targetHeight = Dot(setup.modelUp, targetMS);
        if (targetHeight > setup.maxAnkleHeight)
            targetMS = Add(targetMS, Scale(setup.modelUp, setup.maxAnkleHeight - targetHeight));
        if (targetHeight < setup.minAnkleHeight)   // the ground is too far below
            keepLastPlacement();
        state.previousVerticalShift = Dot(setup.modelUp, Sub(targetMS, anklePositionMS));
    }
    output.hitSomething = placed;

    state.currentWeight += ((placed ? 1.0f : 0.0f) - state.currentWeight) * input.onOffGain;
    if (state.currentWeight < kMinWeight)
        state.currentWeight = 0.0f;
    if (state.currentWeight > 0.0f) {
        TwoJointsIkSetup leg;
        leg.firstJoint = setup.hip;
        leg.secondJoint = setup.knee;
        leg.endBone = setup.ankle;
        leg.hingeAxisLS = setup.kneeAxis;
        leg.cosMaxHingeAngle = setup.cosMaxKneeAngle;
        leg.cosMinHingeAngle = setup.cosMinKneeAngle;
        leg.firstJointGain = leg.secondJointGain = leg.endJointGain = state.currentWeight;
        leg.endTargetMS = targetMS;
        SolveTwoJointsIk(leg, pose);

        // The foot lies on the slope: its animated rotation, tilted from up to the normal.
        const Vec3 normalMS = Rotate(QuatConjugate(worldFromModel.rotation), normalWS);
        const Vec4& animated = input.originalAnkleMS.rotation;
        const Vec4 tilted = QuatMul(ShortestTurn(upMS, normalMS), animated);
        HkQsTransform ankle = PoseBoneModelQs(pose, setup.ankle);
        ankle.rotation = QuatLerpNormalized(animated, tilted, state.currentWeight);
        SetPoseBoneModel(pose, setup.ankle, ankle, true);
    } else {
        output.verticalError = 0.0f;
    }

    state.previousGroundHeightWS = groundHeightWS;
    state.previousGroundNormalWS = normalWS;
    output.groundNormalWS = normalWS;
}

} // namespace anim
} // namespace sly
