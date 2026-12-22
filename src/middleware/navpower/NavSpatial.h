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

#include <cstddef>
#include <cstdint>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavNodePool.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::obstacles { struct Obstacle; }

namespace navpower::r18 { struct SearchWorkspace; }

namespace navpower::spatial {

using small::Vec3;
using area::Area;

// ---- containers on the NavPower heap ---------------------------------------------------

// PodArray: NavArray.h.
// Plain records of N words, for PodArray copies whose element type is not modelled yet.
template <int N>
struct PodWords {
    uint32_t w[N];
};

// ---- closest point on an area --------------------------------------------------------

// Closest point of the area polygon to `p`. When `p` projects inside the polygon the
// result is that projection and *outEdge (if given) is -1; otherwise it is the closest
// point of the boundary and *outEdge names the edge (or corner) it lies on.
Vec3 ClosestPointOnArea(const Area& area, const Vec3& p, int32_t* outEdge);
// Closest point to `p` on the area's boundary: returns its squared distance (FLT_MAX for
// an area without edges) and fills `out` and, for the best edge, `outEdge` {area, edge}.
struct AreaEdgeRef {
    const Area* area;
    int32_t edge;
};
float ClosestPointOnAreaBoundary(const Area& area, const Vec3& p, Vec3* out, AreaEdgeRef* outEdge);

// One boundary edge of an area as a segment with its length and direction.
// A point where an edge of another graph starts or ends along an open edge (see
// EdgeSegment::AddSplitPoint).
struct SplitPoint {  // 0x18 bytes
    enum Kind : int32_t { kOtherEnd = 0, kOtherStart = 1, kBoth = 2 };
    Vec3 point_0;         // on the segment
    float along_C;        // distance from the segment start
    float distanceSq_10;  // squared distance of the other edge's corner from the segment
    int32_t kind_14;
};
struct Bvh;
struct EdgeSegment {
    const Area::Edge* edge_0;  // null without an area
    Vec3 start_4;
    Vec3 end_10;
    float length_1C;
    Vec3 direction_20;  // unit, or the default vector for a degenerate edge
    PodArray<SplitPoint> splits_2C;  // sorted by along_C once collected

    void Init(const AreaEdgeRef& ref);
    // Records where the corner `p` of another edge lies along this segment: only strictly
    // inside it (more than `tolerance` from both ends) and within `maxDistance` of it. A
    // point already recorded within `tolerance` turns into kBoth when the other kind arrives.
    void AddSplitPoint(const Vec3& p, float tolerance, float maxDistance, int32_t kind);
    // Records the corners of every open edge in `edges` (payload: AreaEdgeRef) near this
    // segment that runs opposite to it, then sorts the points along the segment.
    void CollectSplitPoints(float tolerance, float maxDistance, const Bvh& edges);
};

// True when `p` lies inside the prism swept by the area polygon along `normal`, with
// `tolerance` of slack scaled by each edge's length.
bool PointInAreaPrism(const Vec3& p, const Area& area, const Vec3& normal, float tolerance);
// Unit normal of the area plane: (c1 - c0) x (cN - c0) with N = Area::NormalVertex(); zero
// for a degenerate polygon.
Vec3 AreaNormal(const Area& area);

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

using area::Graph;  // navigation graph (NavArea.h)
struct ReachableNearestQuery;

struct NearestAreaQuery {
    const AreaFilter* filter_0;
    float radius_4;  // shrinks to the farthest kept distance once the set is full
    NearestSet nearest_8;
    const Graph* graph_20;  // graph being searched

    // Considers one area: bounding-sphere reject, filter, exact distance, insertion.
    void Visit(const Area& area, const Vec3& p);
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

struct Bvh {  // 0x1C bytes
    BvhNode* root_0;
    NodePool pool_4;

    // Empty tree with a node pool of 100 nodes per chunk.
    void Init();
    // Frees every node chunk.
    void Clear();
    // Top-down build: split at the median along the longest axis of the union box.
    void Build(const PodArray<BvhItem>& items);
    // Grows `node` and its ancestors until they contain `box` (stops at the first one that
    // already does).
    static void GrowToContain(BvhNode* node, const small2::Box& box);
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

struct SpaceGraphs;
// Spatial index of a space's graphs (space +0x4024).
struct GraphIndex {
    SpaceGraphs* owner_0;
    Bvh* tree_4;
    HeapArray<Graph*> unindexed_8;  // graphs added since the last rebuild (checked by box)
    int32_t pending_18;             // > 0: rebuild the tree before the next query
    uint32_t version_1C[2];         // NOTE: graph-set version

