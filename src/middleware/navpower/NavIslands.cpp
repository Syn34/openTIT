// NavPower connectivity groups (islands): dissolving islands when areas change.
#include "middleware/navpower/NavIslands.h"

#include <algorithm>

#include "middleware/navpower/NavAsync.h"

namespace navpower::islands {

using area::Area;

Island* IslandMap::IslandFor(uint32_t id) {
    if (islands_18.size() <= id) islands_18.resize(id + 1, nullptr);
    Island*& slot = islands_18[id];
    if (!slot) {
        slot = new Island{};
        slot->owner_0 = owner_14;
        slot->ownerField_4 = owner_14 ? owner_14->field_28 : 0;
        slot->id_8 = id;
        slot->Reset();
    }
    return slot;
}

// @func 0x00660290 IslandMap::RemoveIsland
void IslandMap::RemoveIsland(Area& area, std::vector<Area*>* removed) {
    const uint32_t id = IslandOf(area);
    if (id > kNoIsland - 1) {
        async::ReportError("Unexpected error in RemoveIsland()\n");
        return;
    }
    Island* island = IslandFor(id);
    island->Reset();
    freeIds_4.push_back(id);
    --liveCount_0;

    // Drop the links in both directions.
    while (!island->links_18.empty()) {
        Island* other = island->links_18.back().other;
        auto& back = other->links_18;
        auto it = std::find_if(back.begin(), back.end(), [island](const IslandLink& l) { return l.other == island; });
        if (it != back.end()) back.erase(it);
        island->links_18.pop_back();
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
void IslandMap::RemoveIslands(const spatial::PodArray<Area*>& areas) {
    for (int32_t i = 0; i < areas.count; ++i)
        if (IslandOf(*areas.data[i]) != kNoIsland) RemoveIsland(*areas.data[i], nullptr);
}

// @func 0x006608C0 IslandMap::RemoveGraphIslands
void IslandMap::RemoveGraphIslands(const area::Graph& graph) {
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
        auto* area = const_cast<Area*>(hasSubAreas ? cursor.sub_14 : owner);
        if (IslandOf(*area) != kNoIsland) RemoveIsland(*area, nullptr);
        cursor.Advance();
    }
}

}  // namespace navpower::islands
