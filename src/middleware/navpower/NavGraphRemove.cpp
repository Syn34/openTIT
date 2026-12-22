// NavPower graph removal: RemoveResource for nav graph blocks. Undoes AddNavGraphResource /
// AddNavGraph: the graph's dynamic and seam areas are released (their islands dissolved and
// rebuilt for what remains, their edges unhooked from the neighbours), links of every custom
// link type touching the graph are destroyed, the neighbours forget the graph, the slot and
// the graph index entry are freed and the graph is destroyed.
#include "middleware/navpower/NavGraphLoad.h"

#include <algorithm>
#include <vector>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavIslands.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::area {

namespace {

// Calls `fn` for each area of `owners` as the planner sees it: the sub-areas of an owner
// that has some, otherwise the owner itself.
template <typename Fn>
void ForEachLeafArea(const HeapArray<const Area*>& owners, Fn&& fn) {
    for (int32_t i = 0; i < owners.count; ++i) {
        const Area* owner = owners.data[i];
        const AreaList* subs = owner->subAreas_4;
        if (subs && static_cast<int32_t>(subs->count_0) > 0) {
            const Area* sub = subs->First();
            for (uint32_t s = 0; s < subs->count_0; ++s, sub = sub->NextSubArea()) fn(*const_cast<Area*>(sub));
        } else {
            fn(*const_cast<Area*>(owner));
        }
    }
}

// Appends the type of every custom link half lying in `area` to `types` (once each).
void CollectAreaLinkTypes(const Area& area, spatial::PodArray<r23::LinkType*>& types) {
    for (const r23::LinkHalf* half = area.links_8; half; half = half->next_28) {
        auto* type = const_cast<r23::LinkType*>(half->type_30);
        if (std::find(types.data, types.data + types.count, type) == types.data + types.count) types.PushBack(type);
    }
}

template <typename T>
void EraseAll(HeapArray<T>& array, const T& value) {
    array.count = static_cast<int32_t>(std::remove(array.data, array.data + array.count, value) - array.data);
}

}  // namespace

// @func 0x0061A560 CollectLinkTypes
// Link types of the halves lying in the listed areas (sub-areas where an owner has some).
void CollectLinkTypes(const HeapArray<const Area*>& areas, spatial::PodArray<r23::LinkType*>& types) {
    ForEachLeafArea(areas, [&](const Area& a) { CollectAreaLinkTypes(a, types); });
}

// @func 0x0061B7B8 CollectLinkTypes
// Link types of the halves lying in any area of `graph` (static and dynamic, sub-areas where
// an owner has some).
void CollectLinkTypes(const Graph& graph, spatial::PodArray<r23::LinkType*>& types) {
    spatial::GraphAreaCursor cursor{};
    cursor.static_0 = graph.staticAreas_14;
    cursor.staticEnd_4 = graph.StaticAreasEnd();
    cursor.dynamic_C = &graph.dynamicAreas_64;
    cursor.EnterSubAreas();
    for (;;) {
        const Area* owner = nullptr;
        if (cursor.static_0 < cursor.staticEnd_4)
            owner = cursor.static_0;
        else if (cursor.dynamicIndex_10 < cursor.dynamic_C->count_68)
            owner = static_cast<const Area*>(cursor.dynamic_C->data_64[cursor.dynamicIndex_10]);
        else
            break;
        const bool hasSubAreas = owner->subAreas_4 && owner->subAreas_4->count_0 != 0;
        CollectAreaLinkTypes(hasSubAreas ? *cursor.sub_14 : *owner, types);
        cursor.Advance();
    }
}

// @func 0x0061BB5C DestroyGraphLinks
// Destroys, on plan layer `layerIndex`, every link of a type that has a half in `areas` or
// in `graph` (the island connections they made are refreshed).
void DestroyGraphLinks(const HeapArray<const Area*>& areas, const Graph& graph, int32_t layerIndex) {
    spatial::PodArray<r23::LinkType*> types;
    types.category = 2;
    CollectLinkTypes(areas, types);
    CollectLinkTypes(graph, types);
    const auto& planner = *static_cast<const PlanLayerTable*>(graph.layer_4->space_0->Module(kPlannerModule));
    islands::DestroyTypeLinksOnLayers(planner, types, 1u << layerIndex);
    types.Release();
}