    // Rebuilds the tree over every graph of the owner, boxes grown by a margin.
    void Rebuild();
    // Box around everything indexed: the tree root's box and every unindexed graph's box.
    small2::Box Bounds() const;
};

// NOTE: view of a plan layer (area::PlanLayer): its graph slots and the index over them.
struct RegionGraph;
struct SpaceGraphs {
    const navpower::Space* space_0;  // owning space
    uint32_t field_4;  // plan layer index
    // Agent dimensions of the layer (taken from its first graph).
    float radius_8, stepHeight_C, height_10;
    RegionGraph* regions_14;  // connectivity of the areas' regions (null: none built)
    int32_t graphCount_18;
    int32_t slotCount_1C;
    Graph* slots_20[0x1000];  // null = free slot
    // Search workspace owned by the layer; it is also the layer's link listener (vtable
    // 0x00F2C248 slots 6 and 8), see r23::DestroyLink.
    r18::SearchWorkspace* searchWorkspace_4020;
    GraphIndex index_4024;
    bool indexFrozen_4048;  // set: queries use the tree as it is

    // Graph::RescaleEdgeCosts for every graph of the layer; with `invalidate` the search
    // workspace's cache is dropped as well.
    void RescaleEdgeCosts(bool invalidate);
    // Frees what InitLayerGraphs created: the search workspace, the region graph, the graph
    // tree and the unindexed list (the graphs themselves are not touched).
    void Release();
};

// ---- region connectivity (reachability) ------------------------------------------------
// Areas are grouped into regions (Area::flags_28 bits 7..24); regions are linked where an
// agent can pass. A reachability search floods the links from a start region, lazily, and
// marks visited regions with the search's stamp.
constexpr uint32_t kMaxRegion = 0x3FFFE;
inline uint32_t RegionOf(const Area& a) { return (a.flags_28 >> 7) & 0x3FFFF; }
struct RegionNode;
struct RegionLink {  // 12 bytes
    RegionNode* node_0;
    uint8_t open_4;   // passable whatever the filter's link mask
    uint8_t pad_5[3];
    uint32_t mask_8;  // link kinds, matched against RegionFilter::linkMask_C
};
struct RegionGraph;
struct RegionNode {
    RegionGraph* owner_0;
    uint32_t stamp_4;
    uint32_t region_8;
    uint8_t field_C;
    uint8_t pad_D[3];
    uint32_t flags_10;      // exclusion bits (see AreaFilter::mode_0)
    uint32_t inclusion_14;  // 0 = matches every filter
    RegionLink* links_18;
    int32_t linkCount_1C;
    int32_t linkCapacity_20;
    uint32_t linkCategory_24;
};
struct RegionFilter {  // AreaFilter plus a link mask
    int32_t mode_0;
    uint32_t exclusion_4;
    uint32_t inclusion_8;
    uint32_t linkMask_C;
};
struct NodePool;
struct RegionGraph {
    struct ListNode {  // 12-byte pool element; the sentinel links to itself when empty
        uint32_t value_0;
        ListNode* prev_4;
        ListNode* next_8;
    };
    int32_t liveIslands_0 = 0;
    NodePool* pool_4;
    NodePool* poolAlias_8;  // NOTE: second pointer to the same pool
    ListNode* sentinel_C;
    int32_t field_10 = -1;
    RegionGraph* self_14;
    PodArray<RegionNode*> nodes_18;  // indexed by region
    uint32_t stamp_28 = 0;
    RegionGraph();
    RegionGraph(const RegionGraph&) = delete;
    RegionGraph& operator=(const RegionGraph&) = delete;
    // Frees every region with its links, and the list of recycled region ids.
    ~RegionGraph();
    void ReleaseNodes();
    // Node of `region`, created (without links) the first time it is asked for.
    RegionNode* NodeFor(uint32_t region);
    // Breadth-first search over the region links from `from` to `to` under `filter`. Links
    // into excluded regions are only followed from regions that are excluded themselves.
    bool IsRegionReachable(uint32_t from, uint32_t to, const RegionFilter* filter);
};
// Breadth-first frontier of a search (0x18 bytes; queue starts with room for 100).
struct RegionFlood {
    uint32_t stamp_0;
    int32_t capacity_4;
    RegionNode** begin_8;
    RegionNode** read_C;
    RegionNode** end_10;
    const RegionFilter* filter_14;
    // Pops the next region and queues its unvisited neighbours that the filter allows.
    void ExpandNext();
};
struct ReachabilitySearch {
    uint32_t stamp_0 = 0;
    RegionNode** const* nodes_4 = nullptr;
    RegionFlood* flood_8 = nullptr;
    // Starts a search from region `start` (none when it is not a valid region).
    void Init(RegionGraph* graph, uint32_t start, const RegionFilter* filter);
    // Floods on until `region` is reached or the frontier is exhausted.
    bool IsReachable(uint32_t region);
    void Release();
};
struct ReachableNearestQuery {
    ReachabilitySearch* search_0;
    float radius_4;
    NearestSet nearest_8;
    const Graph* graph_20;
    // Like NearestAreaQuery::Visit with a reachability test in place of the area filter.
    void Visit(const Area& area, const Vec3& p);
};
// The `limit` areas closest to `p` that can be reached from `start`'s region under
// `filter`, nearest first is not guaranteed (as FindClosestAreas).
void FindClosestReachableAreas(SpaceGraphs& space, const Vec3& p, const Area& start, const RegionFilter* filter,
                               float radius, int32_t limit, HeapArray<const Area*>& out);

// Cursor over the graphs whose box is within a radius of a point: tree first, then the
// unindexed list.
struct GraphCursor {
    BvhCursor tree_0;
    const HeapArray<Graph*>* extra_28;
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

// Appends to `out` every graph of `space` whose box overlaps `box`.
void CollectGraphsInBox(SpaceGraphs& space, const small2::Box& box, HeapArray<const Graph*>& out);

// True when no blocking edge (a wall, or a link into an area `filter` excludes) of any
// area of `space` passes through the box of full size `size` centred at `center` and
// rotated by `rotation`.
bool IsBoxClearOfWalls(SpaceGraphs& space, const Vec3& center, const small3::QuatWxyz& rotation,
                       const Vec3& size, const AreaFilter& filter);

// Same test for the slab of thickness `thickness` around the triangle tri[0..2] (the
// triangle swept both ways along its normal).
bool IsPrismClearOfWalls(SpaceGraphs& space, const Vec3 tri[3], float thickness,
                         const AreaFilter& filter);

// Traversal class of an area under a filter: -1 when the filter blocks it, otherwise the
// larger of its base class (bits 20..23 of shape_2C) and, when an exclusion bit matches a
// static area, its penalty class (bits 16..19).
uint32_t AreaTraversalClass(const Area& area, const AreaFilter& filter);

// Incremental walk over a graph's areas: kd-tree leaves first, then the dynamic areas;
// areas with sub-areas are reported through their sub-areas.
struct AreaTreeIterator {
    Vec3 point_0;  // query sphere, world frame
    float radius_C;
    const Graph* graph_10;
    Vec3 localPoint_14;  // query sphere in the tree's frame
    float localRadius_20;
    const AreaTreeNode* stack_24[256];
    const AreaTreeNode** top_424;  // slot of the current leaf; pending nodes lie below it
    bool dynamicPhase_428;
    area::SubAreaIterator subAreas_42C;

