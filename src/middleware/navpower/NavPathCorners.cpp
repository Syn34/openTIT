// SmartPath corners: the path markers (string-pulled corners through the unfolded path
// frame), the optional detours around corners that hit an inner vertex, and the corner list
// handed to the client (TargetPair::NextCorners).
#include "middleware/navpower/NavRound23.h"

#include <cmath>
#include <algorithm>
#include <cstdint>
#include <vector>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound26.h"
#include "middleware/navpower/NavRound30.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::r23 {

namespace {

Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Scale(const Vec3& a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }
Vec3 Cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
constexpr float kTinyLength = 1.0842022e-19f;  // 2^-63
Vec3 UnitOrZero(const Vec3& v) {
    const float len = Length(v);
    return len - kTinyLength >= 0.0f ? Scale(v, 1.0f / len) : Vec3{0, 0, 0};
}
// Signed area of the triangle (o, a, b) in the x/y plane (positive: b left of o->a).
float Cross2(const Vec3& o, const Vec3& a, const Vec3& b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

const area::Area* AreaAt(const spatial::PodArray<const area::Area*>& areas, int32_t i) {
    return areas.data[i];
}

// Steps whose corner on the given side is shared with the previous step (the path turns
// around the same vertex) are skipped when the funnel restarts after a corner there.
uint32_t SharedCornerFlag(uint32_t markerKind) {
    if (markerKind == kMarkerExitCorner) return kStepPrevAfterEdge;
    if (markerKind == kMarkerEntryCorner) return kStepPrevBeforeEdge;
    return 0;
}
int32_t SkipSharedCornerSteps(const spatial::PodArray<PathStep>& steps, int32_t next, uint32_t markerKind) {
    const uint32_t flag = SharedCornerFlag(markerKind);
    if (!flag) return next;
    while (next < steps.count && (steps.data[next].flags_2C & flag)) ++next;
    return next;
}

// Point on a step's crossing (world) at the unfolded point `unfolded` on it.
Vec3 CrossingPoint(const PathStep& step, const Vec3& unfolded) {
    return Add(step.entry_0, Scale(step.direction_18, Length(Sub(unfolded, step.unfoldedEntry_30))));
}

r26::LocalCorner PlainCorner(const Vec3& position, const area::Area* area) {
    r26::LocalCorner c{};
    c.position_0 = position;
    c.area_18 = reinterpret_cast<spaces::Trackable*>(const_cast<area::Area*>(area));  // areas are trackables
    return c;
}

// Adds the leg to the newest corner to *distance (from `start` for the first corner).
void AddLastLeg(const spatial::PodArray<r26::LocalCorner>& out, const Vec3& start, float* distance) {
    if (out.count == 1) *distance += Length(Sub(out.data[0].position_0, start));
    else if (out.count > 1) *distance += Length(Sub(out.data[out.count - 1].position_0, out.data[out.count - 2].position_0));
}

}  // namespace

// @func 0x00646068 MapToUnfoldedStep
// Places `p` (a point of `area`) in the unfolded path frame of `step`: its distance along
// the step's crossing direction from the entry becomes the distance along the unfolded
// crossing, its distance across (direction x area normal) the distance off it.
// NOTE: the original's "across" axis is (u.y, -u.x, u.z) for the unfolded crossing
// direction u; kept as is.
Vec3 MapToUnfoldedStep(const Vec3& p, const area::Area& area, const PathStep& step) {
    const Vec3& a = area.Corner(0);
    const Vec3 normal = UnitOrZero(Cross(Sub(area.Corner(1), a), Sub(area.Corner(area.NormalVertex()), a)));
    const Vec3 u = UnitOrZero(Sub(step.unfoldedExit_3C, step.unfoldedEntry_30));
    const Vec3 rel = Sub(p, step.entry_0);
    const float along = Dot(step.direction_18, rel);
    const float across = Dot(Cross(step.direction_18, normal), rel);
    const Vec3 base = Add(step.unfoldedEntry_30, Scale(u, along));
    return {base.x + u.y * across, base.y - u.x * across, base.z + u.z * across};
}

// @func 0x0064508C FunnelCorner
// String pulling through the unfolded crossings from `from`, starting at step `first`:
// the funnel's sides narrow over the crossings (each pulled in by `padding`, at most a
// quarter of its length, except at ends within `padding` of `origin`) until a crossing
// lies wholly on one side; that side's point is the next corner (kMarkerExitCorner from
// the exit ends, kMarkerEntryCorner from the entry ends). Crossings whose end is shared
// with the previous one skip that side's test (unpadded only). A link step (kind 1) or the
// last step ends the funnel at the closest point of its crossing (kMarkerEnd) unless that
// point is outside the funnel. Link crossings seen from the wrong side are flipped in place.
void FunnelCorner(const Vec3& from, int32_t first, spatial::PodArray<PathStep>& steps, const Vec3& origin,
                  float padding, Vec3* corner, int32_t* cornerStep, uint32_t* kind) {
    *kind = 5;
    const int32_t last = steps.count - 1;
    small3::Segment goal{steps.data[last].unfoldedEntry_30, steps.data[last].unfoldedExit_3C};
    int32_t goalStep = last;
    const bool padded = padding > 0.0f;

    if (first == last) {
        *corner = small3::ClosestPointOnSegment(goal, from);
        *cornerStep = last;
        *kind = kMarkerEnd;
        return;
    }
    Vec3 left{0, 0, 0}, right{0, 0, 0};  // funnel sides: exit-end and entry-end points
    int32_t leftStep = first, rightStep = first;
    for (int32_t k = first; k < last; ++k) {
        PathStep& step = steps.data[k];
        if (step.kind_24 == 1 && !(Cross2(from, step.unfoldedEntry_30, step.unfoldedExit_3C) > 0.0f)) {
            std::swap(step.entry_0, step.exit_C);
            step.direction_18 = Scale(step.direction_18, -1.0f);
            std::swap(step.unfoldedEntry_30, step.unfoldedExit_3C);
        }
        Vec3 exitEnd = step.unfoldedExit_3C, entryEnd = step.unfoldedEntry_30;
        if (padded) {
            const Vec3 edge = Sub(step.unfoldedExit_3C, step.unfoldedEntry_30);
            const float len = Length(edge);
            const float pad = padding - len * 0.25f >= 0.0f ? len * 0.25f : padding;
            const Vec3 inset = Scale(edge, pad / len);
            const float padSq = padding * padding;
            if (Dot(Sub(exitEnd, origin), Sub(exitEnd, origin)) > padSq) exitEnd = Sub(exitEnd, inset);
            if (Dot(Sub(entryEnd, origin), Sub(entryEnd, origin)) > padSq) entryEnd = Add(entryEnd, inset);
        }
        if (k == first) {
            left = exitEnd;
            leftStep = k;
            right = entryEnd;
            rightStep = k;
        } else {
            if (!(step.flags_2C & kStepPrevAfterEdge) || padded) {
                if (Cross2(from, right, exitEnd) <= 0.0f) {
                    *corner = right;
                    *cornerStep = rightStep;
                    *kind = kMarkerEntryCorner;
                    return;
                }
                if (Cross2(from, left, exitEnd) <= 0.0f) {
                    left = exitEnd;
                    leftStep = k;
                }
            }
            if (!(step.flags_2C & kStepPrevBeforeEdge) || padded) {
                if (Cross2(from, left, entryEnd) >= 0.0f) {
                    *corner = left;
                    *cornerStep = leftStep;
                    *kind = kMarkerExitCorner;
                    return;
                }
                if (Cross2(from, right, entryEnd) >= 0.0f) {
                    right = entryEnd;
                    rightStep = k;
                }
            }
        }
        if (step.kind_24 == 1) {
            goal = {step.unfoldedEntry_30, step.unfoldedExit_3C};
            goalStep = k;
            break;
        }
    }
    const Vec3 end = small3::ClosestPointOnSegment(goal, from);
    if (Cross2(from, left, end) >= 0.0f) {
        *corner = left;
        *cornerStep = leftStep;
        *kind = kMarkerExitCorner;
    } else if (Cross2(from, right, end) <= 0.0f) {
        *corner = right;
        *cornerStep = rightStep;
        *kind = kMarkerEntryCorner;
    } else {
        *corner = end;
        *cornerStep = goalStep;
        *kind = kMarkerEnd;
    }
}

// @func 0x00644DB0 AppendCrossingCorners
// Adds a corner where the straight leg from -> to (unfolded) crosses each step strictly
// between fromStep and toStep (area: the step's area), stopping once the request's corner
// count or (exceeded) distance is reached.
void AppendCrossingCorners(const Vec3& from, const Vec3& to, int32_t fromStep, int32_t toStep, const Vec3& start,
                           const spatial::PodArray<const area::Area*>& areas, const spatial::PodArray<PathStep>& steps,
                           const CornerRequest& request, float* distance, spatial::PodArray<r26::LocalCorner>& out) {
    for (int32_t k = fromStep + 1; k < toStep; ++k) {
        const PathStep& step = steps.data[k];
        const Vec3 hit = r30::ClipSegmentAtLinePlane(step.unfoldedEntry_30, step.unfoldedExit_3C, from, to);
        out.PushBack(PlainCorner(CrossingPoint(step, hit), areas.data[k]));
        AddLastLeg(out, start, distance);
        if (out.count >= request.maxCorners_0 || *distance > request.maxDistance_4) return;
    }
}

// @func 0x00646258 CollectCorners
// Turns the path markers into the client's corners for `request`: optionally the start
// point first, optionally a corner at every area crossing between markers, then the
// markers, until maxCorners corners or maxDistance of path. `tolerance` 0 lets a leg after
// a corner start past the steps that share that corner.
void CollectCorners(const Vec3& start, const spatial::PodArray<const area::Area*>& areas, const spatial::PodArray<PathStep>& steps,
                    const spatial::PodArray<PathMarker>& markers, const CornerRequest& request, float tolerance,
                    spatial::PodArray<r26::LocalCorner>& out) {
    out.count = 0;
    if (areas.count == 0 || markers.count == 0) return;
    const int32_t maxCorners = request.maxCorners_0;
    const float maxDistance = request.maxDistance_4;
    float distance = 0.0f;
    auto done = [&] { return out.count >= maxCorners || maxDistance <= distance; };

    if (request.includeStart_9) {
        out.PushBack(PlainCorner(start, areas.data[0]));
        if (out.count >= maxCorners) return;
    }
    for (int32_t i = 0; i < markers.count; ++i) {
        const PathMarker& marker = markers.data[i];
        if (request.everyAreaBoundary_8) {
            Vec3 from;
            int32_t fromStep;
            if (i == 0) {
                from = MapToUnfoldedStep(start, *AreaAt(areas, 0), steps.data[0]);
                fromStep = -1;
            } else {
                const PathMarker& prev = markers.data[i - 1];
                from = prev.vector_C;
                int32_t next = prev.step_18 + 1;
                if (tolerance == 0.0f) next = SkipSharedCornerSteps(steps, next, prev.word_1C);
                fromStep = next - 1;
            }
            AppendCrossingCorners(from, marker.vector_C, fromStep, marker.step_18, start, areas, steps, request,
                                  &distance, out);
            if (done()) return;
        }
        r26::AppendCorner(marker, &distance, start, areas, steps, out);
        if (done()) return;
    }
}

// Where marker computation stopped for a corner around an inner vertex (step/kind), when
// stopping is enabled; step stays -1 otherwise.
struct MarkerStop {
    bool enabled_0 = false;
    int32_t step_4 = -1;
    uint32_t kind_8 = 5;
};
// A corner already detoured around: the crossing (from area, to area) and its kind.
struct VisitedCorner {
    const area::Area* from;
    const area::Area* to;
    uint32_t kind;
};

// @func 0x006469D8 ComputePathMarkers
// Pulls the path tight from `start`: repeatedly takes the funnel's next corner and records
// it as a marker (world point on the crossing plus its unfolded position), restarting the
// funnel there (a link step adds its exit as a second marker and restarts on the far
// side), until the goal, maxCount markers or maxDistance of path. With `stop` enabled, a
// corner around a vertex surrounded by areas that `visited` does not list yet ends the
// computation and is reported in `stop` instead.
void ComputePathMarkers(const Vec3& start, const spatial::PodArray<const area::Area*>& areas, spatial::PodArray<PathStep>& steps,
                        int32_t maxCount, float maxDistance, MarkerStop& stop, const std::vector<VisitedCorner>* visited,
                        spatial::PodArray<PathMarker>& markers) {
    markers.count = 0;
    const Vec3 origin = MapToUnfoldedStep(start, *AreaAt(areas, 0), steps.data[0]);
    Vec3 from = origin;
    int32_t first = 0;
    float travelled = 0.0f;
    while (markers.count < maxCount && travelled < maxDistance) {
        Vec3 corner;
        int32_t cornerStep;
        uint32_t kind;
        FunnelCorner(from, first, steps, origin, 0.0f, &corner, &cornerStep, &kind);
        const float leg = Length(Sub(corner, from));
        const PathStep& step = steps.data[cornerStep];
        if (step.kind_24 == 1) kind = kMarkerLinkEntry;

        if (stop.enabled_0 && cornerStep < areas.count - 1) {
            bool seen = false;
            if (visited)
                for (const VisitedCorner& v : *visited)
                    if (v.from == areas.data[cornerStep] && v.to == areas.data[cornerStep + 1] && v.kind == kind) seen = true;
            if (!seen && ((kind == kMarkerExitCorner && (step.flags_2C & kStepExitCornerInner)) ||
                          (kind == kMarkerEntryCorner && (step.flags_2C & kStepEntryCornerInner)))) {
                stop.step_4 = cornerStep;
                stop.kind_8 = kind;
                return;
            }
        }
        const Vec3 world = CrossingPoint(step, corner);
        markers.PushBack(PathMarker{world, corner, cornerStep, kind});
        if (step.kind_24 == 2) return;
        if (step.kind_24 != 0) {
            // A link: its exit on the far area becomes the next start.
            const refs::RefBlock* link = step.link_28;
            if (!link || !link->object_0) return;
            const Vec3 exit = r22::ClosestPointOnTrackedArea(*reinterpret_cast<const r22::AreaTracker*>(link->object_0), world);
            const Vec3 mapped = MapToUnfoldedStep(exit, *AreaAt(areas, cornerStep + 1), steps.data[cornerStep + 1]);
            markers.PushBack(PathMarker{exit, mapped, cornerStep, kMarkerLinkExit});
            from = mapped;
        } else {
            from = corner;
        }
        first = SkipSharedCornerSteps(steps, cornerStep + 1, kind);
        travelled += leg;
    }
}

// @func 0x006459C0 WalkAroundCorner
// The other way round the vertex the path turns at when crossing from areas[index] to
// areas[index + 1]: walks the areas around that vertex (the exit end for `exitSide`, else
// the entry end) from the crossing until it comes back to areas[index]. The areas from the
// first one off the path back to areas[index] are returned in path order in `out`, and
// *lastOnPath is the index of the last path area passed before leaving it. False (out
// emptied, *lastOnPath -1) when the walk reaches the mesh border or never leaves the path.
bool WalkAroundCorner(int32_t index, const spatial::PodArray<const area::Area*>& areas, bool exitSide, int32_t* lastOnPath,
                      std::vector<const area::Area*>& out) {
    using small3::Polygon;
    using small3::PolygonEdgeRef;
    *lastOnPath = -1;
    const auto* home = reinterpret_cast<const Polygon*>(AreaAt(areas, index));
    PolygonEdgeRef edge = small3::FindEdgeTo(home, reinterpret_cast<const Polygon*>(AreaAt(areas, index + 1)));
    bool leftPath = false;
    int32_t pathIndex = index;
    for (;;) {
        const PolygonEdgeRef across = small3::OppositeEdge(edge);
        if (!across.polygon) break;
        const int32_t edgeCount = static_cast<int32_t>(across.polygon->header_28 & 0x7F);
        edge.polygon = across.polygon;
        edge.index = exitSide ? (across.index > 0 ? across.index - 1 : edgeCount - 1)
                              : (across.index + 1 < edgeCount ? across.index + 1 : 0);
        ++pathIndex;
        const auto* word = reinterpret_cast<const area::Area*>(edge.polygon);  // same record
        if (!leftPath) {
            if (pathIndex <= areas.count - 1 && areas.data[pathIndex] == word) {
                if (edge.polygon == home) break;
                continue;
            }
            *lastOnPath = pathIndex - 1;
            leftPath = true;
            out.push_back(areas.data[pathIndex - 1]);
        }
        out.push_back(word);
        if (edge.polygon == home) {
            std::reverse(out.begin(), out.end());
            return true;
        }
    }
    *lastOnPath = -1;
    out.clear();
    return false;
}

// @func 0x006456FC ReplaceAreaRange
// Replaces areas[first..last] (inclusive) with `replacement`.
void ReplaceAreaRange(const std::vector<const area::Area*>& replacement, int32_t first, int32_t last,
                      spatial::PodArray<const area::Area*>& areas) {
    std::vector<const area::Area*> all(areas.data, areas.data + areas.count);
    all.erase(all.begin() + first, all.begin() + last + 1);
    all.insert(all.begin() + first, replacement.begin(), replacement.end());
    areas.count = 0;
    for (const area::Area* a : all) areas.PushBack(a);
}

// @func 0x0064C794 PlanPathMarkers
// Computes the path markers (ComputePathMarkers). With `detour` set the area chain is
// improved first, up to 100 times: when the markers would turn around a vertex surrounded
// by areas, the chain is rerouted the other way round that vertex if that does not need a
// worse traversal class (dropping any loop the reroute creates within 15 areas) and the
// steps and links are rebuilt (*chainChanged set). False when a rebuild fails.
bool PlanPathMarkers(const Vec3& start, const Vec3& goal, spatial::PodArray<const area::Area*>& areas,
                     spatial::PodArray<PathStep>& steps, spatial::PodArray<PathLink>& links, int32_t maxCount,
                     float maxDistance, const replay::PathSpec& spec, bool detour, bool* chainChanged,
                     spatial::PodArray<PathMarker>& markers) {
    *chainChanged = false;
    if (!detour) {
        MarkerStop stop;
        ComputePathMarkers(start, areas, steps, maxCount, maxDistance, stop, nullptr, markers);
        return true;
    }
    const auto& filter = reinterpret_cast<const spatial::AreaFilter&>(spec);
    std::vector<VisitedCorner> visited;
    for (int32_t pass = 0; pass < 100; ++pass) {
        MarkerStop stop;
        stop.enabled_0 = pass != 99;
        ComputePathMarkers(start, areas, steps, maxCount, maxDistance, stop, &visited, markers);
        const int32_t at = stop.step_4;
        if (at == -1) return true;
        if (at < areas.count - 1) visited.push_back({areas.data[at], areas.data[at + 1], stop.kind_8});

        std::vector<const area::Area*> around;
        int32_t lastOnPath = -1;
        if (!WalkAroundCorner(at, areas, stop.kind_8 == kMarkerExitCorner, &lastOnPath, around)) continue;
        uint32_t pathClass = 1, aroundClass = 1;
        for (int32_t i = at; i <= lastOnPath; ++i) pathClass = std::max(pathClass, spatial::AreaTraversalClass(*AreaAt(areas, i), filter));
        for (const area::Area* a : around) aroundClass = std::max(aroundClass, spatial::AreaTraversalClass(*a, filter));
        if (pathClass < aroundClass) continue;

        ReplaceAreaRange(around, at, lastOnPath, areas);
        // Drop the first loop (an area visited twice) near the reroute.
        const int32_t lo = std::max(at - 1, 0);
        const int32_t hi = std::min(lo + 15, areas.count - 1);
        bool dropped = false;
        for (int32_t a = lo; a <= hi - 1 && !dropped; ++a)
            for (int32_t b = a + 1; b <= hi; ++b)
                if (areas.data[b] == areas.data[a]) {
                    const int32_t removed = b - a;
                    for (int32_t i = a + 1; i + removed < areas.count; ++i) areas.data[i] = areas.data[i + removed];
                    areas.count -= removed;
                    dropped = true;
                    break;
                }

        for (int32_t i = steps.count - 1; i >= 0; --i) {
            if (steps.data[i].link_28) refs::DropReference(steps.data[i].link_28);
            steps.data[i].link_28 = nullptr;
        }
        steps.count = 0;
        for (int32_t i = links.count - 1; i >= 0; --i) {
            if (links.data[i].link_0) refs::DropReference(links.data[i].link_0);
            links.data[i].link_0 = nullptr;
        }
        links.count = 0;
        *chainChanged = true;

        LinkSearchFilter linkFilter{};
        linkFilter.mode_0 = spec.obstacleMode;
        linkFilter.exclusion_4 = spec.obstacleBlockageFlags;
        linkFilter.inclusion_8 = spec.areaUsageFlags;
        linkFilter.linkTypes_C = spec.linkUsageFlags;
        std::vector<const area::Area*> chain;
        if (!BuildPathSteps(start, goal, areas, linkFilter, steps, links)) return false;
    }
    return true;
}

// @func 0x00647478 TargetPair::SyncPathAreas
void TargetPair::SyncPathAreas() {
    while (pathAreas_A8.count > list_98.count) {
        WeakProxy*& last = pathAreas_A8.data[pathAreas_A8.count - 1];
        DropPathArea(last);
        last = nullptr;
        --pathAreas_A8.count;
    }
    if (pathAreas_A8.count < list_98.count) {
        if (pathAreas_A8.capacity < list_98.count) ReservePathAreas(pathAreas_A8, list_98.count);
        for (int32_t i = pathAreas_A8.count; i < list_98.count; ++i) pathAreas_A8.data[i] = nullptr;
        pathAreas_A8.count = list_98.count;
    }
    for (int32_t i = 0; i < list_98.count; ++i) {
        auto* area = reinterpret_cast<WeakTarget*>(const_cast<area::Area*>(list_98.data[i]));  // areas are weak targets
        WeakProxy* proxy = nullptr;
        if (area) {
            proxy = AcquireWeakProxy(area);  // temporary hold
            --proxy->holders_4;
            HoldPathArea(proxy);
        }
        WeakProxy*& slot = pathAreas_A8.data[i];
        if (slot != proxy) {
            DropPathArea(slot);
            slot = proxy;
            HoldPathArea(slot);
        }
        DropPathArea(proxy);
    }
}

// @func 0x0064D818 TargetPair::NextCorners
const spatial::PodArray<r26::LocalCorner>* TargetPair::NextCorners(const CornerRequest& request) {
    auto finish = [&](bool newCorners) {
        if (newCorners) {
            cornerMax_104 = request.maxCorners_0;
            cornerDistance_108 = request.maxDistance_4;
            cornerEveryBoundary_10C = request.everyAreaBoundary_8;
            cornerIncludeStart_10D = request.includeStart_9;
        }
        cornersStamp_100 = ++version_0;
        return &corners_F0;
    };
    if (request.maxCorners_0 <= 0 || request.maxDistance_4 <= 0.0f) {
        corners_F0.count = 0;
        cornersStamp_100 = ++version_0;
        return &corners_F0;
    }
    if (!UpdatePath()) return nullptr;

    bool rebuild = markers_DC.count == 0;
    if (!rebuild) {
        const uint32_t built = markersStamp_EC;
        rebuild = graphStamp_10 > built || filterStamp_34 > built || stamp_3C > built || second_54.stamp_10 > built ||
                  pathStamp_D8 > built;
    }
    if (!rebuild) {
        // Do the markers still reach far enough for the request?
        const PathMarker& lastMarker = markers_DC.data[markers_DC.count - 1];
        if (pathSteps_B8.data[lastMarker.step_18].kind_24 != 2 && request.maxCorners_0 > markers_DC.count) {
            float length = 0.0f;
            Vec3 prev = resolvedPoint_68;
            bool farEnough = false;
            for (int32_t i = 0; i < markers_DC.count && !farEnough; ++i) {
                length += Length(Sub(markers_DC.data[i].point_0, prev));
                prev = markers_DC.data[i].point_0;
                farEnough = request.maxDistance_4 < length;
            }
            rebuild = !farEnough;
        }
    }
    if (!rebuild) {
        if (pointStamp_7C <= markersStamp_EC) {
            // Same start: reuse the corners for the same request.
            const bool sameRequest = request.maxCorners_0 == cornerMax_104 && request.maxDistance_4 == cornerDistance_108 &&
                                     request.everyAreaBoundary_8 == cornerEveryBoundary_10C &&
                                     request.includeStart_9 == cornerIncludeStart_10D;
            if (sameRequest && cornersStamp_100 >= markersStamp_EC) return &corners_F0;
            CollectCorners(resolvedPoint_68, list_98, pathSteps_B8, markers_DC, request, 0.0f, corners_F0);
            return finish(true);
        }
        // The start moved: the markers still hold when the first corner is unchanged.
        const Vec3 from = MapToUnfoldedStep(resolvedPoint_68, *AreaAt(list_98, 0), pathSteps_B8.data[0]);
        Vec3 corner;
        int32_t cornerStep;
        uint32_t kind;
        FunnelCorner(from, 0, pathSteps_B8, from, 0.0f, &corner, &cornerStep, &kind);
        const PathMarker& firstMarker = markers_DC.data[0];
        if (firstMarker.step_18 == cornerStep) {
            const float tolerance = small2::GetCurrentContextValue() * 0.001f;
            const Vec3 d = Sub(corner, firstMarker.vector_C);
            if (Dot(d, d) <= tolerance * tolerance) {
                corners_F0.count = 0;
                CollectCorners(resolvedPoint_68, list_98, pathSteps_B8, markers_DC, request, 0.0f, corners_F0);
                markersStamp_EC = ++version_0;
                return finish(true);
            }
        }
    }

    if (g_traceRebuilds) async::ReportError("rebuilding all corners");
    markers_DC.count = 0;
    bool chainChanged = false;
    const bool ok = PlanPathMarkers(resolvedPoint_68, resolvedSecondPoint_84, list_98, pathSteps_B8, pathLinks_C8,
                                    request.maxCorners_0, request.maxDistance_4, pathSpec_14, flags_38[1] != 0,
                                    &chainChanged, markers_DC);
    if (chainChanged) {
        SyncPathAreas();
        pathStamp_D8 = ++version_0;
    }
    if (!ok) return nullptr;
    corners_F0.count = 0;
    CollectCorners(resolvedPoint_68, list_98, pathSteps_B8, markers_DC, request, 0.0f, corners_F0);
    markersStamp_EC = ++version_0;
    return finish(true);
}

}  // namespace navpower::r23