// @func 0x0061A8AC ReleaseDynamicAreas
// Frees the listed dynamic areas of `layer`: the islands they belong to are dissolved, every
// edge joining them to a neighbour is unhooked on both sides, the areas are released, and the
// other areas the dissolved islands held get islands again.
void ReleaseDynamicAreas(spatial::SpaceGraphs& layer, const HeapArray<const Area*>& areas) {
    std::vector<Area*> orphans;
    ForEachLeafArea(areas, [&](Area& a) {
        if (islands::IslandOf(a) != islands::kNoIsland) islands::RemoveIsland(*layer.regions_14, a, &orphans);
    });
    // The areas going away need no island.
    ForEachLeafArea(areas, [&](Area& a) { orphans.erase(std::remove(orphans.begin(), orphans.end(), &a), orphans.end()); });
    ForEachLeafArea(areas, [&](Area& a) {
        Area::Edge* edges = a.MutableEdges();
        for (uint32_t i = 0; i < a.EdgeCount(); ++i) {
            const small3::PolygonEdgeRef mine{reinterpret_cast<const small3::Polygon*>(&a), static_cast<int32_t>(i)};
            const small3::PolygonEdgeRef theirs = small3::OppositeEdge(mine);
            edges[i].link_0 = nullptr;
            if (theirs.polygon) {
                auto* other = reinterpret_cast<Area*>(const_cast<small3::Polygon*>(theirs.polygon));
                other->MutableEdges()[theirs.index].link_0 = nullptr;
            }
        }
    });
    for (int32_t i = 0; i < areas.count; ++i) {
        auto* owner = const_cast<Area*>(areas.data[i]);
        ReleaseArea(owner);
        r8::Memory().Free(owner);
    }

    spatial::PodArray<Area*> remaining;
    remaining.category = 2;
    for (Area* a : orphans) remaining.PushBack(a);
    islands::AssignIslands(*layer.regions_14, remaining);
    remaining.Release();
}

// @func 0x0061BC2C RemoveNavGraph
// Takes `graph` out of `layer` and destroys it.
void RemoveNavGraph(spatial::SpaceGraphs& layer, Graph* graph) {
    if (!graph) return;
    layer.indexFrozen_4048 = true;

    // Stamp the graph's own dynamic and seam areas, then drop them from every neighbour's
    // lists, and the graph from the neighbours' neighbour lists.
    edgewalk::StampRegistry* stamps = nullptr;
    edgewalk::AcquireVisitStamp(&stamps);
    const auto stamp = static_cast<uint16_t>(stamps->stamp_18);
    for (int32_t i = 0; i < graph->dynamicAreas_64.count_68; ++i)
        edgewalk::SetVisitStamp(*static_cast<Area*>(graph->dynamicAreas_64.data_64[i]), stamp);
    for (int32_t i = 0; i < graph->seamAreas_74.count; ++i) edgewalk::SetVisitStamp(*graph->seamAreas_74.data[i], stamp);
    for (int32_t n = 0; n < graph->neighbours_84.count; ++n) {
        Graph* other = graph->neighbours_84.data[n];
        edgewalk::RemoveVisitedAreas(stamp, reinterpret_cast<HeapArray<const Area*>&>(other->dynamicAreas_64));
        edgewalk::RemoveVisitedAreas(stamp, reinterpret_cast<HeapArray<const Area*>&>(other->seamAreas_74));
        EraseAll(other->neighbours_84, graph);
    }
    stamps->stampTaken_1C = 0;

    // Detach the area lists from the graph (the areas are released below).
    HeapArray<const Area*> released;
    released.category = r13::g_wordArrayCategory;
    graph->AppendDynamicAreas(released);
    r8::Memory().Free(graph->dynamicAreas_64.data_64);
    graph->dynamicAreas_64 = {nullptr, 0};
    graph->dynamicCapacity_6C = 0;
    r8::Memory().Free(graph->seamAreas_74.data);
    graph->seamAreas_74.data = nullptr;
    graph->seamAreas_74.count = 0;
    graph->seamAreas_74.capacity = 0;

    // The neighbours' boxes shrink back to their own areas.
    for (int32_t n = 0; n < graph->neighbours_84.count; ++n) {
        Graph& other = *graph->neighbours_84.data[n];
        // NOTE: as in the original, the box restarts from the header's bounds.
        other.bounds_A4 = {other.header_10->boundsMin_24, other.header_10->boundsMax_30};
        for (int32_t i = 0; i < other.dynamicAreas_64.count_68; ++i) {
            const small2::Box b = spatial::AreaBounds(*static_cast<const Area*>(other.dynamicAreas_64.data_64[i]));
            other.bounds_A4.min = {std::min(other.bounds_A4.min.x, b.min.x), std::min(other.bounds_A4.min.y, b.min.y),
                                   std::min(other.bounds_A4.min.z, b.min.z)};
            other.bounds_A4.max = {std::max(other.bounds_A4.max.x, b.max.x), std::max(other.bounds_A4.max.y, b.max.y),
                                   std::max(other.bounds_A4.max.z, b.max.z)};
        }
    }

    DestroyGraphLinks(released, *graph, static_cast<int32_t>(layer.field_4));
    ReleaseDynamicAreas(layer, released);

    // Free the slot (the slot count shrinks to the last used slot).
    if (layer.slots_20[graph->index_C]) {
        --layer.graphCount_18;
        layer.slots_20[graph->index_C] = nullptr;
        int32_t last = layer.slotCount_1C - 1;
        while (last >= 0 && !layer.slots_20[last]) --last;
        layer.slotCount_1C = last + 1;
    }

    // Graph index: an indexed graph leaves an empty leaf (rebuilt after 24 removals), an
    // unindexed one leaves the unindexed list.
    spatial::GraphIndex& index = layer.index_4024;
    if (graph->leaf_BC) {
        if (index.pending_18 > 0x18) {
            index.pending_18 = 0;
            index.unindexed_8.count = 0;
            index.Rebuild();
        } else {
            graph->leaf_BC->first_4 = nullptr;
            graph->leaf_BC = nullptr;
            ++index.pending_18;
        }
    } else {
        EraseAll(index.unindexed_8, graph);
    }

    graph->~Graph();
    r8::Memory().Free(graph);
    if (layer.searchWorkspace_4020) layer.searchWorkspace_4020->InvalidateCache();
    r8::Memory().Free(released.data);
    layer.indexFrozen_4048 = false;
}

