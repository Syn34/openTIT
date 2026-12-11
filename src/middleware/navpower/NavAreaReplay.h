// Replay logging of planner queries that take navigation-graph areas.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavReplaySpecs.h"

namespace navpower::replay {

// Writes an area handle as an "AreaHandle" struct: validity, space, plan layer, graph and
// enough indices (static offset / allocated-area index / dynamic sub-area index) for the
// replay player to find the same area again.
void WriteAreaHandle(RecordWriter& w, const area::AreaHandle& handle);

using area::AreaHandle;

// One goal of a multi-goal path search (0x28 bytes on PS3).
struct MultiPathGoal {
    Vec3 goalPos;
    AreaHandle area;  // +0x0C
    uint64_t userData;  // +0x18
    bool skip;          // +0x20
};
struct MultiPathSpec {
    bool generatePaths;
    uint32_t maxNumCorners;
};
// Writes the goal list as a "MultiPathGoal" struct.
void WriteMultiPathGoals(RecordWriter& w, const MultiPathGoal* goals, int32_t numGoals);

// Planner queries on explicit areas.
void LogCreatePolylinePathOnArea(uint32_t pathId, const AreaHandle* area, const Vec3* startPos,
                                 const Vec3* goalPos, const PathSpec* spec,
                                 const PathCreationOptions* options);
void LogCreatePolylinePathBetweenAreas(uint32_t pathId, const AreaHandle* startArea, const Vec3* startPos,
                                       const AreaHandle* goalArea, const Vec3* goalPos,
                                       const PathSpec* spec, const PathCreationOptions* options);
void LogGetFloodFillAreas(const AreaHandle* area, const PathSpec* spec, int32_t maxNumAreas);
void LogGetClosestReachableAreas(const Vec3* pos, const AreaHandle* area, const PathSpec* spec,
                                 float radius, int32_t maxNumAreas);
void LogIsStraightLineReachableOnAreas(const Vec3* startPos, const AreaHandle* startArea,
                                       const Vec3* endPos, const AreaHandle* endArea,
                                       const PathSpec* spec);
void LogIsAreaReachableFromArea(const AreaHandle* from, const AreaHandle* to, const PathSpec* spec);
void LogGetClosestReachableArea(const Vec3* pos, const AreaHandle* area, const PathSpec* spec);
void LogCheckTriangleFit(const AreaHandle* area, const Triangle* tri, float height, const PathSpec* spec);
void LogCheckBoxFitOnArea(const AreaHandle* area, const Vec3* pos, const Rotation* rot,
                          const Slot14Value* extents, const PathSpec* spec);
void LogCheckCircleFitOnArea(const AreaHandle* area, const Vec3* centerPos, float radius,
                             const PathSpec* spec);
void LogNavProbeWithinVerticalPlane(const AreaHandle* area, const Vec3* startPos, const Vec3* dir,
                                    float dist, const PathSpec* spec, const ProbeResults* results);
void LogNavProbeOnArea(const AreaHandle* area, const Vec3* startPos, const Vec3* dir, float dist,
                       const PathSpec* spec, const ProbeSpec* probeSpec, const ProbeResults* results);
void LogSearchToMultipleGoalsInSpace(SpaceHandle space, const Vec3* startPos, uint32_t layer,
                                     const PathSpec* spec, const MultiPathSpec* multiSpec,
                                     const MultiPathGoal* goals, int32_t numGoals);
void LogSearchToMultipleGoals(const AreaHandle* startArea, const Vec3* startPos, const PathSpec* spec,
                              const MultiPathSpec* multiSpec, const MultiPathGoal* goals,
                              int32_t numGoals);

// Mover / navigator calls that name the destination area.
void LogMoverTeleportToSpace(uint32_t replayId, SpaceHandle space, const Vec3* newPos,
                             const Rotation* newRot, const Vec3* newVel, const AreaHandle* area);
void LogMoverTeleport(uint32_t replayId, const Vec3* newPos, const Rotation* newRot,
                      const Vec3* newVel, const AreaHandle* area);
void LogMoverGetClosestReachablePos(uint32_t replayId, const Vec3* pos, const AreaHandle* area);
void LogNavigatorSetGoalPos(uint32_t replayId, const Vec3* goalPos, const AreaHandle* area);
void LogNavigatorSetPos(uint32_t replayId, const Vec3* pos, const AreaHandle* area);

}  // namespace navpower::replay
