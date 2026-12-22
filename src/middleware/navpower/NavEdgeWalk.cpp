#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavEdgeWalk.h"

#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound23.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <new>
#include <vector>

namespace navpower::edgewalk {

namespace {

constexpr float kTinyDenominator = 1.0842022e-19f;  // 2^-63

Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 NormalizeOrZero(const Vec3& v) {
    const float len = std::sqrt(Dot(v, v));
    if (len - kTinyDenominator < 0.0f) return {0.0f, 0.0f, 0.0f};
    return {v.x / len, v.y / len, v.z / len};
}

Area& Mutable(const Area& a) { return const_cast<Area&>(a); }

void ClearWithSubAreas(const Area& a) {
    SetVisitStamp(Mutable(a), 0);
    if (!a.subAreas_4) return;
    const Area* sub = a.subAreas_4->First();
    for (uint32_t i = 0; i < a.subAreas_4->count_0; ++i, sub = sub->NextSubArea())
        SetVisitStamp(Mutable(*sub), 0);
}

// Restricted for the walk: inclusion bits set but not matching the filter.
bool InclusionBlocked(const Area& a, const spatial::AreaFilter& f) {
    return a.includeBits_24 != 0 && (f.inclusion_8 & a.includeBits_24) == 0;
}
// Excluded dynamic area.
bool ExclusionBlocked(const Area& a, const spatial::AreaFilter& f) {
    if (!a.IsDynamic()) return false;
    const uint32_t bits = a.ExcludeBits();
    return f.mode_0 == 0 ? (f.exclusion_4 & bits) != 0 : (f.exclusion_4 & ~bits) == 0;
}

}  // namespace

// NOTE: the port's NavPower system does not expose the registry yet; a single process-wide
// registry stands in for system->+8->+4.
StampRegistry* CurrentStampRegistry() {
    return api::System().parts_8->Planner();
}

// @func 0x00616230 ClearVisitStamps
void ClearVisitStamps(const area::PlanLayer& layer) {
    for (int32_t g = 0; g < layer.slotCount_1C; ++g) {
        const area::Graph* graph = layer.slots_20[g];
        if (!graph) continue;
        const Area* end = graph->StaticAreasEnd();
        for (const Area* a = graph->staticAreas_14; a && a < end; a = a->NextStatic())
            ClearWithSubAreas(*a);
        for (int32_t i = 0; i < graph->dynamicAreas_64.count_68; ++i)
            ClearWithSubAreas(*static_cast<const Area*>(graph->dynamicAreas_64.data_64[i]));
    }
}

// Next stamp value; when the counter is exhausted every stamp in every space is wiped and
// counting restarts at 1.
static void NextStamp(StampRegistry* reg) {
    if (reg->stamp_18 < 0xFFFF) {
        ++reg->stamp_18;
        return;
    }
    for (int32_t t = 0; t < reg->spaceTables_4.count; ++t) {
        const area::PlanLayerTable* table = reg->spaceTables_4.data[t];
        for (const area::PlanLayer* layer : table->layers_8) {
            if (layer && layer->graphCount_18 != 0) ClearVisitStamps(*layer);
        }
    }
    reg->stamp_18 = 1;
}

// @func 0x00628B00 AcquireVisitStamp
void AcquireVisitStamp(StampRegistry** out) {
    StampRegistry* reg = CurrentStampRegistry();
    *out = reg;
    NextStamp(reg);
    reg->stampTaken_1C = 1;
}

// @func 0x00643274 TraceSearchPath
void TraceSearchPath(const Area* goal, const Area* start, uint16_t stamp, HeapArray<const Area*>* out) {
    out->PushBack(start);
    const Area* node = start;
    for (int32_t steps = 1; node != goal; ++steps) {
        node = node->searchParent_C;
        if (VisitStamp(*node) != stamp || steps > 9999) {
            out->count = 0;
            r8::Memory().Free(out->data);
            out->capacity = 0;
            out->data = nullptr;
            return;
        }
        out->PushBack(node);
    }
}

// @func 0x006289E0 AdvanceVisitStamp
void AdvanceVisitStamp(StampRegistry* const* holder) { NextStamp(*holder); }

bool CanEnter(const Area& from, const Area& next, const spatial::AreaFilter& filter) {
    if (InclusionBlocked(next, filter) && !InclusionBlocked(from, filter)) return false;
    if (ExclusionBlocked(next, filter) && !ExclusionBlocked(from, filter)) return false;
    return true;
}

// @func 0x00627EB8 QueueCorridorNeighbours
void QueueCorridorNeighbours(const Area* area, const Plane& plane, uint16_t stamp,
                             const spatial::AreaFilter& filter, float halfWidth, AreaQueue& queue) {
    const uint32_t n = area->EdgeCount();
    for (uint32_t i = 0; i < n; ++i) {
        const Area* next = area->Edges()[i].link_0;
        if (!next || VisitStamp(*next) == stamp || !CanEnter(*area, *next, filter)) continue;
        const float da = Dot(plane.normal, area->Corner(i)) - plane.offset;
        const float db = Dot(plane.normal, area->Corner((i + 1) % n)) - plane.offset;
        if (!(da > -halfWidth && db < halfWidth)) continue;
        Mutable(*next).searchParent_C = area;
        queue.Push(next);
        SetVisitStamp(Mutable(*next), stamp);
        if (da > halfWidth && db < -halfWidth) return;
    }
}

// @func 0x0062AAB8 FindCorridorPath
bool FindCorridorPath(const Vec3& from, const Area* startArea, const Vec3& to,
                      const Area* goalArea, const spatial::AreaFilter& filter,
                      spatial::PodArray<const Area*>* path) {
    if (startArea == goalArea) {
        if (path) path->PushBack(startArea);
        return true;
    }
    StampRegistry* stamps = nullptr;
    AcquireVisitStamp(&stamps);
    const uint16_t stamp = static_cast<uint16_t>(stamps->stamp_18);

    const Vec3& c0 = startArea->Corner(0);
    const Vec3 up = NormalizeOrZero(
        Cross(Sub(startArea->Corner(1), c0), Sub(startArea->Corner(startArea->NormalVertex()), c0)));
    Plane plane;
    plane.normal = NormalizeOrZero(Cross(Sub(to, from), up));
    plane.offset = Dot(plane.normal, from);
    const float halfWidth = small2::GetCurrentContextValue() * 1.0e-5f;

    AreaQueue queue;
    queue.Push(startArea);
    Mutable(*startArea).searchParent_C = nullptr;
    SetVisitStamp(Mutable(*startArea), stamp);

    bool found = false;
    while (!queue.Empty()) {
        const Area* area = queue.Pop();
        if (area != goalArea) {
            QueueCorridorNeighbours(area, plane, stamp, filter, halfWidth, queue);
            continue;
        }
        if (path) {
            const int32_t first = 0;  // the original reverses the whole array
            for (const Area* a = area; a; a = a->searchParent_C) path->PushBack(a);
            // Collected goal-first: reverse into start-to-goal order.
            for (int32_t lo = first, hi = path->count - 1; lo < hi; ++lo, --hi) {
                const Area* t = path->data[lo];
                path->data[lo] = path->data[hi];
                path->data[hi] = t;
            }
        }
        found = true;
        break;
    }
    stamps->stampTaken_1C = 0;
    return found;
}

// @func 0x006581D0 StepAcrossPlane
bool StepAcrossPlane(const Area* area, const Plane& plane, uint16_t stamp,
                     const spatial::AreaFilter& filter, PlaneWalk& walk, const Area** nextArea,
                     float maxLength) {
    const int32_t n = static_cast<int32_t>(area->EdgeCount());
    for (int32_t i = 0; i < n; ++i) {
        const Vec3& a = area->Corner(static_cast<uint32_t>(i));
        const Vec3& b = area->Corner(static_cast<uint32_t>((i + 1) % n));
        const float da = Dot(plane.normal, a) - plane.offset;
        const float db = Dot(plane.normal, b) - plane.offset;
        if (!(da >= 0.0f && db <= 0.0f)) continue;

        // Edge i is where the walk leaves this area.
        const Area* neighbour = area->Edges()[i].link_0;
        if (neighbour && (VisitStamp(*neighbour) == stamp || !CanEnter(*area, *neighbour, filter)))
            neighbour = nullptr;

        Vec3 hit = a;
        const float span = db - da;
        if (std::fabs(span) > kTinyDenominator) {
            const float t = -da / span;
            hit = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
        }
        const Vec3 step = Sub(hit, walk.position_0);
        const float stepLength = std::sqrt(Dot(step, step));
        const float total = stepLength + walk.travelled_18;
        if (total >= maxLength) {
            const float s = (maxLength - walk.travelled_18) / stepLength;
            walk.position_0 = {walk.position_0.x + step.x * s, walk.position_0.y + step.y * s,
                               walk.position_0.z + step.z * s};
            walk.travelled_18 = maxLength;
            walk.area_C = area;
            walk.done_10 = 0;
            walk.edge_14 = -1;
            *nextArea = area;
            return true;
        }
        walk.position_0 = hit;
        walk.area_C = area;
        walk.travelled_18 = total;
        walk.edge_14 = i;
        if (!neighbour) {
            walk.done_10 = 1;
            *nextArea = area;
            return true;
        }
        *nextArea = neighbour;
        SetVisitStamp(Mutable(*neighbour), stamp);
        return false;
    }
    walk.done_10 = 1;
    *nextArea = area;
    return true;
}

// @func 0x00659E00 WalkStraight
void WalkStraight(const Area* area, const Vec3& start, const Vec3& direction,
                  const spatial::AreaFilter& filter, PlaneWalk& walk,
                  spatial::PodArray<WalkRecord>* records, float maxLength) {
    StampRegistry* stamps = nullptr;
    AcquireVisitStamp(&stamps);
    const uint16_t stamp = static_cast<uint16_t>(stamps->stamp_18);
    SetVisitStamp(Mutable(*area), stamp);

    const Vec3 origin = spatial::ClosestPointOnArea(*area, start, nullptr);
    const Vec3& c0 = area->Corner(0);
    const Vec3 normal = NormalizeOrZero(Cross(Sub(area->Corner(1), c0), Sub(area->Corner(area->NormalVertex()), c0)));
    // Cutting plane: contains the start point, the walk direction and the area normal.
    Plane plane;
    plane.normal = NormalizeOrZero(Cross(direction, normal));
    plane.offset = Dot(plane.normal, origin);

    walk.done_10 = 0;
    walk.area_C = area;
    walk.edge_14 = -1;
    walk.position_0 = origin;
    walk.travelled_18 = 0.0f;

    if (records && records->capacity <= 7) records->Reserve(8);

    const Area* current = area;
    bool finished = false;
    while (!finished) {
        const Vec3 from = walk.position_0;
        const Area* next = nullptr;
        finished = StepAcrossPlane(current, plane, stamp, filter, walk, &next, maxLength);
        current = next;
        if (records) records->PushBack(WalkRecord{0, from, walk.position_0, walk.area_C, 0});
    }
    stamps->stampTaken_1C = 0;
}

namespace {

Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Scale(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }

Vec3 AreaNormal(const Area& a) {
    const Vec3& c0 = a.Corner(0);
    return NormalizeOrZero(Cross(Sub(a.Corner(1), c0), Sub(a.Corner(a.NormalVertex()), c0)));
}

Vec3 ClosestPointOnSegment(const Vec3& a, const Vec3& b, const Vec3& p) {
    const Vec3 e = Sub(b, a);
    float t = Dot(e, Sub(p, a)) / (Dot(e, e) + kTinyDenominator);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return Add(a, Scale(e, t));
}

}  // namespace

// @func 0x00658E94 IsBetterExitEdge
bool IsBetterExitEdge(const Vec3& point, const Vec3& direction, const Vec3& up,
                      const EdgeRef& edge, float bestAlignment, float maxDistance) {
    const Area& a = *edge.area;
    const uint32_t n = a.EdgeCount();
    const Vec3& from = a.Corner(static_cast<uint32_t>(edge.edge));
    const Vec3& to = a.Corner(static_cast<uint32_t>(edge.edge + 1) % n);
    const Vec3 outward = NormalizeOrZero(Cross(up, Sub(to, from)));
    if (Dot(outward, direction) >= bestAlignment) return false;
    const Vec3 closest = ClosestPointOnSegment(from, to, point);
    return Length(Sub(closest, point)) <= maxDistance + 1.0e-6f;
}

// @func 0x00659080 PreferNeighbouringExitEdge
void PreferNeighbouringExitEdge(const Vec3& point, const Vec3& direction, const Vec3& up,
                                const Vec3& exitPoint, EdgeRef& edge) {
    const Area& a = *edge.area;
    const int32_t n = static_cast<int32_t>(a.EdgeCount());
    const Vec3& from = a.Corner(static_cast<uint32_t>(edge.edge));
    const Vec3& to = a.Corner(static_cast<uint32_t>((edge.edge + 1) % n));
    const Vec3 outward = Cross(up, Sub(to, from));
    if (!(Dot(outward, direction) >= 0.0f)) return;

    // The chosen edge faces along the walk: when a corner neighbour is just as close but
    // less aligned with the direction, leave through that one instead.
    const float alignment = Dot(NormalizeOrZero(outward), direction);
    const float distance = Length(Sub(exitPoint, point));
    EdgeRef next{edge.area, edge.edge + 1 < n ? edge.edge + 1 : 0};
    if (IsBetterExitEdge(point, direction, up, next, alignment, distance)) {
        edge = next;
        return;
    }
    EdgeRef previous{edge.area, edge.edge - 1 >= 0 ? edge.edge - 1 : n - 1};
    if (IsBetterExitEdge(point, direction, up, previous, alignment, distance)) edge = previous;
}

// @func 0x00659340 FindExitEdge
bool FindExitEdge(const Vec3& position, const Vec3& displacement, const Area* area,
                  const Vec3& normal, Vec3& endPoint, EdgeRef& exit) {
    // Work in the area's plane.
    const Vec3 move = Sub(displacement, Scale(normal, Dot(normal, displacement)));
    const Vec3 origin = Sub(position, Scale(normal, Dot(normal, Sub(position, area->center_10))));
    if (move.x == 0.0f && move.y == 0.0f && move.z == 0.0f) {
        endPoint = origin;
        return false;
    }
    const Vec3 side = Cross(normal, move);
    if (side.x == 0.0f && side.y == 0.0f && side.z == 0.0f) {
        endPoint = origin;
        return false;
    }

    const float tolerance = small2::GetCurrentContextValue() * 0.01f;
    const int32_t n = static_cast<int32_t>(area->EdgeCount());
    const float originSide = Dot(side, origin);
    float bestT = FLT_MAX;
    // Look for the edge the movement line leaves through: edges whose start corner lies on
    // one side of the line and end corner on the other.
    bool startBehind = n > 0 && originSide > Dot(side, area->Corner(0));
    const bool firstBehind = startBehind;
    for (int32_t i = 0; i < n; ++i) {
        const int32_t j = (i + 1) % n;
        const Vec3& a = area->Corner(static_cast<uint32_t>(i));
        const Vec3& b = area->Corner(static_cast<uint32_t>(j));
        const bool endBehind = (i == n - 1) ? firstBehind : originSide > Dot(side, b);
        if (startBehind && !endBehind) {
            const Vec3 inward = Cross(normal, Sub(b, a));
            const float denom = Dot(inward, move);
            if (denom < -kTinyDenominator) {
                const float t = Dot(inward, Sub(a, origin)) / denom;
                if (-tolerance < t && t < bestT) {
                    bestT = t;
                    exit = {area, i};
                    endPoint = Add(origin, Scale(move, t));
                }
            }
        }
        startBehind = endBehind;
    }
    if (bestT <= 1.0f) return true;
    if (bestT < FLT_MAX) {
        // The exit lies beyond the end of the move: the walk stops inside the area.
        endPoint = Add(origin, move);
        return false;
    }

    // Nothing crossed (start outside the polygon or degenerate): leave through the nearest
    // edge.
    float bestDistSq = FLT_MAX;
    for (int32_t i = 0; i < n; ++i) {
        const Vec3 p = ClosestPointOnSegment(area->Corner(static_cast<uint32_t>(i)),
                                             area->Corner(static_cast<uint32_t>((i + 1) % n)),
                                             position);
        const Vec3 d = Sub(p, position);
        const float distSq = Dot(d, d);
        if (distSq < bestDistSq) {
            bestDistSq = distSq;
            exit = {area, i};
            endPoint = p;
        }
    }
    if (!exit.area) {
        endPoint = origin;
        return false;
    }
    PreferNeighbouringExitEdge(position, move, normal, endPoint, exit);
    return true;
}

// @func 0x0065A524 WalkAlongSurface
void WalkAlongSurface(const Area* area, const Vec3& start, const Vec3& direction,
                      const spatial::AreaFilter& filter, PlaneWalk& walk,
                      spatial::PodArray<WalkRecord>* records, float maxLength) {
    Vec3 position = spatial::ClosestPointOnArea(*area, start, nullptr);
    walk.travelled_18 = 0.0f;
    // Remaining movement, kept in the plane of the current area.
    Vec3 normal = AreaNormal(*area);
    Vec3 remaining =
        Scale(NormalizeOrZero(Sub(direction, Scale(normal, Dot(normal, direction)))), maxLength);
    const Area* previous = nullptr;

    for (;;) {
        normal = AreaNormal(*area);
        EdgeRef exit{nullptr, -1};
        Vec3 end{};
        const bool leaves = FindExitEdge(position, remaining, area, normal, end, exit);
        if (records) records->PushBack(WalkRecord{0, position, end, area, 0});

        if (!leaves) {
            walk.position_0 = end;
            walk.area_C = area;
            walk.done_10 = 0;
            walk.edge_14 = -1;
            walk.travelled_18 += Length(remaining);
            return;
        }

        const float stepLength = Length(Sub(end, position));
        walk.travelled_18 += stepLength;
        const Area* next =
            exit.area->Edges()[exit.edge].link_0;
        // Stop at walls, at areas the filter excludes, and when the walk would go straight
        // back into the area it just left.
        if (!next || ExclusionBlocked(*next, filter) || InclusionBlocked(*next, filter) ||
            next == previous) {
            walk.position_0 = end;
            walk.edge_14 = exit.edge;
            walk.area_C = area;
            walk.done_10 = 1;
            return;
        }
        position = end;

        const float remainingLength = Length(remaining);
        if (stepLength >= remainingLength) {
            remaining = small::g_defaultVector;
        } else {
            remaining = Scale(remaining, (remainingLength - stepLength) / remainingLength);
            // Fold the remaining movement over the shared edge into the neighbour's plane:
            // keep its component along the edge and turn the across-edge component.
            const int32_t n = static_cast<int32_t>(exit.area->EdgeCount());
            const Vec3 along = NormalizeOrZero(
                Sub(exit.area->Corner(static_cast<uint32_t>((exit.edge + 1) % n)),
                    exit.area->Corner(static_cast<uint32_t>(exit.edge))));
            const Vec3 acrossHere = Cross(along, normal);
            const Vec3 acrossThere = Cross(along, AreaNormal(*next));
            remaining = Add(Scale(along, Dot(along, remaining)),
                            Scale(acrossThere, Dot(acrossHere, remaining)));
        }
        previous = area;
        area = next;
    }
}

// @func 0x0065AF68 Walk
void Walk(const Area* area, const Vec3& start, const Vec3& direction, uint32_t /*unused*/,
          const spatial::AreaFilter& filter, const WalkMode& mode, PlaneWalk& walk,
          spatial::PodArray<WalkRecord>* records, float maxLength) {
    if (mode.mode_0 == 1)
        WalkStraight(area, start, direction, filter, walk, records, maxLength);
    else
        WalkAlongSurface(area, start, direction, filter, walk, records, maxLength);
}

// @func 0x0062B1E0 FindCorridorPathCopy
r13::CopiedWordArray* FindCorridorPathCopy(const Vec3& from, const Area* startArea, const Vec3& to,
                                           const Area* goalArea, const spatial::AreaFilter& filter) {
    spatial::PodArray<const Area*> scratch;
    scratch.category = r13::g_wordArrayCategory;
    scratch.Reserve(20);
    r13::CopiedWordArray* result = nullptr;
    if (FindCorridorPath(from, startArea, to, goalArea, filter, &scratch)) {
        void* storage = r8::Memory().Allocate(sizeof(r13::CopiedWordArray), r23::g_corridorRecordCategory);
        result = new (storage) r13::CopiedWordArray(r13::WordArray{scratch.data, scratch.count});
    }
    scratch.Release();
    return result;
}

// @func 0x0065876C FindNearestWall
// NOTE: the original queues the areas in a pooled linked list (NodePool, 100 nodes per
// chunk); a vector-backed queue does the same job here.
bool FindNearestWall(const Area* area, const Vec3& point, const spatial::AreaFilter& filter, Vec3& wallPoint,
                     float maxDistance) {
    if (!area || ExclusionBlocked(*area, filter) || InclusionBlocked(*area, filter)) return false;
    StampRegistry* stamps = nullptr;
    AcquireVisitStamp(&stamps);
    const uint16_t stamp = static_cast<uint16_t>(stamps->stamp_18);

    const float reach = std::min(maxDistance, FLT_MAX);
    float best = reach * reach;
    bool clear = true;
    std::vector<const Area*> queue{area};
    SetVisitStamp(Mutable(*area), stamp);
    for (size_t head = 0; head < queue.size(); ++head) {
        const Area* current = queue[head];
        const uint32_t n = current->EdgeCount();
        for (uint32_t i = 0; i < n; ++i) {
            const Vec3& a = current->Corner(i);
            const Vec3 ab = Sub(current->Corner((i + 1) % n), a);
            float t = Dot(Sub(point, a), ab) / (Dot(ab, ab) + kTinyDenominator);
            t = std::min(std::max(t, 0.0f), 1.0f);
            const Vec3 onEdge{a.x + ab.x * t, a.y + ab.y * t, a.z + ab.z * t};
            const Vec3 d = Sub(onEdge, point);
            const float dist2 = Dot(d, d);
            if (dist2 >= best) continue;
            const Area* next = current->Edges()[i].link_0;
            if (!next || ExclusionBlocked(*next, filter) || InclusionBlocked(*next, filter)) {
                best = dist2;
                clear = false;
                wallPoint = onEdge;
            } else if (VisitStamp(*next) != stamp) {
                queue.push_back(next);
                SetVisitStamp(Mutable(*next), stamp);
            }
        }
    }
    stamps->stampTaken_1C = 0;
    return clear;
}

// @func 0x006290C8 WalkWithinVerticalPlane
void WalkWithinVerticalPlane(const Area* area, const Vec3& start, const Vec3& direction,
                             const spatial::AreaFilter& filter, PlaneWalk& walk,
                             spatial::PodArray<WalkRecord>* records, float maxLength) {
    const Vec3 origin = spatial::ClosestPointOnArea(*area, start, nullptr);
    StampRegistry* stamps = nullptr;
    AcquireVisitStamp(&stamps);
    const uint16_t stamp = static_cast<uint16_t>(stamps->stamp_18);
    if (records) records->count = 0;

    // Cutting plane: vertical (contains the system up vector), through the start, along the
    // walk direction.
    Vec3 up{};
    r22::GetSystemReferenceVector(&up);
    r23::Plane plane;
    plane.normal = NormalizeOrZero(Cross(direction, up));
    plane.offset = Dot(plane.normal, origin);

    const Area* current = area;
    Vec3 position = origin;
    float travelled = 0.0f;
    int32_t lastEdge = -1;
    bool first = true;
    for (;;) {
        const bool currentBlocked = ExclusionBlocked(*current, filter) || InclusionBlocked(*current, filter);
        SetVisitStamp(Mutable(*current), stamp);

        spatial::AreaEdgeRef exit{nullptr, -1};
        Vec3 exitPoint{};
        r23::FindPlaneExitEdge(*current, plane, &exit, &exitPoint);
        if (!exit.area) {
            // Nowhere to leave through: stop where we are.
            walk.position_0 = position;
            walk.area_C = current;
            walk.done_10 = 1;
            if (first) {
                if (records) records->PushBack(WalkRecord{0, origin, origin, area, 0});
                Vec3 boundary{};
                spatial::AreaEdgeRef edge{nullptr, -1};
                spatial::ClosestPointOnAreaBoundary(*area, origin, &boundary, &edge);
                walk.edge_14 = edge.edge;
                walk.travelled_18 = 0.0f;
            } else {
                walk.edge_14 = lastEdge;
                walk.travelled_18 = travelled;
            }
            break;
        }

        // Horizontal length of this leg (the part across the up vector).
        const Vec3 leg = Sub(exitPoint, position);
        const float along = Dot(up, leg);
        const Vec3 across{leg.x - up.x * along, leg.y - up.y * along, leg.z - up.z * along};
        const float length = std::sqrt(Dot(across, across));
        if (length > maxLength - travelled) {
            // The distance runs out inside this area.
            const float t = length > kTinyDenominator ? (maxLength - travelled) / length : 0.0f;
            const Vec3 end{position.x + t * leg.x, position.y + t * leg.y, position.z + t * leg.z};
            if (records) records->PushBack(WalkRecord{0, position, end, current, 0});
            walk.position_0 = end;
            walk.area_C = current;
            walk.done_10 = 0;
            walk.edge_14 = -1;
            walk.travelled_18 = maxLength;
            break;
        }
        travelled += length;

        // Continue into the neighbour unless it is a wall, already visited, or blocked by the
        // filter while this area is not.
        const Area* next = exit.area->Edges()[exit.edge].link_0;
        const bool stop = !next || VisitStamp(*next) == stamp ||
                          ((ExclusionBlocked(*next, filter) || InclusionBlocked(*next, filter)) && !currentBlocked);
        if (records) records->PushBack(WalkRecord{0, position, exitPoint, current, 0});
        if (stop) {
            walk.position_0 = exitPoint;
            walk.area_C = current;
            walk.done_10 = 1;
            walk.edge_14 = exit.edge;
            walk.travelled_18 = travelled;
            break;
        }
        position = exitPoint;
        lastEdge = exit.edge;
        current = next;
        first = false;
    }
    stamps->stampTaken_1C = 0;
}

// @func 0x0061B084 RemoveVisitedAreas
void RemoveVisitedAreas(uint16_t stamp, HeapArray<const Area*>& areas) {
    HeapArray<const Area*> kept;
    kept.category = r13::g_wordArrayCategory;
    if (areas.count > 0) kept.Reserve(areas.count);
    for (int32_t i = 0; i < areas.count; ++i)
        if (VisitStamp(*areas.data[i]) != stamp) kept.PushBack(areas.data[i]);
    if (areas.data) r8::Memory().Free(areas.data);
    areas.data = kept.data;
    areas.count = kept.count;
    areas.capacity = kept.capacity;
}

}  // namespace navpower::edgewalk

