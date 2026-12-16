// NavPower debug line drawing: lines go through the client's line renderer, either at once,
// batched per frame (flushed beyond 1000 lines), or kept in a deferred list.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "middleware/navpower/NavSmall3.h"

namespace navpower::area { struct Area; }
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

struct Triangle {
    Vec3 p[3];
};
// One queued filled triangle (13 words).
struct TriangleRecord {
    Triangle triangle;
    Colour colour;
};
// One deferred text label (16 bytes in the original: position and a heap copy of the text).
struct TextRecord {
    Vec3 position;
    std::string text;
};
// Growable list of text labels (each record owns its text).
struct TextList {
    std::vector<TextRecord> items;
    void Reserve(size_t n);
    void PushBack(const TextRecord& record);
};

// The client's debug renderer.
struct LineRenderer {
    virtual void DrawLines(const small3::Segment* lines, int32_t count, const Colour& colour) = 0;  // slot 0
    virtual void DrawTriangles(const Triangle* triangles, int32_t count, const Colour& colour) {  // slot 1
        (void)triangles, (void)count, (void)colour;
    }
    virtual void Slot2() {}
    virtual void DrawText(const Vec3& position, const Colour& colour, const char* text) {  // slot 3
        (void)position, (void)colour, (void)text;
    }
};

