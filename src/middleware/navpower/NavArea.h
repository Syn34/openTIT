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
#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavNodePool.h"

namespace navpower::r23 { struct LinkHalf; struct LinkType; }
namespace navpower::obstacles { struct ObstacleTable; }
namespace navpower::probe { struct ProbeTrace; }

namespace navpower::area {

struct AreaList;

struct Area {
    struct WeakSlot* proxy_0;  // weak proxy of the area (null until first referenced)
    AreaList* subAreas_4;  // dynamic areas carved out of this one (may be null)
    r23::LinkHalf* links_8;  // custom link halves lying in this area (chained by next_28)
    const Area* searchParent_C;  // area a breadth-first search reached this one from
    small::Vec3 center_10;   // bounding sphere of the polygon
    float radius_1C;
    uint32_t pad_20;
    uint32_t includeBits_24;  // 0 = matches every query
    uint32_t flags_28;     // bit 31 allocated, bit 29 dynamic, bits 0..6 edge count
    uint32_t shape_2C;     // bits 24..30: vertex used with 0 and 1 for the plane normal;
                           // low 16 bits: exclusion bits of dynamic areas
    uint32_t ids_30;       // bits 16..27: index of the graph in its plan layer
    uint32_t layer_34;     // bits 27..31: plan layer; low 10 bits: agents whose path uses the area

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

    // An agent's path starts / stops using the area (path sharing penalty; wrapping counter).
    // @func 0x006570B8 Area::AddPathUser
    void AddPathUser() { layer_34 = (layer_34 & ~0x3FFu) | ((layer_34 + 1) & 0x3FFu); }
    // @func 0x00657E7C Area::RemovePathUser
    void RemovePathUser() { layer_34 = (layer_34 & ~0x3FFu) | ((layer_34 + 0x3FF) & 0x3FFu); }

    const Area* NextStatic() const { return Skip(RecordBytes(EdgeCount())); }
    const Area* NextSubArea() const;  // skips this record's edges and the next prefix

    // Whether a query with these bits may use the area. Mode 0 rejects a dynamic area carrying
    // any of the exclusion bits, other modes one lacking none of them; an area with inclusion
    // bits must share one with the query.
    bool PassesFilter(int32_t mode, uint32_t exclusion, uint32_t inclusion) const {
        if (IsDynamic()) {
            const uint32_t bits = ExcludeBits();
            if (mode == 0 ? (exclusion & bits) != 0 : (exclusion & ~bits) == 0) return false;
        }
        return includeBits_24 == 0 || (inclusion & includeBits_24) != 0;
    }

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

// Header of a loaded graph resource (host byte order after AddNavGraphResource); the static
// area records start right after it (+0x13C), the area tree right after them.
struct GraphHeader {
    uint32_t version_0;       // <= 0x25: old region numbering (no region = 0x1FFFF)
    uint32_t planLayer_4;     // plan layer the graph was built for (shifted by the load offset)
    uint32_t staticAreaBytes_8;
    uint32_t blockBytes_C;    // size of this graph's block in the resource (header to next header)
    float buildScale_10;      // world scale the graph was built with
    float height_14;          // NOTE: vertical extent used by ground probes (scaled by 4)
    float radius_18;          // agent dimensions the graph was built for
    float stepHeight_1C;
    float agentHeight_20;
    small::Vec3 boundsMin_24;  // bounds of the graph in its own frame
    small::Vec3 boundsMax_30;
    uint32_t field_3C;

    // Converts the header in place between byte orders (0x0061562C).
    void SwapByteOrder();
};
constexpr uint32_t kGraphAreasOffset = 0x13C;  // first static area record (from the header)

}  // namespace navpower::area

namespace navpower::spatial {
struct NearestAreaQuery;
struct ReachableNearestQuery;
struct SpaceGraphs;
struct BvhNode;

// kd-tree of a graph's static areas, in the graph's local frame. The nodes are part of the
// graph resource (they follow the static area records).
struct AreaTreeNode {
    // bit 31: leaf (low 31 bits = PS3 byte offset of the area from the graph's area base,
    // see area::StaticAreaAt); otherwise bits 28..30 split axis, bits 0..27 byte offset of
    // the second child.
    uint32_t word_0;
    float firstMax_4;   // upper bound of the first child (which follows this node)
    float secondMin_8;  // lower bound of the second child
};
struct AreaTree {
    const uint8_t* data_0;       // tree block of the resource
    const AreaTreeNode* root_4;  // data_0 + 0x1C
    bool ownsData_8;
    small3::Mat44 toLocal_C;     // world -> graph frame

