// NavPower public API entry points that run under the system-wide lock.
//
// The original guards every public call with one lightweight mutex owned by the NavPower
// system object (+0x3C); systems created without threading support have no mutex and skip
// locking. NavLock models that guard with the std::recursive_mutex installed via small3::SetSystemLock.
// Each entry point logs itself to the replay recorder and then applies the change.
#pragma once

#include <cstdint>
#include <cstdio>
#include <mutex>
#include <vector>

#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavComponent.h"
#include "middleware/navpower/NavMoverTypes.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavReplayIdMap.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSweepPrune.h"

namespace navpower::replay { struct RadiusData; struct AsyncSimSpec; class Player; }
namespace navpower::obstacles { struct Obstacle; struct ObstacleSettings; }

namespace navpower::api {

using small::Vec3;

// Scoped system lock; does nothing when the system has no mutex.
class NavLock {
public:
    NavLock() : mutex_(small3::GetSystemLock()) {
        if (mutex_) mutex_->lock();
    }
    ~NavLock() {
        if (mutex_) mutex_->unlock();
    }
    NavLock(const NavLock&) = delete;
    NavLock& operator=(const NavLock&) = delete;

private:
    std::recursive_mutex* mutex_;
};

// ---- global settings blocks reached from the system object ---------------------------
struct PlannerSettings final : r23::Component {
    // Planner modules of every live space (appended by Notify).
    HeapArray<area::PlanLayerTable*> spaceTables_4{};
    // NOTE: also the EnableHighQualityPathing flag: switching it rescales every layer's
    // edge costs.
    // Set: edge costs are not kept up to date (loaded graphs drop them, carving leaves them
    // unknown) and carving an obstacle also refreshes its neighbours' links. NOTE: name guessed.
    bool lazyEdgeCosts_14 = false;
    // Visit stamp of the last area search (edgewalk::AcquireVisitStamp) and whether a search
    // is using it.
    uint32_t stamp_18 = 0;
    bool stampTaken_1C = false;
    // Replay player of planner records (created by Start, deleted by Stop).
    replay::Player* replayPlayer_20 = nullptr;
    // Heap block of the original (+0x24): twelve flags and a word that starts at -1.
    struct Flags {
        uint8_t flags[12] = {};
        uint8_t field_C = 0;  // set: probes are kept in each space's probe history (debug)
        int32_t field_10 = -1;
    } flags_24;
    float navgraphConnectionDist_28 = -1.0f;
    uint32_t nextPathId_2C = 0;      // replay id of the last polyline path created
    uint32_t nextLinkId_30 = 0;      // replay id of the last link created
    uint32_t nextObstacleId_34 = 0;  // replay id of the next obstacle
    bool aggressiveLinkSnapping_38 = false;
    bool multiNavGraphStreamConnections_39 = false;
    uint8_t field_3A = 0, field_3B = 0;
    std::FILE* pathLog_3C = nullptr;  // optional path planner trace log (cleared by Start)

    ~PlannerSettings();
    static void operator delete(void* p);
    void Slot0() override {}  // see ~PlannerSettings
    void Destroy() override;
    // Module start: creates the planner replay player (registered as the planner record
    // decoder).
    void Start() override;
    void Slot3() override;
    // Module stop: deletes the replay player.
    void Stop() override;
    // Component notification for a new space (Space*): creates its planner module (module
    // slot 1).
    void Notify(void* space) override;
    void Update() override;
};
// Heap array of (replay id, object) pairs kept by a module.
using IdObjectMap = replay::ReplayIdMap;
struct NavigatorSettings final : r23::Component {
    // Navigator module object (vtable 0x00F2C9A8, 0x64 bytes); fields not listed start zeroed.
    spatial::PodArray<sap::SpaceNavigators*> spaces_4{};  // one per space with navigators
    uint32_t field_14 = 0;
    uint32_t nextNavigatorId_18 = 0;  // replay id of the next navigator (also bumped by failed creations)
    uint32_t field_1C = 0, field_20 = 0;
    int32_t navigatorCount_24 = 0;
    int32_t repulsorCount_28 = 0;
    bool constraintSolver_2C = false;
    uint8_t featureFlags_30[4] = {};  // heap block of 4 flags in the original
    IdObjectMap navigators_34;     // NavigatorObject*
    IdObjectMap repulsors_44;      // Repulsor*
    IdObjectMap ownedObjects_54;   // refs::RefTarget*, destroyed through their destructor

