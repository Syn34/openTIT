#include "middleware/navpower/NavPlayback.h"

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavAStar.h"
#include "middleware/navpower/NavAreaReplay.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavSpatial.h"

#include <limits>
#include <vector>

namespace navpower::replay {

using area::Area;
using area::Graph;

namespace {

// Sub-area `index` of `owner`, or null when the owner has no such sub-area.
const Area* FindSubArea(const Area* owner, int32_t index) {
    const area::AreaList* list = owner ? owner->subAreas_4 : nullptr;
    if (!list || list->count_0 == 0 || index < 0 || uint32_t(index) >= list->count_0) return nullptr;
    const Area* area = list->First();
    for (int32_t i = 0; i < index; ++i) area = area->NextSubArea();
    return area;
}

}  // namespace

// @func 0x0063C5C0 ReadAreaHandle
void ReadAreaHandle(RecordReader& r, spaces::AreaRef& out) {
    r.BeginStruct("AreaHandle");
    bool valid = false;
    r.ReadBool("IsValid", &valid);
    if (!valid) {
        out.Assign(spaces::g_invalidAreaRef);
        r.EndStruct();
        return;
    }

    uint32_t spaceId = 0, layer = 0, graphIndex = 0;
    r.ReadU32("spaceID", &spaceId, 0);
    r.ReadU32("PlanLayer", &layer, 0);
    r.ReadU32("GraphIndex", &graphIndex, 0);
    // NOTE: the original takes a temporary counted reference to the space for the duration.
    const area::Space* space = spaces::SpaceOf(spaces::FindSpaceRef(static_cast<int32_t>(spaceId)));
    const Graph* graph = space->FindGraph(layer, graphIndex);

    bool allocated = false;
    r.ReadBool("IsAllocated", &allocated);
    const Area* area = nullptr;
    uint32_t index = 0;
    if (allocated) {
        r.ReadU32("IndexOfAllocatedArea", &index, 0);
        area = static_cast<const Area*>(graph->dynamicAreas_64.Get(static_cast<int32_t>(index)));
    } else {
        r.ReadU32("StaticAreaOffset", &index, 0);
        area = area::StaticAreaAt(graph->areaBase_8, index);
    }

    bool dynamic = false;
    r.ReadBool("IsDynamic", &dynamic);
    if (dynamic) {
        int32_t subIndex = 0;
        r.ReadInt("DynamicAreaIndex", &subIndex);
        area = FindSubArea(area, subIndex);
    }
    // Areas are trackable: their first word holds the weak-reference proxy.
    out.Set(space, reinterpret_cast<spaces::Trackable*>(const_cast<Area*>(area)));
    r.EndStruct();
}

// @func 0x0063C9D8 ReadMultiPathGoals
void ReadMultiPathGoals(RecordReader& r, std::vector<PlaybackGoal>& goals) {
    r.BeginStruct("MultiPathGoal");
    int32_t numGoals = 0;
    r.ReadInt("numGoals", &numGoals);
    if (static_cast<int32_t>(goals.size()) > numGoals) {
        for (size_t i = numGoals < 0 ? 0 : size_t(numGoals); i < goals.size(); ++i) goals[i].area.Clear();
    }
    goals.resize(numGoals > 0 ? size_t(numGoals) : 0);
    for (PlaybackGoal& g : goals) {
        r.ReadVec3("m_goalPos", &g.goalPos);
        ReadAreaHandle(r, g.area);
        r.ReadU64("m_userData", &g.userData, 0);
        r.ReadBool("m_skip", &g.skip);
    }
    r.EndStruct();
}

// ---- planner call playback ----------------------------------------------------------------
namespace {

PathSpec DefaultPathSpec() {
    PathSpec spec{};
    spec.obstacleBlockageFlags = 0xFFFF;
    spec.areaUsageFlags = 0xFFFFFFFFu;
    spec.linkUsageFlags = 0xFFFFFFFFu;
    return spec;
}

const small3::SharedRef& ReadSpace(RecordReader& r, uint32_t& spaceId) {
    r.ReadU32("spaceID", &spaceId, 0);
    return spaces::FindSpaceRef(static_cast<int32_t>(spaceId));
}

}  // namespace

// @func 0x00639280 PlayGetClosestAreas
bool PlayGetClosestAreas(RecordReader& r) {
    uint32_t spaceId = 0, layer = 0;
    int32_t maxNumAreas = 0;
    Vec3 pos{};
    float radius = 0;
    PathSpec spec = DefaultPathSpec();
    r.ReadU32("spaceID", &spaceId, 0);
    r.ReadVec3("pos", &pos);
    r.ReadU32("PlanLayer", &layer, 0);
    ReadPathSpec(r, spec);
    r.ReadFloat("radius", &radius);
    r.ReadInt("maxNumAreas", &maxNumAreas);

    std::vector<spaces::AreaRef> areas(maxNumAreas > 0 ? size_t(maxNumAreas) : 0);
    api::GetClosestAreas(spaces::FindSpaceRef(static_cast<int32_t>(spaceId)), &pos, layer, &spec, radius,
                         maxNumAreas, areas.data());
    for (spaces::AreaRef& a : areas) a.Clear();
    return true;
}

// @func 0x006394E4 PlayIsStraightLineReachable
bool PlayIsStraightLineReachable(RecordReader& r) {
    uint32_t spaceId = 0, layer = 0;
    Vec3 startPos{}, endPos{};
    PathSpec spec = DefaultPathSpec();
    r.ReadU32("spaceID", &spaceId, 0);
    r.ReadVec3("startPos", &startPos);
    r.ReadVec3("endPos", &endPos);
    r.ReadU32("PlanLayer", &layer, 0);
    ReadPathSpec(r, spec);
    api::IsStraightLineReachable(spaces::FindSpaceRef(static_cast<int32_t>(spaceId)), &startPos, &endPos,
                                 layer, &spec);
    return true;
}

// @func 0x0063965C PlayGetClosestArea
bool PlayGetClosestArea(RecordReader& r) {
    uint32_t spaceId = 0, layer = 0;
    Vec3 pos{};
    PathSpec spec = DefaultPathSpec();
    r.ReadU32("spaceID", &spaceId, 0);
    r.ReadVec3("pos", &pos);
    r.ReadU32("PlanLayer", &layer, 0);
    ReadPathSpec(r, spec);
    spaces::AreaRef result;
    api::GetClosestArea(&result, spaces::FindSpaceRef(static_cast<int32_t>(spaceId)), &pos, layer, &spec);
    result.Clear();
    return true;
}

// @func 0x006397AC PlayCheckTriangleFit
bool PlayCheckTriangleFit(RecordReader& r) {
    uint32_t spaceId = 0, layer = 0;
    Triangle tri{};
    float height = 0;
    PathSpec spec = DefaultPathSpec();
    const small3::SharedRef& space = ReadSpace(r, spaceId);
    ReadTriangle(r, tri);
    r.ReadFloat("height", &height);
    r.ReadU32("layer", &layer, 0);
    ReadPathSpec(r, spec);
    api::CheckTriangleFit(space, &tri, height, layer, &spec, nullptr);
    return true;
}

// @func 0x006398F8 PlayCheckBoxFit
bool PlayCheckBoxFit(RecordReader& r) {
    uint32_t spaceId = 0, layer = 0;
    Vec3 pos{};
    Rotation rot{};
    Slot14Value extents{};
    PathSpec spec = DefaultPathSpec();
    const small3::SharedRef& space = ReadSpace(r, spaceId);
    r.ReadVec3("pos", &pos);
    r.ReadRotation("rot", &rot);
    r.ReadSlot14("extents", &extents);
    r.ReadU32("layer", &layer, 0);
    ReadPathSpec(r, spec);
    api::CheckBoxFit(space, &pos, &rot, &extents, layer, &spec, nullptr);
    return true;
}

// @func 0x0063D3F4 PlayCheckTriangleFitOnArea
bool PlayCheckTriangleFitOnArea(RecordReader& r) {
    spaces::AreaRef area;
    Triangle tri{};
    float height = 0;
    PathSpec spec = DefaultPathSpec();
    ReadAreaHandle(r, area);
    ReadTriangle(r, tri);
    r.ReadFloat("height", &height);
    ReadPathSpec(r, spec);
    api::CheckTriangleFitOnArea(area, &tri, height, &spec, nullptr);
    area.Clear();
    return true;
}

// @func 0x0063D50C PlayCheckBoxFitOnArea
bool PlayCheckBoxFitOnArea(RecordReader& r) {
    spaces::AreaRef area;
    Vec3 pos{};
    Rotation rot{};
    Slot14Value extents{};
    PathSpec spec = DefaultPathSpec();
    ReadAreaHandle(r, area);
    r.ReadVec3("pos", &pos);
    r.ReadRotation("rot", &rot);
    r.ReadSlot14("extents", &extents);
    ReadPathSpec(r, spec);
    api::CheckBoxFitOnArea(area, &pos, &rot, &extents, &spec, nullptr);
    area.Clear();
    return true;
}

// @func 0x00639AB4 PlayCheckCircleFit
bool PlayCheckCircleFit(RecordReader& r) {
    uint32_t spaceId = 0, layer = 0;
    Vec3 center{};
    float radius = 0;
    PathSpec spec = DefaultPathSpec();
    r.ReadU32("spaceID", &spaceId, 0);
    r.ReadVec3("centerPos", &center);
    r.ReadFloat("radius", &radius);
    r.ReadU32("layer", &layer, 0);
    ReadPathSpec(r, spec);
    api::CheckCircleFit(spaces::FindSpaceRef(static_cast<int32_t>(spaceId)), &center, radius, layer, &spec,
                        nullptr);
    return true;
}

// @func 0x0063D694 PlayCheckCircleFitOnArea
bool PlayCheckCircleFitOnArea(RecordReader& r) {
    spaces::AreaRef area;
    Vec3 center{};
    float radius = 0;
    PathSpec spec = DefaultPathSpec();
    ReadAreaHandle(r, area);
    r.ReadVec3("centerPos", &center);
    r.ReadFloat("radius", &radius);
    ReadPathSpec(r, spec);
    api::CheckCircleFitOnArea(area, &center, radius, &spec, nullptr);
    area.Clear();
    return true;
}

// @func 0x0063D05C PlayIsStraightLineReachableOnAreas
bool PlayIsStraightLineReachableOnAreas(RecordReader& r) {
    spaces::AreaRef startArea, endArea;
    Vec3 startPos{}, endPos{};
    PathSpec spec = DefaultPathSpec();
    r.ReadVec3("startPos", &startPos);
    ReadAreaHandle(r, startArea);
    r.ReadVec3("endPos", &endPos);
    ReadAreaHandle(r, endArea);
    ReadPathSpec(r, spec);
    api::IsStraightLineReachableOnAreas(&startPos, startArea, &endPos, endArea, &spec);
    endArea.Clear();
    startArea.Clear();
    return true;
}

// @func 0x0063D1D8 PlayIsAreaReachableFromArea
bool PlayIsAreaReachableFromArea(RecordReader& r) {
    spaces::AreaRef from, to;
    PathSpec spec = DefaultPathSpec();
    ReadAreaHandle(r, from);
    ReadAreaHandle(r, to);
    ReadPathSpec(r, spec);
    api::IsAreaReachableFromArea(from, to, &spec);
    to.Clear();
    from.Clear();
    return true;
}

// @func 0x0063D2D0 PlayGetClosestReachableArea
bool PlayGetClosestReachableArea(RecordReader& r) {
    spaces::AreaRef start, result;
    Vec3 pos{};
    PathSpec spec = DefaultPathSpec();
    r.ReadVec3("pos", &pos);
    ReadAreaHandle(r, start);
    ReadPathSpec(r, spec);
    api::GetClosestReachableArea(&result, &pos, start, &spec);
    result.Clear();
    start.Clear();
    return true;
}

// @func 0x0063CE30 PlayGetClosestReachableAreas
bool PlayGetClosestReachableAreas(RecordReader& r) {
    spaces::AreaRef start;
    Vec3 pos{};
    float radius = 0;
    int32_t maxNumAreas = 0;
    PathSpec spec = DefaultPathSpec();
    r.ReadVec3("pos", &pos);
    ReadAreaHandle(r, start);
    ReadPathSpec(r, spec);
    r.ReadFloat("radius", &radius);
    r.ReadInt("maxNumAreas", &maxNumAreas);
    std::vector<spaces::AreaRef> areas(maxNumAreas > 0 ? size_t(maxNumAreas) : 0);
    api::GetClosestReachableAreas(&pos, start, &spec, radius, maxNumAreas, areas.data());
    for (spaces::AreaRef& a : areas) a.Clear();
    start.Clear();
    return true;
}

// @func 0x0063CC70 PlayGetFloodFillAreas
bool PlayGetFloodFillAreas(RecordReader& r) {
    spaces::AreaRef start;
    int32_t maxNumAreas = 0;
    PathSpec spec = DefaultPathSpec();
    ReadAreaHandle(r, start);
    ReadPathSpec(r, spec);
    r.ReadInt("maxNumAreas", &maxNumAreas);
    std::vector<spaces::AreaRef> areas(maxNumAreas > 0 ? size_t(maxNumAreas) : 0);
    api::GetFloodFillAreas(start, &spec, maxNumAreas, areas.data());
    for (spaces::AreaRef& a : areas) a.Clear();
    start.Clear();
    return true;
}

}  // namespace navpower::replay

