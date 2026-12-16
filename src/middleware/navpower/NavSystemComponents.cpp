// The NavPower system's component set and the navigator / mover module components.
#include <new>
#include <vector>

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavObstacles.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::api {

// NOTE: part of the system constructor (0x0066B948: a 0x24-byte block cleared and stored at
// system +8); the port creates it on first use instead.
SystemParts& InitSystemComponents() {
    SystemView& system = System();
    if (!system.parts_8) {
        void* memory = r8::Memory().Allocate(sizeof(SystemParts), r8::g_listCategory);
        system.parts_8 = new (memory) SystemParts();
        r23::g_systemComponents = system.parts_8;
    }
    return *system.parts_8;
}

// ---- navigator module ---------------------------------------------------------------------
// @func 0x006CA820 NavigatorSettings::~NavigatorSettings
NavigatorSettings::~NavigatorSettings() {
    if (replay::g_navigatorReplayIds == &navigators_34) {
        replay::g_navigatorReplayIds = replay::g_repulsorReplayIds = replay::g_linkReservationReplayIds = nullptr;
    }
    ownedObjects_54.Clear();
    repulsors_44.Clear();
    navigators_34.Clear();
    spaces_4.Release();
}

void NavigatorSettings::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x006CA6A4 NavigatorSettings::~NavigatorSettings  (deleting destructor)
void NavigatorSettings::Destroy() { delete this; }

// @func 0x006CA2B4 NavigatorSettings::Stop
// NOTE: the original calls an empty function here.
void NavigatorSettings::Stop() {}

// ---- mover module ---------------------------------------------------------------------------
// @func 0x00684710 MoverSettings::~MoverSettings
MoverSettings::~MoverSettings() { registries_4.Release(); }

void MoverSettings::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x00684634 MoverSettings::~MoverSettings  (deleting destructor)
void MoverSettings::Destroy() { delete this; }

// @func 0x00684288 MoverSettings::Stop
void MoverSettings::Stop() {
    replay::g_moverReplayIds = nullptr;
    delete replayObjects_1C;
    replayObjects_1C = nullptr;
}

// @func 0x006841DC MoverSettings::Update
void MoverSettings::Update() { r8::ScaledContextValue(&maxSnapOnCreationDist_30); }

// @func 0x00686304 MoverSettings::Notify
void MoverSettings::Notify(void* arg) {
    auto* space = static_cast<Space*>(arg);
    void* memory = r8::Memory().Allocate(sizeof(r23::MoverRegistry), r23::g_behaviourCategory);
    space->modules_BC.data[kMoverModule] = new (memory) r23::MoverRegistry(space);
}

}  // namespace navpower::api

