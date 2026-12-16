// NavPower navigation-graph area lookups.
#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavGraphLoad.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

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

    const Area* end = StaticAreasEnd();
    for (const Area* a = staticAreas_14; a && a < end; a = a->NextStatic())
        if (owns(a)) return a;
    for (int i = 0; i < dynamicAreas_64.count_68; ++i) {
        const Area* a = static_cast<const Area*>(dynamicAreas_64.data_64[i]);
        if (owns(a)) return a;
    }
    return nullptr;
}

namespace {

// Native copy of one graph's static areas plus the PS3-offset index.
struct StaticAreaTable {
    std::vector<uint64_t> storage;            // 8-byte aligned record buffer
    std::vector<std::pair<uint32_t, const Area*>> byOffset;  // sorted by PS3 offset
    const Area* end = nullptr;
};

std::map<const uint8_t*, std::unique_ptr<StaticAreaTable>>& Tables() {
    static std::map<const uint8_t*, std::unique_ptr<StaticAreaTable>> tables;
    return tables;
}

const StaticAreaTable* TableFor(const uint8_t* areaBase) {
    auto it = Tables().find(areaBase);
    return it == Tables().end() ? nullptr : it->second.get();
}

}  // namespace

const Area* Graph::StaticAreasEnd() const {
    const StaticAreaTable* table = TableFor(areaBase_8);
    return table ? table->end : staticAreas_14;  // unconverted graph: no usable static areas
}

void ConvertStaticAreas(Graph& graph) {
    const auto* disk = reinterpret_cast<const uint8_t*>(graph.staticAreas_14);
    const uint32_t diskBytes = graph.header_10->staticAreaBytes_8;
    const uint32_t diskBase = static_cast<uint32_t>(disk - graph.areaBase_8);

    // Pass 1: size the native buffer.
    size_t nativeBytes = 0;
    uint32_t count = 0;
    for (uint32_t off = 0; off < diskBytes; ++count) {
        const auto* d = reinterpret_cast<const DiskArea*>(disk + off);
        nativeBytes += Area::RecordBytes(d->EdgeCount());
        off += sizeof(DiskArea) + d->EdgeCount() * sizeof(DiskEdge);
    }
    auto table = std::make_unique<StaticAreaTable>();
    table->storage.assign((nativeBytes + 7) / 8, 0);
    table->byOffset.reserve(count);

    // Pass 2: copy headers and corners; remember each area's PS3 offset.
    auto* out = reinterpret_cast<uint8_t*>(table->storage.data());
    std::vector<std::pair<Area*, const DiskArea*>> converted;
    converted.reserve(count);
    for (uint32_t off = 0; off < diskBytes;) {
        const auto* d = reinterpret_cast<const DiskArea*>(disk + off);
        auto* a = reinterpret_cast<Area*>(out);
        a->proxy_0 = nullptr;
        a->subAreas_4 = nullptr;
        a->links_8 = nullptr;  // links are attached at run time (disk word is 0)
        a->searchParent_C = nullptr;
        a->center_10 = {d->center_10[0], d->center_10[1], d->center_10[2]};
        a->radius_1C = d->radius_1C;
        a->pad_20 = d->pad_20;
        a->includeBits_24 = d->includeBits_24;
        a->flags_28 = d->flags_28;
        a->shape_2C = d->shape_2C;
        a->ids_30 = d->ids_30;
        a->layer_34 = d->layer_34;
        const auto* de = reinterpret_cast<const DiskEdge*>(d + 1);
        Area::Edge* e = a->MutableEdges();
        for (uint32_t i = 0; i < d->EdgeCount(); ++i) {
            e[i].link_0 = nullptr;
            e[i].corner_4 = {de[i].corner_4[0], de[i].corner_4[1], de[i].corner_4[2]};
            e[i].pad_10[0] = de[i].flags_10[0];
            e[i].pad_10[1] = de[i].flags_10[1];
        }
        table->byOffset.emplace_back(diskBase + off, a);
        converted.emplace_back(a, d);
        out += Area::RecordBytes(d->EdgeCount());
        off += sizeof(DiskArea) + d->EdgeCount() * sizeof(DiskEdge);
    }
    table->end = reinterpret_cast<const Area*>(out);

    // Pass 3: resolve the neighbour links now that every area has a native address.
    auto find = [&](uint32_t diskOffset) -> const Area* {
        auto it = std::lower_bound(table->byOffset.begin(), table->byOffset.end(), diskOffset,
                                   [](const auto& entry, uint32_t o) { return entry.first < o; });
        return it != table->byOffset.end() && it->first == diskOffset ? it->second : nullptr;
    };
    for (auto& [a, d] : converted) {
        const auto* de = reinterpret_cast<const DiskEdge*>(d + 1);
        for (uint32_t i = 0; i < d->EdgeCount(); ++i)
            if (de[i].link_0) a->MutableEdges()[i].link_0 = find(de[i].link_0);
    }
    assert(CheckRecordLayout(reinterpret_cast<const Area*>(table->storage.data()), count, false));

    graph.staticAreas_14 = count ? reinterpret_cast<const Area*>(table->storage.data()) : nullptr;
    Tables()[graph.areaBase_8] = std::move(table);
}

void ReleaseStaticAreas(const uint8_t* areaBase) { Tables().erase(areaBase); }

const Area* StaticAreaAt(const uint8_t* areaBase, uint32_t diskOffset) {
    const StaticAreaTable* table = TableFor(areaBase);
    if (!table) return nullptr;
    auto it = std::lower_bound(table->byOffset.begin(), table->byOffset.end(), diskOffset,
                               [](const auto& entry, uint32_t o) { return entry.first < o; });
    return it != table->byOffset.end() && it->first == diskOffset ? it->second : nullptr;
}

uint32_t StaticAreaOffset(const uint8_t* areaBase, const Area* area) {
    const StaticAreaTable* table = TableFor(areaBase);
    if (!table) return 0xFFFFFFFFu;
    // Records are stored in PS3 order, so native addresses are sorted too.
    auto it = std::lower_bound(table->byOffset.begin(), table->byOffset.end(), area,
                               [](const auto& entry, const Area* a) { return entry.second < a; });
    return it != table->byOffset.end() && it->second == area ? it->first : 0xFFFFFFFFu;
}

bool CheckRecordLayout(const Area* first, uint32_t count, bool subAreas) {
    const Area* a = first;
    for (uint32_t i = 0; i < count; ++i) {
        const auto* headerEnd = reinterpret_cast<const uint8_t*>(&a->layer_34 + 1);
        const auto* edges = reinterpret_cast<const uint8_t*>(a->Edges());
        const auto* edgesEnd = reinterpret_cast<const uint8_t*>(a->Edges() + a->EdgeCount());
        const Area* next = subAreas ? a->NextSubArea() : a->NextStatic();
        if (edges < headerEnd || edgesEnd > reinterpret_cast<const uint8_t*>(next)) return false;
        if (subAreas && reinterpret_cast<const uint8_t*>(SubAreaPrefix::Of(const_cast<Area*>(next))) < edgesEnd)
            return false;
        a = next;
    }
    return true;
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
    a.links_8 = nullptr;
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
        SubAreaPrefix* items = (sub->flags_28 & 0x40000000u) ? SubAreaPrefix::Of(sub) : nullptr;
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
