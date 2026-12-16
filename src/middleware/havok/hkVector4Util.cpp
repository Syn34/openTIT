// hkVector4Util; see hkVector4Util.h.
#include "middleware/havok/hkVector4Util.h"

namespace hk::Vector4Util {

// @func 0x00A7C900 hkVector4Util::packQuaternionIntoInt32
std::uint32_t packQuaternionIntoInt32(const Vector4& q)
{
    constexpr float kScale = 128.0f / 1.1f;
    const float components[4] = {q.x, q.y, q.z, q.w};
    std::uint32_t packed = 0;
    for (int i = 0; i < 4; ++i) {
        const int value = static_cast<int>(components[i] * kScale + 0.5f);
        packed |= (std::uint32_t(value & 0xFF) ^ 0x80u) << (8 * i);
    }
    return packed;
}

} // namespace hk::Vector4Util