namespace navpower::api {

namespace {

replay::SpaceHandle HandleOf(const SharedRef& space) {
    return reinterpret_cast<replay::SpaceHandle>(&space);
}
// The first words of a path spec are its area filter (mode, exclusion, inclusion).
spatial::AreaFilter FilterOf(const PathSpec* spec) {
    return {spec->obstacleMode, spec->obstacleBlockageFlags, spec->areaUsageFlags};
}
spaces::Trackable* AsTrackable(const area::Area* a) {
    return reinterpret_cast<spaces::Trackable*>(const_cast<area::Area*>(a));
}

}  // namespace

// NOTE: with profiling enabled the original also times these queries into a profiler slot.
// @func 0x00632568 GetClosestAreas
int32_t GetClosestAreas(const SharedRef& space, const Vec3* pos, uint32_t layer, const PathSpec* spec,
                        float radius, int32_t maxNumAreas, spaces::AreaRef* outAreas) {
    NavLock lock;
    replay::LogGetClosestAreas(HandleOf(space), pos, layer, spec, radius, maxNumAreas);
    if (layer > 31) {
        async::ReportError("GetClosestAreas called with invalid layer number = %u (valid range is from 0 to %u)\n",
                           layer, 31u);
        return 0;
    }
    const area::Space* spaceObj = spaces::SpaceOf(space);
    if (!spaceObj || maxNumAreas <= 0) return 0;

    const Vec3 local = small3::TransformPoint(spaceObj->transform_7C, *pos);
    const spatial::AreaFilter filter = FilterOf(spec);
    HeapArray<const area::Area*> found;
    found.category = r13::g_wordArrayCategory;
    spatial::FindClosestAreasInLayer(*spaceObj->PlanLayers(), local, layer, &filter, radius, maxNumAreas, found);

    for (int32_t i = 0; i < found.count; ++i) outAreas[i].Set(spaceObj, AsTrackable(found.data[i]));
    const int32_t count = found.count;
    if (found.data) r8::Memory().Free(found.data);
    return count;
}
// @func 0x0062D874 IsStraightLineReachable
bool IsStraightLineReachable(const SharedRef& space, const Vec3* startPos, const Vec3* endPos,
                             uint32_t layer, const PathSpec* spec) {
    NavLock lock;
    replay::LogIsStraightLineReachable(HandleOf(space), startPos, endPos, layer, spec);
    const area::Space* spaceObj = spaces::SpaceOf(space);
    if (!spaceObj) return false;
    const Vec3 from = small3::TransformPoint(spaceObj->transform_7C, *startPos);
    const Vec3 to = small3::TransformPoint(spaceObj->transform_7C, *endPos);
    const spatial::AreaFilter filter = FilterOf(spec);
    const area::Area* fromArea = spatial::FindClosestAreaInLayer(*spaceObj->PlanLayers(), from, layer, &filter);
    const area::Area* toArea = spatial::FindClosestAreaInLayer(*spaceObj->PlanLayers(), to, layer, &filter);
    if (!fromArea || !toArea) return false;
    // Reachable in a straight line: a corridor of areas joins the two projected points
    // along the vertical plane through them.
    const Vec3 a = spatial::ClosestPointOnArea(*fromArea, from, nullptr);
    const Vec3 b = spatial::ClosestPointOnArea(*toArea, to, nullptr);
    return edgewalk::FindCorridorPath(a, fromArea, b, toArea, filter, nullptr);
}
// @func 0x00630C08 GetClosestArea
void GetClosestArea(spaces::AreaRef* out, const SharedRef& space, const Vec3* pos, uint32_t layer,
                    const PathSpec* spec) {
    NavLock lock;
    replay::LogGetClosestArea(HandleOf(space), pos, layer, spec);
    // `out` is filled in as a new reference; what it held before is not released.
    *out = spaces::AreaRef{};
    if (layer > 31) {
        async::ReportError("GetClosestArea called with invalid layer number = %u (valid range is from 0 to %u)\n",
                           layer, 31u);
        return;
    }
    const area::Space* spaceObj = spaces::SpaceOf(space);
    if (!spaceObj) return;
    const Vec3 local = small3::TransformPoint(spaceObj->transform_7C, *pos);
    const spatial::AreaFilter filter = FilterOf(spec);
    const area::Area* closest = spatial::FindClosestAreaInLayer(*spaceObj->PlanLayers(), local, layer, &filter);
    out->Set(spaceObj, AsTrackable(closest));
}
// @func 0x00630F94 GetClosestAreaInDefaultSpace
spaces::AreaRef* GetClosestAreaInDefaultSpace(spaces::AreaRef* out, const Vec3* pos, uint32_t layer,
                                              const PathSpec* spec) {
    GetClosestArea(out, spaces::DefaultSpaceFor("GetClosestArea"), pos, layer, spec);
    return out;
}

namespace {

// NOTE: search radius read from a runtime NavPower tuning global (0x011AD0C8 + 0xC) whose
// value is not in the binary; unlimited here.
float g_fitSearchRadius = std::numeric_limits<float>::max();

bool AreaAllowed(const area::Area& a, const spatial::AreaFilter& f) {
    if (a.IsDynamic()) {
        const uint32_t bits = a.ExcludeBits();
        const bool excluded = f.mode_0 == 0 ? (f.exclusion_4 & bits) != 0 : (f.exclusion_4 & ~bits) == 0;
        if (excluded) return false;
    }
    return a.includeBits_24 == 0 || (f.inclusion_8 & a.includeBits_24) != 0;
}

}  // namespace

// @func 0x0062E5A8 CheckTriangleFit
bool CheckTriangleFit(const SharedRef& space, const replay::Triangle* tri, float height, uint32_t layer,
                      const PathSpec* spec, void* outResult) {
    NavLock lock;
    replay::LogCheckTriangleFit(HandleOf(space), tri, height, layer, spec);
    auto* result = static_cast<TriangleFitResult*>(outResult);
    if (result) {
        result->triangle_4 = *tri;
        result->fits_0 = 0;
    }
    const area::Space* spaceObj = spaces::SpaceOf(space);
    if (!spaceObj || layer > 31) return false;
    spatial::SpaceGraphs* graphs = spatial::GraphsOfLayer(*spaceObj->PlanLayers(), layer);
    if (!graphs) return false;

    Vec3 local[3] = {small3::TransformPoint(spaceObj->transform_7C, tri->v0),
                     small3::TransformPoint(spaceObj->transform_7C, tri->v1),
                     small3::TransformPoint(spaceObj->transform_7C, tri->v2)};
    const Vec3 centroid{(local[0].x + local[1].x + local[2].x) / 3.0f,
                        (local[0].y + local[1].y + local[2].y) / 3.0f,
                        (local[0].z + local[1].z + local[2].z) / 3.0f};
    const spatial::AreaFilter filter = FilterOf(spec);
    const area::Area* area = spatial::FindClosestArea(*graphs, centroid, &filter, g_fitSearchRadius);
    if (!area || !AreaAllowed(*area, filter)) return false;

    // Drop the triangle onto the mesh: move it so its centroid lies on the closest area.
    const Vec3 onMesh = spatial::ClosestPointOnArea(*area, centroid, nullptr);
    const Vec3 shift{onMesh.x - centroid.x, onMesh.y - centroid.y, onMesh.z - centroid.z};
    for (Vec3& v : local) v = {v.x + shift.x, v.y + shift.y, v.z + shift.z};

    const bool fits = spatial::IsPrismClearOfWalls(*graphs, local, height, filter);
    if (result) {
        result->triangle_4 = {small3::TransformPoint(spaceObj->toWorld_3C, local[0]),
                              small3::TransformPoint(spaceObj->toWorld_3C, local[1]),
                              small3::TransformPoint(spaceObj->toWorld_3C, local[2])};
        result->fits_0 = fits;
    }
    return fits;
}

// @func 0x0062EE58 CheckBoxFit
bool CheckBoxFit(const SharedRef& space, const Vec3* pos, const replay::Rotation* rot,
                 const replay::Slot14Value* extents, uint32_t layer, const PathSpec* spec, void* outResult) {
    NavLock lock;
    replay::LogCheckBoxFit(HandleOf(space), pos, rot, extents, layer, spec);
    auto* result = static_cast<BoxFitResult*>(outResult);
    if (result) {
        result->position_4 = *pos;
        result->fits_0 = 0;
    }
    const area::Space* spaceObj = spaces::SpaceOf(space);
    if (!spaceObj || layer > 31) return false;
    spatial::SpaceGraphs* graphs = spatial::GraphsOfLayer(*spaceObj->PlanLayers(), layer);
    if (!graphs) return false;

    const Vec3 local = small3::TransformPoint(spaceObj->transform_7C, *pos);
    const spatial::AreaFilter filter = FilterOf(spec);
    const area::Area* area = spatial::FindClosestArea(*graphs, local, &filter, g_fitSearchRadius);
    if (!area || !AreaAllowed(*area, filter)) return false;
    const Vec3 onMesh = spatial::ClosestPointOnArea(*area, local, nullptr);

    // NOTE: the caller's four rotation floats are used in their stored order as NavPower's
    // scalar-first quaternion.
    small3::QuatWxyz q{rot->x, rot->y, rot->z, rot->w};
    small3::QuatNormalize(q);
    const small3::QuatWxyz localRotation = small3::QuatMultiply(spaceObj->rotation_28, q);
    const Vec3 size{extents->x, extents->y, extents->z};
    if (result) result->position_4 = small3::TransformPoint(spaceObj->toWorld_3C, onMesh);
    const bool fits = spatial::IsBoxClearOfWalls(*graphs, onMesh, localRotation, size, filter);
    if (result) result->fits_0 = fits;
    return fits;
}

}  // namespace navpower::api

