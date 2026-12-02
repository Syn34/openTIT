// openTIT - In-place byte order swaps for data read from big-endian files
// or network packets.
#pragma once

#include <cstdint>

namespace ape {

void SwapBytesInPlace(uint16_t& value);
void SwapBytesInPlace(uint32_t& value);
// Reverses the four bytes of a float's representation.
void SwapBytesInPlace(float& value);

} // namespace ape