    // Frees the module's lists (the objects in them are not destroyed here).
    ~NavigatorSettings();
    static void operator delete(void* p);
    void Slot0() override {}  // see ~NavigatorSettings
    void Destroy() override;
    void PrintStats() const;  // debug statistics dump (when enabled)
    // Destroys every navigator, repulsor and owned object of the module.
    void DestroyAll();
    // Start of the navigator module: registers its replay decoder and resets the counters.
    void Start() override;
    void Slot3() override { PrintStats(); }
    void Stop() override;
    // Component notification for a new space (vtable slot 5): gives the space its
    // navigator module (slot kNavigatorModule).
    void AttachToSpace(Space* space);
    void Notify(void* space) override { AttachToSpace(static_cast<Space*>(space)); }
    void Update() override {}  // NOTE: the shared empty method 0x00A6D770
};
// Debug switches of the mover module (MoverSettings::featureFlags_20).
enum MoverFeature : int {
    kDrawMovers = 0,
    kDrawGoals = 1,
    kDrawArrivals = 2,       // also records them
    kDrawNames = 3,          // the client's debug names
    kDrawStates = 4,
    kDrawFlocking = 5,       // a line from the walker to each flock mate it is drawn towards
    kDrawClientMotion = 6,
    kDrawCorners = 7,
    kDrawFollowerGoals = 8,
};
struct MoverSettings final : r23::Component {
    // Mover module object (vtable 0x00F2C568, 0x34 bytes); fields not listed start zeroed.
    spatial::PodArray<r23::MoverRegistry*> registries_4{};  // mover module of every space
    uint8_t featureFlags_20[9] = {};  // MoverFeature switches (a heap block in the original)
    uint32_t field_14 = 0;
    uint32_t probeSerial_18 = 0;  // ground probes created so far
    r13::MoverReplayMaps* replayObjects_1C = nullptr;  // replay id -> mover / repulsor maps
    uint32_t field_2C = 0;
    int32_t moverCount_24 = 0;
    bool distributedSteeringUpdates_28 = false;
    bool forceSnapToNavgraph_29 = false;
    float maxSnapOnCreationDist_30 = 0;

    ~MoverSettings();
    static void operator delete(void* p);
    void Slot0() override {}  // see ~MoverSettings
    void Destroy() override;
    // Start of the mover module: creates its replay maps (registering the mover decoder)
    // and resets the counters.
    void Start() override;
    void PrintStats() const;  // debug statistics dump (when enabled)
    void Slot3() override { PrintStats(); }
    // Stop: deletes the replay maps.
    void Stop() override;
    // Component notification for a new space: gives the space its mover module.
    void Notify(void* space) override;
    // Re-reads the creation snap distance from the current context's unit length.
    void Update() override;
};
// The system's component set (system +0x08, r23::g_systemComponents): the planner, navigator
// and mover modules sit in slots 1, 3 and 4 (null until registered).
struct SystemParts : r23::ComponentSet {
    PlannerSettings* Planner() const { return static_cast<PlannerSettings*>(slots_0[1]); }
    NavigatorSettings* Navigators() const { return static_cast<NavigatorSettings*>(slots_0[3]); }
    MoverSettings* Movers() const { return static_cast<MoverSettings*>(slots_0[4]); }
};
// Creates the (empty) component set and installs it as System().parts_8 and
// r23::g_systemComponents, once.
SystemParts& InitSystemComponents();
// Public API: attaches NavPower to a SPURS instance (no-op beyond logging on PC).
void SetSpursData(const replay::SpursData* data);
// Asynchronous simulation driver (system +0x40, vtable 0x00F2C488). Work that must not run
// while a step is in flight (the step itself, deferred destructions and deferred creations)
// is queued as tracked handles; RunQueued runs and deletes them in queue order. With
// asynchronous simulation enabled, SimulateAsync queues the step and kicks the worker thread
// to run the queue; otherwise the step runs on the calling thread.
class AsyncSimulator {
public:
    using CompletionCallback = void (*)();
    AsyncSimulator() = default;
    ~AsyncSimulator();
    AsyncSimulator(const AsyncSimulator&) = delete;
    AsyncSimulator& operator=(const AsyncSimulator&) = delete;
    static void operator delete(void* p);

    // Slot 2: simulates `simTime` seconds; asynchronously (on a worker started with `spec`'s
    // thread settings, restarted when they change) while enabled.
    void SimulateAsync(float simTime, const replay::AsyncSimSpec* spec);
    // Slot 3: runs and deletes every queued handle (oldest first).
    void RunQueued();
    // Slot 4 / 5: the hook run after each asynchronous step.
    void SetCompletionCallback(CompletionCallback callback);
    void InvokeCompletionCallback() const;
    // Slot 6: switching off runs (cancels) everything still queued.
    void EnableAsyncSimulation(bool enable);
    // Slot 7: true while asynchronous simulation is enabled; objects must then not be
    // created or destroyed directly but through Queue.
    bool IsSimulating() const;
    // Slot 8: queues `handle`; it is run and deleted by the next RunQueued.
    void Queue(refs::TrackedHandle* handle);
    // Slot 9: deletes (without running) the queued handle on `block`.
    void CancelPendingCreation(refs::RefBlock* block);

