// The half-edge mesh used when obstacles are carved into a nav graph: set-up, tear-down,
// face building and the stitching of hole cycles into their outer face.
#include <cfloat>
#include <cstring>
#include <new>
#include <vector>

#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::spatial {

namespace {

constexpr uint32_t kVertexRemoved = 0x04000000u;  // PointNode::flags_18
constexpr uint32_t kEdgeRemoved = 0x10u;          // TrackingRecord::flags_48
constexpr uint32_t kEdgeNoFace = 0x800u;
constexpr uint32_t kEdgeStitch = 0x4000u;
constexpr uint32_t kFaceRemoved = 0x40000000u;    // OwnedRecord::flags_34

NodePool* NewPool(uint32_t elementSize, uint32_t perChunk) {
    void* mem = r8::Memory().Allocate(sizeof(NodePool), r13::g_wordArrayCategory);
    auto* pool = static_cast<NodePool*>(mem);
    reinterpret_cast<small::RangeRecord*>(pool)->Init(elementSize, perChunk, r13::g_wordArrayCategory);
    return pool;
}

void FreePool(NodePool* pool) {
    if (!pool) return;
    reinterpret_cast<r8::HeapChain*>(pool)->FreeAll();
    r8::Memory().Free(pool);
}

// Unlinks the head node of a pooled list (next_0 / prev_4 links) and puts it on the pool's
// free list.
template <typename Node>
Node* PopToPool(Node*& head, NodePool* pool) {
    Node* node = head;
    head = node->next_0;
    if (node->prev_4) node->prev_4->next_0 = node->next_0;
    if (node->next_0) node->next_0->prev_4 = node->prev_4;
    return node;
}

void ReturnToPool(void* node, NodePool* pool) {
    *static_cast<void**>(node) = pool->freeList_10;
    pool->freeList_10 = node;
}

const Vec3& VertexPoint(const TrackingRecord* edge) { return static_cast<const PointNode*>(edge->head_8)->point_8; }

}  // namespace

// @func 0x0065B6A8 HalfEdgeMesh::Init
void HalfEdgeMesh::Init() {
    points_18 = {};
    points_18.category = r13::g_wordArrayCategory;
    vertices_0 = nullptr;
    edges_4 = nullptr;
    faces_8 = nullptr;
    points_18.Reserve(20);
    vertexPool_C = NewPool(sizeof(PointNode), 75);
    edgePool_10 = NewPool(sizeof(TrackingRecord), 200);
    facePool_14 = NewPool(sizeof(OwnedRecord), 50);
}

// @func 0x0065C638 HalfEdgeMesh::Destroy
void HalfEdgeMesh::Destroy() {
    while (vertices_0) {
        PointNode* v = PopToPool(vertices_0, vertexPool_C);
        v->flags_18 |= kVertexRemoved;
        ReturnToPool(v, vertexPool_C);
    }
    FreePool(vertexPool_C);
    while (edges_4) {
        TrackingRecord* e = PopToPool(edges_4, edgePool_10);
        e->flags_48 |= kEdgeRemoved;
        ReturnToPool(e, edgePool_10);
    }
    FreePool(edgePool_10);
    while (faces_8) {
        OwnedRecord* f = PopToPool(faces_8, facePool_14);
        f->flags_34 |= kFaceRemoved;
        f->items_24.Release();
        ReturnToPool(f, facePool_14);
    }
    FreePool(facePool_14);
    points_18.Release();
}

// @func 0x0065BE5C HalfEdgeMesh::BuildFaces
void HalfEdgeMesh::BuildFaces() {
    auto& faces = *reinterpret_cast<OwnedRecordList*>(this);
    for (TrackingRecord* edge = edges_4; edge; edge = edge->next_0) {
        if ((edge->flags_48 & kEdgeNoFace) || edge->face_10) continue;
        OwnedRecord* face = faces.Add(edge);
        TrackingRecord* e = edge;
        do {
            e->face_10 = face;
            e = e->prev_14;
        } while (e != edge);

        face->field_C = 0;
        face->vector_10 = {0, 0, 0};
        e = edge;
        do {
            if (e->face_1C) {
                face->field_C = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(e->face_1C));
                std::memcpy(&face->vector_10, e->vector_20, sizeof face->vector_10);
                break;
            }
            e = e->prev_14;
        } while (e != edge);

        face->field_20 = 0;
        e = edge;
        do {
            if (e->field_44) {
                face->field_20 = e->field_44;
                break;
            }
            e = e->prev_14;
        } while (e != edge);
    }
}

