// Funnel corners over a walker's unfolded area window, and the walker's corner cache.
#include "middleware/navpower/NavFunnel.h"

#include <algorithm>
#include <cmath>

#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower::funnel {

using small3::Polygon;
using small3::Segment;
using small3::Vec3;

namespace {

const Polygon* Record(const r23::FrameHistory& window, int32_t index) {
    return static_cast<const Polygon* const*>(window.records_BB8.buffer_4.data)[index];
}
int32_t RecordCount(const r23::FrameHistory& window) {
    return static_cast<int32_t>(window.records_BB8.buffer_4.count);
}
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float Dist2(const Vec3& a, const Vec3& b) {
    const Vec3 d = Sub(a, b);
    return d.x * d.x + d.y * d.y + d.z * d.z;
}

// How the exit edge of `poly` sits relative to its entry edge (same test as
// small2::EdgeSet::Adjacency): directly after it (the right portal vertex is shared) or
// directly before it (the left one is).
struct EdgeOrder {
    bool exitFollowsEntry;
    bool exitPrecedesEntry;
};
EdgeOrder OrderOf(const Polygon* poly, const Polygon* from, const Polygon* to) {
    const int32_t n = poly->Count();
    const int32_t d = (poly->IndexOfNeighbour(to) - poly->IndexOfNeighbour(from) + n) % n;
    return {d == 1, d == n - 1};
}

}  // namespace

float AxisCross(int32_t axis, const Vec3& a, const Vec3& b) {
    switch (axis) {
    case 0: return a.y * b.z - a.z * b.y;
    case 1: return a.z * b.x - a.x * b.z;
    case 2: return a.x * b.y - a.y * b.x;
    case 3: return a.z * b.y - a.y * b.z;
    case 4: return a.x * b.z - a.z * b.x;
    case 5: return a.y * b.x - a.x * b.y;
    default: return 0.0f;
    }
}

// @func 0x00665258 StepPastCorner
int32_t StepPastCorner(int32_t kind, const r23::FrameHistory& window, int32_t end, int32_t& index, float clearance) {
    if (clearance > 0.0f) {
        ++index;
        return 1;
    }
    const Polygon* prev = Record(window, index);
    ++index;
    int32_t stepped = 1;
    while (index != end) {
        const Polygon* poly = Record(window, index);
        const Polygon* next = index + 1 < RecordCount(window) ? Record(window, index + 1) : nullptr;
        const EdgeOrder order = OrderOf(poly, prev, next);
        const bool sharesCorner = kind == kRightCorner ? order.exitFollowsEntry
                                : kind == kLeftCorner  ? order.exitPrecedesEntry
                                                       : false;
        if (!sharesCorner) break;
        ++index;
        ++stepped;
        prev = poly;
    }
    return stepped;
}

// @func 0x00665C84 NextCorner
bool NextCorner(const r23::FrameHistory& window, int32_t from, int32_t end, const Vec3& apex, const Segment& goalIn,
                int32_t axis, const Vec3& start, float clearance, Corner& out) {
    out.kind = kNoCorner;
    const bool inset = clearance > 0.0f;
    const float clearance2 = clearance * clearance;
    const int32_t goalKind = window.targetOutside_BCC ? kWindowEnd : kGoal;

    Segment goal = goalIn;
    if (window.targetOutside_BCC) {
        const Vec3& centre = Record(window, RecordCount(window) - 1)->centre_10;
        goal = {centre, centre};
    }
    auto emit = [&out](const Vec3& p, int32_t kind, int32_t index) {
        out.position = p;
        out.kind = kind;
        out.index = index;
        return true;
    };
    if (from == end) return emit(small3::ClosestPointOnSegment(goal, apex), goalKind, end);

    Vec3 left{0, 0, 0}, right{0, 0, 0};
    int32_t leftIndex = -1, rightIndex = -1;
    const Polygon* prev = nullptr;
    for (int32_t i = from;; ++i) {
        const Polygon* poly = Record(window, i);
        const int32_t edge = poly->IndexOfNeighbour(Record(window, i + 1));
        if (edge == -1) return false;
        // The portal into the next record, optionally inset at both ends.
        Vec3 a = poly->vertices_38[edge].position;
        Vec3 b = poly->vertices_38[(edge + 1) % poly->Count()].position;
        if (inset) {
            const Vec3 along = Sub(b, a);
            const float length = std::sqrt(along.x * along.x + along.y * along.y + along.z * along.z);
            const float scale = std::min(clearance, length * 0.25f) / length;
            const Vec3 d{along.x * scale, along.y * scale, along.z * scale};
            if (Dist2(b, start) > clearance2) b = Sub(b, d);
            if (Dist2(a, start) > clearance2) a = {a.x + d.x, a.y + d.y, a.z + d.z};
        }

        if (!prev) {
            left = a;
            right = b;
            leftIndex = rightIndex = i;
        } else {
            const EdgeOrder order = OrderOf(poly, prev, Record(window, i + 1));
            if (!order.exitFollowsEntry || inset) {  // new right side
                if (AxisCross(axis, Sub(left, apex), Sub(b, apex)) <= 0.0f) return emit(left, kLeftCorner, leftIndex);
                if (AxisCross(axis, Sub(right, apex), Sub(b, apex)) <= 0.0f) {
                    right = b;
                    rightIndex = i;
                }
            }
            if (!order.exitPrecedesEntry || inset) {  // new left side
                if (AxisCross(axis, Sub(right, apex), Sub(a, apex)) >= 0.0f) return emit(right, kRightCorner, rightIndex);
                if (AxisCross(axis, Sub(left, apex), Sub(a, apex)) >= 0.0f) {
                    left = a;
                    leftIndex = i;
                }
            }
        }
        if (i + 1 == end) break;
        prev = poly;
    }

    // Reached the last portal: the goal, unless it lies outside the funnel.
    const Vec3 target = small3::ClosestPointOnSegment(goal, apex);
    if (AxisCross(axis, Sub(right, apex), Sub(target, apex)) >= 0.0f) return emit(right, kRightCorner, rightIndex);
    if (AxisCross(axis, Sub(left, apex), Sub(target, apex)) <= 0.0f) return emit(left, kLeftCorner, leftIndex);
    return emit(target, goalKind, end);
}

