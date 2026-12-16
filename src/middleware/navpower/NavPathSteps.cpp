// Planned-path step bookkeeping of the navigator route state (r23::TargetPair).
#include "middleware/navpower/NavRound23.h"

#include <cmath>
#include <cstring>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavUtil.h"

namespace navpower::r23 {

namespace {

template <typename T>
void EraseFront(spatial::PodArray<T>& array) {
    if (array.count <= 0) return;
    std::memmove(static_cast<void*>(array.data), static_cast<const void*>(array.data + 1),
                 sizeof(T) * static_cast<size_t>(array.count - 1));
    --array.count;
}

float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 NormalizedOrZero(const Vec3& v) {
    const float len = std::sqrt(Dot(v, v));
    const float inv = len - 1.0842022e-19f >= 0.0f ? 1.0f / len : 0.0f;
    return {v.x * inv, v.y * inv, v.z * inv};
}

// Path area records count their users in a sequence word at +0x28.
struct PathAreaRecord {
    uint8_t pad_0[0x28];
    util::SequenceWord users_28;
};

}  // namespace

// Takes / gives back one counted hold of a path area entry.
void HoldPathArea(WeakProxy* area) {
    if (!area) return;
    ++area->holders_4;
    if (area->target_0) reinterpret_cast<PathAreaRecord*>(area->target_0)->users_28.Increment();
}
void DropPathArea(WeakProxy* area) {
    if (!area) return;
    if (area->target_0) reinterpret_cast<PathAreaRecord*>(area->target_0)->users_28.Decrement();
    ReleaseWeakProxy(area);
}


// Copies a step into fresh storage, taking a reference on its link.
// NOTE: the original copies only the top four bits of flags_2C (the step flags).
static void CopyPathStep(PathStep& to, const PathStep& from) {
    to = from;
    if (to.link_28) to.link_28->refsAndFlags_4 += refs::RefBlock::kCountUnit;
}

// @func 0x00A72A60 ReservePathSteps
void ReservePathSteps(spatial::PodArray<PathStep>& list, int32_t capacity) {
    auto* storage = static_cast<PathStep*>(
        r8::Memory().Allocate(static_cast<uint32_t>(capacity) * sizeof(PathStep), list.category));
    for (int32_t i = 0; i < list.count; ++i) {
        CopyPathStep(storage[i], list.data[i]);
        if (list.data[i].link_28) refs::DropReference(list.data[i].link_28);
        list.data[i].link_28 = nullptr;
    }
    if (list.data) r8::Memory().Free(list.data);
    list.data = storage;
    list.capacity = capacity;
}

// @func 0x00A72E98 PushPathStep
void PushPathStep(spatial::PodArray<PathStep>& list, const PathStep& step) {
    if (list.count == list.capacity) {
        PathStep held;  // `step` may live in the storage being replaced
        CopyPathStep(held, step);
        ReservePathSteps(list, list.capacity ? list.capacity * 2 : 1);
        CopyPathStep(list.data[list.count], held);
        if (held.link_28) refs::DropReference(held.link_28);
    } else {
        CopyPathStep(list.data[list.count], step);
    }
    ++list.count;
}

// @func 0x00A72668 ReservePathAreas
void ReservePathAreas(spatial::PodArray<WeakProxy*>& list, int32_t capacity) {
    auto* storage = static_cast<WeakProxy**>(
        r8::Memory().Allocate(static_cast<uint32_t>(capacity) * sizeof(WeakProxy*), list.category));
    for (int32_t i = 0; i < list.count; ++i) {
        storage[i] = list.data[i];
        HoldPathArea(storage[i]);
        DropPathArea(list.data[i]);
        list.data[i] = nullptr;
    }
    if (list.data) r8::Memory().Free(list.data);
    list.data = storage;
    list.capacity = capacity;
}

// @func 0x00A72830 PushPathArea
void PushPathArea(spatial::PodArray<WeakProxy*>& list, WeakProxy* const& area) {
    if (list.count == list.capacity) {
        WeakProxy* const value = area;  // `area` may point into the storage being replaced
        HoldPathArea(value);
        ReservePathAreas(list, list.capacity ? list.capacity * 2 : 1);
        list.data[list.count] = value;
        HoldPathArea(value);
        DropPathArea(value);
    } else {
        list.data[list.count] = area;
        HoldPathArea(area);
    }
    ++list.count;
}

// @func 0x00648650 TargetPair::PopFrontStep
void TargetPair::PopFrontStep(bool dropMarkers) {
    EraseFront(list_98);

    if (pathAreas_A8.count > 0) {
        if (WeakProxy* front = pathAreas_A8.data[0]) {
            if (front->target_0) reinterpret_cast<PathAreaRecord*>(front->target_0)->users_28.Decrement();
            ReleaseWeakProxy(front);
        }
        EraseFront(pathAreas_A8);
    }

    if (pathSteps_B8.count > 0) {
        // The step flags travel with the step; the second-to-first flags stay in place.
        PathStep* steps = pathSteps_B8.data;
        if (steps[0].link_28) refs::DropReference(steps[0].link_28);
        for (int32_t i = 0; i + 1 < pathSteps_B8.count; ++i) {
            const uint32_t kept = steps[i].flags_2C & 0x0FFFFFFFu;
            steps[i] = steps[i + 1];
            steps[i].flags_2C = (steps[i + 1].flags_2C & 0xF0000000u) | kept;
        }
        --pathSteps_B8.count;
        // The new first step is no longer entered from a previous one.
        if (pathSteps_B8.count > 0) steps[0].flags_2C &= 0x3FFFFFFFu;
    }

    if (dropMarkers) {
        while (markers_DC.count > 0 && markers_DC.data[0].step_18 == 0) EraseFront(markers_DC);
        for (int32_t i = 0; i < markers_DC.count; ++i) --markers_DC.data[i].step_18;
    }

    if (pathLinks_C8.count > 0 && pathLinks_C8.data[0].step_4 == 0) {
        if (pathLinks_C8.data[0].link_0) refs::DropReference(pathLinks_C8.data[0].link_0);
        EraseFront(pathLinks_C8);
    }
    for (int32_t i = 0; i < pathLinks_C8.count; ++i) --pathLinks_C8.data[i].step_4;
}

// @func 0x00645CBC UnfoldPathStep
void UnfoldPathStep(int32_t index, const spatial::PodArray<const area::Area*>& areas,
                    spatial::PodArray<PathStep>& steps) {
    PathStep& step = steps.data[index];
    if (index == 0 || steps.data[index - 1].kind_24 == 1) {
        // Fresh frame: the step starts at its own entry and heads straight up by its length.
        const float length = std::sqrt(Dot(Sub(step.exit_C, step.entry_0), Sub(step.exit_C, step.entry_0)));
        step.unfoldedEntry_30 = step.entry_0;
        step.unfoldedExit_3C = {step.entry_0.x, step.entry_0.y + length, step.entry_0.z};
        return;
    }
    const PathStep& prev = steps.data[index - 1];
    const area::Area& area = *areas.data[index];

    // Direction of the previous unfolded step, and the fold axis between the previous
    // step's plane and this area's plane.
    const Vec3 dir = NormalizedOrZero(Sub(prev.unfoldedExit_3C, prev.unfoldedEntry_30));
    const Vec3& c0 = area.Corner(0);
    const Vec3 normal = NormalizedOrZero(Cross(Sub(area.Corner(1), c0), Sub(area.Corner(area.NormalVertex()), c0)));
    const Vec3 fold = Cross(prev.direction_18, normal);

    // Coordinates of a point relative to the previous step's entry: along the previous
    // normal and along the fold axis, placed back along the unfolded direction.
    // NOTE: the placement axes (dir, (dir.y, -dir.x, dir.z)) are as in the original.
    auto place = [&](const Vec3& p) {
        const Vec3 rel = Sub(p, prev.entry_0);
        const float along = Dot(prev.direction_18, rel);
        const float across = Dot(fold, rel);
        const Vec3& base = prev.unfoldedEntry_30;
        return Vec3{base.x + dir.x * along + dir.y * across,
                    base.y + dir.y * along - dir.x * across,
                    base.z + dir.z * along + dir.z * across};
    };
    step.unfoldedEntry_30 = place(step.entry_0);
    step.unfoldedExit_3C = place(step.exit_C);
}

// @func 0x00706BF8 GrowAreaWindow
bool GrowAreaWindow(const spatial::PodArray<const area::Area*>& areas, int32_t centre, int32_t target,
                    int32_t* outBefore, int32_t* outAfter) {
    constexpr int32_t kMaxBefore = 5, kMaxAfter = 9, kMaxExtra = 14, kMaxBytes = 3000;
    auto recordBytes = [](const area::Area* a) {
        // NOTE: the budget (kMaxBytes) is in PS3 record bytes, so measure the PS3 size.
        return static_cast<int32_t>(sizeof(area::DiskArea) + a->EdgeCount() * sizeof(area::DiskEdge));
    };
    auto adjacent = [](const area::Area* a, const area::Area* b) {
        return reinterpret_cast<const small3::Polygon*>(a)->IndexOfNeighbour(
                   reinterpret_cast<const small3::Polygon*>(b)) >= 0;
    };
    int32_t& before = *outBefore;
    int32_t& after = *outAfter;
    before = after = 0;
    bool reached = centre == target;
    int32_t bytes = recordBytes(areas.data[centre]);
    int32_t back = centre, front = centre;
    for (;;) {
        const int32_t sizeBefore = before + after;
        if (back != 0 && before < kMaxBefore && adjacent(areas.data[back - 1], areas.data[back])) {
            if (before + after >= kMaxExtra) return reached;
            bytes += recordBytes(areas.data[back - 1]);
            if (bytes > kMaxBytes) return reached;
            --back;
            ++before;
        }
        if (front != target && after < kMaxAfter && adjacent(areas.data[front], areas.data[front + 1])) {
            if (before + after >= kMaxExtra) return reached;
            bytes += recordBytes(areas.data[front + 1]);
            if (bytes > kMaxBytes) return reached;
            ++front;
            if (front == target) reached = true;
            ++after;
        }
        if (before + after == sizeBefore) return reached;
    }
}

}  // namespace navpower::r23

