// Joining a newly loaded navigation graph to the graphs around it (ConnectToNeighbourGraphs).
//
// Graphs are built separately, so where two of them meet their border edges (edge kind 1,
// "seam" edges of the flagged areas near the graph's border) do not line up. Stitching:
//  1. obstacles near the seams are carved back out, so the seams are the original edges;
//  2. every seam edge is split where a corner of an opposite seam edge projects onto it;
//  3. seam edges of both sides that now face each other are bridged by new dynamic areas
//     (a quad, or two triangles when the four corners are not planar);
//  4. optionally, the holes left where three graphs meet are filled with two triangles;
//  5. islands, custom links and obstacle carving are brought up to date again.
#include "middleware/navpower/NavGraphLoad.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <vector>

#include "middleware/navpower/NavIslands.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavObstacleCarve.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound30.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::stitch_detail {

using small::Vec3;
using spatial::AreaEdgeRef;

// NOTE: runtime-initialised NavPower constants (0x011ACDF8 + 0x0 / 0x190 / 0x194); their
// values are not in the binary. The port picks values that keep the intent: points close to
// a segment end are dropped, and only edges running against each other are matched.
float g_splitEndScale = 1.0f;          // +0x000: split point drop distance (x distanceSq)
float g_seamOppositeCosine = 0.9f;     // +0x190: bridged edges need dot(dirA, dirB) < -this
float g_splitOppositeCosine = -0.9f;   // +0x194: split sources need dot(dirA, dirB) < this

constexpr float kTinyLength = 1.0842022e-19f;

Vec3 Lerp(const Vec3& origin, const Vec3& direction, float t) {
    return {origin.x + direction.x * t, origin.y + direction.y * t, origin.z + direction.z * t};
}
float DistSq(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 UnitOrZero(const Vec3& v) {
    const float length = std::sqrt(Dot(v, v));
    const float scale = length >= kTinyLength ? 1.0f / length : 0.0f;
    return {v.x * scale, v.y * scale, v.z * scale};
}
const Vec3& EdgeStart(const AreaEdgeRef& ref) { return ref.area->Corner(uint32_t(ref.edge)); }
const Vec3& EdgeEnd(const AreaEdgeRef& ref) {
    return ref.area->Corner(uint32_t((ref.edge + 1) % int32_t(ref.area->EdgeCount())));
}

}  // namespace navpower::stitch_detail

namespace navpower::spatial {

using namespace stitch_detail;

// @func 0x0061F410 EdgeSegment::AddSplitPoint
void EdgeSegment::AddSplitPoint(const Vec3& p, float tolerance, float maxDistance, int32_t kind) {
    if (!(length_1C > kTinyLength)) return;
    const float along = Dot(Sub(p, start_4), direction_20);
    if (along <= tolerance || length_1C - tolerance <= along) return;
    const float distanceSq = r13::SqDistancePointToSegment(p, r13::Segment{start_4, end_10});
    if (maxDistance * maxDistance < distanceSq) return;
    for (int32_t i = 0; i < splits_2C.count; ++i) {
        SplitPoint& known = splits_2C.data[i];
        if (std::fabs(known.along_C - along) > tolerance) continue;
        if (known.kind_14 == kind) return;
        known.distanceSq_10 = std::min(known.distanceSq_10, distanceSq);
        known.kind_14 = SplitPoint::kBoth;
        return;
    }
    splits_2C.PushBack({Lerp(start_4, direction_20, along), along, distanceSq, kind});
}

// @func 0x0061F7F8 EdgeSegment::CollectSplitPoints
void EdgeSegment::CollectSplitPoints(float tolerance, float maxDistance, const Bvh& edges) {
    const Vec3 middle{(start_4.x + end_10.x) * 0.5f, (start_4.y + end_10.y) * 0.5f, (start_4.z + end_10.z) * 0.5f};
    BvhPointCursor cursor;
    cursor.Begin(small::Vec4{middle.x, middle.y, middle.z, length_1C * 0.5f}, edges);
    for (; !cursor.done_414; cursor.Advance()) {
        const auto& other = *static_cast<const AreaEdgeRef*>(cursor.Current()->first_4);
        const Vec3& a = EdgeStart(other);
        const Vec3& b = EdgeEnd(other);
        if (Dot(UnitOrZero(Sub(b, a)), direction_20) >= g_splitOppositeCosine) continue;
        AddSplitPoint(a, tolerance, maxDistance, SplitPoint::kOtherStart);
        AddSplitPoint(b, tolerance, maxDistance, SplitPoint::kOtherEnd);
    }
    std::sort(splits_2C.data, splits_2C.data + splits_2C.count,
              [](const SplitPoint& x, const SplitPoint& y) { return x.along_C < y.along_C; });
}

}  // namespace navpower::spatial

