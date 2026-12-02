// openTIT - In-place byte order swaps.
#include "ape/core/ApeEndian.h"

#include <cstring>

namespace ape {

// The console emitted these next to the AR network server code that uses
// them; they are generic helpers.

// @func 0x00742D10 SwapBytesInPlace(uint16_t)
void SwapBytesInPlace(uint16_t& value)
{
    value = uint16_t((value >> 8) | (value << 8));
}

// @func 0x00742D28 SwapBytesInPlace(uint32_t)
void SwapBytesInPlace(uint32_t& value)
{
    value = (value >> 24) | ((value >> 8) & 0x0000FF00u) | ((value << 8) & 0x00FF0000u) | (value << 24);
}

// @func 0x00742CDC SwapBytesInPlace(float)
void SwapBytesInPlace(float& value)
{
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    SwapBytesInPlace(bits);
    std::memcpy(&value, &bits, sizeof(bits));
}

} // namespace ape