    const Area* Current() const;
    bool Finished() const;
    // Starts at the first area whose bounding sphere touches the sphere (p, radius).
    void Begin(const Vec3& p, float radius, const Graph& graph);
    // Moves to the next area whose bounding sphere touches the query sphere.
    void Advance();

private:
    const Area* OwnerArea() const;          // tree leaf or dynamic area (before sub-areas)
    bool PopToLeaf();                       // false once the tree is exhausted
    void EnterSubAreas(const Area* owner);  // starts the owner's sub-area walk, if any
    bool Step();                            // next area of any distance; false when finished
};

// Cursor over a graph's areas: static areas [static_0, staticEnd_4), then the dynamic area
// list; areas with sub-areas are walked through them (sub_14 / subCount_18 / subIndex_1C).
struct GraphAreaCursor {
    const Area* static_0;
    const Area* staticEnd_4;
    uint32_t pad_8;
    const small2::BoundedPtrList* dynamic_C;
    int32_t dynamicIndex_10;
    const Area* sub_14;
    uint32_t subCount_18;
    uint32_t subIndex_1C;

    // Points the sub-area cursor at the sub-areas of the current area (cleared if none).
    void EnterSubAreas();
    // Moves to the next area: the next sub-area of the current owner, else the next owner
    // (static areas first, then dynamic ones), entering its sub-areas when it has some.
    void Advance();
};

// Pool-allocated point record kept in an intrusive list (newest first).
struct TrackingRecord;
// A mesh vertex (half-edge mesh below): its position and one half-edge pointing at it.
struct PointNode {
    PointNode* next_0;
    PointNode* prev_4;
    Vec3 point_8;
    TrackingRecord* edge_14;  // an incoming half-edge (head_8 == this)
    uint32_t flags_18;  // bit 30 set, bits 16..25 set (0x3FF), low 16 bits kept; bit 26 = removed
};

// Pool-allocated record list (head at +8, pool at +0x14), newest first.
struct OwnedRecord {
    OwnedRecord* next_0;
    OwnedRecord* prev_4;
    void* owner_8;
    area::Area* sourceArea_C;  // area the face was cut from (null: none)
    Vec3 vector_10;
    area::Area* subArea_1C;  // sub-area built from the face (BuildSubAreas)
    const area::SubAreaPrefix* sourceObstacles_20;  // list to copy into obstacles_24 (null: done)
    PodArray<obstacles::Obstacle*> obstacles_24;  // obstacles covering the face
    uint32_t flags_34;  // top two bits cleared on creation

