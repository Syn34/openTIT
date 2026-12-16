#include "middleware/navpower/NavDebugDraw.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cmath>
#include <vector>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound23.h"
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

namespace {
// Point `step` of a 16-direction ring of `radius` in the x/y plane of `transform`.
// NOTE: the original reads the directions from a runtime-filled cos/sin table
// (0x011ADB20 +0x10 / +0x50).
Vec3 RingPoint(const small3::Mat44& transform, float radius, int32_t step) {
    const float angle = static_cast<float>(step % 16) * (6.2831855f / 16.0f);
    return small3::TransformPoint(transform, {radius * std::cos(angle), radius * std::sin(angle), 0.0f});
}
// Ring step of segment end `i` when a ring is drawn with `segments` segments.
int32_t RingStep(int32_t i, int32_t segments) { return segments > 15 ? i : i * (16 / segments); }
Vec3 Lift(const small3::Mat44& transform, float height) {
    return {transform.m[2][0] * height, transform.m[2][1] * height, transform.m[2][2] * height};
}
Vec3 Plus(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
}  // namespace

// @func 0x00672DC8 DrawCylinder
void DrawCylinder(const small3::Mat44& frame, const small3::Mat44& transform, float height, float radius,
                  const Colour& colour, int32_t segments) {
    const Vec3 up = Lift(transform, height);
    std::vector<Vec3> points;
    points.reserve(static_cast<size_t>(std::max(segments, 0)) * 6);
    Vec3 previous = RingPoint(transform, radius, 0);
    for (int32_t i = 1; i <= segments; ++i) {
        const Vec3 next = RingPoint(transform, radius, RingStep(i, segments));
        const Vec3 lines[6] = {previous, next, Plus(previous, up), Plus(next, up), next, Plus(next, up)};
        points.insert(points.end(), lines, lines + 6);
        previous = next;
    }
    DrawLines(frame, points.data(), static_cast<int32_t>(points.size()), colour);
}

// @func 0x0067307C DrawCylinderRibs
void DrawCylinderRibs(const small3::Mat44& frame, const small3::Mat44& transform, float height, float radius,
                      const Colour& colour, int32_t segments) {
    const Vec3 up = Lift(transform, height);
    std::vector<Vec3> points;
    Vec3 previous = RingPoint(transform, radius, 0);
    for (int32_t i = 1; i <= segments; ++i) {
        const Vec3 next = RingPoint(transform, radius, RingStep(i, segments));
        points.push_back(Plus(previous, up));
        points.push_back(next);
        previous = next;
    }
    DrawLines(frame, points.data(), static_cast<int32_t>(points.size()), colour);
}

// @func 0x00672B18 DrawCone
void DrawCone(const small3::Mat44& frame, const small3::Mat44& transform, float height, float radius,
              int32_t segments, const Colour& colour) {
    segments = std::clamp(segments, 3, 32);
    const Vec3 apex = Plus({transform.m[3][0], transform.m[3][1], transform.m[3][2]}, Lift(transform, height));
    std::vector<Vec3> ring(static_cast<size_t>(segments));
    for (int32_t i = 0; i < segments; ++i) {
        const float angle = 6.2831855f * static_cast<float>(i) / static_cast<float>(segments);
        ring[size_t(i)] = small3::TransformPoint(transform, {radius * std::cos(angle), radius * std::sin(angle), 0.0f});
    }
    std::vector<Vec3> points;
    points.reserve(size_t(segments) * 4);
    for (int32_t i = 0; i < segments; ++i) {  // base ring
        points.push_back(ring[size_t(i)]);
        points.push_back(ring[size_t((i + 1) % segments)]);
    }
    for (int32_t i = 0; i < segments; ++i) {  // sides
        points.push_back(ring[size_t(i)]);
        points.push_back(apex);
    }
    DrawLines(frame, points.data(), static_cast<int32_t>(points.size()), colour);
}

// @func 0x00673FA4 DrawSphere
void DrawSphere(const small3::Mat44& frame, const small3::Mat44& transform, float radius, const Colour& colour) {
    constexpr int kSteps = 16;
    constexpr float kStep = 6.2831855f / kSteps;
    for (int i = 1; i <= kSteps; ++i) {
        // Meridian through the poles in the vertical plane at longitude i.
        const float cx = radius * std::cos(i * kStep), cy = radius * std::sin(i * kStep);
        Vec3 previous = small3::TransformPoint(transform, {cx, cy, 0.0f});
        for (int j = 1; j <= kSteps; ++j) {
            const float c = std::cos(j * kStep), s = std::sin(j * kStep);
            const Vec3 next = small3::TransformPoint(transform, {cx * c, cy * c, radius * s});
            const Vec3 line[2] = {previous, next};
            DrawLines(frame, line, 2, colour);
            previous = next;
        }
    }
    DrawCircle(frame, transform, radius, colour);
}

// @func 0x00674210 DrawSphere
void DrawSphere(const small3::Mat44& frame, const Sphere& sphere, const Colour& colour) {
    DrawSphere(frame, r23::ContextFrame(sphere.centre), sphere.radius, colour);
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
bool g_drawBroadphaseBoxes = false;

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

Colour g_textColour = {1, 1, 1, 1};

// @func 0x006710B4 DebugDrawState::~DebugDrawState
DebugDrawState::~DebugDrawState() {
    deferredText_B0.items.clear();
    deferredTriangles_A0.clear();
    deferredLines_90.clear();
    frameTriangles_80.clear();
    frameLines_70.clear();
    linesEnabled_70 = false;
}

// @func 0x0067135C CreateDebugDraw
DebugDrawState* CreateDebugDraw() {
    auto* state = new DebugDrawState();
    state->linesEnabled_70 = true;  // the original allocates the list block here
    return state;
}

// @func 0x0067130C DestroyDebugDraw
void DestroyDebugDraw(DebugDrawState* state) { delete state; }

// @func 0x00A76400 TextList::Reserve
void TextList::Reserve(size_t n) { items.reserve(n); }

// @func 0x00A76600 TextList::PushBack
void TextList::PushBack(const TextRecord& record) { items.push_back(record); }

// @func 0x00670CF4 FlushTriangles
void FlushTriangles(const std::vector<TriangleRecord>& triangles) {
    if (triangles.empty()) return;
    constexpr int32_t kBatch = 256;
    Triangle batch[kBatch];
    int32_t count = 0;
    Colour colour = triangles.front().colour;
    for (const TriangleRecord& record : triangles) {
        if (count == kBatch || !(record.colour == colour)) {
            g_debugDraw->renderer_0->DrawTriangles(batch, count, colour);
            count = 0;
            colour = record.colour;
        }
        batch[count++] = record.triangle;
    }
    g_debugDraw->renderer_0->DrawTriangles(batch, count, colour);
}

// @func 0x006716BC DrawTriangle
// NOTE: the original reads `frame` from +0x3C of the drawing owner it is given.
void DrawTriangle(const small3::Mat44& frame, const Vec3& a, const Vec3& b, const Vec3& c, const Colour& colour) {
    DebugDrawState* state = g_debugDraw;
    if (!state || !state->renderer_0 || !state->linesEnabled_70) return;
    const Triangle triangle{{small3::TransformPoint(frame, a), small3::TransformPoint(frame, b),
                             small3::TransformPoint(frame, c)}};
    if (state->immediate_58) {
        state->renderer_0->DrawTriangles(&triangle, 1, colour);
    } else if (state->batchPerFrame_44) {
        state->frameTriangles_80.push_back({triangle, colour});
        if (state->frameTriangles_80.size() > 500) {
            FlushTriangles(state->frameTriangles_80);
            state->frameTriangles_80.clear();
        }
    } else {
        state->deferredTriangles_A0.push_back({triangle, colour});
    }
}

// @func 0x006721D0 DrawSolidBox
void DrawSolidBox(const small3::Mat44& frame, const small3::Mat44& transform, const small3::Segment& box,
                  const Colour& colour) {
    // Corner i takes max x for i >= 4, max y for bit 1, max z for bit 0.
    Vec3 c[8];
    for (int i = 0; i < 8; ++i) {
        const Vec3 local{(i >= 4 ? box.p1 : box.p0).x, ((i & 2) ? box.p1 : box.p0).y, ((i & 1) ? box.p1 : box.p0).z};
        c[i] = small3::TransformPoint(transform, local);
    }
    static const int kTriangles[12][3] = {{1, 5, 7}, {1, 7, 3}, {0, 4, 5}, {0, 5, 1}, {4, 6, 7}, {4, 7, 5},
                                          {6, 2, 3}, {6, 3, 7}, {2, 0, 1}, {2, 1, 3}, {4, 0, 2}, {4, 2, 6}};
    for (const auto& t : kTriangles) DrawTriangle(frame, c[t[0]], c[t[1]], c[t[2]], colour);
}

// @func 0x00671B28 DrawSolidCone
void DrawSolidCone(const small3::Mat44& frame, const small3::Mat44& transform, float height, float radius,
                   const Colour& colour) {
    constexpr int kSegments = 8;
    const Vec3 apex = small3::TransformPoint(transform, {0, 0, height});
    Vec3 previous = small3::TransformPoint(transform, {radius, 0, 0});
    for (int i = 1; i <= kSegments; ++i) {
        const float angle = static_cast<float>(i) * 6.2831855f / kSegments;
        const Vec3 point = small3::TransformPoint(transform, {radius * std::cos(angle), radius * std::sin(angle), 0});
        DrawTriangle(frame, previous, point, apex, colour);
        DrawTriangle(frame, point, previous, apex, colour);
        previous = point;
    }
}

// @func 0x00671D0C DrawArrowHead
void DrawArrowHead(const small3::Mat44& frame, const Vec3& from, const Vec3& to, const Colour& colour) {
    const Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z};
    const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (length <= 1.0842022e-19f) return;
    const Vec3 dir{d.x / length, d.y / length, d.z / length};
    const float size = std::min(length * 0.25f, small2::GetCurrentContextValue());
    const Vec3 base{to.x - dir.x * size, to.y - dir.y * size, to.z - dir.z * size};
    small3::Mat44 transform;
    r18::BuildFrameFromForward(transform, dir, base);
    DrawSolidCone(frame, transform, size, size * 0.15f, colour);
}

// @func 0x00610904 DrawSegmentQuad
void DrawSegmentQuad(const small3::Mat44& frame, const small3::Segment& a, const small3::Segment& b,
                     const Colour& colour) {
    const Vec3 edges[4][2] = {{a.p0, a.p1}, {b.p0, b.p1}, {a.p0, b.p0}, {a.p1, b.p1}};
    for (const auto& e : edges) DrawLines(frame, e, 2, colour);
    const Colour face{colour.r, colour.g, colour.b, 0.25f};
    DrawTriangle(frame, a.p0, b.p1, a.p1, face);
    DrawTriangle(frame, a.p0, b.p0, b.p1, face);
    DrawTriangle(frame, a.p0, a.p1, b.p1, face);
    DrawTriangle(frame, a.p0, b.p1, b.p0, face);
}

// @func 0x00657380 DrawArea
void DrawArea(const area::Area& area, const small3::Mat44& frame, const Colour& colour) {
    const int32_t n = static_cast<int32_t>(area.EdgeCount());
    std::vector<Vec3> corners(static_cast<size_t>(n));
    for (int32_t i = 0; i < n; ++i) {
        const Vec3 edge[2] = {area.Corner(i), area.Corner((i + 1) % n)};
        DrawLines(frame, edge, 2, colour);
        corners[i] = edge[0];
    }
    if (!api::System().parts_8->Planner()->flags_24.flags[1] || n <= 2) return;
    const Colour face{colour.r, colour.g, colour.b, 0.25f};
    for (int32_t i = 2; i < n; ++i) DrawTriangle(frame, corners[0], corners[i - 1], corners[i], face);
}

// @func 0x006651B8 DrawAreas
// NOTE: the original takes the list object (areas at +4, count at +8).
void DrawAreas(const area::Area* const* areas, int32_t count, const small3::Mat44& frame, const Colour& colour) {
    if (!areas) return;
    for (int32_t i = 0; i < count; ++i) DrawArea(*areas[i], frame, colour);
}

// @func 0x00687000 DrawStripedCylinder
void DrawStripedCylinder(const small3::Mat44& frame, const small3::Mat44& transform, float height, float radius,
                         const Colour& colour) {
    const Vec3 up{transform.m[2][0] * height, transform.m[2][1] * height, transform.m[2][2] * height};
    auto raised = [&](const Vec3& p) { return Vec3{p.x + up.x, p.y + up.y, p.z + up.z}; };
    const Vec3 bottomCentre{transform.m[3][0], transform.m[3][1], transform.m[3][2]};
    const Vec3 topCentre = raised(bottomCentre);
    Vec3 previous = small3::TransformPoint(transform, {radius, 0, 0});
    for (int i = 1; i <= 16; ++i) {
        const float angle = static_cast<float>(i) * 6.2831855f * 0.0625f;
        const Vec3 point = small3::TransformPoint(transform, {radius * std::cos(angle), radius * std::sin(angle), 0});
        if (i & 1) {
            const Vec3 top = raised(point), previousTop = raised(previous);
            DrawTriangle(frame, bottomCentre, point, previous, colour);
            DrawTriangle(frame, topCentre, previousTop, top, colour);
            DrawTriangle(frame, previous, point, previousTop, colour);
            DrawTriangle(frame, point, top, previousTop, colour);
        }
        previous = point;
    }
}

// @func 0x00688364 DrawSpokes
void DrawSpokes(const small3::Mat44& frame, const small3::Mat44& transform, float radius, int32_t count, bool solid,
                const Colour& colour) {
    const Vec3 centre{transform.m[3][0], transform.m[3][1], transform.m[3][2]};
    const float step = 6.2831855f / static_cast<float>(count);
    auto at = [&](float angle) {
        return small3::TransformPoint(transform, {radius * std::cos(angle), radius * std::sin(angle), 0});
    };
    for (int32_t i = 0; i < count; ++i) {
        const float angle = static_cast<float>(i) * 6.2831855f / static_cast<float>(count);
        const Vec3 point = at(angle);
        if (!solid) {
            const Vec3 line[2] = {centre, point};
            DrawLines(frame, line, 2, colour);
            continue;
        }
        const Vec3 edge = at(step * 0.33f + angle);
        DrawTriangle(frame, centre, point, edge, colour);
        DrawTriangle(frame, centre, edge, point, colour);
    }
}

// @func 0x006736AC DrawArrow
void DrawArrow(const small3::Mat44& frame, const Vec3& from, const Vec3& to, const Colour& colour) {
    DrawArrowHead(frame, from, to, colour);
    const Vec3 line[2] = {from, to};
    DrawLines(frame, line, 2, colour);
}

// @func 0x0067245C DrawSolidArc
void DrawSolidArc(const small3::Mat44& frame, float startAngle, float endAngle, float radius,
                  const small3::Mat44& transform, const Colour& colour) {
    const float from = std::min(startAngle, endAngle);
    const float to = std::max(startAngle, endAngle);
    const Vec3 centre{transform.m[3][0], transform.m[3][1], transform.m[3][2]};
    Vec3 previous = small3::TransformPoint(transform, {radius * std::cos(from), radius * std::sin(from), 0});
    for (int i = 1; i <= 16; ++i) {
        float angle = static_cast<float>(i) * 6.2831855f * 0.0625f + from;
        const bool last = to <= angle;
        if (last) angle = to;
        const Vec3 point = small3::TransformPoint(transform, {radius * std::cos(angle), radius * std::sin(angle), 0});
        DrawTriangle(frame, centre, previous, point, colour);
        if (last) break;
        previous = point;
    }
}

// @func 0x00671E48 DrawSolidCylinderSegment
void DrawSolidCylinderSegment(const small3::Mat44& frame, const small3::Mat44& transform, float height,
                              float radius, const Colour& colour, float startAngle, float endAngle,
                              int32_t segments, uint32_t parts) {
    if (segments <= -1) return;
    const Vec3 up{transform.m[2][0] * height, transform.m[2][1] * height, transform.m[2][2] * height};
    auto raised = [&](const Vec3& p) { return Vec3{p.x + up.x, p.y + up.y, p.z + up.z}; };
    const Vec3 bottomCentre{transform.m[3][0], transform.m[3][1], transform.m[3][2]};
    const Vec3 topCentre = raised(bottomCentre);
    Vec3 prevBottom{}, prevTop{};
    for (int32_t i = 0;; ++i) {
        const float angle = startAngle + static_cast<float>(i) * (endAngle - startAngle) / static_cast<float>(segments);
        const Vec3 bottom =
            small3::TransformPoint(transform, {radius * std::cos(angle), radius * std::sin(angle), 0});
        const Vec3 top = raised(bottom);
        if (i > 0) {
            if (parts & kCylinderTop) {
                DrawTriangle(frame, topCentre, prevTop, top, colour);
                DrawTriangle(frame, topCentre, top, prevTop, colour);
            }
            if (parts & kCylinderSides) {
                DrawTriangle(frame, prevBottom, bottom, prevTop, colour);
                DrawTriangle(frame, bottom, top, prevTop, colour);
                DrawTriangle(frame, prevBottom, prevTop, bottom, colour);
                DrawTriangle(frame, bottom, prevTop, top, colour);
            }
            if (parts & kCylinderBottom) {
                DrawTriangle(frame, bottomCentre, prevBottom, bottom, colour);
                DrawTriangle(frame, bottomCentre, bottom, prevBottom, colour);
            }
        }
        if (i == segments) break;
        prevBottom = bottom;
        prevTop = top;
    }
}

// @func 0x006739BC DrawCapsuleOutline
void DrawCapsuleOutline(const small3::Mat44& frame, const small3::Segment& segment, float radius, const Vec3& up,
                        const Colour& colour) {
    auto normalized = [](const Vec3& v) {
        const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        const float inv = len >= 1.0842022e-19f ? 1.0f / len : 0.0f;
        return Vec3{v.x * inv, v.y * inv, v.z * inv};
    };
    auto cross = [](const Vec3& a, const Vec3& b) {
        return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    };
    // Local frame: x along the segment, y across it in the plane, z = x cross y.
    const Vec3 x = normalized({segment.p1.x - segment.p0.x, segment.p1.y - segment.p0.y, segment.p1.z - segment.p0.z});
    const Vec3 y = normalized(cross(up, x));
    const Vec3 z = cross(x, y);
    small3::Mat44 transform;
    small3::BuildAffine(transform, x, y, z, segment.p0);
    auto ring = [&](float angle) {
        return small3::TransformPoint(transform, {radius * std::cos(angle), radius * std::sin(angle), 0});
    };
    constexpr float kPi = 3.1415927f;
    const Vec3 start = small3::TransformPoint(transform, {0, radius, 0});
    Vec3 previous = start;
    for (int i = 1; i <= 8; ++i) {  // half circle around the start, through -x
        const Vec3 point = ring(static_cast<float>(i) * kPi * 0.125f + kPi * 0.5f);
        const Vec3 line[2] = {previous, point};
        DrawLines(frame, line, 2, colour);
        previous = point;
    }
    transform.m[3][0] = segment.p1.x;
    transform.m[3][1] = segment.p1.y;
    transform.m[3][2] = segment.p1.z;
    for (int i = 0; i <= 8; ++i) {  // one side, then the half circle around the end
        const Vec3 point = ring(static_cast<float>(i) * kPi * 0.125f + 4.712389f);
        const Vec3 line[2] = {previous, point};
        DrawLines(frame, line, 2, colour);
        previous = point;
    }
    const Vec3 closing[2] = {previous, start};
    DrawLines(frame, closing, 2, colour);
}

// @func 0x0067333C DrawText
void DrawText(const small3::Mat44& frame, const Vec3& position, const char* format, ...) {
    DebugDrawState* state = g_debugDraw;
    if (!state || !state->renderer_0 || !state->linesEnabled_70) return;
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    const Vec3 placed = small3::TransformPoint(frame, position);
    if (state->immediate_58 || state->batchPerFrame_44)
        state->renderer_0->DrawText(placed, g_textColour, text);
    else
        state->deferredText_B0.PushBack({placed, text});
}

}  // namespace navpower::debugdraw
