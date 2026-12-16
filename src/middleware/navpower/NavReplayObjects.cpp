#include "middleware/navpower/NavReplayObjects.h"
#include "middleware/navpower/NavProbe.h"
#include "middleware/navpower/NavMultiPath.h"
#include "middleware/navpower/NavAreaReplay.h"

namespace navpower::replay {

// @func 0x00A70120 ObjectMap::PushBack
void ObjectMap::PushBack(uint32_t id, const refs::RefPtr& handle) {
    Entry entry{id, refs::RefPtr{nullptr}};
    entry.handle.Assign(handle);
    entries_.push_back(entry);  // the entry's reference moves into the table
}

// @func 0x00A70400 ObjectMap::Set
// @func 0x00A70520 ObjectMap::Set
// @func 0x00A70C48 ObjectMap::Set
void ObjectMap::Set(uint32_t id, const refs::RefPtr& handle) {
    for (Entry& entry : entries_) {
        if (entry.id == id) {
            entry.handle.Assign(handle);
            return;
        }
    }
    PushBack(id, handle);
}

const refs::RefPtr* ObjectMap::Find(uint32_t id) const {
    for (const Entry& entry : entries_)
        if (entry.id == id) return &entry.handle;
    return nullptr;
}

refs::RefTarget* ObjectMap::Object(uint32_t id) const {
    const refs::RefPtr* handle = Find(id);
    return handle && handle->block ? handle->block->object_0 : nullptr;
}

void ObjectMap::Clear() {
    for (Entry& entry : entries_) entry.handle.Release();
    entries_.clear();
}

}  // namespace navpower::replay

#include <new>

#include "middleware/navpower/NavAStar.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavObstacleCarve.h"
#include "middleware/navpower/NavObstacles.h"
#include "middleware/navpower/NavPlayback.h"
#include "middleware/navpower/NavPointLink.h"
#include "middleware/navpower/NavPolylinePath.h"
#include "middleware/navpower/NavReplayRead.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavStripLink.h"
#include "middleware/navpower/NavUtil.h"

namespace navpower::replay {

void ObjectMap::Erase(uint32_t id) {
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].id != id) continue;
        entries_[i].handle.Release();
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
        return;
    }
}

// @func 0x00640A30 Player::~Player
void Player::Clear() {
    paths_24.Clear();
    links_14.Clear();
    obstacles_4.Clear();
}

// @func 0x0063FE7C Player::~Player  (deleting destructor)
void Player::Slot1() {
    this->~Player();
    r8::Memory().Free(this);
}

// @func 0x00640650 Player::DestroyAll
// NOTE: only the obstacle loop was read in full; the links and paths are just forgotten.
void Player::DestroyAll() {
    for (size_t i = 0; i < obstacles_4.Size(); ++i)
        obstacles::DestroyObstacleApi(reinterpret_cast<obstacles::Obstacle*>(obstacles_4.ObjectAt(i)));
    Clear();
}