// Debug draw state (NavPower system +0x34).
struct DebugDrawState {
    LineRenderer* renderer_0 = nullptr;
    // Placement of everything drawn (identity at creation; the draw calls take it as `frame`).
    small3::Mat44 frame_4{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    uint8_t batchPerFrame_44 = 0;  // queue the lines and flush them in batches
    void* immediate_58 = nullptr;  // non-null: draw every call at once
    std::vector<LineRecord> frameLines_70;     // NOTE: a PodArray behind a pointer in the original
    std::vector<LineRecord> deferredLines_90;  // the original's second list (+0x20 of that block)
    bool linesEnabled_70 = false;              // NOTE: the original tests the block pointer
    // Filled triangles: per frame (block +0x10) and deferred (block +0x30).
    std::vector<TriangleRecord> frameTriangles_80;
    std::vector<TriangleRecord> deferredTriangles_A0;
    TextList deferredText_B0;  // block +0x40
    // Frees the queued lines, triangles and labels (and the original's two further lists at
    // +0x48 / +0x5C, not modelled).
    ~DebugDrawState();
};
// Creates an empty debug draw state (no renderer yet, deferred mode, identity frame).
DebugDrawState* CreateDebugDraw();
// Destroys the debug draw state (null is ignored).
void DestroyDebugDraw(DebugDrawState* state);
// NOTE: default label colour (NavPower colours 0x011ADB20 + 0; runtime-initialised).
extern Colour g_textColour;
// NOTE: reached through the NavPower system (0x011AD9B8 -> +0x34) in the original.
extern DebugDrawState* g_debugDraw;

// Hands `lines` to the renderer, one call per run of equal colour (at most 512 lines each).
void FlushLines(const std::vector<LineRecord>& lines);
// Draws `pointCount / 2` lines (point pairs) placed by `frame`, in `colour`.
void DrawLines(const small3::Mat44& frame, const Vec3* points, int32_t pointCount, const Colour& colour);
// Hands `triangles` to the renderer, one call per run of equal colour (at most 256 each).
void FlushTriangles(const std::vector<TriangleRecord>& triangles);
// Draws the filled triangle a, b, c placed by `frame` (immediately, batched per frame and
// flushed beyond 500, or deferred).
void DrawTriangle(const small3::Mat44& frame, const Vec3& a, const Vec3& b, const Vec3& c, const Colour& colour);
// Draws a solid box (min, max) placed by `transform`: two triangles per face.
void DrawSolidBox(const small3::Mat44& frame, const small3::Mat44& transform, const small3::Segment& box,
                  const Colour& colour);
// Draws a solid cone (8 segments, both sides of each face) with base `radius` on the x/y
// plane of `transform` and its apex `height` along z.
void DrawSolidCone(const small3::Mat44& frame, const small3::Mat44& transform, float height, float radius,
                   const Colour& colour);
// Draws an arrow head at `to` pointing away from `from`: a solid cone of length
// min(|to - from| / 4, unit) (nothing for coincident points).
void DrawArrowHead(const small3::Mat44& frame, const Vec3& from, const Vec3& to, const Colour& colour);
// Draws the quad spanned by segments `a` and `b` (a strip link's start and end): its four
// edges in `colour` and its face, from both sides, at 25% opacity.
void DrawSegmentQuad(const small3::Mat44& frame, const small3::Segment& a, const small3::Segment& b,
                     const Colour& colour);
// Draws an area's outline in `colour` and, with planner debug flag 1, its face as a
// triangle fan at 25% opacity.
void DrawArea(const area::Area& area, const small3::Mat44& frame, const Colour& colour);
// DrawArea for each of `count` areas (none when `areas` is null).
void DrawAreas(const area::Area* const* areas, int32_t count, const small3::Mat44& frame, const Colour& colour);
// Draws a cylinder (z axis of `transform` up, `height` tall) with every other of 16 side
// panels filled, plus their top and bottom wedges.
void DrawStripedCylinder(const small3::Mat44& frame, const small3::Mat44& transform, float height, float radius,
                         const Colour& colour);
// Draws `count` evenly spaced spokes of `radius` from the origin of `transform` (x/y plane):
// lines, or (`solid`) thin double-sided wedges a third of the spacing wide.
void DrawSpokes(const small3::Mat44& frame, const small3::Mat44& transform, float radius, int32_t count, bool solid,
                const Colour& colour);
// Draws a line from `from` to `to` with an arrow head at `to`.
void DrawArrow(const small3::Mat44& frame, const Vec3& from, const Vec3& to, const Colour& colour);
// Draws a filled pie slice of `radius` from `startAngle` to `endAngle` (radians, either
// order) in the x/y plane of `transform`, in steps of at most 1/16 turn.
void DrawSolidArc(const small3::Mat44& frame, float startAngle, float endAngle, float radius,
                  const small3::Mat44& transform, const Colour& colour);
// Parts of a solid cylinder segment.
enum CylinderParts : uint32_t { kCylinderTop = 1, kCylinderSides = 2, kCylinderBottom = 4 };
// Draws the `parts` of a cylinder (z axis of `transform` up, `height` tall) between two
// angles, in `segments` steps; every face is drawn from both sides.
void DrawSolidCylinderSegment(const small3::Mat44& frame, const small3::Mat44& transform, float height,
                              float radius, const Colour& colour, float startAngle, float endAngle,
                              int32_t segments, uint32_t parts);
// Draws the outline of a capsule (stadium) around `segment` with `radius`, in the plane
// facing `up`: a half circle around each end joined by two straight sides.
void DrawCapsuleOutline(const small3::Mat44& frame, const small3::Segment& segment, float radius, const Vec3& up,
                        const Colour& colour);
// Prints a label at `position` placed by `frame` (immediately, or into the deferred list).
void DrawText(const small3::Mat44& frame, const Vec3& position, const char* format, ...);
// Draws the twelve edges of `box` (min, max) placed by `transform` and then `frame`.
void DrawBox(const small3::Mat44& frame, const small3::Mat44& transform, const small3::Segment& box,
             const Colour& colour);

// Draws three axis-aligned lines of half length `halfSize` crossing at `centre`.
void DrawCross(const small3::Mat44& frame, const Vec3& centre, float halfSize, const Colour& colour);
// Draws a circle of `radius` in the x/y plane of `transform` (16 segments).
void DrawCircle(const small3::Mat44& frame, const small3::Mat44& transform, float radius, const Colour& colour);
// Draws a cylinder of `radius` and `height` standing on the x/y plane of `transform` (its
// z axis up): bottom and top rings and a vertical line per segment. `segments` picks every
// (16 / segments)-th of 16 ring directions.
void DrawCylinder(const small3::Mat44& frame, const small3::Mat44& transform, float height, float radius,
                  const Colour& colour, int32_t segments);
// Draws the slanted ribs of such a cylinder: one line per segment from the previous ring
// point raised by `height` to the next ring point.
void DrawCylinderRibs(const small3::Mat44& frame, const small3::Mat44& transform, float height, float radius,
                      const Colour& colour, int32_t segments);
// Draws a cone with base `radius` on the x/y plane of `transform` and its apex `height`
// along the z axis: the base ring and a line from every ring point to the apex
// (`segments` clamped to 3..32).
void DrawCone(const small3::Mat44& frame, const small3::Mat44& transform, float height, float radius,
              int32_t segments, const Colour& colour);
// Draws a wire sphere of `radius` around the origin of `transform`: 16 circles through
// its z poles and the equator.
void DrawSphere(const small3::Mat44& frame, const small3::Mat44& transform, float radius, const Colour& colour);
struct Sphere {
    Vec3 centre;
    float radius;
};
// DrawSphere at `sphere.centre` in the current context's axis frame.
void DrawSphere(const small3::Mat44& frame, const Sphere& sphere, const Colour& colour);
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
// Draw the navigator broadphase boxes (NOTE: settings block 0x011AED78 +0xDC; off in the port).
extern bool g_drawBroadphaseBoxes;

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
