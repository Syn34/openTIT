#include "middleware/navpower/NavDebugDraw.h"

#include <cmath>

#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower::debugdraw {

DebugDrawState* g_debugDraw = nullptr;

// @func 0x00670A70 FlushLines
void FlushLines(const std::vector<LineRecord>& lines) {
    if (lines.empty()) return;
    constexpr int32_t kBatch = 512;
    small3::Segment batch[kBatch];
    int32_t count = 0;
    Colour colour = lines.front().colour;
    for (const LineRecord& record : lines) {
        if (count == kBatch || !(record.colour == colour)) {
            g_debugDraw->renderer_0->DrawLines(batch, count, colour);
            count = 0;
            colour = record.colour;
        }
        batch[count++] = record.line;
    }
    g_debugDraw->renderer_0->DrawLines(batch, count, colour);
}

// @func 0x00672690 DrawLines
// NOTE: the original reads `frame` from +0x3C of the drawing owner it is given.
void DrawLines(const small3::Mat44& frame, const Vec3* points, int32_t pointCount, const Colour& colour) {
    DebugDrawState* state = g_debugDraw;
    if (!state || !state->renderer_0 || !state->linesEnabled_70) return;
    const bool deferred = !state->immediate_58 && !state->batchPerFrame_44;
    std::vector<LineRecord>& queue = deferred ? state->deferredLines_90 : state->frameLines_70;
    for (int32_t i = 0; i < pointCount / 2; ++i) {
        const small3::Segment line{small3::TransformPoint(frame, points[2 * i]),
                                   small3::TransformPoint(frame, points[2 * i + 1])};
        queue.push_back({line, colour});
    }
    if (state->immediate_58) {
        FlushLines(queue);
        std::vector<LineRecord>().swap(queue);  // the original frees the storage too
    } else if (!deferred && queue.size() > 1000) {
        FlushLines(queue);
        queue.clear();
    }
}

// @func 0x006742FC DrawBox
void DrawBox(const small3::Mat44& frame, const small3::Mat44& transform, const small3::Segment& box,
             const Colour& colour) {
    // Corner i takes max x for i >= 4, max y for bit 1, max z for bit 0.
    Vec3 c[8];
    for (int i = 0; i < 8; ++i) {
        const Vec3 local{(i >= 4 ? box.p1 : box.p0).x, ((i & 2) ? box.p1 : box.p0).y, ((i & 1) ? box.p1 : box.p0).z};
        c[i] = small3::TransformPoint(transform, local);
    }
    static const int kEdges[12][2] = {{0, 4}, {4, 6}, {6, 2}, {2, 0}, {0, 1}, {4, 5},
                                      {6, 7}, {2, 3}, {1, 5}, {5, 7}, {7, 3}, {3, 1}};
    for (const auto& e : kEdges) {
        const Vec3 pair[2] = {c[e[0]], c[e[1]]};
        DrawLines(frame, pair, 2, colour);
    }
}

Colour g_axisColours[3] = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}};

// @func 0x00673884 DrawCross
void DrawCross(const small3::Mat44& frame, const Vec3& centre, float halfSize, const Colour& colour) {
    for (int axis = 0; axis < 3; ++axis) {
        Vec3 a = centre, b = centre;
        (&a.x)[axis] -= halfSize;
        (&b.x)[axis] += halfSize;
        const Vec3 line[2] = {a, b};
        DrawLines(frame, line, 2, colour);
    }
}

// @func 0x00673DE4 DrawCircle
// A circle of `radius` around `centre` in the local x/y plane, as 16 segments.
void DrawCircle(const small3::Mat44& frame, const small3::Mat44& transform, float radius, const Colour& colour) {
    constexpr int kSegments = 16;
    const Vec3 first{radius, 0, 0};
    Vec3 previous = small3::TransformPoint(transform, first);
    for (int i = 1; i <= kSegments; ++i) {
        const float angle = static_cast<float>(i) * 6.2831855f / kSegments;
        const Vec3 local{radius * std::cos(angle), radius * std::sin(angle), 0};
        const Vec3 point = small3::TransformPoint(transform, local);
        const Vec3 line[2] = {previous, point};
        DrawLines(frame, line, 2, colour);
        previous = point;
    }
}

// @func 0x00673740 DrawAxes
void DrawAxes(const small3::Mat44& frame, const Vec3& origin) {
    for (int axis = 0; axis < 3; ++axis) {
        Vec3 tip = origin;
        (&tip.x)[axis] += small2::GetCurrentContextValue();
        const Vec3 line[2] = {origin, tip};
        DrawLines(frame, line, 2, g_axisColours[axis]);
    }
}

// @func 0x00708ED0 DrawBoundBoxes
void DrawBoundBoxes(const BoundBoxList& list, const small3::Mat44& frame, const Colour& colour) {
    static const small3::Mat44 kIdentity = [] {
        small3::Mat44 m{};
        for (int i = 0; i < 4; ++i) m.m[i][i] = 1.0f;
        return m;
    }();
    for (int32_t i = 0; i < list.count; ++i) {
        if (i > 0 && list.data[i].free_8 != 0) continue;
        const BoundRefs& b = *list.data[i].box_4;
        const small3::Segment box{{*b.bounds[0], *b.bounds[1], *b.bounds[2]}, {*b.bounds[3], *b.bounds[4], *b.bounds[5]}};
        DrawBox(frame, kIdentity, box, colour);
    }
}

Colour g_radiusColours[3] = {{1, 1, 1, 1}, {1, 1, 0, 1}, {1, 0.5f, 0, 1}};

// @func 0x00674280 DrawCircleAt
void DrawCircleAt(const small3::Mat44& frame, const Vec3& centre, const Vec3& normal, float radius,
                  const Colour& colour) {
    small3::Mat44 placement;
    r18::BuildFrameFromForward(placement, normal, centre);
    DrawCircle(frame, placement, radius, colour);
}

// @func 0x006CB6A8 DrawRadiusCircles
void DrawRadiusCircles(const small3::Mat44& frame, const small3::Mat44& transform, float radius,
                       float outerCushion, float innerCushion) {
    DrawCircle(frame, transform, radius, g_radiusColours[0]);
    DrawCircle(frame, transform, radius + innerCushion, g_radiusColours[1]);
    DrawCircle(frame, transform, radius + outerCushion + innerCushion, g_radiusColours[2]);
}

}  // namespace navpower::debugdraw
