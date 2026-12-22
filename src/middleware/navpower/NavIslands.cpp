// NavPower connectivity groups (islands): dissolving islands when areas change and keeping the
// custom-link connections between islands up to date.
#include "middleware/navpower/NavIslands.h"

#include <algorithm>
#include <cstdio>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavPointLink.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound8.h"

namespace navpower::islands {

using area::Area;
using spatial::RegionLink;

namespace {

void AddLink(RegionNode& node, RegionNode* other) {
    if (node.linkCount_1C == node.linkCapacity_20) {
        const int32_t capacity = node.linkCapacity_20 ? node.linkCapacity_20 * 2 : 1;
        auto* grown = static_cast<RegionLink*>(
            r8::Memory().Allocate(static_cast<uint32_t>(capacity) * sizeof(RegionLink), node.linkCategory_24));
        std::copy(node.links_18, node.links_18 + node.linkCount_1C, grown);
        if (node.links_18) r8::Memory().Free(node.links_18);
        node.links_18 = grown;
        node.linkCapacity_20 = capacity;
    }
    node.links_18[node.linkCount_1C++] = RegionLink{other, 0, {}, 0};
}

void EraseLink(RegionNode& node, int32_t index) {
    std::copy(node.links_18 + index + 1, node.links_18 + node.linkCount_1C, node.links_18 + index);
    --node.linkCount_1C;
}

void ResetNode(RegionNode& node) {
    node.field_C = 0;
    node.flags_10 = 0xFFFF;
    node.inclusion_14 = 0;
}

// Puts `id` on the graph's list of recycled ids (pooled nodes before the sentinel).
void RecycleId(RegionGraph& graph, uint32_t id) {
    auto* node = static_cast<RegionGraph::ListNode*>(graph.pool_4->Take());
    node->value_0 = id;
    node->next_8 = graph.sentinel_C;
    node->prev_4 = graph.sentinel_C->prev_4;
    node->prev_4->next_8 = node;
    graph.sentinel_C->prev_4 = node;
}

}  // namespace

// @func 0x00660290 IslandMap::RemoveIsland
void RemoveIsland(RegionGraph& graph, Area& area, std::vector<Area*>* removed) {
    const uint32_t id = IslandOf(area);
    if (id > spatial::kMaxRegion) {
        async::ReportError("Unexpected error in RemoveIsland()\n");
        return;
    }
    RegionNode* island = graph.NodeFor(id);
    ResetNode(*island);
    RecycleId(graph, id);
    --graph.field_0;  // live island count

    // Drop the connections in both directions.
    while (island->linkCount_1C > 0) {
        RegionNode* other = island->links_18[island->linkCount_1C - 1].node_0;
        for (int32_t i = 0; i < other->linkCount_1C; ++i)
            if (other->links_18[i].node_0 == island) {
                EraseLink(*other, i);
                break;
            }
        --island->linkCount_1C;
    }

    // Flood the island from `area`, unassigning every area reached.
    std::vector<Area*> stack;
    stack.reserve(100);
    auto visit = [&](Area& a) {
        stack.push_back(&a);
        SetIsland(a, kNoIsland);
        if (removed) removed->push_back(&a);
    };
    visit(area);
    while (!stack.empty()) {
        Area* a = stack.back();
        stack.pop_back();
        for (uint32_t i = 0; i < a->EdgeCount(); ++i) {
            auto* next = const_cast<Area*>(a->Edges()[i].link_0);
            if (next && IslandOf(*next) == id) visit(*next);
        }
    }
}

// @func 0x00660814 IslandMap::RemoveIslands
void RemoveIslands(RegionGraph& graph, const spatial::PodArray<Area*>& areas) {
    for (int32_t i = 0; i < areas.count; ++i)
        if (IslandOf(*areas.data[i]) != kNoIsland) RemoveIsland(graph, *areas.data[i], nullptr);
}

// @func 0x006608C0 IslandMap::RemoveGraphIslands
void RemoveGraphIslands(RegionGraph& graph, const area::Graph& navGraph) {
    spatial::GraphAreaCursor cursor{};
    cursor.static_0 = navGraph.staticAreas_14;
    cursor.staticEnd_4 = navGraph.StaticAreasEnd();
    cursor.dynamic_C = &navGraph.dynamicAreas_64;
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
        auto* a = const_cast<Area*>(hasSubAreas ? cursor.sub_14 : owner);
        if (IslandOf(*a) != kNoIsland) RemoveIsland(graph, *a, nullptr);
        cursor.Advance();
    }
}

