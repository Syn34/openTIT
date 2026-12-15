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

namespace navpower::area {

// @func 0x00616748 SubAreaIterator::Advance
void SubAreaIterator::Advance() {
    auto subAreasOf = [this](int32_t i) {
        return static_cast<const Area*>(owners_0->data_64[i])->subAreas_4;
    };
    const AreaList* list = subAreasOf(owner_4);
    if (list && list->count_0 != 0) {
        current_8 = current_8->NextSubArea();
        if (++index_10 != count_C) return;
    }
    ++owner_4;
    if (owner_4 < owners_0->count_68) {
        const AreaList* next = subAreasOf(owner_4);
        if (next && static_cast<int32_t>(next->count_0) > 0) {
            current_8 = next->First();
            count_C = next->count_0;
            index_10 = 0;
            return;
        }
    }
    current_8 = nullptr;
    count_C = 0;
    index_10 = 0;
}

}  // namespace navpower::area

namespace navpower::area {

// @func 0x00657E98 InitAreaHeader
void InitAreaHeader(Area& a, const small::Vec3& center, float radius, uint32_t edgeCount,
                    bool flag30, uint32_t flagBits, uint32_t planLayer, uint32_t graphIndex,
                    uint32_t includeBits, uint32_t normalVertex) {
    a.field_0 = 0;
    a.subAreas_4 = nullptr;
    a.field_8 = 0;
    a.center_10 = center;
    a.radius_1C = radius;
    a.pad_20 = 0xFFFFFFFFu;
    a.includeBits_24 = includeBits;
    a.flags_28 = (edgeCount & 0x7F) | ((flagBits << 7) & 0x01FFFF80u);
    // Base and penalty traversal classes start at 1; no exclusion bits.
    a.shape_2C = 0x00110000u | ((normalVertex & 0x7F) << 24);
    a.ids_30 = ((graphIndex & 0xFFF) << 16) | (flag30 ? 0x80000000u : 0u);
    a.layer_34 = planLayer << 27;
}

}  // namespace navpower::area
