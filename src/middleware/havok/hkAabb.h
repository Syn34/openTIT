// hkAabb: an axis-aligned box.
#pragma once
#include "middleware/havok/hkMath.h"

namespace hk {

struct Aabb {
    Vector4 min;
    Vector4 max;
};

} // namespace hk
