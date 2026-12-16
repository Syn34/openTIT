// NavPower navigation-graph areas, as far as the replay recorder needs them.
//
// A space owns plan layers; each plan layer owns navigation graphs; each graph stores its
// static areas back to back in one buffer and keeps a list of dynamically allocated areas.
// An area may carry a list of sub-areas (dynamic areas cut out of it at run time).
// Area records are variable-sized: a fixed header followed by one 24-byte record per edge.
#pragma once

#include <cstddef>
#include <cstdint>

#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"

namespace navpower::area {

struct AreaList;

struct Area {
    struct WeakSlot* proxy_0;  // weak proxy of the area (null until first referenced)
    AreaList* subAreas_4;  // dynamic areas carved out of this one (may be null)
    uint32_t field_8;
    const Area* searchParent_C;  // area a breadth-first search reached this one from
    small::Vec3 center_10;   // bounding sphere of the polygon
    float radius_1C;
    uint32_t pad_20;
    uint32_t includeBits_24;  // 0 = matches every query
    uint32_t flags_28;     // bit 31 allocated, bit 29 dynamic, bits 0..6 edge count
    uint32_t shape_2C;     // bits 24..30: vertex used with 0 and 1 for the plane normal;
                           // low 16 bits: exclusion bits of dynamic areas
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
    // Polygon corner i (edge records start at +0x38, the corner sits 4 bytes in).
    struct Edge {
        uint32_t link_0;
        small::Vec3 corner_4;
        uint32_t pad_10[2];  // NOTE: [0] low 12 bits are copied into corridor area copies
    };
    const Edge* Edges() const { return reinterpret_cast<const Edge*>(Skip(0x38)); }
    Edge* MutableEdges() { return reinterpret_cast<Edge*>(reinterpret_cast<uint8_t*>(this) + 0x38); }
    const small::Vec3& Corner(uint32_t i) const { return Edges()[i].corner_4; }
    uint32_t NormalVertex() const { return (shape_2C >> 24) & 0x7F; }
    uint16_t ExcludeBits() const { return static_cast<uint16_t>(shape_2C); }

    const Area* NextStatic() const { return Skip(0x38 + EdgeCount() * kEdgeSize); }
    const Area* NextSubArea() const { return Skip(0x48 + EdgeCount() * kEdgeSize); }

private:
    const Area* Skip(size_t bytes) const {
        return reinterpret_cast<const Area*>(reinterpret_cast<const uint8_t*>(this) + bytes);
    }
};

// Header of a sub-area list; the first record follows the header.
// Fills a fresh area header: bounding sphere, edge count, flag bits 7..24 of flags_28,
// plan layer, graph index, inclusion bits and the plane-normal vertex; traversal classes 1,
// no sub-areas, no visit stamp. `flag30` sets bit 31 of ids_30.
void InitAreaHeader(Area& a, const small::Vec3& center, float radius, uint32_t edgeCount,
                    bool flag30, uint32_t flagBits, uint32_t planLayer, uint32_t graphIndex,
                    uint32_t includeBits, uint32_t normalVertex);

struct WeakSlot {  // weak proxy: target pointer first (see r23::WeakProxy)
    void* target_0;
};
// Clears the area's weak proxy (holders then see it as gone) and frees its sub-areas.
void ReleaseArea(Area* area);
// Frees the sub-area list in *slot (recursively, with each sub-area's own items) and
// clears the slot.
void FreeSubAreaList(struct AreaList** slot);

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
    uint32_t pad_C[2];
    float height_14;  // NOTE: vertical extent used by ground probes (scaled by 4)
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
    const Space* space_0;  // NOTE: owning space (ground probes)
    uint8_t pad_4[0x10 - 0x4];
    float probeHeight_10;  // agent height of the layer (ground probe reach)
    uint8_t pad_14[0x18 - 0x14];
    uint32_t field_18;  // non-zero once the layer holds graphs (NOTE: exact meaning unknown)
    int32_t graphCount_1C;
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

using navpower::Space;  // NavSpace.h

// What callers pass around to name an area: the area and the space it lives in.
struct AreaHandle {
    const Area* area;
    const Space* space;
    bool IsLive() const { return area && area->proxy_0 != nullptr; }
};

// Walks the sub-areas of every area in a pointer list (e.g. a graph's dynamic areas).
// NOTE: only the owner right after an exhausted one is examined; an owner without
// sub-areas there ends the walk (as in the original).
struct SubAreaIterator {
    const small2::BoundedPtrList* owners_0;
    int32_t owner_4;
    const Area* current_8;   // null once finished
    uint32_t count_C;
    uint32_t index_10;

    // Moves to the next sub-area, crossing into the next owner when this one is done.
    void Advance();
};

}  // namespace navpower::area
