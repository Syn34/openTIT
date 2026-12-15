#include "middleware/navpower/NavRound30.h"

#include <algorithm>
#include <cmath>

namespace navpower::r30 {

namespace {
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr float kTinyLength = 1.0842022e-19f;  // 2^-63: below this the normal stays zero
}  // namespace

// @func 0x00669B7C ClipSegmentAtLinePlane
Vec3 ClipSegmentAtLinePlane(const Vec3& from, const Vec3& to, const Vec3& p0, const Vec3& p1) {
    const Vec3 d = Sub(to, from);
    const Vec3 e = Sub(p1, p0);
    Vec3 n = Cross(Cross(d, e), e);
    const float len = std::sqrt(Dot(n, n));
    const float inv = len >= kTinyLength ? 1.0f / len : 0.0f;
    n = {n.x * inv, n.y * inv, n.z * inv};
    const float denom = Dot(n, d);
    if (denom == 0.0f) return to;
    const float t = Dot(n, Sub(p0, from)) / denom;
    if (t < 0.0f || t > 1.0f) return to;
    return {from.x + d.x * t, from.y + d.y * t, from.z + d.z * t};
}

// @func 0x006693A4 SegmentOverlapsBox
bool SegmentOverlapsBox(const Vec3& a, const Vec3& b, const small3::Aabb& box) {
    const Vec3 d = Sub(b, a);
    const Vec3 ext = {(box.max.x - box.min.x) * 0.5f, (box.max.y - box.min.y) * 0.5f,
                      (box.max.z - box.min.z) * 0.5f};
    // Segment midpoint relative to the box centre.
    const Vec3 m = {(a.x + b.x) * 0.5f - (box.min.x + box.max.x) * 0.5f,
                    (a.y + b.y) * 0.5f - (box.min.y + box.max.y) * 0.5f,
                    (a.z + b.z) * 0.5f - (box.min.z + box.max.z) * 0.5f};
    const Vec3 ad = {std::fabs(d.x), std::fabs(d.y), std::fabs(d.z)};
    // Box face axes.
    const float gap = std::max({std::fabs(m.x) - ad.x * 0.5f - ext.x, std::fabs(m.y) - ad.y * 0.5f - ext.y,
                                std::fabs(m.z) - ad.z * 0.5f - ext.z});
    if (gap > 0.0f) return false;
    // Cross products of the segment direction with the box axes.
    if (std::fabs(m.y * d.z - m.z * d.y) - (ext.y * ad.z + ext.z * ad.y) > 0.0f) return false;
    if (std::fabs(m.z * d.x - m.x * d.z) - (ext.x * ad.z + ext.z * ad.x) > 0.0f) return false;
    if (std::fabs(m.x * d.y - m.y * d.x) - (ext.x * ad.y + ext.y * ad.x) > 0.0f) return false;
    return true;
}

}  // namespace navpower::r30
