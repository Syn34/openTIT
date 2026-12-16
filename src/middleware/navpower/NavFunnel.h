// Funnel ("string pulling") over the unfolded area window of a walker: finds the corners a
// straight-line walk has to turn around between the walker and its goal.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::funnel {

// What a corner is: the funnel closed on its right or left side, or the goal was reached
// (kGoal: the path's real end; kWindowEnd: the window stops short of the target).
enum CornerKind : int32_t { kRightCorner = 0, kLeftCorner = 1, kGoal = 2, kWindowEnd = 3, kNoCorner = 4 };

// One corner (0x14 bytes): position in the window's unfolded space, kind, window record index.
struct Corner {
    small3::Vec3 position{0, 0, 0};
    int32_t kind = kNoCorner;
    int32_t index = -1;
};

// Signed area of (a, b) seen down `axis`: 0..2 = +X/+Y/+Z, 3..5 = -X/-Y/-Z, else 0.
float AxisCross(int32_t axis, const small3::Vec3& a, const small3::Vec3& b);

// After a left/right corner at record `index`: moves past the records that share the corner
// vertex (or one record when the portals are inset by `clearance`). Returns how many
// records were stepped over.
int32_t StepPastCorner(int32_t kind, const r23::FrameHistory& window, int32_t end, int32_t& index, float clearance);

// The next corner seen from `apex` while walking the window records from `from` to `end`,
// heading for `goal` (the last record's centre when the window stops short of the target).
// With `clearance` > 0 every portal is shrunk by up to that much at both ends (not near
// `start`). False when two consecutive records are not adjacent.
bool NextCorner(const r23::FrameHistory& window, int32_t from, int32_t end, const small3::Vec3& apex,
                const small3::Segment& goal, int32_t axis, const small3::Vec3& start, float clearance, Corner& out);

// Up to `maxCorners` successive corners from `start` (record `from`) towards `goal`.
int32_t CollectCorners(const r23::FrameHistory& window, int32_t from, int32_t end, const small3::Vec3& start,
                       const small3::Segment& goal, int32_t maxCorners, Corner* out, float clearance);

}  // namespace navpower::funnel
