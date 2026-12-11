#include "middleware/havok/hkColor.h"

namespace hk::color {

// @func 0x00A7F010 hkColor::rgbFromChars
Argb rgbFromChars(int red, int green, int blue, int alpha)
{
    return Argb((((((alpha << 8) + red) << 8) + green) << 8) + blue);
}

} // namespace hk::color
