#include <cstddef>
#include "middleware/navpower/NavMover.h"

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavReplay.h"
#include "middleware/navpower/NavAreaReplay.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavRound26.h"
#include "middleware/navpower/NavTune.h"

#include <algorithm>
#include <cmath>

namespace navpower {
using small::Vec3;

// TODO(0x006AB3C8 Mover::~Mover)
// TODO(0x006B0538 Mover::~Mover)  (deleting destructor)
Mover::~Mover() {}

void Mover::operator delete(void* p) { r8::Memory().Free(p); }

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
        spatial::FindClosestAreaInLayer(*space_10->Graphs()->table_4, pos, tune.planLayer_3C, &filter);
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
    if (!EnsureOnGraph() || facing_1A4 == kFaceDirectionOfTravel) return;
    facing_1A4 = kFaceDirectionOfTravel;
    facingPoint_1A8 = small::g_defaultVector;
    behaviours_2F4.active_18->OrientInDirectionOfTravel();
}

// @func 0x006A84C8 Mover::ApplyOrientStrictlyInDirectionOfTravel
void Mover::ApplyOrientStrictlyInDirectionOfTravel() {
    if (!EnsureOnGraph() || facing_1A4 == kFaceStrictlyDirectionOfTravel) return;
    facing_1A4 = kFaceStrictlyDirectionOfTravel;
    facingPoint_1A8 = small::g_defaultVector;
    behaviours_2F4.active_18->OrientStrictlyInDirectionOfTravel();
}

// @func 0x006A8424 Mover::ApplyOrientTowardsTargetPos
void Mover::ApplyOrientTowardsTargetPos(const Vec3& pos) {
    if (!EnsureOnGraph()) return;
    facing_1A4 = kFaceTargetPos;
    facingPoint_1A8 = pos;
    behaviours_2F4.active_18->OrientTowardsTargetPos();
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
            if (const area::Area* area = spatial::FindClosestReachableArea(*space_10->Graphs()->table_4, pos, current, &filter))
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
        if (const area::Area* area = spatial::FindClosestReachableArea(*space_10->Graphs()->table_4, pos, start, &filter))
            return spatial::ClosestPointOnArea(*area, pos, nullptr);
    } else {
        async::ReportError("Mover::GetClosestReachablePos called with invalid AreaHandle\n");
    }
    return behaviours_2F4.active_18->Position();
}

// @func 0x006A8380 Mover::ApplyOrientInDirection
void Mover::ApplyOrientInDirection(const Vec3& dir) {
    if (!EnsureOnGraph()) return;
    facing_1A4 = kFaceDirection;
    facingPoint_1A8 = dir;
    behaviours_2F4.active_18->OrientInDirection();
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
// (as TransformHolder::TransformAt, 0x0068A828, does for the contact).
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

    const replay::StopSpec request = spec;  // NOTE: the original copies two bytes (+0x3F7/+0x3F8)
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
    out->facing_4C = facing_1A4;
    out->facingPoint_50 = facingPoint_1A8;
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
            spatial::FindClosestAreaInLayer(*space_10->Graphs()->table_4, pos, tune.planLayer_3C, &filter));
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
    point.field_20 = 0;
    point.field_24 = -1;
    point.field_28 = 0;
    point.first_2C = {};
    point.second_3C = {};
    point.first_2C.category = point.second_3C.category = r8::g_quadCategory;
    point.owner_4C = nullptr;
    self_194 = nullptr;
    link_198 = nullptr;
    flockId_1A0 = 0;
    facing_1A4 = kFaceDirectionOfTravel;
    facingPoint_1A8 = small::g_defaultVector;

    // Surface contact: heading 0, identity area frame and rotation, 0.25 s rotation blends.
    r23::SurfaceContact& contact = agent.contact_7C;
    contact = {};
    contact.settings_4 = reinterpret_cast<const r23::SlopeSettings*>(tune);  // NOTE: the tune starts with its slope settings
    contact.frame_1C = small3::Mat44{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    contact.previousRotation_74 = small3::QuatWxyz{1, 0, 0, 0};
    contact.blendDuration_88 = 0.25f;
    agent.probe_14C = nullptr;

    ResetFollowState();
    field_2B4 = 0;
    speedX_2B8 = 1.0f;
    slowTime_2BC = 1.0f;
    field_2C0 = 1.0f;
    field_2C4 = 0;
    timer_2C8 = tune::g_moverLimits.initialAgentTimer;
    externalForce_2CC = small::g_defaultVector;
    speed_2D8 = 0;
    field_2DC = small::g_defaultVector;
    forceClientMotion_2E8 = false;
    skidTurnAllowed_2E9 = false;
    replayIdCopy_2EC = 0;

    // Route state on the tune's plan layer: unfiltered, flags {1, 0, 0}.
    r26::RouteStateSpec spec{};
    spec.words[1] = 0xFFFF;
    spec.words[2] = 0xFFFFFFFFu;
    spec.words[3] = 0xFFFFFFFFu;
    const uint8_t flags[3] = {1, 0, 0};
    void* routeMem = r8::Memory().Allocate(sizeof(r26::RouteState), r13::g_wordArrayCategory);
    auto* route = new (routeMem) r26::RouteState(space, space->Graphs()->table_4, tune->planLayer_3C, spec, flags);
    agent.targets_64 = reinterpret_cast<r23::TargetPair*>(route);  // NOTE: two views of one object

    if (tune->probeForGround_A0) {
        auto* probe = static_cast<small2::TimedRecord*>(r8::Memory().Allocate(0x30, r23::g_behaviourCategory));
        probe->Init(tune->probeInterval_A4, tune->CollisionUserData());
        agent.probe_14C = reinterpret_cast<r23::GroundProbe*>(probe);  // NOTE: TimedRecord = GroundProbe
    }
}

}  // namespace navpower
