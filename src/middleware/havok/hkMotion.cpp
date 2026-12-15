// hkpMotion pose setters (inline in hkMotion.h) and point velocity queries.
#include "middleware/havok/hkMotion.h"

namespace hk {

namespace {
using Vec4 = Motion::Vec4;
float dot3(const Vec4& a, const Vec4& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec4 cross3(const Vec4& a, const Vec4& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
} // namespace

// The point's lever arm about the centre of mass, crossed with the normal, gives both
// the angular part of the velocity and the rotational part of the virtual mass. How the
// latter is weighted depends on the inertia the motion keeps: none (fixed / keyframed,
// infinite mass), a single value (sphere), three body-axis values (box) or none at all
// (character: linear only).
// @func 0x00924090 hkpMaxSizeMotion::getProjectedPointVelocity
// @func 0x00924678 hkpSphereMotion::getProjectedPointVelocity
// @func 0x00923498 hkpBoxMotion::getProjectedPointVelocity
// @func 0x00923A28 hkpCharacterMotion::getProjectedPointVelocity
Motion::ProjectedVelocity Motion::getProjectedPointVelocity(Kind kind, const Vec4& point, const Vec4& normal) const
{
    const Vec4& com = m_motionState.centerOfMass1_50;
    const Vec4 arm{point.x - com.x, point.y - com.y, point.z - com.z, 0.0f};
    const Vec4 armCrossNormal = cross3(arm, normal);

    ProjectedVelocity out;
    out.velocity = dot3(m_linearVelocity, normal) + dot3(m_angularVelocity, armCrossNormal);
    const float invMass = m_inertiaAndMassInv.w;
    switch (kind) {
    case Kind::Rigid:
        out.invVirtualMass = 0.0f;
        break;
    case Kind::Sphere:
        out.invVirtualMass = invMass + m_inertiaAndMassInv.x * dot3(armCrossNormal, armCrossNormal);
        break;
    case Kind::Box: {
        // Into body axes (the rotation's columns are the body axes in world space).
        const Vec4 (&axes)[3] = m_motionState.rotation;
        const float lx = dot3(axes[0], armCrossNormal);
        const float ly = dot3(axes[1], armCrossNormal);
        const float lz = dot3(axes[2], armCrossNormal);
        out.invVirtualMass = invMass + m_inertiaAndMassInv.x * lx * lx + m_inertiaAndMassInv.y * ly * ly +
                             m_inertiaAndMassInv.z * lz * lz;
        break;
    }
    case Kind::Character:
        out.invVirtualMass = invMass;
        break;
    }
    return out;
}

// @func 0x00923FFC hkpMaxSizeMotion::getProjectedPointVelocitySimd
// @func 0x00924518 hkpSphereMotion::getProjectedPointVelocitySimd
// @func 0x0092364C hkpBoxMotion::getProjectedPointVelocitySimd
// @func 0x0092398C hkpCharacterMotion::getProjectedPointVelocitySimd
void Motion::getProjectedPointVelocitySimd(Kind kind, const Vec4& point, const Vec4& normal, Vec4& velocityOut,
                                           Vec4& invVirtualMassOut) const
{
    const ProjectedVelocity p = getProjectedPointVelocity(kind, point, normal);
    velocityOut = {p.velocity, p.velocity, p.velocity, p.velocity};
    invVirtualMassOut = {p.invVirtualMass, p.invVirtualMass, p.invVirtualMass, p.invVirtualMass};
}

} // namespace hk