namespace navpower::api {

namespace {
const area::Area* AreaOf(const spaces::AreaRef& ref) {
    return ref.proxy ? static_cast<const area::Area*>(ref.proxy->target) : nullptr;
}
// The wall graphs of the area's plan layer in its space, or null.
spatial::SpaceGraphs* GraphsOfArea(const spaces::AreaRef& ref, const area::Area& a) {
    if (!ref.space || a.PlanLayer() > 31) return nullptr;
    return spatial::GraphsOfLayer(*ref.space->PlanLayers(), a.PlanLayer());
}
}  // namespace

// @func 0x0062F7B4 CheckTriangleFitOnArea
bool CheckTriangleFitOnArea(const spaces::AreaRef& areaRef, const replay::Triangle* tri, float height,
                            const PathSpec* spec, TriangleFitResult* result) {
    NavLock lock;
    const area::AreaHandle handle{AreaOf(areaRef), areaRef.space};
    replay::LogCheckTriangleFit(&handle, tri, height, spec);
    if (result) {
        result->triangle_4 = *tri;
        result->fits_0 = 0;
    }
    const area::Area* area = handle.area;
    const area::Space* spaceObj = areaRef.space;
    const spatial::AreaFilter filter = FilterOf(spec);
    if (!area || !spaceObj || !AreaAllowed(*area, filter)) return false;

    Vec3 local[3] = {small3::TransformPoint(spaceObj->transform_7C, tri->v0),
                     small3::TransformPoint(spaceObj->transform_7C, tri->v1),
                     small3::TransformPoint(spaceObj->transform_7C, tri->v2)};
    const Vec3 centroid{(local[0].x + local[1].x + local[2].x) / 3.0f,
                        (local[0].y + local[1].y + local[2].y) / 3.0f,
                        (local[0].z + local[1].z + local[2].z) / 3.0f};
    // Drop the triangle onto the given area.
    const Vec3 onArea = spatial::ClosestPointOnArea(*area, centroid, nullptr);
    const Vec3 shift{onArea.x - centroid.x, onArea.y - centroid.y, onArea.z - centroid.z};
    for (Vec3& v : local) v = {v.x + shift.x, v.y + shift.y, v.z + shift.z};

    spatial::SpaceGraphs* graphs = GraphsOfArea(areaRef, *area);
    if (!graphs) return false;
    const bool fits = spatial::IsPrismClearOfWalls(*graphs, local, height, filter);
    if (result) {
        result->triangle_4 = {small3::TransformPoint(spaceObj->toWorld_3C, local[0]),
                              small3::TransformPoint(spaceObj->toWorld_3C, local[1]),
                              small3::TransformPoint(spaceObj->toWorld_3C, local[2])};
        result->fits_0 = fits;
    }
    return fits;
}

// @func 0x0062EB00 CheckBoxFitOnArea
bool CheckBoxFitOnArea(const spaces::AreaRef& areaRef, const Vec3* pos, const replay::Rotation* rot,
                       const replay::Slot14Value* extents, const PathSpec* spec, BoxFitResult* result) {
    NavLock lock;
    const area::AreaHandle handle{AreaOf(areaRef), areaRef.space};
    replay::LogCheckBoxFitOnArea(&handle, pos, rot, extents, spec);
    if (result) {
        result->position_4 = *pos;
        result->fits_0 = 0;
    }
    const area::Area* area = handle.area;
    const area::Space* spaceObj = areaRef.space;
    const spatial::AreaFilter filter = FilterOf(spec);
    if (!area || !spaceObj || !AreaAllowed(*area, filter)) return false;
    spatial::SpaceGraphs* graphs = GraphsOfArea(areaRef, *area);
    if (!graphs) return false;

    const Vec3 local = small3::TransformPoint(spaceObj->transform_7C, *pos);
    const Vec3 onArea = spatial::ClosestPointOnArea(*area, local, nullptr);
    // NOTE: same scalar-first quaternion reading as CheckBoxFit.
    small3::QuatWxyz q{rot->x, rot->y, rot->z, rot->w};
    small3::QuatNormalize(q);
    const small3::QuatWxyz localRotation = small3::QuatMultiply(spaceObj->rotation_28, q);
    const Vec3 size{extents->x, extents->y, extents->z};
    if (result) result->position_4 = small3::TransformPoint(spaceObj->toWorld_3C, onArea);
    const bool fits = spatial::IsBoxClearOfWalls(*graphs, onArea, localRotation, size, filter);
    if (result) result->fits_0 = fits;
    return fits;
}

}  // namespace navpower::api

