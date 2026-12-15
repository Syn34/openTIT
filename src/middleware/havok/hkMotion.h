// hkpMotion pose setters: setting the pose teleports the swept motion state (the step
// collapses). The swept state itself (hkMotionState / hkSweptTransformUtil) is modelled
// in the NavPower layer as navpower::r23::MotionState.
#pragma once
#include <cstdint>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavRound23.h"

namespace hk {

// hkpMotion: setting the pose teleports the swept motion state (the step collapses).
class Motion {
public:
    using Vec4 = navpower::r23::Vec4;

    // @func 0x009229FC hkpMotion::setCenterOfMassInLocal
    void setCenterOfMassInLocal(const Vec4& centerOfMass) { m_motionState.SetCenterOfMassLocal(centerOfMass); }
    // @func 0x009229CC hkpMotion::setPosition
    void setPosition(const Vec4& position) { m_motionState.WarpToPosition(position); }
    // @func 0x0092299C hkpMotion::setRotation
    void setRotation(const Vec4& rotation) { m_motionState.WarpToRotation(rotation); }
    // @func 0x00922968 hkpMotion::setPositionAndRotation
    void setPositionAndRotation(const Vec4& position, const Vec4& rotation)
    {
        m_motionState.WarpToTransform(position, rotation);
    }
    // @func 0x00922938 hkpMotion::setTransform
    void setTransform(const Vec4 (&transform)[4]) { m_motionState.WarpToMatrix(transform); }

    // Velocity of the body point `point` along `normal`, and the inverse of the mass
    // the point shows along the normal (0 for bodies that do not give: fixed and
    // keyframed). The Simd variants return both splatted into vectors.
    struct ProjectedVelocity {
        float velocity = 0.0f;
        float invVirtualMass = 0.0f;
    };
    enum class Kind { Rigid, Sphere, Box, Character };
    ProjectedVelocity getProjectedPointVelocity(Kind kind, const Vec4& point, const Vec4& normal) const;
    void getProjectedPointVelocitySimd(Kind kind, const Vec4& point, const Vec4& normal, Vec4& velocityOut,
                                       Vec4& invVirtualMassOut) const;

    // @func 0x00922918 hkpMotion::getMass
    // 0 for bodies of infinite mass (inverse mass 0).
    float getMass() const { return m_inertiaAndMassInv.w == 0.0f ? 0.0f : 1.0f / m_inertiaAndMassInv.w; }

    // @func 0x00922910 hkpMotion::setDeactivationClass
    void setDeactivationClass(int deactivationClass) { m_deactivationClass = std::uint8_t(deactivationClass); }

    navpower::r23::MotionState m_motionState;   // +0x10
    // The tail of hkMotionState: radius, packed dampings and limits, and the
    // deactivation class.
    float m_objectRadius = 0.0f;                // +0xB0
    std::uint16_t m_linearDamping = 0;          // +0xB4 hkHalf
    std::uint16_t m_angularDamping = 0;         // +0xB6 hkHalf
    std::uint16_t m_timeFactor = 0;             // +0xB8 hkHalf
    std::uint8_t m_maxLinearVelocity = 0;       // +0xBA hkUFloat8
    std::uint8_t m_maxAngularVelocity = 0;      // +0xBB hkUFloat8
    std::uint8_t m_deactivationClass = 0;       // +0xBC
    std::uint8_t m_padBD[3] = {};
    Vec4 m_inertiaAndMassInv{};                 // +0xC0: inverse inertia (body axes), w = 1 / mass
    Vec4 m_linearVelocity{};                    // +0xD0
    Vec4 m_angularVelocity{};                   // +0xE0
};

} // namespace hk
