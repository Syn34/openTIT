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
    a.proxy_0 = nullptr;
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

#include "middleware/navpower/NavRound8.h"

namespace navpower::area {

namespace {
// Item buffer kept just in front of a sub-area flagged with bit 30 of flags_28.
// NOTE: in the original it fills the 0x10-byte gap before the sub-area header.
struct SubAreaItems {
    void* items_0;
    int32_t count_4;
    int32_t capacity_8;
};
}  // namespace

// @func 0x00657338 ReleaseArea
void ReleaseArea(Area* area) {
    if (area->proxy_0) area->proxy_0->target_0 = nullptr;
    FreeSubAreaList(&area->subAreas_4);
}

// @func 0x0065CD34 FreeSubAreaList
void FreeSubAreaList(AreaList** slot) {
    AreaList* list = *slot;
    if (!list) return;
    auto* sub = const_cast<Area*>(list->First());
    for (uint32_t i = 0; i < list->count_0; ++i) {
        Area* next = const_cast<Area*>(sub->NextSubArea());
        SubAreaItems* items = (sub->flags_28 & 0x40000000u) ? reinterpret_cast<SubAreaItems*>(sub) - 1 : nullptr;
        ReleaseArea(sub);
        if (items) {
            items->capacity_8 = 0;
            if (items->items_0) r8::Memory().Free(items->items_0);
            items->items_0 = nullptr;
            items->count_4 = 0;
        }
        sub = next;
    }
    r8::Memory().Free(list);
    *slot = nullptr;
}

}  // namespace navpower::area
