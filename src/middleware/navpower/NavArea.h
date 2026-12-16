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

        // PC-native record layout (converted at load time, see ConvertStaticAreas): the header
    // (sizeof(Area)) is followed directly by EdgeCount() Edge records. Sub-areas additionally
    // carry a SubAreaPrefix in front of the header. The PS3 sizes (0x38 header, 0x10 prefix,
    // 0x18 per edge) only matter for the on-disk records (DiskArea / DiskEdge below).
    struct Edge {
        const Area* link_0;      // neighbour across this edge (null: wall)
        small::Vec3 corner_4;    // polygon corner i (start of edge i)
        uint32_t pad_10[2];      // [0]: bits 13..14 edge kind, low 12 bits copied into corridor copies
    };
    static size_t RecordBytes(uint32_t edgeCount) { return sizeof(Area) + edgeCount * sizeof(Edge); }

    const Edge* Edges() const { return reinterpret_cast<const Edge*>(Skip(sizeof(Area))); }
    Edge* MutableEdges() { return const_cast<Edge*>(Edges()); }
    const small::Vec3& Corner(uint32_t i) const { return Edges()[i].corner_4; }
    uint32_t NormalVertex() const { return (shape_2C >> 24) & 0x7F; }
    uint16_t ExcludeBits() const { return static_cast<uint16_t>(shape_2C); }

    const Area* NextStatic() const { return Skip(RecordBytes(EdgeCount())); }
    const Area* NextSubArea() const;  // skips this record's edges and the next prefix

private:
    const Area* Skip(size_t bytes) const {
        return reinterpret_cast<const Area*>(reinterpret_cast<const uint8_t*>(this) + bytes);
    }
};

// Stored in front of every sub-area header: the obstacles that carved it (used when
// flags_28 bit 30 is set). PS3: the 0x10-byte gap before a sub-area.
struct alignas(alignof(Area)) SubAreaPrefix {
    void* items_0;  // obstacles::Obstacle** (heap array)
    int32_t count_4;
    int32_t capacity_8;

    static SubAreaPrefix* Of(Area* subArea) { return reinterpret_cast<SubAreaPrefix*>(subArea) - 1; }
};

inline const Area* Area::NextSubArea() const { return Skip(RecordBytes(EdgeCount()) + sizeof(SubAreaPrefix)); }

// Layout checks: records are packed back to back, so every piece must keep the next aligned,
// and the edge array must start past the last header field (no overlap).
static_assert(sizeof(Area) >= offsetof(Area, layer_34) + sizeof(uint32_t), "edge array overlaps header");
static_assert(sizeof(Area) % alignof(Area::Edge) == 0, "edges must follow the header aligned");
static_assert(sizeof(Area::Edge) % alignof(Area) == 0, "next header must follow the edges aligned");
static_assert(sizeof(SubAreaPrefix) % alignof(Area) == 0, "header must follow the prefix aligned");
static_assert(sizeof(Area::Edge) >= offsetof(Area::Edge, pad_10) + 2 * sizeof(uint32_t), "edge fields overlap");
// small3::Polygon and r13::AreaPolygon are views of the same record.
static_assert(offsetof(small3::Polygon, centre_10) == offsetof(Area, center_10), "Polygon view out of sync");
static_assert(offsetof(small3::Polygon, header_28) == offsetof(Area, flags_28), "Polygon view out of sync");
static_assert(offsetof(small3::Polygon, shape_2C) == offsetof(Area, shape_2C), "Polygon view out of sync");
static_assert(offsetof(small3::Polygon, vertices_38) == sizeof(Area), "Polygon view out of sync");
static_assert(sizeof(small3::Polygon::Vertex) == sizeof(Area::Edge), "Polygon view out of sync");
static_assert(offsetof(small3::Polygon::Vertex, position) == offsetof(Area::Edge, corner_4), "Polygon view out of sync");
static_assert(offsetof(small3::Polygon::Vertex, flags) == offsetof(Area::Edge, pad_10), "Polygon view out of sync");

// Runtime self-check of a record chain: true when every edge array starts at or after the end
// of its header and before the next record (used by ConvertStaticAreas in debug builds).
bool CheckRecordLayout(const Area* first, uint32_t count, bool subAreas);

// ---- on-disk (PS3) records, only read while converting -----------------------------------
struct DiskEdge {
    uint32_t link_0;  // byte offset of the neighbour from the graph's area base (0: none)
    float corner_4[3];
    uint32_t flags_10[2];
};
struct DiskArea {
    uint32_t proxy_0, subAreas_4, field_8, searchParent_C;
    float center_10[3];
    float radius_1C;
    uint32_t pad_20, includeBits_24, flags_28, shape_2C, ids_30, layer_34;
    uint32_t EdgeCount() const { return flags_28 & 0x7F; }
};
static_assert(sizeof(DiskEdge) == 0x18 && sizeof(DiskArea) == 0x38, "PS3 record sizes");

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
    // Records ({SubAreaPrefix, Area, Edge[n]} each) start at kRecordsOffset.
    static constexpr size_t kRecordsOffset = alignof(Area) > sizeof(uint32_t) ? alignof(Area) : sizeof(uint32_t);
    static size_t RecordBytes(uint32_t edgeCount) { return sizeof(SubAreaPrefix) + Area::RecordBytes(edgeCount); }
    const Area* First() const {
        return reinterpret_cast<const Area*>(reinterpret_cast<const uint8_t*>(this) + kRecordsOffset +
                                             sizeof(SubAreaPrefix));
    }
    // Position of `area` in the list, or -1.
    int IndexOf(const Area* area) const;
};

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
    // End of the native static area records (see ConvertStaticAreas).
    const Area* StaticAreasEnd() const;
};

// Load-time conversion: replaces the graph's loaded PS3 static area records (staticAreas_14,
// header_10->staticAreaBytes_8 bytes, already in host byte order) by PC-native records and
// repoints staticAreas_14 at them. Edge link words (offsets from areaBase_8) become pointers.
// The PS3 byte offsets stay valid as area identifiers through StaticAreaAt / StaticAreaOffset
// (area-tree leaves and replay records store them).
void ConvertStaticAreas(Graph& graph);
// The static area recorded at PS3 byte offset `diskOffset` from `areaBase`, or null.
const Area* StaticAreaAt(const uint8_t* areaBase, uint32_t diskOffset);
// PS3 byte offset of a converted static area (inverse of StaticAreaAt); 0xFFFFFFFF if unknown.
uint32_t StaticAreaOffset(const uint8_t* areaBase, const Area* area);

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