// @func 0x0065BAA8 HalfEdgeMesh::ConnectCycles
void HalfEdgeMesh::ConnectCycles(const PodArray<EdgePair>& pairs, PodArray<TrackingRecord*>& added) {
    for (int32_t i = 0; i < pairs.count; ++i) {
        TrackingRecord* const a = pairs.data[i].first;
        TrackingRecord* const b = pairs.data[i].second;
        float best = FLT_MAX;
        TrackingRecord* from = nullptr;
        TrackingRecord* to = nullptr;
        TrackingRecord* ea = a;
        do {
            const Vec3& p = VertexPoint(ea);
            TrackingRecord* eb = b;
            do {
                const Vec3& q = VertexPoint(eb);
                const float dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
                const float d = dx * dx + dy * dy + dz * dz;
                if (d < best) {
                    best = d;
                    from = ea;
                    to = eb;
                }
                eb = eb->prev_14;
            } while (eb != b);
            ea = ea->prev_14;
        } while (ea != a);

        TrackingRecord* outA = nullptr;
        TrackingRecord* outB = nullptr;
        r23::InsertDiagonal(EdgeList(), from, to, &outA, &outB);
        for (TrackingRecord* e : {outA, outB}) {
            e->flags_48 |= kEdgeStitch;
            e->face_1C = b->face_1C;
            e->face_10 = a->face_10;
            std::memcpy(e->vector_20, b->vector_20, sizeof e->vector_20);
        }
        added.PushBack(outA);
    }
}

namespace {

// The vertex stops using `edge` as its incoming edge (the next candidate around it, or none).
void DetachFromVertex(TrackingRecord* edge) {
    auto* vertex = static_cast<PointNode*>(edge->head_8);
    if (vertex->edge_14 != edge) return;
    TrackingRecord* other = edge->next_18->twin_C;
    vertex->edge_14 = other == edge ? nullptr : other;
}

void SetCycleFace(TrackingRecord* start, OwnedRecord* face) {
    TrackingRecord* e = start;
    do {
        e->face_10 = face;
        e = e->prev_14;
    } while (e != start);
}

}  // namespace

// @func 0x0065C08C HalfEdgeMesh::UnlinkEdgePair
void HalfEdgeMesh::UnlinkEdgePair(TrackingRecord* edge, PodArray<OwnedRecord*>& removedFaces) {
    TrackingRecord* const twin = edge->twin_C;
    DetachFromVertex(edge);
    DetachFromVertex(twin);

    OwnedRecord* face = edge->face_10;
    OwnedRecord* const other = twin->face_10;
    if (face && other && face != other) {
        // The twin's face is absorbed.
        for (TrackingRecord* e = edges_4; e; e = e->next_0)
            if (e->face_10 == other) e->face_10 = face;
        removedFaces.PushBack(other);
        if (faces_8 == other) faces_8 = other->next_0;
        if (other->prev_4) other->prev_4->next_0 = other->next_0;
        if (other->next_0) other->next_0->prev_4 = other->prev_4;
        other->flags_34 |= kFaceRemoved;
        other->items_24.Release();
        ReturnToPool(other, facePool_14);
    } else if (!face && other) {
        SetCycleFace(edge, other);
        face = other;
    } else if (face && !other) {
        SetCycleFace(twin, face);
    }

    // The face's own edge must not be one of the pair.
    if (face && face->owner_8) {
        if (face->owner_8 == edge)
            face->owner_8 = edge->next_18 == twin ? edge->prev_14 : edge->next_18;
        else if (face->owner_8 == twin)
            face->owner_8 = twin->next_18 == edge ? twin->prev_14 : twin->next_18;
    }

    edge->next_18->prev_14 = twin->prev_14;
    edge->prev_14->next_18 = twin->next_18;
    twin->next_18->prev_14 = edge->prev_14;
    twin->prev_14->next_18 = edge->next_18;
}

// @func 0x0065C510 HalfEdgeMesh::RemoveEdgePair
void HalfEdgeMesh::RemoveEdgePair(TrackingRecord* edge, PodArray<OwnedRecord*>& removedFaces) {
    TrackingRecord* const twin = edge->twin_C;
    UnlinkEdgePair(edge, removedFaces);
    for (TrackingRecord* e : {edge, twin}) {
        if (edges_4 == e) edges_4 = e->next_0;
        if (e->prev_4) e->prev_4->next_0 = e->next_0;
        if (e->next_0) e->next_0->prev_4 = e->prev_4;
        e->flags_48 |= kEdgeRemoved;
        ReturnToPool(e, edgePool_10);
    }
}

