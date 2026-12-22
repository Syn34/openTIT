#include <cstddef>
#include "middleware/navpower/NavMover.h"

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavAreaReplay.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavRound26.h"
#include "middleware/navpower/NavTune.h"
#include "middleware/navpower/NavSweepPrune.h"
#include "middleware/navpower/NavSmall2.h"

#include <algorithm>
#include <cmath>

namespace navpower {
using small::Vec3;

namespace {
// True when the surface point references a live area.
bool point_area_target(const r23::SurfacePoint& point) { return point.area_10 && point.area_10->target_0; }
}  // namespace

MoverCreationSettings g_moverCreation;

// @func 0x006A904C Mover::Mover
Mover::Mover(api::Space* space, const Vec3& pos, const small3::QuatWxyz& rot,
             const replay::MoverTune& tune, uint32_t flockId, uint32_t replayId) {
    space_10 = space;
    createdOffGraph_14 = false;
    tune_18 = tune;
    ConstructAgent(space, &tune_18, replayId);
    behaviours_2F4 = {};
    debugName_310 = nullptr;
    linkRef_318 = nullptr;
    pathRef_31C = nullptr;
    range_36C.Init();

    arrivalPending_38C = false;
    arrivalGoal_390 = small::g_defaultVector;
    arrivalRange_39C.Init();
    arrivalForced_3B8 = false;

    goal_3BC.kind_0 = MoverGoal::kNone;
    goal_3BC.direction_4 = small::g_defaultVector;
    goal_3BC.speed_10 = 0;
    goal_3BC.field_14 = false;
    goal_3BC.range_1C.Init();
    goal_3BC.moveSpec_38 = {};
    goal_3BC.stop_3B.SetSecondOnly();
    goal_3BC.speed_40.Init();

    desiredVel_484 = small::g_defaultVector;
    clientVel_490 = small::g_defaultVector;
    restTime_49C = 0;
    heldObstacle_4A0 = nullptr;
    restPosition_4A4 = {};
    restPositionValid_4B0 = false;
    holdSpace_4B4 = nullptr;
    arrivals_474 = {};
    arrivals_474.category = r23::g_behaviourCategory;
    customLink_410.object_0 = nullptr;
    customLink_410.startArea_1C = nullptr;
    customLink_410.endArea_20 = nullptr;
    followers_4B8 = nullptr;

    // Start on the closest area of the plan layer, unless there is none or it is too far.
    spatial::AreaFilter filter{tune.obstacleMode_48, 0, tune.areaUsageFlags_F8};
    const area::Area* found =
        spatial::FindClosestAreaInLayer(*space_10->PlanLayers(), pos, tune.planLayer_3C, &filter);
    Vec3 start = pos;
    area::Area* area = nullptr;
    if (!found) {
        async::ReportError("Mover created on layer %d before any NavGraphs were loaded for that layer\n",
                           tune.planLayer_3C);
        createdOffGraph_14 = true;
    } else {
        const Vec3 closest = spatial::ClosestPointOnArea(*found, pos, nullptr);
        const Vec3 d{closest.x - pos.x, closest.y - pos.y, closest.z - pos.z};
        const float limit = g_moverCreation.maxCreateDistance;
        if (d.x * d.x + d.y * d.y + d.z * d.z >= limit * limit) {
            async::ReportError("Mover created too far from the NavGraph in layer %d (further than %.1f)\n",
                               tune.planLayer_3C, double(limit));
            createdOffGraph_14 = true;
        } else {
            start = closest;
            area = const_cast<area::Area*>(found);
        }
    }

    self_194 = this;
    agent_138.point_10.Set(start, area);
    agent_138.targets_64->SetFirst(start, reinterpret_cast<r23::WeakTarget*>(area));
    agent_138.flockId_68 = flockId;
    replayIdCopy_2EC = replayId_140;
    tune::ValidateMoverTune(&tune_18);
    activeTune_2F0 = &tune_18;
    owned_314 = nullptr;

    // Route state follows the (validated) tune: path spec, flags and plan layer.
    r23::TargetPair& route = *agent_138.targets_64;
    replay::PathSpec spec{};
    spec.obstacleMode = tune_18.obstacleMode_48;
    spec.obstacleBlockageFlags = tune_18.obstacleBlockageFlags_4C;
    spec.areaUsageFlags = tune_18.areaUsageFlags_F8;
    spec.linkUsageFlags = tune_18.linkUsageFlags_80;
    spec.usePathSharingPenalty = tune_18.pathSharingPenalty_40 > 0.0f;
    spec.pathSharingPenalty = tune_18.pathSharingPenalty_40;
    spec.maxPathSharingPenalty = tune_18.maxPathSharingPenalty_44;
    spec.maxSearchDist = 0;
    route.SetPathSpec(spec);
    const uint8_t flags[3] = {*reinterpret_cast<const uint8_t*>(&activeTune_2F0->pathCreation_84), 1, 0};
    route.SetFlags(flags);
    route.SetLayer(activeTune_2F0->planLayer_3C);

    startPos_320 = lastPos_32C = prevPos_338 = field_344 = small::g_defaultVector;
    field_350 = 3;
    field_354 = field_360 = small::g_defaultVector;
    flags_388 &= ~(0xFull << 60);
    goalPendingInCustomLink_408 = false;
    lastGraphPos_434 = small::g_defaultVector;
    velocity_440 = small::g_defaultVector;
    for (int i = 0; i < 4; ++i) overrideColor_44C[i] = g_moverCreation.defaultColor[i];
    rotation_45C[0] = rot.w;
    rotation_45C[1] = rot.x;
    rotation_45C[2] = rot.y;
    rotation_45C[3] = rot.z;
    goalPendingInPuppet_409 = false;
    field_40C = 0;
    atRest_470 = false;
    trail_46C = nullptr;

    // Start deferring where the mover stands. With the debug start flag set (and the module
    // not overriding it) the behaviour starts at the client's exact position instead.
    const bool exactStart = !small2::IsSystemSub38Active() && small2::GetSystemSub38Byte8() != 0 &&
                            !g_moverCreation.keepClientStart;
    small3::Mat44 transform;
    small3::BuildTransform(transform, rot, exactStart ? pos : start);
    r23::DeferringBehaviorObject* deferring =
        r23::NewDeferringBehavior(transform, area, &agent_138, exactStart);
    behaviours_2F4.mode_0 = r23::BehaviourSlots::kDeferring;
    behaviours_2F4.deferring_10 = deferring;
    behaviours_2F4.active_18 = deferring;

    startPos_320 = lastPos_32C = prevPos_338 = start;
    lastGraphPos_434 = behaviours_2F4.active_18->Position();
    EnableRepulsor(true);
    static_cast<r23::MoverRegistry*>(space_10->Module(kMoverModule))->AddMover(this);
}

namespace {
void DropRef(refs::RefBlock*& block) {
    if (block) refs::DropReference(block);
    block = nullptr;
}
void DropWeakHandle(spaces::Trackable* const*& slot) {
    if (slot) r23::ReleaseWeakProxy(reinterpret_cast<r23::WeakProxy*>(const_cast<spaces::Trackable**>(slot)));
    slot = nullptr;
}
}  // namespace

// @func 0x006AB3C8 Mover::~Mover
// @func 0x006AB3C0 Mover::~Mover  (thunk: entered through the secondary base at +8)
// @func 0x006B0538 Mover::~Mover  (deleting destructor; the complete destructor inlined)
// @func 0x006B0530 Mover::~Mover  (deleting thunk: entered through the secondary base at +8)
// Takes the mover out of the space: repulsor off, behaviour destroyed, followers list,
// trail and helper freed, registry entry and held obstacle dropped, then every counted and
// weak reference released before the agent part is torn down.
// NOTE: the original then runs the DetachingHolder base destructor (handles detach) and
// frees the memory itself; the port's Mover has no such base and is freed by operator delete.
Mover::~Mover() {
    EnableRepulsor(false);
    if (MoverBehaviour* behaviour = behaviours_2F4.active_18) {  // virtual destructor, NavPower heap
        behaviour->~MoverBehaviour();
        r8::Memory().Free(behaviour);
    }
    behaviours_2F4 = {};

    if (api::FollowerList* list = followers_4B8) {
        DropRef(list->ref_20);
        for (int32_t i = list->count_4 - 1; i >= 0; --i) DropRef(list->data_0[i].follower_0);
        list->count_4 = 0;
        if (list->data_0) r8::Memory().Free(list->data_0);
        list->data_0 = nullptr;
        list->capacity_8 = 0;
        r8::Memory().Free(list);
        followers_4B8 = nullptr;
    }
    r8::Memory().Free(trail_46C);
    trail_46C = nullptr;
    if (owned_314) owned_314->Destroy();
    owned_314 = nullptr;

    static_cast<r23::MoverRegistry*>(space_10->Module(kMoverModule))->RemoveMover(this);
    DropHeldObstacle();
    arrivals_474.count = 0;
    if (arrivals_474.data) r8::Memory().Free(arrivals_474.data);
    arrivals_474.data = nullptr;
    arrivals_474.capacity = 0;

    DropWeakHandle(customLink_410.endArea_20);
    DropWeakHandle(customLink_410.startArea_1C);
    DropRef(reinterpret_cast<refs::RefPtr&>(customLink_410.object_0).block);
    DropRef(goal_3BC.target_18.block);
    if (pathRef_31C && pathRef_31C->object_0) {
        // One follower fewer on the path.
        MoverPath::Usage* usage = static_cast<MoverPath*>(pathRef_31C->object_0)->usage_60;
        if (usage && usage->users_4 > 0) --usage->users_4;
    }
    DropRef(pathRef_31C);
    DropRef(linkRef_318);
    if (debugName_310) r8::Memory().Free(debugName_310);
    debugName_310 = nullptr;
    DestroyAgent();
}

void Mover::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x006A3038 MoverEnableRepulsor
void MoverEnableRepulsor(Mover* mover, bool enable) {
    api::NavLock lock;
    replay::LogMoverEnableRepulsor(mover->replayId_140, enable);
    mover->EnableRepulsor(enable);
}

// @func 0x006A3A54 MoverReachedGoal
bool MoverReachedGoal(Mover* mover) {
    api::NavLock lock;
    const bool reached = mover->UpdateRestState();
    replay::LogMoverReachedGoal(mover->replayId_140, reached);
    return reached;
}

// @func 0x006A64E8 Mover::PathDistanceToGoal
float Mover::PathDistanceToGoal() { return agent_138.targets_64->PathLength(); }

// @func 0x006A68E0 Mover::NextCorners
bool Mover::NextCorners(spatial::PodArray<r26::LocalCorner>& out, int32_t maxCorners) {
    const bool jumping = behaviours_2F4.mode_0 == r23::BehaviourSlots::kJumping;
    r23::CornerRequest request{};
    request.maxCorners_0 = maxCorners;
    request.maxDistance_4 = r13::g_maxDefaultJumpSpeed;  // no distance limit
    request.everyAreaBoundary_8 = 0;
    request.includeStart_9 = jumping ? 1 : 0;
    const spatial::PodArray<r26::LocalCorner>* corners = agent_138.targets_64->NextCorners(request);
    if (!corners) {
        out.count = 0;
        return false;
    }
    if (corners != &out) {
        out.Release();
        out.Reserve(corners->count);
        for (int32_t i = 0; i < corners->count; ++i) out.PushBack(corners->data[i]);
    }
    if (jumping) {
        // The start corner is where the mover left the graph on its link.
        out.data[0].kind_10 = 2;
        out.data[0].link_14 =
            linkRef_318 ? reinterpret_cast<const r26::CornerLink*>(linkRef_318->object_0) : nullptr;
    }
    return true;
}

// @func 0x006AF174 Mover::Teleport
// NOTE: with profiling enabled the original also times this call into a profiler slot.
void Mover::Teleport(const small::Vec3& pos, const small3::QuatWxyz& rot, const small::Vec3& velocity,
                     const area::Area* area) {
    velocity_440 = velocity;
    if (behaviours_2F4.mode_0 == kMoverModePuppet) {
        behaviours_2F4.puppet_14->SetPuppetPos(pos);
        // The same four rotation words as the puppet's (x, y, z, w) quaternion.
        behaviours_2F4.puppet_14->SetPuppetRot(small::Vec4{rot.w, rot.x, rot.y, rot.z});
        lastGraphPos_434 = pos;
        return;
    }
    small3::Mat44 transform;
    small3::BuildTransform(transform, rot, pos);
    // Unless snapping is forced the ground probe keeps the teleported height.
    const bool keepHeight = !api::System().parts_8->Movers()->forceSnapToNavgraph_29;
    ResumeAfterLink(transform, area, velocity, false, keepHeight);
}

namespace {
// The route state's path spec for a mover tune.
replay::PathSpec TunePathSpec(const replay::MoverTune& tune) {
    replay::PathSpec spec{};
    spec.obstacleMode = tune.obstacleMode_48;
    spec.obstacleBlockageFlags = tune.obstacleBlockageFlags_4C;
    spec.areaUsageFlags = tune.areaUsageFlags_F8;
    spec.linkUsageFlags = tune.linkUsageFlags_80;
    spec.usePathSharingPenalty = tune.pathSharingPenalty_40 > 0.0f;
    spec.pathSharingPenalty = tune.pathSharingPenalty_40;
    spec.maxPathSharingPenalty = tune.maxPathSharingPenalty_44;
    spec.maxSearchDist = 0;
    return spec;
}
}  // namespace

// @func 0x006AF3D8 Mover::SetTune
void Mover::SetTune(const replay::MoverTune& tune) {
    const uint32_t oldLayer = activeTune_2F0->planLayer_3C;
    const bool hadAutoObstacle = activeTune_2F0->autoCreateObstacle_50;
    tune_18 = tune;
    tune::ValidateMoverTune(&tune_18);
    const replay::MoverTune& t = *activeTune_2F0;

    if (sap::Body* body = agent_138.repulsor_60) {
        body->radius_28 = t.radius_8.radius;
        body->outerCushion_2C = t.radius_8.outerCushion;
        body->innerCushion_30 = t.radius_8.innerCushion;
        body->bulk_34 = t.bulk_14;
        body->type_38 = static_cast<uint32_t>(t.repulsorType_20);
        // NOTE: same flag order as EnableRepulsor.
        body->identityFlags_40 = t.repulsorBlockageFlags_78;
        body->blockageFlags_44 = t.repulsorIdentityFlags_7C;
    }

    // A new plan layer: re-attach on the closest area of that layer (puppets stay put).
    if (t.planLayer_3C != oldLayer && behaviours_2F4.mode_0 != kMoverModePuppet) {
        const Vec3 pos = behaviours_2F4.active_18->Position();
        const spatial::AreaFilter filter{t.obstacleMode_48, t.obstacleBlockageFlags_4C, t.areaUsageFlags_F8};
        const area::Area* area =
            spatial::FindClosestAreaInLayer(*space_10->PlanLayers(), pos, t.planLayer_3C, &filter);
        if (area) {
            small3::Mat44 transform;
            behaviours_2F4.active_18->GetTransform(&transform);
            ResumeAfterLink(transform, area, velocity_440, false, false);
        } else {
            async::ReportError("Mover switched to empty layer %u", t.planLayer_3C);
            agent_138.point_10.Set(pos, nullptr);
            agent_138.targets_64->SetFirst(pos, nullptr);
            createdOffGraph_14 = true;
        }
        agent_138.targets_64->SetLayer(t.planLayer_3C);
    }

    if (!t.autoCreateObstacle_50 && hadAutoObstacle) ReleaseHeldObstacle();

    if (t.probeForGround_A0) {
        if (r23::GroundProbe* probe = agent_138.probe_14C) {
            // NOTE: the original reads the interval from the caller's tune, not the copy.
            reinterpret_cast<small2::TimedRecord*>(probe)->duration_4 = tune.probeInterval_A4;
        } else {
            auto* record = static_cast<small2::TimedRecord*>(r8::Memory().Allocate(0x30, r23::g_behaviourCategory));
            record->Init(agent_138.tune_4->probeInterval_A4, agent_138.tune_4->CollisionUserData());
            agent_138.probe_14C = reinterpret_cast<r23::GroundProbe*>(record);  // NOTE: TimedRecord = GroundProbe
        }
    } else if (r23::GroundProbe* probe = agent_138.probe_14C) {
        probe->ReleaseItem();
        r8::Memory().Free(probe);
        agent_138.probe_14C = nullptr;
    }

    r23::TargetPair& route = *agent_138.targets_64;
    route.SetPathSpec(TunePathSpec(t));
    const auto& options = t.pathCreation_84;
    const uint8_t flags[3] = {options.performInitialNavProbe, options.performAdditionalSmoothing,
                              options.forceFirstPosOntoNavGraph};
    route.SetFlags(flags);
    route.SetLayer(t.planLayer_3C);
}

// @func 0x006A3E3C MoverSetTune
void MoverSetTune(Mover* mover, const replay::MoverTune* tune) {
    api::NavLock lock;
    replay::LogMoverSetTune(mover->replayId_140, tune);
    mover->SetTune(*tune);
}

// @func 0x006A3130 MoverTeleport
void MoverTeleport(Mover* mover, const small::Vec3& pos, const replay::Rotation& rot, const small::Vec3& vel,
                   const spaces::AreaRef* area) {
    api::NavLock lock;
    replay::LogMoverTeleport(mover->replayId_140, &pos, &rot, &vel, reinterpret_cast<const area::AreaHandle*>(area));
    const api::Space& space = *mover->space_10;
    const small::Vec3 localPos = small3::TransformPoint(space.transform_7C, pos);
    // NOTE: the rotation's four words are taken in order as (w, x, y, z), as the original does.
    small3::QuatWxyz q{rot.x, rot.y, rot.z, rot.w};
    small3::QuatNormalize(q);
    const small3::QuatWxyz localRot = small3::QuatMultiply(space.rotation_28, q);
    const small::Vec3 localVel = small3::TransformByRows(space.Rotation(), vel);
    const auto* target = area && area->proxy ? static_cast<const area::Area*>(area->proxy->target) : nullptr;
    mover->Teleport(localPos, localRot, localVel, target);
}

// @func 0x006A33FC MoverCalculateNextNCorners
int32_t MoverCalculateNextNCorners(Mover* mover, int32_t maxNumCorners, r26::WorldCorner* outCorners) {
    api::NavLock lock;
    replay::LogMoverCalculateNextNCorners(mover->replayId_140, maxNumCorners);
    spatial::PodArray<r26::LocalCorner> corners;
    corners.category = r23::g_behaviourCategory;
    int32_t count = 0;
    if (mover->NextCorners(corners, maxNumCorners)) {
        for (; count < corners.count; ++count) r26::CornerToWorld(&outCorners[count], corners.data[count], *mover->space_10);
    }
    corners.Release();
    return count;
}

// @func 0x006A3318 MoverCalculatePathDistanceToGoal
float MoverCalculatePathDistanceToGoal(Mover* mover) {
    api::NavLock lock;
    replay::LogMoverCalculatePathDistanceToGoal(mover->replayId_140);
    return mover->PathDistanceToGoal();
}

namespace {
// The goto request of a GotoPosSpec as arrival settings (orientation turned into the space).
r8::RangeSettings GotoRange(const api::Space& space, const replay::GotoPosSpec& spec) {
    r8::RangeSettings range{};
    range.range_0 = spec.allowedToStopDist;
    range.arriveRadius_4 = spec.desiredStopDist;
    range.enabled_8 = spec.stopAtGoal;
    range.flag_9 = spec.pushThroughCrowdAtGoal;
    range.checkFacing_A = spec.orientAtGoalEnable;
    small::Vec3 dir = small3::TransformByRows(space.Rotation(), spec.orientAtGoalDir);
    const float length = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    const float inv = length >= 1.0842022e-19f ? 1.0f / length : 0.0f;
    range.vector_C = {dir.x * inv, dir.y * inv, dir.z * inv};
    range.flag_18 = 0;
    return range;
}
}  // namespace

// @func 0x006A4EE4 MoverGotoPosAsync
// As MoverGotoPos, but while an asynchronous step runs the goal only arms the arrival watch
// (it is taken up after the step).
void MoverGotoPosAsync(Mover* mover, const small::Vec3* goalPos, const replay::GotoPosSpec* spec, bool forceUpdate) {
    api::NavLock lock;
    replay::LogMoverGotoPosOnArea(mover->replayId_140, goalPos, spec, forceUpdate);
    const api::Space* space = mover->space_10;
    const r8::RangeSettings range = GotoRange(*space, *spec);
    const small::Vec3 goal = small3::TransformPoint(space->transform_7C, *goalPos);
    api::AsyncSimulator* async = api::System().asyncSim_40;
    if (async && async->IsSimulating())
        mover->WatchArrival(goal, range, forceUpdate);
    else
        mover->ApplyGotoPos(goal, range, forceUpdate);
}

// @func 0x006A515C MoverGotoPos
void MoverGotoPos(Mover* mover, const small::Vec3* goalPos, const replay::GotoPosSpec* spec, bool forceUpdate) {
    api::NavLock lock;
    replay::LogMoverGotoPos(mover->replayId_140, goalPos, spec, forceUpdate);
    const api::Space* space = mover->space_10;
    r8::RangeSettings range{};
    range.range_0 = spec->allowedToStopDist;
    range.arriveRadius_4 = spec->desiredStopDist;
    range.enabled_8 = spec->stopAtGoal;
    range.flag_9 = spec->pushThroughCrowdAtGoal;
    range.checkFacing_A = spec->orientAtGoalEnable;
    small::Vec3 dir = small3::TransformByRows(space->Rotation(), spec->orientAtGoalDir);
    const float length = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    const float inv = length >= 1.0842022e-19f ? 1.0f / length : 0.0f;
    range.vector_C = {dir.x * inv, dir.y * inv, dir.z * inv};
    range.flag_18 = 0;
    mover->ApplyGotoPos(small3::TransformPoint(space->transform_7C, *goalPos), range, forceUpdate);
}

// @func 0x006A2C4C CreateMover
// Public API: creates a mover in `space` at the world pose `pos` / `rot` (logged for replay;
// the replay id is taken even when the space is gone, which gives null).
// NOTE: with profiling enabled the original also times this call into a profiler slot.
Mover* CreateMover(const small3::SharedRef& space, const small::Vec3& pos, const replay::Rotation& rot,
                   const replay::MoverTune& tune, uint32_t flockId) {
    api::NavLock lock;
    api::MoverSettings& settings = *api::System().parts_8->Movers();
    const uint32_t replayId = settings.field_14++;
    replay::LogCreateMover(reinterpret_cast<replay::SpaceHandle>(&space), replayId, &pos, &rot, &tune, flockId);
    const auto* spaceObj = spaces::SpaceOf(space);
    if (!spaceObj) return nullptr;
    const small::Vec3 localPos = small3::TransformPoint(spaceObj->transform_7C, pos);
    // NOTE: the rotation's four words are taken in order as (w, x, y, z), as the original does.
    small3::QuatWxyz q{rot.x, rot.y, rot.z, rot.w};
    small3::QuatNormalize(q);
    const small3::QuatWxyz localRot = small3::QuatMultiply(spaceObj->rotation_28, q);
    void* memory = r8::Memory().Allocate(sizeof(Mover), small2::g_defaultTag);
    return new (memory) Mover(const_cast<api::Space*>(spaceObj), localPos, localRot, tune, flockId, replayId);
}

// @func 0x006A2AC8 DestroyMover
void DestroyMover(Mover* mover) {
    api::NavLock lock;
    replay::LogDestroyMover(mover->replayId_140);
    delete mover;
}

// @func 0x006A6E90 QueryMoverMode
void QueryMoverMode(const Mover* mover, int32_t* out) {
    *out = 0;
    if (!mover) return;
    if (mover->behaviours_2F4.mode_0 != kMoverModePuppet) {
        const auto* area = mover->agent_138.point_10.area_10;
        if (!area || !area->target_0) return;
    }
    if (mover->createdOffGraph_14) return;
    constexpr uint64_t kFrozen = 1ull << 62, kTranslationFrozen = 1ull << 61;
    if (mover->flags_388 & (kFrozen | kTranslationFrozen)) return;
    if (mover->behaviours_2F4.active_18) mover->behaviours_2F4.active_18->QueryMode(out);
}

// @func 0x006A6548 Mover::OnRepulsorMove
void Mover::OnRepulsorMove(const Vec3& velocity, float dt) {
    if (behaviours_2F4.mode_0 == kMoverModePuppet) {
        behaviours_2F4.puppet_14->OnRepulsorMove(velocity, dt);
        return;
    }
    r23::SurfacePoint& point = agent_138.point_10;
    if (!point.area_10 || !point.area_10->target_0) return;
    point.Slide(velocity, dt);
    agent_138.targets_64->SetFirst(point.position_4, nullptr);
}

// @func 0x006A87EC Mover::EnableRepulsor
void Mover::EnableRepulsor(bool enable) {
    if (!enable) {
        delete agent_138.repulsor_60;
        agent_138.repulsor_60 = nullptr;
        return;
    }
    if (agent_138.repulsor_60) return;

    const float radius = std::max(small2::GetCurrentContextValue(), agent_138.tune_4->radius_8.radius) * 10.0f;
    const Vec3 position = behaviours_2F4.active_18->Position();
    const replay::MoverTune& tune = *activeTune_2F0;
    void* mem = r8::Memory().Allocate(sizeof(sap::Body), r8::g_quadCategory);
    // NOTE: the original passes tune +0x78 as the identity flags and +0x7C as the blockage
    // flags (the tune's field names may be swapped), like the navigator's repulsor.
    auto* body = ::new (mem) sap::Body(space_10, position, velocity_440,
                                       Vec3{tune.radius_8.radius, tune.radius_8.outerCushion, tune.radius_8.innerCushion},
                                       radius, tune.repulsorBlockageFlags_78, tune.repulsorIdentityFlags_7C,
                                       this);  // NOTE: the original passes the handle base (mover + 8)
    agent_138.repulsor_60 = body;
    body->type_38 = static_cast<uint32_t>(tune.repulsorType_20);
    body->bulk_34 = tune.bulk_14;

    // The body tracks the mover's area through a weak reference.
    if (point_area_target(agent_138.point_10))
        body->area_50 = r23::AcquireWeakProxy(agent_138.point_10.area_10->target_0);

    body->state_60 = [](void* user, uint32_t* out) {
        QueryMoverMode(static_cast<const Mover*>(user), reinterpret_cast<int32_t*>(out));
    };
    body->move_64 = [](void* user, const Vec3& velocity, float dt) {
        static_cast<Mover*>(user)->OnRepulsorMove(velocity, dt);
    };
    body->position_68 = [](Vec3* out, void* user) { *out = MoverGetPos(static_cast<const Mover*>(user)); };
    body->user_6C = this;
}

// @func 0x00687A3C Mover::DestroyAgent
void Mover::DestroyAgent() {
    r23::BehaviourAgent& agent = agent_138;
    if (r23::GroundProbe* probe = agent.probe_14C) {
        probe->ReleaseItem();
        r8::Memory().Free(probe);
    }
    agent.probe_14C = nullptr;
    if (r23::TargetPair* targets = agent.targets_64) {
        targets->~TargetPair();
        r8::Memory().Free(targets);
    }
    agent.targets_64 = nullptr;
    if (leader_2A0) refs::DropReference(leader_2A0);
    leader_2A0 = nullptr;

    r23::SurfacePoint& point = agent.point_10;
    for (r23::SurfacePoint::Array* array : {&point.second_3C, &point.first_2C}) {
        array->count = 0;
        if (array->data) r8::Memory().Free(array->data);
        array->data = nullptr;
        array->capacity = 0;
    }
    if (point.area_10) r23::ReleaseWeakProxy(point.area_10);
    point.area_10 = nullptr;
}

// @func 0x006A7CEC Mover::EnsureOnGraph
bool Mover::EnsureOnGraph() {
    r23::BehaviourAgent& agent = agent_138;
    const r23::WeakProxy* current = agent.point_10.area_10;
    if (!createdOffGraph_14 && current && current->target_0) return true;

    const replay::MoverTune& tune = *activeTune_2F0;
    // Area filter of the tune (obstacle mode and area usage flags; no exclusions).
    spatial::AreaFilter filter{tune.obstacleMode_48, 0, tune.areaUsageFlags_F8};
    const Vec3 pos = behaviours_2F4.active_18->Position();
    const area::Area* area =
        spatial::FindClosestAreaInLayer(*space_10->PlanLayers(), pos, tune.planLayer_3C, &filter);
    if (area) {
        const Vec3 closest = spatial::ClosestPointOnArea(*area, pos, nullptr);
        const Vec3 d{closest.x - pos.x, closest.y - pos.y, closest.z - pos.z};
        const float distance = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (10.0f * small2::GetCurrentContextValue() > distance) {
            area::Area* target = const_cast<area::Area*>(area);
            agent.point_10.Set(closest, target);
            agent.targets_64->SetFirst(closest, reinterpret_cast<r23::WeakTarget*>(target));
            agent.contact_7C.SetArea(area);
            if (r23::GroundProbe* probe = agent.probe_14C)
                probe->Probe(agent.PlanLayer(), area, agent.point_10.position_4, agent.contact_7C.EffectiveUp());
            createdOffGraph_14 = false;
            lastGraphPos_434 = behaviours_2F4.active_18->Position();
            return true;
        }
    }
    if (!createdOffGraph_14)
        async::ReportError("NavGraph in layer %d was removed while a mover was still using it\n",
                           tune.planLayer_3C);
    createdOffGraph_14 = true;
    return false;
}

// @func 0x006A8568 Mover::ApplyOrientInDirectionOfTravel
void Mover::ApplyOrientInDirectionOfTravel() {
    if (!EnsureOnGraph() || agent_138.facing_6C == kFaceDirectionOfTravel) return;
    agent_138.facing_6C = kFaceDirectionOfTravel;
    agent_138.facingPoint_70 = small::g_defaultVector;
    behaviours_2F4.active_18->OrientInDirectionOfTravel();
}

// @func 0x006A84C8 Mover::ApplyOrientStrictlyInDirectionOfTravel
void Mover::ApplyOrientStrictlyInDirectionOfTravel() {
    if (!EnsureOnGraph() || agent_138.facing_6C == kFaceStrictlyDirectionOfTravel) return;
    agent_138.facing_6C = kFaceStrictlyDirectionOfTravel;
    agent_138.facingPoint_70 = small::g_defaultVector;
    behaviours_2F4.active_18->OrientStrictlyInDirectionOfTravel();
}

// @func 0x006A8424 Mover::ApplyOrientTowardsTargetPos
void Mover::ApplyOrientTowardsTargetPos(const Vec3& pos) {
    if (!EnsureOnGraph()) return;
    agent_138.facing_6C = kFaceTargetPos;
    agent_138.facingPoint_70 = pos;
    behaviours_2F4.active_18->OrientTowardsTargetPos(pos);
}

// @func 0x006A8180 Mover::ApplyGetClosestReachablePos
// NOTE: with profiling enabled the original also times this call into a profiler slot.
small::Vec3 Mover::ApplyGetClosestReachablePos(const small::Vec3& pos) {
    EnsureOnGraph();
    if (!createdOffGraph_14) {
        if (const area::Area* current = CurrentArea()) {
            const replay::MoverTune& tune = *activeTune_2F0;
            const spatial::RegionFilter filter{tune.obstacleMode_48, tune.obstacleBlockageFlags_4C,
                                               tune.areaUsageFlags_F8, tune.linkUsageFlags_80};
            if (const area::Area* area = spatial::FindClosestReachableArea(*space_10->PlanLayers(), pos, current, &filter))
                return spatial::ClosestPointOnArea(*area, pos, nullptr);
        }
    }
    return behaviours_2F4.active_18->Position();
}

// @func 0x006A7B0C Mover::ApplyGetClosestReachablePosFrom
// Like ApplyGetClosestReachablePos, but reachability is judged from `start` instead of the
// mover's current area. Without a start area the behaviour's position is returned.
small::Vec3 Mover::ApplyGetClosestReachablePosFrom(const small::Vec3& pos, const area::Area* start) {
    if (start) {
        const replay::MoverTune& tune = *activeTune_2F0;
        const spatial::RegionFilter filter{tune.obstacleMode_48, tune.obstacleBlockageFlags_4C, tune.areaUsageFlags_F8,
                                           tune.linkUsageFlags_80};
        if (const area::Area* area = spatial::FindClosestReachableArea(*space_10->PlanLayers(), pos, start, &filter))
            return spatial::ClosestPointOnArea(*area, pos, nullptr);
    } else {
        async::ReportError("Mover::GetClosestReachablePos called with invalid AreaHandle\n");
    }
    return behaviours_2F4.active_18->Position();
}

// @func 0x006A8380 Mover::ApplyOrientInDirection
void Mover::ApplyOrientInDirection(const Vec3& dir) {
    if (!EnsureOnGraph()) return;
    agent_138.facing_6C = kFaceDirection;
    agent_138.facingPoint_70 = dir;
    behaviours_2F4.active_18->OrientInDirection(dir);
}

// ---- locked public API --------------------------------------------------------------------
// @func 0x006A373C Mover::GetClosestReachablePos
small::Vec3 Mover::GetClosestReachablePos(const small::Vec3& worldPos) {
    api::NavLock lock;
    replay::LogMoverGetClosestReachablePos(replayId_140, &worldPos);
    const small::Vec3 local = ApplyGetClosestReachablePos(small3::TransformPoint(space_10->transform_7C, worldPos));
    return small3::TransformPoint(space_10->toWorld_3C, local);
}

// @func 0x006A35BC Mover::GetClosestReachablePosFrom
small::Vec3 Mover::GetClosestReachablePosFrom(const small::Vec3& worldPos, const spaces::AreaRef* start) {
    api::NavLock lock;
    // NOTE: area::AreaHandle is the replay writer's view of the same {proxy, space} pair.
    replay::LogMoverGetClosestReachablePos(replayId_140, &worldPos, reinterpret_cast<const area::AreaHandle*>(start));
    const area::Area* startArea = start && start->proxy ? static_cast<const area::Area*>(start->proxy->target) : nullptr;
    const small::Vec3 local =
        ApplyGetClosestReachablePosFrom(small3::TransformPoint(space_10->transform_7C, worldPos), startArea);
    return small3::TransformPoint(space_10->toWorld_3C, local);
}

// @func 0x006A41E4 Mover::OrientInDirectionOfTravel
void Mover::OrientInDirectionOfTravel() {
    api::NavLock lock;
    replay::LogMoverOrientInDirectionOfTravel(replayId_140);
    ApplyOrientInDirectionOfTravel();
}

// @func 0x006A411C Mover::OrientStrictlyInDirectionOfTravel
void Mover::OrientStrictlyInDirectionOfTravel() {
    api::NavLock lock;
    replay::LogMoverOrientStrictlyInDirectionOfTravel(replayId_140);
    ApplyOrientStrictlyInDirectionOfTravel();
}

// @func 0x006A4028 Mover::OrientTowardsTargetPos
void Mover::OrientTowardsTargetPos(const Vec3& worldPos) {
    api::NavLock lock;
    replay::LogMoverOrientTowardsTargetPos(replayId_140, &worldPos);
    ApplyOrientTowardsTargetPos(small3::TransformPoint(space_10->transform_7C, worldPos));
}

// @func 0x006A3F34 Mover::OrientInDirection
void Mover::OrientInDirection(const Vec3& worldDir) {
    api::NavLock lock;
    replay::LogMoverOrientInDirection(replayId_140, &worldDir);
    ApplyOrientInDirection(small3::TransformByRows(space_10->Rotation(), worldDir));
}


// The mover's current transform: the contact's orientation placed at its position
// (as SurfaceContact::TransformAt, 0x0068A828, does).
static small3::Mat44 CurrentTransform(const r23::BehaviourAgent& agent) {
    small3::Mat44 m = agent.contact_7C.orientation_90;
    m.m[3][0] = agent.point_10.position_4.x;
    m.m[3][1] = agent.point_10.position_4.y;
    m.m[3][2] = agent.point_10.position_4.z;
    return m;
}

// @func 0x006AA4D0 Mover::ApplyStop
void Mover::ApplyStop(const replay::StopSpec& spec) {
    goal_3BC.DropTarget();
    goal_3BC.stop_3B.a = spec.stopImmediately;
    goal_3BC.stop_3B.b = 1;
    goal_3BC.kind_0 = MoverGoal::kStop;
    arrivalPending_38C = false;

    const int32_t mode = behaviours_2F4.mode_0;
    if (mode == kMoverModeCustomLink) goalPendingInCustomLink_408 = true;
    if (mode == kMoverModePuppet) goalPendingInPuppet_409 = true;
    if (mode == kMoverModeCustomLink || mode == kMoverModePuppet) return;

    replay::StopSpec request = spec;  // the goal's two stop bytes (+0x3F7/+0x3F8)
    request.stopRequested = goal_3BC.stop_3B.b != 0;
    if (EnsureOnGraph()) {
        if (mode == r23::BehaviourSlots::kWalker) {
            behaviours_2F4.walker_4->Stop(request);
        } else if (mode == r23::BehaviourSlots::kMoveInDirection) {
            const small3::Mat44 start = CurrentTransform(agent_138);
            behaviours_2F4.SetMode(r23::BehaviourSlots::kDeferring, start, CurrentArea(), &agent_138);
        }
    }
    StopFollowing();
    flags_388 &= ~(1ull << 60);
}

// @func 0x006A4DEC Mover::Stop
void Mover::Stop(const replay::StopSpec& spec) {
    api::NavLock lock;
    replay::LogMoverStop(replayId_140, &spec);
    ApplyStop(spec);
}


// NOTE: inlined into its callers in the original.
void Mover::ReleasePath() {
    if (!pathRef_31C) return;
    if (auto* path = static_cast<MoverPath*>(pathRef_31C->object_0))
        if (path->usage_60 && path->usage_60->users_4 > 0) --path->usage_60->users_4;
    refs::DropReference(pathRef_31C);
    pathRef_31C = nullptr;
}

// @func 0x006ABF44 Mover::ApplyMoveInDirectionGoal
void Mover::ApplyMoveInDirectionGoal() {
    const MoverGoal& goal = goal_3BC;
    const replay::MoveInDirectionSpec spec = goal.moveSpec_38;
    if (!EnsureOnGraph()) return;
    const int32_t mode = behaviours_2F4.mode_0;
    if (mode == r23::BehaviourSlots::kDeferring || mode == r23::BehaviourSlots::kWalker) {
        small3::Mat44 start;
        behaviours_2F4.active_18->GetTransform(&start);
        behaviours_2F4.SetMode(r23::BehaviourSlots::kMoveInDirection, start, CurrentArea(), &agent_138);
        ReleasePath();
    } else if (mode != r23::BehaviourSlots::kMoveInDirection) {
        return;
    }
    behaviours_2F4.moveInDirection_8->MoveInDirection(goal.direction_4, goal.speed_10, spec);
}


area::Area* Mover::CurrentArea() const {
    const r23::WeakProxy* proxy = agent_138.point_10.area_10;
    return proxy ? reinterpret_cast<area::Area*>(proxy->target_0) : nullptr;  // areas are weak targets
}

// @func 0x006AAFEC Mover::SwitchToDeferring
void Mover::SwitchToDeferring() {
    behaviours_2F4.SetMode(r23::BehaviourSlots::kDeferring, CurrentTransform(agent_138), CurrentArea(), &agent_138);
    ReleasePath();
}

// @func 0x006AB178 Mover::LeaveCustomLink
void Mover::LeaveCustomLink() {
    small3::Mat44 start;
    behaviours_2F4.jumping_C->GetTransform(&start);
    auto* area = static_cast<area::Area*>(const_cast<void*>(agent_138.targets_64->ResolvedFirstArea()));
    behaviours_2F4.SetMode(r23::BehaviourSlots::kDeferring, start, area, &agent_138);
    ReleasePath();
    if (linkRef_318) refs::DropReference(linkRef_318);
    linkRef_318 = nullptr;
}


// NOTE: inlined in the original (lock-free release of the goal reference).
void MoverGoal::DropTarget() {
    if (target_18.block) refs::DropReference(target_18.block);
    target_18.block = nullptr;
}

// @func 0x006AA254 MoverGoal::SetTarget
void MoverGoal::SetTarget(refs::ObjectWithBlock* object, const r8::SpeedSettings& speed) {
    DropTarget();
    kind_0 = kTarget;
    target_18.SetObject(object);
    speed_40 = speed;
}

// @func 0x006AC1A8 Mover::ApplyMoveInDirection
void Mover::ApplyMoveInDirection(const Vec3& dir, float speed, const replay::MoveInDirectionSpec& spec) {
    goal_3BC.DropTarget();
    goal_3BC.kind_0 = MoverGoal::kMoveInDirection;
    goal_3BC.direction_4 = dir;
    goal_3BC.speed_10 = speed;
    goal_3BC.moveSpec_38 = spec;
    arrivalPending_38C = false;

    const int32_t mode = behaviours_2F4.mode_0;
    if (mode == kMoverModeCustomLink) goalPendingInCustomLink_408 = true;
    if (mode == kMoverModePuppet) goalPendingInPuppet_409 = true;
    if (mode == kMoverModeCustomLink || mode == kMoverModePuppet) return;
    ApplyMoveInDirectionGoal();
    StopFollowing();
    flags_388 &= ~(1ull << 60);
}

// @func 0x006A6068 Mover::DeferGoalWhileBusy
bool Mover::DeferGoalWhileBusy() {
    const int32_t mode = behaviours_2F4.mode_0;
    if (mode == r23::BehaviourSlots::kJumping) goalPendingInCustomLink_408 = true;
    if (mode == r23::BehaviourSlots::kPuppet) goalPendingInPuppet_409 = true;
    return mode == r23::BehaviourSlots::kJumping || mode == r23::BehaviourSlots::kPuppet;
}

// @func 0x006A4CD0 Mover::MoveInDirection
void Mover::MoveInDirection(const Vec3& worldDir, float speed, const replay::MoveInDirectionSpec& spec) {
    api::NavLock lock;
    replay::LogMoverMoveInDirection(replayId_140, &worldDir, speed, &spec);
    ApplyMoveInDirection(small3::TransformByRows(space_10->Rotation(), worldDir), speed, spec);
}


static float Distance(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// @func 0x006A7128 Mover::IsGoalReached
bool Mover::IsGoalReached(const Vec3& pathEnd, const Vec3& goal, const r8::RangeSettings& range,
                          float arriveDistance) const {
    const Vec3& pos = agent_138.point_10.position_4;
    if (range.arriveRadius_4 > 0.0f && Distance(goal, pos) <= range.arriveRadius_4) return true;

    constexpr float kFacingTolerance = 0.05f;
    const int32_t mode = behaviours_2F4.mode_0;
    if (mode == r23::BehaviourSlots::kWalker || mode == r23::BehaviourSlots::kJumping) {
        if (Distance(pathEnd, goal) >= arriveDistance) return false;
        if (!range.checkFacing_A) return true;
        return Distance(range.vector_C, field_344) < kFacingTolerance;
    }
    const float limit = std::min(arriveDistance, range.range_0);
    if (limit <= Distance(goal, pos)) return false;
    if (!range.checkFacing_A) return true;
    return Distance(range.vector_C, agent_138.contact_7C.DirectionAtAngle()) < kFacingTolerance;
}


// @func 0x006A7334 Mover::WatchArrival
void Mover::WatchArrival(const Vec3& goal, const r8::RangeSettings& range, bool force) {
    if (!force && IsGoalReached(prevPos_338, goal, range, small2::GetCurrentContextValue() / 10.0f)) return;
    arrivalPending_38C = true;
    arrivalGoal_390 = goal;
    arrivalRange_39C = range;
    arrivalForced_3B8 = force;
}


void MoverGoal::Assign(const MoverGoal& other) {
    if (this == &other) return;
    kind_0 = other.kind_0;
    direction_4 = other.direction_4;
    speed_10 = other.speed_10;
    field_14 = other.field_14;
    if (target_18.block != other.target_18.block) {
        DropTarget();
        target_18.block = other.target_18.block;
        if (target_18.block) target_18.block->refsAndFlags_4 += refs::RefBlock::kCountUnit;
    }
    range_1C = other.range_1C;
    moveSpec_38 = other.moveSpec_38;
    stop_3B = other.stop_3B;
    speed_40 = other.speed_40;
}

// @func 0x006A9FC0 Mover::SaveGoalState
void Mover::SaveGoalState(MoverGoalState* out) const {
    out->goal_0.Assign(goal_3BC);
    out->facing_4C = agent_138.facing_6C;
    out->facingPoint_50 = agent_138.facingPoint_70;
    out->frozen_5C = (flags_388 >> 62) & 1;
    out->translationFrozen_5D = (flags_388 >> 61) & 1;
    out->inPuppetMode_5E = behaviours_2F4.mode_0 == kMoverModePuppet;
}


// @func 0x006ABBE4 Mover::LeaveCustomLinkMovingInDirection
void Mover::LeaveCustomLinkMovingInDirection() {
    small3::Mat44 start;
    behaviours_2F4.jumping_C->GetTransform(&start);
    auto* area = static_cast<area::Area*>(const_cast<void*>(agent_138.targets_64->ResolvedFirstArea()));
    if (!area) {
        const replay::MoverTune& tune = *activeTune_2F0;
        const spatial::AreaFilter filter{tune.obstacleMode_48, 0, tune.areaUsageFlags_F8};
        const Vec3 pos{start.m[3][0], start.m[3][1], start.m[3][2]};
        area = const_cast<area::Area*>(
            spatial::FindClosestAreaInLayer(*space_10->PlanLayers(), pos, tune.planLayer_3C, &filter));
        if (area) {  // NOTE: the original does not check for a missing area here
            const Vec3 snapped = spatial::ClosestPointOnArea(*area, pos, nullptr);
            start.m[3][0] = snapped.x;
            start.m[3][1] = snapped.y;
            start.m[3][2] = snapped.z;
        }
    }
    behaviours_2F4.SetMode(r23::BehaviourSlots::kMoveInDirection, start, area, &agent_138);
    behaviours_2F4.moveInDirection_8->MoveInDirection(goal_3BC.direction_4, goal_3BC.speed_10, goal_3BC.moveSpec_38);
    ReleasePath();
    if (linkRef_318) refs::DropReference(linkRef_318);
    linkRef_318 = nullptr;
}

}  // namespace navpower

namespace navpower::r23 {
// The agent block is embedded in the mover (Mover::agent_138).
}  // namespace navpower::r23
namespace navpower {
Mover& MoverOf(r23::BehaviourAgent& agent) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
    constexpr size_t kAgentOffset = offsetof(Mover, agent_138);
#pragma GCC diagnostic pop
    return *reinterpret_cast<Mover*>(reinterpret_cast<uint8_t*>(&agent) - kAgentOffset);
}
const Mover& MoverOf(const r23::BehaviourAgent& agent) { return MoverOf(const_cast<r23::BehaviourAgent&>(agent)); }
}  // namespace navpower
namespace navpower::r23 {

// NOTE: inlined in the original (agent +0x1B0).
bool BehaviourAgent::ForceClientMotion() const {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
    constexpr size_t kAgentOffset = offsetof(Mover, agent_138);
#pragma GCC diagnostic pop
    return reinterpret_cast<const Mover*>(reinterpret_cast<const uint8_t*>(this) - kAgentOffset)->forceClientMotion_2E8;
}

float BehaviourAgent::FollowSpeedScale() const {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
    constexpr size_t kAgentOffset = offsetof(Mover, agent_138);
#pragma GCC diagnostic pop
    const auto* mover = reinterpret_cast<const Mover*>(reinterpret_cast<const uint8_t*>(this) - kAgentOffset);
    const bool following = mover->leader_2A0 && mover->leader_2A0->object_0;
    return mover->cautionSpeedScale_2C0 * (following ? mover->followWeight_2A4 : 1.0f);
}

float BehaviourAgent::SpeedScale() const {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
    constexpr size_t kAgentOffset = offsetof(Mover, agent_138);
#pragma GCC diagnostic pop
    const auto* mover = reinterpret_cast<const Mover*>(reinterpret_cast<const uint8_t*>(this) - kAgentOffset);
    return mover->speedX_2B8;
}
}  // namespace navpower::r23

