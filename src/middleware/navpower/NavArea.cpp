// NavPower navigation-graph area lookups.
#include "middleware/navpower/NavArea.h"

namespace navpower::area {

int AreaList::IndexOf(const Area* area) const {
    const Area* a = First();
    for (uint32_t i = 0; i < count_0; ++i, a = a->NextSubArea())
        if (a == area) return static_cast<int>(i);
    return -1;
}

// @func 0x00615740 Graph::FindSubAreaOwner
const Area* Graph::FindSubAreaOwner(const Area* subArea) const {
    auto owns = [subArea](const Area* a) { return a->subAreas_4 && a->subAreas_4->IndexOf(subArea) >= 0; };

    const uint8_t* end = reinterpret_cast<const uint8_t*>(staticAreas_14) + header_10->staticAreaBytes_8;
    for (const Area* a = staticAreas_14; reinterpret_cast<const uint8_t*>(a) < end; a = a->NextStatic())
        if (owns(a)) return a;
    for (int i = 0; i < dynamicAreas_64.count_68; ++i) {
        const Area* a = static_cast<const Area*>(dynamicAreas_64.data_64[i]);
        if (owns(a)) return a;
    }
    return nullptr;
}

const Graph* Space::FindGraph(uint32_t layer, uint32_t graphIndex) const {
    if (layer >= 32) return nullptr;  // NOTE: the original reads through a null layer here
    const PlanLayer* planLayer = graphs_BC->table_4->layers_8[layer];
    return planLayer ? planLayer->graphs_20[graphIndex] : nullptr;
}

}  // namespace navpower::area
