#include "middleware/navpower/NavRound30.h"

#include <algorithm>
#include <cmath>
#include <utility>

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
    if (denom == 0.0f) return from;
    const float t = Dot(n, Sub(p0, from)) / denom;
    if (t < 0.0f) return from;
    if (t > 1.0f) return to;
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

// @func 0x00669550 ClipPolygonToPlane
void ClipPolygonToPlane(const ClipPlane& plane, const spatial::PodArray<Vec3>& in, spatial::PodArray<Vec3>& out) {
    const int32_t count = in.count;
    if (count <= 0) return;
    auto crossing = [&](const Vec3& cur, float curDist, const Vec3& prev, float prevDist) {
        const float t = (curDist - plane.offset) / (curDist - prevDist);
        return Vec3{cur.x - t * (cur.x - prev.x), cur.y - t * (cur.y - prev.y), cur.z - t * (cur.z - prev.z)};
    };
    int32_t prevIndex = count - 1;
    float prevDist = Dot(plane.normal, in.data[prevIndex]);
    const bool lastInside = prevDist >= plane.offset;
    bool prevInside = lastInside;
    for (int32_t i = 0; i < count; ++i) {
        const Vec3& cur = in.data[i];
        const float curDist = Dot(plane.normal, cur);
        const bool curInside = i == count - 1 ? lastInside : curDist >= plane.offset;
        const Vec3& prev = in.data[prevIndex % count];
        if (curInside) {
            if (!prevInside) out.PushBack(crossing(cur, curDist, prev, prevDist));
            out.PushBack(cur);
        } else if (prevInside) {
            out.PushBack(crossing(cur, curDist, prev, prevDist));
        }
        prevDist = curDist;
        prevInside = curInside;
        ++prevIndex;
    }
}

// @func 0x0066983C ClipPolygonToPlanes
void ClipPolygonToPlanes(const spatial::PodArray<ClipPlane>& planes, spatial::PodArray<Vec3>& polygon) {
    spatial::PodArray<Vec3> scratch;
    scratch.category = 2;
    scratch.Reserve(planes.count + polygon.count);
    for (int32_t i = 0; i < planes.count; ++i) {
        ClipPolygonToPlane(planes.data[i], polygon, scratch);
        std::swap(polygon.data, scratch.data);
        std::swap(polygon.count, scratch.count);
        std::swap(polygon.capacity, scratch.capacity);
        if (polygon.count == 0) break;
        scratch.count = 0;
    }
    scratch.Release();
}

// @func 0x00669E1C PolygonTouchesRegion
bool PolygonTouchesRegion(const Vec3* points, int32_t count, const spatial::PodArray<ClipPlane>& planes) {
    constexpr float kTiny = 1.0842022e-19f;
    const bool noPlanes = planes.count <= 0;
    if (!noPlanes) {
        // All corners behind one plane: nothing reaches in.
        for (int32_t k = 0; k < planes.count; ++k) {
            const ClipPlane& plane = planes.data[k];
            bool anyInside = false;
            for (int32_t i = 0; i < count && !anyInside; ++i) anyInside = Dot(plane.normal, points[i]) >= plane.offset;
            if (!anyInside) return false;
        }
    }

    // An edge through the region.
    for (int32_t i = 0; i < count; ++i) {
        if (noPlanes) return true;
        const Vec3& from = points[i];
        const Vec3& to = points[(i + count - 1) % count];
        const Vec3 d = {to.x - from.x, to.y - from.y, to.z - from.z};
        float enter = 0.0f, exit = 1.0f;
        bool rejected = false;
        for (int32_t k = 0; k < planes.count && !rejected; ++k) {
            const ClipPlane& plane = planes.data[k];
            const float denom = Dot(d, plane.normal);
            const float gap = plane.offset - Dot(plane.normal, from);
            if (denom < -kTiny)
                exit = std::min(exit, gap / denom);
            else if (denom > kTiny)
                enter = std::max(enter, gap / denom);
            else if (gap > 0.0f)
                rejected = true;  // parallel and outside
            if (enter > exit) rejected = true;
        }
        if (!rejected) return true;
    }

    // Otherwise clip the whole polygon.
    spatial::PodArray<Vec3> polygon;
    polygon.category = 2;
    polygon.Reserve(count + 10);
    for (int32_t i = 0; i < count; ++i) polygon.PushBack(points[i]);
    ClipPolygonToPlanes(planes, polygon);
    const bool touches = polygon.count != 0;
    polygon.Release();
    return touches;
}

// @func 0x00657978 AreaTouchesRegion
bool AreaTouchesRegion(const area::Area& area, const spatial::PodArray<ClipPlane>& planes,
                       const BoundingSphere& bounds) {
    const Vec3 d = {bounds.centre.x - area.center_10.x, bounds.centre.y - area.center_10.y,
                    bounds.centre.z - area.center_10.z};
    const float reach = area.radius_1C + bounds.radius;
    if (!(Dot(d, d) <= reach * reach)) return false;
    Vec3 corners[128];
    const int32_t count = static_cast<int32_t>(area.EdgeCount());
    for (int32_t i = 0; i < count; ++i) corners[i] = area.Corner(static_cast<uint32_t>(i));
    return PolygonTouchesRegion(corners, count, planes);
}

}  // namespace navpower::r30
