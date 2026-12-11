// NavPower spatial queries over navigation-graph areas.
//
// * Closest point on an area polygon (projected along the dominant axis of its normal).
// * A bounding-volume hierarchy over the graphs of a space (one box per graph), walked
//   best-first with a min-heap.
// * A per-graph kd-tree of areas (built offline, stored with the graph) walked with an
//   explicit stack, feeding a bounded "k nearest" set.
// * FindClosestAreas: everything above combined into "the k areas closest to a point".
// NOTE: original names are not in the binary; names describe the role.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::spatial {

using small::Vec3;
using area::Area;

// ---- containers on the NavPower heap ---------------------------------------------------

// Growable array of plain records; storage grows to one element first, then doubles.
template <typename T>
struct PodArray {
    T* data = nullptr;
    int32_t count = 0;
    int32_t capacity = 0;
    uint32_t category = 0;

    void Reserve(int32_t n);
    void PushBack(const T& value);
    void Release();  // frees the storage (count/capacity reset)
};

// ---- closest point on an area --------------------------------------------------------

// Closest point of the area polygon to `p`. When `p` projects inside the polygon the
// result is that projection and *outEdge (if given) is -1; otherwise it is the closest
// point of the boundary and *outEdge names the edge (or corner) it lies on.
Vec3 ClosestPointOnArea(const Area& area, const Vec3& p, int32_t* outEdge);

// ---- k nearest areas --------------------------------------------------------------------

struct NearestEntry {
    const Area* area;
    float distance;
};

// Keeps at most `limit` entries; once full, a closer entry replaces the farthest one.
struct NearestSet {
    PodArray<NearestEntry> entries;  // +0x00
    int32_t limit_10 = 0;
    NearestEntry* farthest_14 = nullptr;  // valid while full

    void Insert(const Area* area, float distance);
    float FarthestDistance() const;  // only meaningful when full
};

// Area filter of a query (mode, exclusion bits, inclusion bits).
struct AreaFilter {
    int32_t mode_0;
    uint32_t exclusion_4;
    uint32_t inclusion_8;
};

struct Graph;  // navigation graph (see below)

struct NearestAreaQuery {
    const AreaFilter* filter_0;
    float radius_4;  // shrinks to the farthest kept distance once the set is full
    NearestSet nearest_8;
    const Graph* graph_20;  // graph being searched

    // Considers one area: bounding-sphere reject, filter, exact distance, insertion.
    void Visit(const Area& area, const Vec3& p);
};

// kd-tree of a graph's static areas, in the graph's local frame.
struct AreaTreeNode {
    // bit 31: leaf (low 31 bits = byte offset of the area from the graph's area base);
    // otherwise bits 28..30 split axis, bits 0..27 byte offset of the second child.
    uint32_t word_0;
    float firstMax_4;   // upper bound of the first child (which follows this node)
    float secondMin_8;  // lower bound of the second child
};
struct AreaTree {
    uint32_t pad_0;
    const AreaTreeNode* root_4;
    uint32_t pad_8;
    small3::Mat44 toLocal_C;

    void FindNearest(const Vec3& p, NearestAreaQuery& query) const;
};

// NOTE: same object as area::Graph, seen with its area tree.
struct Graph {
    uint32_t pad_0[2];
    const uint8_t* areaBase_8;
    uint8_t pad_C[0x18 - 0xC];
    AreaTree tree_18;  // ends at +0x64
    small2::BoundedPtrList dynamicAreas_64;

    // Feeds the static areas (through the tree) and the dynamic areas' sub-areas.
    void CollectNearestAreas(const Vec3& p, NearestAreaQuery& query) const;
};

// ---- bounding-volume hierarchy over graphs ---------------------------------------------

struct BvhNode {  // 0x28 bytes, from a free-list pool
    uint32_t word_0;  // bit 31 leaf; bits 28..30 split axis (3 = leaf)
    void* first_4;    // leaf: payload; inner: first child
    BvhNode* second_8;
    BvhNode* parent_C;
    small2::Box box_10;
};

// One input box of a build: box, payload, and the leaf the build made for it.
struct BvhItem {
    small2::Box box;
    void* payload_18;
    BvhNode* leaf_1C;
};

// Pool of fixed-size nodes (element size, chunk length, category, chunks, free list).
struct NodePool {
    uint32_t elementSize_0;
    uint32_t perChunk_4;
    uint32_t category_8;
    void* chunks_C;
    void* freeList_10;
    uint32_t chunkCount_14;

    void* Take();
};
// One chunk: a link word followed by `count` elements threaded into a free list.
void* AllocatePoolChunk(uint32_t elementSize, uint32_t count, uint32_t category);

struct Bvh {  // 0x1C bytes
    BvhNode* root_0;
    NodePool pool_4;

    // Top-down build: split at the median along the longest axis of the union box.
    void Build(const PodArray<BvhItem>& items);
};

// Best-first walk of a BVH: leaves come out in order of increasing box distance.
struct BvhCursor {
    struct Entry {
        const BvhNode* node;
        float key;  // squared box distance
    };
    struct MinHeap {  // 1-based; slot 0 is a sentinel
        PodArray<Entry> slots;
        void Push(const BvhNode* node, float key);
        bool PopMin(Entry& out);
    };

    Vec3 point_0;
    MinHeap heap_C;
    float radiusSq_1C;
    const BvhNode* current_20;  // leaf being reported
    bool done_24;

    void Begin(const Vec3& p, const Bvh* tree, float radius);
    void Next();
};

// The part of a graph the space index reads and writes.
struct GraphParams {
    uint8_t pad_0[0x14];
    float size_14;
};
struct GraphBounds {
    uint8_t pad_0[0x10];
    const GraphParams* params_10;
    uint8_t pad_14[0xA4 - 0x14];
    small2::Box bounds_A4;
    BvhNode* leaf_BC;  // leaf of the space BVH holding this graph
};

struct SpaceGraphs;
// Spatial index of a space's graphs (space +0x4024).
struct GraphIndex {
    SpaceGraphs* owner_0;
    Bvh* tree_4;
    small2::BoundedPtrList unindexed_8;  // graphs not in the tree (checked by box)
    int32_t dirty_C;
    uint32_t pad_10[2];
    int32_t pending_18;
    uint32_t pad_1C[2];

    // Rebuilds the tree over every graph of the owner, boxes grown by a margin.
    void Rebuild();
};

// NOTE: view of a space: its graph slots and the index over them.
struct SpaceGraphs {
    uint8_t pad_0[0x18];
    int32_t graphCount_18;
    int32_t slotCount_1C;
    GraphBounds* slots_20[0x1000];  // null = free slot
    uint32_t pad_4020;
    GraphIndex index_4024;
    bool indexFrozen_4048;  // set: queries use the tree as it is
};

// Cursor over the graphs whose box is within a radius of a point: tree first, then the
// unindexed list.
struct GraphCursor {
    BvhCursor tree_0;
    const small2::BoundedPtrList* extra_28;
    int32_t extraIndex_2C;
    Vec3 point_30;
    float radius_3C;

    void Begin(const Vec3& p, GraphIndex& index, float radius);
    const Graph* Current() const;
    bool AtEnd() const;
    void Advance();
    void SetRadius(float radius);

private:
    void SkipFarExtras();
};

// The `limit` areas closest to `p` within `radius` that pass `filter`, appended to `out`
// in no particular order.
void FindClosestAreas(SpaceGraphs& space, const Vec3& p, const AreaFilter* filter, float radius,
                      int32_t limit, HeapArray<const Area*>& out);

}  // namespace navpower::spatial
