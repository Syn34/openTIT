// NavPower public API entry points that run under the system-wide lock.
//
// The original guards every public call with one lightweight mutex owned by the NavPower
// system object (+0x3C); systems created without threading support have no mutex and skip
// locking. NavLock models that guard with the std::mutex installed via small3::SetSystemLock.
// Each entry point logs itself to the replay recorder and then applies the change.
#pragma once

#include <cstdint>
#include <mutex>

#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::replay { struct RadiusData; struct AsyncSimSpec; }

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
struct PlannerSettings {
    bool aggressiveLinkSnapping_38 = false;
    bool multiNavGraphStreamConnections_39 = false;
    float navgraphConnectionDist_28 = 0;
};
struct NavigatorSettings {
    bool constraintSolver_2C = false;
};
struct MoverSettings {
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

void EnableAggressiveLinkSnapping(bool enable);
void EnableMultiNavGraphStreamConnections(bool enable);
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

// True when the two handles name the same object (compared under the system lock).
bool SameHandle(const uint32_t* a, const uint32_t* b);

void SetPlannerSystemParams(const replay::PlannerSystemParams* params);
void SetMoverSystemParams(const replay::MoverSystemParams* params);

// Starts an asynchronous simulation step (the lock only covers the replay log).
void SystemSimulateAsync(float simTime, const replay::AsyncSimSpec* spec);
void EnableAsyncSimulation(bool enable);
void EnableSPUModule(uint32_t module, bool enable);

// ---- spaces ---------------------------------------------------------------------------
struct Space {
    small3::QuatWxyz rotation_28{1, 0, 0, 0};
    uint32_t userData_38 = 0;
    small3::Mat44 transform_7C{};  // world -> space; rows 0-2 rotate, row 3 translates
    small3::Mat34 Rotation() const;
};
struct SpaceRef {     // what a space handle points at
    Space* space;
};
void SpaceSetUserData(SpaceRef* const* handle, uint32_t userData);

// ---- repulsors ------------------------------------------------------------------------
struct Repulsor {
    virtual ~Repulsor() = default;
    Space* space_8 = nullptr;
    Vec3 vel_1C{};
    float radius_28 = 0;        // RadiusData, validated
    float outerCushion_2C = 0;
    float innerCushion_30 = 0;
    float bulk_34 = 0;
    int32_t type_38 = 0;
    float multiplier_3C = 0;
    uint32_t identityFlags_40 = 0;
    uint32_t replayId_74 = 0;

    void SetVel(const Vec3& worldVel);
    void SetBulk(float bulk);
    void SetRadiusData(const replay::RadiusData* data);
    void SetRepulsorType(int32_t type);
    void SetMultiplier(float multiplier);
    void SetIdentityFlags(uint32_t flags);
};
void DestroyRepulsor(Repulsor* repulsor);

// ---- movers ---------------------------------------------------------------------------
struct Mover {
    Space* space_10 = nullptr;
    uint32_t replayId_140 = 0;
    uint32_t flockId_1A0 = 0;
    float speedX_2B8 = 0;
    float slowTime_2BC = 0;
    Vec3 externalForce_2CC{};
    bool forceClientMotion_2E8 = false;
    bool skidTurnAllowed_2E9 = false;
    uint64_t flags_388 = 0;  // bit 61 translation frozen, bit 62 frozen
    float overrideColor_44C[4] = {};
    r8::PuppetMover puppet{};  // NOTE: the same object's puppet-mode state (+0x2F4 / +0x308)
    r13::CustomLinkMover customLink{};  // NOTE: the same object's custom-link state (+0x2F4 / +0x300)

    void SetSpeedX(float speed);
    void SetSlowTime(float slowTime);
    void SetFlockID(uint32_t flockId);
    void SetExternalForce(const Vec3& worldForce);
    void ForceUseOfClientMotion(bool enable);
    void SetClientMotionSkidTurnAllowed(bool allowed);
    void OverrideColor(const float* rgba);
    void Freeze(bool freeze);
    void FreezeTranslation(bool freeze);
    void SetPuppetPos(const Vec3& worldPos);
    void SetPuppetRot(const small3::QuatWxyz& worldRot);
    void SetCustomLinkPos(const Vec3& worldPos);
    void SetCustomLinkRot(const small3::QuatWxyz& worldRot);
    bool IsBlockedByRepulsor();
    void SwapToDefaultJump(const float* initialSpeed);
    // Turns to face the end of the path, or `worldForward` (may be null) when given.
    void TurnToEnd(const Vec3* worldForward);
};

// ---- shared counted handles -------------------------------------------------------------
struct CountedLink {      // heap block shared by handles
    void** target;        // back-pointer slot in the referenced object (cleared on release)
    int32_t refs;
};
void ReleaseLink(CountedLink** handle);

}  // namespace navpower::api