namespace navpower::api {

namespace {
// Drops the centre onto `area` and looks for a wall within `radius` around it.
bool CircleFitsOnArea(const area::Space& space, const area::Area* area, const Vec3& local, float radius,
                      const spatial::AreaFilter& filter, CircleFitResult* result) {
    const Vec3 onMesh = spatial::ClosestPointOnArea(*area, local, nullptr);
    Vec3 wall = onMesh;
    const bool fits = edgewalk::FindNearestWall(area, onMesh, filter, wall, radius);
    if (result) {
        result->center_4 = small3::TransformPoint(space.toWorld_3C, onMesh);
        result->fits_0 = fits;
        if (!fits) result->wall_10 = small3::TransformPoint(space.toWorld_3C, wall);
    }
    return fits;
}
void ResetCircleResult(CircleFitResult* result, const Vec3& center) {
    if (!result) return;
    result->center_4 = center;
    result->wall_10 = center;
    result->fits_0 = 0;
}
}  // namespace

// @func 0x0062F4A4 CheckCircleFit
bool CheckCircleFit(const SharedRef& space, const Vec3* centerPos, float radius, uint32_t layer,
                    const PathSpec* spec, CircleFitResult* result) {
    NavLock lock;
    replay::LogCheckCircleFit(HandleOf(space), centerPos, radius, layer, spec);
    ResetCircleResult(result, *centerPos);
    const area::Space* spaceObj = spaces::SpaceOf(space);
    if (!spaceObj) return false;
    const Vec3 local = small3::TransformPoint(spaceObj->transform_7C, *centerPos);
    // The start area is found without the caller's filter; the wall search applies it.
    const spatial::AreaFilter any{0, 0, 0xFFFFFFFFu};
    const area::Area* area = spatial::FindClosestAreaInLayer(*spaceObj->PlanLayers(), local, layer, &any);
    if (!area) return false;
    return CircleFitsOnArea(*spaceObj, area, local, radius, FilterOf(spec), result);
}

// @func 0x0062F1F4 CheckCircleFitOnArea
bool CheckCircleFitOnArea(const spaces::AreaRef& areaRef, const Vec3* centerPos, float radius,
                          const PathSpec* spec, CircleFitResult* result) {
    NavLock lock;
    const area::AreaHandle handle{AreaOf(areaRef), areaRef.space};
    replay::LogCheckCircleFitOnArea(&handle, centerPos, radius, spec);
    ResetCircleResult(result, *centerPos);
    if (!handle.area || !areaRef.space) return false;
    const Vec3 local = small3::TransformPoint(areaRef.space->transform_7C, *centerPos);
    return CircleFitsOnArea(*areaRef.space, handle.area, local, radius, FilterOf(spec), result);
}

}  // namespace navpower::api

