// hkUFloat8: an unsigned float packed into one byte as an index into a 256-entry
// exponential table (0 and 0.01 .. 1e6). Each table entry keeps the top bits of the
// float: value bits = (entry << 12) + 0x3B800000, entry 0 meaning 0.0.
#pragma once

#include <cstdint>

namespace hk {

struct UFloat8 {
    std::uint8_t value = 0;

    static float tableValue(int index);
    float toFloat() const { return tableValue(value); }
    // The smallest encoding not below `f` (clamped to the table's top entry; values below
    // the first non-zero entry become zero).
    UFloat8& operator=(float f);
};

} // namespace hk