namespace navpower::area {
// Shortest distance between the segments a0-a1 and b0-b1 (defined below; also used by strip links).
float SegmentDistance(const small::Vec3& a0, const small::Vec3& a1, const small::Vec3& b0, const small::Vec3& b1);

using obstacles::Obstacle;
using small::Vec3;
using spatial::AreaEdgeRef;
using spatial::EdgeSegment;
using spatial::PodArray;
using spatial::SplitPoint;
using namespace stitch_detail;

// ---- graph helpers ------------------------------------------------------------------------

void Graph::AddDynamicArea(Area* area) {
    if (dynamicAreas_64.count_68 == dynamicCapacity_6C) {
        const int32_t capacity = dynamicCapacity_6C ? dynamicCapacity_6C * 2 : 1;
        auto** grown = static_cast<void**>(r8::Memory().Allocate(sizeof(void*) * uint32_t(capacity), dynamicCategory_70));
        for (int32_t i = 0; i < dynamicAreas_64.count_68; ++i) grown[i] = dynamicAreas_64.data_64[i];
        if (dynamicAreas_64.data_64) r8::Memory().Free(dynamicAreas_64.data_64);
        dynamicAreas_64.data_64 = grown;
        dynamicCapacity_6C = capacity;
    }
    dynamicAreas_64.data_64[dynamicAreas_64.count_68++] = area;

    const small2::Box box = spatial::AreaBounds(*area);
    bounds_A4.min = {std::min(bounds_A4.min.x, box.min.x), std::min(bounds_A4.min.y, box.min.y),
                     std::min(bounds_A4.min.z, box.min.z)};
    bounds_A4.max = {std::max(bounds_A4.max.x, box.max.x), std::max(bounds_A4.max.y, box.max.y),
                     std::max(bounds_A4.max.z, box.max.z)};
    if (leaf_BC) spatial::Bvh::GrowToContain(leaf_BC, bounds_A4);
}

void Graph::AddNeighbour(Graph* other) {
    if (std::find(neighbours_84.data, neighbours_84.data + neighbours_84.count, other) ==
        neighbours_84.data + neighbours_84.count)
        neighbours_84.PushBack(other);
}

namespace {

using AreaPtrList = obstacles::AreaList;
using ObstacleList = PodArray<Obstacle*>;

const api::PlannerSettings& Settings() { return *api::System().parts_8->Planner(); }

small3::Polygon& AsPolygon(Area* area) { return *reinterpret_cast<small3::Polygon*>(area); }  // same record

constexpr uint32_t kEdgeKindMask = 0x6000;
constexpr uint32_t kSeamEdge = 0x2000;  // edge kind 1: a graph border that may be stitched
bool IsSeamEdge(const Area::Edge& e) { return (e.pad_10[0] & kEdgeKindMask) == kSeamEdge; }

template <typename T>
bool Contains(const PodArray<T>& list, const T& value) {
    return std::find(list.data, list.data + list.count, value) != list.data + list.count;
}

// Calls `fn` for each listed area, or for its sub-areas in its place.
template <typename Fn>
void ForEachLeafArea(const AreaPtrList& areas, Fn fn) {
    for (int32_t i = 0; i < areas.count; ++i) {
        Area* owner = areas.data[i];
        const area::AreaList* subs = owner->subAreas_4;
        if (!subs || subs->count_0 == 0) {
            fn(*owner);
            continue;
        }
        Area* sub = const_cast<Area*>(subs->First());
        for (uint32_t s = 0; s < subs->count_0; ++s, sub = const_cast<Area*>(sub->NextSubArea())) fn(*sub);
    }
}

Graph* LayerGraph(const Graph& graph, const Area& area) { return graph.layer_4->slots_20[area.GraphIndex()]; }

// @func 0x00616D80 CollectNeighbourBoxes
// The boxes of every listed graph but `self`, each grown by `margin`.
void CollectNeighbourBoxes(const Graph& self, const HeapArray<const Graph*>& graphs, float margin,
                           std::vector<small2::Box>& out) {
    out.reserve(size_t(std::max(graphs.count, 0)));
    for (int32_t i = 0; i < graphs.count; ++i)
        if (graphs.data[i] != &self) out.push_back(small2::ExpandBox(margin, graphs.data[i]->bounds_A4));
}

// The flagged areas (border areas) of `graph` whose bounding sphere reaches one of `boxes`.
void CollectBorderAreasNear(const Graph& graph, const std::vector<small2::Box>& boxes, AreaPtrList& out) {
    const HeapArray<Area*>& flagged = graph.flaggedAreas_94;
    for (int32_t i = 0; i < flagged.count; ++i) {
        Area* area = flagged.data[i];
        const float reachSq = area->radius_1C * area->radius_1C;
        for (const small2::Box& box : boxes) {
            if (small3::DistanceSqToBox(area->center_10, small3::Aabb{box.min, box.max}) <= reachSq) {
                out.PushBack(area);
                break;
            }
        }
    }
}

// Every seam edge of the listed areas (owners, not sub-areas).
void CollectSeamEdges(const AreaPtrList& areas, std::vector<AreaEdgeRef>& out) {
    for (int32_t i = 0; i < areas.count; ++i) {
        const Area* area = areas.data[i];
        for (uint32_t e = 0; e < area->EdgeCount(); ++e)
            if (IsSeamEdge(area->Edges()[e])) out.push_back({area, int32_t(e)});
    }
}

// @func 0x00616868 CollectOpenSeamEdges
// The seam edges without a neighbour of the listed areas (sub-areas in their owners' place).
void CollectOpenSeamEdges(const AreaPtrList& areas, std::vector<AreaEdgeRef>& out) {
    ForEachLeafArea(areas, [&](Area& area) {
        for (uint32_t e = 0; e < area.EdgeCount(); ++e) {
            const Area::Edge& edge = area.Edges()[e];
            if (IsSeamEdge(edge) && !edge.link_0) out.push_back({&area, int32_t(e)});
        }
    });
}

// Items for a tree over edges: each edge's box, the edge reference as payload.
PodArray<spatial::BvhItem> EdgeItems(const std::vector<AreaEdgeRef>& edges) {
    PodArray<spatial::BvhItem> items{};
    items.category = small2::g_defaultTag;
    items.Reserve(int32_t(edges.size()));
    for (const AreaEdgeRef& ref : edges) {
        const Vec3& a = EdgeStart(ref);
        const Vec3& b = EdgeEnd(ref);
        spatial::BvhItem item{};
        item.box = {{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)},
                    {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}};
        item.payload_18 = const_cast<AreaEdgeRef*>(&ref);
        item.leaf_1C = nullptr;
        items.PushBack(item);
    }
    return items;
}

// NOTE: allocation category of the edge trees (0x011ADD84), not modelled.
uint32_t g_edgeTreeCategory = 0;

// @func 0x00618078 NewEdgeTree
// A heap-allocated tree over `edges` (payload: pointer into `edges`).
spatial::Bvh* NewEdgeTree(const std::vector<AreaEdgeRef>& edges) {
    PodArray<spatial::BvhItem> items = EdgeItems(edges);
    auto* tree = new (r8::Memory().Allocate(sizeof(spatial::Bvh), g_edgeTreeCategory)) spatial::Bvh;
    tree->Init();
    tree->Build(items);
    items.Release();
    return tree;
}
void DeleteEdgeTree(spatial::Bvh* tree) {
    if (!tree) return;
    tree->Clear();
    r8::Memory().Free(tree);
}

// @func 0x00657D14 EdgeTouchesRegion
// Whether the edge passes within the region's bounding sphere and reaches into its planes.
bool EdgeTouchesRegion(const AreaEdgeRef& ref, const PodArray<r30::ClipPlane>& planes,
                       const r30::BoundingSphere& bounds) {
    const Vec3 corners[2] = {EdgeStart(ref), EdgeEnd(ref)};
    const Vec3 closest = small3::ClosestPointOnSegment(small3::Segment{corners[0], corners[1]}, bounds.centre);
    if (DistSq(closest, bounds.centre) > bounds.radius * bounds.radius) return false;
    return r30::PolygonTouchesRegion(corners, 2, planes);
}

// @func 0x00625750 ObstacleTouchesEdges
// Whether the obstacle's carving region (for agents of `radius`) touches an edge of `edges`.
bool ObstacleTouchesEdges(const Obstacle& obstacle, float radius, const spatial::Bvh& edges) {
    PodArray<r30::ClipPlane> planes{};
    planes.category = 2;
    r30::BoundingSphere bounds{};
    obstacles::ObstacleRegion(obstacle, radius, planes, bounds);
    bool touches = false;
    spatial::BvhPointCursor cursor;
    cursor.Begin(small::Vec4{bounds.centre.x, bounds.centre.y, bounds.centre.z, bounds.radius}, edges);
    for (; !cursor.done_414; cursor.Advance()) {
        if (EdgeTouchesRegion(*static_cast<const AreaEdgeRef*>(cursor.Current()->first_4), planes, bounds)) {
            touches = true;
            break;
        }
    }
    planes.Release();
    return touches;
}

// @func 0x00625874 CollectObstaclesNearEdges
// The obstacles affecting plan layer `layer` whose region touches one of `edges`.
void CollectObstaclesNearEdges(const obstacles::ObstacleTable& table, uint32_t layer, float radius,
                               const spatial::Bvh& edges, ObstacleList& out) {
    const uint32_t mask = 1u << layer;
    for (Obstacle* o = table.newest_14; o; o = o->prev_14)
        if ((o->data_20.affectedLayers & mask) && ObstacleTouchesEdges(*o, radius, edges)) out.PushBack(o);
}

// @func 0x00625584 CollectObstaclesOverGraph
// The obstacles affecting the graph's plan layer that reach into one of its areas.
void CollectObstaclesOverGraph(const obstacles::ObstacleTable& table, const Graph& graph, ObstacleList& out) {
    const uint32_t mask = 1u << graph.layer_4->field_4;
    for (Obstacle* o = table.newest_14; o; o = o->prev_14) {
        if (!(o->data_20.affectedLayers & mask)) continue;
        PodArray<r30::ClipPlane> planes{};
        planes.category = small2::g_defaultTag;
        AreaPtrList areas{};
        areas.category = small2::g_defaultTag;
        r30::BoundingSphere bounds{};
        obstacles::ObstacleRegion(*o, graph.layer_4->radius_8, planes, bounds);
        obstacles::CollectGraphAreasInRegion(graph, planes, bounds, areas);
        if (areas.count != 0) out.PushBack(o);
        planes.Release();
        areas.Release();
    }
}

// @func 0x00626C4C CarveObstacles
void CarveObstacles(PlanLayerTable& planner, const ObstacleList& list, spatial::SpaceGraphs& layer, bool removing,
                    const Graph* skip) {
    for (int32_t i = 0; i < list.count; ++i)
        obstacles::CarveObstacleIntoLayer(planner, *list.data[i], layer, removing, skip);
}

// @func 0x0061A218 CollectLinkTypesOfLeafAreas
// The custom link types lying in the listed areas (sub-areas in their owners' place), once.
void CollectLinkTypesOfLeafAreas(const AreaPtrList& areas, PodArray<r23::LinkType*>& types) {
    ForEachLeafArea(areas, [&](Area& area) {
        for (const r23::LinkHalf* link = area.links_8; link; link = link->next_28) {
            auto* type = const_cast<r23::LinkType*>(link->type_30);
            if (!Contains(types, type)) types.PushBack(type);
        }
    });
}

// @func 0x006260DC CollapseLoneSubAreas
void CollapseLoneSubAreas(const AreaPtrList& areas) {
    const bool copyCosts = !Settings().lazyEdgeCosts_14;
    for (int32_t i = 0; i < areas.count; ++i) obstacles::CollapseLoneSubArea(*areas.data[i], copyCosts);
}

// ---- splitting seam edges ---------------------------------------------------------------

// Seam segments of one area with their split points (owning their point lists).
class SegmentList {
public:
    SegmentList() = default;
    SegmentList(const SegmentList&) = delete;
    SegmentList& operator=(const SegmentList&) = delete;
    ~SegmentList() { Release(); }

