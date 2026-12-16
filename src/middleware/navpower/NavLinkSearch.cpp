// Custom link queries over the links that start in an area (area +8 chain).
#include <cfloat>
#include <algorithm>
#include <cmath>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::r23 {

namespace {

float Distance(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// The links whose entry lies in `area` (the area record doubles as the chain owner).
const LinkHalf* FirstLink(const area::Area* area) {
    return reinterpret_cast<const LinkHalf*>(reinterpret_cast<const small3::ChainOwner*>(area)->head_8);
}

// A usable link out of the area that lands in `target` and whose type the filter allows.
bool LeadsTo(const LinkHalf& link, const area::Area* target, const LinkSearchFilter& filter) {
    if (!link.Usable()) return false;
    const LinkHalf* far = link.partner_24;
    if (!far || reinterpret_cast<const void*>(far->owner_20) != target) return false;
    return (link.type_30->typeBits_2C & filter.linkTypes_C) != 0;
}

}  // namespace

// @func 0x006656CC FindCheapestLinkTo
const LinkHalf* FindCheapestLinkTo(const area::Area* area, const area::Area* target, const Vec3& from,
                                   const LinkSearchFilter& filter) {
    // Traversal class of the area: bits 20..23, or the penalty class (bits 16..19) when the
    // filter penalises the area and that class is higher.
    const uint32_t exclusion = area->ExcludeBits();
    const bool penalised = filter.mode_0 == 0 ? (exclusion & filter.exclusion_4) != 0
                                              : (filter.exclusion_4 & ~exclusion) == 0;
    uint32_t traversalClass = (area->shape_2C >> 20) & 0xF;
    const uint32_t penaltyClass = (area->shape_2C >> 16) & 0xF;
    if (penalised && penaltyClass > traversalClass) traversalClass = penaltyClass;

    const LinkHalf* best = nullptr;
    float bestCost = FLT_MAX;
    for (const LinkHalf* link = FirstLink(area); link; link = link->next_28) {
        if (!LeadsTo(*link, target, filter)) continue;
        const Vec3 entry = small3::ClosestPointOnSegment(link->entry_8, from);
        const Vec3 exit = link->type_30->ExitPoint(entry);
        const float cost = Distance(entry, from) * static_cast<float>(traversalClass) +
                           (Distance(exit, entry) + link->type_30->cost_30);
        if (cost < bestCost) {
            bestCost = cost;
            best = link;
        }
    }
    return best;
}

// @func 0x0066593C FindShortcutLink
const LinkHalf* FindShortcutLink(const area::Area* area, const area::Area* target, const Vec3& from,
                                 const Vec3& to, const LinkSearchFilter& filter) {
    const LinkHalf* best = nullptr;
    float bestLength = Distance(to, from);
    for (const LinkHalf* link = FirstLink(area); link; link = link->next_28) {
        if (!LeadsTo(*link, target, filter)) continue;
        const Vec3 entry = small3::ClosestPointOnSegment(link->entry_8, from);
        const Vec3 exit = small3::ClosestPointOnSegment(link->partner_24->entry_8, to);
        const float length = Distance(entry, from) + Distance(to, exit) +
                             Distance(exit, entry) * link->type_30->cost_30;
        if (length < bestLength) {
            bestLength = length;
            best = link;
        }
    }
    return best;
}

namespace {
// Whether the search penalises `area` (filter words 0 and 1 of the cost params).
bool Penalised(const area::Area* area, const small3::SampleOut& params) {
    const uint32_t exclusion = area->ExcludeBits();
    return params.w[0] == 0 ? (exclusion & params.w[1]) != 0 : (params.w[1] & ~exclusion) == 0;
}
uint32_t BaseClass(const area::Area* a) { return (a->shape_2C >> 20) & 0xF; }
uint32_t PenaltyClass(const area::Area* a) { return (a->shape_2C >> 16) & 0xF; }
uint32_t Crowding(const area::Area* a) { return a->layer_34 & 0x3FF; }  // NOTE: name guessed

// 1 + extra fraction, the extra limited to the cap (percent, 0 = none).
float RaiseBy(float value, float extra, int32_t capPercent) {
    if (capPercent != 0) extra = std::min(extra, static_cast<float>(capPercent) / 100.0f);
    return extra * value + value;
}
}  // namespace

// @func 0x00642A7C RunPathSearchJobOnSpu
int32_t RunPathSearchJobOnSpu(PathSearchJob*) {
    // The original asks the NavPower system's job interface for SPURS and its task set,
    // starts the search program on an SPU and waits for it; any failure returns 2.
    return 2;
}

// @func 0x00642F28 AreaStepCost
uint32_t AreaStepCost(const PathCostGraph* graph, const area::Area* from, const area::Area* to,
                      const small3::SampleOut& params, const LinkType* link, bool integerCost) {
    if (link) {
        float cost = Distance(to->center_10, from->center_10) * params.weight * link->cost_30;
        if (params.tag) {
            const float users = link->usage_60 ? static_cast<float>(link->usage_60->users_4) : 0.0f;
            cost = RaiseBy(cost, static_cast<float>(params.centi14) / 100.0f * users * 4.0f, params.centi18);
        }
        return static_cast<uint32_t>(cost) + 1;
    }
    if (integerCost) {
        uint32_t cost = graph->stepCost_14;
        if (params.tag) {
            uint32_t percent = Crowding(to) * static_cast<uint32_t>(params.centi14);
            if (params.centi18 != 0 && percent > static_cast<uint32_t>(params.centi18))
                percent = static_cast<uint32_t>(params.centi18);
            cost = cost * (percent + 100) / 100;
        }
        if (Penalised(from, params) && PenaltyClass(from) > BaseClass(from))
            cost = cost * PenaltyClass(from) / BaseClass(from);
        return cost;
    }
    float cost = Distance(to->center_10, from->center_10);
    if (params.tag) {
        cost = RaiseBy(cost, static_cast<float>(params.centi14) / 100.0f * static_cast<float>(Crowding(to)),
                       params.centi18);
    }
    float traversalClass = static_cast<float>(BaseClass(from) + BaseClass(to)) * 0.5f;
    if (Penalised(from, params)) traversalClass = std::max(traversalClass, static_cast<float>(PenaltyClass(from)));
    return static_cast<uint32_t>(cost * traversalClass * params.weight) + 1;
}

}  // namespace navpower::r23
