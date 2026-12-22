// Bodies as hkpMotion; see hkBodyMotion.h.
#include "middleware/havok/hkBodyMotion.h"

#include <algorithm>
#include <cstring>

#include "middleware/havok/hkSweptTransformUtil.h"
#include "sly/physics/PhysicsWorld.h"

namespace hk {

namespace {

// hkHalf: the upper half of a float.
std::uint16_t halfFromFloat(float value)
{
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return std::uint16_t(bits >> 16);
}

Vector4 toHk(const Motion::Vec4& v) { return {v.x, v.y, v.z, v.w}; }
Motion::Vec4 fromHk(const Vector4& v) { return {v.x, v.y, v.z, v.w}; }

// The motion's own state (hkMotion.h) as the one of hkSweptTransformUtil.h, and back.
MotionState stateOf(const Motion& motion)
{
    const auto& from = motion.m_motionState;
    MotionState state;
    for (int i = 0; i < 3; ++i)
        state.transform.rotation.col[i] = toHk(from.rotation[i]);
    state.transform.translation = toHk(from.translation_30);
    state.sweptTransform.centerOfMass0 = toHk(from.centerOfMass0_40);
    state.sweptTransform.centerOfMass1 = toHk(from.centerOfMass1_50);
    state.sweptTransform.rotation0.vec = toHk(from.rotation0_60);
    state.sweptTransform.rotation1.vec = toHk(from.rotation1_70);
    state.sweptTransform.centerOfMassLocal = toHk(from.centerOfMassLocal_80);
    state.deltaAngle = toHk(from.deltaAngle_90);
    state.objectRadius = motion.m_objectRadius;
    return state;
}

void setState(Motion& motion, const MotionState& state)
{
    auto& to = motion.m_motionState;
    for (int i = 0; i < 3; ++i)
        to.rotation[i] = fromHk(state.transform.rotation.col[i]);
    to.translation_30 = fromHk(state.transform.translation);
    to.centerOfMass0_40 = fromHk(state.sweptTransform.centerOfMass0);
    to.centerOfMass1_50 = fromHk(state.sweptTransform.centerOfMass1);
    to.rotation0_60 = fromHk(state.sweptTransform.rotation0.vec);
    to.rotation1_70 = fromHk(state.sweptTransform.rotation1.vec);
    to.deltaAngle_90 = fromHk(state.deltaAngle);
}

} // namespace

Motion motionOf(const sly::physics::Body& body)
{
    const float radius = std::max(body.GetShape().BoundingRadius(), 0.1f);
    const float inertia = 0.4f * body.Mass() * radius * radius;
    const auto type = body.IsStatic()      ? Motion::MotionFixed
                      : body.IsKeyframed() ? Motion::MotionKeyframed
                                           : Motion::MotionSphereInertia;
    const ape::Vec3 com = body.LocalCenterOfMass();
    const Motion::Vec4 centerOfMass{com.x, com.y, com.z, 0.0f};
    Motion motion = createRigidMotion(type, {}, {0.0f, 0.0f, 0.0f, 1.0f}, body.Mass(), {inertia, inertia, inertia, 0.0f},
                                      centerOfMass, body.MaxLinearVelocity(), body.MaxAngularVelocity());
    motion.setCenterOfMassInLocal(centerOfMass);
    const ape::Matrix34& frame = body.Transform();
    const Motion::Vec4 transform[4] = {{frame.xAxis.x, frame.xAxis.y, frame.xAxis.z, 0.0f},
                                       {frame.yAxis.x, frame.yAxis.y, frame.yAxis.z, 0.0f},
                                       {frame.zAxis.x, frame.zAxis.y, frame.zAxis.z, 0.0f},
                                       {frame.translation.x, frame.translation.y, frame.translation.z, 0.0f}};
    motion.setTransform(transform);

    const ape::Vec3& linear = body.LinearVelocity();
    const ape::Vec3& angular = body.AngularVelocity();
    motion.m_linearVelocity = {linear.x, linear.y, linear.z, 0.0f};
    motion.m_angularVelocity = {angular.x, angular.y, angular.z, 0.0f};
    motion.m_linearDamping = halfFromFloat(body.LinearDamping());
    motion.m_angularDamping = halfFromFloat(body.AngularDamping());
    motion.m_gravityFactor = halfFromFloat(body.GravityFactor());
    motion.m_timeFactor = halfFromFloat(1.0f);
    motion.m_objectRadius = body.ObjectRadius();
    return motion;
}

void copyPoseTo(const Motion& motion, sly::physics::Body& body)
{
    const auto& state = motion.m_motionState;
    ape::Matrix34 frame = body.Transform();
    const auto toApe = [](const Motion::Vec4& v) { return ape::Vec3{v.x, v.y, v.z, 0.0f}; };
    if (state.deltaAngle_90.w == 0.0f) {
        const Motion::Vec4& from = state.centerOfMass0_40;
        const Motion::Vec4& to = state.centerOfMass1_50;
        frame.translation = {frame.translation.x + (to.x - from.x), frame.translation.y + (to.y - from.y),
                             frame.translation.z + (to.z - from.z), 0.0f};
    } else {
        frame.xAxis = toApe(state.rotation[0]);
        frame.yAxis = toApe(state.rotation[1]);
        frame.zAxis = toApe(state.rotation[2]);
        frame.translation = toApe(state.translation_30);
    }
    body.SetSolvedTransform(frame);
}

void copyVelocitiesTo(const Motion& motion, sly::physics::Body& body)
{
    const Motion::Vec4& linear = motion.m_linearVelocity;
    const Motion::Vec4& angular = motion.m_angularVelocity;
    body.SetSolvedVelocities({linear.x, linear.y, linear.z, 0.0f}, {angular.x, angular.y, angular.z, 0.0f});
}

Transform poseAt(const Motion& motion, float time)
{
    Transform pose;
    approxTransformAt(stateOf(motion).sweptTransform, time, pose);
    return pose;
}

void backStep(Motion& motion, float time)
{
    MotionState state = stateOf(motion);
    backStepMotionState(time, state);
    setState(motion, state);
}

} // namespace hk
