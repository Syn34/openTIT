// NavPower multi-goal searches (see NavMultiPath.h).
#include "middleware/navpower/NavMultiPath.h"

#include <cfloat>
#include <climits>
#include <new>
#include <vector>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavAreaReplay.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavComponent.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavPolylinePath.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::paths {

namespace {

// NOTE: both come from the runtime NavPower vector at 0x011AD0C8 (+0xC), whose value is
// not in the binary: the search radius for the closest area and the cost of an unreached
// goal.
constexpr float kClosestAreaRadius = FLT_MAX;
constexpr float kUnreachedCost = FLT_MAX;

const area::Area* Target(const spaces::AreaRef& ref) {
    return ref.proxy ? static_cast<const area::Area*>(ref.proxy->target) : nullptr;
}
spaces::Trackable* AsTrackable(const area::Area* a) {
    return reinterpret_cast<spaces::Trackable*>(const_cast<area::Area*>(a));
}

// Unlocked copy of an area reference (the caller holds the system lock).
void CopyAreaRef(spaces::AreaRef& to, const spaces::AreaRef& from) {
    if (to.proxy != from.proxy) {
        to.Release();
        to.proxy = from.proxy;
        if (to.proxy) ++to.proxy->holders;
    }
    to.space = from.space;
}

void DropEntry(MultiPathEntry& e) {
    if (e.path_28.block) refs::DropReference(e.path_28.block);
    e.path_28.block = nullptr;
    e.area_C.Release();
}

template <typename T>
void FreeList(spatial::PodArray<T>& list) {
    if (list.data) r8::Memory().Free(list.data);
    list.data = nullptr;
    list.count = list.capacity = 0;
}

}  // namespace

// @func 0x00A6DD88 ReserveMultiGoalRecords
void ReserveMultiGoalRecords(spatial::PodArray<r23::MultiGoalRecord>& list, int32_t capacity) {
    auto* storage = static_cast<r23::MultiGoalRecord*>(
        r8::Memory().Allocate(static_cast<uint32_t>(capacity) * sizeof(r23::MultiGoalRecord), list.category));
    for (int32_t i = 0; i < list.count; ++i) new (&storage[i]) r23::MultiGoalRecord(list.data[i]);  // moves the path
    if (list.data) r8::Memory().Free(list.data);
    list.data = storage;
    list.capacity = capacity;
}

// @func 0x00A6E220 PushMultiGoalRecord
// The pushed copy gets its own copy of the area chain.
void PushMultiGoalRecord(spatial::PodArray<r23::MultiGoalRecord>& list, const r23::MultiGoalRecord& record) {
    if (list.count == list.capacity) ReserveMultiGoalRecords(list, list.capacity ? list.capacity * 2 : 1);
    r23::MultiGoalRecord& copy = *new (&list.data[list.count]) r23::MultiGoalRecord(record);
    copy.path_1C = HeapArray<const area::Area*>{};
    copy.path_1C.category = record.path_1C.category;
    for (int32_t i = 0; i < record.path_1C.count; ++i) copy.path_1C.PushBack(record.path_1C.data[i]);
    ++list.count;
}

// @func 0x00A6EBC8 ReserveMultiPathEntries
void ReserveMultiPathEntries(spatial::PodArray<MultiPathEntry>& list, int32_t capacity) {
    auto* storage = static_cast<MultiPathEntry*>(
        r8::Memory().AllocateAligned(8, static_cast<uint32_t>(capacity) * sizeof(MultiPathEntry), list.category));
    for (int32_t i = 0; i < list.count; ++i) storage[i] = list.data[i];  // references move along
    if (list.data) r8::Memory().Free(list.data);
    list.data = storage;
    list.capacity = capacity;
}

MultiPath::MultiPath() : entries_8{} { entries_8.category = r13::g_wordArrayCategory; }

// @func 0x00A6FB00 MultiPath::~MultiPath
// @func 0x00A6F7F4 MultiPath::~MultiPath  (deleting destructor)
MultiPath::~MultiPath() {
    for (int32_t i = entries_8.count - 1; i >= 0; --i) DropEntry(entries_8.data[i]);
    FreeList(entries_8);
}

