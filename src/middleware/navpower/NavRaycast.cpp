#include "middleware/navpower/NavRaycast.h"

#include <cmath>

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavPlayback.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound30.h"
#include "middleware/navpower/NavSpace.h"

namespace navpower::raycast {

namespace {

float Component(const Vec3& v, uint32_t axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }
Vec3 PointAlong(const Vec3& origin, const Vec3& dir, float t) {
    return {origin.x + dir.x * t, origin.y + dir.y * t, origin.z + dir.z * t};
}

bool IsLeaf(const spatial::BvhNode* node) { return (node->word_0 & 0x80000000u) != 0; }
const spatial::BvhNode* FirstChild(const spatial::BvhNode* node) {
    return static_cast<const spatial::BvhNode*>(node->first_4);
}
const small3::Aabb& BoxOf(const spatial::BvhNode* node) {
    return reinterpret_cast<const small3::Aabb&>(node->box_10);
}

}  // namespace

// @func 0x0066CC24 SegmentCursor::Begin
void SegmentCursor::Begin(const Vec3& start, const Vec3& end, const spatial::Bvh* tree) {
    from = start;
    to = end;
    done = false;
    leaf = nullptr;
    depth = 0;
    if (!tree->root_0) {
        done = true;
        return;
    }
    stack[depth++] = tree->root_0;
    Advance();
}

// @func 0x0066BDC8 SegmentCursor::Advance
void SegmentCursor::Advance() {
    while (depth > 0) {
        const spatial::BvhNode* node = stack[--depth];
        if (IsLeaf(node)) {
            if (r30::SegmentOverlapsBox(from, to, BoxOf(node))) {
                leaf = node;
                return;
            }
            continue;
        }
        // Inner node: only the split axis is tested here (the leaf test is exact). The
        // child on the start point's side is pushed last so it is walked first.
        const uint32_t axis = (node->word_0 >> 28) & 7;
        const spatial::BvhNode* first = FirstChild(node);
        const spatial::BvhNode* second = node->second_8;
        const float a = Component(from, axis), b = Component(to, axis);
        const float lo = a < b ? a : b, hi = a < b ? b : a;
        const bool hitsFirst = lo <= Component(first->box_10.max, axis);
        const bool hitsSecond = hi >= Component(second->box_10.min, axis);
        const bool startInFirst = Component(first->box_10.max, axis) - a >= a - Component(second->box_10.min, axis);
        const spatial::BvhNode* nearChild = startInFirst ? first : second;
        const spatial::BvhNode* farChild = startInFirst ? second : first;
        const bool hitsNear = startInFirst ? hitsFirst : hitsSecond;
        const bool hitsFar = startInFirst ? hitsSecond : hitsFirst;
        if (hitsFar && depth < 256) stack[depth++] = farChild;
        if (hitsNear && depth < 256) stack[depth++] = nearChild;
    }
    done = true;
}

// @func 0x00A6C4B0 RaycastAreaTree
bool RaycastAreaTree(const area::Graph& graph, const Vec3& origin, const Vec3& dir, float* maxT,
                     const area::Area** hitArea) {
    const spatial::AreaTree& tree = graph.tree_18;
    // The tree is walked in its own frame; the areas are tested in space coordinates.
    const Vec3 localFrom = small3::TransformPoint(tree.toLocal_C, origin);
    small3::Mat34 rotation{};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) rotation.m[r][c] = c < 3 ? tree.toLocal_C.m[r][c] : 0.0f;
    const Vec3 localDir = small3::TransformByRows(rotation, dir);
    Vec3 localTo = PointAlong(localFrom, localDir, *maxT);

