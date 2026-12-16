// The half-edge mesh used when obstacles are carved into a nav graph: set-up, tear-down,
// face building and the stitching of hole cycles into their outer face.
#include <algorithm>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <new>
#include <vector>

#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavObstacles.h"
#include "middleware/navpower/NavShapeCarve.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::mesh {
struct MeshFace;
void FloodFillRegion(MeshFace* seed, uint32_t region);
}  // namespace navpower::mesh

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
        f->obstacles_24.Release();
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
        other->obstacles_24.Release();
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

// @func 0x006649B4 HalfEdgeMesh::MergeRedundantEdges
void HalfEdgeMesh::MergeRedundantEdges(const PodArray<TrackingRecord*>& diagonals) {
    constexpr uint32_t kCollected = 0x1000u, kDiagonal = 0x2000u;
    constexpr uint32_t kKindMask = kCollected | kDiagonal | kEdgeStitch;
    PodArray<TrackingRecord*> stitches{};
    stitches.category = r13::g_wordArrayCategory;
    for (int32_t i = 0; i < diagonals.count; ++i) {
        diagonals.data[i]->flags_48 |= kDiagonal;
        diagonals.data[i]->twin_C->flags_48 |= kDiagonal;
    }
    for (int32_t i = 0; i < diagonals.count; ++i) {
        TrackingRecord* const e = diagonals.data[i];
        for (TrackingRecord* n : {e->prev_14, e->next_18, e->twin_C->prev_14, e->twin_C->next_18}) {
            if ((n->flags_48 & kKindMask) != kEdgeStitch) continue;
            stitches.PushBack(n);
            n->flags_48 |= kCollected;
            n->twin_C->flags_48 |= kCollected;
        }
    }
    MergeRedundantDiagonals(diagonals);
    MergeRedundantDiagonals(stitches);
    stitches.Release();
}

namespace {
constexpr uint32_t kEdgeCut = 0x20u;
}  // namespace

// @func 0x00666A18 HalfEdgeMesh::DropCutFaces
void HalfEdgeMesh::DropCutFaces(PodArray<OwnedRecord*>& removed) {
    std::vector<OwnedRecord*> cutFaces;
    for (OwnedRecord* face = faces_8; face; face = face->next_0) {
        auto* const first = static_cast<TrackingRecord*>(face->owner_8);
        TrackingRecord* e = first;
        do {
            if (!(e->flags_48 & kEdgeCut)) {
                face->owner_8 = e;
                break;
            }
            e = e->prev_14;
        } while (e != first);
        if (static_cast<TrackingRecord*>(face->owner_8)->flags_48 & kEdgeCut) cutFaces.push_back(face);
    }
    auto& faces = *reinterpret_cast<OwnedRecordList*>(this);
    for (OwnedRecord* face : cutFaces) {
        SetCycleFace(static_cast<TrackingRecord*>(face->owner_8), nullptr);
        removed.PushBack(face);
        faces.Remove(face);
    }
}

// @func 0x00666BBC HalfEdgeMesh::RemoveCutEdges
void HalfEdgeMesh::RemoveCutEdges(const PodArray<TrackingRecord*>& edges, PodArray<OwnedRecord*>& removedFaces,
                                  PodArray<EdgePair>& pairs) {
    for (int32_t i = 0; i < edges.count; ++i) {
        TrackingRecord* const edge = edges.data[i];
        TrackingRecord* const twin = edge->twin_C;
        bool split = false;
        TrackingRecord* before = nullptr;
        if (edge->prev_14 != twin && edge->next_18 != twin && edge != twin) {
            TrackingRecord* e = edge;
            for (;;) {
                if (!(e->flags_48 & kEdgeCut)) before = e;
                e = e->prev_14;
                if (e == edge) break;
                if (e == twin) {
                    split = before != nullptr;
                    break;
                }
            }
        }
        if (split) {
            TrackingRecord* after = twin;
            while (after->flags_48 & kEdgeCut) {
                after = after->prev_14;
                if (after == edge) {
                    split = false;
                    break;
                }
            }
            if (split) pairs.PushBack(EdgePair{before, after});
        }
        RemoveEdgePair(edge, removedFaces);
    }
}

// @func 0x00666ECC ClassifyAroundVertex
void ClassifyAroundVertex(PointNode* vertex, uint32_t region, PodArray<TrackingRecord*>& inRegion,
                          PodArray<TrackingRecord*>& constrained, PodArray<PointNode*>& visited,
                          PodArray<OwnedRecord*>& faces) {
    constexpr uint32_t kVertexVisited = 0x08000000u;
    constexpr uint32_t kEdgeSeen = 0x100u;
    constexpr uint32_t kFaceMarked = 0x80000000u;
    if (vertex->flags_18 & kVertexVisited) return;
    visited.PushBack(vertex);
    vertex->flags_18 |= kVertexVisited;

    TrackingRecord* const start = vertex->edge_14;
    TrackingRecord* e = start;
    do {
        if (!(e->flags_48 & kEdgeSeen)) {
            if ((e->flags_48 >> 20) == region || (e->twin_C->flags_48 >> 20) == region)
                inRegion.PushBack(e);
            else if (e->flags_48 & kEdgeStitch)
                constrained.PushBack(e);
            e->flags_48 |= kEdgeSeen;
            e->twin_C->flags_48 |= kEdgeSeen;
        }
        e = e->twin_C->prev_14;
    } while (e != vertex->edge_14);
    if (!start) return;

    // Faces around the vertex: alternate twin and cycle steps.
    bool toTwin = true;
    e = start;
    do {
        if (OwnedRecord* face = e->face_10; face && !(face->flags_34 & kFaceMarked)) {
            face->flags_34 |= kFaceMarked;
            faces.PushBack(face);
        }
        e = toTwin ? e->twin_C : e->prev_14;
        toTwin = !toTwin;
    } while (e != start);
}

