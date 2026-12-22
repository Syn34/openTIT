// NavPower area path planning (PPU A* search and planner entry points).
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavAStar.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <vector>

#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower::r23 {

namespace {

using area::Area;

Area& Mutable(const Area* a) { return *const_cast<Area*>(a); }

float Distance(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// Search filter words of the cost params: w[0] exclusion mode, w[1] exclusion bits,
// w[2] inclusion bits, w[3] allowed custom link types.
bool InclusionMiss(const Area* a, const small3::SampleOut& p) {
    return a->includeBits_24 != 0 && (p.w[2] & a->includeBits_24) == 0;
}
bool ExcludedDynamic(const Area* a, const small3::SampleOut& p) {
    if (!a->IsDynamic()) return false;
    const uint32_t bits = a->ExcludeBits();
    return p.w[0] == 0 ? (p.w[1] & bits) != 0 : (p.w[1] & ~bits) == 0;
}

// Restricted areas are only entered from areas that are restricted the same way.
bool MayEnter(const Area* from, const Area* next, const small3::SampleOut& p) {
    if (InclusionMiss(next, p) && !InclusionMiss(from, p)) return false;
    if (ExcludedDynamic(next, p) && !ExcludedDynamic(from, p)) return false;
    return true;
}

// Admissible straight-line estimate to the goal (one below the truncated value).
uint32_t Heuristic(const Area* a, const PathSearchJob& job) {
    if (!job.useHeuristic_40) return 0;
    auto h = static_cast<int32_t>(Distance(a->center_10, job.goalPosition_8) * job.params_1C.weight);
    if (h != 0) --h;
    return static_cast<uint32_t>(h);
}

uint32_t& SearchCost(const Area* a) { return Mutable(a).pad_20; }

// Records a cheaper way into `next` (cost `g` from `from`) and queues or re-keys it.
void Relax(const Area* from, const Area* next, uint32_t g, PathSearchJob& job, KeyedMinHeap& open) {
    const auto stamp = static_cast<uint16_t>(job.stamp_14);
    if (edgewalk::VisitStamp(*next) != stamp) {
        SearchCost(next) = g;
        Mutable(next).searchParent_C = from;
        open.Push(next, g + Heuristic(next, job));
        edgewalk::SetVisitStamp(Mutable(next), stamp);
        return;
    }
    if (SearchCost(next) <= g) return;
    SearchCost(next) = g;
    Mutable(next).searchParent_C = from;
    for (int32_t i = 1; i < open.slots.count; ++i) {
        if (open.slots.data[i].area != next) continue;
        open.UpdateKey(&open.slots.data[i], g + Heuristic(next, job));
        break;
    }
}

const LinkHalf* FirstLink(const Area* a) {
    return a->links_8;
}

// Removes and returns the cheapest open area (slot 0 is the unused root sentinel).
const Area* PopCheapest(KeyedMinHeap& open) {
    auto* d = open.slots.data;
    const Area* top = d[1].area;
    d[1] = d[open.slots.count - 1];
    const auto n = static_cast<uint32_t>(--open.slots.count);
    for (uint32_t i = 1;;) {
        uint32_t child = 2 * i;
        if (child >= n) break;
        if (child + 1 < n && !(d[child].key < d[child + 1].key)) child += 1;
        if (d[child].key > d[i].key) break;
        std::swap(d[i], d[child]);
        i = child;
    }
    return top;
}

}  // namespace

// @func 0x00A717B0 ExpandSearchArea
void ExpandSearchArea(const Area* area, PathSearchJob& job, KeyedMinHeap& open) {
    const small3::SampleOut& params = job.params_1C;
    // NOTE: the original hands the job itself to the step cost as "graph", so the integer
    // base cost is the job's word at +0x14 (the visit stamp).
    PathCostGraph graph{};
    graph.stepCost_14 = job.stamp_14;
    const uint32_t here = SearchCost(area);

    for (uint32_t i = 0; i < area->EdgeCount(); ++i) {
        const Area* next = area->Edges()[i].link_0;
        if (!next || !MayEnter(area, next, params)) continue;
        const uint32_t g = here + AreaStepCost(&graph, area, next, params, nullptr, job.integerCost_18 != 0);
        if (job.maxCost_3C < g) continue;
        Relax(area, next, g, job, open);
    }

    for (const LinkHalf* link = FirstLink(area); link; link = link->next_28) {
        if (!link->Usable() || (link->type_30->typeBits_2C & params.w[3]) == 0) continue;
        if (!link->partner_24 || !link->partner_24->owner_20) continue;
        const auto* next = link->partner_24->owner_20;
        if (!MayEnter(area, next, params)) continue;
        const uint32_t g = here + AreaStepCost(&graph, area, next, params, link->type_30, job.integerCost_18 != 0);
        if (job.maxCost_3C < g) continue;
        Relax(area, next, g, job, open);
    }
}

// @func 0x006438BC RunPathSearchOnPpu
void RunPathSearchOnPpu(PathSearchJob& job) {
    KeyedMinHeap open;
    open.slots.category = small2::g_defaultTag;
    open.slots.Reserve(100);
    open.slots.PushBack({nullptr, 0});  // root sentinel: the heap is 1-based

    open.Push(job.start_0, 0);
    Mutable(job.start_0).searchParent_C = nullptr;
    edgewalk::SetVisitStamp(Mutable(job.start_0), static_cast<uint16_t>(job.stamp_14));
    SearchCost(job.start_0) = 0;

    while (open.slots.count > 1) {
        const Area* area = PopCheapest(open);
        if (area == job.goal_4) break;
        ExpandSearchArea(area, job, open);
    }
    open.slots.Release();
}

// @func 0x00643C40 FindAreaPath
r13::CopiedWordArray* FindAreaPath(const Vec3& from, const Area* start, const Vec3& to, const Area* goal,
                                   const PathCostSample& cost, bool integerCost) {
    if (!start || !goal) return nullptr;

    edgewalk::StampRegistry* registry = nullptr;
    edgewalk::AcquireVisitStamp(&registry);
    uint32_t stamp = registry->stamp_18;

    // Costs are in thousandths of the current context's unit.
    const float scale = 1000.0f / small2::GetCurrentContextValue();
    uint32_t maxCost = 0xFFFFFFFFu;
    if (cost.maxDistance_1C > 0.0f && scale * cost.maxDistance_1C < 4294967296.0f)
        maxCost = static_cast<uint32_t>(scale * cost.maxDistance_1C);

    // The end areas are searched from the actual end points: their centres are moved there
    // for the duration of the search (and the edge costs recomputed for integer searches).
    const Vec3 startCentre = start->center_10;
    const Vec3 goalCentre = goal->center_10;
    auto asPolygon = [](const Area* a) -> small3::Polygon& {
        return *reinterpret_cast<small3::Polygon*>(const_cast<Area*>(a));  // same record
    };
    Mutable(start).center_10 = from;
    if (integerCost) AssignEdgeCosts(asPolygon(start));
    Mutable(goal).center_10 = to;
    if (integerCost) AssignEdgeCosts(asPolygon(goal));

    void* storage = r8::Memory().Allocate(sizeof(PathSearchJob), r13::g_wordArrayCategory);
    auto* job = new (storage) PathSearchJob{};
    job->goalPosition_8 = to;
    job->stamp_14 = stamp;
    job->integerCost_18 = integerCost ? 1 : 0;
    small3::ConvertSample(job->params_1C, cost.sample, scale);
    job->start_0 = start;
    job->goal_4 = goal;
    job->useHeuristic_40 = 1;
    job->maxCost_3C = maxCost;
    if (RunPathSearchJobOnSpu(job) != 0) {
        edgewalk::AdvanceVisitStamp(&registry);
        stamp = registry->stamp_18;
        job->stamp_14 = stamp;
        RunPathSearchOnPpu(*job);
    }
    r8::Memory().Free(job);

    HeapArray<const Area*> path;
    path.category = r13::g_wordArrayCategory;
    if (edgewalk::VisitStamp(*goal) == static_cast<uint16_t>(stamp))
        edgewalk::TraceSearchPath(start, goal, static_cast<uint16_t>(stamp), &path);

    Mutable(start).center_10 = startCentre;
    if (integerCost) AssignEdgeCosts(asPolygon(start));
    Mutable(goal).center_10 = goalCentre;
    if (integerCost) AssignEdgeCosts(asPolygon(goal));

    r13::CopiedWordArray* result = nullptr;
    if (path.count != 0) {
        std::reverse(path.data, path.data + path.count);  // traced goal first
        void* block = r8::Memory().Allocate(sizeof(r13::CopiedWordArray), g_corridorRecordCategory);
        result = new (block) r13::CopiedWordArray(r13::WordArray{path.data, path.count});
    }
    if (path.data) r8::Memory().Free(path.data);
    registry->stampTaken_1C = 0;
    return result;
}

// @func 0x006433C0 FloodFillAreas
void FloodFillAreas(const Area* start, const PathCostSample& cost, int32_t limit, HeapArray<const Area*>& out) {
    if (!start) return;
    edgewalk::StampRegistry* registry = nullptr;
    edgewalk::AcquireVisitStamp(&registry);
    const uint32_t stamp = registry->stamp_18;

    const float scale = 1000.0f / small2::GetCurrentContextValue();
    uint32_t maxCost = 0xFFFFFFFFu;
    if (cost.maxDistance_1C > 0.0f && scale * cost.maxDistance_1C < 4294967296.0f)
        maxCost = static_cast<uint32_t>(scale * cost.maxDistance_1C);

    PathSearchJob job{};
    job.start_0 = start;
    job.goal_4 = nullptr;
    job.goalPosition_8 = start->center_10;
    job.stamp_14 = stamp;
    job.integerCost_18 = edgewalk::CurrentStampRegistry()->lazyEdgeCosts_14 ? 0 : 1;
    small3::ConvertSample(job.params_1C, cost.sample, scale);
    job.maxCost_3C = maxCost;
    job.useHeuristic_40 = 0;  // plain Dijkstra

    KeyedMinHeap open;
    open.slots.category = small2::g_defaultTag;
    open.slots.Reserve(100);
    open.slots.PushBack({nullptr, 0});  // root sentinel: the heap is 1-based
    open.Push(start, 0);
    Mutable(start).searchParent_C = nullptr;
    edgewalk::SetVisitStamp(Mutable(start), static_cast<uint16_t>(stamp));
    SearchCost(start) = 0;

    while (open.slots.count > 1 && out.count < limit) {
        const Area* area = PopCheapest(open);
        out.PushBack(area);
        ExpandSearchArea(area, job, open);
    }
    open.slots.Release();
    registry->stampTaken_1C = 0;
}

namespace {
bool PenalisedArea(const Area* a, const small3::SampleOut& p) {
    const uint32_t bits = a->ExcludeBits();
    return p.w[0] == 0 ? (p.w[1] & bits) != 0 : (p.w[1] & ~bits) == 0;
}
float BaseTraversalClass(const Area* a) { return static_cast<float>((a->shape_2C >> 20) & 0xF); }
float PenaltyTraversalClass(const Area* a) { return static_cast<float>((a->shape_2C >> 16) & 0xF); }

// Goal markers: bit 30 of the area's id word flags the areas a multi-goal search looks for.
constexpr uint32_t kGoalMarker = 0x40000000u;
bool IsGoal(const Area* a) { return (a->ids_30 & kGoalMarker) != 0; }
}  // namespace

// @func 0x00642D34 GoalArrivalCost
float GoalArrivalCost(const Vec3& startPos, const Area* start, const Vec3& goalPos, const Area* goal,
                      const small3::SampleOut& params) {
    if (start == goal) {
        float traversal = BaseTraversalClass(goal);
        if (PenalisedArea(goal, params)) traversal = std::max(traversal, PenaltyTraversalClass(goal));
        return traversal * Distance(goalPos, startPos);
    }
    // Cost of reaching the area before the goal, plus the walk from its centre to the goal.
    const Area* parent = goal->searchParent_C;
    float traversal = (BaseTraversalClass(parent) + BaseTraversalClass(goal)) * 0.5f;
    if (PenalisedArea(parent, params)) traversal = std::max(traversal, PenaltyTraversalClass(parent));
    return traversal * Distance(goalPos, parent->center_10) +
           static_cast<float>(SearchCost(parent)) / params.weight;
}

// @func 0x006440D8 SearchToMultipleGoals
void SearchToMultipleGoals(const Vec3& startPos, const Area* start, const PathCostSample& cost, bool generatePaths,
                           spatial::PodArray<MultiGoalRecord>& goals) {
    if (!start) return;
    edgewalk::StampRegistry* registry = nullptr;
    edgewalk::AcquireVisitStamp(&registry);
    const uint32_t stamp = registry->stamp_18;

    const float scale = 1000.0f / small2::GetCurrentContextValue();
    uint32_t maxCost = 0xFFFFFFFFu;
    if (cost.maxDistance_1C > 0.0f && scale * cost.maxDistance_1C < 4294967296.0f)
        maxCost = static_cast<uint32_t>(scale * cost.maxDistance_1C);

    // The start area is searched from the actual start point.
    const Vec3 startCentre = start->center_10;
    Mutable(start).center_10 = startPos;
    const bool integerCost = !edgewalk::CurrentStampRegistry()->lazyEdgeCosts_14;
    auto asPolygon = [](const Area* a) -> small3::Polygon& {
        return *reinterpret_cast<small3::Polygon*>(const_cast<Area*>(a));  // same record
    };
    if (integerCost) AssignEdgeCosts(asPolygon(start));

    PathSearchJob job{};
    job.start_0 = start;
    job.goal_4 = nullptr;
    job.goalPosition_8 = startPos;
    job.stamp_14 = stamp;
    job.integerCost_18 = integerCost ? 1 : 0;
    small3::ConvertSample(job.params_1C, cost.sample, scale);
    job.maxCost_3C = maxCost;
    job.useHeuristic_40 = 0;  // plain Dijkstra

    // Mark the goal areas (several goals may share one).
    int32_t distinctGoals = 0;
    for (int32_t i = 0; i < goals.count; ++i) {
        Area& a = Mutable(goals.data[i].area_C);
        if (!IsGoal(&a)) ++distinctGoals;
        a.ids_30 |= kGoalMarker;
    }

    KeyedMinHeap open;
    open.slots.category = small2::g_defaultTag;
    open.slots.Reserve(100);
    open.slots.PushBack({nullptr, 0});  // root sentinel: the heap is 1-based
    open.Push(start, 0);
    Mutable(start).searchParent_C = nullptr;
    edgewalk::SetVisitStamp(Mutable(start), static_cast<uint16_t>(stamp));
    SearchCost(start) = 0;

    // Expand in cost order until every goal area has been taken off the open list.
    int32_t found = 0;
    while (open.slots.count > 1) {
        const Area* area = PopCheapest(open);
        if (IsGoal(area) && ++found == distinctGoals) break;
        ExpandSearchArea(area, job, open);
    }

    for (int32_t i = 0; i < goals.count; ++i) {
        MultiGoalRecord& goal = goals.data[i];
        if (edgewalk::VisitStamp(*goal.area_C) == static_cast<uint16_t>(stamp)) {
            goal.reached_14 = true;
            goal.cost_18 = GoalArrivalCost(startPos, start, goal.position_0, goal.area_C, job.params_1C);
            if (generatePaths) {
                edgewalk::TraceSearchPath(start, goal.area_C, static_cast<uint16_t>(stamp), &goal.path_1C);
                std::reverse(goal.path_1C.data, goal.path_1C.data + goal.path_1C.count);  // start first
            }
        }
        Mutable(goal.area_C).ids_30 &= ~kGoalMarker;
    }

    Mutable(start).center_10 = startCentre;
    if (integerCost) AssignEdgeCosts(asPolygon(start));
    open.slots.Release();
    registry->stampTaken_1C = 0;
}

namespace {

// Total step cost of an area chain (distance costs, no links).
uint32_t ChainCost(const r13::CopiedWordArray& chain, const small3::SampleOut& params) {
    const Area* const* areas = chain.Areas();
    const int32_t n = chain.Count();
    uint32_t total = 0;
    for (int32_t i = 0; i + 1 < n; ++i)
        total += AreaStepCost(nullptr, areas[i], areas[i + 1], params, nullptr, false);
    return total;
}

// A corridor is only kept when every area on it is plain: traversal class at most 1, no
// higher penalty class that applies, and no crowding when the search penalises it.
bool CorridorIsPlain(const r13::CopiedWordArray& corridor, const small3::SampleIn& sample) {
    for (int32_t i = 0; i < corridor.Count(); ++i) {
        const Area* a = corridor.Areas()[i];
        if (((a->shape_2C >> 20) & 0xF) > 1) return false;
        if (((a->shape_2C >> 16) & 0xF) > 1) {
            const uint32_t bits = a->ExcludeBits();
            const bool penalised = sample.w[0] == 0 ? (bits & sample.w[1]) != 0 : (sample.w[1] & ~bits) == 0;
            if (penalised) return false;
        }
        if (sample.tag && (a->layer_34 & 0x3FF) != 0) return false;
    }
    return true;
}

}  // namespace

// @func 0x0062B38C PlanAreaPath
r13::CopiedWordArray* PlanAreaPath(spatial::SpaceGraphs& layer, const Vec3& from, const Area* start, const Vec3& to,
                                   const Area* goal, const PathCostSample& cost, const bool& tryCorridor) {
    r13::CopiedWordArray* corridor = nullptr;
    if (tryCorridor) {
        const spatial::AreaFilter filter{static_cast<int32_t>(cost.sample.w[0]), cost.sample.w[1], cost.sample.w[2]};
        corridor = edgewalk::FindCorridorPathCopy(from, start, to, goal, filter);
        if (corridor && CorridorIsPlain(*corridor, cost.sample)) return corridor;
    }

    r13::CopiedWordArray* searched = nullptr;
    if (edgewalk::CurrentStampRegistry()->lazyEdgeCosts_14) {
        searched = layer.searchWorkspace_4020->PlanAreaPath(from, start, to, goal, cost);
        if (!searched) searched = FindAreaPath(from, start, to, goal, cost, false);
    } else {
        searched = FindAreaPath(from, start, to, goal, cost, true);
    }
    if (!corridor) return searched;
    if (!searched) return corridor;

    // Keep the cheaper of the two by plain distance cost.
    small3::SampleOut params;
    small3::ConvertSample(params, cost.sample, 1000.0f / small2::GetCurrentContextValue());
    const uint32_t corridorCost = ChainCost(*corridor, params);
    const uint32_t searchedCost = ChainCost(*searched, params);
    if (corridorCost > searchedCost) {
        delete corridor;
        return searched;
    }
    delete searched;
    return corridor;
}

}  // namespace navpower::r23
