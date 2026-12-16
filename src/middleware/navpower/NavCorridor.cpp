// Corridor unfolding of a walker's path (r23::FrameHistory): consecutive path areas are laid
// flat edge by edge so the walker can steer through a bent or sloped corridor in one plane.
#include "middleware/navpower/NavRound23.h"

#include <cmath>
#include <cstring>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::r23 {

uint32_t g_corridorRecordCategory = 0;  // NOTE: NavPower global 0x011AD240
uint32_t g_frameHistoryCategory = 0;    // NOTE: NavPower global 0x011AD244

namespace {

using area::Area;
using small3::Mat44;

float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 NormalizedOrZero(const Vec3& v) {
    const float len = std::sqrt(Dot(v, v));
    const float inv = len - 1.0842022e-19f >= 0.0f ? 1.0f / len : 0.0f;
    return {v.x * inv, v.y * inv, v.z * inv};
}

// The unfolded corridor lies in the horizontal plane of NavPower's up axis.
// NOTE: the original reads the up vector from the global set up at 0x0070700C ((0,0,1)).
constexpr Vec3 kUp{0.0f, 0.0f, 1.0f};

// Appends a pointer to an owner's heap array (capacity doubles, starting at one).
void PushPointer(r8::HeapBuffer& buffer, uint32_t category, const void* value) {
    if (buffer.count == buffer.capacity) {
        const uint32_t capacity = buffer.capacity ? buffer.capacity * 2 : 1;
        auto* grown = static_cast<const void**>(r8::Memory().Allocate(capacity * sizeof(void*), category));
        if (buffer.data) {
            std::memcpy(grown, buffer.data, buffer.count * sizeof(void*));
            r8::Memory().Free(buffer.data);
        }
        buffer.data = grown;
        buffer.capacity = capacity;
    }
    static_cast<const void**>(buffer.data)[buffer.count++] = value;
}
const void* PointerAt(const r8::HeapBuffer& buffer, uint32_t i) { return static_cast<const void* const*>(buffer.data)[i]; }

// Placement of the area being unfolded: its own plane frame in world space (tangent, binormal
// and an origin on the area) and where that frame lands in the unfolded corridor.
struct UnfoldFrame {
    const Area* area;
    Vec3 tangent_4;   // in the area plane
    Vec3 binormal_10;  // in the area plane, normal x tangent
    Vec3 origin_1C;
    Vec3 unfoldedX_28;  // images of tangent / binormal / origin in the corridor plane
    Vec3 unfoldedY_34;
    Vec3 unfoldedOrigin_40;