namespace {

// The connection from `node` to `other`, created on both sides when missing.
RegionLink& Connection(RegionNode& node, RegionNode& other) {
    for (int32_t i = 0; i < node.linkCount_1C; ++i)
        if (node.links_18[i].node_0 == &other) return node.links_18[i];
    AddLink(node, &other);
    AddLink(other, &node);
    return node.links_18[node.linkCount_1C - 1];
}

// Marks the connection between two islands as open in both directions (they share an edge).
void OpenConnection(RegionNode& a, RegionNode& b) {
    Connection(a, b).open_4 = 1;
    Connection(b, a).open_4 = 1;
}

// Hands out an island id: the oldest recycled one, otherwise the next fresh one.
bool TakeIslandId(RegionGraph& graph, uint32_t* id) {
    RegionGraph::ListNode* sentinel = graph.sentinel_C;
    RegionGraph::ListNode* first = sentinel->next_8;
    if (first != sentinel) {
        *id = first->value_0;
        first->prev_4->next_8 = first->next_8;
        first->next_8->prev_4 = first->prev_4;
        graph.pool_4->Give(first);
    } else {
        if (graph.field_10 == int32_t(spatial::kMaxRegion)) {
            async::ReportError("ran out of available islands (limit = %d)\n", spatial::kMaxRegion);
            return false;
        }
        *id = uint32_t(++graph.field_10);
    }
    ++graph.field_0;  // live island count
    return true;
}

uint32_t ExclusionOf(const Area& a) { return a.IsDynamic() ? a.ExcludeBits() : 0u; }

constexpr uint32_t kEdgeDeferredBoundary = 0x8000u;  // Area::Edge::pad_10[0]

}  // namespace

// @func 0x0065FA3C ConnectThroughLink
void ConnectThroughLink(RegionGraph& graph, const r23::LinkHalf& half) {
    if (!half.Usable()) return;
    const uint32_t from = IslandOf(*half.owner_20);
    RegionNode* a = from <= spatial::kMaxRegion ? graph.NodeFor(from) : nullptr;
    const uint32_t to = IslandOf(*half.partner_24->owner_20);
    RegionNode* b = to <= spatial::kMaxRegion ? graph.NodeFor(to) : nullptr;
    if (!a || !b || a == b) return;
    Connection(*a, *b).mask_8 |= half.type_30->typeBits_2C;
}

// @func 0x0066276C OnLinkLinkHalfEnabled
void OnLinkLinkHalfEnabled(RegionGraph& graph, const r23::LinkHalf& half) {
    ConnectThroughLink(graph, half);
    ConnectThroughLink(graph, *half.partner_24);
}

// @func 0x0066302C OnLinkHalfDisabled
void OnLinkHalfDisabled(RegionGraph& graph, const r23::LinkHalf& half) {
    const Area* here = half.owner_20;
    const Area* there = half.partner_24 ? half.partner_24->owner_20 : nullptr;
    const uint32_t hereId = IslandOf(*here);
    const uint32_t thereId = there ? IslandOf(*there) : kNoIsland;
    if (hereId == thereId) return;
    IslandRefreshList list;
    QueueIslandRefresh(list, hereId, here);
    QueueIslandRefresh(list, thereId, there);
    RefreshLinkData(graph, list);
}

// @func 0x0060E7A8 OnLinkHalfUsableChanged
void OnLinkHalfUsableChanged(r23::LinkHalf* half, bool usable) {
    spatial::SpaceGraphs& layer = *half->layer_34;
    r23::LinkListener& listener = *layer.searchWorkspace_4020;
    if (usable) {
        OnLinkLinkHalfEnabled(*layer.regions_14, *half);
        if (api::System().parts_8->Planner()->lazyEdgeCosts_14)
            listener.OnLinkHalfAdded(half);
        else
            listener.InvalidateCache();
        return;
    }
    OnLinkHalfDisabled(*layer.regions_14, *half);
    if (half->registered_38) listener.OnLinkHalfRemoved(half);
}

