// NavPower probes (see NavProbe.h).
#include "middleware/navpower/NavProbe.h"

#include <cmath>
#include <new>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavAreaReplay.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavComponent.h"
#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavNodePool.h"
#include "middleware/navpower/NavPolylinePath.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"

namespace navpower::probe {

namespace {

constexpr uint32_t kMaxProbeTraces = 200;
constexpr float kMaxProbeDistance = 1e12f;

area::PlanLayerTable& PlannerOf(Space* space) {
    return *static_cast<area::PlanLayerTable*>(space->modules_BC.data[kPlannerModule]);
}

bool IsFinite(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

const spatial::AreaFilter& FilterOf(const replay::PathSpec& spec) {
    // The path spec starts with the area filter words.
    return reinterpret_cast<const spatial::AreaFilter&>(spec);
}

// The walk legs as polyline path legs (area legs; the original shares the record layout).
spatial::PodArray<paths::PathLegSpec> ToLegSpecs(const spatial::PodArray<edgewalk::WalkRecord>& legs) {
    spatial::PodArray<paths::PathLegSpec> out{};
    out.category = r13::g_wordArrayCategory;
    out.Reserve(legs.count);
    for (int32_t i = 0; i < legs.count; ++i) {
        const edgewalk::WalkRecord& leg = legs.data[i];
        out.PushBack(paths::PathLegSpec{paths::kLegArea, leg.from_4, leg.to_10, leg.area_1C, nullptr});
    }
    return out;
}

// Results for a probe that never left its start.
void ResetResults(ProbeResult& results, const Vec3& start) {
    results.endPos_0 = start;
    results.area_C.Release();
    results.area_C.space = nullptr;
    results.hitWall_14 = false;
    results.edge_18 = -1;
    results.travelled_1C = 0;
    if (results.path_24.block) refs::DropReference(results.path_24.block);
    results.path_24.block = nullptr;
}

// Fills the results from a finished walk (and builds the path when asked for).
void FinishProbe(Space* space, const edgewalk::PlaneWalk& walk, const spatial::PodArray<edgewalk::WalkRecord>& legs,
                 ProbeResult& out) {
    ProbeResult* results = &out;
    results->endPos_0 = small3::TransformPoint(space->toWorld_3C, walk.position_0);
    results->area_C.Set(space, reinterpret_cast<spaces::Trackable*>(const_cast<area::Area*>(walk.area_C)));
    results->area_C.space = space;
    results->hitWall_14 = walk.done_10 != 0;
    results->edge_18 = walk.edge_14;
    results->travelled_1C = walk.travelled_18;

    if (results->generatePath_20) {
        const uint32_t pathId = ++api::System().parts_8->Planner()->nextPathId_2C;
        spatial::PodArray<paths::PathLegSpec> specs = ToLegSpecs(legs);
        auto* path = new (r8::Memory().Allocate(sizeof(paths::PolylinePath), r8::g_listCategory))
            paths::PolylinePath(space, pathId, specs);
        specs.Release();
        refs::RefPtr handle = refs::NewOwningRef(reinterpret_cast<refs::ObjectWithBlock*>(path));
        // Hand the new handle's reference over to the results slot.
        if (results->path_24.block) refs::DropReference(results->path_24.block);
        results->path_24.block = handle.block;
    }
}

}  // namespace

// @func 0x00628C5C RecordProbeTrace
void RecordProbeTrace(area::PlanLayerTable& planner, bool hitWall,
                      const spatial::PodArray<edgewalk::WalkRecord>& legs) {
    using Ring = area::PlanLayerTable::PendingRing;
    Ring& ring = *planner.pending_9C;
    // Forget the oldest traces (at the back) beyond the limit.
    while (ring.count_C >= kMaxProbeTraces) {
        Ring::Node* oldest = ring.sentinel_8->prev_4;
        oldest->prev_4->next_8 = oldest->next_8;
        oldest->next_8->prev_4 = oldest->prev_4;
        auto* trace = reinterpret_cast<ProbeTrace*>(static_cast<uintptr_t>(oldest->value_0));
        ring.pool_0->Give(oldest);
        if (trace) {
            trace->points_0.Release();
            r8::Memory().Free(trace);
        }
        --ring.count_C;
    }

    auto* trace = new (r8::Memory().Allocate(sizeof(ProbeTrace), 1)) ProbeTrace{};
    trace->points_0.category = 1;
    if (legs.count != 0) {
        trace->points_0.PushBack(legs.data[0].from_4);
        for (int32_t i = 0; i < legs.count; ++i) trace->points_0.PushBack(legs.data[i].to_10);
    }
    trace->hitWall_10 = hitWall;

    // Newest at the front.
    auto* node = static_cast<Ring::Node*>(ring.pool_0->Take());
    ++ring.count_C;
    // NOTE: the node word holds the trace pointer (32-bit in the original).
    node->value_0 = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(trace));
    node->prev_4 = ring.sentinel_8;
    node->next_8 = ring.sentinel_8->next_8;
    ring.sentinel_8->next_8->prev_4 = node;
    ring.sentinel_8->next_8 = node;
}

// @func 0x006287CC DrawProbeTrace
// NOTE: the two colours are runtime NavPower debug colours (0x011AD13C / 0x011AD16C); the
// port uses green for a free walk and red for one that hit a wall.
void DrawProbeTrace(const ProbeTrace& trace, const Space& space) {
    static const debugdraw::Colour kFree{0, 1, 0, 1};
    static const debugdraw::Colour kBlocked{1, 0, 0, 1};
    const debugdraw::Colour& colour = trace.hitWall_10 ? kBlocked : kFree;
    const spatial::PodArray<Vec3>& points = trace.points_0;
    for (int32_t i = 0; i + 1 < points.count; ++i) {
        const Vec3 line[2] = {points.data[i], points.data[i + 1]};
        debugdraw::DrawLines(space.toWorld_3C, line, 2, colour);
    }
    if (trace.hitWall_10 && points.count > 0) {
        // A small box where the walk was stopped.
        const float half = small2::GetCurrentContextValue() * 0.1f;
        const Vec3& end = points.data[points.count - 1];
        const small3::Segment box{{end.x - half, end.y - half, end.z - half}, {end.x + half, end.y + half, end.z + half}};
        small3::Mat44 identity{};
        for (int i = 0; i < 4; ++i) identity.m[i][i] = 1.0f;
        debugdraw::DrawBox(space.toWorld_3C, identity, box, kBlocked);
    }
}

// @func 0x00628ED0 WalkProbe
void WalkProbe(area::PlanLayerTable& planner, const area::Area* area, const Vec3& start, const Vec3& dir,
               const spatial::AreaFilter& filter, const edgewalk::WalkMode& mode, edgewalk::PlaneWalk& walk,
               float maxLength, spatial::PodArray<edgewalk::WalkRecord>* legs) {
    const bool recording = api::System().parts_8->Planner()->flags_24.field_C != 0;
    if (!recording) {
        edgewalk::Walk(area, start, dir, 0, filter, mode, walk, legs, maxLength);
        return;
    }
    if (legs) {
        edgewalk::Walk(area, start, dir, 0, filter, mode, walk, legs, maxLength);
        RecordProbeTrace(planner, walk.done_10 != 0, *legs);
        return;
    }
    spatial::PodArray<edgewalk::WalkRecord> scratch{};
    scratch.category = r13::g_wordArrayCategory;
    edgewalk::Walk(area, start, dir, 0, filter, mode, walk, &scratch, maxLength);
    RecordProbeTrace(planner, walk.done_10 != 0, scratch);
    scratch.Release();
}

// @func 0x00634864 ProbeFromArea
// Expects the NavPower system lock to be held.
void ProbeFromArea(Space* space, const area::Area* startArea, const Vec3* startPos, const Vec3* dir, float dist,
                   const replay::PathSpec* spec, const replay::ProbeSpec* probeSpec, ProbeResult* results) {
    if (!IsFinite(*startPos) || !IsFinite(*dir)) {
        async::ReportError("NavProbe called with invalid floating point data.  Skipping.\n");
        return;
    }
    if (!startArea) return;
    const float maxLength = std::fmin(std::fmax(dist, 0.0f), kMaxProbeDistance);

    spatial::PodArray<edgewalk::WalkRecord> legs{};
    legs.category = r13::g_wordArrayCategory;
    edgewalk::PlaneWalk walk{};
    walk.area_C = nullptr;
    walk.done_10 = 0;
    walk.edge_14 = -1;
    walk.travelled_18 = 0;

    const Vec3 localStart = small3::TransformPoint(space->transform_7C, *startPos);
    const Vec3 localDir = small3::TransformByRows(space->Rotation(), *dir);
    area::PlanLayerTable& planner = PlannerOf(space);
    const edgewalk::WalkMode mode{probeSpec->probeType};
    WalkProbe(planner, startArea, localStart, localDir, FilterOf(*spec), mode, walk, maxLength,
              results->generatePath_20 ? &legs : nullptr);

    FinishProbe(space, walk, legs, *results);
    legs.Release();
}

}  // namespace navpower::probe