    // Maps a world point on the area into the corridor.
    Vec3 Unfold(const Vec3& p) const {
        const Vec3 rel = Sub(p, origin_1C);
        const float u = Dot(rel, tangent_4), v = Dot(rel, binormal_10);
        return {unfoldedOrigin_40.x + u * unfoldedX_28.x + v * unfoldedY_34.x,
                unfoldedOrigin_40.y + u * unfoldedX_28.y + v * unfoldedY_34.y,
                unfoldedOrigin_40.z + u * unfoldedX_28.z + v * unfoldedY_34.z};
    }
};

// Unit normal of an area's plane (from corners 0, 1 and its normal vertex).
Vec3 AreaNormal(const Area* a) {
    const Vec3& c0 = a->Corner(0);
    return NormalizedOrZero(Cross(Sub(a->Corner(1), c0), Sub(a->Corner(a->NormalVertex()), c0)));
}

// Starts the unfolding at `first`: the corridor keeps the area's first edge direction (projected
// into the horizontal plane) and its first corner.
// @func 0x0070752C UnfoldFrame::Begin
void BeginUnfold(UnfoldFrame& f, const Area* first) {
    f.area = first;
    const Vec3& c0 = first->Corner(0);
    const Vec3 n = AreaNormal(first);
    const Vec3 edge = NormalizedOrZero(Sub(first->Corner(1), c0));
    f.binormal_10 = NormalizedOrZero(Cross(n, edge));
    f.tangent_4 = NormalizedOrZero(Cross(f.binormal_10, n));
    f.origin_1C = c0;
    if (f.tangent_4.x == 0.0f && f.tangent_4.y == 0.0f) {
        f.unfoldedX_28 = {1.0f, 0.0f, 0.0f};
        f.unfoldedY_34 = {0.0f, 1.0f, 0.0f};
    } else {
        f.unfoldedX_28 = NormalizedOrZero(Vec3{f.tangent_4.x, f.tangent_4.y, 0.0f});
        f.unfoldedY_34 = Cross(kUp, f.unfoldedX_28);
    }
    f.unfoldedOrigin_40 = c0;
}

// Moves the unfolding across edge `edge` of the current area into its neighbour: the shared
// edge keeps its unfolded position and the neighbour's frame is rebuilt around it.
// @func 0x0070780C UnfoldFrame::CrossEdge
void CrossEdge(UnfoldFrame& f, const small3::PolygonEdgeRef& edge) {
    const Area* from = reinterpret_cast<const Area*>(edge.polygon);
    const uint32_t i = static_cast<uint32_t>(edge.index);
    const Area* next = reinterpret_cast<const Area*>(static_cast<uintptr_t>(from->Edges()[i].link_0));
    const Vec3& p0 = from->Corner(i);
    const Vec3& p1 = from->Corner((i + 1) % from->EdgeCount());
    const Vec3 q0 = f.Unfold(p0);
    const Vec3 q1 = f.Unfold(p1);

    const Vec3 n = AreaNormal(next);
    f.area = next;
    f.binormal_10 = NormalizedOrZero(Cross(n, Sub(p1, p0)));
    f.tangent_4 = NormalizedOrZero(Cross(f.binormal_10, n));
    f.origin_1C = p0;
    f.unfoldedX_28 = NormalizedOrZero(Sub(q1, q0));
    f.unfoldedY_34 = Cross(kUp, f.unfoldedX_28);
    f.unfoldedOrigin_40 = q0;
}

// The transform from unfolded corridor space to world space for the current area.
// @func 0x00706E94 UnfoldFrame::UnfoldedToWorld
Mat44 UnfoldedToWorld(const UnfoldFrame& f) {
    Mat44 areaToWorld, unfoldedToArea;
    small3::BuildAffine(areaToWorld, f.tangent_4, f.binormal_10, Cross(f.tangent_4, f.binormal_10), f.origin_1C);
    small3::BuildAffine(unfoldedToArea, f.unfoldedX_28, f.unfoldedY_34, Cross(f.unfoldedX_28, f.unfoldedY_34),
                        f.unfoldedOrigin_40);
    InvertRigidTransform(unfoldedToArea);
    Mat44 out;
    small3::ConcatTransforms(out, areaToWorld, unfoldedToArea);
    return out;
}

// Writes the unfolded copy of `area` at *cursor (advancing it): header and corners in corridor
// coordinates. Edges leading to `prev` link to its copy `prevCopy`; edges leading to `next`
// link to the copy that will follow this one directly.
// @func 0x007071E0 CopyAreaUnfolded
Area* CopyAreaUnfolded(const Area* area, const Area* prev, Area* prevCopy, const Area* next,
                       const UnfoldFrame& f, uint8_t** cursor) {
    auto* copy = reinterpret_cast<Area*>(*cursor);
    const uint32_t edgeCount = area->EdgeCount();
    area::InitAreaHeader(*copy, f.Unfold(area->center_10), area->radius_1C, edgeCount,
                         (area->ids_30 & 0x80000000u) != 0, (area->flags_28 >> 7) & 0x3FFFF,
                         area->PlanLayer(), area->GraphIndex(), area->includeBits_24, area->NormalVertex());
    *cursor += 0x38;
    uint8_t* const nextCopy = *cursor + edgeCount * Area::kEdgeSize;
    const auto asLink = [](const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); };
    Area::Edge* out = copy->MutableEdges();
    for (uint32_t i = 0; i < edgeCount; ++i) {
        const Area::Edge& src = area->Edges()[i];
        out[i].link_0 = 0;
        out[i].corner_4 = f.Unfold(src.corner_4);
        out[i].pad_10[0] = 0xFFFF0000u | (src.pad_10[0] & 0xFFFu);
        out[i].pad_10[1] = 0;
        // NOTE: links keep the original's 32-bit pointer words (see Area::Edge::link_0).
        if (prev && src.link_0 == asLink(prev)) out[i].link_0 = asLink(prevCopy);
        if (next && src.link_0 == asLink(next)) out[i].link_0 = asLink(nextCopy);
        *cursor += Area::kEdgeSize;
    }
    return copy;
}

