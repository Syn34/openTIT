#pragma once
// brbRack filtergraph ordering: a rack's active voice ports are sorted so that every
// port is processed before the ports it feeds (submix order), with loop detection.
#include <cstdint>
#include "SndRound13.h"

namespace snd::filtergraph {
using r13::SortedList;
using r13::SortedListNode;

struct RackUnit;

// A voice port of a rack unit (0x30 bytes); doubles as a SortedList node.
struct Port {
    SortedListNode node_0;
    uint8_t pad_8[0x18 - 0x8];
    RackUnit* unit_18;      // owning rack unit (stage in the top byte of stageKey_10)
    uint8_t pad_1C[0x20 - 0x1C];
    Port* outputs_20[4];    // ports this one mixes into
};

struct RackUnit {
    uint8_t pad_0[4];
    RackUnit* next_4;
    uint8_t pad_8[0x10 - 0x8];
    uint32_t stageKey_10;   // top byte: stage index
    uint8_t pad_14[0x1C - 0x14];
    char name_1C[0x20];
    uint8_t pad_3C[0x90 - 0x3C];
    Port* ports_90;
    uint8_t pad_94[0x98 - 0x94];
    uint32_t portCount_98;
    uint8_t pad_9C[0xA4 - 0x9C];
    uint32_t activePorts_A4[1];  // bitmask, portCount_98 bits
    uint32_t Stage() const { return stageKey_10 >> 24; }
    bool PortActive(uint32_t i) const { return (activePorts_A4[i >> 5] >> (i & 31)) & 1; }
};

struct Rack {
    RackUnit* units_0;
    uint8_t pad_4[0xC - 0x4];
    char stageName_C[0x18];
    SortedList order_24;    // active ports in processing order
};

constexpr uint32_t kMaxSubmixDepth = 10;

// True when `from` reaches `target` through outputs of the same stage. Ports already on
// the current walk are reported as feedback loops and skipped.
int32_t FeedsInto(Port* from, Port* target, Rack* rack);
// SortedList comparator: a port that feeds `existing` sorts before it.
int32_t CompareByFeed(SortedListNode* existing, SortedListNode* node, void* rack);
// Rebuilds the rack's processing order from its units' active ports.
void BuildProcessingOrder(Rack* rack);

}  // namespace snd::filtergraph