    // Whether no corner of the face is marked outside (vertex flag bit 31). The face's +8
    // word is one of its half-edges; the cycle is walked through prev_14.
    bool CornersInside() const;
};

// Pool-allocated tracking record list (head at +4, pool at +0x10), newest first.
struct TrackingRecord {
    TrackingRecord* next_0;
    TrackingRecord* prev_4;
    // Half-edge view (InsertDiagonal): head vertex, twin, face neighbours and face.
    void* head_8;
    TrackingRecord* twin_C;
    OwnedRecord* face_10;  // face record the edge bounds
    TrackingRecord* prev_14;
    TrackingRecord* next_18;
    void* face_1C;
    uint32_t vector_20[3];  // plane normal of the source area (floats)
    const area::Area::Edge* sourceEdge_2C;  // area edge the half-edge was imported from

    // Area outside the mesh across this boundary half-edge and the index of the matching
    // edge in it (-1: none); its sub-area link is redirected when sub-areas are rebuilt.
    area::Area* outsideArea_30;
    int32_t id_34;  // -1 on creation
    const area::Area* sourceArea_38;  // area (or sub-area) the half-edge was imported from
    uint32_t field_3C;  // low two bits go to the sub-area edge's flags (bits 13..14)
    area::Area::Edge* areaEdge_40;  // sub-area edge built from this half-edge (BuildSubAreas)
    // Obstacle list of the area the edge was imported from (null: none); faces built from
    // the edge inherit it (OwnedRecord::sourceObstacles_20).
    const area::SubAreaPrefix* sourceObstacles_44;
    uint32_t flags_48;  // bits 0..2 and 9 kept, bit 9 set
};

// Gives `seed` and every vertex reachable from it over edges that do not block (flags_48 bit
// 3) the region id `region`; only vertices without a region yet are entered.
void FloodFillRegion(PointNode* seed, uint32_t region);

// Half-edge mesh: vertices, half-edges and faces in pooled lists, newest first, each with
// its pool.
struct HalfEdgeMesh {
    PointNode* vertices_0;
    TrackingRecord* edges_4;
    OwnedRecord* faces_8;
    NodePool* vertexPool_C;
    NodePool* edgePool_10;
    NodePool* facePool_14;
    // Collapses `edge` (whose head is `vertex`) and its twin: the vertex is merged into the
    // edge's tail (every edge into it now points at the tail), both half-edges leave their
    // face cycles and faces, and the edges and the vertex are marked removed (edge flag 0x10,
    // vertex flag bit 26) and returned to their pools.
    void CollapseEdge(PointNode* vertex, TrackingRecord* edge);

