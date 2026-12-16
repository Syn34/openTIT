// hkVector4Util helpers the port needs on their own.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace hk::Vector4Util {

// Packs a unit quaternion into 32 bits, one signed byte per component (x lowest),
// scaled by 128 / 1.1 so the extremes keep some headroom, stored offset by 0x80.
std::uint32_t packQuaternionIntoInt32(const Vector4& q);

} // namespace hk::Vector4Util