#include "middleware/navpower/NavAStar.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavRound13.h"

namespace navpower::r23 {

uint8_t g_traceRebuilds = 0;

namespace {
// Points `slot` at `target`'s weak proxy (taking a hold), letting go of the old one.
void RebindProxy(WeakProxy*& slot, WeakTarget* target) {
    if (slot && slot->target_0 == target) return;
    if (slot) ReleaseWeakProxy(slot);
    slot = target ? AcquireWeakProxy(target) : nullptr;
}
WeakTarget* TargetOf(const WeakProxy* proxy) { return proxy ? proxy->target_0 : nullptr; }
}  // namespace

// @func 0x006495DC TargetPair::RebuildAreaPath
bool TargetPair::RebuildAreaPath() {
    if (std::FILE* log = edgewalk::CurrentStampRegistry()->pathLog_3C)
        std::fprintf(log, "SmartPath::RebuildAreaPath(): m_pathDataTimestamp:%u\n", pathStamp_D8);
    if (g_traceRebuilds) async::ReportError("rebuilding path\n");

    list_98.count = 0;
    for (int32_t i = pathAreas_A8.count - 1; i >= 0; --i) {
        DropPathArea(pathAreas_A8.data[i]);
        pathAreas_A8.data[i] = nullptr;
    }
    pathAreas_A8.count = 0;
    for (int32_t i = pathSteps_B8.count - 1; i >= 0; --i) {
        if (refs::RefBlock* block = pathSteps_B8.data[i].link_28) refs::DropReference(block);
        pathSteps_B8.data[i].link_28 = nullptr;
    }
    pathSteps_B8.count = 0;
    for (int32_t i = pathLinks_C8.count - 1; i >= 0; --i) {
        if (refs::RefBlock* block = pathLinks_C8.data[i].link_0) refs::DropReference(block);
        pathLinks_C8.data[i].link_0 = nullptr;
    }
    pathLinks_C8.count = 0;

    if (layer_C >= 32) return false;
    const area::PlanLayer* layer = graphs_8->layers_8[layer_C];
    if (!layer) return false;
    WeakTarget* const start = TargetOf(resolvedArea_74);
    if (!start) return false;
    WeakTarget* const goal = TargetOf(resolvedSecondArea_90);
    if (!goal) return false;

    // With the path-sharing penalty on, this pair's own holds on the target objects and
    // resolved areas are let go during the search and taken again afterwards.
    PathCostSample cost{};
    cost.sample.w[0] = static_cast<uint32_t>(pathSpec_14.obstacleMode);
    cost.sample.w[1] = pathSpec_14.obstacleBlockageFlags;
    cost.sample.w[2] = pathSpec_14.areaUsageFlags;
    cost.sample.w[3] = pathSpec_14.linkUsageFlags;
    cost.sample.tag = pathSpec_14.usePathSharingPenalty ? 1 : 0;
    cost.sample.f14 = pathSpec_14.pathSharingPenalty;
    cost.sample.f18 = pathSpec_14.maxPathSharingPenalty;
    cost.maxDistance_1C = pathSpec_14.maxSearchDist;
    WeakTarget* firstObject = nullptr;
    WeakTarget* secondObject = nullptr;
    if (cost.sample.tag) {
        firstObject = TargetOf(first_40.object_C);
        secondObject = TargetOf(second_54.object_C);
        for (WeakProxy** proxy : {&first_40.object_C, &second_54.object_C, &resolvedArea_74, &resolvedSecondArea_90}) {
            if (*proxy) ReleaseWeakProxy(*proxy);
            *proxy = nullptr;
        }
    }

    // NOTE: the plan layer record is the link system the planner consults (+0x4020).
    const bool tryCorridor = flags_38[0] != 0;
    r13::CopiedWordArray* path = PlanAreaPath(
        reinterpret_cast<LinkSystem*>(const_cast<area::PlanLayer*>(layer)), resolvedPoint_68,
        reinterpret_cast<const area::Area*>(start), resolvedSecondPoint_84, reinterpret_cast<const area::Area*>(goal),
        cost, tryCorridor);

    if (cost.sample.tag) {
        RebindProxy(first_40.object_C, firstObject);
        RebindProxy(second_54.object_C, secondObject);
        RebindProxy(resolvedArea_74, start);
        RebindProxy(resolvedSecondArea_90, goal);
    }
    if (!path) return false;

    const auto n = static_cast<int32_t>(path->buffer_4.count);
    const auto* words = static_cast<const uint32_t*>(path->buffer_4.data);
    list_98.Reserve(n);
    if (pathAreas_A8.capacity < n) ReservePathAreas(pathAreas_A8, n);
    for (int32_t i = 0; i < n; ++i) {
        list_98.PushBack(words[i]);
        auto* area = reinterpret_cast<WeakTarget*>(static_cast<uintptr_t>(words[i]));
        WeakProxy* held = area ? AcquireWeakProxy(area) : nullptr;
        if (held && held->target_0) reinterpret_cast<PathAreaRecord*>(held->target_0)->users_28.Increment();
        PushPathArea(pathAreas_A8, held);
        DropPathArea(held);
    }
    delete path;
    return true;
}

}  // namespace navpower::r23