// @func 0x00666728 CollectCorners
int32_t CollectCorners(const r23::FrameHistory& window, int32_t from, int32_t end, const Vec3& start,
                       const Segment& goal, int32_t maxCorners, Corner* out, float clearance) {
    constexpr int32_t kUpAxis = 2;  // the window is unfolded flat with +Z up
    int32_t index = from;
    Vec3 apex = start;
    int32_t count = 0;
    while (count < maxCorners) {
        Corner corner;
        if (!NextCorner(window, index, end, apex, goal, kUpAxis, start, clearance, corner)) break;
        out[count++] = corner;
        if (corner.index == end || count == maxCorners) break;
        apex = corner.position;
        index = corner.index;
        StepPastCorner(corner.kind, window, end, index, clearance);
    }
    return count;
}

}  // namespace navpower::funnel

namespace navpower::r23 {

// @func 0x0068EB50 WalkerBehavior::UpdateCorners
// NOTE: the original works on the corner block at +0xB8 (two WalkerSlot entries, the count
// field_108 and the dirty flag flag_10C) and does not bound maxCorners; at most two fit.
int32_t WalkerBehavior::UpdateCorners(int32_t maxCorners, const FrameHistory& window, const small3::Segment& goal,
                                      const Vec3& position, float clearance) {
    if (!flag_10C) return static_cast<int32_t>(field_108);
    small2::GetCurrentContextValue();  // NOTE: read and discarded by the original

    // The goal segment in the unfolded space of the window's last area.
    const int32_t last = static_cast<int32_t>(window.records_BB8.buffer_4.count) - 1;
    const small3::Mat44& toLocal = window.frames_FA8[last];
    const small3::Segment localGoal{small3::TransformPoint(toLocal, goal.p0), small3::TransformPoint(toLocal, goal.p1)};

    funnel::Corner corners[2];
    const int32_t count = funnel::CollectCorners(window, window.cursorIndex_1370, last, position, localGoal,
                                                 std::min(maxCorners, 2), corners, clearance * 0.1f);
    field_108 = static_cast<uint32_t>(count);
    WalkerSlot* slots[2] = {&slotA_B8, &slotB_E0};
    for (int32_t i = 0; i < count; ++i) {
        WalkerSlot& slot = *slots[i];
        slot.vector_0 = corners[i].position;
        slot.field_C = corners[i].kind;
        slot.field_10 = corners[i].index;
        slot.flag_14 = corners[i].kind == funnel::kGoal;
        slot.field_18 = 0;
        if (slot.ref_1C.block) {
            refs::DropReference(slot.ref_1C.block);  // NOTE: no system lock here in the original
            slot.ref_1C.block = nullptr;
        }
        // Weak reference to the original area the corner lies on.
        auto* area = static_cast<WeakTarget* const*>(window.areas_BD0.buffer_4.data)[corners[i].index];
        if (!slot.proxy_20 || slot.proxy_20->target_0 != area) {
            if (slot.proxy_20) ReleaseWeakProxy(slot.proxy_20);
            slot.proxy_20 = area ? AcquireWeakProxy(area) : nullptr;
        }
        slot.flag_24 = 0;
    }
    flag_10C = 0;
    return count;
}

}  // namespace navpower::r23