    // NOTE: older call sites name slot 8 after its use for destructions.
    void DeferDestroy(refs::TrackedHandle* handle) { Queue(handle); }

private:
    std::vector<refs::TrackedHandle*> queue_4;  // newest at the back
    async::AsyncSimThread* thread_8 = nullptr;
    replay::AsyncSimSpec spec_C{false, 0, 3};    // settings the worker was started with
    bool enabled_18 = true;
    CompletionCallback completion_1C = nullptr;
};
// Creates the system's asynchronous simulation driver.
AsyncSimulator* CreateAsyncSimulator();
// SPU job modules (system +0x44).
struct SpuModules {
    virtual ~SpuModules() = default;
    virtual void EnableModule(uint32_t module, bool enable) = 0;  // slot 4
};

// NOTE: view of the NavPower system object's subsystem pointers (+0x08, +0x40, +0x44; r23::g_trackedItems is
// +0x38).
struct SystemView {
    SystemParts* parts_8 = nullptr;
    AsyncSimulator* asyncSim_40 = nullptr;
    SpuModules* spu_44 = nullptr;
};
SystemView& System();

// Create the navigator / mover module objects and install them in their system slots
// (component 3 / 4) unless a module is already there. Both run under the system lock.
void RegisterNavigatorModule();
void RegisterMoverModule();
// Creates the planner module and installs it as system component 1 (planner_4) unless a
// module is already there; runs under the system lock.
void RegisterPlannerModule();

void EnableAggressiveLinkSnapping(bool enable);
void EnableMultiNavGraphStreamConnections(bool enable);
void EnableHighQualityPathing(bool enable);
// Public link API: moves the link onto the plan layers in `layerMask`.
void LinkSetLayerMask(r23::LinkType* link, uint32_t layerMask);
// Enables or disables every link of `link` (logged for replay).
void LinkEnable(r23::LinkType* link, bool enable);
// Applies new settings to `link` (logged for replay).
void LinkSetData(r23::LinkType* link, const replay::LinkData& data);
// Public link API: destroys the link (null is ignored).
void DestroyLink(r23::LinkType* link);
// Public link API: the link's entry and exit edges in world coordinates. False (edges set
// to the default vector) when the handle no longer refers to a link.
bool GetLinkEdges(const refs::RefPtr& link, small::Vec3 entryEdge[2], small::Vec3 exitEdge[2]);
// Public obstacle API: creates a box obstacle at a world position/rotation in `space` and
// carves it into the affected plan layers. Null when the space is gone or creation failed.
// CreateObstacle, or while an asynchronous step runs a queued creation (PendingObstacleCreation);
// either way a counted handle whose block receives the obstacle. The second form uses the
// default space.
refs::RefPtr CreateObstacleAsync(const small3::SharedRef& space, const replay::Vec3* pos, const replay::Rotation* rot,
                                 const replay::Slot14Value* boxExtents, const obstacles::ObstacleSettings* settings);
refs::RefPtr CreateObstacleAsync(const replay::Vec3* pos, const replay::Rotation* rot,
                                 const replay::Slot14Value* boxExtents, const obstacles::ObstacleSettings* settings);
obstacles::Obstacle* CreateObstacle(const small3::SharedRef& space, const replay::Vec3* pos,
                                    const replay::Rotation* rot, const replay::Slot14Value* boxExtents,
                                    const obstacles::ObstacleSettings* settings);
void EnableBatchProbeProcessing(bool enable);
// Public API: hands NavPower the client's answers to its batched ground probes. Results are
// matched in order against the oldest outstanding probe items (by request id; a result
// that does not match the oldest item is skipped); each answered item takes the hit flag
// and the hit point (into its space) and moves to the front of the item list.
void SupplyProbeResults(const replay::ProbeRequest* results, int32_t count);
void EnableDistributedSteeringUpdates(bool enable);
void ForceSnapToNavgraphForCreateAndTeleport(bool enable);
void NavigatorEnableConstraintSolver(bool enable);

// Link data of a custom link (copied from the link, +0x20), or the defaults when the
// handle's link is gone.
// The settings of the link behind `link` (the defaults for an empty or dead handle).
replay::LinkData* GetLinkData(replay::LinkData* out, const refs::RefPtr& link);

// Puts custom link data into its valid ranges: negative distances get their defaults
// (4 units snap, 1 unit may-use), penaltyMult is clamped to [0.1, 15] (with a warning),
// distances to [0, g_maxLinkDistance] (may-use at least 0.1 units), and a negative
// maxSimultaneous means unlimited.
void ValidateLinkData(replay::LinkData* data);
extern float g_maxLinkDistance;  // NOTE: runtime NavPower global (0x011ACD04 + 0xC)

// Releases a counted handle under the system lock (see refs::RefPtr::Release).
void ReleaseHandle(refs::RefPtr* handle);

// True when the two handles name the same object (compared under the system lock).
bool SameHandle(const uint32_t* a, const uint32_t* b);

void SetPlannerSystemParams(const replay::PlannerSystemParams* params);
void SetMoverSystemParams(const replay::MoverSystemParams* params);

// Starts an asynchronous simulation step (the lock only covers the replay log).
void SystemSimulateAsync(float simTime, const replay::AsyncSimSpec* spec);
void EnableAsyncSimulation(bool enable);
void EnableSPUModule(uint32_t module, bool enable);

// ---- spaces ---------------------------------------------------------------------------
using navpower::SpaceModule;  // NavSpace.h
using navpower::Space;

struct SpaceRef {     // what a space handle points at
    Space* space;
};
void SpaceSetUserData(SpaceRef* const* handle, uint32_t userData);
// Public API: shifts the default space by `offset` (reports an error first when the default
// space was disabled; the call still goes ahead).
void RelocateWorld(const Vec3& offset);
// Public API: moves a space to `pos` (world). No-op for a dead handle.
void SpaceSetPos(SpaceRef* const* handle, const Vec3& pos);
// Advances one space by `simTime` (marks the system as simulating, logs the call).
void SpaceSimulate(SpaceRef* const* handle, float simTime);

// ---- repulsors ------------------------------------------------------------------------
// A repulsor is a broadphase body that other bodies steer around (the merged view of the
// original's repulsor object and sap::Body): radius data in radius_28/outerCushion_2C/
// innerCushion_30, type_38, multiplier_3C, replay id = id_74.
struct Repulsor : sap::Body {
    using sap::Body::Body;

