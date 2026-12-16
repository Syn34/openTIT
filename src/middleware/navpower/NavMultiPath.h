// NavPower multi-goal searches ("SearchToMultipleGoals"): one Dijkstra search from a start
// point to a list of client goals, returning per goal whether (and how cheaply) it can be
// reached and, on request, a polyline path to it.
// NOTE: names from the replay log ("MultiPathGoal", "MultiPathSpec", "m_generatePaths",
// "m_maxNumCorners", "m_skip") and the error strings.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavAStar.h"
#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavPlayback.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSpaces.h"

namespace navpower::replay { struct PathSpec; struct MultiPathSpec; }
namespace navpower::small3 { struct SharedRef; }
namespace navpower::spatial { struct SpaceGraphs; }

namespace navpower::paths {

using small::Vec3;

// The client's goal (0x28 bytes): world position, optional area, user data, skip flag.
using MultiPathGoal = replay::PlaybackGoal;

// One result per client goal (0x30 bytes).
struct MultiPathEntry {
    Vec3 position_0;             // world position of the goal on the graph
    spaces::AreaRef area_C;      // area found for it
    uint64_t userData_18;        // the goal's user data
    bool reached_20;
    float cost_24;               // path cost when reached
    refs::RefPtr path_28;        // owning handle of the polyline path (when generated)
};

// The result object (vtable 0x00F2C1B8): the entries in client goal order.
class MultiPath : public refs::DetachingHolder {
public:
    MultiPath();
    ~MultiPath() override;
    spatial::PodArray<MultiPathEntry> entries_8;
};

// Container helpers (the entries and the search records keep their references).
void ReserveMultiGoalRecords(spatial::PodArray<r23::MultiGoalRecord>& list, int32_t capacity);
void PushMultiGoalRecord(spatial::PodArray<r23::MultiGoalRecord>& list, const r23::MultiGoalRecord& record);
void ReserveMultiPathEntries(spatial::PodArray<MultiPathEntry>& list, int32_t capacity);

// Searches plan layer `layer` from `startArea` (entered at `startLocal`, space local) to
// every goal and builds the result: goals on unreachable areas (or skipped) only get their
// closest area.
MultiPath* SearchToMultipleGoalsOnLayer(spatial::SpaceGraphs& layer, const area::Area* startArea, const Vec3& startLocal,
                                        const replay::PathSpec& spec, const replay::MultiPathSpec& multiSpec,
                                        const MultiPathGoal* goals, int32_t numGoals);

}  // namespace navpower::paths

namespace navpower::api {
// From the area closest to `startPos` in plan layer `layer` of `space`; null when there is
// none (or the space is dead).
paths::MultiPath* SearchToMultipleGoalsInSpace(const small3::SharedRef& space, const small::Vec3* startPos,
                                               uint32_t layer, const replay::PathSpec* spec,
                                               const replay::MultiPathSpec* multiSpec,
                                               const paths::MultiPathGoal* goals, int32_t numGoals);
// From `startArea` (reported and null when it is invalid).
paths::MultiPath* SearchToMultipleGoals(const spaces::AreaRef& startArea, const small::Vec3* startPos,
                                        const replay::PathSpec* spec, const replay::MultiPathSpec* multiSpec,
                                        const paths::MultiPathGoal* goals, int32_t numGoals);
// Client API: the same, returned as owning handles.
refs::RefPtr SearchToMultipleGoalsInSpaceHandle(const small3::SharedRef& space, const small::Vec3* startPos,
                                                uint32_t layer, const replay::PathSpec* spec,
                                                const replay::MultiPathSpec* multiSpec,
                                                const paths::MultiPathGoal* goals, int32_t numGoals);
refs::RefPtr SearchToMultipleGoalsHandle(const spaces::AreaRef& startArea, const small::Vec3* startPos,
                                         const replay::PathSpec* spec, const replay::MultiPathSpec* multiSpec,
                                         const paths::MultiPathGoal* goals, int32_t numGoals);
}  // namespace navpower::api