// @func 0x00636250 SearchToMultipleGoalsOnLayer
MultiPath* SearchToMultipleGoalsOnLayer(spatial::SpaceGraphs& layer, const area::Area* startArea, const Vec3& startLocal,
                                        const replay::PathSpec& spec, const replay::MultiPathSpec& multiSpec,
                                        const MultiPathGoal* goals, int32_t numGoals) {
    const uint32_t layerIndex = layer.field_4;
    auto* space = const_cast<Space*>(layer.space_0);
    const area::PlanLayerTable& planner = *space->PlanLayers();
    const Vec3 from = spatial::ClosestPointOnArea(*startArea, startLocal, nullptr);
    const auto& filter = reinterpret_cast<const spatial::RegionFilter&>(spec);  // the spec starts with the filter
    spatial::ReachabilitySearch reach;
    reach.Init(layer.regions_14, spatial::RegionOf(*startArea), &filter);
    auto reachable = [&](const area::Area* a) { return a && reach.IsReachable(spatial::RegionOf(*a)); };

    auto* result = new (r8::Memory().Allocate(sizeof(MultiPath), small2::g_defaultTag)) MultiPath();
    spatial::PodArray<MultiPathEntry>& entries = result->entries_8;
    if (numGoals > 0) ReserveMultiPathEntries(entries, numGoals);
    for (int32_t i = 0; i < numGoals; ++i) {
        MultiPathEntry& e = entries.data[i];
        e = MultiPathEntry{};
        e.position_0 = Vec3{0, 0, 0};
        e.cost_24 = kUnreachedCost;
    }
    entries.count = numGoals > 0 ? numGoals : 0;

    // Goals on reachable areas become search records; the others only get their area.
    spatial::PodArray<r23::MultiGoalRecord> records{};
    records.category = r13::g_wordArrayCategory;
    auto addRecord = [&](int32_t index, const area::Area* a, const Vec3& local) {
        r23::MultiGoalRecord record{};
        record.position_0 = spatial::ClosestPointOnArea(*a, local, nullptr);
        record.area_C = a;
        record.index_10 = index;
        record.cost_18 = kUnreachedCost;
        record.path_1C.category = r13::g_wordArrayCategory;
        PushMultiGoalRecord(records, record);
    };
    for (int32_t i = 0; i < numGoals; ++i) {
        const MultiPathGoal& goal = goals[i];
        MultiPathEntry& e = entries.data[i];
        const area::Area* given = Target(goal.area);
        if (given && goal.area.space == space && given->PlanLayer() == layerIndex) {
            if (reachable(given) && !goal.skip) {
                addRecord(i, given, small3::TransformPoint(space->transform_7C, goal.goalPos));
            } else {
                e.position_0 = goal.goalPos;
                CopyAreaRef(e.area_C, goal.area);
            }
        } else {
            const Vec3 local = small3::TransformPoint(space->transform_7C, goal.goalPos);
            const area::Area* found = spatial::FindClosestAreaInLayer(
                planner, local, layerIndex, &reinterpret_cast<const spatial::AreaFilter&>(spec));
            if (reachable(found) && !goal.skip) {
                addRecord(i, found, local);
            } else {
                e.position_0 = small3::TransformPoint(space->toWorld_3C, local);
                e.area_C.Set(space, AsTrackable(found));
            }
        }
        e.area_C.space = space;
        e.userData_18 = goal.userData;
    }

    r23::PathCostSample cost{};
    cost.sample.w[0] = static_cast<uint32_t>(spec.obstacleMode);
    cost.sample.w[1] = spec.obstacleBlockageFlags;
    cost.sample.w[2] = spec.areaUsageFlags;
    cost.sample.w[3] = spec.linkUsageFlags;
    cost.sample.tag = spec.usePathSharingPenalty ? 1 : 0;
    cost.sample.f14 = spec.pathSharingPenalty;
    cost.sample.f18 = spec.maxPathSharingPenalty;
    cost.maxDistance_1C = spec.maxSearchDist;
    r23::SearchToMultipleGoals(from, startArea, cost, multiSpec.generatePaths, records);

    const int32_t maxCorners = multiSpec.maxNumCorners == 0                          ? 1
                               : static_cast<int32_t>(multiSpec.maxNumCorners) < 0 ? INT_MAX
                                                                                   : static_cast<int32_t>(multiSpec.maxNumCorners);
    for (int32_t r = 0; r < records.count; ++r) {
        const r23::MultiGoalRecord& record = records.data[r];
        MultiPathEntry& e = entries.data[record.index_10];
        e.position_0 = small3::TransformPoint(space->toWorld_3C, record.position_0);
        e.area_C.Set(space, AsTrackable(record.area_C));
        e.area_C.space = space;
        e.reached_20 = record.reached_14;
        e.cost_24 = record.cost_18;
        if (!multiSpec.generatePaths || !record.reached_14) continue;

        spatial::PodArray<const area::Area*> chain{};
        chain.category = r13::g_wordArrayCategory;
        chain.Reserve(record.path_1C.count);
        for (int32_t k = 0; k < record.path_1C.count; ++k) chain.PushBack(record.path_1C.data[k]);
        spatial::PodArray<PathLegSpec> legs{};
        legs.category = r13::g_wordArrayCategory;
        BuildPathLegs(from, record.position_0, chain, spec, r23::g_defaultTargetFlags, maxCorners, legs);
        chain.Release();
        const uint32_t pathId = ++api::System().parts_8->Planner()->nextPathId_2C;
        auto* path = new (r8::Memory().Allocate(sizeof(PolylinePath), r8::g_listCategory)) PolylinePath(space, pathId, legs);
        legs.Release();
        refs::RefPtr handle = refs::NewOwningRef(reinterpret_cast<refs::ObjectWithBlock*>(path));
        if (e.path_28.block) refs::DropReference(e.path_28.block);
        e.path_28.block = handle.block;
    }

    for (int32_t r = 0; r < records.count; ++r)
        if (records.data[r].path_1C.data) r8::Memory().Free(records.data[r].path_1C.data);
    FreeList(records);
    reach.Release();
    return result;
}

}  // namespace navpower::paths

