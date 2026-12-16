// NavPower polyline paths (see NavPolylinePath.h).
#include "middleware/navpower/NavPolylinePath.h"

#include <new>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavAreaReplay.h"
#include "middleware/navpower/NavAStar.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound26.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"

namespace navpower::paths {

namespace {

// Takes the leg's references for a new copy.
void HoldLeg(const PathLeg& leg) {
    r23::HoldPathArea(leg.area_38);
    if (leg.link_3C) leg.link_3C->refsAndFlags_4 += refs::RefBlock::kCountUnit;
}
// Drops the leg's references and clears them.
void DropLeg(PathLeg& leg) {
    if (leg.link_3C) refs::DropReference(leg.link_3C);
    leg.link_3C = nullptr;
    r23::DropPathArea(leg.area_38);
    leg.area_38 = nullptr;
}

area::PlanLayerTable* PlannerOf(Space* space) {
    return static_cast<area::PlanLayerTable*>(space->modules_BC.data[kPlannerModule]);
}

}  // namespace

// @func 0x00A6F008 ReservePathLegs
void ReservePathLegs(spatial::PodArray<PathLeg>& list, int32_t capacity) {
    auto* storage = static_cast<PathLeg*>(
        r8::Memory().AllocateAligned(8, static_cast<uint32_t>(capacity) * sizeof(PathLeg), list.category));
    for (int32_t i = 0; i < list.count; ++i) {
        storage[i] = list.data[i];
        HoldLeg(storage[i]);
        DropLeg(list.data[i]);
    }
    if (list.data) r8::Memory().Free(list.data);
    list.data = storage;
    list.capacity = capacity;
}

// @func 0x00A6F400 PushPathLeg
void PushPathLeg(spatial::PodArray<PathLeg>& list, const PathLeg& leg) {
    if (list.count == list.capacity) {
        PathLeg held = leg;  // `leg` may live in the storage being replaced
        HoldLeg(held);
        ReservePathLegs(list, list.capacity ? list.capacity * 2 : 1);
        list.data[list.count] = held;
        HoldLeg(list.data[list.count]);
        DropLeg(held);
    } else {
        list.data[list.count] = leg;
        HoldLeg(list.data[list.count]);
    }
    ++list.count;
}

// @func 0x00633044 PolylinePath::PolylinePath
// Copies the planner's legs into world space: end points through the space transform, the
// leg's "up" from the area normal (rotated into the world). Each leg holds its area weakly
// and its link counted.
PolylinePath::PolylinePath(Space* space, uint32_t replayId, const spatial::PodArray<PathLegSpec>& legs)
    : space_8(space), legs_C{}, replayId_1C(replayId) {
    legs_C.category = r8::g_listCategory;  // NOTE: the original uses NavPower global 0x011AD248
    ++PlannerOf(space)->livePaths_A4;
    if (legs_C.capacity < legs.count) ReservePathLegs(legs_C, legs.count);

    const small3::Mat34 rotation = space->ToWorldRotation();
    Vec3 reference;
    r22::GetSystemReferenceVector(&reference);
    const Vec3 defaultUp = small3::TransformByRows(rotation, reference);

    for (int32_t i = 0; i < legs.count; ++i) {
        const PathLegSpec& spec = legs.data[i];
        PathLeg leg{};
        leg.space_0 = space;
        leg.kind_4 = spec.kind_0;
        leg.start_8 = small3::TransformPoint(space->toWorld_3C, spec.start_4);
        leg.end_14 = small3::TransformPoint(space->toWorld_3C, spec.end_10);
        leg.up_20 = spec.area_1C ? small3::TransformByRows(rotation, spatial::AreaNormal(*spec.area_1C)) : defaultUp;
        if (spec.kind_0 == kLegArea)
            leg.userData_30 = spec.area_1C->includeBits_24;
        else if (spec.kind_0 == kLegLink)
            leg.userData_30 = spec.link_20->userData_48;

        // Temporary references for the copy pushed below (which takes its own).
        if (spec.area_1C) {
            auto* target = reinterpret_cast<r23::WeakTarget*>(const_cast<area::Area*>(spec.area_1C));
            leg.area_38 = r23::AcquireWeakProxy(target);
            --leg.area_38->holders_4;
            r23::HoldPathArea(leg.area_38);
        }
        refs::RefPtr link{nullptr};
        if (spec.link_20) link.SetObject(reinterpret_cast<refs::ObjectWithBlock*>(spec.link_20));
        leg.link_3C = link.block;

        PushPathLeg(legs_C, leg);
        DropLeg(leg);
    }
}

// @func 0x006303FC PolylinePath::~PolylinePath
// @func 0x006345E8 PolylinePath::~PolylinePath  (deleting destructor)
PolylinePath::~PolylinePath() {
    replay::LogDestroyPolylinePath(replayId_1C);
    --PlannerOf(space_8)->livePaths_A4;
    for (int32_t i = legs_C.count - 1; i >= 0; --i) DropLeg(legs_C.data[i]);
    legs_C.Release();
}

// @func 0x0062A2DC BuildPathLegs
// NOTE: the original takes an unused first argument (the planner).
void BuildPathLegs(const Vec3& from, const Vec3& to, spatial::PodArray<const area::Area*>& areas,
                   const replay::PathSpec& spec, const uint8_t options[3], int32_t maxCount,
                   spatial::PodArray<PathLegSpec>& out) {
    spatial::PodArray<r26::LocalCorner> corners{};
    corners.category = small2::g_defaultTag;
    if (!r23::CornersAlongAreaChain(from, to, areas, spec, options[1] != 0, maxCount, corners) || corners.count == 0) {
        corners.Release();
        return;
    }
    const area::Area* firstArea = areas.data[0];
    out.Reserve(corners.count + 1);

    const bool keepCorners = options[2] != 0;
    bool startLeg = false;
    if (!keepCorners && r18::MovesAlongArea(from, corners.data[0].position_0, *firstArea)) {
        out.PushBack({kLegArea, from, corners.data[0].position_0, firstArea, nullptr});
        startLeg = true;
    }
    for (int32_t i = 0; i + 1 < corners.count; ++i) {
        const r26::LocalCorner& a = corners.data[i];
        const r26::LocalCorner& b = corners.data[i + 1];
        if (a.kind_10 == 1) {
            auto* link = a.link_14 ? reinterpret_cast<r23::LinkType*>(a.link_14->object_30) : nullptr;
            out.PushBack({kLegLink, a.position_0, b.position_0, nullptr, link});
        } else {
            out.PushBack({kLegArea, a.position_0, b.position_0, reinterpret_cast<const area::Area*>(b.area_18), nullptr});
        }
    }
    // Without a separate start leg the path still starts exactly at `from`.
    if (!keepCorners && !startLeg && out.count > 0) out.data[0].start_4 = from;
    corners.Release();
}

}  // namespace navpower::paths

