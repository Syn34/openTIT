// Replay playback: reading area handles and multi-goal lists back from a replay stream
// and turning the recorded ids/offsets into live objects again.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavRefArray.h"
#include "middleware/navpower/NavReplayRead.h"
#include "middleware/navpower/NavSpaces.h"

namespace navpower::replay {

// Inverse of WriteAreaHandle: finds the recorded area in the live space and stores it in `out`.
void ReadAreaHandle(RecordReader& r, spaces::AreaRef& out);

// Live form of one multi-path goal while a replay is being played back.
struct PlaybackGoal {
    Vec3 goalPos{};
    spaces::AreaRef area;
    uint64_t userData = 0;
    bool skip = false;

    void MoveTo(PlaybackGoal& empty) {
        empty.goalPos = goalPos;
        empty.area.InitFrom(area);
        empty.userData = userData;
        empty.skip = skip;
        ReleaseReferences();
    }
    void ReleaseReferences() { area.Clear(); }
};
// Inverse of WriteMultiPathGoals; resizes `goals` to the recorded count.
void ReadMultiPathGoals(RecordReader& r, RefArray<PlaybackGoal>& goals);

// ---- planner API calls replayed by the player ---------------------------------------------
// Each Play* function reads the arguments of one recorded call and repeats the call on the
// live system; they return true once the record has been consumed.
bool PlayGetClosestAreas(RecordReader& r);
bool PlayIsStraightLineReachable(RecordReader& r);
bool PlayGetClosestArea(RecordReader& r);
bool PlayCheckTriangleFit(RecordReader& r);
bool PlayCheckBoxFit(RecordReader& r);
bool PlayCheckTriangleFitOnArea(RecordReader& r);
bool PlayCheckBoxFitOnArea(RecordReader& r);
bool PlayCheckCircleFit(RecordReader& r);
bool PlayCheckCircleFitOnArea(RecordReader& r);
bool PlayIsStraightLineReachableOnAreas(RecordReader& r);
bool PlayIsAreaReachableFromArea(RecordReader& r);
bool PlayGetClosestReachableArea(RecordReader& r);
bool PlayGetClosestReachableAreas(RecordReader& r);
bool PlayGetFloodFillAreas(RecordReader& r);
bool PlayCollideLineSegmentAndNavGraph(RecordReader& r);  // NavRaycast.cpp
bool PlayCollideLineSegmentAndNavGraphInAllSpaces(RecordReader& r);

}  // namespace navpower::replay

namespace navpower::api {
using small3::SharedRef;
using replay::PathSpec;
using replay::Vec3;
// Planner queries (public NavPower API). GetClosestAreas returns the number of areas written.
int32_t GetClosestAreas(const SharedRef& space, const Vec3* pos, uint32_t layer, const PathSpec* spec,
                     float radius, int32_t maxNumAreas, spaces::AreaRef* outAreas);
bool IsStraightLineReachable(const SharedRef& space, const Vec3* startPos, const Vec3* endPos,
                             uint32_t layer, const PathSpec* spec);
void GetClosestArea(spaces::AreaRef* out, const SharedRef& space, const Vec3* pos, uint32_t layer,
                    const PathSpec* spec);
spaces::AreaRef* GetClosestAreaInDefaultSpace(spaces::AreaRef* out, const Vec3* pos, uint32_t layer,
                                              const PathSpec* spec);
// Results of the fit queries: whether the shape fits, and where it was moved to (world).
struct TriangleFitResult {
    uint8_t fits_0;
    replay::Triangle triangle_4;
};
struct BoxFitResult {
    uint8_t fits_0;
    Vec3 position_4;
};
bool CheckTriangleFit(const SharedRef& space, const replay::Triangle* tri, float height, uint32_t layer,
                      const PathSpec* spec, void* outResult);
bool CheckBoxFit(const SharedRef& space, const Vec3* pos, const replay::Rotation* rot,
                 const replay::Slot14Value* extents, uint32_t layer, const PathSpec* spec, void* outResult);
// Straight-line reachability between points on two given areas of the same space.
bool IsStraightLineReachableOnAreas(const Vec3* startPos, const spaces::AreaRef& startArea, const Vec3* endPos,
                                    const spaces::AreaRef& endArea, const PathSpec* spec);
// Whether `to` can be reached from `from` (same space and plan layer) under the spec.
bool IsAreaReachableFromArea(const spaces::AreaRef& from, const spaces::AreaRef& to, const PathSpec* spec);
// The area closest to `pos` that can be reached from `start`; `out` is overwritten (an
// invalid start reports an error and empties it).
void GetClosestReachableArea(spaces::AreaRef* out, const Vec3* pos, const spaces::AreaRef& start,
                             const PathSpec* spec);
// Up to `maxNumAreas` areas within `radius` of `pos` reachable from `start`, closest first.
// Returns the number written to `outAreas`.
int32_t GetClosestReachableAreas(const Vec3* pos, const spaces::AreaRef& start, const PathSpec* spec, float radius,
                                 int32_t maxNumAreas, spaces::AreaRef* outAreas);
// Up to `maxNumAreas` areas reachable from `start`, in order of path cost. Returns the count.
int32_t GetFloodFillAreas(const spaces::AreaRef& start, const PathSpec* spec, int32_t maxNumAreas,
                          spaces::AreaRef* outAreas);
// Circle fit: the centre dropped onto the navmesh and whether no wall lies within `radius`.
struct CircleFitResult {
    uint8_t fits_0;
    Vec3 center_4;    // centre on the mesh (world)
    Vec3 wall_10;     // nearest wall point when it does not fit (world)
};
bool CheckCircleFit(const SharedRef& space, const Vec3* centerPos, float radius, uint32_t layer,
                    const PathSpec* spec, CircleFitResult* outResult);
bool CheckCircleFitOnArea(const spaces::AreaRef& area, const Vec3* centerPos, float radius,
                          const PathSpec* spec, CircleFitResult* outResult);
// Fit queries placed on an explicit area: the shape is dropped onto that area (no closest-
// area search) and checked against the walls of the area's plan layer.
bool CheckTriangleFitOnArea(const spaces::AreaRef& area, const replay::Triangle* tri, float height,
                            const PathSpec* spec, TriangleFitResult* outResult);
bool CheckBoxFitOnArea(const spaces::AreaRef& area, const Vec3* pos, const replay::Rotation* rot,
                       const replay::Slot14Value* extents, const PathSpec* spec, BoxFitResult* outResult);
}  // namespace navpower::api
