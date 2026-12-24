// openTIT - Surface properties of a level spline (rails, ropes, ledges).
//
// A spline can carry its surface settings in a "spline" tag set
// (0x922D3BD1) or, in older levels, in a legacy set ("SplineDyn") that only
// knows a few of the flags. ReadSplineSurface (0x004A1440) collects them in
// one record used by the character code (riding surface, respawn rules).
#pragma once

#include <cstdint>

namespace ape::world { class ApeBase; }

namespace sly {
namespace physics {

struct SplineSurface {
    // Flag bits (the console keeps them in the low half of the first word,
    // after the two bytes; masks below are the same bit values).
    enum : uint16_t {
        kFlag_89962D6F = 0x8000,   // NOTE: property 0x89962D6F, meaning unknown
        kFlag_A8EA59B1 = 0x4000,   // full set only
        kFlag_A8EA59B2 = 0x2000,   // full set only
        kFlag_1DFF78B4 = 0x1000,   // full set only
        kFlag_29FAC943 = 0x0800,   // full set only
        kFlag_D4069C65 = 0x0400,
        kFlag_NoRespawn = 0x0200,  // 0xA78B0427: riding it records no respawn point
        kFlag_00011A6B = 0x0100,   // full set only
        kFlag_8B3AAEC9 = 0x0080,   // full set only
        kFlag_65AF9A49 = 0x0040,
        kFlag_9B828ACA = 0x0020,   // full set only
    };

    // Default record: no type, no flags, both float values -1 (unset).
    SplineSurface();

    uint8_t type = 0xFF;      // +0x00 "type" (0x0027873A), 0xFF when absent
    uint8_t field_01 = 0;     // +0x01 property 0xBC55788D (NOTE: meaning unknown)
    uint16_t flags = 0;       // +0x02 kFlag_*
    float value_04 = -1.0f;    // +0x04 property 0x1D6C16D5, full set only
    float value_08 = -1.0f;    // +0x08 property 0xA981483B, full set only
    uint32_t value_0C = 0;    // +0x0C property 0xD20A263D, full set only
};

// Fills `out` from the spline's tag sets; false (and `out` untouched) when
// it has neither set. Type, field_01 and the flags the found set knows are
// always rewritten (to their defaults when the property is missing); the
// float/uint values are only written when present.
bool ReadSplineSurface(const ape::world::ApeBase* spline, SplineSurface* out);

} // namespace physics
} // namespace sly
