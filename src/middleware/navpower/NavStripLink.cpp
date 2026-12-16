// Strip links: covering a strip with area pieces, the strip link type and its API.
#include "middleware/navpower/NavStripLink.h"

#include <algorithm>
#include <cmath>
#include <new>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavIslands.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavPointLink.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::area {
float SegmentDistance(const small::Vec3& a0, const small::Vec3& a1, const small::Vec3& b0, const small::Vec3& b1);  // NavGraphStitch.cpp
}

namespace navpower::r23 {

namespace {
constexpr float kTinyLength = 1.0842022e-19f;
constexpr float kMinPiece = 0.001f;  // shorter pieces are dropped

Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 Normalized(const Vec3& v) {
    const float len = std::sqrt(Dot(v, v));
    const float inv = len >= kTinyLength ? 1.0f / len : 0.0f;
    return {v.x * inv, v.y * inv, v.z * inv};
}
Vec3 PointAt(const small3::Segment& s, float t) {
    return {s.p0.x + (s.p1.x - s.p0.x) * t, s.p0.y + (s.p1.y - s.p0.y) * t, s.p0.z + (s.p1.z - s.p0.z) * t};
}
float DistanceToSegment(const Vec3& p, const small3::Segment& s) {
    return r13::DistancePointToSegment(p, r13::Segment{s.p0, s.p1});
}

// Removes from `piece` the part overlapping `other`, keeping the longer remainder when the
// overlap lies strictly inside it.
void TrimOverlap(SegmentCover& piece, float otherFrom, float otherTo) {
    const float lo = std::max(piece.from, otherFrom);
    const float hi = std::min(piece.to, otherTo);
    if (lo >= hi) return;
    if (lo <= piece.from) {
        piece.from = hi;
    } else if (hi >= piece.to) {
        piece.to = lo;
    } else if (lo - piece.from > piece.to - hi) {
        piece.to = lo;
    } else {
        piece.from = hi;
    }
}
}  // namespace

// @func 0x00613104 ClipSegmentToArea
bool ClipSegmentToArea(const area::Area& area, const small3::Segment& segment, float thickness,
                       SegmentCover* out) {
    const Vec3 dir = Sub(segment.p1, segment.p0);
    const Vec3 normal = Normalized(spatial::AreaNormal(area));
    float tMin = 0.0f, tMax = 1.0f;
    // Inside every edge: the edge planes face inwards (normal x edge direction).
    const uint32_t n = area.EdgeCount();
    for (uint32_t i = 0; i < n; ++i) {
        const Vec3& a = area.Corner(i);
        const Vec3 inward = Normalized(Cross(normal, Sub(area.Corner((i + 1) % n), a)));
        const small::Vec4 plane{inward.x, inward.y, inward.z, Dot(inward, a)};
        if (!r18::ClipRayToHalfSpace(plane, segment.p0, dir, &tMin, &tMax)) return false;
    }
    // Within `thickness` of the area's plane on either side.
    const float height = Dot(normal, area.center_10);
    const small::Vec4 below{normal.x, normal.y, normal.z, height - thickness};
    if (!r18::ClipRayToHalfSpace(below, segment.p0, dir, &tMin, &tMax)) return false;
    const small::Vec4 above{-normal.x, -normal.y, -normal.z, -height - thickness};
    if (!r18::ClipRayToHalfSpace(above, segment.p0, dir, &tMin, &tMax)) return false;
    *out = SegmentCover{&area, tMin, tMax, false};
    return true;
}

// @func 0x00610C08 SnapSegmentToArea
bool SnapSegmentToArea(const area::Area& area, const small3::Segment& segment, const small3::Segment& other,
                       float tolerance, SegmentCover* out) {
    const Vec3 p0 = spatial::ClosestPointOnArea(area, segment.p0, nullptr);
    const Vec3 p1 = spatial::ClosestPointOnArea(area, segment.p1, nullptr);
    for (const Vec3* p : {&p0, &p1}) {
        const float d = DistanceToSegment(*p, segment);
        if (d > tolerance || d > DistanceToSegment(*p, other)) return false;
    }
    const Vec3 dir = Sub(segment.p1, segment.p0);
    const float len = std::sqrt(Dot(dir, dir));
    if (len < kTinyLength) return false;
    const Vec3 unit{dir.x / len, dir.y / len, dir.z / len};
    float t0 = Dot(unit, Sub(p0, segment.p0)) / len;
    float t1 = Dot(unit, Sub(p1, segment.p0)) / len;
    if (t0 > t1) std::swap(t0, t1);
    t0 = std::clamp(t0, 0.0f, 1.0f);
    t1 = std::clamp(t1, 0.0f, 1.0f);
    if (t1 - t0 < kMinPiece) return false;
    *out = SegmentCover{&area, t0, t1, false};
    return true;
}

// @func 0x00613504 CoverSegmentWithAreas
std::vector<SegmentCover> CoverSegmentWithAreas(const small3::Segment& segment, const small3::Segment& other,
                                                spatial::SpaceGraphs& layer, float thickness) {
    const Vec3 center{(segment.p0.x + segment.p1.x) * 0.5f, (segment.p0.y + segment.p1.y) * 0.5f,
                      (segment.p0.z + segment.p1.z) * 0.5f};
    const Vec3 d = Sub(segment.p1, segment.p0);
    const float radius = std::sqrt(Dot(d, d)) * 0.5f + thickness;
    const small2::Box box{{std::min(segment.p0.x, segment.p1.x) - thickness,
                           std::min(segment.p0.y, segment.p1.y) - thickness,
                           std::min(segment.p0.z, segment.p1.z) - thickness},
                          {std::max(segment.p0.x, segment.p1.x) + thickness,
                           std::max(segment.p0.y, segment.p1.y) + thickness,
                           std::max(segment.p0.z, segment.p1.z) + thickness}};

    HeapArray<const spatial::Graph*> graphs;
    graphs.category = r8::g_listCategory;
    spatial::CollectGraphsInBox(layer, box, graphs);
    std::vector<const area::Area*> nearby;
    std::vector<SegmentCover> pieces;
    for (int32_t g = 0; g < graphs.count; ++g) {
        spatial::AreaTreeIterator it;
        for (it.Begin(center, radius, *graphs.data[g]); !it.Finished(); it.Advance()) {
            const area::Area* area = it.Current();
            nearby.push_back(area);
            SegmentCover piece;
            if (ClipSegmentToArea(*area, segment, thickness, &piece)) pieces.push_back(piece);
        }
    }
    if (graphs.data) r8::Memory().Free(graphs.data);

    // Where two pieces overlap, the area farther from that stretch of the segment gives way.
    for (size_t i = 0; i < pieces.size(); ++i) {
        for (size_t j = i + 1; j < pieces.size(); ++j) {
            const float lo = std::max(pieces[i].from, pieces[j].from);
            const float hi = std::min(pieces[i].to, pieces[j].to);
            if (lo >= hi) continue;
            const float di = r18::MinDistanceToAreaAt(segment, *pieces[i].area, lo, hi);
            const float dj = r18::MinDistanceToAreaAt(segment, *pieces[j].area, lo, hi);
            SegmentCover& loser = di > dj ? pieces[i] : pieces[j];
            TrimOverlap(loser, lo, hi);
        }
    }
    std::vector<SegmentCover> cover;
    for (const SegmentCover& p : pieces)
        if (p.to - p.from > kMinPiece) cover.push_back(p);

    if (!api::System().parts_8->Planner()->aggressiveLinkSnapping_38) return cover;
    float uncovered = 1.0f;
    for (const SegmentCover& p : cover) uncovered -= p.to - p.from;
    if (uncovered <= 0.1f) return cover;
    // Fill the gaps with pieces of nearby areas snapped onto the segment.
    for (const area::Area* area : nearby) {
        SegmentCover piece;
        if (!SnapSegmentToArea(*area, segment, other, thickness, &piece)) continue;
        piece.snapped = true;
        for (const SegmentCover& c : cover) TrimOverlap(piece, c.from, c.to);
        if (piece.to - piece.from > kMinPiece) cover.push_back(piece);
    }
    return cover;
}

// @func 0x00613DA8 StripLinkType::GenerateLinks
void StripLinkType::GenerateLinks(spatial::SpaceGraphs& layer, void* pending) {
    small3::Segment start = start_64, end = end_7C;
    for (Vec3* p : {&start.p0, &start.p1, &end.p0, &end.p1}) r22::SnapIntoClosestArea(layer, p, maxSnapDist_34);
    const std::vector<SegmentCover> entries = CoverSegmentWithAreas(start, end, layer, maxSnapDist_34);
    const std::vector<SegmentCover> exits = CoverSegmentWithAreas(end, start, layer, maxSnapDist_34);

    islands::IslandRefreshList localRefresh;
    auto& refresh = pending ? *static_cast<islands::IslandRefreshList*>(pending) : localRefresh;
    // A link for every stretch where an entry piece faces an exit piece.
    for (const SegmentCover& in : entries) {
        for (const SegmentCover& out : exits) {
            const float lo = std::max(in.from, out.from);
            const float hi = std::min(in.to, out.to);
            if (lo >= hi) continue;
            // Snapped pieces never link an area to itself.
            if ((in.snapped || out.snapped) && in.area == out.area) continue;
            const small3::Segment entry{spatial::ClosestPointOnArea(*in.area, PointAt(start, lo), nullptr),
                                        spatial::ClosestPointOnArea(*in.area, PointAt(start, hi), nullptr)};
            const small3::Segment exit{spatial::ClosestPointOnArea(*out.area, PointAt(end, lo), nullptr),
                                       spatial::ClosestPointOnArea(*out.area, PointAt(end, hi), nullptr)};
            CreateLinkHalves(*this, const_cast<area::Area&>(*in.area), const_cast<area::Area&>(*out.area), entry,
                             exit, layer, refresh);
        }
    }
    if (!pending && layer.regions_14) islands::RefreshLinkData(*layer.regions_14, localRefresh);
    // NOTE: the original then calls an empty layer hook (0x006150D0).
}

// @func 0x0060FF28 StripLinkType::ExitPoint
Vec3 StripLinkType::ExitPoint(const Vec3& entry) const {
    const bool fromStart = DistanceToSegment(entry, start_64) < DistanceToSegment(entry, end_7C);
    const small3::Segment& src = fromStart ? start_64 : end_7C;
    const small3::Segment& dst = fromStart ? end_7C : start_64;
    // Fraction along the source strip (unclamped; 0 for a degenerate strip).
    const Vec3 d = Sub(src.p1, src.p0);
    const float len = std::sqrt(Dot(d, d));
    const float t = len > kTinyLength ? Dot(d, Sub(entry, src.p0)) / (len * len) : 0.0f;
    return PointAt(dst, t);
}

// @func 0x00A6A454 StripLinkType::EntryEdge
void StripLinkType::EntryEdge(Vec3 out[2]) const {
    out[0] = start_64.p0;
    out[1] = start_64.p1;
}

// @func 0x00A6A490 StripLinkType::ExitEdge
void StripLinkType::ExitEdge(Vec3 out[2]) const {
    out[0] = end_7C.p0;
    out[1] = end_7C.p1;
}

// @func 0x006128A4 CreateStripLinkType
StripLinkType* CreateStripLinkType(area::PlanLayerTable& planner, const small3::Segment& start,
                                   const small3::Segment& end, const replay::LinkData& data, uint32_t replayId) {
    replay::LinkData validated = data;
    api::ValidateLinkData(&validated);
    void* memory = r8::Memory().Allocate(sizeof(StripLinkType), r8::g_listCategory);
    auto* type = new (memory) StripLinkType();
    type->planner_8 = &planner;
    StoreLinkData(*type, validated);
    type->replayId_5C = replayId;
    type->enabled_58 = true;
    type->start_64 = start;
    type->end_7C = end;
    type->field_94 = true;
    // Pair the ends so the rungs start0-end0 and start1-end1 do not cross.
    const float straight = area::SegmentDistance(start.p0, end.p0, start.p1, end.p1);
    const float crossed = area::SegmentDistance(start.p0, end.p1, start.p1, end.p0);
    if (straight < crossed) std::swap(type->end_7C.p0, type->end_7C.p1);
    planner.linkTypes_88.PushBack(type);

    uint32_t layers = type->layers_20;
    for (int32_t i = 0; i < type->links_C.count; ++i) layers &= ~(1u << type->links_C.data[i]->layer_34->field_4);
    for (int bit = 0; bit < 32; ++bit)
        if ((layers & (1u << bit)) && planner.layers_8[bit]) type->GenerateLinks(*planner.layers_8[bit], nullptr);
    return type;
}

}  // namespace navpower::r23

