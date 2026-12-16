// Endian helpers of hkaSplineCompressedAnimation: compressed spline blocks are stored
// in the platform's byte order, and the loader flips the scalar fields of a block in
// place when it was written on a machine of the other order. Also the 4-float copy used
// when reading the block's static/dynamic range values.
#pragma once
#include <cstdint>

namespace hk::spline {

// Reverses the bytes of one 32-bit value in place.
void swapEndian32(std::uint8_t* bytes);
// Byte formats: nothing to swap.
void swapEndianNone(std::uint8_t* bytes);
// Reverses the bytes of three consecutive 16-bit values in place.
void swapEndian16x3(std::uint8_t* bytes);
// Reverses the bytes of three consecutive 32-bit values in place.
void swapEndian32x3(std::uint8_t* bytes);
// Copies four floats.
void copyFloat4(const float* from, float* to);

} // namespace hk::spline
