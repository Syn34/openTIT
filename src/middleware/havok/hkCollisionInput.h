// hkpCollisionInput as the collision filters see it: the dispatcher, which knows for each
// shape type the other types it can be treated as (hkpCollisionDispatcher's
// "has alternate type" masks).
#pragma once
#include <cstdint>

namespace hk {

struct CollisionDispatcher {
    // Bits of an alternate-type mask the filters test.
    // NOTE: named by what the group filter does with them; the hkcdShapeType names are
    // not recovered.
    enum : std::uint32_t {
        kAltCollection = 1u << 18,      // the shape is its own child container
        kAltBvTree = 1u << 22,          // children through getContainer()
        kAltUseRootInfo = 1u << 25,     // children have no filter info: use the root's
        kAltAlwaysCollide = 1u << 26,   // children are never filtered
    };
    static constexpr int kMaxShapeTypes = 64;

    std::uint32_t m_hasAlternateType[kMaxShapeTypes] = {};   // +0x110

    bool hasAlternate(std::uint8_t type, std::uint32_t mask) const
    {
        return type < kMaxShapeTypes && (m_hasAlternateType[type] & mask) != 0;
    }
};

struct CollisionInput {
    const CollisionDispatcher* m_dispatcher = nullptr;
};

} // namespace hk
