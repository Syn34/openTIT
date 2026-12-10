// openTIT - inverse kinematics solvers (see AnimIk.h). New PC code standing
// in for the Havok Animation IK solvers the console calls.
#include "sly/anim/AnimIk.h"
#include "sly/anim/AnimController.h"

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
float AngleBetween(const Vec3& a, const Vec3& b)
{
    return std::atan2(Length(Cross(a, b)), Dot(a, b));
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
// Shortest rotation taking direction `from` onto direction `to`.
Vec4 QuatFromTo(const Vec3& from, const Vec3& to)
{
    const Vec3 a = Normalized(from), b = Normalized(to);
    const float d = Dot(a, b);
    if (d > 1.0f - kEpsilon)
        return kIdentityQuat;
    if (d < -1.0f + kEpsilon) {
        // Opposite: half turn about any axis perpendicular to `a`.
        Vec3 axis = Cross(a, {1.0f, 0.0f, 0.0f, 0.0f});
        if (Dot(axis, axis) < kEpsilon)
            axis = Cross(a, {0.0f, 1.0f, 0.0f, 0.0f});
        return QuatAxisAngle(Normalized(axis), 3.1415927f);
    }
    return QuatAxisAngle(Normalized(Cross(a, b)), std::acos(d));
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
// `q` scaled down to `gain` of its turn.
Vec4 QuatPartial(const Vec4& q, float gain)
{
    return gain >= 1.0f ? q : QuatSlerp(kIdentityQuat, q, std::max(gain, 0.0f));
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

// Turns bone `bone` in model space by `rotation` about its own origin; its
// descendants follow.
void RotateBoneModel(HkaPose& pose, int32_t bone, const Vec4& rotation)
{
    HkQsTransform model = PoseBoneModelQs(pose, bone);
    model.rotation = QuatNormalized(QuatMul(rotation, model.rotation));
    pose.SetBoneModelSpace(bone, model, true);
}

bool ValidBone(const HkaPose& pose, int32_t bone) { return bone >= 0 && bone < pose.BoneCount(); }

} // namespace

HkQsTransform PoseBoneModelQs(const HkaPose& pose, int32_t bone)
{
    HkQsTransform model = pose.local[size_t(bone)];
    for (int32_t parent = pose.ParentOf(bone); parent >= 0; parent = pose.ParentOf(parent))
        model = HkQsMul(pose.local[size_t(parent)], model);
    return model;
}

// -- look-at -----------------------------------------------------------------------

bool SolveLookAtIk(const LookAtIkSetup& setup, const Vec3& targetMS, float gain, HkQsTransform& boneModel,
                   const LookAtRangeLimits* limits)
{
    const Vec3 eye = TransformPoint(boneModel, setup.eyePositionLS);
    const Vec3 forward = Normalized(Rotate(boneModel.rotation, setup.forwardLS));
    Vec3 aim = Normalized(Sub(targetMS, eye));
    if (Dot(aim, aim) < kEpsilon || Dot(forward, forward) < kEpsilon)
        return false;
    bool withinLimits = true;

    // The cone around the limit axis.
    const Vec3 coneAxis = Normalized(setup.limitAxisMS);
    const float coneAngle = AngleBetween(coneAxis, aim);
    if (coneAngle > setup.limitAngle) {
        Vec3 axis = Cross(coneAxis, aim);
        if (Dot(axis, axis) < kEpsilon)
            axis = Cross(coneAxis, {0.0f, 1.0f, 0.0f, 0.0f});
        aim = Rotate(QuatAxisAngle(Normalized(axis), setup.limitAngle), coneAxis);
        withinLimits = false;
    }

    // Yaw / pitch limits in the frame of the limit axis and the up axis.
    if (limits) {
        const Vec3 up = Normalized(limits->upAxisMS);
        const Vec3 left = Normalized(Cross(up, coneAxis));
        const Vec3 front = Cross(left, up);
        float yaw = std::atan2(Dot(aim, left), Dot(aim, front));
        float pitch = std::asin(std::clamp(Dot(aim, up), -1.0f, 1.0f));
        const float yaw0 = yaw, pitch0 = pitch;
        if (limits->left > 0.0f)
            yaw = std::min(yaw, limits->left);
        if (limits->right > 0.0f)
            yaw = std::max(yaw, -limits->right);
        if (limits->up > 0.0f)
            pitch = std::min(pitch, limits->up);
        if (limits->down > 0.0f)
            pitch = std::max(pitch, -limits->down);
        if (yaw != yaw0 || pitch != pitch0) {
            const float c = std::cos(pitch);
            aim = Add(Add(Scale(front, c * std::cos(yaw)), Scale(left, c * std::sin(yaw))), Scale(up, std::sin(pitch)));
            withinLimits = false;
        }
    }

    const Vec4 turn = QuatPartial(QuatFromTo(forward, aim), gain);
    boneModel.rotation = QuatNormalized(QuatMul(turn, boneModel.rotation));
    return withinLimits;
}

// -- two joints ----------------------------------------------------------------------

bool SolveTwoJointsIk(const TwoJointsIkSetup& setup, HkaPose& pose)
{
    const int32_t first = setup.firstJoint, second = setup.secondJoint, end = setup.endBone;
    if (!ValidBone(pose, first) || !ValidBone(pose, second) || !ValidBone(pose, end))
        return false;
    auto endPoint = [&]() { return TransformPoint(PoseBoneModelQs(pose, end), setup.endBoneOffsetLS); };

    bool reachable = true;
    if (setup.enforceEndPosition) {
        const Vec3 p0 = PoseBoneModelQs(pose, first).translation;
        const HkQsTransform secondModel = PoseBoneModelQs(pose, second);
        const Vec3 p1 = secondModel.translation;
        const Vec3 p2 = endPoint();
        const float a = Length(Sub(p1, p0)), b = Length(Sub(p2, p1));
        float d = Length(Sub(setup.endTargetMS, p0));
        if (a > kEpsilon && b > kEpsilon) {
            const float dMin = std::fabs(a - b), dMax = a + b;
            if (d > dMax || d < dMin)
                reachable = false;
            d = std::clamp(d, dMin + 1e-4f, dMax - 1e-4f);

            // Knee: the interior angle the target distance asks for, within
            // the hinge limits, reached by a turn about the hinge axis.
            float cosWanted = (a * a + b * b - d * d) / (2.0f * a * b);
            cosWanted = std::clamp(cosWanted, setup.cosMaxHingeAngle, setup.cosMinHingeAngle);
            const float wanted = std::acos(std::clamp(cosWanted, -1.0f, 1.0f));
            const Vec3 toFirst = Sub(p0, p1), toEnd = Sub(p2, p1);
            const float current = AngleBetween(toFirst, toEnd);
            const Vec3 hinge = Normalized(Rotate(secondModel.rotation, setup.hingeAxisLS));
            if (Dot(hinge, hinge) > kEpsilon) {
                // A positive turn about the hinge opens the knee when the
                // hinge agrees with toFirst x toEnd.
                const float sign = Dot(Cross(toFirst, toEnd), hinge) >= 0.0f ? 1.0f : -1.0f;
                const float delta = (wanted - current) * sign * setup.secondJointGain;
                RotateBoneModel(pose, second, QuatAxisAngle(hinge, delta));
            }
        }
        // Hip: swing the whole chain onto the target.
        const Vec3 hip = PoseBoneModelQs(pose, first).translation;
        const Vec4 swing = QuatFromTo(Sub(endPoint(), hip), Sub(setup.endTargetMS, hip));
        RotateBoneModel(pose, first, QuatPartial(swing, setup.firstJointGain));
    }

    if (setup.enforceEndRotation) {
        HkQsTransform endModel = PoseBoneModelQs(pose, end);
        const Vec4 wanted =
            QuatNormalized(QuatMul(setup.endTargetRotationMS, QuatConjugate(setup.endBoneRotationOffsetLS)));
        endModel.rotation = QuatSlerp(endModel.rotation, wanted, std::clamp(setup.endJointGain, 0.0f, 1.0f));
        pose.SetBoneModelSpace(end, endModel, true);
    }
    return reachable;
}

// -- CCD -----------------------------------------------------------------------------

bool SolveCcdIk(const HkCcdIkSolver& solver, HkaPose& pose)
{
    constexpr float kReached = 1e-3f;
    for (int32_t pass = 0; pass < solver.iterations; ++pass) {
        for (const HkCcdIkSolver::Constraint& c : solver.constraints) {
            if (!ValidBone(pose, c.startBone) || !ValidBone(pose, c.endBone))
                continue;
            // From the end bone's parent up to the start bone, each joint
            // turns the end bone towards the target.
            for (int32_t joint = pose.ParentOf(c.endBone); joint >= 0; joint = pose.ParentOf(joint)) {
                const Vec3 pivot = PoseBoneModelQs(pose, joint).translation;
                const Vec3 endPos = PoseBoneModelQs(pose, c.endBone).translation;
                const Vec4 turn = QuatFromTo(Sub(endPos, pivot), Sub(c.targetMS, pivot));
                RotateBoneModel(pose, joint, QuatPartial(turn, solver.gain));
                if (joint == c.startBone)
                    break;
            }
        }
    }
    bool reached = true;
    for (const HkCcdIkSolver::Constraint& c : solver.constraints) {
        if (ValidBone(pose, c.endBone) &&
            Length(Sub(PoseBoneModelQs(pose, c.endBone).translation, c.targetMS)) > kReached)
            reached = false;
    }
    return reached;
}

// -- foot placement -------------------------------------------------------------

void SolveFootPlacementIk(const AnimFootIkSetup& setup, FootIkState& state, const FootIkInput& input,
                          FootIkOutput& output, HkaPose& pose, FootGroundRaycast raycast, void* context)
{
    output = FootIkOutput{};
    const Vec3 modelUp = Normalized(setup.modelUp);
    const Vec3 worldUp = Normalized(setup.worldUp);
    const Vec3 ankleMS = input.originalAnkleMS.translation;
    const Vec3 ankleWS = TransformPoint(input.worldFromModel, ankleMS);

    // Ground below (or a little above) the animated ankle.
    float groundHeightWS = 0.0f;
    Vec3 normalWS = worldUp;
    if (input.footPlacementOn && raycast) {
        const Vec3 from = Add(ankleWS, Scale(worldUp, setup.raycastDistanceUp));
        const Vec3 to = Sub(ankleWS, Scale(worldUp, setup.raycastDistanceDown));
        float fraction = 1.0f;
        if (raycast(from, to, context, fraction, normalWS)) {
            output.hitSomething = true;
            const Vec3 hit = Add(from, Scale(Sub(to, from), fraction));
            groundHeightWS = Dot(hit, worldUp);
            normalWS = Normalized(normalWS);
        }
    }

    // Ground height smoothing (faster up than down, as tuned by the gains).
    if (output.hitSomething) {
        if (state.hadGround) {
            const float gain = groundHeightWS > state.previousGroundHeightWS ? input.groundAscendingGain
                                                                             : input.groundDescendingGain;
            groundHeightWS = state.previousGroundHeightWS + (groundHeightWS - state.previousGroundHeightWS) * gain;
        }
        state.previousGroundHeightWS = groundHeightWS;
        state.hadGround = true;
    }
    const float wantWeight = (input.footPlacementOn && output.hitSomething) ? 1.0f : 0.0f;
    state.currentWeight += (wantWeight - state.currentWeight) * std::clamp(input.onOffGain, 0.0f, 1.0f);
    if (state.currentWeight < 1e-3f)
        return;

    // Ground in model space and how far it is from the animation's ground.
    const Vec3 groundPointWS = Add(Sub(ankleWS, Scale(worldUp, Dot(ankleWS, worldUp))), Scale(worldUp, groundHeightWS));
    const float groundHeightMS = Dot(InverseTransformPoint(input.worldFromModel, groundPointWS), modelUp);
    output.verticalError = groundHeightMS - setup.originalGroundHeight;

    // A planted foot follows the ground fully, a raised one only partly.
    const float ankleHeight = Dot(ankleMS, modelUp) - setup.originalGroundHeight;
    float planted = 1.0f;
    if (setup.footRaisedAnkleHeight > setup.footPlantedAnkleHeight)
        planted = 1.0f - std::clamp((ankleHeight - setup.footPlantedAnkleHeight) /
                                        (setup.footRaisedAnkleHeight - setup.footPlantedAnkleHeight),
                                    0.0f, 1.0f);
    const float follow = planted * input.footPlantedGain + (1.0f - planted) * input.footRaisedGain;
    float targetHeight = Dot(ankleMS, modelUp) + output.verticalError * follow;
    if (setup.maxAnkleHeight > setup.minAnkleHeight)
        targetHeight = std::clamp(targetHeight, setup.minAnkleHeight, setup.maxAnkleHeight);
    const float shift = (targetHeight - Dot(ankleMS, modelUp)) * state.currentWeight;

    TwoJointsIkSetup leg;
    leg.firstJoint = setup.hip;
    leg.secondJoint = setup.knee;
    leg.endBone = setup.ankle;
    leg.hingeAxisLS = setup.kneeAxis;
    leg.cosMaxHingeAngle = setup.cosMaxKneeAngle;
    leg.cosMinHingeAngle = setup.cosMinKneeAngle;
    leg.endTargetMS = Add(ankleMS, Scale(modelUp, shift));
    SolveTwoJointsIk(leg, pose);

    // Planted feet lie on the slope: the ankle keeps its animated model
    // rotation, tilted from the model's up onto the ground normal.
    if (output.hitSomething && ValidBone(pose, setup.ankle)) {
        const Vec3 normalMS =
            Normalized(Rotate(QuatConjugate(input.worldFromModel.rotation), normalWS));
        const Vec4 tilt = QuatPartial(QuatFromTo(modelUp, normalMS), planted * state.currentWeight);
        HkQsTransform ankle = PoseBoneModelQs(pose, setup.ankle);
        ankle.rotation = QuatNormalized(QuatMul(tilt, input.originalAnkleMS.rotation));
        pose.SetBoneModelSpace(setup.ankle, ankle, true);
    }
}

} // namespace anim
} // namespace sly