namespace navpower::api {

namespace {
spatial::RegionFilter RegionFilterOf(const PathSpec* spec) {
    return {spec->obstacleMode, spec->obstacleBlockageFlags, spec->areaUsageFlags, spec->linkUsageFlags};
}
}  // namespace

// NOTE: with profiling enabled the original also times these queries into a profiler slot.
// @func 0x0062D544 IsStraightLineReachableOnAreas
bool IsStraightLineReachableOnAreas(const Vec3* startPos, const spaces::AreaRef& startArea, const Vec3* endPos,
                                    const spaces::AreaRef& endArea, const PathSpec* spec) {
    NavLock lock;
    const area::AreaHandle start{AreaOf(startArea), startArea.space};
    const area::AreaHandle end{AreaOf(endArea), endArea.space};
    replay::LogIsStraightLineReachableOnAreas(startPos, &start, endPos, &end, spec);
    if (startArea.space != endArea.space || !start.area || !end.area) return false;
    const area::Space* spaceObj = startArea.space;
    const Vec3 from = small3::TransformPoint(spaceObj->transform_7C, *startPos);
    const Vec3 to = small3::TransformPoint(spaceObj->transform_7C, *endPos);
    const Vec3 a = spatial::ClosestPointOnArea(*start.area, from, nullptr);
    const Vec3 b = spatial::ClosestPointOnArea(*end.area, to, nullptr);
    return edgewalk::FindCorridorPath(a, start.area, b, end.area, FilterOf(spec), nullptr);
}

// @func 0x006320AC IsAreaReachableFromArea
bool IsAreaReachableFromArea(const spaces::AreaRef& from, const spaces::AreaRef& to, const PathSpec* spec) {
    NavLock lock;
    const area::AreaHandle fromHandle{AreaOf(from), from.space};
    const area::AreaHandle toHandle{AreaOf(to), to.space};
    replay::LogIsAreaReachableFromArea(&fromHandle, &toHandle, spec);
    if (!fromHandle.IsLive() || !toHandle.IsLive() || from.space != to.space || !from.space) return false;
    const spatial::RegionFilter filter = RegionFilterOf(spec);
    return spatial::IsAreaReachableFromArea(*from.space->PlanLayers(), fromHandle.area, toHandle.area, &filter);
}

// @func 0x006308AC GetClosestReachableArea
void GetClosestReachableArea(spaces::AreaRef* out, const Vec3* pos, const spaces::AreaRef& start,
                             const PathSpec* spec) {
    NavLock lock;
    const area::AreaHandle startHandle{AreaOf(start), start.space};
    replay::LogGetClosestReachableArea(pos, &startHandle, spec);
    if (!startHandle.area || !start.space) {
        async::ReportError("GetClosestReachableAreas called with invalid starting area.  No areas returned.\n");
        *out = spaces::AreaRef{};
        return;
    }
    const Vec3 local = small3::TransformPoint(start.space->transform_7C, *pos);
    const spatial::RegionFilter filter = RegionFilterOf(spec);
    const area::Area* found =
        spatial::FindClosestReachableArea(*start.space->PlanLayers(), local, startHandle.area, &filter);
    spaces::AreaRef result;
    result.Set(start.space, AsTrackable(found));
    result.space = start.space;
    out->Assign(result);
    result.Release();
}

}  // namespace navpower::api

