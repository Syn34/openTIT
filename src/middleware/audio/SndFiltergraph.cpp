// brbRack::s_WalkFiltergraph and the rack processing order.
#include "SndFiltergraph.h"
#include "SndModules.h"

namespace snd::filtergraph {

// Ports on the walk in progress (NOTE: 0x00F8EC50, depth at 0x011DBA00).
static Port* s_walkStack[kMaxSubmixDepth + 1];
static uint32_t s_walkDepth = 0;

// @func 0x0070E574 brbRack::s_WalkFiltergraph
int32_t FeedsInto(Port* from, Port* target, Rack* rack) {
    const uint32_t stage = from->unit_18->Stage();
    s_walkStack[s_walkDepth++] = from;
    if (s_walkDepth == kMaxSubmixDepth)
        mod::BrbLog(0, "brbRack::s_WalkFiltergraph: Reached maximum submix depth (%d) for '%s' stage.",
               kMaxSubmixDepth, rack->stageName_C);

    int32_t found = 0;
    for (Port* out : from->outputs_20) {
        if (!out || out->unit_18->Stage() != stage) continue;
        bool onWalk = false;
        for (uint32_t i = 0; i < s_walkDepth; ++i)
            if (s_walkStack[i] == out) { onWalk = true; break; }
        if (onWalk) {
            mod::BrbLog(0, "brbRack::s_WalkFiltergraph: FEEDBACK LOOP DETECTED! Voice 0x%p from RU '%s' "
                      "feeds back to itself via voice 0x%p from RU '%s'.",
                   out, out->unit_18->name_1C, from, from->unit_18->name_1C);
            continue;
        }
        if (out == target || FeedsInto(out, target, rack)) { found = 1; break; }
    }
    --s_walkDepth;
    return found;
}

// @func 0x0070E748 brbRack::CompareByFeed
int32_t CompareByFeed(SortedListNode* existing, SortedListNode* node, void* rack) {
    return FeedsInto(reinterpret_cast<Port*>(node), reinterpret_cast<Port*>(existing),
                     static_cast<Rack*>(rack)) ? -1 : 1;
}

// @func 0x0070E468 brbRack::BuildProcessingOrder
void BuildProcessingOrder(Rack* rack) {
    rack->order_24 = SortedList{};
    for (RackUnit* unit = rack->units_0; unit; unit = unit->next_4)
        for (uint32_t i = 0; i < unit->portCount_98; ++i)
            if (unit->PortActive(i))
                rack->order_24.Insert(&unit->ports_90[i].node_0, CompareByFeed, rack);
}

}  // namespace snd::filtergraph
