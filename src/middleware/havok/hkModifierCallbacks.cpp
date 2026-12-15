// Contact modifier collision-response callbacks; see hkModifierCallbacks.h.
#include "middleware/havok/hkModifierCallbacks.h"

namespace hk::modifiers {

namespace {
// Velocities saved by the soft contact before the response (single threaded, as on the
// console, which keeps them in one static block).
BodyVelocity s_savedVelA;
BodyVelocity s_savedVelB;

Vector4 lerp(const Vector4& from, const Vector4& to, float t) { return from + (to - from) * t; }
} // namespace

// @func 0x0090BDC8 hkpSoftContactModifierConstraintAtom::collisionResponseBeginCallback
void SoftContactModifier::collisionResponseBeginCallback(const ContactPoint&, BodyInput&,
                                                         BodyVelocity& velA, BodyInput&,
                                                         BodyVelocity& velB) const
{
    s_savedVelA = velA;
    s_savedVelB = velB;
}

// @func 0x0090B7C8 hkpSoftContactModifierConstraintAtom::collisionResponseEndCallback
void SoftContactModifier::collisionResponseEndCallback(const ContactPoint&, float, BodyInput&,
                                                       BodyVelocity& velA, BodyInput&,
                                                       BodyVelocity& velB) const
{
    velA.linear = lerp(s_savedVelA.linear, velA.linear, forceScale);
    velA.angular = lerp(s_savedVelA.angular, velA.angular, forceScale);
    velB.linear = lerp(s_savedVelB.linear, velB.linear, forceScale);
    velB.angular = lerp(s_savedVelB.angular, velB.angular, forceScale);
}

namespace {
// The surface velocity with its part along the normal removed.
// NOTE: the console scales the velocity itself by (n . v), not the normal.
Vector4 surfaceVelocity(const Vector4& velocity, const Vector4& normal)
{
    return velocity - velocity * normal.dot3(velocity);
}
} // namespace

// @func 0x0090BD60 hkpMovingSurfaceModifierConstraintAtom::collisionResponseBeginCallback
void MovingSurfaceModifier::collisionResponseBeginCallback(const ContactPoint& cp, BodyInput&,
                                                           BodyVelocity&, BodyInput&,
                                                           BodyVelocity& velB) const
{
    velB.linear = velB.linear + surfaceVelocity(velocity, cp.separatingNormal);
}

// @func 0x0090BE04 hkpMovingSurfaceModifierConstraintAtom::collisionResponseEndCallback
void MovingSurfaceModifier::collisionResponseEndCallback(const ContactPoint& cp, float, BodyInput&,
                                                         BodyVelocity&, BodyInput&,
                                                         BodyVelocity& velB) const
{
    velB.linear = velB.linear - surfaceVelocity(velocity, cp.separatingNormal);
}

// @func 0x0090BC70 hkpCenterOfMassChangerModifierConstraintAtom::collisionResponseBeginCallback
void CenterOfMassChangerModifier::collisionResponseBeginCallback(const ContactPoint&,
                                                                 BodyInput& inA, BodyVelocity& velA,
                                                                 BodyInput& inB,
                                                                 BodyVelocity& velB) const
{
    const Vector4 dA = inA.transform->rotation.multiply(displacementA);
    const Vector4 dB = inB.transform->rotation.multiply(displacementB);
    inA.massRelPos = inA.massRelPos - dA;
    inB.massRelPos = inB.massRelPos - dB;
    velA.linear = velA.linear - dA.cross(velA.angular);
    velB.linear = velB.linear - dB.cross(velB.angular);
}

// @func 0x0090BB98 hkpCenterOfMassChangerModifierConstraintAtom::collisionResponseEndCallback
void CenterOfMassChangerModifier::collisionResponseEndCallback(const ContactPoint&, float,
                                                               BodyInput& inA, BodyVelocity& velA,
                                                               BodyInput& inB,
                                                               BodyVelocity& velB) const
{
    const Vector4 dA = inA.transform->rotation.multiply(displacementA);
    const Vector4 dB = inB.transform->rotation.multiply(displacementB);
    velA.linear = velA.linear + dA.cross(velA.angular);
    velB.linear = velB.linear + dB.cross(velB.angular);
}

namespace {
// Scales one body's inverse mass properties by `factor` (xyz per body axis, w mass).
void scaleInverseMass(BodyInput& in, const Vector4& factor)
{
    in.invMasses = {in.invMasses.x * factor.x, in.invMasses.y * factor.y,
                    in.invMasses.z * factor.z, in.invMasses.w * factor.w};
    if (factor.x == factor.y && factor.x == factor.z) {
        in.invInertia.mul(factor.x);
        return;
    }
    // Take the world inverse inertia to body space, scale per axis, and back.
    const Matrix3& r = in.transform->rotation;
    Matrix3 tmp, local;
    tmp.setTransposeMul(r, in.invInertia);
    local.setMul(tmp, r);
    local.col[0].x *= factor.x;
    local.col[1].y *= factor.y;
    local.col[2].z *= factor.z;
    tmp.setMulTransposed(local, r);
    in.invInertia.setMul(r, tmp);
}
} // namespace

// @func 0x0090B840 hkpMassChangerModifierConstraintAtom::collisionResponseBeginCallback
void MassChangerModifier::collisionResponseBeginCallback(const ContactPoint&, BodyInput& inA,
                                                         BodyVelocity&, BodyInput& inB,
                                                         BodyVelocity&) const
{
    scaleInverseMass(inA, factorA);
    scaleInverseMass(inB, factorB);
}

} // namespace hk::modifiers