namespace navpower::api {

// @func 0x00631CA4 GetClosestReachableAreas
int32_t GetClosestReachableAreas(const Vec3* pos, const spaces::AreaRef& start, const PathSpec* spec, float radius,
                                 int32_t maxNumAreas, spaces::AreaRef* outAreas) {
    NavLock lock;
    const area::AreaHandle startHandle{AreaOf(start), start.space};
    replay::LogGetClosestReachableAreas(pos, &startHandle, spec, radius, maxNumAreas);
    if (!startHandle.area) {
        async::ReportError("GetClosestReachableAreas called with invalid starting area.  No areas returned.\n");
        return 0;
    }
    if (maxNumAreas <= 0 || !start.space) return 0;
    const Vec3 local = small3::TransformPoint(start.space->transform_7C, *pos);
    const spatial::RegionFilter filter = RegionFilterOf(spec);
    HeapArray<const area::Area*> found;
    found.category = r13::g_wordArrayCategory;
    spatial::FindClosestReachableAreasInLayer(*start.space->PlanLayers(), local, *startHandle.area, &filter, radius,
                                              maxNumAreas, found);
    for (int32_t i = 0; i < found.count; ++i) outAreas[i].Set(start.space, AsTrackable(found.data[i]));
    const int32_t count = found.count;
    if (found.data) r8::Memory().Free(found.data);
    return count;
}

}  // namespace navpower::api

