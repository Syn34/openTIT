// The contact events Havok's contact listeners receive (hkpCollisionEvent,
// hkpContactPointEvent), with the port's bodies standing for the console's entities.
#pragma once
#include <cstdint>

namespace sly::physics {
class Body;
} // namespace sly::physics

namespace hk {

class DynamicsContactMgr;

// hkpCollisionEvent / hkpContactPointEvent: what a contact listener is told.
struct CollisionEvent {
    std::int32_t m_source;                 // index of the body the listener is attached to
    sly::physics::Body* m_bodies[2];
    DynamicsContactMgr* m_contactMgr;

    sly::physics::Body* otherBody() const { return m_bodies[1 - m_source]; }
};

struct ContactPointProperties {
    static constexpr std::uint8_t kContactIsDisabled = 0x8;
    std::uint8_t pad0[0xF];
    std::uint8_t m_flags;   // +0xF
};

struct ContactPointEvent : CollisionEvent {
    enum Type : std::int32_t { TypeToi = 0, TypeExpandManifold = 1, TypeManifold = 2 };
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
    // NOTE: two further words (+0x2C/+0x30) are always null in the events the report
    // manager fires; their names are not recovered.
    void* m_unknown2C = nullptr;
    void* m_unknown30 = nullptr;
};

} // namespace hk
