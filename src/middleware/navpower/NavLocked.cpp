// NavPower locked API entry points. See NavLocked.h.
#include "middleware/navpower/NavLocked.h"

#include <algorithm>
#include <limits>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavTune.h"

namespace navpower::api {

SystemView& System() {
    static SystemView view;
    return view;
}

// ---- global settings ------------------------------------------------------------------
// @func 0x0062CE54 EnableAggressiveLinkSnapping
void EnableAggressiveLinkSnapping(bool enable) {
    NavLock lock;
    replay::LogEnableAggressiveLinkSnapping(enable);
    // NOTE: the original stores true regardless of the argument.
    System().parts_8->planner_4->aggressiveLinkSnapping_38 = true;
}

// @func 0x0062CD88 EnableMultiNavGraphStreamConnections
void EnableMultiNavGraphStreamConnections(bool enable) {
    NavLock lock;
    replay::LogEnableMultiNavGraphStreamConnections(enable);
    System().parts_8->planner_4->multiNavGraphStreamConnections_39 = enable;
}

// @func 0x006686D8 EnableBatchProbeProcessing
void EnableBatchProbeProcessing(bool enable) {
    NavLock lock;
    replay::LogEnableBatchProbeProcessing(enable);
    System().probes_38->batchProbeProcessing_8 = enable;
}

// @func 0x006843F0 EnableDistributedSteeringUpdates
void EnableDistributedSteeringUpdates(bool enable) {
    NavLock lock;
    replay::LogEnableDistributedSteeringUpdates(enable);
    System().parts_8->movers_10->distributedSteeringUpdates_28 = enable;
}

// @func 0x006A5348 ForceSnapToNavgraphForCreateAndTeleport
void ForceSnapToNavgraphForCreateAndTeleport(bool enable) {
    NavLock lock;
    replay::LogMoverForceSnapToNavgraphForCreateAndTeleport(enable);
    System().parts_8->movers_10->forceSnapToNavgraph_29 = enable;
}

// @func 0x006CA3EC NavigatorEnableConstraintSolver
void NavigatorEnableConstraintSolver(bool enable) {
    NavLock lock;
    replay::LogNavigatorEnableConstraintSolver(enable);
    System().parts_8->navigators_C->constraintSolver_2C = enable;
}

// ---- spaces ---------------------------------------------------------------------------
// @func 0x00678C88 SpaceHandle::SetUserData
void SpaceSetUserData(SpaceRef* const* handle, uint32_t userData) {
    NavLock lock;
    replay::LogSpaceSetUserData(reinterpret_cast<replay::SpaceHandle>(handle), userData);
    if (*handle && (*handle)->space) (*handle)->space->userData_38 = userData;
}

small3::Mat34 Space::Rotation() const {
    small3::Mat34 r;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 4; ++col) r.m[row][col] = transform_7C.m[row][col];
    return r;
}

// ---- repulsors ------------------------------------------------------------------------
// @func 0x006CC11C DestroyRepulsor
void DestroyRepulsor(Repulsor* repulsor) {
    NavLock lock;
    if (!repulsor) return;
    replay::LogDestroyRepulsor(repulsor->replayId_74);
    delete repulsor;
}

// @func 0x006CC510 Repulsor::SetVel
void Repulsor::SetVel(const Vec3& worldVel) {
    NavLock lock;
    replay::LogRepulsorSetVel(replayId_74, &worldVel);
    vel_1C = small3::TransformByRows(space_8->Rotation(), worldVel);
}

// @func 0x006CC778 Repulsor::SetBulk
void Repulsor::SetBulk(float bulk) {
    NavLock lock;
    replay::LogRepulsorSetBulk(replayId_74, bulk);
    bulk_34 = bulk;
}

// @func 0x006CC018 Repulsor::SetRadiusData
void Repulsor::SetRadiusData(const replay::RadiusData* data) {
    NavLock lock;
    replay::LogRepulsorSetRadiusData(replayId_74, data);
    replay::RadiusData valid;
    tune::ValidateRadiusData(&valid, data);
    radius_28 = valid.radius;
    outerCushion_2C = valid.outerCushion;
    innerCushion_30 = valid.innerCushion;
}