namespace navpower::r23 {

namespace {

using small3::Polygon;
using small3::PolygonEdgeRef;

const Polygon* AsPolygon(const area::Area* a) { return reinterpret_cast<const Polygon*>(a); }

// True when the areas around one corner of `edge` close up again, walking from neighbour to
// neighbour: stepping to the edge before the shared one circles the edge's end corner,
// stepping to the edge after it circles its start corner.
bool CornerSurrounded(PolygonEdgeRef edge, bool forward) {
    const Polygon* home = edge.polygon;
    for (;;) {
        const PolygonEdgeRef opposite = small3::OppositeEdge(edge);
        if (!opposite.polygon) return false;
        const int n = opposite.polygon->Count();
        edge = {opposite.polygon, forward ? (opposite.index + 1) % n : (opposite.index + n - 1) % n};
        if (edge.polygon == home) return true;
    }
}

Vec3 DirectionOrZero(const Vec3& from, const Vec3& to) { return NormalizedOrZero(Sub(to, from)); }

// Appends the step crossing custom link `link` (kind 1) and its PathLink record.
void PushLinkStep(const LinkHalf& link, spatial::PodArray<PathStep>& steps, spatial::PodArray<PathLink>& links) {
    refs::RefPtr ref{nullptr};
    // NOTE: the link half keeps its reference block at +4, like refs::ObjectWithBlock.
    ref.SetObject(reinterpret_cast<refs::ObjectWithBlock*>(const_cast<LinkHalf*>(&link)));

    PathStep step{};
    step.entry_0 = link.entry_8.p0;
    step.exit_C = link.entry_8.p1;
    step.direction_18 = DirectionOrZero(step.entry_0, step.exit_C);
    step.kind_24 = 1;
    step.link_28 = ref.block;
    step.flags_2C = 0;
    PushPathStep(steps, step);

    PathLink record{};
    record.link_0 = ref.block;
    record.step_4 = steps.count - 1;
    if (record.link_0) record.link_0->refsAndFlags_4 += refs::RefBlock::kCountUnit;
    links.PushBack(record);
    ref.Release();
}

void ClearSteps(spatial::PodArray<PathStep>& steps, spatial::PodArray<PathLink>& links) {
    for (int32_t i = steps.count - 1; i >= 0; --i) {
        if (refs::RefBlock* block = steps.data[i].link_28) refs::DropReference(block);
        steps.data[i].link_28 = nullptr;
    }
    steps.count = 0;
    for (int32_t i = links.count - 1; i >= 0; --i) {
        if (refs::RefBlock* block = links.data[i].link_0) refs::DropReference(block);
        links.data[i].link_0 = nullptr;
    }
    links.count = 0;
}

}  // namespace

// @func 0x0064A11C BuildPathSteps
bool BuildPathSteps(const Vec3& from, const Vec3& to, const spatial::PodArray<const area::Area*>& areas,
                    const LinkSearchFilter& filter, spatial::PodArray<PathStep>& steps,
                    spatial::PodArray<PathLink>& links) {
    const int32_t count = areas.count;
    if (count == 0) return true;
    if (count > 1 && steps.capacity < count) ReservePathSteps(steps, count);

    for (int32_t i = 0; i + 1 < count; ++i) {
        const area::Area* previous = i > 0 ? areas.data[i - 1] : nullptr;
        const area::Area* here = areas.data[i];
        const area::Area* next = areas.data[i + 1];
        const PolygonEdgeRef edge = small3::FindEdgeTo(AsPolygon(here), AsPolygon(next));

        if (!edge.polygon || edge.index == -1) {
            // Not adjacent: the areas must be joined by a custom link.
            const LinkHalf* link = FindCheapestLinkTo(here, next, from, filter);
            if (!link) {
                ClearSteps(steps, links);
                return false;
            }
            PushLinkStep(*link, steps, links);
            continue;
        }

        uint32_t flags = 0;
        if (here && previous) {
            const uint32_t n = here->EdgeCount();
            if (here->Edges()[(static_cast<uint32_t>(edge.index) + 1) % n].link_0 == previous)
                flags |= kStepPrevAfterEdge;
            if (here->Edges()[(static_cast<uint32_t>(edge.index) + n - 1) % n].link_0 == previous)
                flags |= kStepPrevBeforeEdge;
        }
        if (const LinkHalf* shortcut = FindShortcutLink(here, next, from, to, filter)) {
            PushLinkStep(*shortcut, steps, links);
            continue;
        }

        // Cross the shared edge: from its start corner to its end corner.
        const int n = edge.polygon->Count();
        PathStep step{};
        step.entry_0 = edge.polygon->vertices_38[edge.index].position;
        step.exit_C = edge.polygon->vertices_38[(edge.index + 1) % n].position;
        step.direction_18 = DirectionOrZero(step.entry_0, step.exit_C);
        step.kind_24 = 0;
        step.link_28 = nullptr;
        if (CornerSurrounded(edge, false)) flags |= kStepExitCornerInner;
        if (CornerSurrounded(edge, true)) flags |= kStepEntryCornerInner;
        step.flags_2C = flags;
        PushPathStep(steps, step);
    }

    PathStep last{};
    last.entry_0 = to;
    last.exit_C = to;
    last.kind_24 = 2;
    PushPathStep(steps, last);

    for (int32_t i = 0; i < steps.count; ++i) UnfoldPathStep(i, areas, steps);
    return true;
}

}  // namespace navpower::r23

