// hkSimpleConstraintUtil: the collision response of two bodies at one contact point, outside
// the constraint solver (time-of-impact and toppling responses): impulse along the normal
// with restitution, friction inside the cone, both limited.
#pragma once
#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkModifierCallbacks.h"

namespace hk {

class Motion;
struct SolverAccumulator;

namespace simple_constraint {

using modifiers::BodyInput;
using modifiers::BodyVelocity;
using modifiers::ContactPoint;

// hkSimpleConstraintInfo: the two bodies' response to impulses along three directions (the
// contact normal and two tangents).
struct Info {
    struct Body {
        Matrix3 angularJacobian;    // +0x00 what an angular velocity gives along the directions
        Matrix3 angularResponse;    // +0x30 inverse inertia times its transpose: per impulse
        Vector4 invMasses;          // +0x60
        float mass = 0.0f;          // +0x70
        const Transform* transform = nullptr;   // +0x74
    };
    Body bodies[2];
    Matrix3 directions;             // +0x100 columns
    Matrix3 invMassMatrix;          // +0x130 velocity change per impulse, along the directions
    float normalMass = 0.0f;        // +0x13C 1 / its first element
    float tangentInvDeterminant = 0.0f;   // +0x14C of its lower right 2x2 part
    Matrix3 massMatrix;             // +0x160 the inverse of invMassMatrix
};
void initInfo(const BodyInput& bodyA, const BodyInput& bodyB, const Matrix3& directions, Info& info);

// The velocity of A's contact point relative to B's, along the info's directions.
Vector4 relativeVelocity(const Info& info, const BodyVelocity& velA, const BodyVelocity& velB);

// hkSimpleConstraintUtilCollideParams
struct CollideParams {
    float friction = 0.0f;                      // +0x00
    float restitution = 0.0f;                   // +0x04
    float maxImpulse = 3.40282e38f;             // +0x08
    // A pair that separates faster than this counts as separating with this speed; when that
    // reaches the extra speed asked for, there is no response at all.
    float externalSeparatingVelocity = 0.0f;    // +0x0C
    float extraSeparatingVelocity = 0.0f;       // +0x10
    // NOTE: role inferred: part of the sliding speed that goes into extra normal impulse.
    float frictionToNormal = 0.0f;              // +0x14
    bool impulseLimitBreached = false;          // +0x18 out: the maximum impulse was reached
};
// Changes both velocities by the response; returns the impulse along the normal.
float collide(const Info& info, CollideParams& params, BodyVelocity& velA, BodyVelocity& velB);

// --- the response of real bodies ------------------------------------------------------------

// The contact normal and two tangents, as columns.
Matrix3 contactFrame(const Vector4& normal);

// What a response in the middle of a step gives.
struct ToiResult {
    float impulse = 0.0f;
    // The speeds along the normal when A moves as it did during the step and B as it leaves
    // the contact, and the other way round.
    float velocityOfSweptA = 0.0f;
    float velocityOfSweptB = 0.0f;
};

// The response to a contact point made while the island is being solved: works on the bodies'
// accumulators and hands the new velocities to the motions as well. `modifiers` are those of
// the contact constraint (may be null). Returns the impulse along the normal.
float collideInSolver(const ModifierLink* modifiers, const ContactPoint& contact, CollideParams& params,
                      Motion& motionA, Motion& motionB, SolverAccumulator& accumA, SolverAccumulator& accumB);

// The response of two bodies to a contact at `time` inside the step.
void collideAtTime(const ModifierLink* modifiers, const ContactPoint& contact, float time, CollideParams& params,
                   Motion& motionA, Motion& motionB, ToiResult& result);

} // namespace simple_constraint

// A modifier of a contact constraint with its data; `Modifier` is one of hk::modifiers. The
// chain is walked by the callbacks below.
template <class Modifier>
struct ContactModifierLink : ModifierLink {
    Modifier modifier;
};

// Runs the begin callbacks of a contact constraint's modifiers, outermost first; the end
// callbacks go the other way round.
void collisionResponseBegin(const ModifierLink* modifiers, const modifiers::ContactPoint& contact,
                            modifiers::BodyInput& inA, modifiers::BodyVelocity& velA, modifiers::BodyInput& inB,
                            modifiers::BodyVelocity& velB);
void collisionResponseEnd(const ModifierLink* modifiers, const modifiers::ContactPoint& contact, float impulse,
                          modifiers::BodyInput& inA, modifiers::BodyVelocity& velA, modifiers::BodyInput& inB,
                          modifiers::BodyVelocity& velB);

} // namespace hk