namespace navpower::r23 {

// @func 0x0064DD50 TargetPair::PointAlongPath
bool TargetPair::PointAlongPath(float distance, bool stopAtLink, PathSample& out) {
    constexpr float kTiny = 1.0842022e-19f;
    out.position_0 = small::g_defaultVector;
    out.kind_C = 0;
    out.area_10 = nullptr;
    out.link_14 = nullptr;
    out.distance_18 = 0.0f;
    out.direction_1C = small::g_defaultVector;

    const CornerRequest request{INT32_MAX, std::max(distance, kTiny), 1, 1};
    const spatial::PodArray<r26::LocalCorner>* corners = NextCorners(request);
    if (!corners || corners->count == 0) return false;

    float travelled = 0.0f;
    for (int32_t i = 0; i + 1 < corners->count; ++i) {
        const r26::LocalCorner& a = corners->data[i];
        const r26::LocalCorner& b = corners->data[i + 1];
        const small::Vec3 seg{b.position_0.x - a.position_0.x, b.position_0.y - a.position_0.y,
                              b.position_0.z - a.position_0.z};
        const float length = std::sqrt(seg.x * seg.x + seg.y * seg.y + seg.z * seg.z);
        out.direction_1C = length > kTiny ? small::Vec3{seg.x / length, seg.y / length, seg.z / length}
                                          : small::g_defaultVector;
        travelled += length;
        if (travelled > distance) {
            // Inside this segment: back off from its end by the overshoot.
            if (length > kTiny) {
                const float back = (travelled - distance) / length;
                out.position_0 = {b.position_0.x - seg.x * back, b.position_0.y - seg.y * back,
                                  b.position_0.z - seg.z * back};
            } else {
                out.position_0 = a.position_0;
            }
            if (a.kind_10 == 1) {
                out.kind_C = 1;
                out.link_14 = a.link_14;
            } else {
                out.area_10 = b.area_18;
            }
            out.distance_18 = distance;
            return true;
        }
        if (stopAtLink && b.kind_10 == 1) {
            out.position_0 = b.position_0;
            out.kind_C = 1;
            out.link_14 = b.link_14;
            out.distance_18 = travelled;
            return true;
        }
    }
    const r26::LocalCorner& last = corners->data[corners->count - 1];
    out.position_0 = last.position_0;
    out.kind_C = 2;
    out.area_10 = last.area_18;
    out.distance_18 = travelled;
    return true;
}

float g_pathLengthCornerDistance = 3.402823466e+38f;

// @func 0x0064E098 TargetPair::PathLength
float TargetPair::PathLength() {
    const CornerRequest request{0x7FFFFFFF, g_pathLengthCornerDistance, 0, 1};
    const spatial::PodArray<r26::LocalCorner>* corners = NextCorners(request);
    if (!corners || corners->count <= 1) return 0.0f;
    float length = 0.0f;
    for (int32_t i = 1; i < corners->count; ++i) {
        const Vec3& a = corners->data[i - 1].position_0;
        const Vec3& b = corners->data[i].position_0;
        const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
        length += std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    return length;
}

}  // namespace navpower::r23

namespace navpower::r23 {

// @func 0x0064D168 CornersAlongAreaChain
// Plans the corners of a path from `from` to `to` through a given area chain without a
// TargetPair: builds the path steps (filter from `spec`), the path markers (as far as the
// markers go, optionally detouring around inner vertices) and turns them into corners with
// the start point first and a corner at every area crossing. Steps and links are released
// before returning. False when the chain cannot be walked.
bool CornersAlongAreaChain(const Vec3& from, const Vec3& to, spatial::PodArray<const area::Area*>& areas,
                           const replay::PathSpec& spec, bool detour, int32_t maxCount,
                           spatial::PodArray<r26::LocalCorner>& out) {
    spatial::PodArray<PathStep> steps{};
    steps.category = r8::g_listCategory;
    spatial::PodArray<PathLink> links{};
    links.category = r8::g_listCategory;
    ReservePathSteps(steps, 20);
    links.Reserve(10);

    const auto& filter = reinterpret_cast<const LinkSearchFilter&>(spec);
    bool ok = false;
    if (BuildPathSteps(from, to, areas, filter, steps, links)) {
        spatial::PodArray<PathMarker> markers{};
        markers.category = r8::g_listCategory;
        markers.Reserve(10);
        bool chainChanged = false;
        if (PlanPathMarkers(from, to, areas, steps, links, maxCount, g_targetPairDefault, spec, detour, &chainChanged,
                            markers)) {
            const CornerRequest request{INT32_MAX, g_targetPairDefault, 1, 1};
            CollectCorners(from, areas, steps, markers, request, 0.0f, out);
            ok = true;
        }
        markers.Release();
    }
    for (int32_t i = links.count - 1; i >= 0; --i)
        if (links.data[i].link_0) refs::DropReference(links.data[i].link_0);
    links.Release();
    for (int32_t i = steps.count - 1; i >= 0; --i)
        if (steps.data[i].link_28) refs::DropReference(steps.data[i].link_28);
    steps.Release();
    return ok;
}

}  // namespace navpower::r23
