// hkColor: 32-bit ARGB debug-display colours.
#pragma once
#include <cstdint>

namespace hk::color {

using Argb = std::uint32_t;

// hkColor::rgbFromChars: pack 8-bit channels as 0xAARRGGBB.
Argb rgbFromChars(int red, int green, int blue, int alpha = 0xFF);

} // namespace hk::color