namespace navpower::api {

// @func 0x00634F78 NavProbe
// NOTE: with profiling enabled the original also times the call into a profiler slot.
void NavProbe(const small3::SharedRef& space, const small::Vec3* startPos, const small::Vec3* dir, float dist,
              uint32_t layer, const replay::PathSpec* spec, const replay::ProbeSpec* probeSpec,
              probe::ProbeResult* results) {
    NavLock lock;
    replay::LogNavProbe(reinterpret_cast<replay::SpaceHandle>(&space), startPos, dir, dist, layer, spec, probeSpec,
                        reinterpret_cast<const replay::ProbeResults*>(results));
    auto* spaceObj = const_cast<Space*>(spaces::SpaceOf(space));
    if (!spaceObj) {
        probe::ResetResults(*results, *startPos);
        return;
    }
    const small::Vec3 local = small3::TransformPoint(spaceObj->transform_7C, *startPos);
    const area::Area* startArea =
        spatial::FindClosestAreaInLayer(*spaceObj->PlanLayers(), local, layer, &probe::FilterOf(*spec));
    probe::ProbeFromArea(spaceObj, startArea, startPos, dir, dist, spec, probeSpec, results);
}

// @func 0x006353BC NavProbeOnArea
// NOTE: with profiling enabled the original also times the call into a profiler slot.
void NavProbeOnArea(const spaces::AreaRef& area, const small::Vec3* startPos, const small::Vec3* dir, float dist,
                    const replay::PathSpec* spec, const replay::ProbeSpec* probeSpec, probe::ProbeResult* results) {
    NavLock lock;
    const area::AreaHandle handle{area.proxy ? static_cast<const area::Area*>(area.proxy->target) : nullptr,
                                  area.space};
    replay::LogNavProbeOnArea(&handle, startPos, dir, dist, spec, probeSpec,
                              reinterpret_cast<const replay::ProbeResults*>(results));
    if (!handle.area) {
        probe::ResetResults(*results, *startPos);
        return;
    }
    probe::ProbeFromArea(const_cast<Space*>(area.space), handle.area, startPos, dir, dist, spec, probeSpec, results);
}

// @func 0x00635808 NavProbeWithinVerticalPlane
// NOTE: with profiling enabled the original also times the call into a profiler slot.
void NavProbeWithinVerticalPlane(const spaces::AreaRef& area, const small::Vec3* startPos, const small::Vec3* dir,
                                 float dist, const replay::PathSpec* spec, probe::ProbeResult* results) {
    NavLock lock;
    const area::AreaHandle handle{area.proxy ? static_cast<const area::Area*>(area.proxy->target) : nullptr,
                                  area.space};
    replay::LogNavProbeWithinVerticalPlane(&handle, startPos, dir, dist, spec,
                                           reinterpret_cast<const replay::ProbeResults*>(results));
    if (!handle.area) {
        probe::ResetResults(*results, *startPos);
        return;
    }
    if (!probe::IsFinite(*startPos) || !probe::IsFinite(*dir)) {
        async::ReportError("NavProbe called with invalid floating point data.  Skipping.\n");
        return;
    }
    auto* space = const_cast<Space*>(area.space);
    const float maxLength = std::fmin(std::fmax(dist, 0.0f), probe::kMaxProbeDistance);
    spatial::PodArray<edgewalk::WalkRecord> legs{};
    legs.category = r13::g_wordArrayCategory;
    edgewalk::PlaneWalk walk{};
    walk.edge_14 = -1;
    const small::Vec3 localStart = small3::TransformPoint(space->transform_7C, *startPos);
    const small::Vec3 localDir = small3::TransformByRows(space->Rotation(), *dir);
    edgewalk::WalkWithinVerticalPlane(handle.area, localStart, localDir, probe::FilterOf(*spec), walk,
                                      results->generatePath_20 ? &legs : nullptr, maxLength);
    probe::FinishProbe(space, walk, legs, *results);
    legs.Release();
}

}  // namespace navpower::api