// @func 0x00660A04 BuildIsland
bool BuildIsland(RegionGraph& graph, Area& seed, spatial::PodArray<Area*>* deferred) {
    uint32_t id = 0;
    if (!TakeIslandId(graph, &id)) return false;
    RegionNode& island = *graph.NodeFor(id);
    island.flags_10 = ExclusionOf(seed);
    island.field_C = 1;
    island.inclusion_14 = seed.includeBits_24;
    const uint32_t graphIndex = seed.GraphIndex();

    // NOTE: the original queues the areas in a pooled ring (100 nodes per chunk).
    std::vector<Area*> queue;
    queue.reserve(100);
    size_t head = 0;
    SetIsland(seed, id);
    queue.push_back(&seed);
    while (head < queue.size()) {
        Area& a = *queue[head++];
        const uint32_t exclusion = ExclusionOf(a);
        uint32_t lastOther = kNoIsland;  // last neighbouring island connected (skips repeats)
        for (uint32_t e = 0; e < a.EdgeCount(); ++e) {
            const Area::Edge& edge = a.Edges()[e];
            auto* next = const_cast<Area*>(edge.link_0);
            if (!next) continue;
            const uint32_t other = IslandOf(*next);
            if (other == kNoIsland) {
                if (next->GraphIndex() != graphIndex || ExclusionOf(*next) != exclusion ||
                    next->includeBits_24 != a.includeBits_24)
                    continue;
                if (edge.pad_10[0] & kEdgeDeferredBoundary) {
                    if (deferred) deferred->PushBack(next);
                    continue;
                }
                SetIsland(*next, id);
                queue.push_back(next);
                continue;
            }
            if (other == id || other == lastOther || other > spatial::kMaxRegion) continue;
            OpenConnection(island, *graph.NodeFor(other));
            lastOther = other;
        }
        for (const r23::LinkHalf* link = a.links_8; link; link = link->next_28) {
            const Area* there = link->partner_24 ? link->partner_24->owner_20 : nullptr;
            if (!there || IslandOf(*there) == kNoIsland) continue;
            ConnectThroughLink(graph, *link);
            ConnectThroughLink(graph, *link->partner_24);
        }
    }
    return true;
}

// @func 0x00661534 BuildGraphIslands
bool BuildGraphIslands(RegionGraph& graph, const area::Graph& navGraph) {
    for (const Area* a = navGraph.staticAreas_14; a < navGraph.StaticAreasEnd(); a = a->NextStatic())
        if (IslandOf(*a) == kNoIsland && !BuildIsland(graph, *const_cast<Area*>(a), nullptr)) return false;
    const small2::BoundedPtrList& dynamicAreas = navGraph.dynamicAreas_64;
    for (int32_t i = 0; i < dynamicAreas.count_68; ++i) {
        auto* a = static_cast<Area*>(dynamicAreas.data_64[i]);
        if (IslandOf(*a) == kNoIsland && !BuildIsland(graph, *a, nullptr)) return false;
    }
    return true;
}

// @func 0x0066169C AssignIslands
void AssignIslands(RegionGraph& graph, const spatial::PodArray<Area*>& areas) {
    for (int32_t i = 0; i < areas.count; ++i)
        if (IslandOf(*areas.data[i]) == kNoIsland) AssignIslandsFrom(graph, *areas.data[i]);
}

// @func 0x00661428 AssignIslandsFrom
void AssignIslandsFrom(RegionGraph& graph, Area& seed) {
    auto pending = spatial::PodArray<Area*>{};
    pending.category = 2;
    pending.PushBack(&seed);
    while (pending.count > 0) {
        Area* a = pending.data[--pending.count];
        if (IslandOf(*a) == kNoIsland) BuildIsland(graph, *a, &pending);
    }
    pending.Release();
}

