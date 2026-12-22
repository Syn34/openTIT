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

    // hkpMotion::MotionType
    enum MotionType : std::uint8_t {
        MotionInvalid = 0,
        MotionDynamic = 1,
        MotionSphereInertia = 2,
        MotionBoxInertia = 3,
        MotionKeyframed = 4,
        MotionFixed = 5,
        MotionThinBoxInertia = 6,
        MotionCharacter = 7,
    };

    // A motion at the origin with no rotation, deactivation off.
    Motion();
    // A motion at rest at the given pose (rotation x, y, z, w). With
    // `wantDeactivation` the deactivation counter starts from the position so bodies
    // created together do not all test for sleep in the same frame; without it
    // deactivation is off (counter 0xFF).
    Motion(const Vec4& position, const Vec4& rotation, bool wantDeactivation = false);

    // hkMotionState::initMotionState: the pose, a step that has not started (both
    // swept centres at the position, both swept rotations equal), the centre of mass
    // at the body origin and an object radius of 1.
    void initMotionState(const Vec4& position, const Vec4& rotation);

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

    // Copies the swept motion state, the per-motion limits (radius, damping, time
    // factor, max velocities, deactivation class), the velocities and the deactivation
    // counter into `out` (used when a body changes motion type).
    // @func 0x00922A2C hkpMotion::getMotionStateAndVelocitiesAndDeactivationType
    void getMotionStateAndVelocitiesAndDeactivationType(Motion& out) const
    {
        copyStateAndLimitsTo(out);
        out.m_linearVelocity = m_linearVelocity;
        out.m_angularVelocity = m_angularVelocity;
        out.m_deactivationIntegrateCounter = m_deactivationIntegrateCounter;
    }

protected:
    void copyStateAndLimitsTo(Motion& out) const
    {
        out.m_motionState = m_motionState;
        out.m_objectRadius = m_objectRadius;
        out.m_linearDamping = m_linearDamping;
        out.m_angularDamping = m_angularDamping;
        out.m_timeFactor = m_timeFactor;
        out.m_maxLinearVelocity = m_maxLinearVelocity;
        out.m_maxAngularVelocity = m_maxAngularVelocity;
        out.m_deactivationClass = m_deactivationClass;
    }

public:
    MotionType m_type = MotionInvalid;          // +0x08
    std::uint8_t m_deactivationIntegrateCounter = 0xFF;   // +0x09
    std::uint16_t m_deactivationNumInactiveFrames[2] = {}; // +0x0A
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
    Vec4 m_deactivationRefPosition[2]{};        // +0xF0
    std::uint32_t m_deactivationRefOrientation[2] = {};   // +0x110
    Motion* m_savedMotion = nullptr;            // +0x118
    std::uint16_t m_savedQualityTypeIndex = 0;  // +0x11C
    std::uint16_t m_gravityFactor = 0x3F80;     // +0x11E hkHalf 1.0
};

// hkpBoxMotion: a dynamic body with a diagonal inertia tensor; starts with unit
// inverse mass and inertia.
class BoxMotion : public Motion {
public:
    BoxMotion(const Vec4& position, const Vec4& rotation);
};

// hkpThinBoxMotion: a box motion for flat bodies (its solver treats the thin axis
// specially); otherwise the same start values.
class ThinBoxMotion : public BoxMotion {
public:
    ThinBoxMotion(const Vec4& position, const Vec4& rotation);
};

// hkpSphereMotion / hkpCharacterMotion: one inertia value for every axis (a character's is
// not used: it does not turn).
class UniformMotion : public Motion {
public:
    UniformMotion(MotionType type, const Vec4& position, const Vec4& rotation);
};

// hkpKeyframedRigidMotion: moved by the game, not by forces: infinite mass and
// inertia (all inverses zero).
class KeyframedRigidMotion : public Motion {
public:
    KeyframedRigidMotion(const Vec4& position, const Vec4& rotation);
};

// hkpFixedRigidMotion: a keyframed motion that never moves.
class FixedRigidMotion : public KeyframedRigidMotion {
public:
    FixedRigidMotion(const Vec4& position, const Vec4& rotation);

    // A fixed body has no velocity: the state is copied and `out` gets zero velocities
    // (its deactivation counter is left alone).
    // @func 0x00923CC8 hkpFixedRigidMotion::getMotionStateAndVelocitiesAndDeactivationType
    void getMotionStateAndVelocitiesAndDeactivationType(Motion& out) const
    {
        copyStateAndLimitsTo(out);
        out.m_linearVelocity = Vec4{};
        out.m_angularVelocity = Vec4{};
    }
};

// hkpRigidBody::createDynamicRigidMotion: the motion of a new body. Plain dynamic bodies get
// a sphere's motion when their inertia is about the same around every axis and a box's
// otherwise. `inertiaDiagonal` is the body-space inertia. The mass properties of keyframed
// bodies stay infinite, and they are not held to a maximum velocity. The dampings and the time
// factor (zero here: a body that stands still) are for the caller to set.
Motion createRigidMotion(Motion::MotionType type, const Motion::Vec4& position, const Motion::Vec4& rotation,
                         float mass, const Motion::Vec4& inertiaDiagonal, const Motion::Vec4& centerOfMassLocal,
                         float maxLinearVelocity, float maxAngularVelocity);

} // namespace hk