namespace navpower::api {

// NOTE: with profiling enabled the original also times the call.
// @func 0x0062C7F4 CreateLinkStrip
r23::LinkType* CreateLinkStrip(const small3::SharedRef& space, const small::Vec3 start[2], const small::Vec3 end[2],
                               const replay::LinkData& data) {
    PlannerSettings& settings = *System().parts_8->Planner();
    const uint32_t replayId = ++settings.nextLinkId_30;
    replay::LogCreateLinkStrip(reinterpret_cast<replay::SpaceHandle>(&space), replayId, start, end, &data);
    const area::Space* spaceObj = spaces::SpaceOf(space);
    if (!spaceObj) return nullptr;
    const small3::Segment localStart{small3::TransformPoint(spaceObj->transform_7C, start[0]),
                                     small3::TransformPoint(spaceObj->transform_7C, start[1])};
    const small3::Segment localEnd{small3::TransformPoint(spaceObj->transform_7C, end[0]),
                                   small3::TransformPoint(spaceObj->transform_7C, end[1])};
    auto* planner = const_cast<area::PlanLayerTable*>(spaceObj->PlanLayers());
    return r23::CreateStripLinkType(*planner, localStart, localEnd, data, replayId);
}

}  // namespace navpower::api

namespace navpower::api {

// @func 0x0060EBBC PendingStripLinkCreation::Create
void PendingStripLinkCreation::Create() {
    NavLock lock;
    const auto& space = reinterpret_cast<const small3::SharedRef&>(ref_8);  // same one-word slot
    r23::LinkType* link = CreateLinkStrip(space, start_C, end_24, data_40);
    reinterpret_cast<async::TrackedState*>(block_4)->Link(reinterpret_cast<async::LinkPartner*>(link));
}

// @func 0x0060FA88 CreateLinkStripAsync
refs::RefPtr CreateLinkStripAsync(const small3::SharedRef& space, const small::Vec3 start[2],
                                  const small::Vec3 end[2], const replay::LinkData& data) {
    NavLock lock;
    AsyncSimulator* async = System().asyncSim_40;
    refs::RefBlock* block = NewEmptyRefBlock();
    if (async && async->IsSimulating()) {
        auto* pending = new (r8::Memory().Allocate(sizeof(PendingStripLinkCreation), small2::g_defaultTag))
            PendingStripLinkCreation(block);
        reinterpret_cast<small3::SharedRef&>(pending->ref_8).Assign(space);
        pending->start_C[0] = start[0];
        pending->start_C[1] = start[1];
        pending->end_24[0] = end[0];
        pending->end_24[1] = end[1];
        pending->data_40 = data;
        // NOTE: the simulator runs the handle (slot 2, Create) once the step has finished.
        async->DeferDestroy(pending);
    } else {
        reinterpret_cast<async::TrackedState*>(block)->Link(
            reinterpret_cast<async::LinkPartner*>(CreateLinkStrip(space, start, end, data)));
    }
    block->refsAndFlags_4 += refs::RefBlock::kCountUnit;
    return refs::RefPtr{block};
}

// @func 0x0060FE80 CreateLinkStripAsync
refs::RefPtr CreateLinkStripAsync(const small::Vec3 start[2], const small::Vec3 end[2], const replay::LinkData& data) {
    return CreateLinkStripAsync(spaces::DefaultSpaceFor("CreateLinkStripAsync"), start, end, data);
}

}  // namespace navpower::api