    PodArray<Vec3> points_18;   // scratch points (starts with room for 20)

    // Empty mesh with its three pools (vertices 75, half-edges 200, faces 50 per chunk).
    void Init();
    // Returns every vertex, half-edge and face (marking them removed), frees the pools and
    // the scratch points.
    void Destroy();
    // Gives every live half-edge cycle without a face (and not flagged 0x800) a new face: the
    // face takes the source tag and vector of the first edge of the cycle that has one, and
    // the first non-null edge word +0x44.
    void BuildFaces();
    // For each pair of edges (on two cycles of one face), joins the two cycles with a new
    // edge pair between their closest vertices. The new edges are marked (flag 0x4000), take
    // the face of the pair's first edge and the source tag / vector of its second, and the
    // first new edge of each pair is appended to `added`.
    void ConnectCycles(const PodArray<struct EdgePair>& pairs, PodArray<TrackingRecord*>& added);

    // Takes the edge pair `edge` / its twin out of the subdivision without freeing it: the
    // vertices stop referencing them, the faces on both sides merge into the face of `edge`
    // (the twin's face, when different, is unlinked, freed and appended to
    // `removedFaces`; a face-less side adopts the other side's face), the face's own edge
    // moves off the pair, and the two edge cycles are spliced together.
    void UnlinkEdgePair(TrackingRecord* edge, PodArray<OwnedRecord*>& removedFaces);
    // UnlinkEdgePair, then returns both half-edges to the pool (flag 0x10).
    void RemoveEdgePair(TrackingRecord* edge, PodArray<OwnedRecord*>& removedFaces);

    // Cuts `face` (and the faces split off it) into convex pieces: at every reflex corner
    // (relative to `normal`) next to a constrained edge it inserts a diagonal to the corner's
    // partner (FindDiagonalPartner); each diagonal's first half-edge goes to `added`. True
    // when some face kept a reflex constrained corner that had no partner.
    bool SplitIntoConvex(OwnedRecord* face, const Vec3& normal, PodArray<TrackingRecord*>& added);
    // SplitIntoConvex on every face, each with its own vector_10 as the normal; stops at the
    // first failure (true).
    bool SplitFacesIntoConvex(PodArray<TrackingRecord*>& added);

    // Removes every edge of `diagonals` whose two faces come from the same source (field_C)
    // and stay convex when merged (no reflex corner, relative to the first face's normal, at
    // either end): the edge pair is freed and the second face is merged into the first.
    void MergeRedundantDiagonals(const PodArray<TrackingRecord*>& diagonals);

    // Marks `diagonals` (flag 0x2000), collects the stitch edges (0x4000) next to them that
    // are neither diagonals nor collected yet (marking them 0x1000), then merges redundant
    // diagonals, then redundant collected stitch edges.
    void MergeRedundantEdges(const PodArray<TrackingRecord*>& diagonals);

    // Removes the faces bounded only by cut edges (flag 0x20): their edges lose the face,
    // the faces go to `removed` and back to the pool. Other faces get a non-cut edge as
    // their own edge.
    void DropCutFaces(PodArray<OwnedRecord*>& removed);
    // Removes each edge pair of `edges`. When removing it would split a cycle (the twin lies
    // on the same cycle), the nearest non-cut edges on both sides (before the edge, and from
    // the twin on) are recorded in `pairs` so the two cycles can be joined again later.
    void RemoveCutEdges(const PodArray<TrackingRecord*>& edges, PodArray<OwnedRecord*>& removedFaces,
                        PodArray<EdgePair>& pairs);

