// NavPower area path planning: the PPU A* search over the area graph and the planner entry
// points that pick between a straight corridor and a full search.
// NOTE: original names are not in the binary; names describe the role.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::r13 { struct CopiedWordArray; }

namespace navpower::r23 {

// One area search (0x44 bytes in the original, the block handed to the SPU search job).
// Areas reached by the search carry `stamp_14` as visit stamp, their best known cost in
// Area::pad_20 (search cost) and the area they were reached from in searchParent_C.
struct PathSearchJob {
    const area::Area* start_0;
    const area::Area* goal_4;
    Vec3 goalPosition_8;   // heuristic target
    uint32_t stamp_14;     // visit stamp; NOTE: also read as the integer base step cost
    uint8_t integerCost_18;
    small3::SampleOut params_1C;
    uint32_t maxCost_3C;   // areas costing more are not queued (0xFFFFFFFF: no limit)
    uint8_t useHeuristic_40;
};

// Cost sample handed to the planner: the search filter/crowding sample plus the longest
// path the caller accepts (0 or less: no limit).
struct PathCostSample {
    small3::SampleIn sample;
    float maxDistance_1C;
};

// Queues the neighbours of `area` (across its edges and through usable custom links whose
// type the search allows) that the search may enter and has not reached more cheaply yet.
void ExpandSearchArea(const area::Area* area, PathSearchJob& job, KeyedMinHeap& open);
// Runs the A* search of `job` on the PPU (cheapest open area first until the goal is taken
// or the open list runs dry).
void RunPathSearchOnPpu(PathSearchJob& job);
// Cheapest chain of areas from `start` (entered at `from`) to `goal` (reached at `to`), as a
// new word array of area words start first; null when there is none.
r13::CopiedWordArray* FindAreaPath(const Vec3& from, const area::Area* start, const Vec3& to,
                                   const area::Area* goal, const PathCostSample& cost, bool integerCost);
// Dijkstra flood from `start` in order of path cost, appending each area reached to `out`
// until `limit` areas are collected (or the cost cap of `cost` is hit).
void FloodFillAreas(const area::Area* start, const PathCostSample& cost, int32_t limit,
                    HeapArray<const area::Area*>& out);
// Area path for a mover: with `tryCorridor` a straight corridor is tried first and kept when
// it only crosses plain areas; otherwise (or when it is dearer than a full search) the
// search result is used. The layer's link listener may supply its own plan.
r13::CopiedWordArray* PlanAreaPath(spatial::SpaceGraphs& layer, const Vec3& from, const area::Area* start, const Vec3& to,
                                   const area::Area* goal, const PathCostSample& cost, const bool& tryCorridor);

// One goal of a multi-goal search (0x2C bytes in the original).
struct MultiGoalRecord {
    Vec3 position_0;             // goal point (space local)
    const area::Area* area_C;    // area holding it
    int32_t index_10;            // index of the client's goal
    bool reached_14 = false;
    float cost_18 = 0;           // path cost (distance units) when reached
    HeapArray<const area::Area*> path_1C{};  // area chain start first (when paths are generated)
};
// Cost of the last stretch into `goal` at `goalPos`: from the start point when the goal area
// is the start area, otherwise the search cost of the area before it plus the walk from its
// centre (both in distance units, scaled by the traversal class).
float GoalArrivalCost(const Vec3& startPos, const area::Area* start, const Vec3& goalPos, const area::Area* goal,
                      const small3::SampleOut& params);
// Dijkstra search from `start` (entered at `startPos`) until every goal area is reached (or
// the cost cap of `cost`); fills reached_14 / cost_18 and, with `generatePaths`, path_1C of
// every goal.
void SearchToMultipleGoals(const Vec3& startPos, const area::Area* start, const PathCostSample& cost,
                           bool generatePaths, spatial::PodArray<MultiGoalRecord>& goals);

}  // namespace navpower::r23
