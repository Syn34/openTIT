// NavPower debug line drawing: lines go through the client's line renderer, either at once,
// batched per frame (flushed beyond 1000 lines), or kept in a deferred list.
#pragma once

#include <cstdint>
#include <vector>

#include "middleware/navpower/NavSmall3.h"

namespace navpower::debugdraw {

using small3::Vec3;

struct Colour {
    float r, g, b, a;
    bool operator==(const Colour& o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
};
// One queued line (0x28 bytes).
struct LineRecord {
    small3::Segment line;
    Colour colour;
};

// The client's line renderer (vtable slot 0).
struct LineRenderer {
    virtual void DrawLines(const small3::Segment* lines, int32_t count, const Colour& colour) = 0;
};

// Debug draw state (NavPower system +0x34).
struct DebugDrawState {
    LineRenderer* renderer_0 = nullptr;
    uint8_t batchPerFrame_44 = 0;  // queue the lines and flush them in batches
    void* immediate_58 = nullptr;  // non-null: draw every call at once
    std::vector<LineRecord> frameLines_70;     // NOTE: a PodArray behind a pointer in the original
    std::vector<LineRecord> deferredLines_90;  // the original's second list (+0x20 of that block)
    bool linesEnabled_70 = false;              // NOTE: the original tests the block pointer
};
// NOTE: reached through the NavPower system (0x011AD9B8 -> +0x34) in the original.
extern DebugDrawState* g_debugDraw;

// Hands `lines` to the renderer, one call per run of equal colour (at most 512 lines each).
void FlushLines(const std::vector<LineRecord>& lines);
// Draws `pointCount / 2` lines (point pairs) placed by `frame`, in `colour`.
void DrawLines(const small3::Mat44& frame, const Vec3* points, int32_t pointCount, const Colour& colour);
// Draws the twelve edges of `box` (min, max) placed by `transform` and then `frame`.
void DrawBox(const small3::Mat44& frame, const small3::Mat44& transform, const small3::Segment& box,
             const Colour& colour);

// Draws three axis-aligned lines of half length `halfSize` crossing at `centre`.
void DrawCross(const small3::Mat44& frame, const Vec3& centre, float halfSize, const Colour& colour);
// Draws a circle of `radius` in the x/y plane of `transform` (16 segments).
void DrawCircle(const small3::Mat44& frame, const small3::Mat44& transform, float radius, const Colour& colour);
// Draws the x, y and z axes (one unit long, in g_axisColours) from `origin`.
void DrawAxes(const small3::Mat44& frame, const Vec3& origin);
// NOTE: runtime-initialised NavPower debug colours (0x011ADB20 + 0xA4 / 0xB4 / 0xC4); the
// port uses red, green and blue.
extern Colour g_axisColours[3];

// Draws a circle of `radius` around `centre` in the plane facing `normal`.
void DrawCircleAt(const small3::Mat44& frame, const Vec3& centre, const Vec3& normal, float radius,
                  const Colour& colour);
// Draws an agent's radius and the outer edges of its two cushions as circles in the x/y
// plane of `transform` (radius, radius + inner cushion, radius + both cushions).
void DrawRadiusCircles(const small3::Mat44& frame, const small3::Mat44& transform, float radius,
                       float outerCushion, float innerCushion);
// NOTE: NavPower settings block 0x011AED78 (+0x00 / +0x10 / +0x20), written at runtime by code
// not ported; the port uses white, yellow and orange.
extern Colour g_radiusColours[3];

// A box whose six bounds live elsewhere (e.g. tuning values): min x, y, z then max x, y, z.
struct BoundRefs {
    const float* bounds[6];
};
// Slot of a list of such boxes; free slots (free_8 != 0) are skipped.
struct BoundBoxSlot {
    uint32_t field_0;
    const BoundRefs* box_4;
    uint32_t free_8;
};
struct BoundBoxList {
    BoundBoxSlot* data;
    int32_t count;
};
// Draws every box of `list` placed by `frame` in `colour`.
// NOTE: as in the original the first slot is drawn even when it is free.
void DrawBoundBoxes(const BoundBoxList& list, const small3::Mat44& frame, const Colour& colour);

}  // namespace navpower::debugdraw
