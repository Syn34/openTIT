// NavPower public API entry points that run under the system-wide lock.
//
// The original guards every public call with one lightweight mutex owned by the NavPower
// system object (+0x3C); systems created without threading support have no mutex and skip
// locking. NavLock models that guard with the std::mutex installed via small3::SetSystemLock.
// Each entry point logs itself to the replay recorder and then applies the change.
#pragma once

#include <cstdint>
#include <mutex>

#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavComponent.h"
#include "middleware/navpower/NavMoverTypes.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavReplay.h"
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
    std::mutex* mutex_;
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
    uint32_t field_18 = 0;
    bool field_1C = false;
    // Replay player of planner records (created by Start, deleted by Stop).
    replay::Player* replayPlayer_20 = nullptr;
    // Heap block of the original (+0x24): twelve flags and a word that starts at -1.
    struct Flags {
        uint8_t flags[12] = {};
        uint8_t field_C = 0;
        int32_t field_10 = -1;
    } flags_24;
    float navgraphConnectionDist_28 = -1.0f;
    uint32_t field_2C = 0;
    uint32_t nextLinkId_30 = 0;      // replay id of the last link created
    uint32_t nextObstacleId_34 = 0;  // replay id of the next obstacle
    bool aggressiveLinkSnapping_38 = false;
    bool multiNavGraphStreamConnections_39 = false;
    uint8_t field_3A = 0, field_3B = 0;
    uint32_t field_3C = 0;           // NOTE: cleared by Start; meaning unknown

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
struct IdObjectMap {
    struct Entry {
        uint32_t replayId;
        void* object;
    };
    Entry* data = nullptr;
    int32_t count = 0;
    int32_t capacity = 0;
    uint32_t category = 0;
    void Clear();  // frees the storage
};
struct NavigatorSettings {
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
    void PrintStats() const;  // debug statistics dump (when enabled)
    // Destroys every navigator, repulsor and owned object of the module.
    void DestroyAll();
    // Start of the navigator module: registers its replay decoder and resets the counters.
    void Start();
    // Component notification for a new space (vtable slot 5): gives the space its
    // navigator module (slot kNavigatorModule).
    void AttachToSpace(Space* space);
};
struct MoverSettings {
    // Mover module object (vtable 0x00F2C568, 0x34 bytes); fields not listed start zeroed.
    uint8_t featureFlags_20[9] = {};  // heap block of 9 flags in the original
    uint32_t field_14 = 0, field_18 = 0;
    r13::BufferPairF2C740* replayObjects_1C = nullptr;  // replay id -> mover / repulsor maps
    uint32_t field_2C = 0;
    // Start of the mover module: creates its replay maps (registering the mover decoder)
    // and resets the counters.
    void Start();
    int32_t moverCount_24 = 0;
    void PrintStats() const;  // debug statistics dump (when enabled)
    bool distributedSteeringUpdates_28 = false;
    bool forceSnapToNavgraph_29 = false;
    float maxSnapOnCreationDist_30 = 0;
};
struct ProbeSettings {
    bool batchProbeProcessing_8 = false;
};
struct SystemParts {  // system +0x08
    PlannerSettings* planner_4 = nullptr;
    NavigatorSettings* navigators_C = nullptr;
    MoverSettings* movers_10 = nullptr;
};
// Asynchronous (threaded) simulation driver (system +0x40).
struct AsyncSimulator {
    virtual ~AsyncSimulator() = default;
    virtual void SimulateAsync(float simTime, const replay::AsyncSimSpec* spec) = 0;  // slot 2
    virtual void EnableAsyncSimulation(bool enable) = 0;                              // slot 6
    // NOTE: slots 7..9 named from their use by the obstacle destroy API.
    // Slot 7: true while an asynchronous step is running (objects must not be destroyed).
    virtual bool IsSimulating() const { return false; }
    // Slot 8: takes the handle and destroys its object once the running step has finished.
    virtual void DeferDestroy(refs::TrackedHandle* handle) { delete handle; }
    // Slot 9: drops a creation still queued for the next step.
    virtual void CancelPendingCreation(refs::RefBlock* block) { (void)block; }
};
// SPU job modules (system +0x44).
struct SpuModules {
    virtual ~SpuModules() = default;
    virtual void EnableModule(uint32_t module, bool enable) = 0;  // slot 4
};

// NOTE: view of the NavPower system object's subsystem pointers (+0x08, +0x38, +0x40, +0x44).
struct SystemView {
    SystemParts* parts_8 = nullptr;
    AsyncSimulator* asyncSim_40 = nullptr;
    SpuModules* spu_44 = nullptr;
    ProbeSettings* probes_38 = nullptr;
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
obstacles::Obstacle* CreateObstacle(const small3::SharedRef& space, const replay::Vec3* pos,
                                    const replay::Rotation* rot, const replay::Slot14Value* boxExtents,
                                    const obstacles::ObstacleSettings* settings);
void EnableBatchProbeProcessing(bool enable);
void EnableDistributedSteeringUpdates(bool enable);
void ForceSnapToNavgraphForCreateAndTeleport(bool enable);
void NavigatorEnableConstraintSolver(bool enable);

// Link data of a custom link (copied from the link, +0x20), or the defaults when the
// handle's link is gone.
struct LinkObject {
    uint8_t pad_0[0x20];
    replay::LinkData data_20;
};
replay::LinkData* GetLinkData(replay::LinkData* out, LinkObject* const* const* linkHandle);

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
extern bool g_simulating;  // NOTE: system +0x2C -> +0x10

// ---- repulsors ------------------------------------------------------------------------
struct Repulsor {
    virtual ~Repulsor() = default;
    Space* space_8 = nullptr;
    sap::Axes* broadphase_C = nullptr;  // broadphase the repulsor's box lives in
    Vec3 pos_10{};                      // space local
    Vec3 vel_1C{};
    float radius_28 = 0;        // RadiusData, validated
    float outerCushion_2C = 0;
    float innerCushion_30 = 0;
    float bulk_34 = 0;
    int32_t type_38 = 0;
    float multiplier_3C = 0;
    uint32_t identityFlags_40 = 0;
    float boxRadius_4C = 0;              // half extent of the broadphase box
    sap::Box* box_54 = nullptr;
    uint32_t replayId_74 = 0;

    // Locked API entry: moves the repulsor to a world position.
    void SetPos(const Vec3& worldPos);

    void SetVel(const Vec3& worldVel);
    void SetBulk(float bulk);
    void SetRadiusData(const replay::RadiusData* data);
    void SetRepulsorType(int32_t type);
    void SetMultiplier(float multiplier);
    void SetIdentityFlags(uint32_t flags);
};
void DestroyRepulsor(Repulsor* repulsor);

// ---- movers ---------------------------------------------------------------------------
// One follower attached to a leader mover (0x18 bytes in the original).
struct FollowerEntry {
    refs::RefBlock* follower_0 = nullptr;  // counted reference to the follower mover
    Vec3 offset_4{};                        // formation offset relative to the leader
    uint32_t field_10 = 0;
    float field_14 = 0;
};
struct FollowerList {
    FollowerEntry* data_0 = nullptr;
    int32_t count_4 = 0;
    int32_t capacity_8 = 0;
    uint32_t category_C = 0;      // allocation category of data_0
    uint32_t speedSettings_10[3] = {};  // NOTE: an r8::SpeedSettings handed to FollowLeader (unused there)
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
