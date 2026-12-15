// Collision-response callbacks of the contact modifier atoms: around the solving of a
// single contact (the TOI and "simple" contact solver), each modifier adjusts the body
// inputs before the impulse is applied and undoes or scales the change afterwards.
#pragma once

#include "middleware/havok/hkMath.h"

namespace hk::modifiers {

// hkpBodyVelocity
struct BodyVelocity {
    Vector4 linear;
    Vector4 angular;
};
// hkpSimpleConstraintInfoInitInput: body data the single-contact solver uses.
struct BodyInput {
    Vector4 massRelPos;           // contact position relative to the centre of mass
    Matrix3 invInertia;           // +0x10, world space
    Vector4 invMasses;            // +0x40: inverse inertia diagonal (xyz), inverse mass (w)
    const Transform* transform = nullptr; // +0x50
};
// hkContactPoint
struct ContactPoint {
    Vector4 position;
    Vector4 separatingNormal;     // xyz normal, w distance
};

// hkpSoftContactModifierConstraintAtom: the impulse is scaled by `forceScale`, done by
// blending the velocities before and after the response.
struct SoftContactModifier {
    float forceScale = 1.0f;      // +0x20
    void collisionResponseBeginCallback(const ContactPoint& cp, BodyInput& inA, BodyVelocity& velA,
                                        BodyInput& inB, BodyVelocity& velB) const;
    void collisionResponseEndCallback(const ContactPoint& cp, float solvedImpulse, BodyInput& inA,
                                      BodyVelocity& velA, BodyInput& inB, BodyVelocity& velB) const;
};

// hkpMovingSurfaceModifierConstraintAtom: B's surface moves with `velocity`.
struct MovingSurfaceModifier {
    Vector4 velocity;             // +0x20
    void collisionResponseBeginCallback(const ContactPoint& cp, BodyInput& inA, BodyVelocity& velA,
                                        BodyInput& inB, BodyVelocity& velB) const;
    void collisionResponseEndCallback(const ContactPoint& cp, float solvedImpulse, BodyInput& inA,
                                      BodyVelocity& velA, BodyInput& inB, BodyVelocity& velB) const;
};

// hkpCenterOfMassChangerModifierConstraintAtom: both bodies respond as if their centres
// of mass were displaced (displacements in body space).
struct CenterOfMassChangerModifier {
    Vector4 displacementA;        // +0x20
    Vector4 displacementB;        // +0x30
    void collisionResponseBeginCallback(const ContactPoint& cp, BodyInput& inA, BodyVelocity& velA,
                                        BodyInput& inB, BodyVelocity& velB) const;
    void collisionResponseEndCallback(const ContactPoint& cp, float solvedImpulse, BodyInput& inA,
                                      BodyVelocity& velA, BodyInput& inB, BodyVelocity& velB) const;
};

// hkpMassChangerModifierConstraintAtom: scales the inverse masses and inverse inertias
// (per body-space axis) the contact response sees.
struct MassChangerModifier {
    Vector4 factorA;              // +0x20
    Vector4 factorB;              // +0x30
    void collisionResponseBeginCallback(const ContactPoint& cp, BodyInput& inA, BodyVelocity& velA,
                                        BodyInput& inB, BodyVelocity& velB) const;
};

} // namespace hk::modifiers