namespace navpower {

// @func 0x006872D8 Mover::ConstructAgent
void Mover::ConstructAgent(api::Space* space, const replay::MoverTune* tune, uint32_t replayId) {
    r23::BehaviourAgent& agent = agent_138;
    agent.space_0 = space;
    agent.tune_4 = tune;
    replayId_140 = replayId;
    agentFlag_144 = false;

    // Surface point (the forwarder object at +0x148): no area yet, empty arrays.
    r23::SurfacePoint& point = agent.point_10;
    point.area_10 = nullptr;
    point.normal_14 = {};
    point.edgeArea_20 = nullptr;
    point.field_24 = -1;
    point.edgeMode_28 = 0;
    point.first_2C = {};
    point.second_3C = {};
    point.first_2C.category = point.second_3C.category = r8::g_quadCategory;
    point.owner_4C = nullptr;
    self_194 = nullptr;
    agent_138.repulsor_60 = nullptr;
    agent_138.flockId_68 = 0;
    agent_138.facing_6C = kFaceDirectionOfTravel;
    agent_138.facingPoint_70 = small::g_defaultVector;

    // Surface contact: heading 0, identity area frame and rotation, 0.25 s rotation blends.
    r23::SurfaceContact& contact = agent.contact_7C;
    contact = {};
    contact.space_0 = space;
    contact.settings_4 = reinterpret_cast<const r23::SlopeSettings*>(tune);  // NOTE: the tune starts with its slope settings
    contact.frame_1C = small3::Mat44{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    contact.previousRotation_74 = small3::QuatWxyz{1, 0, 0, 0};
    contact.blendDuration_88 = 0.25f;
    agent.probe_14C = nullptr;

    ResetFollowState();
    field_2B4 = 0;
    speedX_2B8 = 1.0f;
    slowTime_2BC = 1.0f;
    cautionSpeedScale_2C0 = 1.0f;
    cautionDistance_2C4 = 0;
    timer_2C8 = tune::g_moverLimits.initialAgentTimer;
    externalForce_2CC = small::g_defaultVector;
    speed_2D8 = 0;
    field_2DC = small::g_defaultVector;
    forceClientMotion_2E8 = false;
    skidTurnAllowed_2E9 = false;
    replayIdCopy_2EC = 0;

    // Route state on the tune's plan layer: unfiltered, flags {1, 0, 0}.
    replay::PathSpec spec{};
    spec.obstacleBlockageFlags = 0xFFFF;
    spec.areaUsageFlags = 0xFFFFFFFFu;
    spec.linkUsageFlags = 0xFFFFFFFFu;
    const uint8_t flags[3] = {1, 0, 0};
    void* routeMem = r8::Memory().Allocate(sizeof(r23::TargetPair), r13::g_wordArrayCategory);
    agent.targets_64 = new (routeMem) r23::TargetPair(space, tune->planLayer_3C, spec, flags);

    if (tune->probeForGround_A0) {
        auto* probe = static_cast<small2::TimedRecord*>(r8::Memory().Allocate(0x30, r23::g_behaviourCategory));
        probe->Init(tune->probeInterval_A4, tune->CollisionUserData());
        agent.probe_14C = reinterpret_cast<r23::GroundProbe*>(probe);  // NOTE: TimedRecord = GroundProbe
    }
}


}  // namespace navpower

namespace navpower {

namespace {
// Walks to the goto goal `goal` (kind 1) again, `restart`ing the walk when asked, and records
// it as the current goto goal (translation unfrozen).
void ResumeGotoGoal(Mover& mover, const MoverGoal& goal, bool restart) {
    const r8::RangeSettings range = goal.range_1C;
    mover.MoveToGoal(goal.direction_4, range, restart);
    mover.lastPos_32C = goal.direction_4;
    mover.range_36C = range;
    mover.flags_388 = (mover.flags_388 | Mover::kFlagHasGotoGoal) & ~Mover::kFlagTranslationFrozen;
}
// Re-issues the stop of `goal` (kind 2): the walker stops, a move-in-direction mover defers
// where it stands; following ends either way.
void ResumeStop(Mover& mover, const MoverGoal& goal) {
    replay::StopSpec request{};
    request.stopImmediately = goal.stop_3B.a;
    request.stopRequested = goal.stop_3B.b;
    if (mover.EnsureOnGraph()) {
        r23::BehaviourSlots& slots = mover.behaviours_2F4;
        if (slots.mode_0 == r23::BehaviourSlots::kWalker)
            slots.walker_4->Stop(request);
        else if (slots.mode_0 == r23::BehaviourSlots::kMoveInDirection)
            slots.SetMode(r23::BehaviourSlots::kDeferring, CurrentTransform(mover.agent_138), mover.CurrentArea(),
                          &mover.agent_138);
    }
    mover.StopFollowing();
}
}  // namespace

// @func 0x006AE2B4 Mover::LeavePuppetMode
void Mover::LeavePuppetMode() {
    const replay::MoverTune& tune = *activeTune_2F0;
    small3::Mat44 transform;
    behaviours_2F4.active_18->GetTransform(&transform);
    const uint32_t blockage = tune.exitPuppetInObstacles_98 ? 0u : tune.obstacleBlockageFlags_4C;
    const spatial::AreaFilter filter{tune.obstacleMode_48, blockage, tune.areaUsageFlags_F8};
    const Vec3 pos{transform.m[3][0], transform.m[3][1], transform.m[3][2]};
    if (const area::Area* area =
            spatial::FindClosestAreaInLayer(*space_10->PlanLayers(), pos, tune.planLayer_3C, &filter)) {
        const Vec3 snapped = spatial::ClosestPointOnArea(*area, pos, nullptr);
        transform.m[3][0] = snapped.x;
        transform.m[3][1] = snapped.y;
        transform.m[3][2] = snapped.z;
        ResumeAfterLink(transform, area, velocity_440, tune.exitPuppetInObstacles_98, false);
        EnsureOnGraph();
    }
    small3::Mat44 resume;
    behaviours_2F4.active_18->GetTransform(&resume);
    behaviours_2F4.SetMode(r23::BehaviourSlots::kDeferring, resume, CurrentArea(), &agent_138);

    if (sap::Body* body = agent_138.repulsor_60) {
        body->bulk_34 = activeTune_2F0->bulk_14;
        r23::WeakProxy* old = body->area_50;
        body->area_50 = point_area_target(agent_138.point_10)
                            ? r23::AcquireWeakProxy(agent_138.point_10.area_10->target_0)
                            : nullptr;
        if (old) r23::ReleaseWeakProxy(old);
    }
}

// @func 0x006AE5F8 Mover::SetPuppetMode
void Mover::SetPuppetMode(bool enable) {
    if (enable) {
        arrivalPending_38C = false;
        if (behaviours_2F4.mode_0 == kMoverModePuppet) return;
        small3::Mat44 transform;
        behaviours_2F4.active_18->GetTransform(&transform);
        // Remember what to go back to; a walk or jump that was being stopped is not resumed.
        field_40C = static_cast<uint32_t>(behaviours_2F4.mode_0);
        if ((behaviours_2F4.mode_0 == r23::BehaviourSlots::kWalker ||
             behaviours_2F4.mode_0 == r23::BehaviourSlots::kJumping) &&
            goal_3BC.kind_0 == MoverGoal::kStop)
            field_40C = 0;
        createdOffGraph_14 = false;
        behaviours_2F4.SetMode(r23::BehaviourSlots::kPuppet, transform, nullptr, &agent_138);
        ReleasePath();
        if (sap::Body* body = agent_138.repulsor_60) {
            body->bulk_34 = g_moverCreation.huge;
            if (body->area_50) r23::ReleaseWeakProxy(body->area_50);
            body->area_50 = nullptr;
        }
        flags_388 &= ~kFlagTurningToLink;
        goalPendingInPuppet_409 = false;
        return;
    }

    if (behaviours_2F4.mode_0 != kMoverModePuppet) return;
    LeavePuppetMode();
    if (goalPendingInPuppet_409) {
        // A goal given while in puppet mode.
        switch (goal_3BC.kind_0) {
        case 1:
            ResumeGotoGoal(*this, goal_3BC, true);
            StopFollowing();
            break;
        case MoverGoal::kStop: ResumeStop(*this, goal_3BC); break;
        case MoverGoal::kMoveInDirection:
            ApplyMoveInDirectionGoal();
            StopFollowing();
            break;
        case MoverGoal::kTarget: StartFollowing(goal_3BC); break;
        default: break;
        }
    } else {
        // Carry on with what the mover did before puppet mode.
        switch (field_40C) {
        case r23::BehaviourSlots::kWalker:
        case r23::BehaviourSlots::kJumping:
            if (goal_3BC.kind_0 == MoverGoal::kTarget)
                StartFollowing(goal_3BC);
            else
                ResumeGotoGoal(*this, goal_3BC, true);
            break;
        case r23::BehaviourSlots::kMoveInDirection: ApplyMoveInDirectionGoal(); break;
        default: break;
        }
    }
    goalPendingInPuppet_409 = false;
}

// @func 0x006ADEDC Mover::SetCustomLinkMode
bool Mover::SetCustomLinkMode(bool enable) {
    r23::BehaviourSlots& slots = behaviours_2F4;
    if (!enable) {
        if (slots.mode_0 != r23::BehaviourSlots::kJumping || !slots.jumping_C->IsInCustomLink()) return true;
        if (!goalPendingInCustomLink_408) {
            FinishCustomLink();
        } else {
            switch (goal_3BC.kind_0) {
            case 1: FinishCustomLink(); break;
            case MoverGoal::kStop: LeaveCustomLink(); break;
            case MoverGoal::kMoveInDirection: LeaveCustomLinkMovingInDirection(); break;
            default: break;
            }
        }
        goalPendingInCustomLink_408 = false;
        return true;
    }

    arrivalPending_38C = false;
    if (slots.mode_0 == r23::BehaviourSlots::kJumping && slots.jumping_C->IsInCustomLink()) return true;
    const auto* link = linkRef_318 ? static_cast<const r23::LinkHalf*>(static_cast<const void*>(linkRef_318->object_0))
                                   : nullptr;
    // A walker that has no link to go for restarts its walk to the goto goal first.
    if (slots.mode_0 == r23::BehaviourSlots::kWalker && !link) MoveToGoal(lastPos_32C, range_36C, true);

    float reach = 0.0f;
    float distanceSq = g_moverCreation.huge;
    if (link) {
        reach = link->type_30->approachRange_38;
        const Vec3 entry = small3::ClosestPointOnSegment(link->entry_8, slots.active_18->Position());
        const Vec3 pos = slots.active_18->Position();
        const Vec3 d{entry.x - pos.x, entry.y - pos.y, entry.z - pos.z};
        distanceSq = d.x * d.x + d.y * d.y + d.z * d.z;
    }

    if (slots.mode_0 == r23::BehaviourSlots::kWalker) {
        if (!link || !(reach * reach > distanceSq)) {
            async::ReportError("EnableCustomLinkMode(true) ignored (too far from link)\n");
            return false;
        }
        const auto* holder = reinterpret_cast<r18::LimitedHolder* const*>(&linkRef_318);
        if (r18::IsLimitReached(&holder)) return false;
        StartCustomLinkJump(true);
    } else if (slots.mode_0 != r23::BehaviourSlots::kJumping) {
        async::ReportError("EnableCustomLinkMode(true) ignored (called while not walking)\n");
        return false;
    }
    slots.jumping_C->SetCustomLinkMode(true);
    goalPendingInCustomLink_408 = false;
    return true;
}

// @func 0x006A45B0 MoverEnableCustomLinkMode
bool MoverEnableCustomLinkMode(Mover* mover, bool enable) {
    api::NavLock lock;
    replay::LogMoverEnableCustomLinkMode(mover->replayId_140, enable);
    return mover->SetCustomLinkMode(enable);
}

// @func 0x006A48C4 MoverEnablePuppetMode
void MoverEnablePuppetMode(Mover* mover, bool enable) {
    api::NavLock lock;
    replay::LogMoverEnablePuppetMode(mover->replayId_140, enable);
    mover->SetPuppetMode(enable);
}

// @func 0x006AEC74 Mover::RestoreGoalState
// NOTE: the move-in-direction case resumes goal_3BC (not the saved goal), as the original.
void Mover::RestoreGoalState(const MoverGoalState& state) {
    const MoverGoal& goal = state.goal_0;
    switch (goal.kind_0) {
    case 1: {
        bool restart = goal.field_14;
        if (flags_388 & kFlagHasGotoGoal) {
            const r8::RangeSettings& range = goal.range_1C;
            if (behaviours_2F4.mode_0 == r23::BehaviourSlots::kWalker)
                restart = restart || range.range_0 != range_36C.range_0 ||
                          range.arriveRadius_4 != range_36C.arriveRadius_4 || range.enabled_8 != range_36C.enabled_8 ||
                          range.flag_9 != range_36C.flag_9 || range.checkFacing_A != range_36C.checkFacing_A;
            else
                restart = restart || range.range_0 < range_36C.range_0 || range.arriveRadius_4 < range_36C.arriveRadius_4;
        }
        ResumeGotoGoal(*this, goal, restart);
        StopFollowing();
        break;
    }
    case MoverGoal::kStop: ResumeStop(*this, goal); break;
    case MoverGoal::kMoveInDirection:
        ApplyMoveInDirectionGoal();
        StopFollowing();
        break;
    default: break;
    }

    // Facing: stored first, so only the target-position and direction requests are re-sent.
    agent_138.facing_6C = state.facing_4C;
    agent_138.facingPoint_70 = state.facingPoint_50;
    switch (state.facing_4C) {
    case kFaceDirectionOfTravel: ApplyOrientInDirectionOfTravel(); break;
    case kFaceStrictlyDirectionOfTravel: ApplyOrientStrictlyInDirectionOfTravel(); break;
    case 2: ApplyOrientTowardsTargetPos(state.facingPoint_50); break;
    case 3: ApplyOrientInDirection(state.facingPoint_50); break;
    default: break;
    }

    if (state.frozen_5C) flags_388 |= kFlagFrozen;
    if (state.translationFrozen_5D) flags_388 |= kFlagTranslationFrozen;
    if (state.inPuppetMode_5E) SetPuppetMode(true);
}

// @func 0x006A5924 MoverTeleportToSpace
void MoverTeleportToSpace(Mover* mover, const small3::SharedRef& space, const small::Vec3& pos,
                          const replay::Rotation& rot, const small::Vec3& vel, const spaces::AreaRef* area) {
    api::NavLock lock;
    replay::LogMoverTeleportToSpace(mover->replayId_140, reinterpret_cast<replay::SpaceHandle>(&space), &pos, &rot,
                                    &vel, reinterpret_cast<const area::AreaHandle*>(area));
    auto* target = const_cast<api::Space*>(spaces::SpaceOf(space));
    if (!target) return;

    // Keep what the mover is and does, then rebuild it in place in the new space.
    const replay::MoverTune tune = *mover->activeTune_2F0;
    const uint32_t flockId = mover->agent_138.flockId_68;
    const uint32_t replayId = mover->replayId_140;
    MoverGoalState saved;
    mover->SaveGoalState(&saved);
    mover->~Mover();

    const small::Vec3 localPos = small3::TransformPoint(target->transform_7C, pos);
    // NOTE: the rotation's four words are taken in order as (w, x, y, z), as the original does.
    small3::QuatWxyz q{rot.x, rot.y, rot.z, rot.w};
    small3::QuatNormalize(q);
    const small3::QuatWxyz localRot = small3::QuatMultiply(target->rotation_28, q);
    new (mover) Mover(target, localPos, localRot, tune, flockId, replayId);

    const bool areaLive = area && area->proxy && area->proxy->target;
    if (vel.x != 0.0f || vel.y != 0.0f || vel.z != 0.0f || areaLive) {
        const area::Area* onArea = nullptr;
        if (areaLive) {
            if (area->space != reinterpret_cast<const area::Space*>(target))
                async::ReportError(
                    "TeleportToSpace called with AreaHandle from a different space.  Ignoring area.");
            else
                onArea = static_cast<const area::Area*>(area->proxy->target);
        }
        const small::Vec3 localVel = small3::TransformByRows(target->Rotation(), vel);
        mover->Teleport(localPos, localRot, localVel, onArea);
    }
    mover->RestoreGoalState(saved);
    saved.goal_0.DropTarget();
}

}  // namespace navpower