namespace navpower::refs {

// @func 0x00632CDC NewOwningRef
// @func 0x00632984 NewOwningRef  (copy for multi paths)
RefPtr NewOwningRef(ObjectWithBlock* object) {
    void* memory = r8::Memory().Allocate(sizeof(async::TrackedState), small2::g_defaultTag);
    auto* state = new (memory) async::TrackedState{};
    state->Link(reinterpret_cast<async::LinkPartner*>(object));
    auto* block = reinterpret_cast<RefBlock*>(state);
    block->refsAndFlags_4 |= 4;  // owns the object
    api::NavLock lock;
    block->refsAndFlags_4 += RefBlock::kCountUnit;
    return RefPtr{block};
}

}  // namespace navpower::refs

namespace navpower::paths {

namespace {
const area::Area* AreaOf(const spaces::AreaRef& ref) {
    return ref.proxy ? static_cast<const area::Area*>(ref.proxy->target) : nullptr;
}
}  // namespace

// @func 0x0062B7C4 PlanLegsBetweenAreas
void PlanLegsBetweenAreas(spatial::SpaceGraphs& layer, const area::Area* startArea, const Vec3& startPos,
                          const area::Area* goalArea, const Vec3& goalPos, const replay::PathSpec& spec,
                          const uint8_t options[3], spatial::PodArray<PathLegSpec>& out) {
    if (!startArea || !goalArea) return;
    const Vec3 from = spatial::ClosestPointOnArea(*startArea, startPos, nullptr);
    const Vec3 to = spatial::ClosestPointOnArea(*goalArea, goalPos, nullptr);

    r23::PathCostSample cost{};
    cost.sample.w[0] = static_cast<uint32_t>(spec.obstacleMode);
    cost.sample.w[1] = spec.obstacleBlockageFlags;
    cost.sample.w[2] = spec.areaUsageFlags;
    cost.sample.w[3] = spec.linkUsageFlags;
    cost.sample.tag = spec.usePathSharingPenalty ? 1 : 0;
    cost.sample.f14 = spec.pathSharingPenalty;
    cost.sample.f18 = spec.maxPathSharingPenalty;
    cost.maxDistance_1C = spec.maxSearchDist;
    const bool tryCorridor = options[0] != 0;
    r13::CopiedWordArray* chain = r23::PlanAreaPath(layer, from, startArea, to, goalArea, cost, tryCorridor);
    if (!chain) return;
    if (chain->Count() != 0) {
        spatial::PodArray<const area::Area*> areas{};
        areas.category = r8::g_listCategory;
        areas.Reserve(chain->Count());
        for (int32_t i = 0; i < chain->Count(); ++i) areas.PushBack(chain->Areas()[i]);
        // NOTE: the original passes the unclamped start (the clamped one is unused there).
        BuildPathLegs(startPos, to, areas, spec, options, INT32_MAX, out);
        areas.Release();
    }
    delete chain;
}

// @func 0x006336AC CreatePolylinePathBetweenAreas
PolylinePath* CreatePolylinePathBetweenAreas(const spaces::AreaRef& startArea, const Vec3* startPos,
                                             const spaces::AreaRef& goalArea, const Vec3* goalPos,
                                             const replay::PathSpec* spec,
                                             const replay::PathCreationOptions* options) {
    api::PlannerSettings& planner = *api::System().parts_8->Planner();
    const uint32_t pathId = ++planner.nextPathId_2C;
    const area::AreaHandle start{AreaOf(startArea), startArea.space};
    const area::AreaHandle goal{AreaOf(goalArea), goalArea.space};
    replay::LogCreatePolylinePathBetweenAreas(pathId, &start, startPos, &goal, goalPos, spec, options);

    api::NavLock lock;
    if (!start.area || !goal.area) {
        if (!start.area)
            async::ReportError("CreatePolylinePath() called with invalid starting area.  No path will be created.\n");
        if (!goal.area)
            async::ReportError("CreatePolylinePath() called with invalid goal area.  No path will be created.\n");
        return nullptr;
    }
    if (startArea.space != goalArea.space) return nullptr;
    auto* space = const_cast<Space*>(startArea.space);
    const Vec3 from = small3::TransformPoint(space->transform_7C, *startPos);
    const Vec3 to = small3::TransformPoint(space->transform_7C, *goalPos);
    const area::PlanLayerTable& layers = *space->PlanLayers();
    spatial::SpaceGraphs* layer = start.area->PlanLayer() < 32 ? layers.layers_8[start.area->PlanLayer()] : nullptr;
    const spatial::RegionFilter filter{spec->obstacleMode, spec->obstacleBlockageFlags, spec->areaUsageFlags,
                                       spec->linkUsageFlags};
    if (!layer || !spatial::IsAreaReachableFromArea(layers, start.area, goal.area, &filter)) {
        async::ReportError(
            "CreatePolylinePath() called with a goal area which isn't reachable from the starting area.  No path "
            "will be created.\n");
        return nullptr;
    }
    spatial::PodArray<PathLegSpec> legs{};
    legs.category = r13::g_wordArrayCategory;
    const auto* flags = reinterpret_cast<const uint8_t*>(options);  // the three option bytes in order
    PlanLegsBetweenAreas(*layer, start.area, from, goal.area, to, *spec, flags, legs);
    auto* path = new (r8::Memory().Allocate(sizeof(PolylinePath), r8::g_listCategory)) PolylinePath(space, pathId, legs);
    legs.Release();
    return path;
}

namespace {
// Legs from `startArea` to the area closest to `goalLocal` reachable from it, and the path.
PolylinePath* NewPathFromArea(Space* space, uint32_t pathId, const area::Area* startArea, const Vec3& startLocal,
                              const Vec3& goalLocal, const replay::PathSpec& spec, const uint8_t options[3]) {
    const area::PlanLayerTable& layers = *space->PlanLayers();
    const spatial::RegionFilter filter{spec.obstacleMode, spec.obstacleBlockageFlags, spec.areaUsageFlags,
                                       spec.linkUsageFlags};
    const area::Area* goalArea = spatial::FindClosestReachableArea(layers, goalLocal, startArea, &filter);
    spatial::PodArray<PathLegSpec> legs{};
    legs.category = r13::g_wordArrayCategory;
    if (startArea && startArea->PlanLayer() < 32)
        if (spatial::SpaceGraphs* layer = layers.layers_8[startArea->PlanLayer()])
            PlanLegsBetweenAreas(*layer, startArea, startLocal, goalArea, goalLocal, spec, options, legs);
    auto* path = new (r8::Memory().Allocate(sizeof(PolylinePath), r8::g_listCategory)) PolylinePath(space, pathId, legs);
    legs.Release();
    return path;
}
}  // namespace

// @func 0x00633D3C CreatePolylinePathFromArea
PolylinePath* CreatePolylinePathFromArea(const spaces::AreaRef& startArea, const Vec3* startPos, const Vec3* goalPos,
                                         const replay::PathSpec* spec, const replay::PathCreationOptions* options) {
    api::PlannerSettings& planner = *api::System().parts_8->Planner();
    const uint32_t pathId = ++planner.nextPathId_2C;
    const area::AreaHandle start{AreaOf(startArea), startArea.space};
    replay::LogCreatePolylinePathOnArea(pathId, &start, startPos, goalPos, spec, options);
    api::NavLock lock;
    if (!start.area) {
        async::ReportError("CreatePolylinePath() called with invalid starting area.  No path will be created.\n");
        return nullptr;
    }
    auto* space = const_cast<Space*>(startArea.space);
    const Vec3 from = small3::TransformPoint(space->transform_7C, *startPos);
    const Vec3 to = small3::TransformPoint(space->transform_7C, *goalPos);
    return NewPathFromArea(space, pathId, start.area, from, to, *spec, reinterpret_cast<const uint8_t*>(options));
}

// @func 0x006341B4 CreatePolylinePath
PolylinePath* CreatePolylinePath(const small3::SharedRef& spaceRef, const Vec3* startPos, const Vec3* goalPos,
                                 uint32_t layer, const replay::PathSpec* spec,
                                 const replay::PathCreationOptions* options) {
    api::PlannerSettings& planner = *api::System().parts_8->Planner();
    const uint32_t pathId = ++planner.nextPathId_2C;
    replay::LogCreatePolylinePath(reinterpret_cast<replay::SpaceHandle>(&spaceRef), pathId, startPos, goalPos, layer,
                                  spec, options);
    auto* space = const_cast<Space*>(spaces::SpaceOf(spaceRef));
    if (!space) return nullptr;
    const Vec3 from = small3::TransformPoint(space->transform_7C, *startPos);
    const Vec3 to = small3::TransformPoint(space->transform_7C, *goalPos);
    const area::Area* startArea = spatial::FindClosestAreaInLayer(
        *space->PlanLayers(), from, layer, &reinterpret_cast<const spatial::AreaFilter&>(*spec));
    return NewPathFromArea(space, pathId, startArea, from, to, *spec, reinterpret_cast<const uint8_t*>(options));
}

}  // namespace navpower::paths