namespace {

// @func 0x00640A18 StopPlannerReplay
void StopPlannerReplay() {
    if (Player* player = api::System().parts_8->Planner()->replayPlayer_20) player->DestroyAll();
}

// ---- record handlers not ported yet --------------------------------------------------

Player& ThePlayer() { return *api::System().parts_8->Planner()->replayPlayer_20; }

uint32_t ReadId(RecordReader& r, const char* name) {
    int32_t id = -1;
    r.ReadInt(name, &id);
    return static_cast<uint32_t>(id);
}

bool ReadEnable(RecordReader& r) {
    bool enable = false;
    r.ReadBool("enable", &enable);
    return enable;
}

bool PlayCreateObstacle(RecordReader& r) {
    uint32_t spaceId = 0;
    r.ReadU32("spaceID", &spaceId, 0);
    const uint32_t obstacleId = ReadId(r, "obstacleID");
    Vec3 pos{};
    Rotation rot{};
    Slot14Value extents{};
    r.ReadVec3("pos", &pos);
    r.ReadRotation("rot", &rot);
    r.ReadSlot14("boxExtents", &extents);
    obstacles::ObstacleSettings settings{};
    settings.data.affectedLayers = 0xFFFFFFFFu;
    settings.data.penalty = 15.0f;
    settings.data.blockageFlags = 0xFFFFu;
    settings.data.userData = 0;
    settings.name_18 = nullptr;
    ReadObstacleData(r, settings.data);
    obstacles::Obstacle* obstacle =
        api::CreateObstacle(spaces::FindSpaceRef(static_cast<int32_t>(spaceId)), &pos, &rot, &extents, &settings);
    if (obstacle) {
        refs::RefPtr handle{nullptr};
        handle.InitFromObject(reinterpret_cast<refs::ObjectWithBlock*>(obstacle));
        ThePlayer().obstacles_4.Set(obstacleId, handle);
        handle.Release();
    }
    return true;
}

bool PlayDestroyObstacle(RecordReader& r) {
    const uint32_t obstacleId = ReadId(r, "obstacleID");
    Player& player = ThePlayer();
    obstacles::DestroyObstacleApi(ObjectAs<obstacles::Obstacle>(player.obstacles_4, obstacleId));
    player.obstacles_4.Erase(obstacleId);
    return true;
}

// @func 0x006415A8 PlayDestroyLink
bool PlayDestroyLink(RecordReader& r) {
    const uint32_t linkId = ReadId(r, "linkID");
    Player& player = ThePlayer();
    api::DestroyLink(ObjectAs<r23::LinkType>(player.links_14, linkId));
    player.links_14.Erase(linkId);
    return true;
}

// @func 0x00641B9C PlayLinkSetLayerMask
bool PlayLinkSetLayerMask(RecordReader& r) {
    const uint32_t linkId = ReadId(r, "linkID");
    uint32_t layerMask = 0;
    r.ReadU32("layerMask", &layerMask, 1);
    api::LinkSetLayerMask(ObjectAs<r23::LinkType>(ThePlayer().links_14, linkId), layerMask);
    return true;
}

// Link settings before the recorded values are read (same defaults as GetLinkData).
LinkData DefaultLinkData() {
    LinkData data{};
    data.layerMask = 0xFFFFFFFFu;
    data.bidirectional = true;
    data.linkUsageFlags = 0xFFFFFFFFu;
    data.penaltyMult = 1.0f;
    data.maxSnapDist = small2::GetCurrentContextValue() * 4.0f;
    data.mayUseDist = small2::GetCurrentContextValue();
    return data;
}

// Records `link` as the replayed object `linkId`.
void RememberLink(uint32_t linkId, r23::LinkType* link) {
    if (!link) return;
    refs::RefPtr handle{nullptr};
    handle.InitFromObject(reinterpret_cast<refs::ObjectWithBlock*>(link));
    ThePlayer().links_14.Set(linkId, handle);
    handle.Release();
}

// @func 0x006411C0 PlayCreateLink
bool PlayCreateLink(RecordReader& r) {
    uint32_t spaceId = 0;
    r.ReadU32("spaceID", &spaceId, 0);
    const uint32_t linkId = ReadId(r, "linkID");
    Vec3 start{}, end{};
    r.ReadVec3("start", &start);
    r.ReadVec3("end", &end);
    LinkData data = DefaultLinkData();
    ReadLinkData(r, data);
    RememberLink(linkId, api::CreateLink(spaces::FindSpaceRef(static_cast<int32_t>(spaceId)), start, end, data));
    return true;
}

// @func 0x00640D80 PlayCreateLinkStrip
bool PlayCreateLinkStrip(RecordReader& r) {
    uint32_t spaceId = 0;
    r.ReadU32("spaceID", &spaceId, 0);
    const uint32_t linkId = ReadId(r, "linkID");
    Vec3 start[2]{}, end[2]{};
    r.ReadVec3("start0", &start[0]);
    r.ReadVec3("start1", &start[1]);
    r.ReadVec3("end0", &end[0]);
    r.ReadVec3("end1", &end[1]);
    LinkData data = DefaultLinkData();
    ReadLinkData(r, data);
    RememberLink(linkId,
                 api::CreateLinkStrip(spaces::FindSpaceRef(static_cast<int32_t>(spaceId)), start, end, data));
    return true;
}

// @func 0x00640434 PlayLinkEnable
bool PlayLinkEnable(RecordReader& r) {
    const uint32_t linkId = ReadId(r, "linkID");
    api::LinkEnable(ObjectAs<r23::LinkType>(ThePlayer().links_14, linkId), ReadEnable(r));
    return true;
}

// @func 0x006401D8 PlayLinkSetData
bool PlayLinkSetData(RecordReader& r) {
    const uint32_t linkId = ReadId(r, "linkID");
    LinkData data = DefaultLinkData();
    ReadLinkData(r, data);
    api::LinkSetData(ObjectAs<r23::LinkType>(ThePlayer().links_14, linkId), data);
    return true;
}

// ---- polyline paths ----------------------------------------------------------------------
PathSpec DefaultPathSpec() {
    PathSpec spec{};
    spec.obstacleBlockageFlags = 0xFFFF;
    spec.areaUsageFlags = 0xFFFFFFFFu;
    spec.linkUsageFlags = 0xFFFFFFFFu;
    return spec;
}

void RememberPath(uint32_t pathId, refs::RefPtr handle) {
    ThePlayer().paths_24.Set(pathId, handle);
    handle.Release();
}

// Reads the "ProbeSpec" struct.
void ReadProbeSpec(RecordReader& r, ProbeSpec& spec) {
    r.BeginStruct("ProbeSpec");
    int32_t probeType = 0;
    r.ReadInt("m_probeType", &probeType);
    spec.probeType = probeType;
    r.EndStruct();
}

// @func 0x0063F230 PlayProbe
bool PlayProbe(RecordReader& r) {
    uint32_t spaceId = 0, layer = 0;
    Vec3 startPos{}, dir{};
    float dist = 0;
    PathSpec spec = DefaultPathSpec();
    ProbeSpec probeSpec{0};
    probe::ProbeResult results{};
    r.ReadU32("spaceID", &spaceId, 0);
    r.ReadVec3("startPos", &startPos);
    r.ReadVec3("dir", &dir);
    r.ReadFloat("dist", &dist);
    r.ReadU32("layer", &layer, 0);
    ReadPathSpec(r, spec);
    ReadProbeSpec(r, probeSpec);
    r.ReadBool("results.m_generatePath", &results.generatePath_20);
    api::NavProbe(spaces::FindSpaceRef(static_cast<int32_t>(spaceId)), &startPos, &dir, dist, layer, &spec,
                  &probeSpec, &results);
    results.path_24.Release();
    results.area_C.Clear();
    return true;
}

// @func 0x0063EF94 PlayProbeFromArea
bool PlayProbeFromArea(RecordReader& r) {
    spaces::AreaRef area;
    Vec3 startPos{}, dir{};
    float dist = 0;
    PathSpec spec = DefaultPathSpec();
    ProbeSpec probeSpec{0};
    probe::ProbeResult results{};
    ReadAreaHandle(r, area);
    r.ReadVec3("startPos", &startPos);
    r.ReadVec3("dir", &dir);
    r.ReadFloat("dist", &dist);
    ReadPathSpec(r, spec);
    ReadProbeSpec(r, probeSpec);
    r.ReadBool("results.m_generatePath", &results.generatePath_20);
    api::NavProbeOnArea(area, &startPos, &dir, dist, &spec, &probeSpec, &results);
    results.path_24.Release();
    results.area_C.Clear();
    area.Clear();
    return true;
}

// @func 0x0063D7CC PlayProbeWithinVerticalPlane
bool PlayProbeWithinVerticalPlane(RecordReader& r) {
    spaces::AreaRef area;
    Vec3 startPos{}, dir{};
    float dist = 0;
    PathSpec spec = DefaultPathSpec();
    probe::ProbeResult results{};
    ReadAreaHandle(r, area);
    r.ReadVec3("startPos", &startPos);
    r.ReadVec3("dir", &dir);
    r.ReadFloat("dist", &dist);
    ReadPathSpec(r, spec);
    r.ReadBool("results.m_generatePath", &results.generatePath_20);
    api::NavProbeWithinVerticalPlane(area, &startPos, &dir, dist, &spec, &results);
    results.path_24.Release();
    results.area_C.Clear();
    area.Clear();
    return true;
}

// Reads the "MultiPathSpec" struct.
void ReadMultiPathSpec(RecordReader& r, MultiPathSpec& spec) {
    r.BeginStruct("MultiPathSpec");
    int32_t generate = 0;
    r.ReadInt("m_generatePaths", &generate);
    spec.generatePaths = generate == 1;
    r.ReadU32("m_maxNumCorners", &spec.maxNumCorners, 0);
    r.EndStruct();
}

// @func 0x0063FB94 PlaySearchToMultipleGoalsInSpace
bool PlayCreateMultiPath(RecordReader& r) {
    uint32_t spaceId = 0, layer = 0;
    Vec3 startPos{};
    PathSpec spec = DefaultPathSpec();
    MultiPathSpec multiSpec{false, 0xFFFFFFFFu};
    std::vector<PlaybackGoal> goals;
    r.ReadU32("spaceID", &spaceId, 0);
    r.ReadVec3("startPos", &startPos);
    r.ReadU32("layer", &layer, 0);
    ReadPathSpec(r, spec);
    ReadMultiPathSpec(r, multiSpec);
    ReadMultiPathGoals(r, goals);
    refs::RefPtr result = api::SearchToMultipleGoalsInSpaceHandle(
        spaces::FindSpaceRef(static_cast<int32_t>(spaceId)), &startPos, layer, &spec, &multiSpec,
        goals.empty() ? nullptr : goals.data(), static_cast<int32_t>(goals.size()));
    result.Release();
    for (size_t i = goals.size(); i-- > 0;) goals[i].area.Clear();
    return true;
}

// @func 0x0063F8DC PlaySearchToMultipleGoals
bool PlayCreateMultiPathFromArea(RecordReader& r) {
    spaces::AreaRef area;
    Vec3 startPos{};
    PathSpec spec = DefaultPathSpec();
    MultiPathSpec multiSpec{false, 0xFFFFFFFFu};
    std::vector<PlaybackGoal> goals;
    ReadAreaHandle(r, area);
    r.ReadVec3("startPos", &startPos);
    ReadPathSpec(r, spec);
    ReadMultiPathSpec(r, multiSpec);
    ReadMultiPathGoals(r, goals);
    refs::RefPtr result = api::SearchToMultipleGoalsHandle(area, &startPos, &spec, &multiSpec,
                                                           goals.empty() ? nullptr : goals.data(),
                                                           static_cast<int32_t>(goals.size()));
    result.Release();
    for (size_t i = goals.size(); i-- > 0;) goals[i].area.Clear();
    area.Clear();
    return true;
}

// @func 0x0063E8CC PlayCreatePolylinePath
bool PlayCreatePolylinePath(RecordReader& r) {
    uint32_t spaceId = 0, pathId = 0, layer = 0;
    Vec3 startPos{}, goalPos{};
    PathSpec spec = DefaultPathSpec();
    PathCreationOptions options{true, false, false};
    r.ReadU32("spaceID", &spaceId, 0);
    r.ReadU32("pathID", &pathId, 0);
    r.ReadVec3("startPos", &startPos);
    r.ReadVec3("goalPos", &goalPos);
    r.ReadU32("layer", &layer, 0);
    ReadPathSpec(r, spec);
    ReadPathCreationOptions(r, options);
    RememberPath(pathId, api::CreatePolylinePath(spaces::FindSpaceRef(static_cast<int32_t>(spaceId)), &startPos,
                                                 &goalPos, layer, &spec, &options));
    return true;
}

// @func 0x0063E6BC PlayCreatePolylinePathFromArea
bool PlayCreatePolylinePathFromArea(RecordReader& r) {
    uint32_t pathId = 0;
    spaces::AreaRef area;
    Vec3 startPos{}, goalPos{};
    PathSpec spec = DefaultPathSpec();
    PathCreationOptions options{true, false, false};
    r.ReadU32("pathID", &pathId, 0);
    ReadAreaHandle(r, area);
    r.ReadVec3("startPos", &startPos);
    r.ReadVec3("goalPos", &goalPos);
    ReadPathSpec(r, spec);
    ReadPathCreationOptions(r, options);
    RememberPath(pathId, api::CreatePolylinePathFromArea(area, &startPos, &goalPos, &spec, &options));
    area.Clear();
    return true;
}

// @func 0x0063E474 PlayCreatePolylinePathBetweenAreas
bool PlayCreatePolylinePathBetweenAreas(RecordReader& r) {
    uint32_t pathId = 0;
    spaces::AreaRef startArea, goalArea;
    Vec3 startPos{}, goalPos{};
    PathSpec spec = DefaultPathSpec();
    PathCreationOptions options{true, false, false};
    r.ReadU32("pathID", &pathId, 0);
    ReadAreaHandle(r, startArea);
    r.ReadVec3("startPos", &startPos);
    ReadAreaHandle(r, goalArea);
    r.ReadVec3("goalPos", &goalPos);
    ReadPathSpec(r, spec);
    ReadPathCreationOptions(r, options);
    RememberPath(pathId,
                 api::CreatePolylinePathBetweenAreas(startArea, &startPos, goalArea, &goalPos, &spec, &options));
    goalArea.Clear();
    startArea.Clear();
    return true;
}

bool PlayDestroyPath(RecordReader& r) {
    ThePlayer().paths_24.Erase(ReadId(r, "pathID"));
    return true;
}

bool PlaySetPlannerSystemParams(RecordReader& r) {
    PlannerSystemParams params{};
    util::SetMinusOne(&params.navgraphConnectionDist);
    r.ReadFloat("m_navgraphConnectionDist", &params.navgraphConnectionDist);
    api::SetPlannerSystemParams(&params);
    return true;
}

}  // namespace

