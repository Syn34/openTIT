// Replay playback: reading area handles and multi-goal lists back from a replay stream
// and turning the recorded ids/offsets into live objects again.
#pragma once

#include <cstdint>
#include <vector>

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
};
// Inverse of WriteMultiPathGoals; resizes `goals` to the recorded count.
void ReadMultiPathGoals(RecordReader& r, std::vector<PlaybackGoal>& goals);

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
// Fit queries placed on an explicit area: the shape is dropped onto that area (no closest-
// area search) and checked against the walls of the area's plan layer.
bool CheckTriangleFitOnArea(const spaces::AreaRef& area, const replay::Triangle* tri, float height,
                            const PathSpec* spec, TriangleFitResult* outResult);
bool CheckBoxFitOnArea(const spaces::AreaRef& area, const Vec3* pos, const replay::Rotation* rot,
                       const replay::Slot14Value* extents, const PathSpec* spec, BoxFitResult* outResult);
}  // namespace navpower::api
