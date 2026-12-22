// hkSimpleConstraintUtil; see hkSimpleConstraintUtil.h.
#include "middleware/havok/hkSimpleConstraintUtil.h"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <vector>

#include "middleware/havok/hkConstraintAtoms.h"
#include "middleware/havok/hkMotion.h"
#include "middleware/havok/hkRigidMotionUtil.h"

namespace hk {

namespace simple_constraint {

namespace {

constexpr float kSmallestInvMass = 1.4210855e-14f;
// NOTE: the cube of the above on the console, which is too small for its reciprocal.
constexpr float kSmallestDeterminant = 1.1754944e-38f;

Vector4 direction(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }
Vector4 toHk(const Motion::Vec4& v) { return {v.x, v.y, v.z, v.w}; }
Motion::Vec4 fromHk(const Vector4& v) { return {v.x, v.y, v.z, v.w}; }

// m^T * diag(scale) * m
Matrix3 scaledSquare(const Matrix3& m, const Vector4& scale)
{
    Matrix3 left;
    left.setTranspose(m);
    left.col[0] = left.col[0] * scale.x;
    left.col[1] = left.col[1] * scale.y;
    left.col[2] = left.col[2] * scale.z;
    Matrix3 out;
    out.setMul(left, m);
    return out;
}

Transform transformOf(const Motion& motion)
{
    Transform t;
    for (int i = 0; i < 3; ++i)
        t.rotation.col[i] = toHk(motion.m_motionState.rotation[i]);
    t.translation = toHk(motion.m_motionState.translation_30);
    return t;
}

} // namespace

// @func 0x00A95180 hkSimpleConstraintUtil_InitInfo
void initInfo(const BodyInput& bodyA, const BodyInput& bodyB, const Matrix3& directions, Info& info)
{
    info.directions = directions;
    const float invMass = bodyA.invMasses.w + bodyB.invMasses.w;   // the directions are orthonormal
    info.invMassMatrix.col[0] = {invMass, 0.0f, 0.0f, 0.0f};
    info.invMassMatrix.col[1] = {0.0f, invMass, 0.0f, 0.0f};
    info.invMassMatrix.col[2] = {0.0f, 0.0f, invMass, 0.0f};

    const BodyInput* inputs[2] = {&bodyA, &bodyB};
    for (int i = 0; i < 2; ++i) {
        const BodyInput& input = *inputs[i];
        Info::Body& body = info.bodies[i];
        for (int d = 0; d < 3; ++d)
            body.angularJacobian.col[d] = input.massRelPos.cross(directions.col[d]);
        body.angularResponse.setMul(input.invInertia, body.angularJacobian);
        body.angularJacobian.transpose();
        Matrix3 angular;
        angular.setMul(body.angularJacobian, body.angularResponse);
        info.invMassMatrix.add(angular);
        body.invMasses = input.invMasses;
        body.mass = 1.0f / std::max(input.invMasses.w, kSmallestInvMass);
        body.transform = input.transform;
    }

    const Vector4(&m)[3] = info.invMassMatrix.col;
    // Not Matrix3::invertSymmetric(), which takes the matrices of heavy bodies for singular.
    const Vector4 cofactors = m[1].cross(m[2]);
    const float invDeterminant = 1.0f / std::max(m[0].dot3(cofactors), kSmallestDeterminant);
    info.massMatrix.col[0] = cofactors * invDeterminant;
    info.massMatrix.col[1] = m[2].cross(m[0]) * invDeterminant;
    info.massMatrix.col[2] = m[0].cross(m[1]) * invDeterminant;
    info.normalMass = 1.0f / std::max(m[0].x, kSmallestInvMass);
    info.tangentInvDeterminant =
        1.0f / std::max(m[1].y * m[2].z - m[2].y * m[1].z, kSmallestInvMass * kSmallestInvMass);
}

// @func 0x00A950A4 hkSimpleConstraintUtil_getRelativeVelocity
Vector4 relativeVelocity(const Info& info, const BodyVelocity& velA, const BodyVelocity& velB)
{
    const Vector4 linear = velA.linear - velB.linear;
    return direction(rotatedInverseDir(info.directions, linear) +
                     rotatedDir(info.bodies[0].angularJacobian, velA.angular) -
                     rotatedDir(info.bodies[1].angularJacobian, velB.angular));
}

// Tries to stop the bodies dead against each other first. When that takes more sideways
// impulse than friction can give (or a pull), it is done in turns instead: stop the approach,
// rub as hard as that impulse allows, then make up for the approach the rubbing brought back.
// NOTE: the console first runs the Havok key-code licence check and returns 0 if it fails; the
// port has no licence check (as in hkVehicleFriction.cpp).
// @func 0x00A9568C hkSimpleConstraintUtil_Collide
float collide(const Info& info, CollideParams& params, BodyVelocity& velA, BodyVelocity& velB)
{
    Vector4 velocity = relativeVelocity(info, velA, velB);
    if (velocity.x > params.externalSeparatingVelocity) {
        velocity.x = params.externalSeparatingVelocity;
        if (params.externalSeparatingVelocity >= params.extraSeparatingVelocity)
            return 0.0f;
    }

    // From here on, the velocity the impulses still have to make.
    velocity = velocity * -1.0f;
    const float bounce = velocity.x * params.restitution;
    velocity.x += bounce + params.extraSeparatingVelocity;

    params.impulseLimitBreached = false;
    const float maxImpulse = params.maxImpulse;
    const auto limited = [&](float impulse) {
        if (impulse > maxImpulse) {
            params.impulseLimitBreached = true;
            return maxImpulse;
        }
        return impulse;
    };

    Vector4 impulse = rotatedDir(info.massMatrix, velocity);
    if (impulse.x > maxImpulse) {
        impulse = impulse * (maxImpulse / impulse.x);
        params.impulseLimitBreached = true;
    }
    const float slipSquared = impulse.y * impulse.y + impulse.z * impulse.z;
    if (impulse.x < 0.0f || slipSquared > params.friction * params.friction * impulse.x * impulse.x) {
        const Vector4(&m)[3] = info.invMassMatrix.col;
        const float slidingBefore = velocity.y * velocity.y + velocity.z * velocity.z;

        impulse = {limited(velocity.x * info.normalMass), 0.0f, 0.0f, 0.0f};
        velocity = velocity - m[0] * impulse.x;

        impulse.y = info.tangentInvDeterminant * (velocity.y * m[2].z - velocity.z * m[2].y);
        impulse.z = info.tangentInvDeterminant * (velocity.z * m[1].y - velocity.y * m[2].y);
        const float maxFriction = impulse.x * params.friction;
        const float frictionSquared = impulse.y * impulse.y + impulse.z * impulse.z;
        if (frictionSquared > maxFriction * maxFriction) {
            const float scale = std::sqrt(maxFriction * maxFriction / frictionSquared);
            impulse.y *= scale;
            impulse.z *= scale;
        }
        velocity = velocity - m[1] * impulse.y - m[2] * impulse.z;

        // The bounce is not made up for a second time.
        const float correction = std::max((velocity.x - bounce) * info.normalMass, 0.0f);
        const float total = limited(correction + impulse.x);
        velocity = velocity - m[0] * (total - impulse.x);

        const float slidingAfter = velocity.y * velocity.y + velocity.z * velocity.z;
        const float sliding = std::sqrt(std::min(slidingBefore, slidingAfter));
        impulse.x = limited(total + sliding * info.normalMass * params.frictionToNormal);
    }

    const Vector4 linear = rotatedDir(info.directions, impulse);
    velA.linear = direction(velA.linear + linear * info.bodies[0].invMasses.w);
    velB.linear = direction(velB.linear - linear * info.bodies[1].invMasses.w);
    velA.angular = direction(velA.angular + rotatedDir(info.bodies[0].angularResponse, impulse));
    velB.angular = direction(velB.angular - rotatedDir(info.bodies[1].angularResponse, impulse));
    return impulse.x;
}

Matrix3 contactFrame(const Vector4& normal)
{
    Matrix3 frame;
    frame.col[0] = direction(normal);
    frame.col[1] = calculatePerpendicularNormalizedVector(normal);
    frame.col[2] = normal.cross(frame.col[1]);
    return frame;
}

// @func 0x0097FE84 hkpSimpleContactConstraintDataImpl::collideInSolver
float collideInSolver(const ModifierLink* modifiers, const ContactPoint& contact, CollideParams& params,
                      Motion& motionA, Motion& motionB, SolverAccumulator& accumA, SolverAccumulator& accumB)
{
    Motion* motions[2] = {&motionA, &motionB};
    SolverAccumulator* accums[2] = {&accumA, &accumB};
    const Transform transforms[2] = {transformOf(motionA), transformOf(motionB)};
    BodyInput input[2];
    BodyVelocity velocity[2];
    for (int i = 0; i < 2; ++i) {
        const SolverAccumulator& accum = *accums[i];
        input[i].massRelPos = direction(contact.position - accum.centerOfMassInWorld);
        input[i].invInertia = scaledSquare(accum.coreFromWorld, accum.invMasses);
        input[i].invMasses = accum.invMasses;
        input[i].transform = &transforms[i];
        velocity[i].linear = accum.linearVelocity;
        velocity[i].angular = rotatedInverseDir(accum.coreFromWorld, accum.angularVelocity);
    }

    collisionResponseBegin(modifiers, contact, input[0], velocity[0], input[1], velocity[1]);
    Info info;
    initInfo(input[0], input[1], contactFrame(contact.separatingNormal), info);
    const float impulse = collide(info, params, velocity[0], velocity[1]);
    collisionResponseEnd(modifiers, contact, impulse, input[0], velocity[0], input[1], velocity[1]);

    for (int i = 0; i < 2; ++i) {
        SolverAccumulator& accum = *accums[i];
        accum.linearVelocity = velocity[i].linear;
        accum.angularVelocity = rotatedDir(accum.coreFromWorld, velocity[i].angular);
        if (motions[i]->m_type != Motion::MotionFixed) {
            motions[i]->m_linearVelocity = fromHk(velocity[i].linear);
            motions[i]->m_angularVelocity = fromHk(velocity[i].angular);
        }
    }
    return impulse;
}

// @func 0x009804F4 hkpSimpleContactConstraintDataImpl::collideAtTime
void collideAtTime(const ModifierLink* modifiers, const ContactPoint& contact, float time, CollideParams& params,
                   Motion& motionA, Motion& motionB, ToiResult& result)
{
    Motion* motions[2] = {&motionA, &motionB};
    const Transform transforms[2] = {transformOf(motionA), transformOf(motionB)};
    BodyInput input[2];
    BodyVelocity velocity[2];
    BodyVelocity swept[2];   // the velocities that made the step
    for (int i = 0; i < 2; ++i) {
        const Motion& motion = *motions[i];
        const auto& state = motion.m_motionState;
        const Vector4 from = toHk(state.centerOfMass0_40);
        const Vector4 travel = toHk(state.centerOfMass1_50) - from;
        const float invDeltaTime = state.centerOfMass1_50.w;
        const Vector4 centerOfMass = from + travel * ((time - from.w) * invDeltaTime);
        input[i].massRelPos = direction(contact.position - centerOfMass);

        const Vector4 invMasses = toHk(motion.m_inertiaAndMassInv);
        const bool hasBoxInertia =
            motion.m_type == Motion::MotionBoxInertia || motion.m_type == Motion::MotionThinBoxInertia;
        if (hasBoxInertia) {
            Matrix3 bodyFromWorld;
            bodyFromWorld.setTranspose(transforms[i].rotation);
            input[i].invInertia = scaledSquare(bodyFromWorld, invMasses);
        } else {
            input[i].invInertia.setMul(invMasses.x, Matrix3::identity());
        }
        input[i].invMasses = invMasses;
        input[i].transform = &transforms[i];
        velocity[i] = {toHk(motion.m_linearVelocity), toHk(motion.m_angularVelocity)};
        swept[i] = {travel * invDeltaTime, toHk(state.deltaAngle_90) * invDeltaTime};
    }

    collisionResponseBegin(modifiers, contact, input[0], velocity[0], input[1], velocity[1]);
    Info info;
    initInfo(input[0], input[1], contactFrame(contact.separatingNormal), info);
    result.impulse = collide(info, params, velocity[0], velocity[1]);
    collisionResponseEnd(modifiers, contact, result.impulse, input[0], velocity[0], input[1], velocity[1]);

    result.velocityOfSweptA = relativeVelocity(info, swept[0], velocity[1]).x;
    result.velocityOfSweptB = relativeVelocity(info, velocity[0], swept[1]).x;
    for (int i = 0; i < 2; ++i) {
        if (motions[i]->m_type == Motion::MotionFixed)
            continue;
        motions[i]->m_linearVelocity = fromHk(velocity[i].linear);
        motions[i]->m_angularVelocity = fromHk(velocity[i].angular);
    }
}

} // namespace simple_constraint

namespace {

// Calls `f` with the typed modifier of a link; other kinds take no part in the response.
template <class F>
void visitModifier(const ModifierLink& link, F&& f)
{
    using namespace modifiers;
    switch (link.type) {
    case atoms::kModifierSoftContact:
        f(static_cast<const ContactModifierLink<SoftContactModifier>&>(link).modifier);
        break;
    case atoms::kModifierMassChanger:
        f(static_cast<const ContactModifierLink<MassChangerModifier>&>(link).modifier);
        break;
    case atoms::kModifierMovingSurface:
        f(static_cast<const ContactModifierLink<MovingSurfaceModifier>&>(link).modifier);
        break;
    case atoms::kModifierCenterOfMassChanger:
        f(static_cast<const ContactModifierLink<CenterOfMassChangerModifier>&>(link).modifier);
        break;
    default:
        break;
    }
}

} // namespace

// @func 0x0097EBD8 hkpSimpleContactConstraintData::collisionResponseBeginCallback
void collisionResponseBegin(const ModifierLink* modifiers, const modifiers::ContactPoint& contact,
                            modifiers::BodyInput& inA, modifiers::BodyVelocity& velA, modifiers::BodyInput& inB,
                            modifiers::BodyVelocity& velB)
{
    for (const ModifierLink* link = modifiers; link && link->isModifier(); link = link->child)
        visitModifier(*link, [&](const auto& modifier) {
            modifier.collisionResponseBeginCallback(contact, inA, velA, inB, velB);
        });
}

// @func 0x0097F0E8 hkpSimpleContactConstraintData::collisionResponseEndCallback
void collisionResponseEnd(const ModifierLink* modifiers, const modifiers::ContactPoint& contact, float impulse,
                          modifiers::BodyInput& inA, modifiers::BodyVelocity& velA, modifiers::BodyInput& inB,
                          modifiers::BodyVelocity& velB)
{
    std::vector<const ModifierLink*> links;
    for (const ModifierLink* link = modifiers; link && link->isModifier(); link = link->child)
        links.push_back(link);
    for (auto link = links.rbegin(); link != links.rend(); ++link)
        visitModifier(**link, [&](const auto& modifier) {
            // A mass changer has nothing to undo (the console's callback is empty).
            if constexpr (!std::is_same_v<std::decay_t<decltype(modifier)>, modifiers::MassChangerModifier>)
                modifier.collisionResponseEndCallback(contact, impulse, inA, velA, inB, velB);
        });
}

} // namespace hk