// @func 0x00641DBC DecodePlannerRecord
bool DecodePlannerRecord(uint16_t type, uint32_t, ReplaySource* source, void*) {
    ReplaySource& r = *source;
    switch (type) {
    case 0: return PlayCreateObstacle(r);
    case 1: return PlayDestroyObstacle(r);
    case 2: return PlayCreateLink(r);
    case 3: return PlayCreateLinkStrip(r);
    case 4: return PlayDestroyLink(r);
    case 5: return PlayLinkEnable(r);
    case 6: return PlayLinkSetLayerMask(r);
    case 7: return PlayLinkSetData(r);
    case 8: return PlayProbe(r);
    case 9: return PlayProbeFromArea(r);
    case 10: return PlayProbeWithinVerticalPlane(r);
    case 11: return PlayCollideLineSegmentAndNavGraph(r);
    case 12: return PlayCollideLineSegmentAndNavGraphInAllSpaces(r);
    case 13: return PlayCheckCircleFit(r);
    case 14: return PlayCheckCircleFitOnArea(r);
    case 15: return PlayCheckBoxFit(r);
    case 16: return PlayCheckBoxFitOnArea(r);
    case 17: return PlayCheckTriangleFit(r);
    case 18: return PlayCheckTriangleFitOnArea(r);
    case 19: return PlayGetClosestArea(r);
    case 20: return PlayGetClosestReachableArea(r);
    case 21: return PlayIsAreaReachableFromArea(r);
    case 22: return PlayIsStraightLineReachable(r);
    case 23: return PlayIsStraightLineReachableOnAreas(r);
    case 24: return PlayGetClosestAreas(r);
    case 25: return PlayGetClosestReachableAreas(r);
    case 26: return PlayGetFloodFillAreas(r);
    case 27: return PlayCreatePolylinePath(r);
    case 28: return PlayCreatePolylinePathFromArea(r);
    case 29: return PlayCreatePolylinePathBetweenAreas(r);
    case 30: return PlayDestroyPath(r);
    case 31: return PlayCreateMultiPath(r);
    case 32: return PlayCreateMultiPathFromArea(r);
    case 33: api::EnableHighQualityPathing(ReadEnable(r)); return true;
    case 34: api::EnableAggressiveLinkSnapping(ReadEnable(r)); return true;
    case 35: api::EnableMultiNavGraphStreamConnections(ReadEnable(r)); return true;
    case 36: return PlaySetPlannerSystemParams(r);
    case 37:
    case 38:
    case 39: return true;  // recorded for information only
    default: return false;
    }
}

// @func 0x0063D9D4 CreatePlannerReplayPlayer
Player* CreatePlannerReplayPlayer(r23::ShutdownCallbacks* callbacks) {
    void* memory = r8::Memory().Allocate(sizeof(Player), r8::g_listCategory);
    auto* player = new (memory) Player();
    callbacks->RegisterDecoder(kCategoryPlanner, DecodePlannerRecord, StopPlannerReplay, nullptr, 1.0f);
    return player;
}

}  // namespace navpower::replay

namespace navpower::api {
// @func 0x00627CBC PlannerSettings::Start
void PlannerSettings::Start() {
    replayPlayer_20 = replay::CreatePlannerReplayPlayer(r23::g_shutdownCallbacks);
    field_3C = 0;
}
}  // namespace navpower::api