    // Points the tree at its resource block and stores the inverse of the graph placement.
    void Init(const uint8_t* data, bool ownsData, const small3::Mat44& placement);
    void FindNearest(const small::Vec3& p, NearestAreaQuery& query) const;
    void FindNearest(const small::Vec3& p, ReachableNearestQuery& query) const;
};
}  // namespace navpower::spatial

namespace navpower::area {

// A navigation graph placed in a plan layer: the loaded resource (header, static areas, area
// tree), the dynamic areas created at run time and the graph's world box (0xC4 bytes on PS3).
struct Graph {
    const Space* space_0;
    spatial::SpaceGraphs* layer_4;    // plan layer holding the graph
    const uint8_t* areaBase_8;        // resource base; static area ids are offsets from it
    uint32_t index_C;                 // slot of the graph in its layer (Area::GraphIndex)
    GraphHeader* header_10;           // == areaBase_8
    const Area* staticAreas_14;       // first static area (native records once converted)
    spatial::AreaTree tree_18;
    small2::BoundedPtrList dynamicAreas_64;  // HeapArray<Area*> on the NavPower heap
    int32_t dynamicCapacity_6C;
    uint32_t dynamicCategory_70;
    // Dynamic areas other graphs created to join this one (ConnectToNeighbourGraphs).
    HeapArray<Area*> seamAreas_74;
    HeapArray<Graph*> neighbours_84;   // graphs joined to this one by seam areas
    HeapArray<Area*> flaggedAreas_94;  // static areas with shape_2C bit 31 set
    small2::Box bounds_A4;             // world box
    spatial::BvhNode* leaf_BC;         // leaf of the layer's graph BVH holding this graph
    int32_t status_C0;                 // 2 while constructing, 0 ready, 1 island setup failed

    // Places the graph resource `data` (already in host byte order) in `layer` at `position`
    // / `rotation`, as graph `index`; `layerOffset` shifts the plan layer of every area, and
    // `agentDims` (radius, step height, height; may be null) overrides the built dimensions.
    Graph(const Space* space, spatial::SpaceGraphs* layer, uint8_t* data, uint32_t index,
          const small::Vec3& position, const float rotation[4], uint32_t layerOffset,
          const small::Vec3* agentDims);
    // Releases every area (and its sub-areas), the area islands and the native static records.
    ~Graph();
    Graph(const Graph&) = delete;
    Graph& operator=(const Graph&) = delete;

    // Appends the graph's dynamic areas, then its seam areas, to `out`.
    void AppendDynamicAreas(HeapArray<const Area*>& out) const;
    // The area (static or dynamic) whose sub-area list contains `subArea`, or null.
    const Area* FindSubAreaOwner(const Area* subArea) const;
    // End of the native static area records (see ConvertStaticAreas).
    const Area* StaticAreasEnd() const;
    // Feeds the static areas (through the tree) and the dynamic areas' sub-areas.
    void CollectNearestAreas(const small::Vec3& p, spatial::NearestAreaQuery& query) const;
    void CollectNearestAreas(const small::Vec3& p, spatial::ReachableNearestQuery& query) const;
    // Recomputes every edge's integer crossing cost for the current world scale, or (with
    // `invalidate`) marks every cost unknown (0xFFFFFF) so it is computed on demand.
    void RescaleEdgeCosts(bool invalidate);
    // Appends a new dynamic area and grows the graph's box (and its leaf in the layer's
    // graph tree) around it.
    void AddDynamicArea(Area* area);
    // Records `other` as a neighbour (once).
    void AddNeighbour(Graph* other);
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

// A plan layer is the spatial::SpaceGraphs record (graph slots, agent dimensions, index).
using PlanLayer = spatial::SpaceGraphs;

// The planner module of a space (Space module slot 1, vtable 0x00F2C170, 0xB4 bytes): its
// 32 plan layers, the custom link types registered with them and the space's obstacles.
// Created for every new space by PlannerSettings::Notify.
struct PlanLayerTable : SpaceModule {
    // Debug probe history (planner +0x9C): ring of nodes on its own pool, newest
    // first (see probe::RecordProbeTrace).
    struct PendingRing {
        struct Node {
            probe::ProbeTrace* trace_0;
            Node* prev_4;
            Node* next_8;
        };
        spatial::NodePool* pool_0;
        spatial::NodePool* pool_4;  // same pool
        Node* sentinel_8;
        uint32_t count_C;
    };

    explicit PlanLayerTable(const Space* space);
    // Leaves the planner's space table list and frees the probe history, the obstacles, the
    // custom link types and every plan layer, reporting what was still alive (paths,
    // obstacles, links, non-empty layers) as leaks.
    ~PlanLayerTable() override;
    static void operator delete(void* p);  // NavPower heap
    // Per-frame bookkeeping: every 30 frames, the average number of obstacles created per
    // frame.
    void PreSimulate(float simTime) override;
    // @func 0x00A6D778 PlanLayerTable::Simulate
    void Simulate(float) override {}
    // Slot 4 (NavPlannerDraw.cpp).
    void DebugDraw(const r13::PlaneRegion& view) override;
    // @func 0x00A6D780 PlanLayerTable::OwnerSpace
    const Space* OwnerSpace() const override { return space_4; }

    const Space* space_4;
    PlanLayer* layers_8[32] = {};  // null: layer not created yet
    spatial::PodArray<r23::LinkType*> linkTypes_88{};
    obstacles::ObstacleTable* obstacles_98 = nullptr;  // the space's obstacles
    PendingRing* pending_9C = nullptr;
    int32_t frames_A0 = 0;             // frames since the last average
    int32_t livePaths_A4 = 0;          // polyline paths alive in the space
    int32_t liveObstacles_A8 = 0;      // obstacles currently alive
    int32_t obstaclesCreated_AC = 0;   // obstacles created since the last average
    float obstaclesPerFrame_B0 = 0;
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