// @func 0x006CC6AC Repulsor::SetRepulsorType
void Repulsor::SetRepulsorType(int32_t type) {
    NavLock lock;
    replay::LogRepulsorSetRepulsorType(replayId_74, static_cast<uint32_t>(type));
    if (static_cast<uint32_t>(type) > 15) {
        async::ReportError("RepulsorType value of %d outside of valid range from %d to %d\n", type, 0,
                           15);
        type = 15;
    }
    type_38 = type;
}

// @func 0x006CC5FC Repulsor::SetMultiplier
void Repulsor::SetMultiplier(float multiplier) {
    NavLock lock;
    replay::LogRepulsorSetMultiplier(replayId_74, multiplier);
    multiplier_3C = multiplier;
}

// @func 0x006CC44C Repulsor::SetIdentityFlags
void Repulsor::SetIdentityFlags(uint32_t flags) {
    NavLock lock;
    replay::LogRepulsorSetIdentityFlags(replayId_74, flags);
    identityFlags_40 = flags;
}

// ---- movers ---------------------------------------------------------------------------
// @func 0x006A3D8C Mover::SetSpeedX
void Mover::SetSpeedX(float speed) {
    NavLock lock;
    replay::LogMoverSetSpeedX(replayId_140, speed);
    speedX_2B8 = speed;
}

// @func 0x006A3CCC Mover::SetSlowTime
void Mover::SetSlowTime(float slowTime) {
    NavLock lock;
    replay::LogMoverSetSlowTime(replayId_140, slowTime);
    slowTime_2BC = slowTime > 1.0f ? 1.0f : std::max(slowTime, 0.01f);
}

// @func 0x006A3C0C Mover::SetFlockID
void Mover::SetFlockID(uint32_t flockId) {
    NavLock lock;
    replay::LogMoverSetFlockID(replayId_140, flockId);
    flockId_1A0 = flockId;
}

// @func 0x006A3B20 Mover::SetExternalForce
void Mover::SetExternalForce(const Vec3& worldForce) {
    NavLock lock;
    replay::LogMoverSetExternalForce(replayId_140, &worldForce);
    externalForce_2CC = small3::TransformByRows(space_10->Rotation(), worldForce);
}

// @func 0x006A54DC Mover::ForceUseOfClientMotion
void Mover::ForceUseOfClientMotion(bool enable) {
    NavLock lock;
    replay::LogMoverForceUseOfClientMotion(replayId_140, enable);
    forceClientMotion_2E8 = enable;
}

// @func 0x006A5418 Mover::SetClientMotionSkidTurnAllowed
void Mover::SetClientMotionSkidTurnAllowed(bool allowed) {
    NavLock lock;
    replay::LogMoverSetClientMotionSkidTurnAllowed(replayId_140, allowed);
    skidTurnAllowed_2E9 = allowed;
}

// @func 0x006A2838 Mover::OverrideColor
void Mover::OverrideColor(const float* rgba) {
    NavLock lock;
    replay::LogMoverOverrideColor(replayId_140, reinterpret_cast<const replay::Color*>(rgba));
    std::copy(rgba, rgba + 4, overrideColor_44C);
}

// Same bits as small::AgentState::SetFlag62 / SetFlag61 (0x006A6144 / 0x006A6154).
// @func 0x006A4AB4 Mover::Freeze
void Mover::Freeze(bool freeze) {
    NavLock lock;
    replay::LogMoverFreeze(replayId_140, freeze);
    flags_388 = (flags_388 & ~(1ull << 62)) | (uint64_t(freeze) << 62);
}

// @func 0x006A49BC Mover::FreezeTranslation
void Mover::FreezeTranslation(bool freeze) {
    NavLock lock;
    replay::LogMoverFreezeTranslation(replayId_140, freeze);
    flags_388 = (flags_388 & ~(1ull << 61)) | (uint64_t(freeze) << 61);
}