    // Carves region `region` (edge flags >> 20) out of the mesh: builds the faces, cuts away
    // the edges of the region and the constrained edges around it, removes the faces left
    // bounded only by cut edges, drops vertices left without edges and collapses the others
    // into their neighbour, joins the cycles that a cut split, re-splits the faces touched
    // into convex pieces and finally merges diagonals that are no longer needed. True on
    // failure (a face could not be made convex).
    bool CarveRegion(uint32_t region);
    // Carves on an SPU when the NavPower job interface offers one, otherwise (or when the
    // SPU run fails) on the PPU. Returns the SPU task's exit code, or 2 when the PPU carving
    // failed and 0 when it succeeded.
    int32_t CarveRegionAnywhere(uint32_t region);

    // Takes `vertex` out of the mesh: drops the first and last stitch edges (0x4000) around
    // it, makes pairs that named its remaining edge (or that edge's twin) name the next
    // non-blocking edge around the same vertex instead, and collapses the vertex.
    void DissolveVertex(PointNode* vertex, PodArray<EdgePair>& pairs);
    // Splits the mesh at the stitch edges that touch a pinned vertex (flag 0x10000000):
    // those edges block (0x8), the vertices are grouped into connected regions, one bridge
    // between every two regions such an edge joined is recorded in `bridges` (its two
    // non-blocking edges), and the pinned vertices are dissolved.
    void SeparatePinnedStitches(PodArray<EdgePair>& bridges);

    // Removes the inside edges (0x200, not cut) that touch a vertex with flag bit 31 (they
    // are marked cut first); the other inside edges are grouped and their enclosed groups
    // linked to an exit (LinkEnclosedEdgeGroups into `links`). Vertices flagged 0x40000000
    // left with no inside edge around them are then removed (or collapsed, with `links`
    // updated to the edge before the collapsed one).
    void CutInsideEdges(PodArray<EdgePair>& links);

    // Splits `edge` (and its twin) at `point` with a new vertex: a new half-edge before
    // `edge` ends at the vertex, another follows the twin; both copy their partner's
    // attributes. The vertex is pinned (0x10000000) when the edge is a stitch edge.
    void SplitEdge(TrackingRecord* edge, const Vec3& point);
    // Joins two points with a new edge pair: unless already done (`*splitA` / `*splitB`),
    // `edgeA` / `edgeB` are split at `pointA` / `pointB` first (the new vertices go to
    // `newVertices`). Both new halves get flag 0x80000 and `kind` in bits 15..18; the
    // returned half (ending at the A side) also gets region `region`. Each half takes the
    // source tag, vector and word +0x44 of the edge it ends next to.
    TrackingRecord* ConnectPoints(TrackingRecord* edgeA, TrackingRecord* edgeB, const Vec3& pointA,
                                  const Vec3& pointB, uint32_t kind, uint32_t region, bool* splitA, bool* splitB,
                                  PodArray<PointNode*>& newVertices);