// @func 0x0066185C RefreshIslandLinks
void RefreshIslandLinks(RegionGraph& graph, RegionNode& island, const Area& start) {
    for (int32_t i = 0; i < island.linkCount_1C; ++i) island.links_18[i].mask_8 = 0;
    const uint32_t id = IslandOf(start);

    edgewalk::StampRegistry* registry = nullptr;
    edgewalk::AcquireVisitStamp(&registry);
    const auto stamp = static_cast<uint16_t>(registry->stamp_18);

    std::vector<Area*> stack;
    stack.reserve(2);
    stack.push_back(const_cast<Area*>(&start));
    edgewalk::SetVisitStamp(*stack.back(), stamp);
    while (!stack.empty()) {
        Area* a = stack.back();
        stack.pop_back();

        // Every usable link into another island supports a connection to it.
        for (const r23::LinkHalf* link = a->links_8; link; link = link->next_28) {
            if (!link->Usable() || !link->partner_24 || !link->partner_24->owner_20) continue;
            const auto* there = link->partner_24->owner_20;  // same record
            const uint32_t otherId = IslandOf(*there);
            if (otherId == id || otherId > spatial::kMaxRegion) continue;
            RegionNode* other = graph.NodeFor(otherId);
            RegionLink* connection = std::find_if(island.links_18, island.links_18 + island.linkCount_1C,
                                                  [other](const RegionLink& l) { return l.node_0 == other; });
            if (connection == island.links_18 + island.linkCount_1C) {
                AddLink(island, other);
                AddLink(*other, &island);
                connection = &island.links_18[island.linkCount_1C - 1];
            }
            connection->mask_8 |= link->type_30->typeBits_2C;
        }

        for (uint32_t e = 0; e < a->EdgeCount(); ++e) {
            auto* next = const_cast<Area*>(a->Edges()[e].link_0);
            if (!next || edgewalk::VisitStamp(*next) == stamp || IslandOf(*next) != id) continue;
            stack.push_back(next);
            edgewalk::SetVisitStamp(*next, stamp);
        }
    }

    // Drop connections no link supports any more (on both sides).
    for (int32_t i = 0; i < island.linkCount_1C;) {
        const RegionLink& l = island.links_18[i];
        bool erased = false;
        if (!l.open_4 && l.mask_8 == 0) {
            RegionNode& other = *l.node_0;
            for (int32_t j = 0; j < other.linkCount_1C; ++j) {
                const RegionLink& back = other.links_18[j];
                if (back.node_0 != &island || back.open_4 || back.mask_8 != 0) continue;
                EraseLink(island, i);
                EraseLink(other, j);
                erased = true;
                break;
            }
        }
        if (!erased) ++i;
    }
    registry->stampTaken_1C = 0;
}

void QueueIslandRefresh(IslandRefreshList& list, uint32_t island, const Area* area) {
    for (IslandRefresh& r : list)
        if (r.island == island) {
            r.area = area;
            return;
        }
    list.push_back({island, area});
}

// @func 0x00661EB4 RefreshLinkData
void RefreshLinkData(RegionGraph& graph, const IslandRefreshList& list) {
    for (const IslandRefresh& r : list) {
        if (r.island > spatial::kMaxRegion || !r.area) {
            async::ReportError("Unexpected error in RefreshLinkData(). Please report.\n");
            continue;
        }
        RefreshIslandLinks(graph, *graph.NodeFor(r.island), *r.area);
    }
}

// @func 0x00662DD0 RefreshPendingLinkData
void RefreshPendingLinkData(const area::PlanLayerTable& layers, const PendingIslandRefresh& pending) {
    for (int i = 0; i < 32; ++i) {
        spatial::SpaceGraphs* layer = layers.layers_8[i];
        if (!layer || pending.layers[i].empty() || !layer->regions_14) continue;
        RefreshLinkData(*layer->regions_14, pending.layers[i]);
    }
}

// @func 0x0060EFB8 DestroyLinkAndRefreshIslands
void DestroyLinkAndRefreshIslands(r23::LinkHalf* half, PendingIslandRefresh* pending) {
    spatial::SpaceGraphs* layer = half->layer_34;
    const Area* here = half->owner_20;
    const auto* there = half->partner_24 ? half->partner_24->owner_20 : nullptr;
    const uint32_t hereId = IslandOf(*here);
    const uint32_t thereId = there ? IslandOf(*there) : kNoIsland;
    r23::DestroyLink(*layer, half);
    if (hereId == thereId) return;

    if (pending) {
        IslandRefreshList& list = pending->layers[layer->field_4 & 31];
        QueueIslandRefresh(list, hereId, here);
        QueueIslandRefresh(list, thereId, there);
        return;
    }
    IslandRefreshList list;
    QueueIslandRefresh(list, hereId, here);
    QueueIslandRefresh(list, thereId, there);
    if (layer->regions_14) RefreshLinkData(*layer->regions_14, list);
}