namespace {

template <typename T>
PodArray<T> MakeArray() {
    PodArray<T> a{};
    a.category = r13::g_wordArrayCategory;
    return a;
}

// Pairs that still name `edge` now name the edge before it on its cycle.
void ReplaceInPairs(TrackingRecord* edge, PodArray<EdgePair>& pairs) {
    for (int32_t i = 0; i < pairs.count; ++i) {
        if (pairs.data[i].first == edge) pairs.data[i].first = edge->prev_14;
        if (pairs.data[i].second == edge) pairs.data[i].second = edge->prev_14;
    }
}

bool IsTriangle(TrackingRecord* e) { return e->prev_14->prev_14->prev_14 == e; }

}  // namespace

// @func 0x00667494 HalfEdgeMesh::CarveRegion
bool HalfEdgeMesh::CarveRegion(uint32_t region) {
    BuildFaces();
    auto inRegion = MakeArray<TrackingRecord*>();
    auto constrained = MakeArray<TrackingRecord*>();
    auto visited = MakeArray<PointNode*>();
    auto touchedFaces = MakeArray<OwnedRecord*>();
    for (TrackingRecord* e = edges_4; e; e = e->next_0) {
        if ((e->flags_48 >> 20) != region) continue;
        ClassifyAroundVertex(static_cast<PointNode*>(e->head_8), region, inRegion, constrained, visited, touchedFaces);
        ClassifyAroundVertex(static_cast<PointNode*>(e->twin_C->head_8), region, inRegion, constrained, visited,
                             touchedFaces);
    }
    for (auto* list : {&inRegion, &constrained})
        for (int32_t i = 0; i < list->count; ++i) {
            list->data[i]->flags_48 |= kEdgeCut;
            list->data[i]->twin_C->flags_48 |= kEdgeCut;
        }

    auto removedFaces = MakeArray<OwnedRecord*>();
    DropCutFaces(removedFaces);
    auto pairs = MakeArray<EdgePair>();
    RemoveCutEdges(inRegion, removedFaces, pairs);
    RemoveCutEdges(constrained, removedFaces, pairs);

    // Vertices left without edges go; the others are collapsed into a neighbour unless that
    // would leave a triangle degenerate.
    auto remaining = MakeArray<PointNode*>();
    for (int32_t i = 0; i < visited.count; ++i) {
        PointNode* v = visited.data[i];
        if (v->edge_14) {
            remaining.PushBack(v);
            continue;
        }
        if (vertices_0 == v) vertices_0 = v->next_0;
        if (v->prev_4) v->prev_4->next_0 = v->next_0;
        if (v->next_0) v->next_0->prev_4 = v->prev_4;
        v->flags_18 |= kVertexRemoved;
        ReturnToPool(v, vertexPool_C);
    }
    for (int32_t i = 0; i < remaining.count; ++i) {
        PointNode* v = remaining.data[i];
        TrackingRecord* e = v->edge_14;
        if (IsTriangle(e) || IsTriangle(e->twin_C)) continue;
        ReplaceInPairs(e, pairs);
        ReplaceInPairs(e->twin_C, pairs);
        CollapseEdge(v, e);
    }

    auto added = MakeArray<TrackingRecord*>();
    ConnectCycles(pairs, added);

    auto faces = MakeArray<OwnedRecord*>();
    for (int32_t i = 0; i < touchedFaces.count; ++i) {
        OwnedRecord* f = touchedFaces.data[i];
        bool removed = false;
        for (int32_t j = 0; j < removedFaces.count && !removed; ++j) removed = removedFaces.data[j] == f;
        if (!removed) faces.PushBack(f);
    }
    bool failed = false;
    for (int32_t i = 0; i < faces.count && !failed; ++i) {
        const Vec3 normal = faces.data[i]->vector_10;
        failed = SplitIntoConvex(faces.data[i], normal, added);
    }
    if (!failed) MergeRedundantEdges(added);

    for (auto* a : {&faces, &touchedFaces, &removedFaces}) a->Release();
    for (auto* a : {&added, &inRegion, &constrained}) a->Release();
    pairs.Release();
    remaining.Release();
    visited.Release();
    return failed;
}

namespace {

constexpr int32_t kSpuTaskFailed = 4;
constexpr int32_t kSpuUnavailable = 5;

// Block handed to the SPU carving task.
struct SpuCarveJob {
    HalfEdgeMesh* mesh;
    const uint32_t* region;
    uint32_t vertexChunks, edgeChunks, faceChunks;
};

// @func 0x0065C9EC RunCarveTaskOnSpu
// The original creates a SPURS task running the carving program on the job interface's task
// set and returns its exit code (kSpuTaskFailed when the task cannot be created). The port
// has no SPUs.
[[maybe_unused]] int32_t RunCarveTaskOnSpu(SpuCarveJob* /*job*/, const void* /*program*/) { return kSpuTaskFailed; }

// @func 0x0065CB58 TryCarveRegionOnSpu
// The original needs the job interface (system +0x44) to have SPURS and a task set, and the
// mesh pools to fit the task (at most five chunks each); it then reserves five chunks per
// pool and runs the task. The port has no job interface, so the SPU path is unavailable.
int32_t TryCarveRegionOnSpu(HalfEdgeMesh* /*mesh*/, const uint32_t* /*region*/, const void* /*program*/) {
    return kSpuUnavailable;
}

}  // namespace

