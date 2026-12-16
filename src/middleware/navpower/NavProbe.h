// NavPower probes: walk from a point along a direction over the navigation graph (straight
// through the vertical plane or along the surface) until a wall, an excluded area or the
// probe distance, optionally returning the walk as a polyline path.
// NOTE: names come from the replay log ("NavProbe", "ProbeSpec", "m_probeType",
// "results.m_generatePath") and the error strings.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSpaces.h"

namespace navpower::area { struct PlanLayerTable; }
namespace navpower::replay { struct PathSpec; struct ProbeSpec; }
namespace navpower::small3 { struct SharedRef; }

namespace navpower::probe {

using small::Vec3;

// What a probe returns (the client's results block; replay::ProbeResults is its log view).
struct ProbeResult {
    Vec3 endPos_0;                // world position where the walk stopped
    spaces::AreaRef area_C;       // area holding endPos_0
    bool hitWall_14 = false;      // stopped by a wall / excluded area before the distance ran out
    int32_t edge_18 = -1;         // edge crossed last
    float travelled_1C = 0;
    bool generatePath_20 = false; // in: also build a polyline path of the walk
    refs::RefPtr path_24{};       // out: owning handle of that path
};

// Debug history of the last probes of a space (planner module +0x9C): newest first, at most
// 200, recorded while the planner's probe recording flag is set.
struct ProbeTrace {
    spatial::PodArray<Vec3> points_0;  // walk start, then the end of every leg
    bool hitWall_10;
};
void RecordProbeTrace(area::PlanLayerTable& planner, bool hitWall,
                      const spatial::PodArray<edgewalk::WalkRecord>& legs);

// Draws a trace as lines (and a box at the end when the walk hit a wall).
void DrawProbeTrace(const ProbeTrace& trace, const Space& space);

// Walks from `start` along `dir` on `area` (space local) for at most `maxLength`; `legs`
// (optional) receives the legs. With probe recording on the walk is also kept in the
// planner's probe history.
void WalkProbe(area::PlanLayerTable& planner, const area::Area* area, const Vec3& start, const Vec3& dir,
               const spatial::AreaFilter& filter, const edgewalk::WalkMode& mode, edgewalk::PlaneWalk& walk,
               float maxLength, spatial::PodArray<edgewalk::WalkRecord>* legs);

// Probes from `startArea` of `space` (world positions/direction). Invalid (NaN / infinite)
// input is reported and skipped; the distance is clamped to [0, 1e12].
void ProbeFromArea(Space* space, const area::Area* startArea, const Vec3* startPos, const Vec3* dir, float dist,
                   const replay::PathSpec* spec, const replay::ProbeSpec* probeSpec, ProbeResult* results);

}  // namespace navpower::probe

namespace navpower::api {
// Client API: probes from the area closest to `startPos` in plan layer `layer` of `space`.
// For a dead space the results say "stayed at the start" (no area, no wall, no path).
void NavProbe(const small3::SharedRef& space, const small::Vec3* startPos, const small::Vec3* dir, float dist,
              uint32_t layer, const replay::PathSpec* spec, const replay::ProbeSpec* probeSpec,
              probe::ProbeResult* results);
// The same from a given area.
void NavProbeOnArea(const spaces::AreaRef& area, const small::Vec3* startPos, const small::Vec3* dir, float dist,
                    const replay::PathSpec* spec, const replay::ProbeSpec* probeSpec, probe::ProbeResult* results);
// The same, walking within the vertical plane through `dir` (see
// edgewalk::WalkWithinVerticalPlane).
void NavProbeWithinVerticalPlane(const spaces::AreaRef& area, const small::Vec3* startPos, const small::Vec3* dir,
                                 float dist, const replay::PathSpec* spec, probe::ProbeResult* results);
}  // namespace navpower::api