// @func 0x00610EA0 DestroyTypeLinksOnLayers
void DestroyTypeLinksOnLayers(const area::PlanLayerTable& layers, const spatial::PodArray<r23::LinkType*>& types,
                              uint32_t layerMask) {
    PendingIslandRefresh pending;
    for (int32_t t = 0; t < types.count; ++t) {
        spatial::PodArray<r23::LinkHalf*>& links = types.data[t]->links_C;
        for (int32_t i = 0; i < links.count;) {
            r23::LinkHalf* half = links.data[i];
            const uint32_t layerIndex = half->layer_34->field_4;
            if (layerIndex >= 32 || ((1u << layerIndex) & layerMask) == 0) {
                ++i;
                continue;
            }
            DestroyLinkAndRefreshIslands(half, &pending);
            std::copy(links.data + i + 1, links.data + links.count, links.data + i);
            --links.count;
        }
    }
    RefreshPendingLinkData(layers, pending);
}

// @func 0x006126D8 RegenerateTypeLinks
void RegenerateTypeLinks(const area::PlanLayerTable& layers, const spatial::PodArray<r23::LinkType*>& types,
                         uint32_t layerMask) {
    PendingIslandRefresh pending;
    for (int32_t t = 0; t < types.count; ++t) {
        r23::LinkType& type = *types.data[t];
        uint32_t missing = layerMask & type.layers_20;
        if (!missing) continue;
        for (int32_t i = 0; i < type.links_C.count; ++i) missing &= ~(1u << type.links_C.data[i]->layer_34->field_4);
        for (int bit = 0; bit < 32; ++bit) {
            if (!(missing & (1u << bit))) continue;
            spatial::SpaceGraphs* layer = layers.layers_8[bit];
            if (layer) type.GenerateLinks(*layer, &pending.layers[bit]);
        }
    }
    RefreshPendingLinkData(layers, pending);
}

namespace {
// Destroys every link of `type` on a plan layer of `layers` (bit n = layer n).
void DestroyTypeLinks(r23::LinkType& type, uint32_t layers) {
    for (int32_t i = 0; i < type.links_C.count;) {
        r23::LinkHalf* link = type.links_C.data[i];
        if (!((1u << link->layer_34->field_4) & layers)) {
            ++i;
            continue;
        }
        DestroyLinkAndRefreshIslands(link, nullptr);
        for (int32_t k = i; k + 1 < type.links_C.count; ++k) type.links_C.data[k] = type.links_C.data[k + 1];
        --type.links_C.count;
    }
}
}  // namespace

// @func 0x00611034 DestroyLinkType
void DestroyLinkType(area::PlanLayerTable& planner, r23::LinkType* type) {
    auto& types = planner.linkTypes_88;
    for (int32_t i = 0; i < types.count; ++i)
        if (types.data[i] == type) {
            for (int32_t k = i; k + 1 < types.count; ++k) types.data[k] = types.data[k + 1];
            --types.count;
            break;
        }
    DestroyTypeLinks(*type, type->layers_20);
    if (type) {
        type->~LinkType();
        r8::Memory().Free(type);  // NOTE: the original deletes through vtable slot 1
    }
}

}  // namespace navpower::islands

