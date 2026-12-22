// Box obstacle creation: validating the caller's settings, building the obstacle record and
// carving it into the plan layers it affects.
#include <algorithm>
#include <cmath>
#include <new>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavObstacleCarve.h"
#include "middleware/navpower/NavObstacles.h"
#include "middleware/navpower/NavPointLink.h"
#include "middleware/navpower/NavProbe.h"
#include "middleware/navpower/NavGraphLoad.h"
#include "middleware/navpower/NavReplayObjects.h"
#include "middleware/navpower/NavResources.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavTune.h"

namespace navpower::obstacles {

// @func 0x00624734 Obstacle::~Obstacle
// @func 0x006246D8 Obstacle::~Obstacle  (deleting destructor)
Obstacle::~Obstacle() { --planner_8->liveObstacles_A8; }

// @func 0x006261EC BoxObstacle::~BoxObstacle
// @func 0x00626174 BoxObstacle::~BoxObstacle  (deleting destructor)
BoxObstacle::~BoxObstacle() = default;

r30::BoundingSphere BoxObstacle::Bounds() const {
    const small::Vec3& lo = bounds_C4.min;
    const small::Vec3& hi = bounds_C4.max;
    const small::Vec3 centre = small3::TransformPoint(
        toWorld_44, {(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f});
    const float dx = hi.x - lo.x, dy = hi.y - lo.y, dz = hi.z - lo.z;
    return {centre, std::sqrt(dx * dx + dy * dy + dz * dz) * 0.5f};
}

small2::Box BoxObstacle::BoundingBox() const {
    const small3::Aabb box = small3::TransformAabb(bounds_C4, toWorld_44);
    return {box.min, box.max};
}

void BoxObstacle::Planes(const r30::ClipPlane** planes, int32_t* count) const {
    *planes = planes_DC;
    *count = 6;
}

// @func 0x0062477C BoxObstacle::DebugDraw
void BoxObstacle::DebugDraw(const small3::Mat44& frame, const float* colour, float margin) const {
    const small3::Segment box{{bounds_C4.min.x - margin, bounds_C4.min.y - margin, bounds_C4.min.z - margin},
                              {bounds_C4.max.x + margin, bounds_C4.max.y + margin, bounds_C4.max.z + margin}};
    debugdraw::DrawBox(frame, toWorld_44, box, {colour[0], colour[1], colour[2], colour[3]});
    debugdraw::DrawSolidBox(frame, toWorld_44, box, {colour[0], colour[1], colour[2], 0.3f});
}

float g_obstacleDebugColour[4] = {1, 1, 0, 1};

// @func 0x00624554 ObstacleTable::DebugDraw
void ObstacleTable::DebugDraw() const {
    const api::PlannerSettings::Flags& flags = api::System().parts_8->Planner()->flags_24;
    const small3::Mat44& frame = space_0->toWorld_3C;
    if (flags.flags[4])
        for (const Obstacle* o = newest_14; o; o = o->prev_14) o->DebugDraw(frame, g_obstacleDebugColour, 0.0f);
    if (flags.flags[5]) {
        for (const Obstacle* o = newest_14; o; o = o->prev_14) {
            const small2::Box box = o->BoundingBox();
            const small::Vec3 centre{(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f,
                                     (box.min.z + box.max.z) * 0.5f};
            debugdraw::DrawText(frame, centre, "ObstacleFlags=%04x", o->data_20.blockageFlags);
        }
    }
}

namespace {

bool IsFinite(float v) { return std::isfinite(v); }

// Directions of the retries after a numerically failed carve (scaled by the nudge
// distance, which doubles each time). NOTE: the original reads them from a table that is
// filled at run time (0x011ACFB8 + 0xC4); these are port values.
constexpr small::Vec3 kRetryNudges[5] = {
    {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {-1.0f, 0.0f, -1.0f}, {1.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 1.0f}};

// Carve results of CarveObstacleIntoLayer: 0 = carved, 1 = numerical failure (retry at a
// nudged position), anything else = give up.
constexpr int32_t kCarveRetry = 1;
constexpr uint32_t kMaxObstacles = 0xFFF;
constexpr uint32_t kMaxIslandId = 0x3FFFF;

// The first free slot of the table (slot 0 is never used); grows the table by one when all
// are taken. 0 when the table is full.
uint32_t AllocateObstacleId(ObstacleTable& table) {
    HeapArray<Obstacle*>& slots = table.slots_4;
    for (int32_t i = 1; i < slots.count; ++i)
        if (!slots.data[i]) return static_cast<uint32_t>(i);
    if (slots.count > static_cast<int32_t>(kMaxObstacles)) return 0;
    if (slots.count == 0) slots.PushBack(nullptr);  // slot 0
    slots.PushBack(nullptr);
    return static_cast<uint32_t>(slots.count - 1);
}

void Unlink(ObstacleTable& table, Obstacle* obstacle) {
    if (table.newest_14 == obstacle) table.newest_14 = obstacle->prev_14;
    if (obstacle->prev_14) obstacle->prev_14->next_18 = obstacle->next_18;
    if (obstacle->next_18) obstacle->next_18->prev_14 = obstacle->prev_14;
    table.slots_4.data[obstacle->id_C] = nullptr;
}

}  // namespace

// @func 0x00626EE4 CreateObstacleInPlanner
Obstacle* CreateObstacleInPlanner(area::PlanLayerTable& planner, const small::Vec3& position,
                                  const small3::QuatWxyz& rotation, const Slot14Value& extents,
                                  const ObstacleSettings& settings, uint32_t replayId) {
    const char* name = settings.name_18;
    const float penalty = tune::ClampTuneValue(settings.data.penalty, 1.0f, 15.0f, "ObstacleDat::m_penaltyMult");
    uint32_t blockage = settings.data.blockageFlags;
    if (blockage & 0xFFFF0000u) {
        async::ReportError(
            "ObstacleDat::m_obstacleBlockageFlags's has bits set outside the OBSTACLE_BLOCKS_ALL_TYPES mask.  "
            "Modifying m_obstacleBlockageFlags.\n");
        blockage &= 0xFFFFu;
    }
    if (!name) name = "";  // NOTE: the original substitutes a fixed string (0x00B65FE8)
    if (blockage == 0) {
        async::ReportError("Skipping creation of obstacle %s with blockage flags of zero since it will have no effect\n",
                           name);
        return nullptr;
    }
    if (penalty == 1.0f) {
        async::ReportError("Skipping creation of obstacle %s with penalty mult of 1 since it will have no effect\n",
                           name);
        return nullptr;
    }
    const float values[] = {position.x, position.y, position.z, rotation.w, rotation.x, rotation.y,
                            rotation.z, extents.x,  extents.y,  extents.z};
    for (float v : values) {
        if (!IsFinite(v)) {
            async::ReportError("Skipping creation of obstacle %s with invalid floating point data\n", name);
            return nullptr;
        }
    }
    const uint32_t layers = settings.data.affectedLayers;
    if (layers == 0)
        async::ReportError("Obstacle %s created with a layer mask of zero which will have no effect\n", name);

    const small::Vec3 half{extents.x * 0.5f, extents.y * 0.5f, extents.z * 0.5f};
    // How far a retry moves the box: a small fraction of the context's length scale, but at
    // least a few float ulps of the position's magnitude.
    const float magnitude = std::sqrt(position.x * position.x + position.y * position.y + position.z * position.z);
    float nudge = std::max(small2::GetCurrentContextValue() * 0.05f, magnitude * 5.96e-6f);
    ObstacleTable& table = *planner.obstacles_98;

    for (int attempt = 0; attempt <= 5; ++attempt) {
        small::Vec3 at = position;
        if (attempt > 0) {
            const small::Vec3& d = kRetryNudges[attempt - 1];
            at = {at.x + d.x * nudge, at.y + d.y * nudge, at.z + d.z * nudge};
            nudge += nudge;
        }

        const uint32_t id = AllocateObstacleId(table);
        if (id == 0) {
            async::ReportError(" The number of obstacles allocated has reached the internal limit of %d obstacles.\n",
                               kMaxObstacles);
            return nullptr;
        }

        void* memory = r8::Memory().Allocate(sizeof(BoxObstacle), r8::g_listCategory);
        auto* box = new (memory) BoxObstacle();
        box->planner_8 = &planner;
        box->id_C = id;
        box->replayId_10 = replayId;
        box->prev_14 = box->next_18 = nullptr;
        box->data_20 = settings.data;
        box->data_20.penalty = penalty;
        box->data_20.blockageFlags = blockage;
        box->name_38 = settings.name_18;
        box->carvedLayers_40 = 0;
        ++planner.liveObstacles_A8;
        ++planner.obstaclesCreated_AC;
        small3::BuildTransform(box->toWorld_44, rotation, at);
        box->toLocal_84 = box->toWorld_44;
        r23::InvertRigidTransform(box->toLocal_84);
        box->bounds_C4 = {{-half.x, -half.y, -half.z}, {half.x, half.y, half.z}};
        small3::PlaneEq planes[6];
        small3::BuildBoxPlanes(box->bounds_C4, box->toWorld_44, planes);
        for (int i = 0; i < 6; ++i) box->planes_DC[i] = {planes[i].normal, planes[i].d};

        // Newest first.
        box->prev_14 = table.newest_14;
        if (table.newest_14) table.newest_14->next_18 = box;
        table.newest_14 = box;
        table.slots_4.data[id] = box;

        int32_t failure = 0;
        for (uint32_t bit = 0; bit < 32 && failure == 0; ++bit) {
            if (!(box->data_20.affectedLayers & (1u << bit))) continue;
            spatial::SpaceGraphs* layer = planner.layers_8[bit];
            if (!layer || layer->graphCount_18 == 0) continue;
            if (layer->regions_14 && kMaxIslandId - layer->regions_14->liveIslands_0 <= 0x14) {
                async::ReportError("Running low on available free islands.  CreateObstacle aborted for layer %d\n",
                                   bit);
                continue;
            }
            failure = CarveObstacleIntoLayer(planner, *box, *layer, false, nullptr);
        }
        if (failure == 0) return box;

        // Undo: take the box out of every layer it reached, then drop it.
        for (uint32_t bit = 0; bit < 32; ++bit) {
            if (!(box->carvedLayers_40 & (1u << bit))) continue;
            spatial::SpaceGraphs* layer = planner.layers_8[bit];
            if (layer && layer->graphCount_18 != 0) CarveObstacleIntoLayer(planner, *box, *layer, true, nullptr);
        }
        Unlink(table, box);
        delete box;
        if (failure != kCarveRetry) return nullptr;
    }
    return nullptr;
}

}  // namespace navpower::obstacles

namespace navpower::api {

// @func 0x0062C55C CreateObstacle
obstacles::Obstacle* CreateObstacle(const small3::SharedRef& space, const replay::Vec3* pos,
                                    const replay::Rotation* rot, const replay::Slot14Value* boxExtents,
                                    const obstacles::ObstacleSettings* settings) {
    // NOTE: with profiling enabled the original also times the call into a profiler slot.
    NavLock lock;
    const area::Space* spaceObj = spaces::SpaceOf(space);
    if (!spaceObj) return nullptr;
    PlannerSettings& plannerSettings = *System().parts_8->Planner();
    const uint32_t replayId = plannerSettings.nextObstacleId_34++;
    replay::LogCreateObstacle(reinterpret_cast<replay::SpaceHandle>(&space), replayId, pos, rot, boxExtents,
                              &settings->data);
    const small::Vec3 local = small3::TransformPoint(spaceObj->transform_7C, *pos);
    // NOTE: same scalar-first quaternion reading as CheckBoxFit.
    small3::QuatWxyz q{rot->x, rot->y, rot->z, rot->w};
    small3::QuatNormalize(q);
    const small3::QuatWxyz localRotation = small3::QuatMultiply(spaceObj->rotation_28, q);
    // NOTE: the planner module is mutable here; Space::PlanLayers only offers a const view.
    auto* planner = const_cast<area::PlanLayerTable*>(spaceObj->PlanLayers());
    return obstacles::CreateObstacleInPlanner(*planner, local, localRotation, *boxExtents, *settings, replayId);
}

}  // namespace navpower::api

namespace navpower::obstacles {

// @func 0x00624DE8 CreateObstacleTable
ObstacleTable* CreateObstacleTable(const Space* space) {
    void* memory = r8::Memory().Allocate(sizeof(ObstacleTable), r8::g_listCategory);
    auto* table = new (memory) ObstacleTable{space, HeapArray<Obstacle*>{}, nullptr};
    table->slots_4.category = r8::g_listCategory;  // NOTE: the original uses NavPower global 0x011AD24C
    table->slots_4.PushBack(nullptr);  // slot 0 is never used
    return table;
}

}  // namespace navpower::obstacles

namespace navpower::area {

}  // namespace navpower::area

namespace navpower::obstacles {

// @func 0x00624E84 ObstacleTable::Delete
void ObstacleTable::Delete(ObstacleTable* table) {
    if (!table) return;
    while (Obstacle* obstacle = table->newest_14) {
        table->newest_14 = obstacle->prev_14;
        delete obstacle;
    }
    r8::Memory().Free(table->slots_4.data);
    r8::Memory().Free(table);
}

}  // namespace navpower::obstacles

namespace navpower::area {

// @func 0x0062A6B0 PlanLayerTable::PlanLayerTable
PlanLayerTable::PlanLayerTable(const Space* space) : space_4(space) {
    obstacles_98 = obstacles::CreateObstacleTable(space);
    // The pending ring: a pool of 12-byte nodes (100 per chunk) and a self-linked sentinel.
    void* ringMemory = r8::Memory().Allocate(sizeof(PendingRing), 1);
    auto* ring = new (ringMemory) PendingRing{};
    void* poolMemory = r8::Memory().Allocate(sizeof(spatial::NodePool), 0);
    auto* pool = new (poolMemory) spatial::NodePool();
    pool->Init(sizeof(PendingRing::Node), 100, 1);
    ring->pool_0 = ring->pool_4 = pool;
    auto* sentinel = static_cast<PendingRing::Node*>(pool->Take());
    sentinel->prev_4 = sentinel->next_8 = sentinel;
    ring->sentinel_8 = sentinel;
    ring->count_C = 0;
    pending_9C = ring;
    api::System().parts_8->Planner()->spaceTables_4.PushBack(this);
}

// @func 0x0062BEDC PlanLayerTable::~PlanLayerTable
// @func 0x0062BA70 PlanLayerTable::~PlanLayerTable  (deleting destructor)
PlanLayerTable::~PlanLayerTable() {
    auto& tables = api::System().parts_8->Planner()->spaceTables_4;
    tables.count = static_cast<int32_t>(std::remove(tables.data, tables.data + tables.count, this) - tables.data);
    if (livePaths_A4 != 0)
        async::ReportError("PolylinePathRCPtr Leak: %d PolylinePathRCPtr objects still exist when space destroyed\n",
                           livePaths_A4);

    // Probe history: every trace, the nodes' pool and the ring.
    if (PendingRing* ring = pending_9C) {
        for (PendingRing::Node* node = ring->sentinel_8->next_8; node != ring->sentinel_8;) {
            PendingRing::Node* next = node->next_8;
            if (probe::ProbeTrace* trace = node->trace_0) {
                trace->points_0.Release();
                r8::Memory().Free(trace);
            }
            node = next;
        }
        ring->pool_0->FreeChunks();
        r8::Memory().Free(ring->pool_0);
        r8::Memory().Free(ring);
        pending_9C = nullptr;
    }

    if (!obstacles_98->IsEmpty()) async::ReportError("Obstacle leak: space still contains obstacles when destroyed.\n");
    obstacles::ObstacleTable::Delete(obstacles_98);
    obstacles_98 = nullptr;

    if (linkTypes_88.count != 0)
        async::ReportError("Link leak: space still contains %d links when destroyed.\n", linkTypes_88.count);
    for (int32_t i = 0; i < linkTypes_88.count; ++i) {
        delete linkTypes_88.data[i];
    }
    linkTypes_88.Release();

    int32_t nonEmpty = 0;
    for (PlanLayer*& layer : layers_8) {
        if (!layer) continue;
        if (layer->graphCount_18 != 0) ++nonEmpty;
        layer->Release();
        r8::Memory().Free(layer);
        layer = nullptr;
    }
    if (nonEmpty > 0)
        async::ReportError("NavLayer leak: space still has %d non-empty NavLayers when destroyed.\n", nonEmpty);
}

void PlanLayerTable::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x00628174 PlanLayerTable::PreSimulate
void PlanLayerTable::PreSimulate(float) {
    if (++frames_A0 <= 29) return;
    const float frames = static_cast<float>(frames_A0);
    frames_A0 = 0;
    obstaclesPerFrame_B0 = static_cast<float>(obstaclesCreated_AC) / frames;
    obstaclesCreated_AC = 0;
}

}  // namespace navpower::area

namespace navpower::api {

// @func 0x0062AA48 PlannerSettings::Notify
void PlannerSettings::Notify(void* arg) {
    auto* space = static_cast<Space*>(arg);
    void* memory = r8::Memory().Allocate(sizeof(area::PlanLayerTable), r8::g_listCategory);
    space->modules_BC.data[kPlannerModule] = new (memory) area::PlanLayerTable(space);
}

}  // namespace navpower::api

namespace navpower::api {

// @func 0x0062871C PlannerSettings::~PlannerSettings
PlannerSettings::~PlannerSettings() {
    spaceTables_4.count = 0;
    if (spaceTables_4.data) r8::Memory().Free(spaceTables_4.data);
    spaceTables_4.data = nullptr;
    spaceTables_4.capacity = 0;
}

void PlannerSettings::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x00628640 PlannerSettings::~PlannerSettings  (deleting destructor)
void PlannerSettings::Destroy() { delete this; }

// @func 0x00A6D764 PlannerSettings::Slot3
void PlannerSettings::Slot3() {}

// @func 0x00A6D770 PlannerSettings::Update
void PlannerSettings::Update() {}

// @func 0x00627C94 PlannerSettings::Stop
void PlannerSettings::Stop() {
    if (replayPlayer_20) replayPlayer_20->Slot1();  // deleting destructor
    replayPlayer_20 = nullptr;
}

// NOTE: the original also registers the NavGraph resource handler with the system's resource
// manager here (0x00676C64, handler 0x00627E64); the port's resource manager is reached
// through NavResources.
// @func 0x0062CAB4 RegisterPlannerModule
void RegisterPlannerModule() {
    NavLock lock;
    void* memory = r8::Memory().Allocate(sizeof(PlannerSettings), r8::g_listCategory);
    auto* module = new (memory) PlannerSettings();
    module->spaceTables_4.category = r8::g_listCategory;
    SystemParts& parts = InitSystemComponents();
    if (!parts.slots_0[1])
        parts.slots_0[1] = module;
    else
        module->Destroy();
    // Nav graph resources: component 1 (the planner), resource type 0.
    constexpr uint32_t kNavGraphResource = 1u << 16;
    spaces::System()->resources_54->handlers_0.Register(kNavGraphResource, area::NavGraphResourceHandler,
                                                        area::NavGraphRemoveHandler, r13::IsSupportedResourceVersion);
}

}  // namespace navpower::api

namespace navpower::obstacles {

// @func 0x00637B0C PendingObstacleCreation::Create
void PendingObstacleCreation::Create() {
    api::NavLock lock;
    const small3::SharedRef& space = ref_8;
    const Slot14Value extents{extents_28.x, extents_28.y, extents_28.z};
    Obstacle* obstacle = api::CreateObstacle(space, &position_C, &rotation_18, &extents, &settings_38);
    block_4->Link(obstacle);
}

}  // namespace navpower::obstacles

namespace navpower::api {

// @func 0x00637E8C CreateObstacleAsync
refs::RefPtr CreateObstacleAsync(const small3::SharedRef& space, const replay::Vec3* pos, const replay::Rotation* rot,
                                 const replay::Slot14Value* boxExtents, const obstacles::ObstacleSettings* settings) {
    NavLock lock;
    AsyncSimulator* async = System().asyncSim_40;
    refs::RefBlock* block = NewEmptyRefBlock();
    if (async && async->IsSimulating()) {
        auto* pending = new (r8::Memory().Allocate(sizeof(obstacles::PendingObstacleCreation), small2::g_defaultTag))
            obstacles::PendingObstacleCreation(block);
        pending->ref_8.InitFrom(space);
        pending->position_C = *pos;
        pending->rotation_18 = *rot;
        pending->extents_28 = {boxExtents->x, boxExtents->y, boxExtents->z};
        pending->settings_38 = *settings;
        async->Queue(pending);  // runs PendingObstacleCreation::Create after the step
    } else {
        block->Link(CreateObstacle(space, pos, rot, boxExtents, settings));
    }
    block->refsAndFlags_4 += refs::RefBlock::kCountUnit;
    return refs::RefPtr{block};
}

// @func 0x006382A8 CreateObstacleAsync
refs::RefPtr CreateObstacleAsync(const replay::Vec3* pos, const replay::Rotation* rot,
                                 const replay::Slot14Value* boxExtents, const obstacles::ObstacleSettings* settings) {
    return CreateObstacleAsync(spaces::DefaultSpaceFor("CreateObstacleAsync"), pos, rot, boxExtents, settings);
}

}  // namespace navpower::api