// @func 0x0065CE6C HalfEdgeMesh::CarveRegionAnywhere
int32_t HalfEdgeMesh::CarveRegionAnywhere(uint32_t region) {
    const uint32_t regionCopy = region;
    int32_t result = TryCarveRegionOnSpu(this, &regionCopy, nullptr);
    if (result == kSpuTaskFailed || result == kSpuUnavailable) result = CarveRegion(regionCopy) ? 2 : 0;
    return result;
}

namespace {

constexpr uint32_t kEdgeBlocking = 0x8u;
constexpr uint32_t kVertexPinned = 0x10000000u;
constexpr uint32_t kRegionBits = 0x03FF0000u;

uint32_t VertexRegion(const PointNode* v) { return (v->flags_18 >> 16) & 0x3FF; }

// First edge into the same vertex as `edge` (starting with `edge`, turning via twin/prev)
// that does not block; null when all do.
TrackingRecord* FirstOpenEdgeAround(TrackingRecord* edge) {
    TrackingRecord* e = edge;
    do {
        if (!(e->flags_48 & kEdgeBlocking)) return e;
        e = e->twin_C->prev_14;
    } while (e != edge);
    return nullptr;
}

}  // namespace

// @func 0x006542E8 CollectRegionBridges
void CollectRegionBridges(const PodArray<TrackingRecord*>& edges, PodArray<RegionBridge>& bridges) {
    for (int32_t i = 0; i < edges.count; ++i) {
        TrackingRecord* const edge = edges.data[i];
        TrackingRecord* const twin = edge->twin_C;
        const uint32_t a = VertexRegion(static_cast<PointNode*>(edge->head_8));
        const uint32_t b = VertexRegion(static_cast<PointNode*>(twin->head_8));
        if (a == b) continue;
        const uint32_t low = a < b ? a : b, high = a < b ? b : a;
        bool known = false;
        for (int32_t j = 0; j < bridges.count && !known; ++j)
            known = bridges.data[j].lowRegion == low && bridges.data[j].highRegion == high;
        if (known) continue;
        TrackingRecord* const nearA = FirstOpenEdgeAround(edge);
        TrackingRecord* const nearB = FirstOpenEdgeAround(twin);
        if (a < b)
            bridges.PushBack(RegionBridge{a, b, nearA, nearB});
        else
            bridges.PushBack(RegionBridge{b, a, nearB, nearA});
    }
}

namespace {
TrackingRecord* NextOpenEdgeAfter(TrackingRecord* edge) {
    TrackingRecord* const start = edge->prev_14;
    TrackingRecord* e = start;
    while (e->flags_48 & kEdgeBlocking) {
        e = e->twin_C->prev_14;
        if (e == start) return nullptr;
    }
    return e;
}
}  // namespace

// @func 0x00654648 HalfEdgeMesh::DissolveVertex
void HalfEdgeMesh::DissolveVertex(PointNode* vertex, PodArray<EdgePair>& pairs) {
    TrackingRecord* firstStitch = nullptr;
    TrackingRecord* lastStitch = nullptr;
    TrackingRecord* const start = vertex->edge_14;
    TrackingRecord* e = start;
    do {
        if (e->flags_48 & kEdgeStitch) (firstStitch ? lastStitch : firstStitch) = e;
        e = e->twin_C->prev_14;
    } while (e != start);

    auto removedFaces = MakeArray<OwnedRecord*>();
    if (firstStitch) RemoveEdgePair(firstStitch, removedFaces);
    if (lastStitch) RemoveEdgePair(lastStitch, removedFaces);

    TrackingRecord* const edge = vertex->edge_14;
    for (TrackingRecord* old : {edge, edge->twin_C}) {
        for (int32_t i = 0; i < pairs.count; ++i) {
            if (pairs.data[i].first == old) pairs.data[i].first = NextOpenEdgeAfter(old);
            if (pairs.data[i].second == old) pairs.data[i].second = NextOpenEdgeAfter(old);
        }
    }
    CollapseEdge(vertex, edge);
    removedFaces.Release();
}

// @func 0x006552C4 HalfEdgeMesh::SeparatePinnedStitches
void HalfEdgeMesh::SeparatePinnedStitches(PodArray<EdgePair>& bridges) {
    auto pinnedStitches = MakeArray<TrackingRecord*>();
    for (TrackingRecord* e = edges_4; e; e = e->next_0) {
        if (!(e->flags_48 & kEdgeStitch)) continue;
        if ((static_cast<PointNode*>(e->head_8)->flags_18 & kVertexPinned) ||
            (static_cast<PointNode*>(e->twin_C->head_8)->flags_18 & kVertexPinned))
            pinnedStitches.PushBack(e);
    }
    for (PointNode* v = vertices_0; v; v = v->next_0) v->flags_18 |= kRegionBits;
    for (int32_t i = 0; i < pinnedStitches.count; ++i) pinnedStitches.data[i]->flags_48 |= kEdgeBlocking;
    uint32_t region = 0;
    for (PointNode* v = vertices_0; v; v = v->next_0)
        if ((v->flags_18 & kRegionBits) == kRegionBits) mesh::FloodFillRegion(reinterpret_cast<mesh::MeshFace*>(v), region++);

    auto regionBridges = MakeArray<RegionBridge>();
    CollectRegionBridges(pinnedStitches, regionBridges);
    for (int32_t i = 0; i < regionBridges.count; ++i)
        bridges.PushBack(EdgePair{regionBridges.data[i].lowEdge, regionBridges.data[i].highEdge});

    auto pinned = MakeArray<PointNode*>();
    for (PointNode* v = vertices_0; v; v = v->next_0)
        if (v->flags_18 & kVertexPinned) pinned.PushBack(v);
    for (int32_t i = 0; i < pinned.count; ++i) DissolveVertex(pinned.data[i], bridges);
    pinned.Release();
    regionBridges.Release();
    pinnedStitches.Release();
}