// Unfolds the window's areas one after another into `workspace`, recording each copy and the
// unfolded->world frame of each area.
// @func 0x00707C28 UnfoldCorridor
void UnfoldCorridor(const r8::HeapBuffer& areas, r8::HeapBuffer& copies, uint32_t copyCategory,
                    uint8_t* workspace, Mat44* frames) {
    if (areas.count == 0) return;
    UnfoldFrame frame;
    BeginUnfold(frame, static_cast<const Area*>(PointerAt(areas, 0)));
    uint8_t* cursor = workspace;
    Area* prevCopy = nullptr;
    const uint32_t n = areas.count;
    for (uint32_t i = 0; i < n; ++i) {
        const auto* area = static_cast<const Area*>(PointerAt(areas, i));
        const auto* prev = i > 0 ? static_cast<const Area*>(PointerAt(areas, i - 1)) : nullptr;
        const auto* next = i + 1 < n ? static_cast<const Area*>(PointerAt(areas, i + 1)) : nullptr;
        prevCopy = CopyAreaUnfolded(area, prev, prevCopy, next, frame, &cursor);
        PushPointer(copies, copyCategory, prevCopy);
        frames[i] = UnfoldedToWorld(frame);
        if (next) {
            CrossEdge(frame, small3::FindEdgeTo(reinterpret_cast<const small3::Polygon*>(area),
                                                reinterpret_cast<const small3::Polygon*>(next)));
        }
    }
}

}  // namespace

// @func 0x00708014 FrameHistory::Build
void FrameHistory::Build(const spatial::PodArray<const area::Area*>& areas, int32_t centre, int32_t target) {
    int32_t before = 0, after = 0;
    targetOutside_BCC = GrowAreaWindow(areas, centre, target, &before, &after) ? 0 : 1;
    const int32_t count = before + after + 1;
    for (int32_t i = 0; i < count; ++i) PushPointer(areas_BD0.buffer_4, areaCategory_BE0, areas.data[centre - before + i]);
    UnfoldCorridor(areas_BD0.buffer_4, records_BB8.buffer_4, recordCategory_BC8, workspace_0, frames_BE8);
    for (int32_t i = 0; i < count; ++i) {
        frames_FA8[i] = frames_BE8[i];
        InvertRigidTransform(frames_FA8[i]);
    }
    current_1368 = static_cast<uint32_t>(before);
    cursorList_136C = &records_BB8;
    cursorIndex_1370 = before > 0 ? before : 0;
}

// @func 0x0070846C FrameHistory::FrameHistory
FrameHistory::FrameHistory(const spatial::PodArray<const area::Area*>& areas, int32_t centre, int32_t target)
    : recordCategory_BC8(g_corridorRecordCategory), areaCategory_BE0(g_corridorRecordCategory) {
    records_BB8.buffer_4 = {nullptr, 0, 0};
    areas_BD0.buffer_4 = {nullptr, 0, 0};
    Build(areas, centre, target);
}

// @func 0x00707120 FrameHistory::~FrameHistory
// Runs the member destructors (each releases its heap array).
FrameHistory::~FrameHistory() = default;

void* FrameHistory::operator new(size_t size) {
    return r8::Memory().Allocate(static_cast<uint32_t>(size), g_frameHistoryCategory);
}
void FrameHistory::operator delete(void* p) { r8::Memory().Free(p); }

}  // namespace navpower::r23