namespace navpower::r23 {

// @func 0x00685F78 MoverRegistry::MoverRegistry
MoverRegistry::MoverRegistry(Space* space) : space_4(space) {
    movers_8.category = g_behaviourCategory;
    // The obstacle creation queue: a pool of requests (25 per chunk) and a self-linked sentinel.
    void* poolMemory = r8::Memory().Allocate(sizeof(spatial::NodePool), g_behaviourCategory);
    auto* pool = new (poolMemory) spatial::NodePool();
    pool->Init(sizeof(obstacles::ObstacleRequest), 25, g_behaviourCategory);
    obstacleQueue_24.pool_0 = pool;
    auto* sentinel = static_cast<obstacles::ObstacleRequest*>(pool->Take());
    sentinel->next_50 = sentinel->prev_54 = sentinel;
    obstacleQueue_24.sentinel_8 = sentinel;

    void* listsMemory = r8::Memory().Allocate(sizeof(MoverLists), g_behaviourCategory);
    lists_20 = new (listsMemory) MoverLists();
    lists_20->first_4.movers.category = lists_20->second_18.movers.category = g_behaviourCategory;
    api::System().parts_8->Movers()->registries_4.PushBack(this);
}

// @func 0x006857D4 MoverRegistry::~MoverRegistry
MoverRegistry::~MoverRegistry() {
    spatial::PodArray<MoverRegistry*>& registries = api::System().parts_8->Movers()->registries_4;
    for (int32_t i = 0; i < registries.count; ++i)
        if (registries.data[i] == this) {
            for (int32_t j = i + 1; j < registries.count; ++j) registries.data[j - 1] = registries.data[j];
            --registries.count;
            break;
        }
    // Each mover's destructor takes itself off the lists, so pop before deleting.
    while (movers_8.count > 0) {
        Mover* mover = movers_8.data[--movers_8.count];
        delete mover;  // the mover's virtual deleting destructor in the original
    }
    if (lists_20) {
        lists_20->second_18.movers.Release();
        lists_20->first_4.movers.Release();
        r8::Memory().Free(lists_20);
        lists_20 = nullptr;
    }
    if (spatial::NodePool* pool = obstacleQueue_24.pool_0) {
        pool->FreeChunks();
        r8::Memory().Free(pool);
        obstacleQueue_24.pool_0 = nullptr;
        obstacleQueue_24.sentinel_8 = nullptr;
    }
    movers_8.Release();
}

// @func 0x006854F4 MoverRegistry::~MoverRegistry  (deleting destructor)
void MoverRegistry::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x00685C08 MoverRegistry::AddMover
void MoverRegistry::AddMover(Mover* mover) {
    movers_8.PushBack(mover);
    MoverList& a = lists_20->first_4;
    MoverList& b = lists_20->second_18;
    (a.movers.count > b.movers.count ? b : a).movers.PushBack(mover);
    ++api::System().parts_8->Movers()->moverCount_24;
}

// @func 0x00686824 MoverRegistry::CreateQueuedObstacles
// Creates the oldest queued obstacle in the space's planner and hands it to the request's
// handle (one creation per step; requests without a handle are discarded on the way).
void MoverRegistry::CreateQueuedObstacles(float dt) {
    if (dt == 0.0f) return;
    obstacles::ObstacleQueue& queue = obstacleQueue_24;
    obstacles::ObstacleRequest* const head = queue.sentinel_8;
    while (head->next_50 != head) {
        obstacles::ObstacleRequest* request = head->next_50;
        // Take the request out of the queue (keeping a copy and our own handle reference).
        const obstacles::ObstacleRequest copy = *request;
        refs::RefBlock* handle = copy.handle_48.block;
        if (handle) handle->refsAndFlags_4 += refs::RefBlock::kCountUnit;
        if (request->handle_48.block) refs::DropReference(request->handle_48.block);
        request->handle_48.block = nullptr;
        request->prev_54->next_50 = request->next_50;
        request->next_50->prev_54 = request->prev_54;
        queue.pool_0->Give(request);
        if (!handle) continue;

        auto* planner = static_cast<area::PlanLayerTable*>(space_4->modules_BC.data[kPlannerModule]);
        // NOTE: the request's rotation words are handed over unchanged (scalar-first reading,
        // as in CreateObstacle).
        const small3::QuatWxyz rotation{copy.rotation_C.x, copy.rotation_C.y, copy.rotation_C.z,
                                        copy.rotation_C.w};
        const replay::Slot14Value extents{copy.extents_1C.x, copy.extents_1C.y, copy.extents_1C.z};
        obstacles::Obstacle* obstacle =
            obstacles::CreateObstacleInPlanner(*planner, copy.position_0, rotation, extents, copy.settings_28, 0);
        reinterpret_cast<async::TrackedState*>(handle)->Link(reinterpret_cast<async::LinkPartner*>(obstacle));
        refs::DropReference(handle);
        return;  // one creation per step
    }
}

// @func 0x006847BC MoverRegistry::RecordPositions
void MoverRegistry::RecordPositions(float dt) {
    const bool recording =
        g_systemObjects && reinterpret_cast<const small3::PendingList*>(g_systemObjects)->AnyPending();
    const bool playing = g_shutdownCallbacks && g_shutdownCallbacks->owner_10;
    if (!recording && !playing) return;
    if (movers_8.count == 0) return;
    recordTimer_30 += dt;
    if (recordTimer_30 < 1.0f) return;
    recordTimer_30 = 0;
    std::vector<replay::MoverPosRecord> records;
    records.reserve(size_t(movers_8.count));
    for (int32_t i = 0; i < movers_8.count; ++i) {
        Mover* mover = movers_8.data[i];
        records.push_back({mover->replayId_140, mover->behaviours_2F4.active_18->Position()});
    }
    if (recording) {
        const replay::MoverPosRecordList list{records.data(), int32_t(records.size())};
        replay::LogMoverReplayPosRecords(space_4 ? space_4->id_8 : -1, &list);
    }
    if (playing) PlayMoverReplayPosRecords();
}

// @func 0x00686AFC MoverRegistry::Simulate
// After the movement steps: every mover's post-step, then the queued obstacle creations and
// the periodic position recording.
// NOTE: the mover post-step 0x006A8620 is not ported (it needs the 4.8 KB 0x0069F458), so
// movers are not visited here yet.
void MoverRegistry::Simulate(float dt) {
    CreateQueuedObstacles(dt);
    RecordPositions(dt);
}

}  // namespace navpower::r23
