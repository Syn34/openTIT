// NavPower locked API entry points. See NavLocked.h.
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavPointLink.h"
#include "middleware/navpower/NavIslands.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSpaces.h"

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
    System().parts_8->Planner()->aggressiveLinkSnapping_38 = true;
}

// @func 0x0062CF1C EnableHighQualityPathing
void EnableHighQualityPathing(bool enable) {
    NavLock lock;
    replay::LogEnableHighQualityPathing(enable);
    PlannerSettings& planner = *System().parts_8->Planner();
    if (planner.lazyEdgeCosts_14 != enable) {
        for (int32_t i = 0; i < planner.spaceTables_4.count; ++i) {
            for (spatial::SpaceGraphs* layer : planner.spaceTables_4.data[i]->layers_8)
                if (layer && layer->graphCount_18 != 0) layer->RescaleEdgeCosts(enable);
        }
    }
    planner.lazyEdgeCosts_14 = enable;
}

// @func 0x0062E3B0 LinkSetLayerMask
void LinkSetLayerMask(r23::LinkType* link, uint32_t layerMask) {
    NavLock lock;
    replay::LogLinkSetLayerMask(link->replayId_5C, layerMask);
    link->SetLayers(layerMask);
}

// @func 0x0062E4AC LinkEnable
void LinkEnable(r23::LinkType* link, bool enable) {
    NavLock lock;
    replay::LogLinkEnable(link->replayId_5C, enable);
    link->Enable(enable);
}

// @func 0x0062E2B4 LinkSetData
void LinkSetData(r23::LinkType* link, const replay::LinkData& data) {
    NavLock lock;
    replay::LogLinkSetLinkData(link->replayId_5C, &data);
    link->SetLinkData(data);
}

// NOTE: no lock is taken here in the original (the caller holds it).
// @func 0x00629F20 DestroyLink
void DestroyLink(r23::LinkType* link) {
    if (!link) return;
    replay::LogDestroyLink(link->replayId_5C);
    islands::DestroyLinkType(*const_cast<area::PlanLayerTable*>(link->planner_8), link);
}

// @func 0x0062DB80 GetLinkEdges
bool GetLinkEdges(const refs::RefPtr& link, small::Vec3 entryEdge[2], small::Vec3 exitEdge[2]) {
    NavLock lock;
    if (!link.block || !link.block->object_0) {
        // NOTE: the original fills in the vector at 0x011AD0C8.
        entryEdge[0] = entryEdge[1] = exitEdge[0] = exitEdge[1] = small::g_defaultVector;
        return false;
    }
    // NOTE: the block's object is the link (same object, separate type models).
    const auto* type = static_cast<const r23::LinkType*>(link.block->object_0);
    small::Vec3 entry[2], exit[2];
    type->EntryEdge(entry);
    type->ExitEdge(exit);
    const small3::Mat44& toWorld = type->planner_8->space_4->toWorld_3C;
    for (int i = 0; i < 2; ++i) {
        entryEdge[i] = small3::TransformPoint(toWorld, entry[i]);
        exitEdge[i] = small3::TransformPoint(toWorld, exit[i]);
    }
    return true;
}

// @func 0x0062CD88 EnableMultiNavGraphStreamConnections
void EnableMultiNavGraphStreamConnections(bool enable) {
    NavLock lock;
    replay::LogEnableMultiNavGraphStreamConnections(enable);
    System().parts_8->Planner()->multiNavGraphStreamConnections_39 = enable;
}

// @func 0x006687A0 SupplyProbeResults
void SupplyProbeResults(const replay::ProbeRequest* results, int32_t count) {
    NavLock lock;
    replay::LogSupplyProbeResults(results, count);
    r18::PooledList* list = r23::g_trackedItems.list_10;
    r18::PooledList::Node* sentinel = list->sentinel_8;
    for (int32_t i = 0; i < count; ++i) {
        r18::PooledList::Node* node = sentinel->prev_4;  // oldest outstanding item
        if (node == sentinel) break;
        auto* item = reinterpret_cast<r23::TrackedItem*>(node->value_0);
        const replay::ProbeRequest& result = results[i];
        if (static_cast<int32_t>(item->id_40) != result.requestId) continue;
        const auto* space = item->ref_0.block ? static_cast<const Space*>(item->ref_0.block->object_0)
                                              : nullptr;
        item->done_30 = 1;
        item->hit_31 = result.collided;
        item->hit_34 = space ? small3::TransformPoint(space->transform_7C, result.collidePos) : result.collidePos;
        // Answered: move the node to the front so the next result meets the next item.
        node->prev_4->next_8 = node->next_8;
        node->next_8->prev_4 = node->prev_4;
        node->prev_4 = sentinel;
        node->next_8 = sentinel->next_8;
        sentinel->next_8->prev_4 = node;
        sentinel->next_8 = node;
    }
}