namespace {
constexpr uint32_t kEdgeVisited = 0x80u;
constexpr uint32_t kEdgeInside = 0x200u;
}  // namespace

// The original takes one mode argument: 0 = keep going, 1 = stop at exits and cross cuts
// (any other value stops at exits without crossing cuts).
// @func 0x00654D28 FloodInsideEdges
TrackingRecord* FloodInsideEdges(TrackingRecord* start, bool stopAtExit, bool crossCuts) {
    std::vector<TrackingRecord*> pending{start};
    std::vector<TrackingRecord*> visited{start};
    start->flags_48 |= kEdgeVisited;
    TrackingRecord* exit = nullptr;
    auto clearMarks = [&] {
        for (TrackingRecord* e : visited) e->flags_48 &= ~kEdgeVisited;
    };
    while (!pending.empty()) {
        TrackingRecord* const e = pending.back();
        pending.pop_back();
        for (TrackingRecord* n : {e->prev_14, e->next_18, e->twin_C}) {
            const uint32_t flags = n->flags_48;
            if (!(flags & kEdgeInside)) {
                if (stopAtExit) {
                    clearMarks();
                    return n;
                }
                exit = n;
                continue;
            }
            if (flags & kEdgeVisited) continue;
            if ((flags & kEdgeCut) && !crossCuts) continue;
            n->flags_48 |= kEdgeVisited;
            visited.push_back(n);
            pending.push_back(n);
        }
    }
    if (!stopAtExit) return exit;
    clearMarks();
    return nullptr;
}

// @func 0x006550D0 LinkEnclosedEdgeGroups
void LinkEnclosedEdgeGroups(const PodArray<TrackingRecord*>& edges, PodArray<EdgePair>& links) {
    std::vector<TrackingRecord*> enclosed;
    for (int32_t i = 0; i < edges.count; ++i) {
        TrackingRecord* e = edges.data[i];
        if (e->flags_48 & (0xFFF00000u | kEdgeVisited)) continue;
        if (!FloodInsideEdges(e, false, false)) enclosed.push_back(e);
    }
    // NOTE: as in the original only the listed edges lose the visited mark here.
    for (int32_t i = 0; i < edges.count; ++i) edges.data[i]->flags_48 &= ~kEdgeVisited;
    for (TrackingRecord* e : enclosed)
        if (TrackingRecord* exit = FloodInsideEdges(e, true, true)) links.PushBack(EdgePair{exit, e});
}

// @func 0x00655668 HalfEdgeMesh::CutInsideEdges
void HalfEdgeMesh::CutInsideEdges(PodArray<EdgePair>& links) {
    constexpr uint32_t kVertexCutsInside = 0x80000000u;
    constexpr uint32_t kVertexDisposable = 0x40000000u;
    auto toCut = MakeArray<TrackingRecord*>();
    auto toKeep = MakeArray<TrackingRecord*>();
    toCut.Reserve(20);
    toKeep.Reserve(20);
    for (TrackingRecord* e = edges_4; e; e = e->next_0) {
        if ((e->flags_48 & (kEdgeInside | kEdgeCut)) != kEdgeInside) continue;
        if ((static_cast<PointNode*>(e->head_8)->flags_18 & kVertexCutsInside) ||
            (static_cast<PointNode*>(e->twin_C->head_8)->flags_18 & kVertexCutsInside)) {
            e->flags_48 |= kEdgeCut;
            e->twin_C->flags_48 |= kEdgeCut;
            toCut.PushBack(e);
        } else {
            toKeep.PushBack(e);
        }
    }
    LinkEnclosedEdgeGroups(toKeep, links);
    auto removedFaces = MakeArray<OwnedRecord*>();
    for (int32_t i = 0; i < toCut.count; ++i) RemoveEdgePair(toCut.data[i], removedFaces);

    auto disposable = MakeArray<PointNode*>();
    disposable.Reserve(20);
    for (PointNode* v = vertices_0; v; v = v->next_0) {
        if (!(v->flags_18 & kVertexDisposable)) continue;
        bool touchesInside = false;
        if (TrackingRecord* const start = v->edge_14) {
            TrackingRecord* e = start;
            bool toTwin = true;
            do {
                if (e->flags_48 & kEdgeInside) {
                    touchesInside = true;
                    break;
                }
                e = toTwin ? e->twin_C : e->prev_14;
                toTwin = !toTwin;
            } while (e != start);
        }
        if (!touchesInside) disposable.PushBack(v);
    }
    for (int32_t i = 0; i < disposable.count; ++i) {
        PointNode* const v = disposable.data[i];
        if (!v->edge_14) {
            if (vertices_0 == v) vertices_0 = v->next_0;
            if (v->prev_4) v->prev_4->next_0 = v->next_0;
            if (v->next_0) v->next_0->prev_4 = v->prev_4;
            v->flags_18 |= kVertexRemoved;
            ReturnToPool(v, vertexPool_C);
            continue;
        }
        ReplaceInPairs(v->edge_14, links);
        ReplaceInPairs(v->edge_14->twin_C, links);
        CollapseEdge(v, v->edge_14);
    }
    disposable.Release();
    removedFaces.Release();
    toKeep.Release();
    toCut.Release();
}