    PointNode* AddVertex(const Vec3& p, TrackingRecord* edge);
    TrackingRecord* AddEdge();
    OwnedRecord* AddFace(void* owner);
    // Unlinks the face, marks it removed (flag bit 30), frees its obstacle list and returns
    // it to the pool.
    void RemoveFace(OwnedRecord* face);
    // Unlink a vertex / half-edge, mark it removed (vertex flag bit 26, edge flag 0x10) and
    // return it to its pool.
    void ReleaseVertex(PointNode* vertex);
    void ReleaseEdge(TrackingRecord* edge);
};

// One link between two vertex regions: the regions (lower first) and a non-blocking edge
// into a vertex of each.
struct RegionBridge {
    uint32_t lowRegion;
    uint32_t highRegion;
    TrackingRecord* lowEdge;
    TrackingRecord* highEdge;
};
// Floods from `start` over connected edges marked 0x200 (stepping to an edge's cycle
// neighbours and its twin), marking them visited (0x80); cut edges (0x20) are entered only
// with `crossCuts`. A neighbour without 0x200 is an exit: with `stopAtExit` the flood stops
// there, clears its marks and returns that edge (null when there is none); otherwise it keeps
// going, leaves the marks set and returns the last exit seen (null for an enclosed group).
TrackingRecord* FloodInsideEdges(TrackingRecord* start, bool stopAtExit, bool crossCuts);
// Finds the enclosed groups among `edges` (flooding from each edge not visited and without a
// region) and, for each, the exit found when cut edges may be crossed: appends {exit, group
// edge} to `links`.
void LinkEnclosedEdgeGroups(const PodArray<TrackingRecord*>& edges, PodArray<EdgePair>& links);

// For every edge of `edges` joining two regions (vertex flags bits 16..25) not linked yet,
// appends a bridge.
void CollectRegionBridges(const PodArray<TrackingRecord*>& edges, PodArray<RegionBridge>& bridges);

// Visits the edges around `vertex` once (vertex flag 0x08000000, appended to `visited`;
// edges get flag 0x100): an edge whose own or twin's region (flags >> 20) is `region` goes
// to `inRegion`, other constrained stitch edges (0x4000) to `constrained`. Then every face
// around the vertex not marked yet (face flag bit 31) is marked and appended to `faces`.
void ClassifyAroundVertex(PointNode* vertex, uint32_t region, PodArray<TrackingRecord*>& inRegion,
                          PodArray<TrackingRecord*>& constrained, PodArray<PointNode*>& visited,
                          PodArray<OwnedRecord*>& faces);
struct EdgePair {
    TrackingRecord* first;
    TrackingRecord* second;
};

// Axis-aligned bounds of an area's corners (inverted infinite box for no corners).
small2::Box AreaBounds(const Area& area);

// Largest distance from `center` to any of `count` points (0 for none).
float MaxDistanceFrom(const Vec3* points, int32_t count, const Vec3& center);

// Depth-first walk of the BVH leaves whose box lies within `tolerance` of a point along each
// node's split axis. The current leaf is the entry just above the stack top.
struct BvhPointCursor {
    Vec3 point_0;
    float tolerance_C;
    const BvhNode* stack_10[256];
    const BvhNode** top_410;
    bool done_414;

    // Starts at the root of `tree` (point and tolerance from `query`).
    void Begin(const small::Vec4& query, const Bvh& tree);
    void Advance();
    const BvhNode* Current() const { return *top_410; }
};

// Search radius used when a single closest area is asked for (0x011ACDF8 + 0x20: unbounded).
extern float g_closestAreaSearchRadius;
// Minimum cosine for BothEndsBesideLine (0x011ACDF8 + 0x18C: cos 110 degrees).
extern float g_besideLineMinCosine;
// True when both ends of `segment` lie beside the line through line[0] -> line[1] on the
// side of dir x up: the direction from the line to each end (perpendicular to the line)
// must be within the angle given by g_besideLineMinCosine of that side vector.
bool BothEndsBesideLine(const Vec3 line[2], const Vec3 segment[2], const Vec3& up);
// The graph index of plan layer `layer` (null when the layer is out of range).
SpaceGraphs* GraphsOfLayer(const area::PlanLayerTable& graphs, uint32_t layer);

// Per-layer entry points on a space's plan layers (layer > 31 or an empty layer: nothing).
void FindClosestAreasInLayer(const area::PlanLayerTable& graphs, const Vec3& localPos, uint32_t layer,
                             const AreaFilter* filter, float radius, int32_t limit,
                             HeapArray<const Area*>& out);
const Area* FindClosestAreaInLayer(const area::PlanLayerTable& graphs, const Vec3& localPos, uint32_t layer,
                                   const AreaFilter* filter);
// Reachable-area searches on the plan layer of `start` (layer table of a space).
void FindClosestReachableAreasInLayer(const area::PlanLayerTable& graphs, const Vec3& p, const Area& start,
                                      const RegionFilter* filter, float radius, int32_t limit,
                                      HeapArray<const Area*>& out);
const Area* FindClosestReachableArea(const area::PlanLayerTable& graphs, const Vec3& p, const Area* start,
                                     const RegionFilter* filter);
// True when `to` can be reached from `from` (same plan layer) under `filter`.
bool IsAreaReachableFromArea(const area::PlanLayerTable& graphs, const Area* from, const Area* to,
                             const RegionFilter* filter);
// Sets up a plan layer's graph store: no graphs, an empty index with its tree, the region
// graph and the layer's search workspace.
void InitLayerGraphs(SpaceGraphs* layer, const navpower::Space* space, uint32_t field4);
// The single closest area of one plan layer, or null.
const Area* FindClosestArea(SpaceGraphs& layer, const Vec3& p, const AreaFilter* filter, float radius);

}  // namespace navpower::spatial
