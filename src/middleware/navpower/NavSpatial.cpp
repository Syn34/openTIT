#include "middleware/navpower/NavSweepPrune.h"
#include "middleware/navpower/NavShapeCarve.h"
#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavRound26.h"
#include "middleware/navpower/NavRound30.h"
#include "middleware/navpower/NavMoverTypes.h"
#include "middleware/navpower/NavRound23.h"

#include <new>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavResources.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavPolylinePath.h"

namespace navpower::spatial {

namespace {

// The original reads "largest float" from globals that static initialisers set to FLT_MAX
// (0x011AD62C is filled from the constant 0x7F7FFFFF; 0x011AD9BC likewise).
constexpr float kFar = std::numeric_limits<float>::max();

Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Scale(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float LengthSq(const Vec3& a) { return Dot(a, a); }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
// Normalises, mapping (near) zero vectors to zero.
Vec3 SafeNormalize(const Vec3& v) {
    float len = std::sqrt(LengthSq(v));
    float inv = len >= 1.0842022e-19f ? 1.0f / len : 0.0f;
    return Scale(v, inv);
}
float Component(const Vec3& v, int axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }

mem::MemoryManager& Heap() { return r8::Memory(); }

}  // namespace

// ---- PodArray ----------------------------------------------------------------------------

template <typename T>
void PodArray<T>::Reserve(int32_t n) {
    if (n <= capacity) return;
    T* grown = static_cast<T*>(Heap().Allocate(static_cast<uint32_t>(n) * sizeof(T), category));
    for (int32_t i = 0; i < count; ++i) grown[i] = data[i];
    Heap().Free(data);
    data = grown;
    capacity = n;
}

// @func 0x00A757C8 PodArray<BuildTask>::PushBack
// @func 0x00A6C1C0 PodArray<BvhItem>::PushBack
// Further copies of PushBack for other record sizes (element types not modelled yet;
// instantiated with PodWords<N> below):
// @func 0x00ABC700 PodArray<PodWords<1>>::PushBack (4-byte records; used by the SAP swap, sits in the Havok range)
// @func 0x00A73748 PodArray<PodWords<2>>::PushBack
// @func 0x00A73950 PodArray<PodWords<2>>::PushBack
// @func 0x00A6D810 PodArray<PodWords<3>>::PushBack
// @func 0x00A77FA8 PodArray<PodWords<3>>::PushBack
// @func 0x00A75560 PodArray<PodWords<3>>::PushBack
// @func 0x00A6A950 PodArray<PodWords<4>>::PushBack
// @func 0x00A6BF08 PodArray<PodWords<6>>::PushBack
// @func 0x00A72388 PodArray<PodWords<7>>::PushBack
// @func 0x00A6DA58 PodArray<PodWords<9>>::PushBack
// @func 0x00A760A8 PodArray<PodWords<10>>::PushBack
// @func 0x00A75CF0 PodArray<PodWords<13>>::PushBack
template <typename T>
void PodArray<T>::PushBack(const T& value) {
    if (count == capacity) {
        const T copy = value;  // `value` may live in the old storage
        Reserve(capacity == 0 ? 1 : capacity * 2);
        data[count++] = copy;
        return;
    }
    data[count++] = value;
}

template <typename T>
void PodArray<T>::Release() {
    if (data) Heap().Free(data);
    data = nullptr;
    count = 0;
    capacity = 0;
}

// ---- closest point on an area --------------------------------------------------------

namespace {

// Closest point of the area to `p` when the polygon is seen along `axis` (the dominant
// component of its normal). `flip` is set when that component is negative, so the
// inside of every edge has a positive 2D cross product.
Vec3 ClosestPointProjected(const Area& area, const Vec3& normal, int axis, bool flip,
                           const Vec3& p, int32_t* outEdge) {
    const int u = (axis + 1) % 3;
    const int v = (axis + 2) % 3;
    const int32_t n = static_cast<int32_t>(area.EdgeCount());
    const float tolerance = area.radius_1C * -1.0e-4f;

    // Project the point onto the polygon plane.
    const float height = Dot(Sub(p, area.Corner(n - 1)), normal);
    const Vec3 projected = Sub(p, Scale(normal, height));

    bool inside = true;
    float bestSq = kFar;
    Vec3 best{0.0f, 0.0f, 0.0f};
    int32_t bestEdge = -1;
    auto offer = [&](const Vec3& candidate, int32_t edge) {
        float dSq = LengthSq(Sub(p, candidate));
        if (dSq < bestSq) {
            bestSq = dSq;
            best = candidate;
            bestEdge = edge;
        }
    };

    for (int32_t i = 0; i < n; ++i) {
        const int32_t prevIndex = (n + i - 1) % n;
        const Vec3& prev = area.Corner(prevIndex);
        const Vec3& cur = area.Corner(i);
        const Vec3 toPoint = Sub(projected, prev);
        const Vec3 dir = Sub(cur, prev);
        float side = Component(toPoint, u) * Component(dir, v) - Component(toPoint, v) * Component(dir, u);
        if (flip) side = -side;
        if (side <= tolerance) continue;  // on the inner side of this edge
        if (side > 0.0f) inside = false;

        // Closest point of the edge segment to the (unprojected) point.
        const float t = Dot(dir, Sub(p, prev));
        if (t < 0.0f) {
            offer(prev, prevIndex);
        } else if (Dot(dir, Sub(p, cur)) > 0.0f) {
            offer(cur, i);
        } else {
            Vec3 onEdge = Add(prev, Scale(dir, t / LengthSq(dir)));
            if (side > 0.0f) {  // clearly outside and facing this edge: done
                if (outEdge) *outEdge = prevIndex;
                return onEdge;
            }
            offer(onEdge, prevIndex);
        }
    }
    if (inside) {
        if (outEdge) *outEdge = -1;
        return projected;
    }
    if (outEdge) *outEdge = bestEdge;
    return best;
}

}  // namespace

// The three per-axis copies of the projected search in the original:
// @func 0x00A73F58 ClosestPointProjectedX
// @func 0x00A742E8 ClosestPointProjectedY
// @func 0x00A74678 ClosestPointProjectedZ
// NOTE: the size recorded for 0x00659BB4 (5044 bytes) also spans the edge walks at
// 0x00659E00 and 0x0065A524 (see NavEdgeWalk.cpp).
// @func 0x00658D24 ClosestPointOnAreaBoundary
float ClosestPointOnAreaBoundary(const Area& area, const Vec3& p, Vec3* out, AreaEdgeRef* outEdge) {
    float bestSq = kFar;
    const int32_t n = static_cast<int32_t>(area.EdgeCount());
    for (int32_t i = 0; i < n; ++i) {
        const Vec3& a = area.Corner(static_cast<uint32_t>(i));
        const Vec3 e = Sub(area.Corner(static_cast<uint32_t>((i + 1) % n)), a);
        float t = Dot(e, Sub(p, a)) / (LengthSq(e) + 1.0842022e-19f);
        t = std::min(std::max(t, 0.0f), 1.0f);
        const Vec3 q = Add(a, Scale(e, t));
        const float dSq = LengthSq(Sub(q, p));
        if (dSq < bestSq) {
            bestSq = dSq;
            *outEdge = {&area, i};
            *out = q;
        }
    }
    return bestSq;
}

// @func 0x00617A48 EdgeSegment::Init
void EdgeSegment::Init(const AreaEdgeRef& ref) {
    // NOTE: the original reads the corners even without an area; the port requires one.
    const Area& area = *ref.area;
    edge_0 = &area.Edges()[ref.edge];
    splits_2C = PodArray<SplitPoint>{};
    splits_2C.category = r13::g_wordArrayCategory;
    start_4 = area.Corner(static_cast<uint32_t>(ref.edge));
    end_10 = area.Corner(static_cast<uint32_t>((ref.edge + 1) % static_cast<int32_t>(area.EdgeCount())));
    const Vec3 d = Sub(end_10, start_4);
    length_1C = std::sqrt(LengthSq(d));
    direction_20 = length_1C > 1.0842022e-19f ? Scale(d, 1.0f / length_1C) : small::g_defaultVector;
}

// @func 0x00658060 PointInAreaPrism
bool PointInAreaPrism(const Vec3& p, const Area& area, const Vec3& normal, float tolerance) {
    const int32_t n = static_cast<int32_t>(area.EdgeCount());
    if (n <= 0) return true;
    Vec3 prev = area.Corner(static_cast<uint32_t>(n - 1));
    for (int32_t i = 0; i < n; ++i) {
        const Vec3& cur = area.Corner(static_cast<uint32_t>(i));
        const Vec3 inward = Cross(normal, Sub(cur, prev));
        const float side = Dot(inward, Sub(p, prev));
        if (side < 0.0f && -tolerance * std::sqrt(LengthSq(inward)) > side) return false;
        prev = cur;
    }
    return true;
}

Vec3 AreaNormal(const Area& area) {
    const Vec3& origin = area.Corner(0);
    return SafeNormalize(Cross(Sub(area.Corner(1), origin), Sub(area.Corner(area.NormalVertex()), origin)));
}

// @func 0x00659BB4 ClosestPointOnArea
Vec3 ClosestPointOnArea(const Area& area, const Vec3& p, int32_t* outEdge) {
    const Vec3 normal = AreaNormal(area);
    int axis = 0;
    if (std::fabs(normal.z) > 0.5f)
        axis = 2;
    else if (std::fabs(normal.y) > 0.5f)
        axis = 1;
    const bool flip = !(Component(normal, axis) > 0.0f);
    return ClosestPointProjected(area, normal, axis, flip, p, outEdge);
}

// ---- k nearest areas --------------------------------------------------------------------

namespace {
NearestEntry* FindFarthest(PodArray<NearestEntry>& entries) {
    NearestEntry* farthest = entries.data;
    for (int32_t i = 1; i < entries.count; ++i)
        if (entries.data[i].distance > farthest->distance) farthest = &entries.data[i];
    return farthest;
}
}  // namespace

// @func 0x00A6B2D0 NearestSet::Insert
void NearestSet::Insert(const Area* area, float distance) {
    if (limit_10 <= 0) return;
    if (entries.count >= limit_10) {
        if (!(farthest_14->distance > distance)) return;
        *farthest_14 = {area, distance};
        farthest_14 = FindFarthest(entries);
        return;
    }
    entries.PushBack({area, distance});
    if (entries.count == limit_10) farthest_14 = FindFarthest(entries);
}

float NearestSet::FarthestDistance() const {
    if (farthest_14) return farthest_14->distance;
    float d = entries.data[0].distance;
    for (int32_t i = 1; i < entries.count; ++i) d = std::max(d, entries.data[i].distance);
    return d;
}

// @func 0x00A6BA28 NearestAreaQuery::Visit
void NearestAreaQuery::Visit(const Area& area, const Vec3& p) {
    const float reach = area.radius_1C + radius_4;
    if (LengthSq(Sub(p, area.center_10)) > reach * reach) return;

    const AreaFilter& f = *filter_0;
    if (area.IsDynamic()) {
        const uint32_t excluded = area.ExcludeBits();
        const bool rejected = f.mode_0 == 0 ? (f.exclusion_4 & excluded) != 0
                                            : (f.exclusion_4 & ~excluded) == 0;
        if (rejected) return;
    }
    if (area.includeBits_24 != 0 && (f.inclusion_8 & area.includeBits_24) == 0) return;

    const Vec3 closest = ClosestPointOnArea(area, p, nullptr);
    const float distance = std::sqrt(LengthSq(Sub(closest, p)));
    if (!(radius_4 >= distance)) return;
    nearest_8.Insert(&area, distance);
    if (nearest_8.entries.count == nearest_8.limit_10)
        radius_4 = std::min(radius_4, nearest_8.FarthestDistance());
}

namespace {
// Shared walk of the area kd-tree, for both query kinds.
template <typename Query>
void FindNearestIn(const AreaTree& tree, const Vec3& p, Query& query) {
    struct Pending {
        const AreaTreeNode* node;
        float distance;  // lower bound of the distance to anything below the node
    };
    Pending stack[256];
    int depth = 0;
    stack[depth++] = {tree.root_4, 0.0f};
    const Vec3 local = small3::TransformPoint(tree.toLocal_C, p);

    auto push = [&](const AreaTreeNode* node, float parentDistance, float d) {
        if (query.radius_4 > d) stack[depth++] = {node, std::max(parentDistance, d)};
    };

    while (depth > 0) {
        const Pending top = stack[--depth];
        if (top.distance >= query.radius_4) continue;
        const AreaTreeNode* node = top.node;

        if (node->word_0 & 0x80000000u) {
            const auto* area = area::StaticAreaAt(query.graph_20->areaBase_8, node->word_0 & 0x7FFFFFFFu);
            const area::AreaList* subAreas = area->subAreas_4;
            if (subAreas && subAreas->count_0 != 0) {
                const Area* sub = subAreas->First();
                for (uint32_t i = 0; i < subAreas->count_0; ++i, sub = sub->NextSubArea())
                    query.Visit(*sub, p);
            } else {
                query.Visit(*area, p);
            }
            continue;
        }

        const float x = Component(local, (node->word_0 >> 28) & 7);
        const float toFirst = x - node->firstMax_4;
        const float toSecond = node->secondMin_8 - x;
        const AreaTreeNode* first = node + 1;
        const auto* second = reinterpret_cast<const AreaTreeNode*>(
            reinterpret_cast<const uint8_t*>(node) + (node->word_0 & 0x0FFFFFFFu));
        // Push the farther child first so the nearer one is examined next.
        if (toFirst > toSecond) {
            push(first, top.distance, toFirst);
            push(second, top.distance, toSecond);
        } else {
            push(second, top.distance, toSecond);
            push(first, top.distance, toFirst);
        }
    }
}

template <typename Query>
void CollectNearestIn(const Graph& graph, const Vec3& p, Query& query) {
    const small2::BoundedPtrList& dynamicAreas_64 = graph.dynamicAreas_64;
    graph.tree_18.FindNearest(p, query);

    area::SubAreaIterator it{&dynamicAreas_64, 0, nullptr, 0, 0};
    if (dynamicAreas_64.count_68 > 0) {
        const auto* firstOwner = static_cast<const Area*>(dynamicAreas_64.data_64[0]);
        const area::AreaList* list = firstOwner->subAreas_4;
        if (list && static_cast<int32_t>(list->count_0) > 0) {
            it.current_8 = list->First();
            it.count_C = list->count_0;
        }
    }
    while (it.owner_4 < dynamicAreas_64.count_68) {
        const auto* owner = static_cast<const Area*>(dynamicAreas_64.data_64[it.owner_4]);
        const area::AreaList* list = owner->subAreas_4;
        query.Visit(list && list->count_0 != 0 ? *it.current_8 : *owner, p);
        it.Advance();
    }
}
}  // namespace

// @func 0x00A6BC50 AreaTree::FindNearest
void AreaTree::FindNearest(const Vec3& p, NearestAreaQuery& query) const { FindNearestIn(*this, p, query); }
// @func 0x00A6B770 AreaTree::FindNearest
void AreaTree::FindNearest(const Vec3& p, ReachableNearestQuery& query) const { FindNearestIn(*this, p, query); }
// Graph::CollectNearestAreas (0x00618584 / 0x006178D4) is defined after this namespace.

// ---- BVH ---------------------------------------------------------------------------------

namespace {
uint32_t PoolStride(uint32_t elementSize) {
    const uint32_t align = alignof(void*);
    const uint32_t size = elementSize < sizeof(void*) ? uint32_t(sizeof(void*)) : elementSize;
    return (size + align - 1) & ~(align - 1);
}
}  // namespace

uint32_t NodePool::Stride() const { return PoolStride(elementSize_0); }

// @func 0x0067A5B8 AllocatePoolChunk
NodePool::ChunkHeader* AllocatePoolChunk(uint32_t elementSize, uint32_t count, uint32_t category) {
    const uint32_t stride = PoolStride(elementSize);
    void* mem = Heap().Allocate(sizeof(NodePool::ChunkHeader) + size_t(stride) * count, category);
    auto* chunk = new (mem) NodePool::ChunkHeader{nullptr};
    auto* first = reinterpret_cast<uint8_t*>(chunk + 1);
    for (uint32_t i = 0; i < count; ++i)
        *reinterpret_cast<void**>(first + size_t(i) * stride) = i + 1 < count ? first + size_t(i + 1) * stride : nullptr;
    return chunk;
}

// @func 0x0067A8A4 NodePool::Init
void NodePool::Init(uint32_t elementSize, uint32_t perChunk, uint32_t category) {
    elementSize_0 = elementSize;
    perChunk_4 = perChunk;
    category_8 = category;
    chunks_C = nullptr;
    freeList_10 = nullptr;
    chunkCount_14 = 0;
}

void* NodePool::Take() {
    if (!freeList_10) {
        ChunkHeader* chunk = AllocatePoolChunk(elementSize_0, perChunk_4, category_8);
        chunk->next = chunks_C;
        chunks_C = chunk;
        freeList_10 = chunk + 1;
        ++chunkCount_14;
    }
    void* node = freeList_10;
    freeList_10 = *static_cast<void**>(node);
    return node;
}

// @func 0x0067A68C NodePool::FreeChunks
void NodePool::FreeChunks() {
    for (ChunkHeader* c = chunks_C; c;) {
        ChunkHeader* next = c->next;
        Heap().Free(c);
        --chunkCount_14;
        c = next;
    }
    chunks_C = nullptr;
    // NOTE: the original leaves the free list dangling; cleared here so the pool can be reused.
    freeList_10 = nullptr;
}

// @func 0x0067A4A4 NodePool::ReserveChunks
void NodePool::ReserveChunks(int32_t chunks) {
    ChunkHeader* tail = nullptr;
    for (ChunkHeader* c = chunks_C; c; c = c->next) tail = c;
    for (int32_t i = static_cast<int32_t>(chunkCount_14); i < chunks; ++i) {
        void* mem = Heap().Allocate(sizeof(ChunkHeader) + size_t(Stride()) * perChunk_4, category_8);
        auto* chunk = new (mem) ChunkHeader{nullptr};
        if (tail)
            tail->next = chunk;
        else
            chunks_C = chunk;
        tail = chunk;
        ++chunkCount_14;
    }
}

// @func 0x0065B320 HalfEdgeMesh::AddVertex
PointNode* HalfEdgeMesh::AddVertex(const Vec3& p, TrackingRecord* edge) {
    auto* node = static_cast<PointNode*>(vertexPool_C->Take());
    node->point_8 = p;
    node->prev_4 = nullptr;
    node->next_0 = nullptr;
    node->edge_14 = edge;
    node->flags_18 = (node->flags_18 & 0x2000FFFFu) | 0x43FF0000u;
    if (vertices_0) {
        node->next_0 = vertices_0;
        vertices_0->prev_4 = node;
    }
    vertices_0 = node;
    return node;
}

// @func 0x0065AFC0 HalfEdgeMesh::ReleaseVertex
void HalfEdgeMesh::ReleaseVertex(PointNode* vertex) {
    if (vertices_0 == vertex) vertices_0 = vertex->next_0;
    if (vertex->prev_4) vertex->prev_4->next_0 = vertex->next_0;
    if (vertex->next_0) vertex->next_0->prev_4 = vertex->prev_4;
    vertex->flags_18 |= 0x04000000u;
    vertexPool_C->Give(vertex);
}

// @func 0x0065B028 HalfEdgeMesh::ReleaseEdge
void HalfEdgeMesh::ReleaseEdge(TrackingRecord* edge) {
    if (edges_4 == edge) edges_4 = edge->next_0;
    if (edge->prev_4) edge->prev_4->next_0 = edge->next_0;
    if (edge->next_0) edge->next_0->prev_4 = edge->prev_4;
    edge->flags_48 |= 0x10u;
    edgePool_10->Give(edge);
}

// @func 0x0065C958 OwnedRecord::CornersInside
bool OwnedRecord::CornersInside() const {
    const auto* start = static_cast<const TrackingRecord*>(owner_8);
    const TrackingRecord* edge = start;
    do {
        if (static_cast<const PointNode*>(edge->head_8)->flags_18 & 0x80000000u) return false;
        edge = edge->prev_14;
    } while (edge != start);
    return true;
}

// @func 0x0065B42C HalfEdgeMesh::CollapseEdge
void HalfEdgeMesh::CollapseEdge(PointNode* vertex, TrackingRecord* edge) {
    TrackingRecord* twin = edge->twin_C;
    auto* tail = static_cast<PointNode*>(twin->head_8);

    // Faces that named one of the two half-edges as theirs take the one before it.
    // NOTE: a face's +8 word is its edge (owner_8 in the OwnedRecord view).
    for (TrackingRecord* half : {edge, twin})
        if (half->face_10 && half->face_10->owner_8 == half) half->face_10->owner_8 = half->prev_14;

    // Every edge into the vertex now ends at the tail.
    TrackingRecord* incoming = vertex->edge_14;
    do {
        incoming->head_8 = tail;
        incoming = incoming->twin_C->prev_14;
    } while (incoming != vertex->edge_14);

    // The tail's incoming edge must not be the twin that goes away.
    if (tail->edge_14 == twin) {
        TrackingRecord* other = twin->next_18->twin_C;
        if (other == twin) other = twin->prev_14 != edge ? twin->prev_14 : nullptr;
        tail->edge_14 = other;
    }

    // Out of the face cycles.
    for (TrackingRecord* half : {edge, twin}) {
        half->next_18->prev_14 = half->prev_14;
        half->prev_14->next_18 = half->next_18;
    }

    // Out of the mesh, back to the pools.
    ReleaseEdge(edge);
    ReleaseEdge(twin);
    ReleaseVertex(vertex);
}

// @func 0x0065B864 HalfEdgeMesh::AddFace
OwnedRecord* HalfEdgeMesh::AddFace(void* owner) {
    auto* rec = static_cast<OwnedRecord*>(facePool_14->Take());
    rec->obstacles_24 = PodArray<obstacles::Obstacle*>{};
    rec->obstacles_24.category = r13::g_wordArrayCategory;
    rec->vector_10 = {0.0f, 0.0f, 0.0f};
    rec->next_0 = nullptr;
    rec->prev_4 = nullptr;
    rec->flags_34 &= 0x3FFFFFFFu;
    rec->owner_8 = owner;
    rec->sourceArea_C = nullptr;
    rec->subArea_1C = nullptr;
    rec->sourceObstacles_20 = nullptr;
    if (faces_8) {
        rec->next_0 = faces_8;
        faces_8->prev_4 = rec;
    }
    faces_8 = rec;
    return rec;
}

// @func 0x0065B128 HalfEdgeMesh::RemoveFace
void HalfEdgeMesh::RemoveFace(OwnedRecord* record) {
    if (faces_8 == record) faces_8 = record->next_0;
    if (record->prev_4) record->prev_4->next_0 = record->next_0;
    if (record->next_0) record->next_0->prev_4 = record->prev_4;
    record->flags_34 |= 0x40000000u;
    record->obstacles_24.Release();
    facePool_14->Give(record);
}

// @func 0x0065B980 HalfEdgeMesh::AddEdge
TrackingRecord* HalfEdgeMesh::AddEdge() {
    auto* rec = static_cast<TrackingRecord*>(edgePool_10->Take());
    for (uint32_t& v : rec->vector_20) v = 0;
    rec->id_34 = -1;
    rec->outsideArea_30 = nullptr;
    rec->face_1C = nullptr;
    rec->flags_48 = (rec->flags_48 & 0x207u) | 0x200u;
    rec->next_0 = nullptr;
    rec->prev_4 = nullptr;
    rec->sourceObstacles_44 = nullptr;
    rec->head_8 = nullptr;
    rec->twin_C = nullptr;
    rec->face_10 = nullptr;
    rec->prev_14 = nullptr;
    rec->next_18 = nullptr;
    rec->sourceEdge_2C = nullptr;
    rec->sourceArea_38 = nullptr;
    rec->field_3C = 0;
    rec->areaEdge_40 = nullptr;
    if (edges_4) {
        rec->next_0 = edges_4;
        edges_4->prev_4 = rec;
    }
    edges_4 = rec;
    return rec;
}

namespace {
struct BuildTask {
    BvhItem** items;
    int32_t count;
    BvhNode* node;
};
}  // namespace

// @func 0x0066BFAC Bvh::Init
void Bvh::Init() {
    root_0 = nullptr;
    pool_4.Init(sizeof(BvhNode), 100, r8::g_rangeCategory);
}

// @func 0x0066BF7C Bvh::Clear
void Bvh::Clear() { pool_4.FreeChunks(); }

// @func 0x0066C628 Bvh::Build
void Bvh::Build(const PodArray<BvhItem>& input) {
    const int32_t n = input.count;
    if (n == 0) return;

    auto** order = static_cast<BvhItem**>(
        Heap().Allocate(static_cast<uint32_t>(std::max(n, 0)) * sizeof(BvhItem*), r8::g_rangeCategory));
    for (int32_t i = 0; i < n; ++i) order[i] = &input.data[i];

    PodArray<BuildTask> work;
    work.category = 2;
    auto newNode = [this](BvhNode* parent) {
        auto* node = static_cast<BvhNode*>(pool_4.Take());
        node->parent_C = parent;
        return node;
    };
    root_0 = newNode(nullptr);
    work.PushBack({order, n, root_0});

    while (work.count > 0) {
        const BuildTask task = work.data[--work.count];
        BvhNode* node = task.node;

        if (task.count == 1) {
            BvhItem* item = task.items[0];
            node->word_0 = 0xB0000000u | (node->word_0 & 0x0FFFFFFFu);  // leaf, axis 3
            node->first_4 = item->payload_18;
            node->second_8 = nullptr;
            node->box_10 = item->box;
            item->leaf_1C = node;
            continue;
        }

        small2::Box bounds{{kFar, kFar, kFar}, {-kFar, -kFar, -kFar}};
        for (int32_t i = 0; i < task.count; ++i) {
            const small2::Box& b = task.items[i]->box;
            bounds.min = {std::min(bounds.min.x, b.min.x), std::min(bounds.min.y, b.min.y),
                          std::min(bounds.min.z, b.min.z)};
            bounds.max = {std::max(bounds.max.x, b.max.x), std::max(bounds.max.y, b.max.y),
                          std::max(bounds.max.z, b.max.z)};
        }
        const Vec3 extent = Sub(bounds.max, bounds.min);
        uint32_t axis;
        int (*compare)(const void*, const void*);
        if (extent.y < extent.x && extent.z < extent.x) {
            axis = 0;
            compare = small2::CompareByPointeeX;
        } else if (extent.y > extent.z) {
            axis = 1;
            compare = small2::CompareByPointeeY;
        } else {
            axis = 2;
            compare = small2::CompareByPointeeZ;
        }
        // Items start with their box minimum, so the comparators order by min corner.
        std::qsort(task.items, static_cast<size_t>(task.count), sizeof(BvhItem*), compare);

        const int32_t half = task.count / 2;
        BvhNode* first = newNode(node);
        BvhNode* second = newNode(node);
        node->word_0 = (node->word_0 & 0x0FFFFFFFu) | (axis << 28);
        node->first_4 = first;
        node->second_8 = second;
        node->box_10 = bounds;
        work.PushBack({task.items + half, task.count - half, second});
        work.PushBack({task.items, half, first});
    }
    work.Release();
    Heap().Free(order);
}

// @func 0x0066C3B4 Bvh::GrowToContain
void Bvh::GrowToContain(BvhNode* node, const small2::Box& box) {
    for (; node; node = node->parent_C) {
        small2::Box& b = node->box_10;
        const bool contains = b.min.x <= box.min.x && b.min.y <= box.min.y && b.min.z <= box.min.z &&
                              b.max.x >= box.max.x && b.max.y >= box.max.y && b.max.z >= box.max.z;
        if (contains) return;
        b.min = {std::min(b.min.x, box.min.x), std::min(b.min.y, box.min.y), std::min(b.min.z, box.min.z)};
        b.max = {std::max(b.max.x, box.max.x), std::max(b.max.y, box.max.y), std::max(b.max.z, box.max.z)};
    }
}

// @func 0x00A75A20 BvhCursor::MinHeap::Push
void BvhCursor::MinHeap::Push(const BvhNode* node, float key) {
    slots.PushBack({node, key});
    for (int32_t i = slots.count - 1, parent = i / 2; parent != 0; i = parent, parent = i / 2) {
        if (!(slots.data[parent].key > slots.data[i].key)) break;
        std::swap(slots.data[parent], slots.data[i]);
    }
}

bool BvhCursor::MinHeap::PopMin(Entry& out) {
    if (slots.count <= 1) return false;
    out = slots.data[1];
    const int32_t last = --slots.count;
    slots.data[1] = slots.data[last];
    for (int32_t i = 1; 2 * i < last;) {
        int32_t child = 2 * i;
        if (child + 1 != last && !(slots.data[child].key < slots.data[child + 1].key)) child += 1;
        if (slots.data[child].key > slots.data[i].key) break;
        std::swap(slots.data[i], slots.data[child]);
        i = child;
    }
    return true;
}

// @func 0x0066D088 BvhCursor::Begin
void BvhCursor::Begin(const Vec3& p, const Bvh* tree, float radius) {
    point_0 = p;
    heap_C.slots = {};
    heap_C.slots.category = r8::g_rangeCategory;
    heap_C.slots.Reserve(100);
    heap_C.slots.PushBack({nullptr, radius});  // sentinel in slot 0
    // Squaring is skipped where it would overflow.
    radiusSq_1C = radius < 1.8446743e19f ? radius * radius : kFar;
    current_20 = nullptr;
    done_24 = false;

    const BvhNode* root = tree->root_0;
    if (!root) {
        done_24 = true;
        return;
    }
    const float dSq = small3::DistanceSqToBox(p, reinterpret_cast<const small3::Aabb&>(root->box_10));
    if (!(radiusSq_1C >= dSq)) {
        done_24 = true;
        return;
    }
    heap_C.Push(root, dSq);
    Next();
}

// @func 0x0066CE5C BvhCursor::Next
void BvhCursor::Next() {
    Entry top;
    while (heap_C.PopMin(top)) {
        if (top.key > radiusSq_1C) continue;
        const BvhNode* node = top.node;
        if (node->word_0 & 0x80000000u) {
            if (node->first_4) {
                current_20 = node;
                return;
            }
            continue;
        }
        for (int side = 0; side < 2; ++side) {
            const auto* child = side == 0 ? static_cast<const BvhNode*>(node->first_4) : node->second_8;
            const float dSq =
                small3::DistanceSqToBox(point_0, reinterpret_cast<const small3::Aabb&>(child->box_10));
            // NOTE: the original accepts the first child on equality but not the second.
            const bool within = side == 0 ? radiusSq_1C >= dSq : radiusSq_1C > dSq;
            if (within) heap_C.Push(child, dSq);
        }
    }
    done_24 = true;
}

// @func 0x0066C50C BvhPointCursor::Begin
void BvhPointCursor::Begin(const small::Vec4& query, const Bvh& tree) {
    point_0 = {query.x, query.y, query.z};
    tolerance_C = query.w;
    done_414 = false;
    stack_10[0] = tree.root_0;
    if (!tree.root_0) {
        top_410 = nullptr;  // NOTE: as in the original; Current() must not be used
        done_414 = true;
        return;
    }
    top_410 = &stack_10[1];
    Advance();
}

// @func 0x0066BBE4 BvhPointCursor::Advance
void BvhPointCursor::Advance() {
    while (top_410 > stack_10) {
        const BvhNode* node = *--top_410;
        if (node->word_0 & 0x80000000u) return;  // leaf: now current
        const int axis = static_cast<int>((node->word_0 >> 28) & 7);
        const float x = Component(point_0, axis);
        const auto* first = static_cast<const BvhNode*>(node->first_4);
        const BvhNode* second = node->second_8;
        if (x - Component(first->box_10.max, axis) < tolerance_C) *top_410++ = first;
        if (Component(second->box_10.min, axis) - x < tolerance_C) *top_410++ = second;
    }
    done_414 = true;
}

// ---- graph index ---------------------------------------------------------------------------

// @func 0x00617164 GraphIndex::Rebuild
void GraphIndex::Rebuild() {
    SpaceGraphs& space = *owner_0;
    PodArray<BvhItem> items;
    items.category = r8::g_rangeCategory;
    if (space.graphCount_18 > 0) items.Reserve(space.graphCount_18);

    for (int32_t i = 0; i < space.slotCount_1C; ++i) {
        Graph* graph = space.slots_20[i];
        if (!graph) continue;
        // Boxes are grown by the planner's connection distance, or when that is negative
        // by max(2 * context value, 5 * graph size).
        float margin = api::System().parts_8->Planner()->navgraphConnectionDist_28;
        if (!(margin >= 0.0f))
            margin = std::max(small2::GetCurrentContextValue() * 2.0f, graph->header_10->height_14 * 5.0f);
        small2::Box box = small2::ExpandBox(margin, graph->bounds_A4);
        items.PushBack({box, graph, nullptr});
    }

    if (tree_4) {
        tree_4->Clear();
        Heap().Free(tree_4);
    }
    auto* tree = static_cast<Bvh*>(Heap().Allocate(sizeof(Bvh), r8::g_rangeCategory));
    tree->Init();
    tree_4 = tree;
    tree->Build(items);

    for (int32_t i = 0; i < items.count; ++i)
        static_cast<Graph*>(items.data[i].payload_18)->leaf_BC = items.data[i].leaf_1C;
    items.Release();
}

// @func 0x00617520 GraphCursor::Begin
void GraphCursor::Begin(const Vec3& p, GraphIndex& index, float radius) {
    if (!index.owner_0->indexFrozen_4048 && index.pending_18 > 0) {
        index.pending_18 = 0;
        index.unindexed_8.count = 0;
        index.Rebuild();
    }
    tree_0.Begin(p, index.tree_4, radius);
    point_30 = p;
    extra_28 = &index.unindexed_8;
    extraIndex_2C = 0;
    radius_3C = radius;
    if (tree_0.done_24) SkipFarExtras();
}

void GraphCursor::SkipFarExtras() {
    while (extraIndex_2C < extra_28->count) {
        const Graph* graph = extra_28->data[extraIndex_2C];
        if (radius_3C >= small3::DistanceToBox(point_30,
                                               reinterpret_cast<const small3::Aabb&>(graph->bounds_A4)))
            return;
        ++extraIndex_2C;
    }
}

bool GraphCursor::AtEnd() const { return tree_0.done_24 && extraIndex_2C >= extra_28->count; }

const Graph* GraphCursor::Current() const {
    if (!tree_0.done_24) return static_cast<const Graph*>(tree_0.current_20->first_4);
    return extra_28->data[extraIndex_2C];
}

void GraphCursor::SetRadius(float radius) {
    radius_3C = radius;
    tree_0.radiusSq_1C = radius * radius;
}

void GraphCursor::Advance() {
    if (!tree_0.done_24) {
        tree_0.Next();
        if (!tree_0.done_24) return;
    } else {
        ++extraIndex_2C;
    }
    SkipFarExtras();
}

// @func 0x0061B25C FindClosestAreas
void FindClosestAreas(SpaceGraphs& space, const Vec3& p, const AreaFilter* filter, float radius,
                      int32_t limit, HeapArray<const Area*>& out) {
    NearestAreaQuery query{};
    query.filter_0 = filter;
    query.radius_4 = std::min(radius, 9.223372e18f);
    query.nearest_8.entries.category = r8::g_rangeCategory;
    query.nearest_8.limit_10 = limit;
    if (limit > 0) query.nearest_8.entries.Reserve(limit);

    GraphCursor cursor;
    cursor.Begin(p, space.index_4024, radius);
    while (!cursor.AtEnd()) {
        query.graph_20 = cursor.Current();
        query.graph_20->CollectNearestAreas(p, query);
        cursor.SetRadius(query.radius_4);
        cursor.Advance();
    }
    cursor.tree_0.heap_C.slots.Release();

    const PodArray<NearestEntry>& found = query.nearest_8.entries;
    out.Reserve(found.count);
    for (int32_t i = 0; i < found.count; ++i) out.PushBack(found.data[i].area);
    query.nearest_8.entries.Release();
}

// ---- region reachability ---------------------------------------------------------------

namespace {
bool RegionPasses(const RegionNode& n, const RegionLink& link, const RegionFilter& f) {
    const bool rejected = f.mode_0 == 0 ? (n.flags_10 & f.exclusion_4) != 0 : (f.exclusion_4 & ~n.flags_10) == 0;
    if (rejected) return false;
    if (n.inclusion_14 != 0 && (n.inclusion_14 & f.inclusion_8) == 0) return false;
    return link.open_4 || (link.mask_8 & f.linkMask_C) != 0;
}
}  // namespace

// @func 0x0065F288 RegionGraph::ReleaseNodes
void RegionGraph::ReleaseNodes() {
    for (int32_t i = 0; i < nodes_18.count; ++i) {
        if (!nodes_18.data[i]) continue;
        Heap().Free(nodes_18.data[i]->links_18);
        Heap().Free(nodes_18.data[i]);
    }
    nodes_18.Release();
}

// @func 0x0065F3CC RegionGraph::~RegionGraph
RegionGraph::~RegionGraph() {
    ReleaseNodes();
    // The original can also hand the nodes back to a pool it does not own; the graph always
    // has its own.
    pool_4->FreeChunks();
    Heap().Free(pool_4);
}

// @func 0x0065F77C RegionGraph::RegionGraph
RegionGraph::RegionGraph() {
    auto* pool = static_cast<NodePool*>(Heap().Allocate(sizeof(NodePool), 0));
    *pool = NodePool{sizeof(ListNode), 100, r13::g_wordArrayCategory, nullptr, nullptr, 0};
    pool_4 = poolAlias_8 = pool;
    sentinel_C = static_cast<ListNode*>(pool->Take());
    sentinel_C->prev_4 = sentinel_C->next_8 = sentinel_C;
    self_14 = this;
    nodes_18.category = r13::g_wordArrayCategory;
}

namespace {
bool RegionExcluded(const RegionNode& n, const RegionFilter& f) {
    return f.mode_0 == 0 ? (n.flags_10 & f.exclusion_4) != 0 : (f.exclusion_4 & ~n.flags_10) == 0;
}
}  // namespace

RegionNode* RegionGraph::NodeFor(uint32_t region) {
    while (nodes_18.count <= int32_t(region)) nodes_18.PushBack(nullptr);
    RegionNode*& node = nodes_18.data[region];
    if (!node) {
        // NOTE: category 0x011AD254 in the original.
        node = static_cast<RegionNode*>(Heap().Allocate(sizeof(RegionNode), r13::g_wordArrayCategory));
        *node = RegionNode{};
        node->owner_0 = self_14;
        node->stamp_4 = self_14->stamp_28;
        node->region_8 = region;
        node->flags_10 = 0xFFFF;
        node->linkCategory_24 = r13::g_wordArrayCategory;
    }
    return node;
}

// @func 0x0065FDA0 RegionGraph::IsRegionReachable
bool RegionGraph::IsRegionReachable(uint32_t from, uint32_t to, const RegionFilter* filter) {
    if (from == to) return true;
    const uint32_t stamp = ++stamp_28;
    // NOTE: the original wrote through a null start node when `from` was not a region.
    if (from > kMaxRegion) return false;
    RegionNode* start = NodeFor(from);
    RegionNode* target = to <= kMaxRegion ? NodeFor(to) : nullptr;

    int32_t capacity = 100;
    auto** queue = static_cast<RegionNode**>(Heap().Allocate(capacity * sizeof(RegionNode*), r13::g_wordArrayCategory));
    int32_t read = 0, end = 0;
    start->stamp_4 = stamp;
    queue[end++] = start;
    bool found = false;
    while (read != end && !found) {
        const RegionNode* node = queue[read++];
        const bool nodeExcluded = RegionExcluded(*node, *filter);
        for (int32_t i = 0; i < node->linkCount_1C; ++i) {
            const RegionLink& link = node->links_18[i];
            RegionNode* next = link.node_0;
            if (next->stamp_4 == stamp) continue;
            if (RegionExcluded(*next, *filter) && !nodeExcluded) continue;
            if (next->inclusion_14 != 0 && (next->inclusion_14 & filter->inclusion_8) == 0) continue;
            if (!link.open_4 && (link.mask_8 & filter->linkMask_C) == 0) continue;
            if (next == target) {
                found = true;
                break;
            }
            next->stamp_4 = stamp;
            queue[end++] = next;
            if (end >= capacity) {
                capacity *= 2;
                auto** grown = static_cast<RegionNode**>(Heap().Allocate(capacity * sizeof(RegionNode*), r13::g_wordArrayCategory));
                std::memcpy(grown, queue, end * sizeof(RegionNode*));
                Heap().Free(queue);
                queue = grown;
            }
        }
    }
    Heap().Free(queue);
    return found;
}

// @func 0x0065EFA4 RegionFlood::ExpandNext
void RegionFlood::ExpandNext() {
    const RegionNode* from = *read_C++;
    for (int32_t i = 0; i < from->linkCount_1C; ++i) {
        const RegionLink& link = from->links_18[i];
        RegionNode* to = link.node_0;
        if (to->stamp_4 == stamp_0 || !RegionPasses(*to, link, *filter_14)) continue;
        to->stamp_4 = stamp_0;
        *end_10++ = to;
        const int32_t used = static_cast<int32_t>(end_10 - begin_8);
        if (used < capacity_4) continue;
        // Full: double the queue, keeping the read and end positions.
        capacity_4 *= 2;
        auto** grown = static_cast<RegionNode**>(Heap().Allocate(capacity_4 * sizeof(RegionNode*), r13::g_wordArrayCategory));
        std::memcpy(grown, begin_8, used * sizeof(RegionNode*));
        const ptrdiff_t readAt = read_C - begin_8;
        Heap().Free(begin_8);
        begin_8 = grown;
        read_C = grown + readAt;
        end_10 = grown + used;
    }
}

// @func 0x0065F63C ReachabilitySearch::Init
void ReachabilitySearch::Init(RegionGraph* graph, uint32_t start, const RegionFilter* filter) {
    stamp_0 = ++graph->stamp_28;
    nodes_4 = &graph->nodes_18.data;
    if (start > kMaxRegion) {
        flood_8 = nullptr;
        return;
    }
    RegionNode* first = graph->nodes_18.data[start];
    auto* flood = static_cast<RegionFlood*>(Heap().Allocate(sizeof(RegionFlood), r13::g_wordArrayCategory));
    flood->stamp_0 = stamp_0;
    flood->capacity_4 = 100;
    flood->filter_14 = filter;
    auto** queue = static_cast<RegionNode**>(Heap().Allocate(100 * sizeof(RegionNode*), r13::g_wordArrayCategory));
    flood->begin_8 = flood->read_C = queue;
    flood->end_10 = queue + 1;
    queue[0] = first;
    first->stamp_4 = stamp_0;
    flood_8 = flood;
}

// @func 0x0065F508 ReachabilitySearch::IsReachable
bool ReachabilitySearch::IsReachable(uint32_t region) {
    if (!flood_8 || region == 0x3FFFF) return false;
    const RegionNode* target = (*nodes_4)[region];
    while (target->stamp_4 != stamp_0 && flood_8->read_C != flood_8->end_10 && *flood_8->read_C != target)
        flood_8->ExpandNext();
    return target->stamp_4 == stamp_0;
}

void ReachabilitySearch::Release() {
    if (flood_8) {
        Heap().Free(flood_8->begin_8);
        Heap().Free(flood_8);
    }
    flood_8 = nullptr;
}

// @func 0x00A6B5C0 ReachableNearestQuery::Visit
void ReachableNearestQuery::Visit(const Area& area, const Vec3& p) {
    const float reach = area.radius_1C + radius_4;
    if (LengthSq(Sub(p, area.center_10)) > reach * reach) return;
    if (!search_0->IsReachable(RegionOf(area))) return;
    const Vec3 closest = ClosestPointOnArea(area, p, nullptr);
    const float distance = std::sqrt(LengthSq(Sub(closest, p)));
    if (!(radius_4 >= distance)) return;
    nearest_8.Insert(&area, distance);
    if (nearest_8.entries.count == nearest_8.limit_10)
        radius_4 = std::min(radius_4, nearest_8.FarthestDistance());
}

// @func 0x006186F8 FindClosestReachableAreas
void FindClosestReachableAreas(SpaceGraphs& space, const Vec3& p, const Area& start, const RegionFilter* filter,
                               float radius, int32_t limit, HeapArray<const Area*>& out) {
    if (!space.regions_14) return;
    const uint32_t region = RegionOf(start);
    if (region > kMaxRegion) {
        async::ReportError("Unexpected error in GetClosestReachableAreas(). Please report.\n");
        return;
    }
    ReachabilitySearch search;
    search.Init(space.regions_14, region, filter);
    ReachableNearestQuery query{};
    query.search_0 = &search;
    query.radius_4 = std::min(radius, 9.223372e18f);
    query.nearest_8.entries.category = r8::g_rangeCategory;
    query.nearest_8.limit_10 = limit;
    if (limit > 0) query.nearest_8.entries.Reserve(limit);

    GraphCursor cursor;
    cursor.Begin(p, space.index_4024, radius);
    while (!cursor.AtEnd()) {
        query.graph_20 = cursor.Current();
        query.graph_20->CollectNearestAreas(p, query);
        cursor.SetRadius(query.radius_4);
        cursor.Advance();
    }
    cursor.tree_0.heap_C.slots.Release();

    const PodArray<NearestEntry>& found = query.nearest_8.entries;
    out.Reserve(found.count);
    for (int32_t i = 0; i < found.count; ++i) out.PushBack(found.data[i].area);
    query.nearest_8.entries.Release();
    search.Release();
}

namespace {
void GrowBox(small2::Box& b, const small2::Box& o) {
    b.min = {std::min(b.min.x, o.min.x), std::min(b.min.y, o.min.y), std::min(b.min.z, o.min.z)};
    b.max = {std::max(b.max.x, o.max.x), std::max(b.max.y, o.max.y), std::max(b.max.z, o.max.z)};
}
bool BoxesOverlap(const small2::Box& a, const small2::Box& b) {
    return a.min.x <= b.max.x && a.min.y <= b.max.y && a.min.z <= b.max.z &&
           a.max.x >= b.min.x && a.max.y >= b.min.y && a.max.z >= b.min.z;
}
}  // namespace

// @func 0x00615AB8 GraphIndex::Bounds
small2::Box GraphIndex::Bounds() const {
    // NOTE: seeded from the runtime "empty box" globals 0x011ADAB0 / 0x011ADAA4.
    small2::Box out{{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    if (tree_4->root_0) GrowBox(out, tree_4->root_0->box_10);
    for (int32_t i = 0; i < unindexed_8.count; ++i) GrowBox(out, unindexed_8.data[i]->bounds_A4);
    return out;
}

// @func 0x00618D48 CollectGraphsInBox
void CollectGraphsInBox(SpaceGraphs& space, const small2::Box& box, HeapArray<const Graph*>& out) {
    if (space.graphCount_18 == 0) return;
    const small2::Box all = space.index_4024.Bounds();
    const bool coversAll = box.min.x < all.min.x && box.min.y < all.min.y && box.min.z < all.min.z &&
                           box.max.x > all.max.x && box.max.y > all.max.y && box.max.z > all.max.z;
    if (coversAll) {
        for (int32_t i = 0; i < space.slotCount_1C; ++i)
            if (space.slots_20[i]) out.PushBack(space.slots_20[i]);
        return;
    }
    // Query the index with the box's bounding sphere, then test the boxes exactly.
    const Vec3 center{(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f,
                      (box.min.z + box.max.z) * 0.5f};
    const float dx = box.max.x - box.min.x, dy = box.max.y - box.min.y, dz = box.max.z - box.min.z;
    GraphCursor cursor;
    cursor.Begin(center, space.index_4024, std::sqrt(dx * dx + dy * dy + dz * dz) * 0.5f);
    while (!cursor.AtEnd()) {
        const Graph* graph = cursor.Current();
        if (BoxesOverlap(graph->bounds_A4, box)) out.PushBack(graph);
        cursor.Advance();
    }
    cursor.tree_0.heap_C.slots.Release();
}

namespace {
// Edge `i` of `area` stops movement: no neighbour, or one the filter does not allow.
bool IsBlockingEdge(const Area& area, uint32_t i, const AreaFilter& filter) {
    const Area* next = area.Edges()[i].link_0;
    if (!next) return true;
    if (next->IsDynamic()) {
        const uint32_t bits = next->ExcludeBits();
        const bool excluded = filter.mode_0 == 0 ? (filter.exclusion_4 & bits) != 0
                                                 : (filter.exclusion_4 & ~bits) == 0;
        if (excluded) return true;
    }
    return next->includeBits_24 != 0 && (filter.inclusion_8 & next->includeBits_24) == 0;
}
// Shared tail of the wall tests: every blocking edge of every area near the query sphere
// is clipped against the convex volume `planes`; any surviving piece means a wall inside.
bool NoBlockingEdgeInside(SpaceGraphs& space, const small2::Box& bounds, const Vec3& center,
                          float radius, const r13::Plane* planes, int32_t planeCount,
                          const AreaFilter& filter) {
    HeapArray<const Graph*> graphs;
    graphs.category = r13::g_wordArrayCategory;
    CollectGraphsInBox(space, bounds, graphs);
    bool clear = true;
    for (int32_t g = 0; g < graphs.count && clear; ++g) {
        AreaTreeIterator it;
        it.Begin(center, radius, *graphs.data[g]);
        for (; clear && !it.Finished(); it.Advance()) {
            const Area& area = *it.Current();
            const uint32_t n = area.EdgeCount();
            for (uint32_t i = 0; i < n; ++i) {
                if (!IsBlockingEdge(area, i, filter)) continue;
                if (r13::SegmentInsidePlanes(area.Corner(i), area.Corner((i + 1) % n), planes,
                                             planeCount, -1)) {
                    clear = false;
                    break;
                }
            }
        }
    }
    r8::Memory().Free(graphs.data);
    return clear;
}
}  // namespace

// @func 0x0061F040 IsBoxClearOfWalls
bool IsBoxClearOfWalls(SpaceGraphs& space, const Vec3& center, const small3::QuatWxyz& rotation,
                       const Vec3& size, const AreaFilter& filter) {
    const Vec3 half{size.x * 0.5f, size.y * 0.5f, size.z * 0.5f};
    const small3::Aabb local{{-half.x, -half.y, -half.z}, half};
    small3::Mat44 placement;
    small3::BuildTransform(placement, rotation, center);
    const small3::Aabb world = small3::TransformAabb(local, placement);

    small3::PlaneEq boxPlanes[6];
    small3::BuildBoxPlanes(local, placement, boxPlanes);
    r13::Plane planes[6];
    for (int k = 0; k < 6; ++k) planes[k] = {boxPlanes[k].normal, boxPlanes[k].d};
    const float radius = std::sqrt(half.x * half.x + half.y * half.y + half.z * half.z);

    return NoBlockingEdgeInside(space, reinterpret_cast<const small2::Box&>(world), center, radius, planes, 6, filter);
}

// @func 0x0061E52C IsPrismClearOfWalls
bool IsPrismClearOfWalls(SpaceGraphs& space, const Vec3 tri[3], float thickness,
                         const AreaFilter& filter) {
    auto sub = [](const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; };
    auto cross = [](const Vec3& a, const Vec3& b) {
        return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    };
    auto dot = [](const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    auto normalize = [&](const Vec3& v) {
        const float len = std::sqrt(dot(v, v));
        if (len - 1.0842022e-19f < 0.0f) return Vec3{0.0f, 0.0f, 0.0f};
        return Vec3{v.x / len, v.y / len, v.z / len};
    };

    const Vec3 n = normalize(cross(sub(tri[1], tri[0]), sub(tri[2], tri[0])));
    const float h = thickness * 0.5f;
    const Vec3 offset{n.x * h, n.y * h, n.z * h};

    small2::Box bounds{{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    for (int k = 0; k < 3; ++k) {
        const Vec3 top{tri[k].x + offset.x, tri[k].y + offset.y, tri[k].z + offset.z};
        const Vec3 bottom = sub(tri[k], offset);
        GrowBox(bounds, small2::Box{top, top});
        GrowBox(bounds, small2::Box{bottom, bottom});
    }

    // Three inward side planes, then the two caps.
    r13::Plane planes[5];
    for (int k = 0; k < 3; ++k) {
        const Vec3 side = normalize(cross(n, sub(tri[(k + 1) % 3], tri[k])));
        planes[k] = {side, dot(side, tri[k])};
    }
    const Vec3 top{tri[0].x + offset.x, tri[0].y + offset.y, tri[0].z + offset.z};
    planes[3] = {{-n.x, -n.y, -n.z}, -dot(n, top)};
    planes[4] = {n, dot(n, sub(tri[0], offset))};

    const Vec3 center{(bounds.min.x + bounds.max.x) * 0.5f, (bounds.min.y + bounds.max.y) * 0.5f,
                      (bounds.min.z + bounds.max.z) * 0.5f};
    const Vec3 diag = sub(bounds.max, bounds.min);
    return NoBlockingEdgeInside(space, bounds, center, std::sqrt(dot(diag, diag)) * 0.5f, planes, 5,
                                filter);
}

float g_closestAreaSearchRadius = kFar;

// @func 0x0066562C AreaTraversalClass
uint32_t AreaTraversalClass(const Area& area, const AreaFilter& filter) {
    const uint32_t excluded = area.ExcludeBits();
    const bool hit = filter.mode_0 == 0 ? (filter.exclusion_4 & excluded) != 0
                                        : (filter.exclusion_4 & ~excluded) == 0;
    uint32_t cls = 1;
    if (hit) {
        if (area.IsDynamic()) return 0xFFFFFFFFu;
        cls = (area.shape_2C >> 16) & 0xF;
    }
    if (area.includeBits_24 != 0 && (filter.inclusion_8 & area.includeBits_24) == 0) return 0xFFFFFFFFu;
    return std::max(cls, (area.shape_2C >> 20) & 0xF);
}

namespace {
bool HasSubAreas(const Area* a) { return a && a->subAreas_4 && a->subAreas_4->count_0 != 0; }
float Component(const Vec3& v, uint32_t axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }
}  // namespace

const Area* AreaTreeIterator::OwnerArea() const {
    if (!dynamicPhase_428)
        return area::StaticAreaAt(graph_10->areaBase_8, (*top_424)->word_0 & 0x7FFFFFFFu);
    if (subAreas_42C.owner_4 < subAreas_42C.owners_0->count_68)
        return static_cast<const Area*>(subAreas_42C.owners_0->data_64[subAreas_42C.owner_4]);
    return nullptr;
}

// @func 0x00615220 AreaTreeIterator::Current
const Area* AreaTreeIterator::Current() const {
    const Area* area = OwnerArea();
    return HasSubAreas(area) ? subAreas_42C.current_8 : area;
}

bool AreaTreeIterator::Finished() const {
    return dynamicPhase_428 && subAreas_42C.owner_4 >= subAreas_42C.owners_0->count_68;
}

bool AreaTreeIterator::PopToLeaf() {
    while (top_424 > stack_24) {
        --top_424;
        const AreaTreeNode* node = *top_424;
        if (node->word_0 & 0x80000000u) return true;  // top now names this leaf
        const float p = Component(localPoint_14, (node->word_0 >> 28) & 7);
        const auto* second = reinterpret_cast<const AreaTreeNode*>(
            reinterpret_cast<const uint8_t*>(node) + (node->word_0 & 0x0FFFFFFFu));
        if (p - node->firstMax_4 < localRadius_20) *top_424++ = node + 1;
        if (node->secondMin_8 - p < localRadius_20) *top_424++ = second;
    }
    return false;
}

void AreaTreeIterator::EnterSubAreas(const Area* owner) {
    if (!HasSubAreas(owner)) return;
    subAreas_42C.count_C = owner->subAreas_4->count_0;
    subAreas_42C.current_8 = owner->subAreas_4->First();
    subAreas_42C.index_10 = 0;
}

bool AreaTreeIterator::Step() {
    const Area* owner = OwnerArea();
    if (HasSubAreas(owner)) {
        subAreas_42C.current_8 = subAreas_42C.current_8->NextSubArea();
        if (++subAreas_42C.index_10 != subAreas_42C.count_C) return true;
    }
    if (!dynamicPhase_428) {
        if (PopToLeaf()) {
            EnterSubAreas(OwnerArea());
            return true;
        }
        dynamicPhase_428 = true;  // tree done: continue with the dynamic areas
    } else if (subAreas_42C.owner_4 < subAreas_42C.owners_0->count_68) {
        ++subAreas_42C.owner_4;
    }
    if (Finished()) return false;
    EnterSubAreas(OwnerArea());
    return true;
}

static bool TouchesSphere(const Area& a, const Vec3& p, float radius) {
    const float dx = a.center_10.x - p.x, dy = a.center_10.y - p.y, dz = a.center_10.z - p.z;
    return a.radius_1C + radius >= std::sqrt(dx * dx + dy * dy + dz * dz);
}

// @func 0x0061DD64 AreaTreeIterator::Advance
void AreaTreeIterator::Advance() {
    while (Step()) {
        if (TouchesSphere(*Current(), point_0, radius_C)) return;
    }
}

// @func 0x0061E1C8 AreaTreeIterator::Begin
void AreaTreeIterator::Begin(const Vec3& p, float radius, const Graph& graph) {
    point_0 = p;
    radius_C = radius;
    graph_10 = &graph;
    localPoint_14 = small3::TransformPoint(graph.tree_18.toLocal_C, p);
    localRadius_20 = radius;
    dynamicPhase_428 = false;
    stack_24[0] = graph.tree_18.root_4;
    top_424 = stack_24 + 1;
    const bool haveLeaf = PopToLeaf();
    subAreas_42C.owners_0 = &graph.dynamicAreas_64;
    subAreas_42C.owner_4 = 0;
    subAreas_42C.current_8 = nullptr;
    subAreas_42C.count_C = 0;
    subAreas_42C.index_10 = 0;
    if (!haveLeaf) dynamicPhase_428 = true;
    if (Finished()) return;
    EnterSubAreas(OwnerArea());
    if (!TouchesSphere(*Current(), point_0, radius_C)) Advance();
}

// @func 0x006150D4 GraphAreaCursor::EnterSubAreas
void GraphAreaCursor::EnterSubAreas() {
    const Area* area;
    if (static_0 < staticEnd_4) {
        area = static_0;
    } else {
        if (dynamicIndex_10 >= dynamic_C->count_68) return;
        area = static_cast<const Area*>(dynamic_C->data_64[dynamicIndex_10]);
    }
    const area::AreaList* list = area->subAreas_4;
    if (list && static_cast<int32_t>(list->count_0) > 0) {
        sub_14 = list->First();
        subCount_18 = list->count_0;
    } else {
        sub_14 = nullptr;
        subCount_18 = 0;
    }
    subIndex_1C = 0;
}

// @func 0x006176A0 GraphAreaCursor::Advance
void GraphAreaCursor::Advance() {
    auto owner = [this]() -> const Area* {
        if (static_0 < staticEnd_4) return static_0;
        if (dynamicIndex_10 >= dynamic_C->count_68) return nullptr;
        return static_cast<const Area*>(dynamic_C->data_64[dynamicIndex_10]);
    };
    auto hasSubAreas = [](const Area* a) { return a->subAreas_4 && a->subAreas_4->count_0 != 0; };

    // Still inside the current owner's sub-areas?
    if (const Area* current = owner(); current && hasSubAreas(current)) {
        ++subIndex_1C;
        sub_14 = sub_14->NextSubArea();
        if (subIndex_1C != subCount_18) return;
    }
    // Next owner.
    if (static_0 < staticEnd_4)
        static_0 = static_0->NextStatic();
    else
        ++dynamicIndex_10;
    const Area* next = owner();
    if (!next) return;  // finished
    const area::AreaList* list = next->subAreas_4;
    if (list && static_cast<int32_t>(list->count_0) > 0) {
        sub_14 = list->First();
        subCount_18 = list->count_0;
    } else {
        sub_14 = nullptr;
        subCount_18 = 0;
    }
    subIndex_1C = 0;
}

float g_besideLineMinCosine = -0.34202012f;

// @func 0x0061FA90 BothEndsBesideLine
bool BothEndsBesideLine(const Vec3 line[2], const Vec3 segment[2], const Vec3& up) {
    auto sub = [](const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; };
    auto dot = [](const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    auto normalized = [&](const Vec3& v) {
        const float len = std::sqrt(dot(v, v));
        const float inv = len - 1.0842022e-19f >= 0.0f ? 1.0f / len : 0.0f;
        return Vec3{v.x * inv, v.y * inv, v.z * inv};
    };
    const Vec3 dir = normalized(sub(line[1], line[0]));
    const Vec3 side = normalized({dir.y * up.z - dir.z * up.y, dir.z * up.x - dir.x * up.z, dir.x * up.y - dir.y * up.x});
    auto beside = [&](const Vec3& p) {
        Vec3 v = sub(p, line[0]);
        const float along = dot(dir, v);
        v = normalized({v.x - dir.x * along, v.y - dir.y * along, v.z - dir.z * along});
        return dot(side, v) >= g_besideLineMinCosine;
    };
    return beside(segment[0]) && beside(segment[1]);
}

// @func 0x006577C4 AreaBounds
small2::Box AreaBounds(const Area& area) {
    small2::Box box{{kFar, kFar, kFar}, {-kFar, -kFar, -kFar}};
    for (uint32_t i = 0; i < area.EdgeCount(); ++i) {
        const Vec3& c = area.Corner(i);
        box.min = {std::min(box.min.x, c.x), std::min(box.min.y, c.y), std::min(box.min.z, c.z)};
        box.max = {std::max(box.max.x, c.x), std::max(box.max.y, c.y), std::max(box.max.z, c.z)};
    }
    return box;
}

// @func 0x0066851C MaxDistanceFrom
float MaxDistanceFrom(const Vec3* points, int32_t count, const Vec3& center) {
    float maxSq = 0.0f;
    for (int32_t i = 0; i < count; ++i) maxSq = std::max(maxSq, LengthSq(Sub(points[i], center)));
    return std::sqrt(maxSq);
}

namespace {
SpaceGraphs* LayerGraphs(const area::PlanLayerTable& graphs, uint32_t layer) {
    if (layer > 31) return nullptr;
    return graphs.layers_8[layer];
}
}  // namespace

SpaceGraphs* GraphsOfLayer(const area::PlanLayerTable& graphs, uint32_t layer) {
    return LayerGraphs(graphs, layer);
}

// @func 0x0061B6E0 FindClosestAreasInLayer
void FindClosestAreasInLayer(const area::PlanLayerTable& graphs, const Vec3& localPos, uint32_t layer,
                             const AreaFilter* filter, float radius, int32_t limit,
                             HeapArray<const Area*>& out) {
    if (SpaceGraphs* g = LayerGraphs(graphs, layer)) FindClosestAreas(*g, localPos, filter, radius, limit, out);
}

// @func 0x0061B71C FindClosestArea
const Area* FindClosestArea(SpaceGraphs& layer, const Vec3& p, const AreaFilter* filter, float radius) {
    HeapArray<const Area*> found;
    found.category = r13::g_wordArrayCategory;
    FindClosestAreas(layer, p, filter, radius, 1, found);
    const Area* closest = found.count != 0 ? found.data[0] : nullptr;
    if (found.data) r8::Memory().Free(found.data);
    return closest;
}

// @func 0x0061C4A0 FindClosestAreaInLayer
const Area* FindClosestAreaInLayer(const area::PlanLayerTable& graphs, const Vec3& localPos, uint32_t layer,
                                   const AreaFilter* filter) {
    SpaceGraphs* g = LayerGraphs(graphs, layer);
    return g ? FindClosestArea(*g, localPos, filter, g_closestAreaSearchRadius) : nullptr;
}

// @func 0x00618C18 FindClosestReachableAreasInLayer
void FindClosestReachableAreasInLayer(const area::PlanLayerTable& graphs, const Vec3& p, const Area& start,
                                      const RegionFilter* filter, float radius, int32_t limit,
                                      HeapArray<const Area*>& out) {
    if (SpaceGraphs* g = LayerGraphs(graphs, start.PlanLayer())) FindClosestReachableAreas(*g, p, start, filter, radius, limit, out);
}

// @func 0x00616C30 InitLayerGraphs
void InitLayerGraphs(SpaceGraphs* layer, const navpower::Space* space, uint32_t field4) {
    layer->space_0 = space;
    layer->field_4 = field4;
    layer->radius_8 = layer->stepHeight_C = layer->height_10 = 0.0f;
    layer->graphCount_18 = 0;
    layer->slotCount_1C = 0;
    layer->searchWorkspace_4020 = nullptr;
    GraphIndex& index = layer->index_4024;
    index.owner_0 = nullptr;
    index.unindexed_8 = {};
    index.unindexed_8.category = r13::g_wordArrayCategory;
    index.pending_18 = 0;
    index.version_1C[0] = index.version_1C[1] = 0;
    layer->indexFrozen_4048 = false;
    auto* tree = static_cast<Bvh*>(Heap().Allocate(sizeof(Bvh), r13::g_wordArrayCategory));
    tree->Init();
    index.tree_4 = tree;
    void* regions = Heap().Allocate(sizeof(RegionGraph), r8::g_listCategory);  // NOTE: category 0x011AD254
    layer->regions_14 = new (regions) RegionGraph();
    for (Graph*& slot : layer->slots_20) slot = nullptr;
    index.owner_0 = layer;
    layer->searchWorkspace_4020 = r22::CreateSearchWorkspace(layer);
}

// NOTE: the original function item also holds the planner TU's static initialiser.
// @func 0x00617BB8 SpaceGraphs::Release
void SpaceGraphs::Release() {
    delete searchWorkspace_4020;
    searchWorkspace_4020 = nullptr;
    if (regions_14) {
        regions_14->~RegionGraph();
        Heap().Free(regions_14);
    }
    regions_14 = nullptr;
    if (index_4024.tree_4) {
        index_4024.tree_4->Clear();
        Heap().Free(index_4024.tree_4);
    }
    index_4024.tree_4 = nullptr;
    Heap().Free(index_4024.unindexed_8.data);
    index_4024.unindexed_8.data = nullptr;
    index_4024.unindexed_8.count = index_4024.unindexed_8.capacity = 0;
}

// @func 0x00627D08 IsAreaReachableFromArea
bool IsAreaReachableFromArea(const area::PlanLayerTable& graphs, const Area* from, const Area* to,
                             const RegionFilter* filter) {
    if (!from || !to) return false;
    if (from->PlanLayer() != to->PlanLayer()) {
        async::ReportError(
            "IsAreaReachableFromArea does not work between different layers. (Called with layer=%d and layer=%d.)\n",
            from->PlanLayer(), to->PlanLayer());
        return false;
    }
    SpaceGraphs* layer = LayerGraphs(graphs, to->PlanLayer());
    if (!layer) return false;
    const uint32_t a = RegionOf(*from), b = RegionOf(*to);
    if (a == b) return true;
    return layer->regions_14->IsRegionReachable(a, b, filter);
}

// @func 0x00618C5C FindClosestReachableArea
const Area* FindClosestReachableArea(const area::PlanLayerTable& graphs, const Vec3& p, const Area* start,
                                     const RegionFilter* filter) {
    if (!start) return nullptr;
    SpaceGraphs* g = LayerGraphs(graphs, start->PlanLayer());
    if (!g) return nullptr;
    HeapArray<const Area*> found;
    found.category = r13::g_wordArrayCategory;
    FindClosestReachableAreas(*g, p, *start, filter, g_closestAreaSearchRadius, 1, found);
    const Area* closest = found.count != 0 ? found.data[0] : nullptr;
    if (found.data) r8::Memory().Free(found.data);
    return closest;
}

template struct PodArray<BvhItem>;
template struct PodArray<r23::HeadingArc>;
template struct PodArray<r23::HeadingSample>;
template struct PodArray<r23::RvoConeRecord>;
template struct PodArray<r23::RvoProbeRecord>;
template struct PodArray<small::Vec3>;
template struct PodArray<PodWords<2>>;
template struct PodArray<r23::KeyedMinHeapSlot>;  // A* open list
template struct PodArray<PodWords<3>>;
template struct PodArray<PodWords<4>>;
template struct PodArray<PodWords<6>>;
template struct PodArray<PodWords<7>>;
template struct PodArray<PodWords<9>>;
template struct PodArray<PodWords<10>>;
template struct PodArray<PodWords<13>>;
template struct PodArray<navpower::ArrivalRecord>;  // Mover::arrivals_474
template struct PodArray<NearestEntry>;
template struct PodArray<edgewalk::WalkRecord>;
template struct PodArray<const area::Area*>;
template struct PodArray<area::Area*>;  // island / obstacle area lists
template struct PodArray<r23::LinkType*>;  // link types touched by an obstacle
template struct PodArray<r23::LinkHalf*>;  // LinkType::links_C
template struct PodArray<r30::ClipPlane>;  // obstacle carving regions
template struct PodArray<r23::DeferringBehaviorObject::HeldRef>;
template struct PodArray<Mover*>;
template struct PodArray<navpower::LoadedResource*>;  // ResourceManager
template struct PodArray<r26::LocalCorner>;
template struct PodArray<spaces::Trackable*>;
template struct PodArray<sap::Box*>;
template struct PodArray<sap::Endpoint>;
template struct PodArray<sap::Body*>;
template struct PodArray<sap::SpaceNavigators*>;
template struct PodArray<r23::NavigatorGoal*>;
template struct PodArray<r23::PathStep>;
template struct PodArray<uint32_t>;
template struct PodArray<SplitPoint>;  // EdgeSegment::splits_2C
template struct PodArray<r23::WeakProxy*>;
template struct PodArray<PlaneCrossing*>;
template struct PodArray<obstacles::Obstacle*>;  // OwnedRecord::obstacles_24  // CutByPlane
template struct PodArray<CrossingSpan>;
template struct PodArray<r23::PathLink>;
template struct PodArray<r23::MoverRegistry*>;  // MoverSettings::registries_4
template struct PodArray<paths::PathLegSpec>;  // polyline path planning
template struct PodArray<paths::PathLeg>;      // PolylinePath::legs_C
template struct PodArray<r23::PathMarker>;
template struct PodArray<r23::SteeringObstacle>;
template struct PodArray<r23::OwnedObject*>;
template struct PodArray<TrackingRecord*>;
template struct PodArray<area::Area::Edge*>;  // ImportAreasIntoMesh
template struct PodArray<EdgePair>;
template struct PodArray<OwnedRecord*>;
template struct PodArray<PointNode*>;
template struct PodArray<RegionBridge>;

}  // namespace navpower::spatial

namespace navpower::area {

// @func 0x00618584 Graph::CollectNearestAreas
void Graph::CollectNearestAreas(const small::Vec3& p, spatial::NearestAreaQuery& query) const {
    spatial::CollectNearestIn(*this, p, query);
}
// @func 0x006178D4 Graph::CollectNearestAreas
void Graph::CollectNearestAreas(const small::Vec3& p, spatial::ReachableNearestQuery& query) const {
    spatial::CollectNearestIn(*this, p, query);
}

}  // namespace navpower::area
namespace navpower::spatial { template struct PodArray<r23::FreeWedge>; }