namespace navpower::api {

// @func 0x00633FF0 CreatePolylinePathFromArea
refs::RefPtr CreatePolylinePathFromArea(const spaces::AreaRef& startArea, const small::Vec3* startPos,
                                        const small::Vec3* goalPos, const replay::PathSpec* spec,
                                        const replay::PathCreationOptions* options) {
    NavLock lock;  // NOTE: with profiling enabled the original also times the call
    paths::PolylinePath* path = paths::CreatePolylinePathFromArea(startArea, startPos, goalPos, spec, options);
    return refs::NewOwningRef(reinterpret_cast<refs::ObjectWithBlock*>(path));
}

// @func 0x0063440C CreatePolylinePath
refs::RefPtr CreatePolylinePath(const small3::SharedRef& space, const small::Vec3* startPos,
                                const small::Vec3* goalPos, uint32_t layer, const replay::PathSpec* spec,
                                const replay::PathCreationOptions* options) {
    NavLock lock;  // NOTE: with profiling enabled the original also times the call
    paths::PolylinePath* path = paths::CreatePolylinePath(space, startPos, goalPos, layer, spec, options);
    return refs::NewOwningRef(reinterpret_cast<refs::ObjectWithBlock*>(path));
}

// @func 0x00633B64 CreatePolylinePathBetweenAreas
// NOTE: with profiling enabled the original also times the call into a profiler slot.
refs::RefPtr CreatePolylinePathBetweenAreas(const spaces::AreaRef& startArea, const small::Vec3* startPos,
                                            const spaces::AreaRef& goalArea, const small::Vec3* goalPos,
                                            const replay::PathSpec* spec,
                                            const replay::PathCreationOptions* options) {
    NavLock lock;
    paths::PolylinePath* path = paths::CreatePolylinePathBetweenAreas(startArea, startPos, goalArea, goalPos, spec, options);
    return refs::NewOwningRef(reinterpret_cast<refs::ObjectWithBlock*>(path));
}

}  // namespace navpower::api