namespace {

// Edge flags a split half copies from the edge it continues: region, kinds and markers.
constexpr uint32_t kSplitCopiedFlags = 0xFFFFCE00u;

void CopySplitAttributes(TrackingRecord* to, const TrackingRecord* from) {
    to->field_3C = from->field_3C;
    to->field_44 = from->field_44;
    to->flags_48 = (to->flags_48 & ~kSplitCopiedFlags) | (from->flags_48 & kSplitCopiedFlags);
    std::memcpy(to->vector_20, from->vector_20, sizeof to->vector_20);
    to->face_1C = from->face_1C;
}

}  // namespace

// @func 0x00653E3C HalfEdgeMesh::SplitEdge
void HalfEdgeMesh::SplitEdge(TrackingRecord* edge, const Vec3& point) {
    TrackingRecord* const twin = edge->twin_C;
    TrackingRecord* const before = EdgeList().Add();
    TrackingRecord* const after = EdgeList().Add();
    PointNode* const vertex = reinterpret_cast<PointList*>(this)->Add(point, twin);
    if (edge->flags_48 & kEdgeStitch) vertex->flags_18 |= kVertexPinned;

    before->next_18 = edge;
    before->head_8 = vertex;
    after->next_18 = twin->next_18;
    after->head_8 = twin->head_8;
    before->face_10 = nullptr;
    before->prev_14 = edge->prev_14;
    after->face_10 = nullptr;
    after->prev_14 = twin;
    before->twin_C = after;
    after->twin_C = before;
    CopySplitAttributes(before, edge);
    before->field_30 = edge->field_30;
    before->id_34 = edge->id_34;
    CopySplitAttributes(after, twin);

    twin->head_8 = vertex;
    edge->prev_14->next_18 = before;
    edge->prev_14 = before;
    TrackingRecord* const twinNext = twin->next_18;
    twin->next_18 = after;
    after->field_30 = twin->field_30;
    after->id_34 = twin->id_34;
    twinNext->prev_14 = after;
    auto* const far = static_cast<PointNode*>(after->head_8);
    if (far->edge_14 == twin) far->edge_14 = after;
}

// @func 0x00654AF4 HalfEdgeMesh::ConnectPoints
TrackingRecord* HalfEdgeMesh::ConnectPoints(TrackingRecord* edgeA, TrackingRecord* edgeB, const Vec3& pointA,
                                            const Vec3& pointB, uint32_t kind, uint32_t region, bool* splitA,
                                            bool* splitB, PodArray<PointNode*>& newVertices) {
    constexpr uint32_t kEdgeConnector = 0x80000u;
    TrackingRecord* a = edgeA;
    if (!*splitA) {
        SplitEdge(edgeA, pointA);
        a = edgeA->prev_14;
        newVertices.PushBack(static_cast<PointNode*>(a->head_8));
        *splitA = true;
    }
    TrackingRecord* b = edgeB;
    if (!*splitB) {
        SplitEdge(edgeB, pointB);
        b = edgeB->prev_14;
        newVertices.PushBack(static_cast<PointNode*>(b->head_8));
        *splitB = true;
    }
    TrackingRecord* toB = nullptr;
    TrackingRecord* toA = nullptr;
    r23::InsertDiagonal(EdgeList(), a, b, &toB, &toA);
    const uint32_t kindBits = (kind << 15) & 0x78000u;
    for (TrackingRecord* e : {toB, toA}) e->flags_48 = (e->flags_48 & ~0x78000u) | kEdgeConnector | kindBits;
    toB->face_1C = b->face_1C;
    toB->field_44 = b->field_44;
    std::memcpy(toB->vector_20, b->vector_20, sizeof toB->vector_20);
    toA->face_1C = a->face_1C;
    std::memcpy(toA->vector_20, a->vector_20, sizeof toA->vector_20);
    toA->field_44 = a->field_44;
    toA->flags_48 = (toA->flags_48 & 0x000FFFFFu) | (region << 20);
    return toA;
}

// ---- carving a convex shape ------------------------------------------------------------

namespace {

using small::Vec4;

constexpr uint32_t kVertexOnPlaneSide = 0x20000000u;  // in front of the plane being cut
constexpr uint32_t kVertexOutside = 0x80000000u;      // behind at least one plane
constexpr uint32_t kEdgeCrossed = 0x40u;              // crossing already recorded
constexpr uint32_t kEdgeCycleDone = 0x100u;           // cycle already cut
constexpr uint32_t kEdgeCutBoundary = 0x80000u;       // created by a plane cut (ConnectPoints)

float PlaneDistance(const Vec4& plane, const Vec3& p) {
    return plane.x * p.x + plane.y * p.y + plane.z * p.z - plane.w;
}

bool InFront(const TrackingRecord* edge) {
    return (static_cast<const PointNode*>(edge->head_8)->flags_18 & kVertexOnPlaneSide) != 0;
}

// Point where the plane cuts the segment from the head of `edge` to the head of the next
// edge of its cycle.
Vec3 CrossingPoint(const TrackingRecord* edge, const Vec4& plane) {
    const Vec3& a = VertexPoint(edge);
    const Vec3& b = VertexPoint(edge->prev_14);
    const float da = plane.x * a.x + plane.y * a.y + plane.z * a.z;
    const float db = plane.x * b.x + plane.y * b.y + plane.z * b.z;
    Vec3 p = a;
    if (db - da != 0.0f) {
        const float t = (plane.w - da) / (db - da);
        p = Vec3{a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), a.z + t * (b.z - a.z)};
    }
    return p;
}