    int32_t Count() const { return count_; }
    EdgeSegment& operator[](int32_t i) { return data_[i]; }

    // @func 0x00A6CE70 SegmentList::PushBack
    // Appends a copy of `segment` with its own copy of the split points.
    void PushBack(const EdgeSegment& segment) {
        if (count_ == capacity_) Reserve(capacity_ ? capacity_ * 2 : 1);
        EdgeSegment& copy = data_[count_++];
        copy = segment;
        copy.splits_2C = PodArray<SplitPoint>{};
        copy.splits_2C.category = segment.splits_2C.category;
        copy.splits_2C.Reserve(segment.splits_2C.count);
        for (int32_t i = 0; i < segment.splits_2C.count; ++i) copy.splits_2C.PushBack(segment.splits_2C.data[i]);
    }
    // @func 0x00A6C850 SegmentList::Reserve
    // Grows the storage to `capacity` segments, moving the existing ones.
    void Reserve(int32_t capacity) {
        if (capacity <= capacity_) return;
        auto* grown = static_cast<EdgeSegment*>(r8::Memory().Allocate(sizeof(EdgeSegment) * uint32_t(capacity), category_));
        for (int32_t i = 0; i < count_; ++i) grown[i] = data_[i];  // the point lists move along
        if (data_) r8::Memory().Free(data_);
        data_ = grown;
        capacity_ = capacity;
    }
    // Removes segment `i` (its points are freed), keeping the order.
    void EraseAt(int32_t i) {
        data_[i].splits_2C.Release();
        for (int32_t k = i; k + 1 < count_; ++k) data_[k] = data_[k + 1];
        --count_;
    }
    void Release() {
        for (int32_t i = 0; i < count_; ++i) data_[i].splits_2C.Release();
        if (data_) r8::Memory().Free(data_);
        data_ = nullptr;
        count_ = capacity_ = 0;
    }

private:
    EdgeSegment* data_ = nullptr;
    int32_t count_ = 0;
    int32_t capacity_ = 0;
    uint32_t category_ = small2::g_defaultTag;
};

// @func 0x0061FCAC CollectAreaSplits
// The open seam edges of `area` that have split points from the edges in `edges`.
void CollectAreaSplits(const Area& area, const spatial::Bvh& edges, float tolerance, float maxDistance,
                       SegmentList& out) {
    for (uint32_t e = 0; e < area.EdgeCount(); ++e) {
        const Area::Edge& edge = area.Edges()[e];
        if (!IsSeamEdge(edge) || edge.link_0) continue;
        EdgeSegment segment;
        segment.Init({&area, int32_t(e)});
        segment.CollectSplitPoints(tolerance, maxDistance, edges);
        if (segment.splits_2C.count != 0) out.PushBack(segment);
        segment.splits_2C.Release();
    }
}

// Drops split points too close to the segment end they lead into: a first point that only
// ends another edge near the segment start, or a last point that only starts another edge
// near the segment end.
void DropSplitsAtEnds(EdgeSegment& segment) {
    PodArray<SplitPoint>& splits = segment.splits_2C;
    if (splits.count == 0) return;
    const SplitPoint& first = splits.data[0];
    if (first.kind_14 == SplitPoint::kOtherEnd &&
        DistSq(first.point_0, segment.start_4) < first.distanceSq_10 * g_splitEndScale) {
        for (int32_t k = 0; k + 1 < splits.count; ++k) splits.data[k] = splits.data[k + 1];
        --splits.count;
    }
    if (splits.count == 0) return;
    const SplitPoint& last = splits.data[splits.count - 1];
    if (last.kind_14 == SplitPoint::kOtherStart &&
        DistSq(last.point_0, segment.end_10) < last.distanceSq_10 * g_splitEndScale)
        --splits.count;
}

// @func 0x0061FE44 SplitSeamEdges
// Splits the open seam edges of `area` (or of its sub-areas) where corners of the opposite
// seam edges in `edges` project onto them: the areas are rebuilt as sub-areas through a mesh.
// Nothing changes when the result would exceed 127 edges.
void SplitSeamEdges(Area& area, const spatial::Bvh& edges, float tolerance, float maxDistance) {
    SegmentList segments;
    const area::AreaList* subs = area.subAreas_4;
    if (subs && subs->count_0 != 0) {
        const Area* sub = subs->First();
        for (uint32_t s = 0; s < subs->count_0; ++s, sub = sub->NextSubArea())
            CollectAreaSplits(*sub, edges, tolerance, maxDistance, segments);
    } else {
        CollectAreaSplits(area, edges, tolerance, maxDistance, segments);
    }
    for (int32_t i = 0; i < segments.Count();) {
        DropSplitsAtEnds(segments[i]);
        if (segments[i].splits_2C.count == 0)
            segments.EraseAt(i);
        else
            ++i;
    }
    if (segments.Count() == 0) return;

    AreaPtrList areas{};
    areas.category = small2::g_defaultTag;
    areas.PushBack(&area);
    spatial::HalfEdgeMesh mesh;
    mesh.Init();
    obstacles::ImportAreasIntoMesh(mesh, areas);
    int32_t edgeCount = int32_t(area.EdgeCount());
    for (int32_t i = 0; i < segments.Count(); ++i) {
        EdgeSegment& segment = segments[i];
        for (spatial::TrackingRecord* half = mesh.edges_4; half; half = half->next_0) {
            if (half->sourceEdge_2C != segment.edge_0) continue;
            for (int32_t k = 0; k < segment.splits_2C.count; ++k) {
                mesh.SplitEdge(half, segment.splits_2C.data[k].point_0);
                half = half->prev_14;  // the remaining piece
            }
            break;
        }
        edgeCount += segment.splits_2C.count;
    }
    mesh.BuildFaces();
    if (edgeCount <= 0x7F) {
        obstacles::UpdateFaceObstacles(mesh, nullptr, true);
        obstacles::RebuildCarvedSubAreas(mesh, areas);
    }
    mesh.Destroy();
    areas.Release();
}

// @func 0x006205E0 SplitAgainst
// Splits the open seam edges of `areas` at the corners of the open seam edges of `others`.
void SplitAgainst(const AreaPtrList& areas, const AreaPtrList& others, float tolerance, float maxDistance) {
    std::vector<AreaEdgeRef> edges;
    CollectOpenSeamEdges(others, edges);
    spatial::Bvh* tree = NewEdgeTree(edges);
    for (int32_t i = 0; i < areas.count; ++i) SplitSeamEdges(*areas.data[i], *tree, tolerance, maxDistance);
    DeleteEdgeTree(tree);
}

// ---- bridging facing seam edges ------------------------------------------------------------


// Two seam edges that face each other across a gap, and how well they match.
struct SeamMatch {  // 0x14 bytes
    AreaEdgeRef a, b;
    float score;  // overlap length minus half the gap
};

// @func 0x006217F8 MatchSeamEdge
// Pairs the seam edge `a` with every edge of `edges` that runs against it, overlaps it
// (both projections longer than a hundredth of a unit), lies beside it on its outer side
// (and the other way round), and has a gap within `maxDistance` that is not closed already.
void MatchSeamEdge(const AreaEdgeRef& a, const spatial::Bvh& edges, float maxDistance, std::vector<SeamMatch>& out) {
    const float maxSq = maxDistance * maxDistance;
    const float minOverlap = small2::GetCurrentContextValue() * 0.01f;
    const float minOverlapSq = minOverlap * minOverlap;
    const float closedSq = r18::SmallTolerance() * r18::SmallTolerance();
    const Vec3& a0 = EdgeStart(a);
    const Vec3& a1 = EdgeEnd(a);
    const Vec3 middle{(a0.x + a1.x) * 0.5f, (a0.y + a1.y) * 0.5f, (a0.z + a1.z) * 0.5f};

    spatial::BvhPointCursor cursor;
    cursor.Begin(small::Vec4{middle.x, middle.y, middle.z, maxDistance + std::sqrt(DistSq(a0, a1))}, edges);
    for (; !cursor.done_414; cursor.Advance()) {
        const AreaEdgeRef& b = *static_cast<const AreaEdgeRef*>(cursor.Current()->first_4);
        const Vec3& b0 = EdgeStart(b);
        const Vec3& b1 = EdgeEnd(b);
        // The overlap, seen on each edge: the part of A under B and of B under A.
        const Vec3 onA[2] = {small3::ClosestPointOnSegment({a0, a1}, b1), small3::ClosestPointOnSegment({a0, a1}, b0)};
        const float overlapASq = DistSq(onA[0], onA[1]);
        if (!(minOverlapSq <= overlapASq)) continue;
        const Vec3 onB[2] = {small3::ClosestPointOnSegment({b0, b1}, a1), small3::ClosestPointOnSegment({b0, b1}, a0)};
        const float overlapBSq = DistSq(onB[0], onB[1]);
        if (!(minOverlapSq <= overlapBSq)) continue;
        const float gap0 = DistSq(onA[0], onB[1]);
        const float gap1 = DistSq(onA[1], onB[0]);
        if (!(maxSq >= gap0 || maxSq >= gap1)) continue;
        if (closedSq >= gap0 || closedSq >= gap1) continue;
        const Vec3 dirA = UnitOrZero(Sub(a1, a0));
        const Vec3 dirB = UnitOrZero(Sub(b1, b0));
        if (Dot(dirA, dirB) >= -g_seamOppositeCosine) continue;
        if (!spatial::BothEndsBesideLine(onA, onB, spatial::AreaNormal(*a.area))) continue;
        if (!spatial::BothEndsBesideLine(onB, onA, spatial::AreaNormal(*b.area))) continue;
        const float overlap = std::min(std::sqrt(overlapASq), std::sqrt(overlapBSq));
        const float gap = SegmentDistance(onA[0], onA[1], onB[0], onB[1]);
        out.push_back({a, b, overlap - gap * 0.5f});
    }
}

// @func 0x00622194 MatchSeamEdges
// Every matching pair of an edge of `edgesA` with an edge of `edgesB`.
void MatchSeamEdges(const std::vector<AreaEdgeRef>& edgesA, const std::vector<AreaEdgeRef>& edgesB,
                    float maxDistance, std::vector<SeamMatch>& out) {
    PodArray<spatial::BvhItem> items = EdgeItems(edgesB);
    spatial::Bvh tree;
    tree.Init();
    tree.Build(items);
    out.reserve(std::max<size_t>(out.capacity(), 100));
    for (const AreaEdgeRef& a : edgesA) MatchSeamEdge(a, tree, maxDistance, out);
    tree.Clear();
    items.Release();
}

// What a new area is made with.
struct NewAreaParams {
    uint32_t planLayer, graphIndex, includeBits, traversalClass;
};

// @func 0x0061533C NewPolygonArea
// A fresh dynamic area (allocated flag set, no island) over the polygon `points`; its edges
// have no neighbours. Null for fewer than three points.
Area* NewPolygonArea(const Vec3* points, int32_t count, const NewAreaParams& params) {
    if (count <= 2) return nullptr;
    void* memory = r8::Memory().Allocate(uint32_t(sizeof(Area) + sizeof(Area::Edge) * size_t(count)), small2::g_defaultTag);
    auto* area = static_cast<Area*>(memory);
    const Vec3 centre = r23::PolygonCentroid(points, count);
    const float radius = spatial::MaxDistanceFrom(points, count, centre);
    const int32_t normalVertex = r13::FarthestPointFromLine(points, count);
    InitAreaHeader(*area, centre, radius, uint32_t(count), false, 0x3FFFF, params.planLayer, params.graphIndex,
                   params.includeBits, uint32_t(normalVertex));
    area->flags_28 |= 0x80000000u;
    const uint32_t traversal = params.traversalClass > 15 ? 15 : (params.traversalClass == 0 ? 1 : params.traversalClass);
    area->shape_2C = (area->shape_2C & ~0x00F00000u) | (traversal << 20);
    Area::Edge* edges = area->MutableEdges();
    for (int32_t i = 0; i < count; ++i) {
        edges[i].link_0 = nullptr;
        edges[i].corner_4 = points[i];
        edges[i].pad_10[0] = 0xFFFF0000u;
        edges[i].pad_10[1] = 0;
    }
    return area;
}

// The new areas of a bridge and their outer edges: [0] faces A, [1] side, [2] faces B,
// [3] side.
struct BridgeAreas {
    Area* areas[2] = {};
    int32_t areaCount = 0;
    small3::PolygonEdgeRef edges[4] = {{nullptr, -1}, {nullptr, -1}, {nullptr, -1}, {nullptr, -1}};
};

// @func 0x0061D3D8 BuildBridgeAreas
// Covers the quad q0..q3 with one area, or with the triangles q0 q1 q2 and q2 q3 q0 (linked
// to each other across the diagonal) when the fourth corner is off the plane of the first
// three by more than 1e-4 units.
void BuildBridgeAreas(const Vec3 quad[4], const NewAreaParams& params, BridgeAreas& out) {
    const Vec3 normal = UnitOrZero(Cross(Sub(quad[1], quad[0]), Sub(quad[2], quad[0])));
    const float offPlane = std::fabs(Dot(normal, Sub(quad[3], quad[0])));
    auto edge = [](Area* area, int32_t index) {
        return small3::PolygonEdgeRef{reinterpret_cast<const small3::Polygon*>(area), index};
    };
    if (offPlane > small2::GetCurrentContextValue() * 1.0e-4f) {
        Area* first = NewPolygonArea(quad, 3, params);
        const Vec3 rest[3] = {quad[2], quad[3], quad[0]};
        Area* second = NewPolygonArea(rest, 3, params);
        first->MutableEdges()[2].link_0 = second;
        second->MutableEdges()[2].link_0 = first;
        out.areas[out.areaCount++] = first;
        out.areas[out.areaCount++] = second;
        out.edges[0] = edge(first, 0);
        out.edges[1] = edge(first, 1);
        out.edges[2] = edge(second, 0);
        out.edges[3] = edge(second, 1);
    } else {
        Area* quadArea = NewPolygonArea(quad, 4, params);
        out.areas[out.areaCount++] = quadArea;
        for (int32_t i = 0; i < 4; ++i) out.edges[i] = edge(quadArea, i);
    }
}

Area::Edge& MutableEdge(const AreaEdgeRef& ref) {
    return const_cast<Area*>(ref.area)->MutableEdges()[ref.edge];
}
Area::Edge& MutableEdge(const small3::PolygonEdgeRef& ref) {
    return reinterpret_cast<Area*>(const_cast<small3::Polygon*>(ref.polygon))->MutableEdges()[ref.index];
}

// @func 0x0061D754 BridgeSeamEdges
// Fills the gap between the open seam edges `a` and `b` with new areas of `graph` (a's plan
// layer and inclusion bits, the lower traversal class of both): the bridge's ends become
// seam edges linked to `a` and `b`, its sides are stitched to open neighbours, and the
// graphs of `a` and `b` become neighbours.
bool BridgeSeamEdges(Graph& graph, const AreaEdgeRef& a, const AreaEdgeRef& b) {
    const Vec3 quad[4] = {EdgeEnd(a), EdgeStart(a), EdgeEnd(b), EdgeStart(b)};
    const uint32_t classA = (a.area->shape_2C >> 20) & 0xF;
    const uint32_t classB = (b.area->shape_2C >> 20) & 0xF;
    const NewAreaParams params{a.area->PlanLayer(), graph.index_C, a.area->includeBits_24, std::min(classA, classB)};
    Graph* graphA = LayerGraph(graph, *a.area);
    Graph* graphB = LayerGraph(graph, *b.area);

    BridgeAreas bridge;
    BuildBridgeAreas(quad, params, bridge);
    for (int32_t i = 0; i < bridge.areaCount; ++i) {
        graph.AddDynamicArea(bridge.areas[i]);
        graphB->seamAreas_74.PushBack(bridge.areas[i]);
    }
    if (graphA != graphB) {
        graphA->AddNeighbour(graphB);
        graphB->AddNeighbour(graphA);
    }

    Area::Edge& toA = MutableEdge(bridge.edges[0]);
    Area::Edge& toB = MutableEdge(bridge.edges[2]);
    toA.pad_10[0] = (toA.pad_10[0] & ~kEdgeKindMask) | kSeamEdge;
    MutableEdge(a).link_0 = reinterpret_cast<const Area*>(bridge.edges[0].polygon);
    toB.pad_10[0] = (toB.pad_10[0] & ~kEdgeKindMask) | kSeamEdge;
    MutableEdge(b).link_0 = reinterpret_cast<const Area*>(bridge.edges[2].polygon);
    toA.link_0 = a.area;
    toB.link_0 = b.area;
    r23::StitchOpenEdge(bridge.edges[1]);
    r23::StitchOpenEdge(bridge.edges[3]);
    if (!Settings().lazyEdgeCosts_14)
        for (int32_t i = 0; i < bridge.areaCount; ++i) r23::AssignEdgeCosts(AsPolygon(bridge.areas[i]));
    return true;
}

// @func 0x006225E8 BridgeSeams
// Matches the open seam edges of both sides and bridges the pairs, best score first, while
// both edges are still open.
void BridgeSeams(Graph& graph, const std::vector<AreaEdgeRef>& ownEdges, const std::vector<AreaEdgeRef>& otherEdges,
                 float maxDistance) {
    std::vector<SeamMatch> matches;
    MatchSeamEdges(ownEdges, otherEdges, maxDistance, matches);
    std::stable_sort(matches.begin(), matches.end(),
                     [](const SeamMatch& x, const SeamMatch& y) { return x.score > y.score; });
    for (const SeamMatch& m : matches)
        if (!MutableEdge(m.a).link_0 && !MutableEdge(m.b).link_0) BridgeSeamEdges(graph, m.a, m.b);
}

// ---- holes where three graphs meet ------------------------------------------------------

// Four open edges around a hole.
struct HoleEdges {
    AreaEdgeRef edges[4] = {{nullptr, -1}, {nullptr, -1}, {nullptr, -1}, {nullptr, -1}};
    int32_t count_20 = 0;
};

// From the open edge `from`, turns around its start corner through the linked neighbours to
// the next open edge. Null area when the walk comes back to `from`'s area.
AreaEdgeRef NextOpenEdgeAroundCorner(const AreaEdgeRef& from) {
    small3::PolygonEdgeRef current{reinterpret_cast<const small3::Polygon*>(from.area), from.edge};
    const small3::Polygon* const origin = current.polygon;
    for (;;) {
        const auto* area = reinterpret_cast<const Area*>(current.polygon);
        current.index = current.index > 0 ? current.index - 1 : int32_t(area->EdgeCount()) - 1;
        const small3::PolygonEdgeRef across = small3::OppositeEdge(current);
        if (!across.polygon) return {area, current.index};
        if (across.polygon == origin) return {nullptr, -1};
        current = across;
    }
}

// @func 0x00615ED0 FindJunctionHole
// Walks from the open edge `start` around the hole it borders: the hole qualifies when it
// is closed by exactly four open edges of allocated areas, from exactly three graphs.
bool FindJunctionHole(const AreaEdgeRef& start, HoleEdges& hole) {
    uint32_t graphs[4] = {start.area->GraphIndex()};
    int32_t graphCount = 1;
    const Area::Edge* visited[4] = {&start.area->Edges()[start.edge]};
    int32_t visitedCount = 1;
    hole.edges[hole.count_20++] = start;

    AreaEdgeRef current = start;
    for (int32_t step = 0; step < 3; ++step) {
        current = NextOpenEdgeAroundCorner(current);
        if (!current.area || !current.area->IsAllocated()) return false;
        const Area::Edge* edge = &current.area->Edges()[current.edge];
        if (std::find(visited, visited + visitedCount, edge) != visited + visitedCount) return false;
        const uint32_t g = current.area->GraphIndex();
        if (std::find(graphs, graphs + graphCount, g) == graphs + graphCount) graphs[graphCount++] = g;
        visited[visitedCount++] = edge;
        hole.edges[hole.count_20++] = current;
    }
    current = NextOpenEdgeAroundCorner(current);
    const Area::Edge* closing = current.area ? &current.area->Edges()[current.edge] : nullptr;
    return closing == visited[0] && graphCount == 3;
}

// @func 0x0061C578 FillJunctionHole
// Closes a four-edge hole with two triangles of `graph` (made like the first edge's area):
// each triangle takes two of the hole's edges, they share the diagonal. The graphs around
// the hole become neighbours of each other and record the triangles as seam areas.
void FillJunctionHole(Graph& graph, const HoleEdges& hole) {
    if (hole.count_20 != 4) return;
    Vec3 corners[4];
    Graph* graphs[4] = {};
    int32_t graphCount = 0;
    for (int32_t i = 0; i < 4; ++i) {
        corners[i] = EdgeEnd(hole.edges[i]);
        Graph* g = LayerGraph(graph, *hole.edges[i].area);
        if (g != &graph && std::find(graphs, graphs + graphCount, g) == graphs + graphCount) graphs[graphCount++] = g;
    }
    const Area& model = *hole.edges[0].area;
    const NewAreaParams params{graph.layer_4->field_4, graph.index_C, model.includeBits_24, (model.shape_2C >> 20) & 0xF};
    const Vec3 firstCorners[3] = {corners[0], corners[1], corners[2]};
    const Vec3 secondCorners[3] = {corners[0], corners[2], corners[3]};
    Area* first = NewPolygonArea(firstCorners, 3, params);
    Area* second = NewPolygonArea(secondCorners, 3, params);
    graph.AddDynamicArea(first);
    graph.AddDynamicArea(second);

    for (int32_t i = 0; i < graphCount; ++i) {
        Graph* g = graphs[i];
        g->seamAreas_74.PushBack(first);
        g->seamAreas_74.PushBack(second);
        graph.AddNeighbour(g);
        g->AddNeighbour(&graph);
        for (int32_t k = 0; k < graphCount; ++k)
            if (k != i) {
                g->AddNeighbour(graphs[k]);
                graphs[k]->AddNeighbour(g);
            }
    }

    MutableEdge(hole.edges[0]).link_0 = first;
    MutableEdge(hole.edges[1]).link_0 = first;
    MutableEdge(hole.edges[2]).link_0 = second;
    MutableEdge(hole.edges[3]).link_0 = second;
    Area::Edge* a = first->MutableEdges();
    Area::Edge* b = second->MutableEdges();
    a[0].link_0 = hole.edges[0].area;
    a[1].link_0 = hole.edges[1].area;
    a[2].link_0 = second;
    b[0].link_0 = first;
    b[1].link_0 = hole.edges[2].area;
    b[2].link_0 = hole.edges[3].area;
    if (!Settings().lazyEdgeCosts_14) {
        r23::AssignEdgeCosts(AsPolygon(first));
        r23::AssignEdgeCosts(AsPolygon(second));
    }
}

// Rebuilds the seams between `ownSeams` (areas of the new graph) and `neighbourSeams`
// (areas of the graphs around it); `distance` is the connection distance.
void StitchSeams(Graph& graph, PlanLayerTable& planner, AreaPtrList& ownSeams, AreaPtrList& neighbourSeams, float distance) {
    spatial::SpaceGraphs& layer = *graph.layer_4;
    const uint32_t layerMask = 1u << layer.field_4;

    // Custom links in the seam areas are rebuilt afterwards; islands are recomputed.
    PodArray<r23::LinkType*> types{};
    types.category = small2::g_defaultTag;
    CollectLinkTypesOfLeafAreas(ownSeams, types);
    CollectLinkTypesOfLeafAreas(neighbourSeams, types);
    islands::DestroyTypeLinksOnLayers(planner, types, layerMask);
    spatial::RegionGraph& regions = *layer.regions_14;
    auto dropIslands = [&](const AreaPtrList& areas) {
        ForEachLeafArea(areas, [&](Area& area) {
            if (islands::IslandOf(area) != islands::kNoIsland) islands::RemoveIsland(regions, area, nullptr);
        });
    };
    dropIslands(ownSeams);
    dropIslands(neighbourSeams);
    CollapseLoneSubAreas(ownSeams);
    CollapseLoneSubAreas(neighbourSeams);

    const float tolerance = small2::GetCurrentContextValue() / 10.0f;
    SplitAgainst(ownSeams, neighbourSeams, tolerance, distance);
    SplitAgainst(neighbourSeams, ownSeams, tolerance, distance);
    std::vector<AreaEdgeRef> ownEdges, otherEdges;
    CollectOpenSeamEdges(ownSeams, ownEdges);
    CollectOpenSeamEdges(neighbourSeams, otherEdges);
    BridgeSeams(graph, ownEdges, otherEdges, distance);

    if (Settings().multiNavGraphStreamConnections_39) {
        for (int32_t i = 0; i < graph.dynamicAreas_64.count_68; ++i) {
            auto* area = static_cast<Area*>(graph.dynamicAreas_64.data_64[i]);
            for (uint32_t e = 0; e < area->EdgeCount(); ++e) {
                if (area->Edges()[e].link_0) continue;
                HoleEdges hole;
                if (FindJunctionHole({area, int32_t(e)}, hole)) FillJunctionHole(graph, hole);
            }
        }
    }

    CollapseLoneSubAreas(ownSeams);
    CollapseLoneSubAreas(neighbourSeams);
    auto assignIslands = [&](const AreaPtrList& areas) {
        ForEachLeafArea(areas, [&](Area& area) {
            if (islands::IslandOf(area) == islands::kNoIsland) islands::AssignIslandsFrom(regions, area);
        });
    };
    assignIslands(ownSeams);
    assignIslands(neighbourSeams);
    islands::RegenerateTypeLinks(planner, types, layerMask);
    types.Release();
}

}  // namespace