#include <vector>
#include "middleware/navpower/NavSpatial.h"

namespace navpower::r23 {

namespace {

// list_98 keeps 32-bit area words; the step builders take an area list.
struct AreaListCopy {
    std::vector<const area::Area*> storage;
    spatial::PodArray<const area::Area*> list;
    explicit AreaListCopy(const spatial::PodArray<uint32_t>& words) {
        for (int32_t i = 0; i < words.count; ++i)
            storage.push_back(reinterpret_cast<const area::Area*>(static_cast<uintptr_t>(words.data[i])));
        list.data = storage.data();
        list.count = static_cast<int32_t>(storage.size());
        list.capacity = list.count;
    }
};

uint32_t AreaWordOf(const WeakProxy* proxy) {
    return proxy ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(proxy->target_0)) : 0;
}

uint64_t LayerGraphVersion(const spatial::SpaceGraphs& layer) {
    uint64_t version;
    std::memcpy(&version, layer.index_4024.pad_1C, sizeof(version));  // layer +0x4040
    return version;
}

}  // namespace

// @func 0x0064B864 TargetPair::UpdatePath
bool TargetPair::UpdatePath() {
    if (first_40.stamp_10 == g_staleTargetStamp || second_54.stamp_10 == g_staleTargetStamp) return false;
    if (layer_C >= 32 || !graphs_8->layers_8[layer_C]) return false;
    const spatial::SpaceGraphs* layer = spatial::GraphsOfLayer(*graphs_8, layer_C);

    bool rebuild = graphStamp_10 > pathStamp_D8 || filterStamp_34 > pathStamp_D8 || stamp_3C > pathStamp_D8 ||
                   list_98.count == 0;
    if (!rebuild && pathGraphVersion_110 != LayerGraphVersion(*layer)) {
        // The graph set changed: every area of the path must still exist.
        for (int32_t i = 0; i < pathAreas_A8.count && !rebuild; ++i)
            rebuild = !pathAreas_A8.data[i] || !pathAreas_A8.data[i]->target_0;
    }
    if (!rebuild) {
        // Every link the path takes must still be usable and allowed.
        for (int32_t i = 0; i < pathLinks_C8.count && !rebuild; ++i) {
            const refs::RefBlock* block = pathLinks_C8.data[i].link_0;
            const auto* link = block ? reinterpret_cast<const LinkHalf*>(block->object_0) : nullptr;
            rebuild = !link || !link->Usable() || (link->type_30->typeBits_2C & pathSpec_14.linkUsageFlags) == 0;
        }
    }

    if (!ResolveFirst()) return false;
    bool advanced = false;      // the agent moved on to the second path area
    bool markersDropped = false;
    if (!rebuild) {
        const uint32_t here = AreaWordOf(resolvedArea_74);
        if (list_98.count > 0 && list_98.data[0] == here) {
            // still in the first area
        } else if (list_98.count > 1 && list_98.data[1] == here) {
            markersDropped = markersStamp_EC >= pathStamp_D8;
            PopFrontStep(markersDropped);
            advanced = true;
        } else {
            rebuild = true;
        }
    }

    if (!ResolveSecond()) return false;
    if (!rebuild && secondStamp_94 > pathStamp_D8) {
        const uint32_t goal = AreaWordOf(resolvedSecondArea_90);
        const int32_t n = list_98.count;
        if (n > 0 && list_98.data[n - 1] == goal) {
            // The goal moved within the last area: move the final step.
            PathStep& last = pathSteps_B8.data[pathSteps_B8.count - 1];
            last.entry_0 = resolvedSecondPoint_84;
            last.exit_C = resolvedSecondPoint_84;
            AreaListCopy areas(list_98);
            UnfoldPathStep(pathSteps_B8.count - 1, areas.list, pathSteps_B8);
            advanced = true;
        } else if (n > 1 && list_98.data[n - 2] == goal) {
            // The goal moved back into the second-to-last area: drop the last area and its
            // step (and link), and turn the new last step into the final one.
            --list_98.count;
            DropPathArea(pathAreas_A8.data[pathAreas_A8.count - 1]);
            pathAreas_A8.data[--pathAreas_A8.count] = nullptr;
            PathStep& dropped = pathSteps_B8.data[pathSteps_B8.count - 1];
            if (dropped.link_28) refs::DropReference(dropped.link_28);
            dropped.link_28 = nullptr;
            --pathSteps_B8.count;
            if (pathLinks_C8.count != 0) {
                PathLink& tail = pathLinks_C8.data[pathLinks_C8.count - 1];
                if (tail.step_4 >= list_98.count - 1) {
                    if (tail.link_0) refs::DropReference(tail.link_0);
                    tail.link_0 = nullptr;
                    --pathLinks_C8.count;
                }
            }
            PathStep& last = pathSteps_B8.data[pathSteps_B8.count - 1];
            if (last.link_28) refs::DropReference(last.link_28);
            last = PathStep{};
            last.entry_0 = resolvedSecondPoint_84;
            last.exit_C = resolvedSecondPoint_84;
            last.kind_24 = 2;
            AreaListCopy areas(list_98);
            UnfoldPathStep(pathSteps_B8.count - 1, areas.list, pathSteps_B8);
            advanced = true;
        } else {
            rebuild = true;
        }
    }

    if (advanced) pathStamp_D8 = ++version_0;
    if (markersDropped) markersStamp_EC = ++version_0;

    if (rebuild) {
        list_98.count = 0;
        for (int32_t i = pathAreas_A8.count - 1; i >= 0; --i) {
            DropPathArea(pathAreas_A8.data[i]);
            pathAreas_A8.data[i] = nullptr;
        }
        pathAreas_A8.count = 0;
        for (int32_t i = pathSteps_B8.count - 1; i >= 0; --i) {
            if (refs::RefBlock* block = pathSteps_B8.data[i].link_28) refs::DropReference(block);
            pathSteps_B8.data[i].link_28 = nullptr;
        }
        pathSteps_B8.count = 0;
        for (int32_t i = pathLinks_C8.count - 1; i >= 0; --i) {
            if (refs::RefBlock* block = pathLinks_C8.data[i].link_0) refs::DropReference(block);
            pathLinks_C8.data[i].link_0 = nullptr;
        }
        pathLinks_C8.count = 0;
    }

    if (list_98.count == 0) {
        if (!RebuildAreaPath()) return false;
        LinkSearchFilter filter{};
        filter.mode_0 = pathSpec_14.obstacleMode;
        filter.exclusion_4 = pathSpec_14.obstacleBlockageFlags;
        filter.inclusion_8 = pathSpec_14.areaUsageFlags;
        filter.linkTypes_C = pathSpec_14.linkUsageFlags;
        AreaListCopy areas(list_98);
        if (!BuildPathSteps(resolvedPoint_68, resolvedSecondPoint_84, areas.list, filter, pathSteps_B8, pathLinks_C8))
            return false;
        pathStamp_D8 = ++version_0;
    }
    pathGraphVersion_110 = LayerGraphVersion(*layer);
    return true;
}

}  // namespace navpower::r23

namespace navpower::r23 {

// @func 0x0064C6EC TargetPair::HasPath
int32_t TargetPair::HasPath() { return UpdatePath() ? 1 : 0; }

// @func 0x0064C724 TargetPair::NextPathLink
LinkHalf* TargetPair::NextPathLink() {
    if (!UpdatePath() || pathLinks_C8.count == 0) return nullptr;
    const refs::RefBlock* block = pathLinks_C8.data[0].link_0;
    return block ? reinterpret_cast<LinkHalf*>(block->object_0) : nullptr;
}

// @func 0x0064C65C TargetPair::UpdatedAreaPath
const spatial::PodArray<uint32_t>* TargetPair::UpdatedAreaPath(int32_t* count) {
    *count = 0;
    if (!UpdatePath()) return nullptr;
    *count = pathLinks_C8.count == 0 ? list_98.count : pathLinks_C8.data[0].step_4 + 1;
    return &list_98;
}

}  // namespace navpower::r23