// Next edge (walking the cycle from `from`, exclusive) whose head is in front (`front`) of the
// plane while the following edge's head is not; null when the walk returns to `from`.
TrackingRecord* NextTransition(TrackingRecord* from, bool front) {
    for (TrackingRecord* e = from;;) {
        if (InFront(e) == front && InFront(e->prev_14) != front) return e;
        e = e->prev_14;
        if (e == from) return nullptr;
    }
}

// The crossing for `edge`: the one already recorded on its twin (when the edge is flagged
// crossed), otherwise a new one.
PlaneCrossing* CrossingFor(TrackingRecord* edge, bool entering, const Vec4& plane, NodePool& pool,
                           PodArray<PlaneCrossing*>& crossings) {
    if (edge->flags_48 & kEdgeCrossed)
        for (int32_t i = 0; i < crossings.count; ++i)
            if (crossings.data[i]->edge_0->twin_C == edge) return crossings.data[i];
    auto* c = static_cast<PlaneCrossing*>(pool.Take());
    c->edge_0 = edge;
    c->entering_4 = entering ? 1 : 0;
    c->point_8 = CrossingPoint(edge, plane);
    c->split_14 = false;
    crossings.PushBack(c);
    edge->flags_48 |= kEdgeCrossed;
    edge->twin_C->flags_48 |= kEdgeCrossed;
    return c;
}

// @func 0x00655BE0 CollectPlaneCrossings
// Walks the face cycle of `start` and pairs every place where it leaves the front side of
// the plane with the place where it comes back. Crossings shared with the twin cycle are
// reused, so both sides of an edge are cut at the same point.
void CollectPlaneCrossings(TrackingRecord* start, const Vec4& plane, NodePool& pool,
                           PodArray<PlaneCrossing*>& crossings, PodArray<CrossingSpan>& spans) {
    TrackingRecord* const first = NextTransition(start, true);
    if (!first) return;  // the plane does not cross this cycle
    TrackingRecord* leave = first;
    do {
        PlaneCrossing* out = CrossingFor(leave, false, plane, pool, crossings);
        // NOTE: the original reads through a null edge when the cycle never comes back.
        TrackingRecord* enter = NextTransition(leave, false);
        PlaneCrossing* in = CrossingFor(enter, true, plane, pool, crossings);
        spans.PushBack(CrossingSpan{out, in});
        leave = NextTransition(enter, true);
    } while (leave && leave != first);
}

// Half-edges around `v`, starting with its incoming edge: incoming, its twin (outgoing),
// that twin's cycle neighbour (incoming), ... `fn` returns true to stop.
template <typename Fn>
void ForEachEdgeAround(PointNode* v, Fn&& fn) {
    TrackingRecord* const start = v->edge_14;
    if (!start) return;
    TrackingRecord* e = start;
    bool incoming = true;
    do {
        if (fn(e, incoming)) return;
        e = incoming ? e->twin_C : e->prev_14;
        incoming = !incoming;
    } while (e != start);
}

uint32_t CutPlaneIndex(uint32_t edgeFlags) { return (edgeFlags >> 15) & 0xF; }

// @func 0x00656588 CutByPlane
// Cuts every face of the mesh by plane `index` of `planes`: classifies the vertices against
// it (vertices behind it are marked outside the shape), joins each pair of crossings of a
// face with a new edge (kind = plane index, region `region`), then classifies the new
// vertices against the earlier planes. False when a new vertex lies on an earlier plane and
// even its farthest neighbour cannot tell on which side.
bool CutByPlane(HalfEdgeMesh& mesh, const Vec4* planes, int32_t index, uint32_t region, NodePool& pool) {
    const Vec4& plane = planes[index];
    for (PointNode* v = mesh.vertices_0; v; v = v->next_0) {
        v->flags_18 &= ~kVertexOnPlaneSide;
        if (PlaneDistance(plane, v->point_8) >= 0.0f)
            v->flags_18 |= kVertexOnPlaneSide;
        else
            v->flags_18 |= kVertexOutside;
    }
    for (TrackingRecord* e = mesh.edges_4; e; e = e->next_0) e->flags_48 &= ~(kEdgeCycleDone | kEdgeCrossed);

    auto crossings = MakeArray<PlaneCrossing*>();
    auto spans = MakeArray<CrossingSpan>();
    for (TrackingRecord* e = mesh.edges_4; e; e = e->next_0) {
        if (e->flags_48 & (kEdgeCycleDone | kEdgeNoFace)) continue;
        CollectPlaneCrossings(e, plane, pool, crossings, spans);
        TrackingRecord* c = e;
        do {
            c->flags_48 |= kEdgeCycleDone;
            c = c->prev_14;
        } while (c != e);
    }

    bool ok = true;
    auto newVertices = MakeArray<PointNode*>();
    for (int32_t i = 0; i < spans.count; ++i) {
        PlaneCrossing* out = spans.data[i].leave;
        PlaneCrossing* in = spans.data[i].enter;
        // A crossing recorded from the twin cycle names the twin edge.
        TrackingRecord* edgeA = out->entering_4 == 0 ? out->edge_0 : out->edge_0->twin_C;
        TrackingRecord* edgeB = in->entering_4 == 1 ? in->edge_0 : in->edge_0->twin_C;
        mesh.ConnectPoints(edgeA, edgeB, out->point_8, in->point_8, uint32_t(index), region, &out->split_14,
                           &in->split_14, newVertices);
    }

    for (int32_t i = 0; i < newVertices.count; ++i) {
        PointNode* v = newVertices.data[i];
        // The earlier plane that cut this vertex's edge, if any, needs no test.
        int32_t ownPlane = -1;
        ForEachEdgeAround(v, [&](TrackingRecord* e, bool) {
            if ((e->flags_48 & kEdgeCutBoundary) && int32_t(CutPlaneIndex(e->flags_48)) != index) {
                ownPlane = int32_t(CutPlaneIndex(e->flags_48));
                return true;
            }
            return false;
        });
        for (int32_t j = 0; j < index; ++j) {
            if (j == ownPlane) continue;
            const Vec4& other = planes[j];
            const float scale = std::fabs(other.w);
            float distance = PlaneDistance(other, v->point_8);
            if (scale > 1.0842022e-19f && std::fabs(distance / scale) <= 5.96e-7f) {
                // On the plane: decide with the neighbour farthest from it.
                PointNode* farthest = nullptr;
                float best = 0.0f;
                ForEachEdgeAround(v, [&](TrackingRecord* e, bool incoming) {
                    if (incoming) {
                        auto* n = static_cast<PointNode*>(e->twin_C->head_8);
                        const float d = std::fabs(PlaneDistance(other, n->point_8));
                        if (d >= best) {
                            best = d;
                            farthest = n;
                        }
                    }
                    return false;
                });
                float relative = distance / scale;
                if (farthest) {
                    distance = PlaneDistance(other, farthest->point_8);
                    relative = distance / scale;
                }
                if (std::fabs(relative) <= 5.96e-7f) ok = false;
            }
            if (distance < 0.0f) v->flags_18 |= kVertexOutside;
        }
    }

    for (int32_t i = 0; i < crossings.count; ++i) ReturnToPool(crossings.data[i], &pool);
    newVertices.Release();
    spans.Release();
    crossings.Release();
    return ok;
}

