#include "middleware/navpower/NavSpatial.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower::spatial {

namespace {

// NOTE: the original reads "largest float" from runtime-initialised globals
// (0x011AD62C, 0x011AD9BC); both hold FLT_MAX.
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
// NOTE: the size recorded for 0x00659BB4 (5044 bytes) also spans two unreferenced routines
// at 0x00659E00 and 0x0065A524 (edge walks built on 0x006581D0 / 0x00659340); no code
// reaches them and they are not reproduced.
// @func 0x00659BB4 ClosestPointOnArea
Vec3 ClosestPointOnArea(const Area& area, const Vec3& p, int32_t* outEdge) {
    const Vec3& origin = area.Corner(0);
    const Vec3 normal = SafeNormalize(
        Cross(Sub(area.Corner(1), origin), Sub(area.Corner(area.NormalVertex()), origin)));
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

// @func 0x00A6BC50 AreaTree::FindNearest
void AreaTree::FindNearest(const Vec3& p, NearestAreaQuery& query) const {
    struct Pending {
        const AreaTreeNode* node;
        float distance;  // lower bound of the distance to anything below the node
    };
    Pending stack[256];
    int depth = 0;
    stack[depth++] = {root_4, 0.0f};
    const Vec3 local = small3::TransformPoint(toLocal_C, p);

    auto push = [&](const AreaTreeNode* node, float parentDistance, float d) {
        if (query.radius_4 > d) stack[depth++] = {node, std::max(parentDistance, d)};
    };

    while (depth > 0) {
        const Pending top = stack[--depth];
        if (top.distance >= query.radius_4) continue;
        const AreaTreeNode* node = top.node;

        if (node->word_0 & 0x80000000u) {
            const auto* area = reinterpret_cast<const Area*>(query.graph_20->areaBase_8 +
                                                             (node->word_0 & 0x7FFFFFFFu));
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

// @func 0x00618584 Graph::CollectNearestAreas
void Graph::CollectNearestAreas(const Vec3& p, NearestAreaQuery& query) const {
    tree_18.FindNearest(p, query);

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

// ---- BVH ---------------------------------------------------------------------------------

// @func 0x0067A5B8 AllocatePoolChunk
void* AllocatePoolChunk(uint32_t elementSize, uint32_t count, uint32_t category) {
    auto* chunk = static_cast<uint8_t*>(Heap().Allocate(elementSize * count + 4, category));
    *reinterpret_cast<void**>(chunk) = nullptr;  // link to the next chunk
    uint8_t* first = chunk + 4;
    for (uint32_t i = 0; i + 1 < count; ++i)
        *reinterpret_cast<void**>(first + i * elementSize) = first + (i + 1) * elementSize;
    *reinterpret_cast<void**>(first + (count - 1) * elementSize) = nullptr;
    return chunk;
}

void* NodePool::Take() {
    if (!freeList_10) {
        auto* chunk = static_cast<uint8_t*>(AllocatePoolChunk(elementSize_0, perChunk_4, category_8));
        *reinterpret_cast<void**>(chunk) = chunks_C;
        chunks_C = chunk;
        freeList_10 = chunk + 4;
        ++chunkCount_14;
    }
    void* node = freeList_10;
    freeList_10 = *static_cast<void**>(node);
    return node;
}

namespace {
struct BuildTask {
    BvhItem** items;
    int32_t count;
    BvhNode* node;
};
}  // namespace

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

// ---- graph index ---------------------------------------------------------------------------

// @func 0x00617164 GraphIndex::Rebuild
void GraphIndex::Rebuild() {
    SpaceGraphs& space = *owner_0;
    PodArray<BvhItem> items;
    items.category = r8::g_rangeCategory;
    if (space.graphCount_18 > 0) items.Reserve(space.graphCount_18);

    for (int32_t i = 0; i < space.slotCount_1C; ++i) {
        GraphBounds* graph = space.slots_20[i];
        if (!graph) continue;
        // Boxes are grown by the planner's connection distance, or when that is negative
        // by max(2 * context value, 5 * graph size).
        float margin = api::System().parts_8->planner_4->navgraphConnectionDist_28;
        if (!(margin >= 0.0f))
            margin = std::max(small2::GetCurrentContextValue() * 2.0f, graph->params_10->size_14 * 5.0f);
        small2::Box box = small2::ExpandBox(margin, graph->bounds_A4);
        items.PushBack({box, graph, nullptr});
    }

    if (tree_4) {
        reinterpret_cast<r8::ChainOwner*>(tree_4)->Clear();
        Heap().Free(tree_4);
    }
    auto* tree = static_cast<Bvh*>(Heap().Allocate(0x1C, r8::g_rangeCategory));
    reinterpret_cast<r8::RangeHolder*>(tree)->Init();
    tree_4 = tree;
    tree->Build(items);

    for (int32_t i = 0; i < items.count; ++i)
        static_cast<GraphBounds*>(items.data[i].payload_18)->leaf_BC = items.data[i].leaf_1C;
    items.Release();
}

// @func 0x00617520 GraphCursor::Begin
void GraphCursor::Begin(const Vec3& p, GraphIndex& index, float radius) {
    if (!index.owner_0->indexFrozen_4048 && (index.pending_18 > 0 || index.dirty_C != 0)) {
        index.pending_18 = 0;
        index.dirty_C = 0;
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
    while (extraIndex_2C < extra_28->count_68) {
        const auto* graph = static_cast<const GraphBounds*>(extra_28->data_64[extraIndex_2C]);
        if (radius_3C >= small3::DistanceToBox(point_30,
                                               reinterpret_cast<const small3::Aabb&>(graph->bounds_A4)))
            return;
        ++extraIndex_2C;
    }
}

bool GraphCursor::AtEnd() const { return tree_0.done_24 && extraIndex_2C >= extra_28->count_68; }

const Graph* GraphCursor::Current() const {
    // NOTE: graphs are stored as GraphBounds in the index; Graph is the same object.
    if (!tree_0.done_24) return static_cast<const Graph*>(tree_0.current_20->first_4);
    return static_cast<const Graph*>(extra_28->data_64[extraIndex_2C]);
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

template struct PodArray<BvhItem>;
template struct PodArray<NearestEntry>;

}  // namespace navpower::spatial