namespace navpower::api {

namespace {
// The goals as the replay log sees them (area handles).
std::vector<replay::MultiPathGoal> LogView(const paths::MultiPathGoal* goals, int32_t numGoals) {
    std::vector<replay::MultiPathGoal> view(numGoals > 0 ? static_cast<size_t>(numGoals) : 0);
    for (size_t i = 0; i < view.size(); ++i) {
        view[i].goalPos = goals[i].goalPos;
        view[i].area = area::AreaHandle{paths::Target(goals[i].area), goals[i].area.space};
        view[i].userData = goals[i].userData;
        view[i].skip = goals[i].skip;
    }
    return view;
}
}  // namespace

// @func 0x00637428 SearchToMultipleGoalsInSpace
// NOTE: with profiling enabled the original also times the call into a profiler slot.
paths::MultiPath* SearchToMultipleGoalsInSpace(const small3::SharedRef& space, const small::Vec3* startPos,
                                               uint32_t layer, const replay::PathSpec* spec,
                                               const replay::MultiPathSpec* multiSpec,
                                               const paths::MultiPathGoal* goals, int32_t numGoals) {
    NavLock lock;
    const std::vector<replay::MultiPathGoal> view = LogView(goals, numGoals);
    replay::LogSearchToMultipleGoalsInSpace(reinterpret_cast<replay::SpaceHandle>(&space), startPos, layer, spec,
                                            multiSpec, view.data(), numGoals);
    auto* spaceObj = const_cast<Space*>(spaces::SpaceOf(space));
    if (!spaceObj || layer > 31) return nullptr;
    spatial::SpaceGraphs* graphs = spaceObj->PlanLayers()->layers_8[layer];
    if (!graphs) return nullptr;
    const small::Vec3 local = small3::TransformPoint(spaceObj->transform_7C, *startPos);
    const area::Area* start = spatial::FindClosestArea(
        *graphs, local, &reinterpret_cast<const spatial::AreaFilter&>(*spec), paths::kClosestAreaRadius);
    if (!start) return nullptr;
    return paths::SearchToMultipleGoalsOnLayer(*graphs, start, local, *spec, *multiSpec, goals, numGoals);
}

// @func 0x0063712C SearchToMultipleGoals
// NOTE: with profiling enabled the original also times the call into a profiler slot.
paths::MultiPath* SearchToMultipleGoals(const spaces::AreaRef& startArea, const small::Vec3* startPos,
                                        const replay::PathSpec* spec, const replay::MultiPathSpec* multiSpec,
                                        const paths::MultiPathGoal* goals, int32_t numGoals) {
    NavLock lock;
    const std::vector<replay::MultiPathGoal> view = LogView(goals, numGoals);
    const area::AreaHandle handle{paths::Target(startArea), startArea.space};
    replay::LogSearchToMultipleGoals(&handle, startPos, spec, multiSpec, view.data(), numGoals);
    if (!handle.area) {
        async::ReportError("SearchToMultipleGoals() called with invalid starting area.  No path will be created.\n");
        return nullptr;
    }
    auto* spaceObj = const_cast<Space*>(startArea.space);
    if (handle.area->PlanLayer() > 31) return nullptr;
    spatial::SpaceGraphs* graphs = spaceObj->PlanLayers()->layers_8[handle.area->PlanLayer()];
    if (!graphs) return nullptr;
    const small::Vec3 local = small3::TransformPoint(spaceObj->transform_7C, *startPos);
    return paths::SearchToMultipleGoalsOnLayer(*graphs, handle.area, local, *spec, *multiSpec, goals, numGoals);
}

// @func 0x006376D4 SearchToMultipleGoalsInSpaceHandle
refs::RefPtr SearchToMultipleGoalsInSpaceHandle(const small3::SharedRef& space, const small::Vec3* startPos,
                                                uint32_t layer, const replay::PathSpec* spec,
                                                const replay::MultiPathSpec* multiSpec,
                                                const paths::MultiPathGoal* goals, int32_t numGoals) {
    paths::MultiPath* result = SearchToMultipleGoalsInSpace(space, startPos, layer, spec, multiSpec, goals, numGoals);
    return refs::NewOwningRef(reinterpret_cast<refs::ObjectWithBlock*>(result));
}

// @func 0x006373D0 SearchToMultipleGoalsHandle
refs::RefPtr SearchToMultipleGoalsHandle(const spaces::AreaRef& startArea, const small::Vec3* startPos,
                                         const replay::PathSpec* spec, const replay::MultiPathSpec* multiSpec,
                                         const paths::MultiPathGoal* goals, int32_t numGoals) {
    paths::MultiPath* result = SearchToMultipleGoals(startArea, startPos, spec, multiSpec, goals, numGoals);
    return refs::NewOwningRef(reinterpret_cast<refs::ObjectWithBlock*>(result));
}

}  // namespace navpower::api