// @func 0x006A47D0 api::Mover::SetPuppetPos
void Mover::SetPuppetPos(const Vec3& worldPos) {
    NavLock lock;
    replay::LogMoverSetPuppetPos(replayId_140, &worldPos);
    puppet.SetPuppetPos(small3::TransformPoint(space_10->transform_7C, worldPos));
}

// @func 0x006A46B8 api::Mover::SetPuppetRot
void Mover::SetPuppetRot(const small3::QuatWxyz& worldRot) {
    NavLock lock;
    replay::LogMoverSetPuppetRot(replayId_140, reinterpret_cast<const replay::Rotation*>(&worldRot));
    small3::QuatWxyz q = worldRot;
    small3::QuatNormalize(q);
    const small3::QuatWxyz local = small3::QuatMultiply(space_10->rotation_28, q);
    puppet.SetPuppetRot(small::Vec4{local.w, local.x, local.y, local.z});  // same memory order
}

// @func 0x006A44BC api::Mover::SetCustomLinkPos
void Mover::SetCustomLinkPos(const Vec3& worldPos) {
    NavLock lock;
    replay::LogMoverSetCustomLinkPos(replayId_140, &worldPos);
    customLink.SetCustomLinkPos(small3::TransformPoint(space_10->transform_7C, worldPos));
}

// @func 0x006A43A4 api::Mover::SetCustomLinkRot
void Mover::SetCustomLinkRot(const small3::QuatWxyz& worldRot) {
    NavLock lock;
    replay::LogMoverSetCustomLinkRot(replayId_140, reinterpret_cast<const replay::Rotation*>(&worldRot));
    small3::QuatWxyz q = worldRot;
    small3::QuatNormalize(q);
    const small3::QuatWxyz local = small3::QuatMultiply(space_10->rotation_28, q);
    customLink.SetCustomLinkRot(small::Vec4{local.w, local.x, local.y, local.z});  // same memory order
}

// @func 0x006A42AC api::Mover::SwapToDefaultJump
void Mover::SwapToDefaultJump(const float* initialSpeed) {
    NavLock lock;
    replay::LogMoverSwapToDefaultJump(replayId_140, initialSpeed);
    customLink.SwapToDefaultJump(initialSpeed);
}

// @func 0x006A38A0 api::Mover::IsBlockedByRepulsor
bool Mover::IsBlockedByRepulsor() {
    NavLock lock;
    // NOTE: the speed-policy query (PolicyMover::IsFast) runs on this same mover object.
    const bool blocked = reinterpret_cast<const small3::PolicyMover*>(this)->IsFast();
    replay::LogMoverIsBlockedByRepulsor(replayId_140, blocked);
    return blocked;
}

// @func 0x0062DEAC GetLinkData
replay::LinkData* GetLinkData(replay::LinkData* out, LinkObject* const* const* linkHandle) {
    NavLock lock;
    const LinkObject* link = *linkHandle ? **linkHandle : nullptr;
    if (link) {
        *out = link->data_20;
        return out;
    }
    const float unit = small2::GetCurrentContextValue();
    out->layerMask = 0xFFFFFFFFu;
    out->type = 0;
    out->bidirectional = true;
    out->linkUsageFlags = 0xFFFFFFFFu;
    out->penaltyMult = 1.0f;
    out->maxSnapDist = unit * 4.0f;
    out->mayUseDist = unit;
    out->mustUseDist = 0.0f;
    out->stopToUseLink = false;
    out->flowTune.maxSimultaneous = 0;
    return out;
}

float g_maxLinkDistance = std::numeric_limits<float>::max();