    const spatial::AreaTreeNode* stack[256];
    int depth = 0;
    stack[depth++] = tree.root_4;
    bool hit = false;
    auto test = [&](const area::Area& a) {
        if (!r23::RayHitsArea(a, origin, dir, maxT, hitArea)) return;
        hit = true;
        localTo = PointAlong(localFrom, localDir, *maxT);
    };
    while (depth > 0) {
        const spatial::AreaTreeNode* node = stack[--depth];
        if (node->word_0 & 0x80000000u) {
            const area::Area* a = area::StaticAreaAt(graph.areaBase_8, node->word_0 & 0x7FFFFFFFu);
            const area::AreaList* subAreas = a->subAreas_4;
            if (subAreas && subAreas->count_0 != 0) {
                const area::Area* sub = subAreas->First();
                for (uint32_t i = 0; i < subAreas->count_0; ++i, sub = sub->NextSubArea()) test(*sub);
            } else {
                test(*a);
            }
            continue;
        }
        const uint32_t axis = (node->word_0 >> 28) & 7;
        const float a = Component(localFrom, axis), b = Component(localTo, axis);
        const float lo = a < b ? a : b, hi = a < b ? b : a;
        const spatial::AreaTreeNode* first = node + 1;
        const auto* second = reinterpret_cast<const spatial::AreaTreeNode*>(
            reinterpret_cast<const uint8_t*>(node) + (node->word_0 & 0x0FFFFFFFu));
        const bool hitsFirst = lo <= node->firstMax_4;
        const bool hitsSecond = hi >= node->secondMin_8;
        // Walk the child on the start point's side first.
        const bool startInFirst = node->firstMax_4 - a >= a - node->secondMin_8;
        if (startInFirst) {
            if (hitsSecond && depth < 256) stack[depth++] = second;
            if (hitsFirst && depth < 256) stack[depth++] = first;
        } else {
            if (hitsFirst && depth < 256) stack[depth++] = first;
            if (hitsSecond && depth < 256) stack[depth++] = second;
        }
    }
    return hit;
}

// @func 0x0061CF3C RaycastGraph
bool RaycastGraph(const area::Graph& graph, const Vec3& origin, const Vec3& dir, float* maxT,
                  const area::Area** hitArea) {
    bool hit = RaycastAreaTree(graph, origin, dir, maxT, hitArea);
    // Dynamic areas: a bounding-sphere test against the ray's line, then the exact test.
    auto test = [&](const area::Area& a) {
        const Vec3 d{a.center_10.x - origin.x, a.center_10.y - origin.y, a.center_10.z - origin.z};
        const float along = d.x * dir.x + d.y * dir.y + d.z * dir.z;
        const Vec3 closest = PointAlong(origin, dir, along);
        const float ex = a.center_10.x - closest.x, ey = a.center_10.y - closest.y, ez = a.center_10.z - closest.z;
        if (ex * ex + ey * ey + ez * ez > a.radius_1C * a.radius_1C) return;
        if (r23::RayHitsArea(a, origin, dir, maxT, hitArea)) hit = true;
    };
    const small2::BoundedPtrList& owners = graph.dynamicAreas_64;
    for (int32_t i = 0; i < owners.count_68; ++i) {
        const auto* owner = static_cast<const area::Area*>(owners.data_64[i]);
        const area::AreaList* list = owner->subAreas_4;
        if (list && list->count_0 != 0) {
            const area::Area* sub = list->First();
            for (uint32_t k = 0; k < list->count_0; ++k, sub = sub->NextSubArea()) test(*sub);
        } else {
            test(*owner);
        }
    }
    return hit;
}

// @func 0x0061D17C RaycastLayer
bool RaycastLayer(spatial::SpaceGraphs& layer, const Vec3& origin, const Vec3& dir, float* maxT,
                  const area::Area** hitArea) {
    spatial::GraphIndex& index = layer.index_4024;
    // The segment walk only sees the tree: fold pending and unindexed graphs in first.
    if (!layer.indexFrozen_4048 && (index.pending_18 > 0 || index.unindexed_8.count != 0)) {
        index.pending_18 = 0;
        index.unindexed_8.count = 0;
        index.Rebuild();
    }
    SegmentCursor cursor;
    cursor.Begin(origin, PointAlong(origin, dir, *maxT), index.tree_4);
    bool hit = false;
    while (!cursor.done) {
        if (RaycastGraph(*cursor.Current(), origin, dir, maxT, hitArea)) {
            hit = true;
            cursor.to = PointAlong(origin, dir, *maxT);
        }
        cursor.Advance();
    }
    return hit;
}

// @func 0x0061D360 RaycastPlanLayer
bool RaycastPlanLayer(const area::PlanLayerTable& table, const Vec3& origin, const Vec3& dir, uint32_t layer,
                      float* maxT, const area::Area** hitArea) {
    spatial::SpaceGraphs* graphs = spatial::GraphsOfLayer(table, layer);
    if (!graphs) return false;
    return RaycastLayer(*graphs, origin, dir, maxT, hitArea);
}