namespace navpower::r23 {

// @func 0x00612158 LinkType::SetLayers
void LinkType::SetLayers(uint32_t mask) {
    const uint32_t kept = layers_20 & mask;
    islands::DestroyTypeLinks(*this, layers_20 & ~kept);
    uint32_t added = mask & ~kept;
    for (int32_t i = 0; i < links_C.count; ++i) added &= ~(1u << links_C.data[i]->layer_34->field_4);
    for (int bit = 0; bit < 32; ++bit)
        if ((added & (1u << bit)) && planner_8->layers_8[bit]) GenerateLinks(*planner_8->layers_8[bit], nullptr);
    layers_20 = mask;
}

namespace {
// Sets or clears `bit` in a half's flags and reports a change of its usability.
void SetHalfFlag(LinkHalf* half, uint32_t bit, bool set) {
    const bool wasUsable = half->Usable();
    half->flags_2C = set ? (half->flags_2C | bit) : (half->flags_2C & ~bit);
    if (half->Usable() != wasUsable) islands::OnLinkHalfUsableChanged(half, half->Usable());
}
}  // namespace

// @func 0x006106FC LinkType::Enable
void LinkType::Enable(bool enable) {
    enabled_58 = enable;
    for (int32_t i = 0; i < links_C.count; ++i) {
        LinkHalf* half = links_C.data[i];
        LinkHalf* partner = half->partner_24;
        // Both flags change first, then each half reports its own change.
        const bool halfWas = half->Usable(), partnerWas = partner->Usable();
        half->flags_2C = enable ? (half->flags_2C | kLinkHalfEnabled) : (half->flags_2C & ~kLinkHalfEnabled);
        partner->flags_2C = enable ? (partner->flags_2C | kLinkHalfEnabled) : (partner->flags_2C & ~kLinkHalfEnabled);
        if (half->Usable() != halfWas) islands::OnLinkHalfUsableChanged(half, enable);
        if (partner->Usable() != partnerWas) islands::OnLinkHalfUsableChanged(partner, enable);
    }
}

// @func 0x00612D2C LinkType::SetLinkData
void LinkType::SetLinkData(const replay::LinkData& data) {
    if (data.layerMask != layers_20) SetLayers(data.layerMask);
    if (data.bidirectional != bidirectional_28) {
        bidirectional_28 = data.bidirectional;
        // The reverse direction of each link is its partner half.
        for (int32_t i = 0; i < links_C.count; ++i)
            SetHalfFlag(links_C.data[i]->partner_24, kLinkHalfOneWayBlocked, !data.bidirectional);
    }
    if (data.linkUsageFlags != typeBits_2C) {
        typeBits_2C = data.linkUsageFlags;
        for (int32_t i = 0; i < links_C.count; ++i) {
            LinkHalf* half = links_C.data[i];
            spatial::SpaceGraphs& layer = *half->layer_34;
            islands::OnLinkHalfDisabled(*layer.regions_14, *half);
            layer.searchWorkspace_4020->OnLinkTypeBitsChanged(half, data.linkUsageFlags);
            layer.searchWorkspace_4020->OnLinkTypeBitsChanged(half->partner_24, data.linkUsageFlags);
        }
    }
    StoreLinkData(*this, data);
}

}  // namespace navpower::r23

namespace navpower::islands {

// @func 0x006620C4 PrintIslandAdjacency
void PrintIslandAdjacency(RegionGraph& graph) {
    r22::DebugPrintf("Island Adjacencies\n");
    r22::DebugPrintf("island -> adjacent islands\n");
    for (int32_t id = 0; id <= graph.field_10; ++id) {
        if (uint32_t(id) > spatial::kMaxRegion) continue;
        const RegionNode* node = graph.NodeFor(uint32_t(id));
        if (!node || !node->field_C) continue;
        char line[0x400];
        int length = std::snprintf(line, sizeof line, "%d -> ", int(node->region_8));
        for (int32_t i = 0; i < node->linkCount_1C && length > 0 && length < int(sizeof line); ++i)
            length += std::snprintf(line + length, sizeof line - size_t(length), i ? ",%d" : "%d",
                                    int(node->links_18[i].node_0->region_8));
        r22::DebugPrintf("%s\n", line);
    }
}

// @func 0x0066236C PrintIslandGroupHistogram
void PrintIslandGroupHistogram(RegionGraph& graph) {
    r22::DebugPrintf("Island Group Size Histogram\n");
    r22::DebugPrintf("\n");
    const uint32_t stamp = ++graph.stamp_28;
    int32_t counts[10] = {};
    int32_t largest = 0;
    HeapArray<r23::LinkedNode*> group;
    group.category = 2;
    for (int32_t id = 0; id <= graph.field_10; ++id) {
        if (uint32_t(id) > spatial::kMaxRegion) continue;
        RegionNode* node = graph.NodeFor(uint32_t(id));
        if (!node || !node->field_C || node->stamp_4 == stamp) continue;
        group.count = 0;
        // NOTE: r23::LinkedNode is the flood view of a RegionNode (stamp +4, links +0x18).
        r23::CollectConnected(reinterpret_cast<r23::LinkedNode*>(node), stamp, group);
        largest = std::max(largest, group.count);
        counts[std::min(std::max(group.count / 5, 0), 9)]++;
    }
    r22::DebugPrintf("group size        num groups\n");
    for (int32_t bucket = 0; bucket < 9; ++bucket)
        r22::DebugPrintf("%3d -%3d          %3d\n", bucket * 5, bucket * 5 + 4, counts[bucket]);
    r22::DebugPrintf("%3d -%3d          %3d\n", 45, std::max(largest, 49), counts[9]);
    if (group.data) r8::Memory().Free(group.data);
}

}  // namespace navpower::islands