// @func 0x0060EE50 ValidateLinkData
void ValidateLinkData(replay::LinkData* d) {
    if (d->maxSnapDist < 0.0f) d->maxSnapDist = small2::GetCurrentContextValue() * 4.0f;
    if (d->mayUseDist < 0.0f) d->mayUseDist = small2::GetCurrentContextValue();
    d->penaltyMult = tune::ClampTuneValue(d->penaltyMult, 0.1f, 15.0f, "LinkDat::m_penaltyMult");
    const float maxDist = g_maxLinkDistance;
    d->maxSnapDist = d->maxSnapDist > maxDist ? maxDist : std::max(d->maxSnapDist, 0.0f);
    const float minMayUse = small2::GetCurrentContextValue() * 0.1f;
    d->mustUseDist = d->mustUseDist > maxDist ? maxDist : std::max(d->mustUseDist, 0.0f);
    d->mayUseDist = d->mayUseDist > maxDist ? maxDist : std::max(d->mayUseDist, minMayUse);
    if (static_cast<int32_t>(d->flowTune.maxSimultaneous) < 0) d->flowTune.maxSimultaneous = 0x7FFFFFFF;
}

// @func 0x00637C3C SameHandle
bool SameHandle(const uint32_t* a, const uint32_t* b) {
    NavLock lock;
    return *a == *b;
}

// @func 0x0062CC60 SetPlannerSystemParams
void SetPlannerSystemParams(const replay::PlannerSystemParams* params) {
    NavLock lock;
    replay::LogSetPlannerSystemParams(params);
    const float dist = params->navgraphConnectionDist;
    System().parts_8->planner_4->navgraphConnectionDist_28 = dist;
    // NOTE: the original only range-checks for the warning; the unclamped value is kept.
    tune::ClampTuneValue(dist, 0.0f, small2::GetCurrentContextValue() * 10.0f, "m_navgraphConnectionDist");
}

// @func 0x006A2934 SetMoverSystemParams
// NOTE: with profiling enabled the original also times this call into a profiler slot.
void SetMoverSystemParams(const replay::MoverSystemParams* params) {
    NavLock lock;
    replay::LogSetMoverSystemParams(params);
    System().parts_8->movers_10->maxSnapOnCreationDist_30 = params->maxSnapOnCreationDist;
}

// @func 0x006A2F28 api::Mover::TurnToEnd
void Mover::TurnToEnd(const Vec3* worldForward) {
    NavLock lock;
    replay::LogMoverTurnToEnd(replayId_140, worldForward);
    Vec3 localForward;
    if (worldForward) localForward = small3::TransformByRows(space_10->Rotation(), *worldForward);
    // NOTE: the target listener lives on this same mover object (+0x2F8).
    reinterpret_cast<small3::ListenerOwner*>(this)->NotifyTarget(worldForward ? &localForward : nullptr);
}

// ---- system services ----------------------------------------------------------------------
// @func 0x0067C8B8 SystemSimulateAsync
void SystemSimulateAsync(float simTime, const replay::AsyncSimSpec* spec) {
    {
        NavLock lock;
        replay::LogSystemSimulateAsync(simTime, spec);
    }
    System().asyncSim_40->SimulateAsync(simTime, spec);
}

// @func 0x0067C98C EnableAsyncSimulation
void EnableAsyncSimulation(bool enable) {
    NavLock lock;
    replay::LogEnableAsyncSimulation(enable);
    System().asyncSim_40->EnableAsyncSimulation(enable);
}

// @func 0x0067CA9C EnableSPUModule
void EnableSPUModule(uint32_t module, bool enable) {
    NavLock lock;
    replay::LogEnableSPUModule(module, enable);
    System().spu_44->EnableModule(module, enable);
}

// ---- shared counted handles -------------------------------------------------------------
// @func 0x0062E094 ReleaseLink
void ReleaseLink(CountedLink** handle) {
    NavLock lock;
    CountedLink* link = *handle;
    if (!link) return;
    if (--link->refs == 0) {
        if (link->target) {
            *link->target = nullptr;  // detach the referenced object's back-pointer
            link->target = nullptr;
        }
        r8::Memory().Free(link);
    }
    *handle = nullptr;
}

}  // namespace navpower::api
