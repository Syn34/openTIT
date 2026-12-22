// The contact events Havok's contact listeners receive (hkpCollisionEvent,
// hkpContactPointEvent), with the port's bodies standing for the console's entities.
#pragma once
#include <cstdint>

#include "middleware/havok/hkUFloat8.h"

namespace sly::physics {
class Body;
} // namespace sly::physics

namespace hk {

class DynamicsContactMgr;
class ConstraintInstanceImpl;
struct ContactPoint;
struct SolverAccumulator;

// hkpCollisionEvent / hkpContactPointEvent: what a contact listener is told.
struct CollisionEvent {
    std::int32_t m_source;                 // index of the body the listener is attached to
    sly::physics::Body* m_bodies[2];
    DynamicsContactMgr* m_contactMgr;

    sly::physics::Body* otherBody() const { return m_bodies[1 - m_source]; }
};

// hkpContactPointProperties: the solver's results for a contact point and its material.
struct ContactPointProperties {
    static constexpr std::uint8_t kIsNew = 0x1;             // its callbacks have not been fired yet
    // The solver takes the point together with the one before it. Not possible when that one
    // has a maximum impulse.
    static constexpr std::uint8_t kUsesSolverPath2 = 0x2;
    static constexpr std::uint8_t kContactIsDisabled = 0x8;

    float m_impulseApplied = 0.0f;        // +0x00
    float m_internalSolverData = 0.0f;    // +0x04 the velocity it still has to bounce back with
    std::uint32_t m_userData = 0;         // +0x08
    UFloat8 m_friction;                   // +0x0C
    std::uint8_t m_restitution = 0;       // +0x0D in 1/128
    UFloat8 m_maxImpulse;                 // +0x0E zero: no limit
    std::uint8_t m_flags = 0;             // +0x0F
    float m_internalDataA = 0.0f;         // +0x10

    static constexpr float kRestitutionUnit = 0.0078125f;
    float restitution() const { return float(m_restitution) * kRestitutionUnit; }
};
static_assert(sizeof(ContactPointProperties) == 0x14, "hkpContactPointProperties is 0x14 bytes");

// A time-of-impact point's properties with room for the bodies' extended user data (the shape
// keys of the parts that touch).
struct ToiContactPointProperties : ContactPointProperties {
    static constexpr int kMaxExtendedUserDatas = 7;
    std::uint32_t m_extendedUserDatas[kMaxExtendedUserDatas] = {};
};

struct ContactPointEvent : CollisionEvent {
    enum Type : std::int32_t { TypeToi = 0, TypeExpandManifold = 1, TypeManifold = 2, TypeManifoldAtEndOfStep = 3 };
    Type m_type;                                   // +0x10
    void* m_contactPoint;                          // +0x14
    ContactPointProperties* m_contactPointProperties;   // +0x18
    // Set while the callbacks for a whole manifold are being fired, with the first and
    // last of them marked.
    bool m_firingCallbacksForFullManifold = false;   // +0x1C
    bool m_firstCallbackForFullManifold = false;     // +0x1D
    bool m_lastCallbackForFullManifold = false;      // +0x1E
    float* m_separatingVelocity = nullptr;           // +0x20 writable by the listener
    float* m_rotateNormal = nullptr;                 // +0x24 (TOI events) writable by the listener
    void* m_shapeKeyStorage = nullptr;               // +0x28 the point's extended user data
    // The bodies as the solver sees them, for events fired while it is being set up.
    SolverAccumulator* m_accumulatorA = nullptr;     // +0x2C
    SolverAccumulator* m_accumulatorB = nullptr;     // +0x30
};

// hkpContactImpulseLimitBreachedListenerInfo: a contact point had to give more than its
// maximum impulse.
struct ContactImpulseLimitBreachedEvent {
    // NOTE: names guesses; both are 1 for the points the solver setup reports.
    std::uint16_t m_type = 1;                                     // +0x00
    std::uint16_t m_isContact = 1;                                // +0x02
    const ConstraintInstanceImpl* m_constraint = nullptr;         // +0x04
    ContactPointProperties* m_contactPointProperties = nullptr;   // +0x08
    ContactPoint* m_contactPoint = nullptr;                       // +0x0C
};

} // namespace hk