// @func 0x00664098 HalfEdgeMesh::SplitIntoConvex
bool HalfEdgeMesh::SplitIntoConvex(OwnedRecord* face, const Vec3& normal, PodArray<TrackingRecord*>& added) {
    constexpr uint32_t kNoDiagonal = 0x10000000u;      // vertex flag
    constexpr uint32_t kConstrained = 0xFFF04000u;     // edge flags that pin a corner
    constexpr uint32_t kTwinConstrained = 0xFFF00000u;
    std::vector<OwnedRecord*> pending{face};
    while (!pending.empty()) {
        OwnedRecord* const current = pending.back();
        pending.pop_back();
        bool stuck = false;
        bool split = false;
        auto* const first = static_cast<TrackingRecord*>(current->owner_8);
        TrackingRecord* corner = first;
        do {
            const auto* vertex = static_cast<const PointNode*>(corner->head_8);
            if (!(vertex->flags_18 & kNoDiagonal)) {
                const TrackingRecord* next = corner->next_18;
                const Vec3& n = VertexPoint(next);
                const Vec3& p = vertex->point_8;
                const Vec3& t = VertexPoint(corner->twin_C);
                const Vec3 a{t.x - n.x, t.y - n.y, t.z - n.z};
                const Vec3 b{p.x - n.x, p.y - n.y, p.z - n.z};
                const Vec3 c{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
                const bool reflex = c.x * normal.x + c.y * normal.y + c.z * normal.z > 0.0f;
                const bool pinned = (corner->flags_48 & kConstrained) || (corner->twin_C->flags_48 & kTwinConstrained) ||
                                    (next->flags_48 & kConstrained) || (next->twin_C->flags_48 & kTwinConstrained);
                if (reflex && pinned) {
                    stuck = true;
                    if (TrackingRecord* partner = r23::FindDiagonalPartner(corner, normal)) {
                        TrackingRecord* outA = nullptr;
                        TrackingRecord* outB = nullptr;
                        OwnedRecord* piece = r23::SplitFace(EdgeList(), corner, partner, &outA, &outB);
                        pending.push_back(current);
                        pending.push_back(piece);
                        added.PushBack(outA);
                        split = true;
                        break;
                    }
                }
            }
            corner = corner->prev_14;
        } while (corner != static_cast<TrackingRecord*>(current->owner_8));
        if (!split && stuck) return true;
    }
    return false;
}

// @func 0x006644BC HalfEdgeMesh::SplitFacesIntoConvex
bool HalfEdgeMesh::SplitFacesIntoConvex(PodArray<TrackingRecord*>& added) {
    std::vector<OwnedRecord*> faces;
    faces.reserve(20);
    for (OwnedRecord* f = faces_8; f; f = f->next_0) faces.push_back(f);
    for (OwnedRecord* f : faces) {
        const Vec3 normal = f->vector_10;
        if (SplitIntoConvex(f, normal, added)) return true;
    }
    return false;
}

namespace {

// Corner at `vertex` between the edge arriving from `before` and the one leaving to `after`
// turns against `normal` (reflex).
bool IsReflex(const Vec3& before, const Vec3& vertex, const Vec3& after, const Vec3& normal) {
    const Vec3 a{before.x - after.x, before.y - after.y, before.z - after.z};
    const Vec3 b{vertex.x - after.x, vertex.y - after.y, vertex.z - after.z};
    const Vec3 c{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    return c.x * normal.x + c.y * normal.y + c.z * normal.z > 0.0f;
}

}  // namespace

// @func 0x006646D0 HalfEdgeMesh::MergeRedundantDiagonals
void HalfEdgeMesh::MergeRedundantDiagonals(const PodArray<TrackingRecord*>& diagonals) {
    auto& faces = *reinterpret_cast<OwnedRecordList*>(this);
    for (int32_t i = 0; i < diagonals.count; ++i) {
        TrackingRecord* const edge = diagonals.data[i];
        TrackingRecord* const twin = edge->twin_C;
        OwnedRecord* const keep = edge->face_10;
        OwnedRecord* const drop = twin->face_10;
        if (!drop || keep->field_C != drop->field_C) continue;

        const Vec3& normal = keep->vector_10;
        auto* const v = static_cast<PointNode*>(edge->head_8);
        auto* const w = static_cast<PointNode*>(twin->head_8);
        if (IsReflex(VertexPoint(twin->prev_14->twin_C), v->point_8, VertexPoint(edge->next_18), normal)) continue;
        if (IsReflex(VertexPoint(edge->prev_14->twin_C), w->point_8, VertexPoint(twin->next_18), normal)) continue;

        if (v->edge_14 == edge) v->edge_14 = twin->prev_14;
        if (w->edge_14 == twin) w->edge_14 = edge->prev_14;
        if (keep->owner_8 == edge) keep->owner_8 = edge->prev_14;

        edge->prev_14->next_18 = twin->next_18;
        twin->next_18->prev_14 = edge->prev_14;
        edge->next_18->prev_14 = twin->prev_14;
        twin->prev_14->next_18 = edge->next_18;

        for (TrackingRecord* e : {edge, twin}) {
            if (edges_4 == e) edges_4 = e->next_0;
            if (e->prev_4) e->prev_4->next_0 = e->next_0;
            if (e->next_0) e->next_0->prev_4 = e->prev_4;
            e->flags_48 |= kEdgeRemoved;
            ReturnToPool(e, edgePool_10);
        }
        SetCycleFace(static_cast<TrackingRecord*>(keep->owner_8), keep);
        faces.Remove(drop);
    }
}

}  // namespace navpower::spatial
