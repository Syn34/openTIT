// Havok pieces used by the character support check (PhysicsComponent::CheckSupport on
// the console): the hkpSurfaceInfo result record and the lookup in a sorted table of
// 13-bit keys that the check runs on a body property.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace hk {

// hkpSurfaceInfo: what a character stands on.
struct SurfaceInfo {
    enum SupportedState : int32_t { Unsupported = 0, Sliding = 1, Supported = 2 };

    SurfaceInfo();

    SupportedState supportedState;
    Vector4 surfaceNormal;
    Vector4 surfaceVelocity;
    float surfaceDistanceExcess;
    bool surfaceIsDynamic;
};

// Sorted table of 8-byte entries whose first halfword holds a 13-bit key above three
// flag bits; the entry count is a halfword at +4 and the entries start at +8.
struct KeyedEntryTable {
    struct Entry {
        uint16_t keyAndFlags;
        uint16_t pad;
        uint32_t value;
        uint16_t key() const { return uint16_t(keyAndFlags >> 3); }
    };

    uint32_t header;
    uint16_t count;
    uint16_t pad;
    Entry entries[1];

    // Index of the entry with `key` (binary search), or -1.
    int find(uint16_t key) const;
};

} // namespace hk
