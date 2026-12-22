// NavPower connectivity groups ("islands" / regions): every area carries the id of the island it
// belongs to (bits 7..24 of Area::flags_28, 0x3FFFF = not assigned). Each island has a node in
// the plan layer's spatial::RegionGraph that records which other islands it touches through
// custom links (RegionLink: other node, open flag, link type bits); ids of dissolved islands are
// recycled through the graph's pooled id list.
#pragma once

#include <cstdint>
#include <vector>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::r23 {
struct LinkHalf;
struct LinkType;
}

namespace navpower::islands {

using spatial::RegionGraph;
using spatial::RegionNode;

constexpr uint32_t kNoIsland = 0x3FFFF;
inline uint32_t IslandOf(const area::Area& a) { return (a.flags_28 >> 7) & kNoIsland; }
inline void SetIsland(area::Area& a, uint32_t id) { a.flags_28 = (a.flags_28 & ~0x01FFFF80u) | ((id & kNoIsland) << 7); }

// Dissolves the island `area` belongs to: recycles its id, unlinks it from every island it
// touches and marks all areas reachable from `area` through edges within the island as
// unassigned. Those areas are appended to `removed` when given.
void RemoveIsland(RegionGraph& graph, area::Area& area, std::vector<area::Area*>* removed);
// RemoveIsland for every listed area that still belongs to an island.
void RemoveIslands(RegionGraph& graph, const spatial::PodArray<area::Area*>& areas);
// RemoveIsland for every static and dynamic area of `navGraph` (sub-areas instead of owners
// that have them).
void RemoveGraphIslands(RegionGraph& graph, const area::Graph& navGraph);

// Joins the islands at the two ends of a usable custom link (mutual connection, created when
// missing) and adds the link's type bits to the connection. No-op when either end has no
// island or both ends lie in the same island.
void ConnectThroughLink(RegionGraph& graph, const r23::LinkHalf& half);
// A link half became usable: ConnectThroughLink for it and for its partner.
void OnLinkHalfEnabled(RegionGraph& graph, const r23::LinkHalf& half);
// A link half stopped being usable (or its type bits changed): when it joins two islands,
// both have their link connections recomputed.
void OnLinkHalfDisabled(RegionGraph& graph, const r23::LinkHalf& half);
// Keeps the islands and the layer's search cache in step with a half whose usability
// changed to `usable`.
void OnLinkHalfUsableChanged(r23::LinkHalf* half, bool usable);

// Builds a new island from `seed` (which must not belong to one): takes a recycled or fresh id,
// floods every edge-connected area with the same graph, exclusion bits and inclusion bits,
// opens connections to every island touched along the way and joins islands across the
// areas' custom links. Areas behind an edge marked as a deferred boundary (edge flag 0x8000)
// are not flooded but appended to `deferred` when given. False when the ids ran out.
bool BuildIsland(RegionGraph& graph, area::Area& seed, spatial::PodArray<area::Area*>* deferred);
// Gives every static and dynamic area of a newly added graph that has no island one (static
// areas first). False when the island ids ran out.
bool BuildGraphIslands(RegionGraph& graph, const area::Graph& navGraph);
// Builds islands until every listed area belongs to one (areas found behind deferred
// boundaries are given islands of their own).
void AssignIslands(RegionGraph& graph, const spatial::PodArray<area::Area*>& areas);
// Builds the island of `seed`, then islands for every area found behind its deferred
// boundaries (and theirs) that has none yet.
void AssignIslandsFrom(RegionGraph& graph, area::Area& seed);

// Debug dump (DebugPrintf): one line "island -> adjacent islands" per island in use.
void PrintIslandAdjacency(RegionGraph& graph);
// Debug dump: histogram of the sizes of the groups of mutually connected islands (buckets of
// five, the last one open ended up to the largest group).
void PrintIslandGroupHistogram(RegionGraph& graph);

// Recomputes the custom-link connections of `island` by flooding its areas from `area`: every
// usable link into another island adds (or extends) a connection carrying the link's type
// bits; connections no link supports any more are dropped on both sides.
void RefreshIslandLinks(RegionGraph& graph, RegionNode& island, const area::Area& area);

// Islands whose link connections must be recomputed, each with one of its areas.
struct IslandRefresh {
    uint32_t island;
    const area::Area* area;
};
using IslandRefreshList = std::vector<IslandRefresh>;
// Adds `island` (or replaces the area recorded for it).
void QueueIslandRefresh(IslandRefreshList& list, uint32_t island, const area::Area* area);
// RefreshIslandLinks for every queued island.
void RefreshLinkData(RegionGraph& graph, const IslandRefreshList& list);

// Refresh lists per plan layer, collected while several links are destroyed.
// PS3: a 32-slot table of lazily allocated key/value lists.
struct PendingIslandRefresh {
    IslandRefreshList layers[32];
};
// RefreshLinkData of each layer that has a region graph and queued islands.
void RefreshPendingLinkData(const area::PlanLayerTable& layers, const PendingIslandRefresh& pending);

// Destroys the link `half` belongs to. When it joined two different islands both need their
// connections recomputed: queued in `pending` when given, otherwise done right away.
void DestroyLinkAndRefreshIslands(r23::LinkHalf* half, PendingIslandRefresh* pending);
// Destroys every link of the listed types that lies in one of the plan layers of `layerMask`
// (bit n = layer n), then refreshes the island connections they touched.
void DestroyTypeLinksOnLayers(const area::PlanLayerTable& layers, const spatial::PodArray<r23::LinkType*>& types,
                              uint32_t layerMask);

// Takes the link type out of the planner: its links on the plan layers it covers are
// destroyed (island connections refreshed) and the type is deleted.
void DestroyLinkType(area::PlanLayerTable& planner, r23::LinkType* type);

// For every listed type, lets the type create its links on each plan layer of `layerMask` it
// covers and has no link on yet, then refreshes the island connections the new links touch.
void RegenerateTypeLinks(const area::PlanLayerTable& layers, const spatial::PodArray<r23::LinkType*>& types,
                         uint32_t layerMask);

}  // namespace navpower::islands