    // Locked API entry: moves the repulsor to a world position.
    void SetPos(const Vec3& worldPos);

    void SetVel(const Vec3& worldVel);
    void SetBulk(float bulk);
    void SetRadiusData(const replay::RadiusData* data);
    void SetRepulsorType(int32_t type);
    void SetMultiplier(float multiplier);
    void SetIdentityFlags(uint32_t flags);
};
// Public API: creates a repulsor in a space at world `pos` moving at `vel`. Its broadphase
// box half extent is the sum of the three radius values; it starts at the maximum bulk.
// Returns null for a dead space handle (the repulsor serial is still consumed).
Repulsor* CreateRepulsor(const small3::SharedRef& space, const Vec3& pos, const Vec3& vel,
                         const replay::RadiusData& radius, int32_t type, float multiplier,
                         uint32_t identityFlags);
void DestroyRepulsor(Repulsor* repulsor);

// ---- movers ---------------------------------------------------------------------------
// One follower attached to a leader mover (0x18 bytes in the original).
struct FollowerEntry {
    refs::RefBlock* follower_0 = nullptr;  // counted reference to the follower mover
    // The follower's slot: the world point it walks to (Mover::UpdateFollowerSlots).
    Vec3 offset_4{};
    // Flocking state of the slot: 0 new, 1 near the leader, 2 straggling (pulled back
    // within the flock radius), 3 lined up behind a leader near its start.
    uint32_t flockState_10 = 0;
    float circulateTimer_14 = 0;  // seconds until the slot is re-drawn (FollowerTune circulate)
};
struct FollowerList {
    FollowerEntry* Find(const Mover* follower) const;  // null when not in the list
    FollowerEntry* data_0 = nullptr;
    int32_t count_4 = 0;
    int32_t capacity_8 = 0;
    uint32_t category_C = 0;      // allocation category of data_0
    // Formation of the followers, from the first follower's FollowMoverSpec: formation 0
    // places them on rings behind the leader (first ring at `followDistance`, each ring
    // spanning `arcSpread` degrees), formation 1 lets them flock around the leader within
    // `followDistance`.
    replay::FollowMoverSpec formation_10{0, 0, 0};
    // The leader is in walker mode near its start (Mover::IsNearStartInModeOne), refreshed
    // by the leader's PrepareStep.
    bool leaderNearStart_1C = false;
    refs::RefBlock* ref_20 = nullptr;  // NOTE: counted reference released with the list; purpose unknown
};

// The mover itself (navpower::Mover, NavMover.h); its locked API is defined in NavLocked.cpp.
using navpower::Mover;

// ---- shared counted handles -------------------------------------------------------------
struct CountedLink {      // heap block shared by handles
    void** target;        // back-pointer slot in the referenced object (cleared on release)
    int32_t refs;
};
void ReleaseLink(CountedLink** handle);

}  // namespace navpower::api