// @func 0x0066A514 SegmentDistance
// Shortest distance between the segments a0-a1 and b0-b1: the closest points of the two
// lines when both fall inside the segments, otherwise the closest end-to-segment distance.
float SegmentDistance(const small::Vec3& a0, const small::Vec3& a1, const small::Vec3& b0, const small::Vec3& b1) {
    const Vec3 u = Sub(a1, a0), v = Sub(b1, b0), w = Sub(a0, b0);
    const float uu = Dot(u, u), uv = Dot(u, v), vv = Dot(v, v), uw = Dot(u, w), vw = Dot(v, w);
    const float denominator = uu * vv - uv * uv;
    if (denominator > kTinyLength) {
        const float s = (uv * vw - vv * uw) / denominator;
        const float t = (uu * vw - uv * uw) / denominator;
        if (s >= 0.0f && s <= 1.0f && t >= 0.0f && t <= 1.0f)
            return std::sqrt(DistSq(Lerp(a0, u, s), Lerp(b0, v, t)));
    }
    const float best = std::min(std::min(r13::SqDistancePointToSegment(a0, {b0, b1}),
                                         r13::SqDistancePointToSegment(a1, {b0, b1})),
                                std::min(r13::SqDistancePointToSegment(b0, {a0, a1}),
                                         r13::SqDistancePointToSegment(b1, {a0, a1})));
    return std::sqrt(best);
}