// @func 0x006313D4 CollideSegmentWithSpaces
bool CollideSegmentWithSpaces(const Vec3& startPos, const Vec3& endPos, uint32_t layer,
                              const area::PlanLayerTable* const* tables, int32_t count, SegmentHit& result) {
    result.position = endPos;
    result.area.Clear();
    result.hit = false;
    const Vec3 d{endPos.x - startPos.x, endPos.y - startPos.y, endPos.z - startPos.z};
    float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (length < 1.0842022e-19f) return false;
    const Vec3 dir{d.x / length, d.y / length, d.z / length};

    float maxT = length;
    const area::Area* hitArea = nullptr;
    const area::Space* hitSpace = nullptr;
    for (int32_t i = 0; i < count; ++i) {
        // NOTE: the original asks the table for its space through a virtual (slot 5).
        const area::Space* space = tables[i]->space_4;
        const Vec3 localFrom = small3::TransformPoint(space->transform_7C, startPos);
        const Vec3 localDir = small3::TransformByRows(space->Rotation(), dir);
        if (RaycastPlanLayer(*tables[i], localFrom, localDir, layer, &maxT, &hitArea)) hitSpace = space;
    }
    if (!hitArea || !hitSpace) return result.hit;
    result.position = PointAlong(startPos, dir, maxT);
    result.area.Set(hitSpace, reinterpret_cast<spaces::Trackable*>(const_cast<area::Area*>(hitArea)));
    result.hit = true;
    return true;
}

}  // namespace navpower::raycast

namespace navpower::api {

// NOTE: with profiling enabled the original also times this query into a profiler slot.
// @func 0x006317D0 CollideLineSegmentAndNavGraph
bool CollideLineSegmentAndNavGraph(const small3::SharedRef& space, const small::Vec3* startPos,
                                   const small::Vec3* endPos, uint32_t layer, raycast::SegmentHit* result) {
    NavLock lock;
    replay::LogCollideLineSegmentAndNavGraph(reinterpret_cast<replay::SpaceHandle>(&space), startPos, endPos,
                                             layer);
    const area::Space* spaceObj = spaces::SpaceOf(space);
    if (!spaceObj) {
        result->position = *endPos;
        result->area.Clear();
        result->hit = false;
        return false;
    }
    const area::PlanLayerTable* table = spaceObj->PlanLayers();
    return raycast::CollideSegmentWithSpaces(*startPos, *endPos, layer, &table, 1, *result);
}

// @func 0x00631A88 CollideLineSegmentAndNavGraphInAllSpaces
bool CollideLineSegmentAndNavGraphInAllSpaces(const small::Vec3* startPos, const small::Vec3* endPos,
                                              uint32_t layer, raycast::SegmentHit* result) {
    NavLock lock;
    replay::LogCollideLineSegmentAndNavGraphInAllSpaces(startPos, endPos, layer);
    const PlannerSettings& planner = *System().parts_8->planner_4;
    return raycast::CollideSegmentWithSpaces(*startPos, *endPos, layer, planner.spaceTables_4.data,
                                             planner.spaceTables_4.count, *result);
}

}  // namespace navpower::api

namespace navpower::replay {

// @func 0x00639C20 PlayCollideLineSegmentAndNavGraph
bool PlayCollideLineSegmentAndNavGraph(RecordReader& r) {
    uint32_t spaceId = 0, layer = 0;
    Vec3 startPos{}, endPos{};
    r.ReadU32("spaceID", &spaceId, 0);
    r.ReadVec3("startPos", &startPos);
    r.ReadVec3("endPos", &endPos);
    r.ReadU32("layer", &layer, 0);
    raycast::SegmentHit hit;
    api::CollideLineSegmentAndNavGraph(spaces::FindSpaceRef(static_cast<int32_t>(spaceId)), &startPos, &endPos,
                                       layer, &hit);
    hit.area.Clear();
    return true;
}

}  // namespace navpower::replay

namespace navpower::replay {

// @func 0x0063B29C PlayCollideLineSegmentAndNavGraphInAllSpaces
bool PlayCollideLineSegmentAndNavGraphInAllSpaces(RecordReader& r) {
    uint32_t layer = 0;
    Vec3 startPos{}, endPos{};
    r.ReadVec3("startPos", &startPos);
    r.ReadVec3("endPos", &endPos);
    r.ReadU32("layer", &layer, 0);
    raycast::SegmentHit hit;
    api::CollideLineSegmentAndNavGraphInAllSpaces(&startPos, &endPos, layer, &hit);
    hit.area.Clear();
    return true;
}

}  // namespace navpower::replay