// @func 0x006686D8 EnableBatchProbeProcessing
void EnableBatchProbeProcessing(bool enable) {
    NavLock lock;
    replay::LogEnableBatchProbeProcessing(enable);
    r23::g_trackedItems.batchProcessing_8 = enable;
}

// @func 0x006843F0 EnableDistributedSteeringUpdates
void EnableDistributedSteeringUpdates(bool enable) {
    NavLock lock;
    replay::LogEnableDistributedSteeringUpdates(enable);
    System().parts_8->Movers()->distributedSteeringUpdates_28 = enable;
}

// @func 0x006A5348 ForceSnapToNavgraphForCreateAndTeleport
void ForceSnapToNavgraphForCreateAndTeleport(bool enable) {
    NavLock lock;
    replay::LogMoverForceSnapToNavgraphForCreateAndTeleport(enable);
    System().parts_8->Movers()->forceSnapToNavgraph_29 = enable;
}

// @func 0x006CA3EC NavigatorEnableConstraintSolver
void NavigatorEnableConstraintSolver(bool enable) {
    NavLock lock;
    replay::LogNavigatorEnableConstraintSolver(enable);
    System().parts_8->Navigators()->constraintSolver_2C = enable;
}

// ---- spaces ---------------------------------------------------------------------------
// @func 0x00678C88 SpaceHandle::SetUserData
void SpaceSetUserData(SpaceRef* const* handle, uint32_t userData) {
    NavLock lock;
    replay::LogSpaceSetUserData(reinterpret_cast<replay::SpaceHandle>(handle), userData);
    if (*handle && (*handle)->space) (*handle)->space->userData_38 = userData;
}


// @func 0x00679008 SpaceSimulate
void SpaceSimulate(SpaceRef* const* handle, float simTime) {
    NavLock lock;
    spaces::System()->state_2C->steppedByClient_10 = true;
    replay::LogSpaceSimulate(reinterpret_cast<replay::SpaceHandle>(handle), simTime);
    Space* space = *handle ? (*handle)->space : nullptr;
    if (!space) return;
    for (int32_t i = 0; i < space->modules_BC.count; ++i)
        if (SpaceModule* m = space->modules_BC.data[i]) m->PreSimulate(simTime);
    for (int32_t i = 0; i < space->modules_BC.count; ++i)
        if (SpaceModule* m = space->modules_BC.data[i]) m->Simulate(simTime);
}

// @func 0x0067BC00 RelocateWorld
void RelocateWorld(const Vec3& offset) {
    NavLock lock;
    replay::LogRelocateWorld(&offset);
    // NOTE: the original reads the default space object from the space state (+0x18).
    const Space* space = spaces::SpaceOf(spaces::DefaultSpaceFor("RelocateWorld"));
    if (space) const_cast<Space*>(space)->Translate(offset);
}

// @func 0x00678D54 SpaceSetPos
void SpaceSetPos(SpaceRef* const* handle, const Vec3& pos) {
    NavLock lock;
    replay::LogSpaceSetPos(reinterpret_cast<replay::SpaceHandle>(handle), &pos);
    Space* space = *handle ? (*handle)->space : nullptr;
    if (!space) return;
    space->position_C = pos;
    space->UpdateTransforms();
}