// @func 0x00622740 ConnectToNeighbourGraphs
// Joins the graph to the graphs within the planner's connection distance (by default the
// larger of two units and five times the graph's probe height): the border areas of both
// sides near the other side are stitched (see the top of this file), with the obstacles
// over the seams carved out meanwhile. Finally every obstacle over the new graph is carved
// into it (re-carving the layer's other graphs as needed).
void ConnectToNeighbourGraphs(Graph& graph) {
    float distance = Settings().navgraphConnectionDist_28;
    if (!(distance >= 0.0f))
        distance = std::max(small2::GetCurrentContextValue() * 2.0f, graph.header_10->height_14 * 5.0f);
    spatial::SpaceGraphs& layer = *graph.layer_4;
    auto& planner = *static_cast<PlanLayerTable*>(layer.space_0->Module(kPlannerModule));
    const obstacles::ObstacleTable& table = *planner.obstacles_98;

    const small2::Box reach = small2::ExpandBox(distance, graph.bounds_A4);
    HeapArray<const Graph*> nearby{};
    nearby.category = small2::g_defaultTag;
    spatial::CollectGraphsInBox(layer, reach, nearby);
    const std::vector<small2::Box> ownBox{reach};
    std::vector<small2::Box> neighbourBoxes;
    CollectNeighbourBoxes(graph, nearby, distance, neighbourBoxes);

    AreaPtrList ownSeams{}, neighbourSeams{};
    ownSeams.category = neighbourSeams.category = small2::g_defaultTag;
    if (!neighbourBoxes.empty()) CollectBorderAreasNear(graph, neighbourBoxes, ownSeams);
    for (int32_t i = 0; i < nearby.count; ++i)
        if (nearby.data[i] != &graph) CollectBorderAreasNear(*nearby.data[i], ownBox, neighbourSeams);

    std::vector<AreaEdgeRef> seamEdges;
    CollectSeamEdges(ownSeams, seamEdges);
    CollectSeamEdges(neighbourSeams, seamEdges);
    ObstacleList overSeams{};
    overSeams.category = small2::g_defaultTag;
    if (!seamEdges.empty()) {
        spatial::Bvh* tree = NewEdgeTree(seamEdges);
        CollectObstaclesNearEdges(table, layer.field_4, layer.radius_8, *tree, overSeams);
        CarveObstacles(planner, overSeams, layer, true, &graph);
        DeleteEdgeTree(tree);
        if (ownSeams.count != 0 && neighbourSeams.count != 0)
            StitchSeams(graph, planner, ownSeams, neighbourSeams, distance);
    }

    ObstacleList overGraph{};
    overGraph.category = small2::g_defaultTag;
    CollectObstaclesOverGraph(table, graph, overGraph);
    int32_t kept = 0;
    for (int32_t i = 0; i < overGraph.count; ++i)
        if (!Contains(overSeams, overGraph.data[i])) overGraph.data[kept++] = overGraph.data[i];
    overGraph.count = kept;
    CarveObstacles(planner, overGraph, layer, true, &graph);
    CarveObstacles(planner, overSeams, layer, false, nullptr);
    CarveObstacles(planner, overGraph, layer, false, nullptr);

    overGraph.Release();
    overSeams.Release();
    ownSeams.Release();
    neighbourSeams.Release();
    r8::Memory().Free(nearby.data);
}

}  // namespace navpower::area