namespace navpower::api {

// @func 0x00631040 GetFloodFillAreas
int32_t GetFloodFillAreas(const spaces::AreaRef& start, const PathSpec* spec, int32_t maxNumAreas,
                          spaces::AreaRef* outAreas) {
    NavLock lock;
    const area::AreaHandle startHandle{AreaOf(start), start.space};
    replay::LogGetFloodFillAreas(&startHandle, spec, maxNumAreas);
    if (!startHandle.area) {
        async::ReportError("GetFloodFillAreas called with invalid starting area.  No areas returned.\n");
        return 0;
    }
    if (maxNumAreas <= 0) return 0;
    // The path spec doubles as the search cost sample (same fields in the same order).
    r23::PathCostSample cost{};
    cost.sample.w[0] = static_cast<uint32_t>(spec->obstacleMode);
    cost.sample.w[1] = spec->obstacleBlockageFlags;
    cost.sample.w[2] = spec->areaUsageFlags;
    cost.sample.w[3] = spec->linkUsageFlags;
    cost.sample.tag = spec->usePathSharingPenalty;
    cost.sample.f14 = spec->pathSharingPenalty;
    cost.sample.f18 = spec->maxPathSharingPenalty;
    cost.maxDistance_1C = spec->maxSearchDist;
    HeapArray<const area::Area*> found;
    found.category = r13::g_wordArrayCategory;
    r23::FloodFillAreas(startHandle.area, cost, maxNumAreas, found);
    for (int32_t i = 0; i < found.count; ++i) outAreas[i].Set(start.space, AsTrackable(found.data[i]));
    const int32_t count = found.count;
    if (found.data) r8::Memory().Free(found.data);
    return count;
}

}  // namespace navpower::api
