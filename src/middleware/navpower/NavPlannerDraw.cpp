// Debug drawing and statistics of a space's planner module: areas, custom links, obstacles
// and probes.
#include <cmath>
#include <algorithm>
#include <string>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavIslands.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavObstacles.h"
#include "middleware/navpower/NavProbe.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound30.h"
#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavStatics.h"

namespace navpower {
namespace {

using area::Area;
using debugdraw::Colour;
using small::Vec3;

// Colours of the area drawing (0x011ACDF8).
constexpr Colour kYellow{1, 1, 0, 1};       // raised base class, normals, the search cache
constexpr Colour kDynamic{1, 0, 0, 1};
constexpr Colour kPlain{0, 1, 0, 1};
constexpr Colour kCustomBorder{0, 0, 1, 1};  // between a custom area and an ordinary one
constexpr Colour kCustom{1, 0, 1, 1};
constexpr Colour kNeighbour{1, 1, 1, 1};
constexpr Colour kSeam{0.6f, 0.6f, 1, 1};    // edges of kind 1
constexpr Colour kPenalised{1, 0.6f, 0.1f, 1};

constexpr uint32_t kHasObstacleList = 0x40000000u;  // Area::flags_28

bool IsCustom(const Area& a) { return (a.ids_30 & 0x80000000u) != 0; }
uint32_t PenaltyClass(const Area& a) { return (a.shape_2C >> 16) & 0xF; }
uint32_t BaseClass(const Area& a) { return (a.shape_2C >> 20) & 0xF; }
uint32_t EdgeKind(const Area::Edge& e) { return (e.pad_10[0] >> 13) & 3; }

// An edge takes the most notable property of the areas on its two sides.
const Colour& EdgeColour(const Area& a, const Area::Edge& edge) {
    const Area* other = edge.link_0;
    if (EdgeKind(edge) == 1) return kSeam;
    if (a.IsDynamic() || (other && other->IsDynamic())) return kDynamic;
    if (PenaltyClass(a) > 1 || (other && PenaltyClass(*other) > 1)) return kPenalised;
    if (BaseClass(a) > 1 || (other && BaseClass(*other) > 1)) return kYellow;
    if (other && IsCustom(a) != IsCustom(*other)) return kCustomBorder;
    return IsCustom(a) ? kCustom : kPlain;
}

// A colour spread over the inclusion bits, so that areas for different agents stand apart.
Colour InclusionColour(uint32_t bits) {
    const auto digit = [bits](int shift) { return (bits >> shift) & 7u; };
    const auto channel = [](uint32_t v) { return static_cast<float>(v) * 0.125f * 0.7f + 0.3f; };
    const uint32_t red = digit(0) ^ digit(15) ^ digit(24) ^ (bits >> 30);
    // NOTE: two of the digits are cut out differently in the original (bits 12..14 stay in
    // place shifted by 8, so green can exceed 1; only bit 27 of the last blue digit counts).
    const uint32_t green = digit(3) ^ ((bits >> 8) & 0x70u) ^ digit(18);
    const uint32_t blue = digit(6) ^ digit(9) ^ digit(21) ^ ((bits >> 25) & 4u);
    return {channel(red), channel(green), channel(blue), 0.8f};
}

Colour FaceColour(const Area& a, bool byInclusion) {
    if (byInclusion && a.includeBits_24 != 0) return InclusionColour(a.includeBits_24);
    Colour c = kPlain;
    if (a.IsDynamic()) c = kDynamic;
    else if (PenaltyClass(a) > 1) c = kPenalised;
    else if (IsCustom(a)) c = kCustom;
    else if (BaseClass(a) > 1) c = kYellow;
    c.a = 0.25f;
    return c;
}

// The table ids of the obstacles that carved a sub-area, comma separated.
std::string ObstacleIds(const Area& a) {
    const area::SubAreaPrefix& carvedBy = *area::SubAreaPrefix::Of(const_cast<Area*>(&a));
    auto* const* obstacles = static_cast<obstacles::Obstacle* const*>(carvedBy.items_0);
    std::string ids;
    for (int32_t i = 0; i < carvedBy.count_4; ++i) {
        if (i) ids += ',';
        ids += std::to_string(obstacles[i]->TableId());
    }
    return ids;
}

// @func 0x00620724 DrawPlannerArea
// Draws one area as the planner's debug flags ask: outline, face, links to its neighbours,
// normal, and the labels of its various numbers.
void DrawPlannerArea(const Space& space, const Area& a) {
    const uint8_t* show = api::System().parts_8->Planner()->flags_24.flags;
    const small3::Mat44& frame = space.toWorld_3C;
    const uint32_t n = a.EdgeCount();
    if (show[0]) {
        for (uint32_t i = 0; i < n; ++i) {
            const Vec3 line[2] = {a.Corner(i), a.Corner((i + 1) % n)};
            debugdraw::DrawLines(frame, line, 2, EdgeColour(a, a.Edges()[i]));
        }
    }
    if (show[1]) {
        const Colour face = FaceColour(a, show[8] != 0);
        for (uint32_t i = 2; i < n; ++i) debugdraw::DrawTriangle(frame, a.Corner(0), a.Corner(i - 1), a.Corner(i), face);
    }
    if (show[3]) {
        const float unit = small2::GetCurrentContextValue();
        const Vec3 normal = spatial::AreaNormal(a);
        const Vec3& c = a.center_10;
        debugdraw::DrawCross(frame, c, unit * 0.05f, kYellow);
        const Vec3 line[2] = {c, {c.x + normal.x * unit, c.y + normal.y * unit, c.z + normal.z * unit}};
        debugdraw::DrawLines(frame, line, 2, kYellow);
    }
    if (show[2]) {
        // From the centre towards each neighbour's, up to the shared edge.
        for (uint32_t i = 0; i < n; ++i) {
            const Area* other = a.Edges()[i].link_0;
            if (!other) continue;
            const Vec3 line[2] = {a.center_10, r30::ClipSegmentAtLinePlane(a.Corner(i), a.Corner((i + 1) % n), a.center_10,
                                                                           other->center_10)};
            debugdraw::DrawLines(frame, line, 2, kNeighbour);
        }
    }

    const Vec3& at = a.center_10;
    if (planner::gDrawIslands) debugdraw::DrawText(frame, at, "%d", spatial::RegionOf(a));
    if (planner::gDrawRefCount) debugdraw::DrawText(frame, at, "%d", a.layer_34 & 0x3FFu);
    if (show[6]) {
        if (a.IsDynamic())
            debugdraw::DrawText(frame, at, "---");
        else
            debugdraw::DrawText(frame, at, "%u", std::max(PenaltyClass(a), BaseClass(a)));
    }
    if (planner::gDrawObstacleLists && (a.flags_28 & kHasObstacleList)) {
        const std::string ids = ObstacleIds(a);
        if (!ids.empty()) debugdraw::DrawText(frame, at, "%s", ids.c_str());
    }
    if (show[7]) debugdraw::DrawText(frame, at, "%x", a.includeBits_24);
    if (planner::gDrawAreaPointers) debugdraw::DrawText(frame, at, "%p", static_cast<const void*>(&a));
}

// Calls `visit` for every area of `graph`, sub-areas standing in for the areas they replace.
template <class Visit>
void ForEachArea(const area::Graph& graph, Visit visit) {
    spatial::GraphAreaCursor cursor{};
    cursor.static_0 = graph.staticAreas_14;
    cursor.staticEnd_4 = graph.StaticAreasEnd();
    cursor.dynamic_C = &graph.dynamicAreas_64;
    const auto owner = [&]() -> const Area* {
        if (cursor.static_0 < cursor.staticEnd_4) return cursor.static_0;
        return cursor.dynamicIndex_10 < cursor.dynamic_C->count_68
                   ? static_cast<const Area*>(cursor.dynamic_C->data_64[cursor.dynamicIndex_10]) : nullptr;
    };
    if (!owner()) return;
    for (cursor.EnterSubAreas(); const Area* a = owner(); cursor.Advance())
        visit(a->subAreas_4 && a->subAreas_4->count_0 != 0 ? *cursor.sub_14 : *a);
}

// @func 0x0062133C DrawGraphAreas
// Every area of `graph`, or those the region `view` does not exclude.
void DrawGraphAreas(const area::Graph& graph, const r13::PlaneRegion& view) {
    if (!view.enabled_0) {
        ForEachArea(graph, [&](const Area& a) { DrawPlannerArea(*graph.space_0, a); });
        return;
    }
    spatial::AreaTreeIterator it;
    for (it.Begin(view.centre_4, view.radius_10, graph); !it.Finished(); it.Advance()) {
        const Area& a = *it.Current();
        if (!view.Excludes(a.center_10, a.radius_1C)) DrawPlannerArea(*graph.space_0, a);
    }
}

// @func 0x00621610 DrawPlanLayer
void DrawPlanLayer(const area::PlanLayer& layer, const r13::PlaneRegion& view) {
    if (planner::gPrintIslandGraph && layer.regions_14) islands::PrintIslandAdjacency(*layer.regions_14);
    if (planner::gPrintIslandStats && layer.regions_14) islands::PrintIslandGroupHistogram(*layer.regions_14);
    const uint8_t* show = api::System().parts_8->Planner()->flags_24.flags;
    if (show[0] || show[1]) {
        for (int32_t i = 0; i < layer.slotCount_1C; ++i)
            if (layer.slots_20[i]) DrawGraphAreas(*layer.slots_20[i], view);
    }
    if (planner::gDrawSearchCache && layer.searchWorkspace_4020) layer.searchWorkspace_4020->DebugDraw(kYellow);
}

bool HasGraphs(const area::PlanLayer* layer) { return layer && layer->graphCount_18 != 0; }

void PrintLayerStats(int index, const area::PlanLayer& layer) {
    int32_t custom = 0, generated = 0;
    for (int32_t i = 0; i < layer.slotCount_1C; ++i)
        if (const area::Graph* graph = layer.slots_20[i])
            ForEachArea(*graph, [&](const Area& a) { ++(IsCustom(a) ? custom : generated); });
    r22::DebugPrintf("Layer %d: autogen areas = %d, custom areas = %d, islands = %d/%d, navgraphs = %d/%d\n", index,
                     generated, custom, layer.regions_14->liveIslands_0, 0x3FFFF, layer.graphCount_18, 0x1000);
}

void PrintPlannerStats(const area::PlanLayerTable& planner) {
    bool idle = planner.livePaths_A4 == 0 && planner.liveObstacles_A8 == 0 && planner.obstaclesCreated_AC == 0 &&
                planner.obstaclesPerFrame_B0 < 0.001f;
    for (const area::PlanLayer* layer : planner.layers_8) idle = idle && !HasGraphs(layer);
    if (idle) return;
    r22::DebugPrintf("\n");
    r22::DebugPrintf("--- Planner Module ---\n");
    for (int i = 0; i < 32; ++i)
        if (HasGraphs(planner.layers_8[i])) PrintLayerStats(i, *planner.layers_8[i]);
    r22::DebugPrintf("num polyline paths allocated = %d\n", planner.livePaths_A4);
    r22::DebugPrintf("num obstacles allocated = %d\n", planner.liveObstacles_A8);
    r22::DebugPrintf("avg obstacles created per frame = %1.2f\n", static_cast<double>(planner.obstaclesPerFrame_B0));
    r22::DebugPrintf("num links allocated = %d\n", planner.linkTypes_88.count);
    r22::DebugPrintf("\n");
}

// Forgets every kept probe.
void ClearProbeHistory(area::PlanLayerTable::PendingRing& ring) {
    while (ring.sentinel_8->prev_4 != ring.sentinel_8) {
        auto* oldest = ring.sentinel_8->prev_4;
        oldest->prev_4->next_8 = oldest->next_8;
        oldest->next_8->prev_4 = oldest->prev_4;
        probe::ProbeTrace* trace = oldest->trace_0;
        ring.pool_0->Give(oldest);
        if (!trace) continue;
        trace->points_0.Release();
        r8::Memory().Free(trace);
    }
    ring.count_C = 0;
}

}  // namespace

namespace area {

// @func 0x006297F4 PlanLayerTable::DebugDraw
void PlanLayerTable::DebugDraw(const r13::PlaneRegion& view) {
    const api::PlannerSettings& settings = *api::System().parts_8->Planner();
    const api::PlannerSettings::Flags& show = settings.flags_24;
    const uint32_t layerMask = static_cast<uint32_t>(show.field_10);
    for (int i = 0; i < 32; ++i)
        if ((layerMask & (1u << i)) && HasGraphs(layers_8[i])) DrawPlanLayer(*layers_8[i], view);

    const bool drawLinks = (show.flags[0] || show.flags[1]) && !settings.field_3A;
    const bool drawRanges = show.flags[9] != 0;
    if (layerMask != 0 && (drawLinks || drawRanges)) {
        for (int32_t i = 0; i < linkTypes_88.count; ++i) {
            const r23::LinkType& type = *linkTypes_88.data[i];
            if (type.IsOutside(view)) continue;
            if (drawLinks) type.DebugDraw(space_4->toWorld_3C, layerMask);
            if (drawRanges) type.DrawRanges(space_4->toWorld_3C, layerMask);
        }
    }
    if (r22::g_printStats) PrintPlannerStats(*this);
    obstacles_98->DebugDraw();

    // The probe history is only kept while it is shown.
    if (show.field_C) {
        for (PendingRing::Node* node = pending_9C->sentinel_8->prev_4; node != pending_9C->sentinel_8; node = node->prev_4)
            probe::DrawProbeTrace(*node->trace_0, *space_4);
    } else {
        ClearProbeHistory(*pending_9C);
    }
}

}  // namespace area
}  // namespace navpower