float ShortestEdge(const HalfEdgeMesh& mesh, bool onlyAcrossBoundary) {
    float best = FLT_MAX;
    for (TrackingRecord* e = mesh.edges_4; e; e = e->next_0) {
        const auto* a = static_cast<const PointNode*>(e->head_8);
        const auto* b = static_cast<const PointNode*>(e->twin_C->head_8);
        if (onlyAcrossBoundary && (a->flags_18 & kVertexOutside) == (b->flags_18 & kVertexOutside)) continue;
        const float dx = b->point_8.x - a->point_8.x, dy = b->point_8.y - a->point_8.y,
                    dz = b->point_8.z - a->point_8.z;
        best = std::min(best, dx * dx + dy * dy + dz * dz);
    }
    return std::sqrt(best);
}

}  // namespace

// @func 0x00656BF4 CarveConvexShape
int32_t CarveConvexShape(HalfEdgeMesh& mesh, const r23::ShapeSnapshot& shape) {
    NodePool pool{};
    reinterpret_cast<small::RangeRecord*>(&pool)->Init(sizeof(PlaneCrossing), 100, r13::g_wordArrayCategory);
    Vec4 planes[12];
    const int32_t count = shape.count_CC;
    for (int32_t i = 0; i < count; ++i) {
        planes[i] = shape.points_C[i];
        planes[i].w -= shape.value_8;
    }
    for (int32_t i = 0; i < count; ++i) {
        if (!CutByPlane(mesh, planes, i, shape.sourceId_0, pool)) {
            reinterpret_cast<r8::HeapChain*>(&pool)->FreeAll();
            return 1;
        }
    }
    reinterpret_cast<r8::HeapChain*>(&pool)->FreeAll();

    // A cut that leaves a vertex too close to the shape's boundary is rejected.
    if (ShortestEdge(mesh, true) < shape.tolerance_4) return 1;
    auto links = MakeArray<EdgePair>();
    mesh.CutInsideEdges(links);
    if (ShortestEdge(mesh, false) < shape.tolerance_4) {
        links.Release();
        return 1;
    }
    auto added = MakeArray<TrackingRecord*>();
    mesh.ConnectCycles(links, added);
    links.Release();
    mesh.SeparatePinnedStitches(links);
    mesh.ConnectCycles(links, added);
    mesh.BuildFaces();
    const bool failed = mesh.SplitFacesIntoConvex(added);
    if (!failed) mesh.MergeRedundantEdges(added);
    added.Release();
    links.Release();
    return failed ? 1 : 0;
}

// @func 0x0065D0DC CarveShapeAnywhere
int32_t CarveShapeAnywhere(HalfEdgeMesh& mesh, r23::ShapeSource& source, float value) {
    auto* shape = new (r8::Memory().Allocate(sizeof(r23::ShapeSnapshot), r13::g_wordArrayCategory)) r23::ShapeSnapshot;
    shape->Capture(source, value);
    int32_t result = TryCarveRegionOnSpu(&mesh, &shape->sourceId_0, nullptr);
    if (result == kSpuTaskFailed || result == kSpuUnavailable) result = CarveConvexShape(mesh, *shape);
    r8::Memory().Free(shape);
    return result;
}

// ---- sub-areas from a carved mesh ------------------------------------------------------

namespace {


// NOTE: allocation category of sub-area lists (0x011AD250), not modelled.
uint32_t g_subAreaListCategory = 0;

constexpr uint32_t kAreaHasItems = 0x40000000u;
constexpr uint32_t kAreaBlocked = 0x20000000u;  // NOTE: set for penalty class 15
constexpr uint32_t kEdgeConstrained = 0x400u;   // TrackingRecord::flags_48

int32_t CycleLength(const TrackingRecord* start) {
    int32_t n = 0;
    const TrackingRecord* e = start;
    do {
        ++n;
        e = e->prev_14;
    } while (e != start);
    return n;
}

}  // namespace