// ---- repulsors ------------------------------------------------------------------------
// @func 0x006CC1E0 CreateRepulsor
Repulsor* CreateRepulsor(const small3::SharedRef& spaceRef, const Vec3& pos, const Vec3& vel,
                         const replay::RadiusData& radius, int32_t type, float multiplier,
                         uint32_t identityFlags) {
    NavLock lock;
    NavigatorSettings* navigators = System().parts_8->Navigators();
    replay::LogCreateRepulsor(reinterpret_cast<replay::SpaceHandle>(&spaceRef), navigators->field_1C, &pos,
                              &vel, &radius, static_cast<uint32_t>(type), multiplier, identityFlags);
    auto* space = const_cast<Space*>(spaces::SpaceOf(spaceRef));
    if (!space) {
        ++navigators->field_1C;  // keep the replay serials in step with a recorded run
        return nullptr;
    }
    const Vec3 localPos = small3::TransformPoint(space->transform_7C, pos);
    const Vec3 localVel = small3::TransformByRows(space->Rotation(), vel);
    const Vec3 extent{radius.radius, radius.outerCushion, radius.innerCushion};
    const float boxRadius = radius.radius + radius.outerCushion + radius.innerCushion;
    // A repulsor blocks what it is: its blockage flags equal its identity flags.
    auto* repulsor = new Repulsor(space, localPos, localVel, extent, boxRadius, identityFlags, identityFlags, nullptr);
    repulsor->type_38 = static_cast<uint32_t>(type);
    repulsor->bulk_34 = tune::g_limits.maxBulk;
    repulsor->multiplier_3C = multiplier;
    return repulsor;
}

// @func 0x006CC11C DestroyRepulsor
void DestroyRepulsor(Repulsor* repulsor) {
    NavLock lock;
    if (!repulsor) return;
    replay::LogDestroyRepulsor(repulsor->id_74);
    delete repulsor;
}

// @func 0x006CC510 Repulsor::SetVel
void Repulsor::SetVel(const Vec3& worldVel) {
    NavLock lock;
    replay::LogRepulsorSetVel(id_74, &worldVel);
    velocity_1C = small3::TransformByRows(space_8->Rotation(), worldVel);
}

// @func 0x006CD060 Repulsor::SetPos
void Repulsor::SetPos(const Vec3& worldPos) {
    NavLock lock;
    replay::LogRepulsorSetPos(id_74, &worldPos);
    position_10 = small3::TransformPoint(space_8->transform_7C, worldPos);
    const Vec3& p = position_10;
    const float r = radius_4C;
    const float bounds[6] = {p.x - r, p.y - r, p.z - r, p.x + r, p.y + r, p.z + r};
    sap::UpdateBox(*axes_C, box_54->ends, bounds);
}

// @func 0x006CC778 Repulsor::SetBulk
void Repulsor::SetBulk(float bulk) {
    NavLock lock;
    replay::LogRepulsorSetBulk(id_74, bulk);
    bulk_34 = bulk;
}

// @func 0x006CC018 Repulsor::SetRadiusData
void Repulsor::SetRadiusData(const replay::RadiusData* data) {
    NavLock lock;
    replay::LogRepulsorSetRadiusData(id_74, data);
    replay::RadiusData valid;
    tune::ValidateRadiusData(&valid, data);
    radius_28 = valid.radius;
    outerCushion_2C = valid.outerCushion;
    innerCushion_30 = valid.innerCushion;
}

// @func 0x006CC6AC Repulsor::SetRepulsorType
void Repulsor::SetRepulsorType(int32_t type) {
    NavLock lock;
    replay::LogRepulsorSetRepulsorType(id_74, static_cast<uint32_t>(type));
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
    replay::LogRepulsorSetMultiplier(id_74, multiplier);
    multiplier_3C = multiplier;
}

// @func 0x006CC44C Repulsor::SetIdentityFlags
void Repulsor::SetIdentityFlags(uint32_t flags) {
    NavLock lock;
    replay::LogRepulsorSetIdentityFlags(id_74, flags);
    identityFlags_40 = flags;
}

}  // namespace navpower::api

