// NavPower navigation-graph areas, as far as the replay recorder needs them.
//
// A space owns plan layers; each plan layer owns navigation graphs; each graph stores its
// static areas back to back in one buffer and keeps a list of dynamically allocated areas.
// An area may carry a list of sub-areas (dynamic areas cut out of it at run time).
// Area records are variable-sized: a fixed header followed by one 24-byte record per edge.
#pragma once

#include <cstddef>
#include <cstdint>

#include "middleware/navpower/NavSmall2.h"

namespace navpower::area {

struct AreaList;

struct Area {
    uint32_t field_0;      // non-zero while the area is live
    AreaList* subAreas_4;  // dynamic areas carved out of this one (may be null)
    uint8_t pad_8[0x28 - 0x8];
    uint32_t flags_28;     // bit 31 allocated, bit 29 dynamic, bits 0..6 edge count
    uint32_t pad_2C;
    uint32_t ids_30;       // bits 16..27: index of the graph in its plan layer
    uint32_t layer_34;     // bits 27..31: plan layer

    bool IsAllocated() const { return flags_28 & 0x80000000u; }
    bool IsDynamic() const { return flags_28 & 0x20000000u; }
    uint32_t EdgeCount() const { return flags_28 & 0x7F; }
    uint32_t GraphIndex() const { return (ids_30 >> 16) & 0xFFF; }
    uint32_t PlanLayer() const { return layer_34 >> 27; }

    // Records follow each other directly: static areas have a 0x38-byte header,
    // sub-areas a 0x48-byte one, each plus 24 bytes per edge.
    static constexpr size_t kEdgeSize = 24;
    const Area* NextStatic() const { return Skip(0x38 + EdgeCount() * kEdgeSize); }
    const Area* NextSubArea() const { return Skip(0x48 + EdgeCount() * kEdgeSize); }

private:
    const Area* Skip(size_t bytes) const {
        return reinterpret_cast<const Area*>(reinterpret_cast<const uint8_t*>(this) + bytes);
    }
};

// Header of a sub-area list; the first record follows the header.
struct AreaList {
    uint32_t count_0;
    uint32_t pad_4[4];
    const Area* First() const { return reinterpret_cast<const Area*>(this + 1); }
    // Position of `area` in the list, or -1.
    int IndexOf(const Area* area) const;
};
static_assert(sizeof(AreaList) == 0x14, "sub-area records start at +0x14");

struct GraphHeader {
    uint32_t pad_0[2];
    uint32_t staticAreaBytes_8;
};

struct Graph {
    uint32_t pad_0[2];
    const uint8_t* areaBase_8;   // static area offsets are relative to this
    uint32_t pad_C;
    const GraphHeader* header_10;
    const Area* staticAreas_14;  // first static area
    uint8_t pad_18[0x64 - 0x18];
    small2::BoundedPtrList dynamicAreas_64;

    // The area (static or dynamic) whose sub-area list contains `subArea`, or null.
    const Area* FindSubAreaOwner(const Area* subArea) const;
};

struct PlanLayer {
    uint8_t pad_0[0x20];
    const Graph* graphs_20[1];  // NOTE: real length unknown
};

struct PlanLayerTable {
    uint32_t pad_0[2];
    const PlanLayer* layers_8[32];
};

struct SpaceGraphs {
    uint32_t pad_0;
    const PlanLayerTable* table_4;
};

struct Space {
    uint32_t pad_0[2];
    uint32_t id_8;
    uint8_t pad_C[0xBC - 0xC];
    const SpaceGraphs* graphs_BC;

    const Graph* FindGraph(uint32_t layer, uint32_t graphIndex) const;
};

// What callers pass around to name an area: the area and the space it lives in.
struct AreaHandle {
    const Area* area;
    const Space* space;
    bool IsLive() const { return area && area->field_0 != 0; }
};

}  // namespace navpower::area