// @func 0x0065DA50 BuildSubAreas
// Records use the native layout (AreaList::RecordBytes).
area::AreaList* BuildSubAreas(const PodArray<OwnedRecord*>& faces, const area::Area& parent) {
    size_t bytes = area::AreaList::kRecordsOffset;
    for (int32_t i = 0; i < faces.count; ++i)
        bytes += area::AreaList::RecordBytes(
            uint32_t(CycleLength(static_cast<TrackingRecord*>(faces.data[i]->owner_8))));
    auto* list = static_cast<area::AreaList*>(r8::Memory().Allocate(uint32_t(bytes), g_subAreaListCategory));
    list->count_0 = uint32_t(faces.count);

    const uint32_t baseClass = (parent.shape_2C >> 20) & 0xF;
    auto* cursor = reinterpret_cast<uint8_t*>(list) + area::AreaList::kRecordsOffset;
    for (int32_t i = 0; i < faces.count; ++i) {
        OwnedRecord* face = faces.data[i];
        auto* const first = static_cast<TrackingRecord*>(face->owner_8);

        // Move the face's obstacles in front of the sub-area.
        auto* items = reinterpret_cast<area::SubAreaPrefix*>(cursor);
        items->items_0 = face->obstacles_24.data;
        items->count_4 = face->obstacles_24.count;
        items->capacity_8 = face->obstacles_24.capacity;
        face->obstacles_24.data = nullptr;
        face->obstacles_24.count = face->obstacles_24.capacity = 0;
        auto* sub = reinterpret_cast<area::Area*>(items + 1);

        Vec3 corners[128];
        int32_t n = 0;
        const TrackingRecord* e = first;
        do {
            corners[n++] = VertexPoint(e);
            e = e->prev_14;
        } while (e != first);
        const Vec3 center = r23::PolygonCentroid(corners, n);
        const float radius = MaxDistanceFrom(corners, n, center);
        const int32_t normalVertex = r13::FarthestPointFromLine(corners, n);
        area::InitAreaHeader(*sub, center, radius, uint32_t(n), (parent.ids_30 >> 31) != 0, 0x3FFFF, parent.PlanLayer(),
                             parent.GraphIndex(), parent.includeBits_24, uint32_t(normalVertex));
        sub->flags_28 |= kAreaHasItems;
        const uint32_t base = baseClass > 15 ? 15 : (baseClass == 0 ? 1 : baseClass);
        sub->shape_2C = (sub->shape_2C & ~0x00F00000u) | (base << 20);

        // Penalty class: the largest obstacle penalty (at least 1, at most 15); the
        // obstacles' blockage bits become the exclusion bits.
        uint32_t penalty = 1;
        uint32_t blockage = 0;
        const auto* obstacleList = static_cast<obstacles::Obstacle* const*>(items->items_0);
        for (int32_t k = 0; k < items->count_4; ++k) {
            const obstacles::Obstacle* o = obstacleList[k];
            penalty = std::max(penalty, uint32_t(int64_t(o->data_20.penalty)));
            blockage |= o->data_20.blockageFlags;
        }
        sub->shape_2C = (sub->shape_2C & ~0x000F0000u) | (std::min(penalty, 15u) << 16);
        if (penalty > 14) sub->flags_28 |= kAreaBlocked;
        sub->shape_2C = (sub->shape_2C & 0xFFFF0000u) | (blockage & 0xFFFF);
        face->subArea_1C = sub;

        area::Area::Edge* edges = sub->MutableEdges();
        e = first;
        for (int32_t k = 0; k < n; ++k, e = e->prev_14) {
            area::Area::Edge& out = edges[k];
            out.link_0 = nullptr;
            out.corner_4 = VertexPoint(e);
            uint32_t bits = 0xFFFF0000u | (e->flags_48 >> 20) | ((e->field_3C & 3) << 13);
            if (e->flags_48 & kEdgeStitch) bits |= 0x1000;
            if (e->flags_48 & kEdgeConstrained)
                bits |= 0x8000;
            else
                bits &= ~0x8000u;
            out.pad_10[0] = bits;
            out.pad_10[1] = 0;
            const_cast<TrackingRecord*>(e)->areaEdge_40 = &out;
        }
        cursor = reinterpret_cast<uint8_t*>(&edges[n]);
    }
    assert(area::CheckRecordLayout(list->First(), list->count_0, true));
    return list;
}

// @func 0x0065DFF8 ReplaceSubAreas
void ReplaceSubAreas(area::AreaList** slot, const area::Area& parent, const PodArray<OwnedRecord*>& faces) {
    area::AreaList* list = BuildSubAreas(faces, parent);
    area::FreeSubAreaList(slot);
    *slot = list;
}

// @func 0x00657F80 RebuildSubAreas
void RebuildSubAreas(area::Area& area, const PodArray<OwnedRecord*>& faces) {
    if (area.proxy_0) area.proxy_0->target_0 = nullptr;
    area::FreeSubAreaList(&area.subAreas_4);
    area.proxy_0 = nullptr;
    area::Area::Edge* edges = area.MutableEdges();
    for (uint32_t i = 0; i < area.EdgeCount(); ++i) edges[i].link_0 = nullptr;
    ReplaceSubAreas(&area.subAreas_4, area, faces);
}

}  // namespace navpower::spatial
