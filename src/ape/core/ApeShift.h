// openTIT - Shifts by run-time amounts.
//
// The console's shift instruction gives 0 for amounts of 32 to 63; x86 uses
// the low five bits only (and C++ leaves it undefined). "None" values such
// as a spline kind of 0xFF or player slot 0x3F rely on the former.
#pragma once

#include <cstdint>

namespace ape {

// Bit `index` as a mask, 0 past bit 31.
constexpr uint32_t BitMask(uint32_t index) { return index < 32u ? 1u << index : 0u; }

} // namespace ape
