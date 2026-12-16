// hkaSplineCompressedAnimation endian helpers; see hkSplineEndian.h.
#include "middleware/havok/hkSplineEndian.h"

#include <utility>

namespace hk::spline {

namespace {
void reverse(std::uint8_t* bytes, int count)
{
    for (int i = 0; i < count / 2; ++i)
        std::swap(bytes[i], bytes[count - 1 - i]);
}
} // namespace

// @func 0x00AB9E14 hkaSplineCompressedAnimation swapEndian (32-bit)
void swapEndian32(std::uint8_t* bytes) { reverse(bytes, 4); }

// Byte-sized formats need no swapping.
// @func 0x00AB9C2C hkaSplineCompressedAnimation swapEndian (bytes, no-op)
void swapEndianNone(std::uint8_t*) {}

// @func 0x00AB9DCC hkaSplineCompressedAnimation swapEndian (3 x 16-bit)
void swapEndian16x3(std::uint8_t* bytes)
{
    for (int i = 0; i < 3; ++i)
        reverse(bytes + 2 * i, 2);
}

// @func 0x00AB9D3C hkaSplineCompressedAnimation swapEndian (3 x 32-bit)
void swapEndian32x3(std::uint8_t* bytes)
{
    for (int i = 0; i < 3; ++i)
        reverse(bytes + 4 * i, 4);
}

// @func 0x00AB9C68 hkaSplineCompressedAnimation copy of 4 floats
// @func 0x00AB9D18 hkaSplineCompressedAnimation copy of 4 floats (second copy)
void copyFloat4(const float* from, float* to)
{
    for (int i = 0; i < 4; ++i)
        to[i] = from[i];
}

} // namespace hk::spline
