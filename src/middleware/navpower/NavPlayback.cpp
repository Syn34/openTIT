#include "middleware/navpower/NavPlayback.h"

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavSpatial.h"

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
        area = reinterpret_cast<const Area*>(graph->areaBase_8 + index);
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

    const Vec3 local = small3::TransformPoint(spaceObj->toLocal_7C, *pos);
    const spatial::AreaFilter filter = FilterOf(spec);
    HeapArray<const area::Area*> found;
    found.category = r13::g_wordArrayCategory;
    spatial::FindClosestAreasInLayer(*spaceObj->graphs_BC, local, layer, &filter, radius, maxNumAreas, found);

    for (int32_t i = 0; i < found.count; ++i) outAreas[i].Set(spaceObj, AsTrackable(found.data[i]));
    const int32_t count = found.count;
    if (found.data) r8::Memory().Free(found.data);
    return count;
}
// TODO(0x0062D874 IsStraightLineReachable)
bool IsStraightLineReachable(const SharedRef&, const Vec3*, const Vec3*, uint32_t, const PathSpec*) {
    return false;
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
    const Vec3 local = small3::TransformPoint(spaceObj->toLocal_7C, *pos);
    const spatial::AreaFilter filter = FilterOf(spec);
    const area::Area* closest = spatial::FindClosestAreaInLayer(*spaceObj->graphs_BC, local, layer, &filter);
    out->Set(spaceObj, AsTrackable(closest));
}
// @func 0x00630F94 GetClosestAreaInDefaultSpace
spaces::AreaRef* GetClosestAreaInDefaultSpace(spaces::AreaRef* out, const Vec3* pos, uint32_t layer,
                                              const PathSpec* spec) {
    GetClosestArea(out, spaces::DefaultSpaceFor("GetClosestArea"), pos, layer, spec);
    return out;
}

// TODO(0x0062E5A8 CheckTriangleFit)
bool CheckTriangleFit(const SharedRef&, const replay::Triangle*, float, uint32_t, const PathSpec*, void*) {
    return false;
}
// TODO(0x0062EE58 CheckBoxFit)
bool CheckBoxFit(const SharedRef&, const Vec3*, const replay::Rotation*, const replay::Slot14Value*, uint32_t,
                 const PathSpec*, void*) {
    return false;
}

}  // namespace navpower::api