namespace navpower {
using api::NavLock;
using small::Vec3;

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
    agent_138.flockId_68 = flockId;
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

// @func 0x006A2758 Mover::SetDebugName
void Mover::SetDebugName(const char* name) {
    NavLock lock;
    SetName(name);
    replay::LogMoverSetDebugName(replayId_140, name);
}

// @func 0x006A249C Mover::ApplyClientMotion
void Mover::ApplyClientMotion(const Vec3& worldVel, float rotSpeedDegrees) {
    NavLock lock;
    replay::LogMoverApplyClientMotion(replayId_140, &worldVel, rotSpeedDegrees);
    const Vec3 localVel = small3::TransformByRows(space_10->Rotation(), worldVel);
    if (!activeTune_2F0->clientMotion_FC) return;
    behaviours_2F4.active_18->OnClientMotion(localVel);
    agent_138.contact_7C.SetTargetTurnRate(rotSpeedDegrees * 0.017453292f);
    clientVel_490 = localVel;
}

// @func 0x006A2600 Mover::GetDesiredMotion
void Mover::GetDesiredMotion(replay::DesiredMotion* out) {
    NavLock lock;
    const Vec3 localVel = behaviours_2F4.active_18->DesiredVelocity();
    out->desiredVel = small3::TransformByRows(space_10->ToWorldRotation(), localVel);
    out->desiredRotSpeed = agent_138.contact_7C.scale_10 * 57.29578f;
    desiredVel_484 = localVel;
    replay::LogMoverGetDesiredMotion(replayId_140, out);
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

// @func 0x006A47D0 Mover::SetPuppetPos
void Mover::SetPuppetPos(const Vec3& worldPos) {
    NavLock lock;
    replay::LogMoverSetPuppetPos(replayId_140, &worldPos);
    ApplyPuppetPos(small3::TransformPoint(space_10->transform_7C, worldPos));
}

// @func 0x006A46B8 Mover::SetPuppetRot
void Mover::SetPuppetRot(const small3::QuatWxyz& worldRot) {
    NavLock lock;
    replay::LogMoverSetPuppetRot(replayId_140, reinterpret_cast<const replay::Rotation*>(&worldRot));
    small3::QuatWxyz q = worldRot;
    small3::QuatNormalize(q);
    const small3::QuatWxyz local = small3::QuatMultiply(space_10->rotation_28, q);
    ApplyPuppetRot(small::Vec4{local.w, local.x, local.y, local.z});  // same memory order
}

// @func 0x006A44BC Mover::SetCustomLinkPos
void Mover::SetCustomLinkPos(const Vec3& worldPos) {
    NavLock lock;
    replay::LogMoverSetCustomLinkPos(replayId_140, &worldPos);
    ApplyCustomLinkPos(small3::TransformPoint(space_10->transform_7C, worldPos));
}

// @func 0x006A43A4 Mover::SetCustomLinkRot
void Mover::SetCustomLinkRot(const small3::QuatWxyz& worldRot) {
    NavLock lock;
    replay::LogMoverSetCustomLinkRot(replayId_140, reinterpret_cast<const replay::Rotation*>(&worldRot));
    small3::QuatWxyz q = worldRot;
    small3::QuatNormalize(q);
    const small3::QuatWxyz local = small3::QuatMultiply(space_10->rotation_28, q);
    ApplyCustomLinkRot(small::Vec4{local.w, local.x, local.y, local.z});  // same memory order
}

// @func 0x006A42AC Mover::SwapToDefaultJump
void Mover::SwapToDefaultJump(const float* initialSpeed) {
    NavLock lock;
    replay::LogMoverSwapToDefaultJump(replayId_140, initialSpeed);
    ApplySwapToDefaultJump(initialSpeed);
}

// @func 0x006A38A0 Mover::IsBlockedByRepulsor
bool Mover::IsBlockedByRepulsor() {
    NavLock lock;
    const bool blocked = IsBlocked();
    replay::LogMoverIsBlockedByRepulsor(replayId_140, blocked);
    return blocked;
}

// @func 0x006A3970 Mover::IsWaitingAtLink
bool Mover::IsWaitingAtLink(r23::LocalLinkSpec* out) {
    NavLock lock;
    const bool waiting = GetCustomLinkInfo(out);
    replay::LogMoverIsWaitingAtLink(replayId_140, waiting);
    return waiting;
}

}  // namespace navpower

namespace navpower::api {

// @func 0x0062DEAC GetLinkData
replay::LinkData* GetLinkData(replay::LinkData* out, const refs::RefPtr& link) {
    NavLock lock;
    if (link.block && link.block->object_0) {
        *out = r23::LoadLinkData(*static_cast<const r23::LinkType*>(link.block->object_0));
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

// @func 0x00630658 ReleaseHandle
// @func 0x00638360 ReleaseHandle
// @func 0x00679B18 ReleaseHandle
void ReleaseHandle(refs::RefPtr* handle) {
    NavLock lock;
    handle->Release();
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
    System().parts_8->Planner()->navgraphConnectionDist_28 = dist;
    // NOTE: the original only range-checks for the warning; the unclamped value is kept.
    tune::ClampTuneValue(dist, 0.0f, small2::GetCurrentContextValue() * 10.0f, "m_navgraphConnectionDist");
}

// @func 0x006A2934 SetMoverSystemParams
// NOTE: with profiling enabled the original also times this call into a profiler slot.
void SetMoverSystemParams(const replay::MoverSystemParams* params) {
    NavLock lock;
    replay::LogSetMoverSystemParams(params);
    System().parts_8->Movers()->maxSnapOnCreationDist_30 = params->maxSnapOnCreationDist;
}

}  // namespace navpower::api

namespace navpower {
using api::NavLock;
using small::Vec3;

// @func 0x006A2F28 Mover::TurnToEnd
void Mover::TurnToEnd(const Vec3* worldForward) {
    NavLock lock;
    replay::LogMoverTurnToEnd(replayId_140, worldForward);
    Vec3 localForward;
    if (worldForward) localForward = small3::TransformByRows(space_10->Rotation(), *worldForward);
    TurnWalkerToEnd(worldForward ? &localForward : nullptr);
}

}  // namespace navpower

namespace navpower::api {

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

// ---- follow-the-leader ------------------------------------------------------------------
namespace navpower {
using api::FollowerEntry;
using api::FollowerList;

}  // namespace navpower
namespace navpower::api {
// @func 0x0069DC28 FollowerList::Find
FollowerEntry* FollowerList::Find(const Mover* follower) const {
    for (FollowerEntry* e = data_0; e != data_0 + count_4; ++e)
        if (e->follower_0 && e->follower_0->object_0 == follower) return e;
    return nullptr;
}
}  // namespace navpower::api
namespace navpower {

// @func 0x006A0900 Mover::RemoveFollower
void Mover::RemoveFollower(const Mover* follower) {
    if (follower == this || !followers_4B8) return;
    FollowerList& list = *followers_4B8;
    FollowerEntry* const end = list.data_0 + list.count_4;
    FollowerEntry* const hit = list.Find(follower);
    if (!hit) return;

    // Shift the remaining entries down; each move re-points the counted reference.
    for (FollowerEntry* e = hit; e + 1 < end; ++e) {
        FollowerEntry& next = e[1];
        if (e->follower_0 != next.follower_0) {
            if (e->follower_0) refs::DropReference(e->follower_0);
            e->follower_0 = next.follower_0;
            if (e->follower_0) e->follower_0->refsAndFlags_4 += refs::RefBlock::kCountUnit;
        }
        e->offset_4 = next.offset_4;
        e->flockState_10 = next.flockState_10;
        e->circulateTimer_14 = next.circulateTimer_14;
    }
    FollowerEntry& last = end[-1];
    if (last.follower_0) {
        refs::DropReference(last.follower_0);
        last.follower_0 = nullptr;
    }
    --list.count_4;
}

// @func 0x006A0C08 Mover::StopFollowing
void Mover::StopFollowing() {
    if (leader_2A0 && leader_2A0->object_0)
        static_cast<Mover*>(leader_2A0->object_0)->RemoveFollower(this);
    ResetFollowState();
}

// @func 0x0069E388 Mover::ResetFollowState
void Mover::ResetFollowState() {
    if (leader_2A0 && leader_2A0->object_0) {
        refs::DropReference(leader_2A0);
        leader_2A0 = nullptr;
    }
    followFrame_288[0] = 0;
    followFrame_288[1] = 0;
    followFrame_288[2] = 1;
    followFrame_288[3] = 0;
    followSlot_298 = -1;
    followWeight_2A4 = 1.0f;
    followOffset_2A8 = Vec3{};
}

}  // namespace navpower
