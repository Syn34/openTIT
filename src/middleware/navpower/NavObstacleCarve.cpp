// Carving a dynamic obstacle into a plan layer's navigation mesh: the helpers that find what an
// obstacle touches and keep the carved faces' bookkeeping up to date.
#include "middleware/navpower/NavObstacleCarve.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavIslands.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavMemory.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavShapeCarve.h"

namespace navpower::obstacles {

using area::Area;
using small::Vec3;

namespace {

constexpr float kSqrt3 = 1.7320508f;          // box/sphere corner reach per unit radius
constexpr float kRelativeEpsilon = 1.0e-6f;   // scales with the distance from the origin

// Smallest distance the port's NavPower context treats as significant (context value / 10).
float ContextTolerance() { return small2::GetCurrentContextValue() / 10.0f; }

template <typename T>
bool Contains(const spatial::PodArray<T>& list, const T& value) {
    return std::find(list.data, list.data + list.count, value) != list.data + list.count;
}

float Length(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

}  // namespace

// @func 0x0062492C CollectLinkTypes
void CollectLinkTypes(const AreaList& areas, spatial::PodArray<r23::LinkType*>& types) {
    for (int32_t i = 0; i < areas.count; ++i)
        for (const r23::LinkHalf* link = areas.data[i]->links_8; link; link = link->next_28) {
            auto* type = const_cast<r23::LinkType*>(link->type_30);
            if (!Contains(types, type)) types.PushBack(type);
        }
}

// @func 0x00624F64 CollectNeighbourAreas
void CollectNeighbourAreas(const AreaList& areas, AreaList& out) {
    edgewalk::StampRegistry* registry = nullptr;
    edgewalk::AcquireVisitStamp(&registry);
    const auto stamp = static_cast<uint16_t>(registry->stamp_18);
    for (int32_t i = 0; i < areas.count; ++i) edgewalk::SetVisitStamp(*areas.data[i], stamp);
    for (int32_t i = 0; i < areas.count; ++i) {
        const Area& a = *areas.data[i];
        for (uint32_t e = 0; e < a.EdgeCount(); ++e) {
            auto* next = const_cast<Area*>(a.Edges()[e].link_0);
            if (!next || edgewalk::VisitStamp(*next) == stamp || Contains(out, next)) continue;
            out.PushBack(next);
        }
    }
    registry->stampTaken_1C = 0;
}

// @func 0x00625164 ObstacleRegion
void ObstacleRegion(const Obstacle& obstacle, float radius, spatial::PodArray<r30::ClipPlane>& planes,
                    r30::BoundingSphere& bounds) {
    const r30::BoundingSphere shape = obstacle.Bounds();
    bounds.centre = shape.centre;
    bounds.radius = shape.radius + radius * kSqrt3;
    const float epsilon = Length(bounds.centre) * kRelativeEpsilon;
    bounds.radius += std::max(ContextTolerance(), epsilon);

    const r30::ClipPlane* source = nullptr;
    int32_t count = 0;
    obstacle.Planes(&source, &count);
    planes.Reserve(count);
    const float push = radius + epsilon;
    for (int32_t i = 0; i < count; ++i) planes.PushBack({source[i].normal, source[i].offset - push});
}

// @func 0x0061640C Graph::CollectAreasInRegion
void CollectGraphAreasInRegion(const spatial::Graph& graph, const spatial::PodArray<r30::ClipPlane>& planes,
                               const r30::BoundingSphere& bounds, AreaList& out) {
    const small2::Box& box = graph.bounds_A4;
    const small3::Aabb aabb{box.min, box.max};
    if (small3::DistanceToBox(bounds.centre, aabb) > bounds.radius) return;

    // Static areas: walk the kd-tree in the graph's local frame.
    const spatial::AreaTree& tree = graph.tree_18;
    const Vec3 local = small3::TransformPoint(tree.toLocal_C, bounds.centre);
    const float reach = bounds.radius;
    const spatial::AreaTreeNode* stack[256];
    int depth = 0;
    if (tree.root_4) stack[depth++] = tree.root_4;
    while (depth > 0) {
        const spatial::AreaTreeNode* node = stack[--depth];
        if (node->word_0 & 0x80000000u) {
            const Area* area = area::StaticAreaAt(graph.areaBase_8, node->word_0 & 0x7FFFFFFFu);
            if (area && r30::AreaTouchesRegion(*area, planes, bounds)) out.PushBack(const_cast<Area*>(area));
            continue;
        }
        const int axis = static_cast<int>((node->word_0 >> 28) & 7);
        const float p = axis == 0 ? local.x : axis == 1 ? local.y : local.z;
        const auto* second = reinterpret_cast<const spatial::AreaTreeNode*>(
            reinterpret_cast<const uint8_t*>(node) + (node->word_0 & 0x0FFFFFFFu));
        if (p - node->firstMax_4 < reach && depth < 256) stack[depth++] = node + 1;
        if (node->secondMin_8 - p < reach && depth < 256) stack[depth++] = second;
    }

    // Dynamic areas.
    const small2::BoundedPtrList& dynamicAreas = graph.dynamicAreas_64;
    for (int32_t i = 0; i < dynamicAreas.count_68; ++i) {
        auto* area = static_cast<Area*>(dynamicAreas.data_64[i]);
        if (r30::AreaTouchesRegion(*area, planes, bounds)) out.PushBack(area);
    }
}

// @func 0x00625944 CollectAreasUnderObstacle
void CollectAreasUnderObstacle(const Obstacle& obstacle, spatial::SpaceGraphs& layer, const spatial::Graph* skip,
                               AreaList& out) {
    const float radius = layer.radius_8;
    const float grow = radius * kSqrt3 + ContextTolerance();
    small2::Box box = obstacle.BoundingBox();
    box.min = {box.min.x - grow, box.min.y - grow, box.min.z - grow};
    box.max = {box.max.x + grow, box.max.y + grow, box.max.z + grow};

    HeapArray<const spatial::Graph*> graphs{};
    graphs.category = r13::g_wordArrayCategory;
    spatial::CollectGraphsInBox(layer, box, graphs);

    auto planes = spatial::PodArray<r30::ClipPlane>{};
    planes.category = r13::g_wordArrayCategory;
    r30::BoundingSphere bounds{};
    ObstacleRegion(obstacle, radius, planes, bounds);
    for (int32_t i = 0; i < graphs.count; ++i)
        if (graphs.data[i] != skip) CollectGraphAreasInRegion(*graphs.data[i], planes, bounds, out);

    planes.Release();
    r8::Memory().Free(graphs.data);
}

// @func 0x00624BBC UpdateFaceObstacles
void UpdateFaceObstacles(spatial::HalfEdgeMesh& mesh, Obstacle* obstacle, bool adding) {
    for (spatial::OwnedRecord* face = mesh.faces_8; face; face = face->next_0) {
        auto& list = face->obstacles_24;
        if (const area::SubAreaPrefix* source = face->sourceObstacles_20) {
            // Start from the obstacles of the area the face was cut from.
            r8::Memory().Free(list.data);
            list.data = static_cast<Obstacle**>(
                r8::Memory().Allocate(uint32_t(source->count_4) * sizeof(Obstacle*), list.category));
            list.count = list.capacity = source->count_4;
            std::copy_n(static_cast<Obstacle* const*>(source->items_0), source->count_4, list.data);
            face->sourceObstacles_20 = nullptr;
        }
        if (!obstacle) continue;
        if (adding) {
            // Only faces whose corners all lie inside the obstacle are covered by it.
            if (face->CornersInside()) list.PushBack(obstacle);
        } else {
            Obstacle** end = std::remove(list.data, list.data + list.count, obstacle);
            list.count = int32_t(end - list.data);
        }
    }
}

// @func 0x00626244 AssignFaceIslands
void AssignFaceIslands(const spatial::HalfEdgeMesh& mesh, spatial::SpaceGraphs& layer) {
    auto subAreas = AreaList{};
    subAreas.category = r13::g_wordArrayCategory;
    subAreas.Reserve(20);
    for (const spatial::OwnedRecord* face = mesh.faces_8; face; face = face->next_0)
        subAreas.PushBack(face->subArea_1C);
    islands::AssignIslands(*layer.regions_14, subAreas);
    subAreas.Release();
}

bool g_integerEdgeCosts = false;

namespace {

constexpr int32_t kMaxAreaEdges = 0x7F;

int32_t CycleLength(const spatial::TrackingRecord* start) {
    int32_t n = 0;
    const spatial::TrackingRecord* e = start;
    do {
        ++n;
        e = e->prev_14;
    } while (e != start);
    return n;
}

// Splits `face` between its first half-edge and the one half way round; the new face or null.
spatial::OwnedRecord* SplitInHalf(spatial::HalfEdgeMesh& mesh, spatial::OwnedRecord* face) {
    auto* from = static_cast<spatial::TrackingRecord*>(face->owner_8);
    const int32_t count = CycleLength(from);
    if (count <= kMaxAreaEdges) return nullptr;
    spatial::TrackingRecord* to = from;
    for (int32_t i = 0; i < count / 2; ++i) {
        to = to->prev_14;
        if (to == from) return nullptr;
    }
    spatial::TrackingRecord* outA = nullptr;
    spatial::TrackingRecord* outB = nullptr;
    return r23::SplitFace(mesh, from, to, &outA, &outB);
}

// Integer cost of stepping between two areas (as r23::AssignEdgeCosts).
uint32_t StepCost(const Area& a, const Area& b) {
    const float scale = 1000.0f / small2::GetCurrentContextValue();
    const Vec3 d = {a.center_10.x - b.center_10.x, a.center_10.y - b.center_10.y, a.center_10.z - b.center_10.z};
    const auto classes = static_cast<float>(((a.shape_2C >> 20) & 0xF) + ((b.shape_2C >> 20) & 0xF));
    return static_cast<uint32_t>(static_cast<int64_t>(Length(d) * scale * 0.5f * classes + 1.0f));
}

// Links edge `edge` (lying in `area`) to `other` and edge `back` (lying in `other`) to `area`.
void LinkBothWays(Area::Edge& edge, Area* area, Area::Edge& back, Area* other) {
    edge.link_0 = other;
    back.link_0 = area;
    if (!g_integerEdgeCosts) return;
    edge.pad_10[1] = back.pad_10[1] = StepCost(*area, *other);
}

}  // namespace

// @func 0x0065E04C SplitLargeFaces
void SplitLargeFaces(spatial::HalfEdgeMesh& mesh) {
    auto pending = spatial::PodArray<spatial::OwnedRecord*>{};
    pending.category = r13::g_wordArrayCategory;
    for (spatial::OwnedRecord* face = mesh.faces_8; face; face = face->next_0) {
        if (spatial::OwnedRecord* piece = SplitInHalf(mesh, face)) {
            pending.PushBack(face);
            pending.PushBack(piece);
        }
    }
    while (pending.count > 0) {
        spatial::OwnedRecord* face = pending.data[--pending.count];
        if (spatial::OwnedRecord* piece = SplitInHalf(mesh, face)) {
            pending.PushBack(piece);
            pending.PushBack(face);
        }
    }
    pending.Release();
}

// @func 0x0065D1C4 LinkSubAreaEdges
void LinkSubAreaEdges(spatial::TrackingRecord* edges) {
    for (spatial::TrackingRecord* e = edges; e; e = e->next_0) {
        // Inside the mesh: the sub-area across is the twin's face's.
        spatial::TrackingRecord* twin = e->twin_C;
        if (e->areaEdge_40 && twin->face_10) {
            Area* across = twin->face_10->subArea_1C;
            e->areaEdge_40->link_0 = across;
            if (twin->areaEdge_40)
                LinkBothWays(*e->areaEdge_40, e->face_10->subArea_1C, *twin->areaEdge_40, across);
        }
        // On the mesh boundary: an outside area's edge now leads to the new sub-area.
        if (Area* outside = e->outsideArea_30) {
            Area::Edge& outsideEdge = outside->MutableEdges()[e->id_34];
            Area* inside = twin->face_10->subArea_1C;
            LinkBothWays(outsideEdge, outside, *twin->areaEdge_40, inside);
        }
    }
}

// @func 0x0065E2E4 RebuildCarvedSubAreas
void RebuildCarvedSubAreas(spatial::HalfEdgeMesh& mesh, const AreaList& areas) {
    SplitLargeFaces(mesh);
    auto faces = spatial::PodArray<spatial::OwnedRecord*>{};
    faces.category = r13::g_wordArrayCategory;
    faces.Reserve(16);
    for (int32_t i = 0; i < areas.count; ++i) {
        Area* area = areas.data[i];
        for (spatial::OwnedRecord* face = mesh.faces_8; face; face = face->next_0)
            if (face->sourceArea_C == area) faces.PushBack(face);
        spatial::RebuildSubAreas(*area, faces);
        faces.count = 0;
    }
    LinkSubAreaEdges(mesh.edges_4);
    faces.Release();
}

namespace {

constexpr uint32_t kNoMeshEdge = 0xFFFFu;  // upper half of an area edge's flag word when unused

uint32_t MeshEdgeIndex(const Area::Edge& e) { return e.pad_10[0] >> 16; }
void SetMeshEdgeIndex(Area::Edge& e, uint32_t index) { e.pad_10[0] = (e.pad_10[0] & 0xFFFFu) | (index << 16); }

const small3::Polygon* AsPolygon(const Area* a) { return reinterpret_cast<const small3::Polygon*>(a); }

small::Vec3 PlaneNormal(const Area& a) {
    const small::Vec3& c0 = a.Corner(0);
    const small::Vec3& c1 = a.Corner(1);
    const small::Vec3& cn = a.Corner(a.NormalVertex());
    const small::Vec3 u{c1.x - c0.x, c1.y - c0.y, c1.z - c0.z};
    const small::Vec3 v{cn.x - c0.x, cn.y - c0.y, cn.z - c0.z};
    small::Vec3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
    const float length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    const float inverse = length - 0x1p-63f >= 0.0f ? 1.0f / length : 0.0f;
    return {n.x * inverse, n.y * inverse, n.z * inverse};
}

}  // namespace

// @func 0x0065D404 ImportAreaEdges
void ImportAreaEdges(spatial::HalfEdgeMesh& mesh, Area& area, Area* owner, const small::Vec3& normal,
                     const area::SubAreaPrefix* obstacles, uint16_t stamp,
                     spatial::PodArray<spatial::TrackingRecord*>& meshEdges,
                     spatial::PodArray<Area::Edge*>& areaEdges) {
    const int32_t first = meshEdges.count;
    const uint32_t n = area.EdgeCount();
    for (uint32_t i = 0; i < n; ++i) {
        Area::Edge& areaEdge = area.MutableEdges()[i];
        spatial::TrackingRecord* e = mesh.AddEdge();
        SetMeshEdgeIndex(areaEdge, uint32_t(meshEdges.count));
        meshEdges.PushBack(e);
        areaEdges.PushBack(&areaEdge);

        const uint32_t f = areaEdge.pad_10[0];
        std::memcpy(e->vector_20, &normal, sizeof e->vector_20);
        e->face_1C = owner;
        e->sourceArea_38 = &area;
        e->sourceEdge_2C = &areaEdge;
        e->field_3C = (f >> 13) & 3;  // edge kind
        e->sourceObstacles_44 = obstacles;
        // Low 12 flag bits go to bits 20..31; flag bit 12 to bit 14, flag bit 15 to bit 10.
        uint32_t flags = (e->flags_48 & 0x000FFFFFu) | (f << 20);
        flags = (flags & ~0x4000u) | (((f >> 12) & 1) << 14);
        flags = (flags & ~0x400u) | (((f >> 15) & 1) << 10);
        e->flags_48 = flags & ~0x200u;

        // Pair with the neighbour's half-edge when the neighbour is already in the mesh.
        const Area* next = areaEdge.link_0;
        if (!next || edgewalk::VisitStamp(*next) != stamp) continue;
        const small3::PolygonEdgeRef opposite = small3::OppositeEdge({AsPolygon(&area), int32_t(i)});
        if (!opposite.polygon) continue;
        const auto* other = reinterpret_cast<const Area*>(opposite.polygon);
        const uint32_t index = MeshEdgeIndex(other->Edges()[opposite.index]);
        if (index == kNoMeshEdge) continue;
        spatial::TrackingRecord* twin = meshEdges.data[index];
        twin->twin_C = e;
        e->twin_C = twin;
    }
    // Chain the area's half-edges into one cycle.
    for (uint32_t i = 0; i < n; ++i) {
        spatial::TrackingRecord* a = meshEdges.data[first + int32_t(i)];
        spatial::TrackingRecord* b = meshEdges.data[first + int32_t((i + 1) % n)];
        a->prev_14 = b;
        b->next_18 = a;
    }
    edgewalk::SetVisitStamp(area, stamp);
}

// @func 0x0065E588 StitchOpenBoundaries
void StitchOpenBoundaries(spatial::HalfEdgeMesh& mesh, spatial::PodArray<spatial::TrackingRecord*>& newEdges) {
    using spatial::TrackingRecord;
    for (TrackingRecord* e = mesh.edges_4; e; e = e->next_0) {
        if (e->twin_C) continue;
        // The open chain through `e` ends at `last` (walking back around the vertices).
        TrackingRecord* last = e->next_18;
        while (last->twin_C) last = last->twin_C->next_18;

        TrackingRecord* cur = e;
        TrackingRecord* previous = nullptr;
        for (;;) {
            TrackingRecord* twin = mesh.AddEdge();
            newEdges.PushBack(twin);
            twin->twin_C = cur;
            cur->twin_C = twin;
            twin->head_8 = cur->prev_14->head_8;
            twin->prev_14 = previous;
            if (previous) previous->next_18 = twin;
            twin->field_3C = cur->field_3C;
            twin->face_1C = nullptr;
            // Faceless boundary edge: keeps the source's bit 10, no region bits.
            uint32_t flags = (twin->flags_48 & ~0x400u) | (cur->flags_48 & 0x400u);
            twin->flags_48 = ((flags & 0x000FFFFFu) | 0x800u) & ~0x200u;
            if (const Area* outside = cur->sourceEdge_2C->link_0) {
                const small3::PolygonEdgeRef back = small3::FindEdgeTo(AsPolygon(outside), AsPolygon(cur->sourceArea_38));
                twin->outsideArea_30 = const_cast<Area*>(reinterpret_cast<const Area*>(back.polygon));
                twin->id_34 = back.index;
            }
            if (cur == last) break;
            cur = cur->prev_14;
            while (cur->twin_C) cur = cur->twin_C->prev_14;
            previous = twin;
        }
        // Close the new cycle.
        TrackingRecord* firstNew = e->twin_C;
        TrackingRecord* lastNew = last->twin_C;
        lastNew->next_18 = firstNew;
        firstNew->prev_14 = lastNew;
    }
}

// @func 0x0065E93C ImportAreasIntoMesh
void ImportAreasIntoMesh(spatial::HalfEdgeMesh& mesh, const AreaList& areas) {
    edgewalk::StampRegistry* stamps = nullptr;
    edgewalk::AcquireVisitStamp(&stamps);
    const auto stamp = static_cast<uint16_t>(stamps->stamp_18);

    spatial::PodArray<spatial::TrackingRecord*> meshEdges;
    meshEdges.category = r13::g_wordArrayCategory;
    meshEdges.Reserve(100);
    spatial::PodArray<Area::Edge*> areaEdges;
    areaEdges.category = r13::g_wordArrayCategory;
    areaEdges.Reserve(20);

    for (int32_t i = 0; i < areas.count; ++i) {
        Area& area = *areas.data[i];
        const small::Vec3 normal = PlaneNormal(area);
        const area::AreaList* subAreas = area.subAreas_4;
        if (!subAreas || subAreas->count_0 == 0) {
            ImportAreaEdges(mesh, area, &area, normal, nullptr, stamp, meshEdges, areaEdges);
            continue;
        }
        // Sub-areas replace their owner; each brings the obstacles that carved it.
        Area* sub = const_cast<Area*>(subAreas->First());
        for (uint32_t s = 0; s < subAreas->count_0; ++s, sub = const_cast<Area*>(sub->NextSubArea())) {
            const area::SubAreaPrefix* obstacles = (sub->flags_28 & 0x40000000u) ? area::SubAreaPrefix::Of(sub) : nullptr;
            ImportAreaEdges(mesh, *sub, &area, normal, obstacles, stamp, meshEdges, areaEdges);
        }
    }
    StitchOpenBoundaries(mesh, meshEdges);

    // One vertex per corner, shared by every half-edge around it; the area edges forget their
    // half-edge index.
    for (int32_t i = 0; i < areaEdges.count; ++i) {
        Area::Edge& areaEdge = *areaEdges.data[i];
        spatial::TrackingRecord* e = meshEdges.data[MeshEdgeIndex(areaEdge)];
        SetMeshEdgeIndex(areaEdge, kNoMeshEdge);
        if (e->head_8) continue;
        spatial::PointNode* vertex = mesh.AddVertex(areaEdge.corner_4, e);
        vertex->flags_18 &= ~0x40000000u;
        spatial::TrackingRecord* x = e;
        do {
            x->head_8 = vertex;
            x = x->twin_C->prev_14;
        } while (x != e);
    }
    // NOTE: the original calls an empty mesh hook here (0x0065B0B0).
    areaEdges.Release();
    meshEdges.Release();
    stamps->stampTaken_1C = 0;
}

// @func 0x00625B58 CollapseLoneSubArea
void CollapseLoneSubArea(Area& area, bool copyCosts) {
    const area::AreaList* list = area.subAreas_4;
    if (!list || list->count_0 != 1) return;
    const Area& sub = *list->First();
    if (((sub.shape_2C >> 16) & 0xF) != 1 || (sub.shape_2C & 0xFFFF) != 0) return;

    auto kind = [](const Area::Edge& e) { return (e.pad_10[0] >> 13) & 3; };
    auto countKind1 = [&](const Area& a) {
        int32_t n = 0;
        for (uint32_t i = 0; i < a.EdgeCount(); ++i) n += kind(a.Edges()[i]) == 1;
        return n;
    };
    const uint32_t subCount = sub.EdgeCount();
    const Area::Edge* subEdges = sub.Edges();
    // A run of split boundary edges in the sub-area stands for the area's single one.
    bool mergeSplitRuns = false;
    if (area.EdgeCount() != subCount) {
        if (countKind1(area) != 1 || countKind1(sub) <= 1 || AsPolygon(&sub)->CountLinkedKind1() != 0) return;
        mergeSplitRuns = true;
    }
    uint32_t cursor = 0;
    if (mergeSplitRuns) {
        // Start at the first edge of a split run (after any run the outline starts with).
        while (cursor < subCount && kind(subEdges[cursor]) == 1) ++cursor;
        while (cursor < subCount && kind(subEdges[cursor]) != 1) ++cursor;
        if (cursor >= subCount) cursor = 0;
    }

    area.center_10 = sub.center_10;
    Area::Edge* edges = area.MutableEdges();
    for (uint32_t i = 0; i < area.EdgeCount(); ++i) {
        const Area::Edge& from = subEdges[cursor];
        if (from.link_0) {
            // The neighbour now borders the area itself.
            const small3::PolygonEdgeRef back = small3::OppositeEdge({AsPolygon(&sub), int32_t(cursor)});
            if (back.polygon) {
                auto* neighbour = const_cast<Area*>(reinterpret_cast<const Area*>(back.polygon));
                neighbour->MutableEdges()[back.index].link_0 = &area;
            }
        }
        Area::Edge& to = edges[i];
        to.link_0 = from.link_0;
        to.corner_4 = from.corner_4;
        uint32_t flags = (to.pad_10[0] & ~0x6000u) | (from.pad_10[0] & 0x6000u);  // edge kind
        flags = (from.pad_10[0] & 0x8000u) ? flags | 0x8000u : flags & ~0x8000u;
        to.pad_10[0] = flags;
        if (copyCosts) to.pad_10[1] = from.pad_10[1];

        cursor = cursor + 1 < subCount ? cursor + 1 : 0;
        if (mergeSplitRuns)
            while (kind(subEdges[cursor]) == 1) cursor = cursor + 1 < subCount ? cursor + 1 : 0;
    }
    area.flags_28 = (area.flags_28 & ~0x01FFFF80u) | (sub.flags_28 & 0x01FFFF80u);  // region
    const uint32_t normalVertex = mergeSplitRuns
                                      ? uint32_t(reinterpret_cast<const r13::AreaPolygon&>(area).FarthestVertexFromLine())
                                      : sub.NormalVertex();
    area.shape_2C = (area.shape_2C & ~0x7F000000u) | ((normalVertex & 0x7F) << 24);
    area::FreeSubAreaList(&area.subAreas_4);
}

namespace {

// Every listed area, or its sub-areas in its place.
void CollectCarvedAreas(const AreaList& areas, AreaList& out) {
    for (int32_t i = 0; i < areas.count; ++i) {
        Area* area = areas.data[i];
        const area::AreaList* subAreas = area->subAreas_4;
        if (!subAreas || subAreas->count_0 == 0) {
            out.PushBack(area);
            continue;
        }
        Area* sub = const_cast<Area*>(subAreas->First());
        for (uint32_t s = 0; s < subAreas->count_0; ++s, sub = const_cast<Area*>(sub->NextSubArea())) out.PushBack(sub);
    }
}

}  // namespace

// @func 0x006263AC CarveObstacleIntoLayer
int32_t CarveObstacleIntoLayer(area::PlanLayerTable& planner, Obstacle& obstacle, spatial::SpaceGraphs& layer,
                               bool removing, const spatial::Graph* skip) {
    const uint32_t layerBit = 1u << layer.field_4;
    AreaList areas;
    areas.category = r13::g_wordArrayCategory;
    areas.Reserve(32);
    CollectAreasUnderObstacle(obstacle, layer, skip, areas);

    auto* mesh = static_cast<spatial::HalfEdgeMesh*>(r8::Memory().Allocate(sizeof(spatial::HalfEdgeMesh), r13::g_wordArrayCategory));
    mesh->Init();
    ImportAreasIntoMesh(*mesh, areas);
    auto freeMesh = [&] {
        mesh->Destroy();
        r8::Memory().Free(mesh);
    };

    int32_t carve;
    if (!removing) {
        carve = spatial::CarveShapeAnywhere(*mesh, obstacle, layer.radius_8);
    } else {
        carve = mesh->CarveRegionAnywhere(obstacle.id_C);
    }
    if (carve != 0) {
        freeMesh();
        areas.Release();
        return carve == 1 || carve == 2 ? 1 : 2;
    }

    // The areas the old carving produced, and the custom links running through them.
    AreaList oldAreas;
    oldAreas.category = r13::g_wordArrayCategory;
    oldAreas.Reserve(32);
    CollectCarvedAreas(areas, oldAreas);
    spatial::PodArray<r23::LinkType*> types;
    types.category = r13::g_wordArrayCategory;
    CollectLinkTypes(oldAreas, types);
    const bool lazyCosts = api::System().parts_8->Planner()->lazyEdgeCosts_14;
    AreaList neighbours;
    neighbours.category = r13::g_wordArrayCategory;
    if (lazyCosts) {
        CollectNeighbourAreas(oldAreas, neighbours);
        CollectLinkTypes(neighbours, types);
    }
    islands::DestroyTypeLinksOnLayers(planner, types, layerBit);
    islands::RemoveIslands(*layer.regions_14, oldAreas);
    if (lazyCosts) layer.searchWorkspace_4020->OnAreasReplaced(oldAreas, neighbours);

    const bool adding = !removing;
    UpdateFaceObstacles(*mesh, &obstacle, adding);
    RebuildCarvedSubAreas(*mesh, areas);
    AssignFaceIslands(*mesh, layer);
    for (int32_t i = 0; i < areas.count; ++i) CollapseLoneSubArea(*areas.data[i], !lazyCosts);
    if (adding)
        obstacle.carvedLayers_40 |= layerBit;
    else
        obstacle.carvedLayers_40 &= ~layerBit;

    if (lazyCosts) {
        AreaList newAreas;
        newAreas.category = r13::g_wordArrayCategory;
        newAreas.Reserve(areas.count * 5);
        CollectCarvedAreas(areas, newAreas);
        layer.searchWorkspace_4020->OnAreasAdded(newAreas);
        newAreas.Release();
    }
    islands::RegenerateTypeLinks(planner, types, layerBit);
    // NOTE: the original then calls an empty layer hook (0x006150D0).
    freeMesh();
    neighbours.Release();
    types.Release();
    oldAreas.Release();
    areas.Release();
    return 0;
}

// @func 0x00626D00 DestroyObstacle
void DestroyObstacle(area::PlanLayerTable& planner, Obstacle* obstacle) {
    if (!obstacle) return;
    if (obstacle->id_C - 1 > 0xFFE) {
        async::ReportError("DestroyObstacle() called with an invalid obstacle pointer.\n");
        return;
    }
    int32_t failure = 0;
    for (uint32_t i = 0; i < 32; ++i) {
        if (!(obstacle->carvedLayers_40 & (1u << i))) continue;
        spatial::SpaceGraphs* layer = planner.layers_8[i];
        if (!layer || layer->graphCount_18 == 0) continue;
        if (const int32_t result = CarveObstacleIntoLayer(planner, *obstacle, *layer, true, nullptr)) failure = result;
    }
    if (failure != 0) return;

    ObstacleTable& table = *planner.obstacles_98;
    if (table.newest_14 == obstacle) table.newest_14 = obstacle->prev_14;
    if (obstacle->prev_14) obstacle->prev_14->next_18 = obstacle->next_18;
    if (obstacle->next_18) obstacle->next_18->prev_14 = obstacle->prev_14;
    table.slots_4.data[obstacle->id_C] = nullptr;
    delete obstacle;  // NOTE: virtual deleting destructor (slot 1) in the original
}

// @func 0x0062A048 DestroyObstacleApi
void DestroyObstacleApi(Obstacle* obstacle) {
    if (!obstacle) return;
    replay::LogDestroyObstacle(obstacle->replayId_10);
    DestroyObstacle(*obstacle->planner_8, obstacle);
}

}  // namespace navpower::obstacles