// @func 0x0061C2C4 RemoveNavGraphResource
// Removes every graph of a nav graph resource (see AddNavGraphResource) from the planner;
// blocks whose graph is not in this planner are reported.
void RemoveNavGraphResource(PlanLayerTable& planner, uint8_t* resource) {
    const auto* words = reinterpret_cast<const uint32_t*>(resource);
    // NOTE: as in AddNavGraphResource, a non-zero first byte of the order mark means host order.
    uint32_t version = words[1];
    if (resource[0] == 0) small2::ByteSwapWordInPlace(&version);
    if (version != 0x25 && version != 0x26) return;

    // Each graph block is found by the resource address its graph was created from.
    bool missing = false;
    uint8_t* block = resource + 0xC;
    for (int32_t g = 0; g < static_cast<int32_t>(words[2]); ++g) {
        Graph* found = nullptr;
        for (int32_t l = 0; l < 32 && !found; ++l) {
            PlanLayer* layer = planner.layers_8[l];
            if (!layer) continue;
            for (int32_t s = 0; s < layer->slotCount_1C; ++s) {
                Graph* graph = layer->slots_20[s];
                if (graph && graph->areaBase_8 == block) {
                    found = graph;
                    break;
                }
            }
        }
        if (found)
            RemoveNavGraph(*found->layer_4, found);
        else
            missing = true;
        block += reinterpret_cast<const GraphHeader*>(block)->blockBytes_C;
    }
    if (missing) async::ReportError("RemoveResource() called on a resource in a different space\n");
}

// @func 0x00627DF4 NavGraphRemoveHandler
// Remove handler for nav graph blocks (r22::ResourceHandlerTable): `reader` is the
// r23::BlockReader positioned at the block.
bool NavGraphRemoveHandler(void* space, uint32_t key, void* reader) {
    (void)key;
    auto& blocks = *static_cast<r23::BlockReader*>(reader);
    auto& planner = *static_cast<PlanLayerTable*>(static_cast<Space*>(space)->Module(kPlannerModule));
    RemoveNavGraphResource(planner, blocks.cursor_C);
    return true;
}

}  // namespace navpower::area
