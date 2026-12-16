// NavPower mover (bfxMover): the per-step update and the walking / custom-link decisions it
// makes. Split from NavMover.cpp.
#include "middleware/navpower/NavMover.h"

#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavSweepPrune.h"
#include "middleware/navpower/NavTune.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavObstacleCarve.h"
#include "middleware/audio/SndRound16.h"

#include <algorithm>
#include <new>
#include <cmath>
#include <cstdio>
#include <vector>

namespace navpower {
using small::Vec3;

// Debug options of the mover module. NOTE: the original reads them through the system
// object: system->+8->+0x10->+0x20 (byte 2) and system->+8->+4->+0x3C.
bool g_recordMoverArrivals = false;   // keep an arrival history on every mover
std::FILE* g_moverStepLog = nullptr;  // per-step position log

namespace {

constexpr float kDegToRad = 0.017453292f;
constexpr float kTinyLength = 1.0842022e-19f;  // below this a vector counts as zero length

Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Scale(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }
// v / |v|, or zero for a vanishing vector.
Vec3 Normalized(const Vec3& v) {
    const float len = Length(v);
    return len >= kTinyLength ? Scale(v, 1.0f / len) : Vec3{0, 0, 0};
}
Vec3 Row(const small3::Mat44& m, int i) { return {m.m[i][0], m.m[i][1], m.m[i][2]}; }

const area::Area* AreaOf(const r23::WeakProxy* proxy) {
    return proxy ? reinterpret_cast<const area::Area*>(proxy->target_0) : nullptr;  // areas are weak targets
}
const area::Area* PathArea(const spatial::PodArray<const area::Area*>& path, int32_t i) { return path.data[i]; }
r23::WeakTarget* AsWeakTarget(const area::Area* area) {
    return reinterpret_cast<r23::WeakTarget*>(const_cast<area::Area*>(area));
}
// Points a weak slot at `target` (counted; the old proxy is let go).
void SetWeak(r23::WeakProxy*& slot, r23::WeakTarget* target) {
    r23::WeakProxy* next = target ? r23::AcquireWeakProxy(target) : nullptr;
    if (slot) r23::ReleaseWeakProxy(slot);
    slot = next;
}

// Same for a client-handle field that holds a weak proxy in the mover's own copy.
void SetWeakHandle(spaces::Trackable* const*& slot, r23::WeakTarget* target) {
    auto* proxy = reinterpret_cast<r23::WeakProxy*>(const_cast<spaces::Trackable**>(slot));
    SetWeak(proxy, target);
    slot = reinterpret_cast<spaces::Trackable* const*>(proxy);
}

// The custom link half a mover is using (linkRef_318), or null.
const r23::LinkHalf* HeldLink(const refs::RefBlock* ref) {
    return ref ? reinterpret_cast<const r23::LinkHalf*>(ref->object_0) : nullptr;
}

}  // namespace

// @func 0x006A766C Mover::UpdateRestState
bool Mover::UpdateRestState() {
    bool atRest = false;
    if (!createdOffGraph_14) {
        if (arrivalPending_38C) return false;  // an arrival check is still due
        const int32_t mode = behaviours_2F4.mode_0;
        if (mode == r23::BehaviourSlots::kDeferring) {
            atRest = true;
        } else if (mode == r23::BehaviourSlots::kWalker) {
            r23::TargetPair& targets = *agent_138.targets_64;
            atRest = targets.ResolvedFirstArea() == targets.ResolvedSecondArea() &&
                     behaviours_2F4.walker_4->HasStopped();
        }
    }
    if (atRest != atRest_470 && atRest && (g_recordMoverArrivals || (field_2B4 & 2))) {
        ArrivalRecord record;
        record.position_0 = behaviours_2F4.active_18->Position();
        record.start_C = startPos_320;
        record.wasStopping_18 = goal_3BC.kind_0 == MoverGoal::kStop;
        record.age_1C = 0;
        arrivals_474.PushBack(record);
    }
    atRest_470 = atRest;
    return atRest;
}

// @func 0x006A8B50 Mover::LinkApproachState
Mover::LinkApproach Mover::LinkApproachState() {
    if (goal_3BC.kind_0 == MoverGoal::kStop || behaviours_2F4.mode_0 != r23::BehaviourSlots::kWalker)
        return kLinkNone;
    const r23::LinkHalf* link = HeldLink(linkRef_318);
    if (!link) return kLinkNone;
    r23::WalkerBehavior* walker = behaviours_2F4.walker_4;
    if (walker->HasStopped()) {
        const auto* holder = reinterpret_cast<r18::LimitedHolder* const*>(&linkRef_318);
        return r18::IsLimitReached(&holder) ? kLinkFull : kLinkWaiting;
    }
    if (!walker->IsInCustomLink()) return kLinkNone;  // NOTE: walker slot 29 (flag_48)

    // Close enough to the entry segment for the link's jump?
    const Vec3 pos = agent_138.point_10.position_4;
    if (r13::DistancePointToSegment(pos, link->entry_8.p0, link->entry_8.p1) > link->type_30->jumpReach_3C)
        return kLinkNone;
    const area::Area* area = AreaOf(agent_138.point_10.area_10);
    if (!area) return kLinkReady;

    // Direction of the jump: from the mover to where the link comes out, flattened onto the
    // plane of the mover's area (a jump steeply along the normal needs no turning).
    const Vec3 entry = small3::ClosestPointOnSegment(link->entry_8, pos);
    const Vec3 exit = r22::ClosestPointOnTrackedArea(*reinterpret_cast<const r22::AreaTracker*>(link), entry);
    const Vec3 dir = Normalized(Sub(exit, pos));
    const Vec3 normal = spatial::AreaNormal(*area);
    const float along = Dot(dir, normal);
    if (along > 0.94f) return kLinkReady;
    const Vec3 flat = Normalized(Sub(dir, Scale(normal, along)));
    const Vec3 facing = agent_138.contact_7C.DirectionAtAngle();
    float c = Dot(flat, facing);
    c = c > 1.0f ? 1.0f : (c < -1.0f ? -1.0f : c);
    const float angle = snd::r16::ACos(c);
    return activeTune_2F0->turnBeforeJumpAngle_90 * kDegToRad < angle ? kLinkMustTurn : kLinkReady;
}

// @func 0x006AA71C Mover::StartCustomLinkJump
void Mover::StartCustomLinkJump(bool waiting) {
    const r23::LinkHalf* link = HeldLink(linkRef_318);
    // The path areas on both sides of the link.
    int32_t count = 0;
    const spatial::PodArray<const area::Area*>* path = agent_138.targets_64->UpdatedAreaPath(&count);
    const area::Area* landingArea = PathArea(*path, count);
    const area::Area* startArea = PathArea(*path, count - 1);

    small3::Mat44 from;
    behaviours_2F4.walker_4->GetTransform(&from);
    const auto& tracker = *reinterpret_cast<const r22::AreaTracker*>(link);
    const Vec3 entry = r22::ProjectOntoTrackedArea(tracker, Row(from, 3), activeTune_2F0->onlyJumpToEndPoint_95);
    agent_138.contact_7C.scale_10 = 0;  // no turning carried into the jump

    // Landing point on the area after the link, lifted to the ground when it can be measured.
    Vec3 landing = spatial::ClosestPointOnArea(*landingArea, entry, nullptr);
    const Vec3 normal = spatial::AreaNormal(*landingArea);
    bool groundFound = false;
    if (r23::GroundProbe* probe = agent_138.probe_14C) {
        if (!small2::GetSystemSub38Byte8() || small2::IsSystemSub38Active()) {
            float height = 0;
            if (probe->MeasureHeight(agent_138.PlanLayer(), landingArea, landing, normal, &height)) {
                landing = {landing.x + normal.x * height, landing.y + normal.y * height, landing.z + normal.z * height};
                groundFound = true;
            }
        }
    }
    // Land facing along the jump: y = normal x jump, x = y x normal.
    const Vec3 side = Normalized(Cross(normal, Sub(landing, entry)));
    small3::Mat44 to;
    small3::BuildAffine(to, Cross(side, normal), side, normal, landing);

    // Remember the link (in client form: link object, entry, landing and both areas).
    auto* linkObject = reinterpret_cast<refs::ObjectWithBlock*>(const_cast<r23::LinkType*>(link->type_30));
    reinterpret_cast<refs::RefPtr&>(customLink_410.object_0).SetObject(linkObject);
    customLink_410.start_4 = entry;
    customLink_410.end_10 = landing;
    // NOTE: the mover's own copy holds weak area proxies where the client form has handles.
    SetWeakHandle(customLink_410.startArea_1C, AsWeakTarget(startArea));
    SetWeakHandle(customLink_410.endArea_20, AsWeakTarget(landingArea));

    behaviours_2F4.SetMode(r23::BehaviourSlots::kJumping, from, nullptr, &agent_138);
    behaviours_2F4.jumping_C->StartJump(from, to, waiting, linkObject, AsWeakTarget(landingArea), nullptr,
                                        !groundFound);
    goalPendingInCustomLink_408 = false;
}

// @func 0x006AC390 Mover::StartWalking
void Mover::StartWalking(const r8::RangeSettings& rangeIn) {
    const Vec3 pos = behaviours_2F4.active_18->Position();
    const r23::LinkHalf* link = agent_138.targets_64->NextPathLink();

    // What the walk watches for (field_350): 0 the goal point, 1 a link entry, 2 the spot
    // the mover stands on.
    small3::Segment target;
    if (link) {
        field_350 = 1;
        target = link->entry_8;
    } else {
        field_350 = 0;
        target = {startPos_320, startPos_320};
    }
    r8::RangeSettings range = rangeIn;

    // Follow the link's type (as the "path") and hold the link itself.
    ReleasePath();
    if (HeldLink(linkRef_318) != link) {
        if (linkRef_318) refs::DropReference(linkRef_318);
        linkRef_318 = nullptr;
    }
    WalkGoal goal;
    goal.atLinkAlready_2C = rangeIn.flag_18;
    if (link) {
        auto* linkObject = reinterpret_cast<refs::ObjectWithBlock*>(const_cast<r23::LinkHalf*>(link));
        reinterpret_cast<refs::RefPtr&>(linkRef_318).SetObject(linkObject);
        r22::UseCustomLink(reinterpret_cast<refs::RefPtr&>(pathRef_31C),
                           reinterpret_cast<refs::ObjectWithBlock*>(const_cast<r23::LinkType*>(link->type_30)));
        const r23::LinkType& type = *link->type_30;
        range.enabled_8 = type.exactApproach_40;
        range.arriveRadius_4 = 0;
        range.range_0 = type.approachRange_38;
        range.flag_9 = 1;
    }
    goal.from_0 = target.p0;
    goal.to_C = target.p1;

    if (link) {
        range.arriveRadius_4 = 0;
        // Face across the link: towards the partner end's entry, without the part along
        // this end's entry segment.
        const Vec3 along = Sub(link->entry_8.p1, link->entry_8.p0);
        const Vec3 across = Sub(link->partner_24->entry_8.p0, link->entry_8.p0);
        const float len = Length(along);
        Vec3 faceDir;
        if (len < kTinyLength) {
            faceDir = Normalized(across);
        } else {
            const Vec3 unit = Scale(along, 1.0f / len);
            faceDir = Normalized(Sub(across, Scale(unit, Dot(across, unit))));
        }
        const Vec3 offset = Sub(small3::ClosestPointOnSegment(target, pos), pos);
        if (link->type_30->approachRange_38 > Length(offset)) {
            // Already within the approach range: when the entry lies behind and the mover
            // already stands in the link's start area, it walks to where it stands.
            int32_t count = 0;
            const spatial::PodArray<const area::Area*>* path = agent_138.targets_64->UpdatedAreaPath(&count);
            const area::Area* linkArea = PathArea(*path, count - 1);
            if (Dot(offset, faceDir) < 0 && linkArea == AreaOf(agent_138.point_10.area_10)) {
                goal.atLinkAlready_2C = true;
                goal.from_0 = goal.to_C = agent_138.point_10.position_4;
                field_350 = 2;
            }
        }
        goal.face_18 = true;
        goal.faceDir_1C = faceDir;
        goal.faceToleranceDegrees_28 = activeTune_2F0->turnBeforeJumpAngle_90;
    } else if (rangeIn.checkFacing_A) {
        goal.face_18 = true;
        goal.faceDir_1C = rangeIn.vector_C;
        goal.faceToleranceDegrees_28 = rangeIn.enabled_8 ? 5.0f : 45.0f;
    }
    field_354 = goal.from_0;
    field_360 = goal.to_C;
    behaviours_2F4.walker_4->SetWalkGoal(goal, range);
    flags_388 &= ~kFlagTurningToLink;
}

// @func 0x006ACB48 Mover::MoveToGoal
void Mover::MoveToGoal(const Vec3& goal, const r8::RangeSettings& rangeIn, bool force) {
    if (behaviours_2F4.mode_0 == r23::BehaviourSlots::kJumping || !EnsureOnGraph()) return;

    r8::RangeSettings range = rangeIn;
    if (range.range_0 < 0) {
        r8::RangeSettings defaults;
        defaults.Init();
        range.range_0 = defaults.range_0;
    }
    range.arriveRadius_4 = tune::ClampTuneValue(range.arriveRadius_4, 0, r13::g_maxDefaultJumpSpeed, "m_desiredStopDist");
    range.range_0 = tune::ClampTuneValue(range.range_0, activeTune_2F0->radius_8.radius * 0.25f, r13::g_maxDefaultJumpSpeed,
                                   "m_allowedToStopDist");
    if (behaviours_2F4.mode_0 == r23::BehaviourSlots::kMoveInDirection) force = true;
    if (!force && IsGoalReached(prevPos_338, goal, range, small2::GetCurrentContextValue() / 10.0f)) return;

    // The reachable point closest to the goal.
    const replay::MoverTune& tune = *activeTune_2F0;
    const spatial::RegionFilter filter{tune.obstacleMode_48, tune.obstacleBlockageFlags_4C, tune.areaUsageFlags_F8,
                                       tune.linkUsageFlags_80};
    const area::Area* area = CurrentArea();
    if (!area) return;
    const area::Area* goalArea = spatial::FindClosestReachableArea(*space_10->PlanLayers(), goal, area, &filter);
    if (!goalArea) return;
    Vec3 reachable = spatial::ClosestPointOnArea(*goalArea, goal, nullptr);
    if (!force && IsGoalReached(startPos_320, reachable, range, small2::GetCurrentContextValue() * 0.25f)) return;

    if (heldObstacle_4A0) {
        // Let go of the held obstacle and look again (the graph may have changed).
        ReleaseHeldObstacle();
        EnsureOnGraph();
        area = CurrentArea();
        if (!area) return;
        goalArea = spatial::FindClosestReachableArea(*space_10->PlanLayers(), goal, area, &filter);
        if (!goalArea) return;
        reachable = spatial::ClosestPointOnArea(*goalArea, goal, nullptr);
    }
    agent_138.targets_64->SetSecond(goal, AsWeakTarget(goalArea));

    const Vec3 pos = agent_138.point_10.position_4;
    const float unit = small2::GetCurrentContextValue();
    const int32_t mode = behaviours_2F4.mode_0;
    if (mode == r23::BehaviourSlots::kDeferring || mode == r23::BehaviourSlots::kMoveInDirection) {
        // Start the walker from where the current behaviour is, keeping the motion.
        small3::Mat44 start;
        behaviours_2F4.active_18->GetTransform(&start);
        behaviours_2F4.SetMode(r23::BehaviourSlots::kWalker, start, const_cast<area::Area*>(area), &agent_138);
        behaviours_2F4.walker_4->TakeClientMotion(velocity_440, Row(start, 0));
    }
    startPos_320 = reachable;
    const Vec3 d = Sub(pos, reachable);
    range.flag_18 = Dot(d, d) < (unit / 10.0f) * (unit / 10.0f);
    StartWalking(range);
    prevPos_338 = goal;
    field_344 = range.checkFacing_A ? range.vector_C : small::g_defaultVector;
    behaviours_2F4.mode_0 = r23::BehaviourSlots::kWalker;
    flags_388 &= ~kFlagTurningToLink;
}

// @func 0x006A99BC Mover::ResolveObstacles
// Auto-obstacles (tune autoCreateObstacle_50): a mover that has been at rest for the tune's
// delay turns into a box obstacle (queued with the mover module) until it moves again.
// At rest means frozen, or a puppet that stays near the spot where it was last seen, or
// a deferring mover (created on the graph) without a tether or speed.
void Mover::ResolveObstacles(float dt) {
    const replay::MoverTune& tune = *activeTune_2F0;
    if (!tune.autoCreateObstacle_50) return;
    const float delay = std::max(tune.autoObstacleDelay_54, 0.25f);

    // A puppet counts as still while it stays within a fifth of a unit times the delay of
    // the spot recorded when it last moved.
    bool still = false;
    const Vec3 position = behaviours_2F4.active_18->Position();
    if (behaviours_2F4.mode_0 == r23::BehaviourSlots::kPuppet && restPositionValid_4B0) {
        const float tolerance = small2::GetCurrentContextValue() * 0.2f * delay;
        const Vec3 d = Sub(position, restPosition_4A4);
        still = Dot(d, d) < tolerance * tolerance;
        if (!still) restPosition_4A4 = position;
    } else {
        restPositionValid_4B0 = behaviours_2F4.mode_0 == r23::BehaviourSlots::kPuppet;
        restPosition_4A4 = position;
    }

    constexpr uint64_t kFrozen = 1ull << 62, kTranslationFrozen = 1ull << 61;
    bool resting = (flags_388 & (kFrozen | kTranslationFrozen)) != 0;
    // NOTE: the original also asks the deferring behaviour (vtable slot 22, answering true).
    if (!resting && !createdOffGraph_14 && behaviours_2F4.deferring_10)
        resting = tune.tetherDist_BC < tune.radius_8.radius * 0.25f || tune.speed_0 == 0.0f;
    if (!resting && !still) {
        if (heldObstacle_4A0) ReleaseHeldObstacle();
        restTime_49C = 0;
        return;
    }
    restTime_49C += dt;
    const float limit = still ? delay : tune.autoObstacleDelay_54;
    if (limit > restTime_49C || holdSpace_4B4) return;

    // Become an obstacle: a box twice the radius wide and as tall as the plan layer's
    // height (three radii without a layer), at the mover's transform.
    holdSpace_4B4 = space_10;
    Vec3 extents{tune.radius_8.radius * 2.0f, tune.radius_8.radius * 2.0f, tune.radius_8.radius * 3.0f};
    const auto* planner = static_cast<const area::PlanLayerTable*>(space_10->Module(kPlannerModule));
    if (planner && tune.planLayer_3C < 32 && planner->layers_8[tune.planLayer_3C])
        extents.z = planner->layers_8[tune.planLayer_3C]->height_10;
    auto* movers = static_cast<r23::MoverRegistry*>(space_10->Module(kMoverModule));
    small3::Mat44 transform;
    behaviours_2F4.active_18->GetTransform(&transform);
    const small3::QuatWxyz q = r23::QuatFromMatrix(transform);
    const replay::Rotation rotation{q.x, q.y, q.z, q.w};
    // NOTE: the tune word after the obstacle data (pad_70[0]) is the debug name pointer on
    // the PS3; the 32-bit word cannot hold a native pointer, so no name is passed.
    const obstacles::ObstacleSettings settings{tune.obstacle_58, nullptr};
    refs::RefPtr created = movers->obstacleQueue_24.QueueCreate(position, rotation, extents, settings);
    if (heldObstacle_4A0 != created.block) {
        if (heldObstacle_4A0) refs::DropReference(heldObstacle_4A0);
        heldObstacle_4A0 = created.block;
        if (heldObstacle_4A0) heldObstacle_4A0->refsAndFlags_4 += refs::RefBlock::kCountUnit;
    }
    if (created.block) refs::DropReference(created.block);
}
namespace {
// @func 0x00A781F0 FollowerList::Push
// Appends a copy of `entry` (adding a reference to its follower), growing the storage
// (1, then doubling) under the list's allocation category.
void PushFollower(api::FollowerList& list, const api::FollowerEntry& entry) {
    if (list.count_4 == list.capacity_8) {
        const int32_t capacity = list.capacity_8 ? list.capacity_8 * 2 : 1;
        auto* grown = static_cast<api::FollowerEntry*>(
            r8::Memory().Allocate(sizeof(api::FollowerEntry) * static_cast<uint32_t>(capacity), list.category_C));
        for (int32_t i = 0; i < list.count_4; ++i) {
            grown[i] = list.data_0[i];  // the reference moves with the entry
        }
        if (list.data_0) r8::Memory().Free(list.data_0);
        list.data_0 = grown;
        list.capacity_8 = capacity;
    }
    api::FollowerEntry& slot = list.data_0[list.count_4++];
    slot = entry;
    if (slot.follower_0) slot.follower_0->refsAndFlags_4 += refs::RefBlock::kCountUnit;
}

// @func 0x006A0748 FollowerList::Add
// Adds `follower` to a leader's list with an empty slot and returns its entry.
api::FollowerEntry* AppendFollower(api::FollowerList& list, Mover* follower) {
    refs::RefPtr ref{nullptr};
    ref.InitFromObject(reinterpret_cast<refs::ObjectWithBlock*>(follower));  // block at +4
    api::FollowerEntry entry;
    entry.follower_0 = ref.block;
    PushFollower(list, entry);
    ref.Release();
    return &list.data_0[list.count_4 - 1];
}
}  // namespace

namespace {
uint32_t g_followerListCategory = 0;  // NOTE: allocation category 0x011AE8BC (runtime value)
}  // namespace

// @func 0x006A0D64 Mover::AddFollower
// Adds `follower` to this (leader) mover's follower list, creating the list on first use;
// the first follower of an empty list sets its formation.
void Mover::AddFollower(Mover* follower, const replay::FollowMoverSpec& formation) {
    if (follower == this) return;
    if (!followers_4B8) {
        void* memory = r8::Memory().Allocate(sizeof(api::FollowerList), g_followerListCategory);
        auto* list = new (memory) api::FollowerList();
        list->category_C = g_followerListCategory;
        list->formation_10 = {0, small2::GetCurrentContextValue() * 4.0f, 135.0f};
        refs::RefPtr self{nullptr};
        self.InitFromObject(reinterpret_cast<refs::ObjectWithBlock*>(this));  // block at +4
        list->ref_20 = self.block;
        followers_4B8 = list;
    }
    api::FollowerList& list = *followers_4B8;
    for (int32_t i = 0; i < list.count_4; ++i) {
        const refs::RefBlock* ref = list.data_0[i].follower_0;
        if (ref && ref->object_0 && static_cast<const void*>(ref->object_0) == follower) return;
    }
    if (list.count_4 == 0) list.formation_10 = formation;
    AppendFollower(list, follower);
}

// @func 0x006A1A24 Mover::StartFollowing
// Starts following the goal's target mover: keeps a counted reference to it as the leader,
// joins its follower list with the goal's formation and walks to the slot.
void Mover::StartFollowing(const MoverGoal& goal) {
    Mover* leader = goal.target_18.block ? reinterpret_cast<Mover*>(goal.target_18.block->object_0) : nullptr;
    if (!leader) return;
    const replay::FollowMoverSpec formation{goal.speed_40.field_0, goal.speed_40.speed_4, goal.speed_40.angle_8};
    refs::RefPtr ref{leader_2A0};
    ref.SetObject(reinterpret_cast<refs::ObjectWithBlock*>(leader));
    leader_2A0 = ref.block;
    leader->AddFollower(this, formation);
    FollowLeader(leader, false);
    flags_388 &= ~kFlagTranslationFrozen;
}

// @func 0x006A1C20 Mover::ApplyFollowMover
// Makes `leader` the goal (kind kTarget). A goal given during a custom link or in puppet mode
// waits; a walker that was stopping and has come to rest goes back to deferring first.
void Mover::ApplyFollowMover(Mover* leader, const replay::FollowMoverSpec& spec) {
    const bool wasStopping = goal_3BC.kind_0 == MoverGoal::kStop;
    r8::SpeedSettings speed{};
    speed.field_0 = spec.formation;
    speed.speed_4 = spec.followDistance;
    speed.angle_8 = spec.arcSpread;
    goal_3BC.SetTarget(reinterpret_cast<refs::ObjectWithBlock*>(leader), speed);
    if (DeferGoalWhileBusy()) return;
    if (wasStopping && behaviours_2F4.mode_0 == r23::BehaviourSlots::kWalker && behaviours_2F4.walker_4->IsIdle())
        SwitchToDeferring();
    StartFollowing(goal_3BC);
}

// @func 0x006A4BAC Mover::FollowMover
void Mover::FollowMover(Mover* leader, const replay::FollowMoverSpec& spec) {
    api::NavLock lock;
    replay::LogMoverFollowMover(replayId_140, leader ? leader->replayId_140 : 0, &spec);
    ApplyFollowMover(leader, spec);
}

// @func 0x0069DC88 Mover::DrawFollowRank
void Mover::DrawFollowRank(const small3::Mat44& frame, const Vec3& pos) const {
    const Mover* leader = leader_2A0 ? reinterpret_cast<const Mover*>(leader_2A0->object_0) : nullptr;
    if (!leader || !leader->followers_4B8) return;
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    const Vec3 lift = Scale(up, small2::GetCurrentContextValue() * 0.5f);
    const Vec3 at{pos.x + lift.x, pos.y + lift.y, pos.z + lift.z};
    if (leader->followers_4B8->formation_10.formation != 0) return;
    debugdraw::DrawText(frame, at, "rank %c-%d", static_cast<char>('A' + followRing_29C), followSlot_298);
}

// @func 0x006A1034 Mover::FollowLeader
// Follow-the-leader goal update. The follower walks to its slot in the leader's follower
// list (the slot's point; the leader's position when it has no list), restarting the walk
// only when needed (`force` skips the "already there" and "leader at rest" shortcuts).
// The slot point is pulled back to what is reachable along the floor from the leader, and
// the mover keeps track of the leader in prevPos_338 like a goto goal.
// NOTE: the original also takes a SpeedSettings pointer (the leader list's formation_10)
// that it never reads.
void Mover::FollowLeader(Mover* leader, bool force) {
    if (behaviours_2F4.mode_0 == r23::BehaviourSlots::kJumping || !leader) return;
    if (space_10 != leader->space_10) {
        async::ReportError("Follower named \"%s\" cannot follow the leader the leader named \"%s\" who is in different space.\n",
                           debugName_310, leader->debugName_310);
        StopFollowing();
        return;
    }
    if (!EnsureOnGraph()) return;
    if (agent_138.targets_64->NextPathLink() && LinkApproachState() != kLinkNone) {
        StartCustomLinkJump(HeldLink(linkRef_318)->type_30->entryMode_24 == 1);
        return;
    }
    const area::Area* area = CurrentArea();
    if (!area) return;

    const Vec3& leaderVelocity = leader->velocity_440;
    if (!force) {
        if (leader->UpdateRestState()) return;
        if (leader->followers_4B8 && Length(Scale(leaderVelocity, leader->slowTime_2BC)) == 0.0f) return;
    }

    // Our slot next to the leader.
    const Vec3 leaderPos = leader->behaviours_2F4.active_18->Position();
    Vec3 goal = leaderPos;
    if (api::FollowerList* list = leader->followers_4B8) {
        api::FollowerEntry* entry = nullptr;
        for (int32_t i = 0; i < list->count_4 && !entry; ++i) {
            const refs::RefBlock* ref = list->data_0[i].follower_0;
            if (ref && ref->object_0 && static_cast<const void*>(ref->object_0) == this) entry = &list->data_0[i];
        }
        if (!entry) entry = AppendFollower(*list, this);
        if (entry) goal = entry->offset_4;
    }

    // Arrival settings: three radii around the slot; keep moving while the leader slows
    // down unless it is clearly slower than us.
    const float leaderSpeed = Length(leaderVelocity);
    const bool leaderSlowing = followFrame_288[3] > leaderSpeed || leaderSpeed < 0.0009765625f;
    r8::RangeSettings range;
    range.Init();
    range.range_0 = activeTune_2F0->radius_8.radius * 3.0f;
    range.arriveRadius_4 = 0;
    range.enabled_8 = agent_138.tune_4->speed_0 * 0.85f > leaderSpeed ? leaderSlowing : false;
    range.flag_9 = 0;
    range.checkFacing_A = 0;
    range.vector_C = small::g_defaultVector;
    if (!force && IsGoalReached(prevPos_338, goal, range, small2::GetCurrentContextValue() / 10.0f)) return;

    const replay::MoverTune& tune = *activeTune_2F0;
    const spatial::RegionFilter filter{tune.obstacleMode_48, tune.obstacleBlockageFlags_4C, tune.areaUsageFlags_F8,
                                       tune.linkUsageFlags_80};
    const area::PlanLayerTable& graphs = *space_10->PlanLayers();

    // Where the slot is: walk from the leader towards it on the floor when we can reach the
    // leader's area, else the closest area reachable from ours.
    const area::Area* goalArea = nullptr;
    const area::Area* leaderArea = leader->CurrentArea();
    if (leader->behaviours_2F4.mode_0 != r23::BehaviourSlots::kPuppet && leader_2A0 && leader_2A0->object_0 && leaderArea &&
        leaderArea->PlanLayer() == area->PlanLayer() &&
        spatial::IsAreaReachableFromArea(graphs, area, leaderArea, &filter)) {
        const Vec3 from = leader->behaviours_2F4.active_18->Position();
        const Vec3 toSlot = Sub(goal, from);
        const float dist = Length(toSlot);
        edgewalk::PlaneWalk walk{};
        walk.position_0 = from;
        walk.area_C = nullptr;
        walk.done_10 = 0;
        walk.edge_14 = -1;
        walk.travelled_18 = 0;
        const edgewalk::WalkMode mode{0};  // NOTE: a zero-initialised global in the original (0x011AD1D0)
        const spatial::AreaFilter areaFilter{filter.mode_0, filter.exclusion_4, filter.inclusion_8};
        edgewalk::Walk(leaderArea, from, Scale(toSlot, 1.0f / dist), 0, areaFilter, mode, walk, nullptr, dist);
        if (walk.done_10) goal = walk.position_0;
        goalArea = walk.area_C;
    }
    if (!goalArea) goalArea = spatial::FindClosestReachableArea(graphs, goal, area, &filter);
    if (!goalArea) return;

    const int32_t mode = behaviours_2F4.mode_0;
    if (mode == r23::BehaviourSlots::kDeferring || mode == r23::BehaviourSlots::kMoveInDirection) {
        small3::Mat44 start;
        behaviours_2F4.active_18->GetTransform(&start);
        behaviours_2F4.SetMode(r23::BehaviourSlots::kWalker, start, const_cast<area::Area*>(area), &agent_138);
        behaviours_2F4.walker_4->TakeClientMotion(velocity_440, Row(start, 0));
    }

    // A slow leader with us close to it: hold back a moment (followFrame_288[0] counts down).
    const replay::MoverTune leaderTune = *leader->activeTune_2F0;
    const float slowSpeed = leaderTune.speed_0 * 0.25f;
    const Vec3 leaderMotion = Scale(leaderVelocity, leader->slowTime_2BC);
    if (Dot(leaderMotion, leaderMotion) < slowSpeed * slowSpeed) {
        const float keepOff = agent_138.tune_4->radius_8.radius * 2.0f;
        const Vec3 d = Sub(goal, leader->behaviours_2F4.active_18->Position());
        if (Dot(d, d) < keepOff * keepOff) followFrame_288[0] = 1.5f;
    }

    startPos_320 = spatial::ClosestPointOnArea(*goalArea, goal, nullptr);
    agent_138.targets_64->SetSecond(goal, AsWeakTarget(goalArea));
    if (!agent_138.targets_64->HasPath()) {
        SwitchToDeferring();
        return;
    }
    range_36C = range;
    flags_388 |= kFlagHasGotoGoal;
    StartWalking(range);
    behaviours_2F4.mode_0 = r23::BehaviourSlots::kWalker;
    prevPos_338 = goal;
}
// @func 0x006AD034 Mover::ApplyGotoPos
// NOTE: with profiling enabled the original also times this call into a profiler slot.
void Mover::ApplyGotoPos(const Vec3& goalIn, const r8::RangeSettings& rangeIn, bool force) {
    const Vec3 goal = tune::ClampTuneVector(goalIn, -1.8446742e19f, 1.8446742e19f, "Mover::GotoPos goalPos");
    if (goal_3BC.kind_0 == MoverGoal::kStop) force = true;
    goal_3BC.DropTarget();
    goal_3BC.field_14 = force;
    goal_3BC.direction_4 = goal;
    goal_3BC.range_1C = rangeIn;
    arrivalPending_38C = false;
    goal_3BC.kind_0 = 1;  // go to a position

    const int32_t mode = behaviours_2F4.mode_0;
    if (mode == r23::BehaviourSlots::kJumping) goalPendingInCustomLink_408 = true;
    if (mode == r23::BehaviourSlots::kPuppet) goalPendingInPuppet_409 = true;
    if (mode == r23::BehaviourSlots::kJumping || mode == r23::BehaviourSlots::kPuppet) return;

    const r8::RangeSettings range = goal_3BC.range_1C;
    bool restart = goal_3BC.field_14;
    if (!restart && mode < r23::BehaviourSlots::kJumping) {
        if (mode == r23::BehaviourSlots::kWalker) {
            // Any change of the arrival settings restarts the walk.
            restart = range.range_0 != range_36C.range_0 || range.arriveRadius_4 != range_36C.arriveRadius_4 ||
                      range.enabled_8 != range_36C.enabled_8 || range.flag_9 != range_36C.flag_9 ||
                      range.checkFacing_A != range_36C.checkFacing_A;
        } else {
            restart = range.range_0 < range_36C.range_0 || range.arriveRadius_4 < range_36C.arriveRadius_4;
        }
    }
    MoveToGoal(goal_3BC.direction_4, range, restart);
    lastPos_32C = goal_3BC.direction_4;
    range_36C = range;
    flags_388 = (flags_388 | kFlagHasGotoGoal) & ~kFlagTranslationFrozen;
    StopFollowing();
    flags_388 &= ~kFlagTurningToLink;
}
// @func 0x006AD4D8 Mover::ResumeAfterLink
// Puts the mover back on the graph at `transform` (on `area`, or the closest area of its
// plan layer when null) after a custom link, then resumes its goal: a pending stop holds it
// in place (deferring), a target goal follows the leader again, anything else walks back to
// the goto goal. Behaviours other than the walker and jumper just carry on from there.
// `anyArea` widens the closest-area search (no exclusion mask); `keepHeight` keeps the
// height of the transform instead of probing the ground (when the system allows it).
void Mover::ResumeAfterLink(const small3::Mat44& transform, const area::Area* area, const Vec3& velocity,
                            bool anyArea, bool keepHeight) {
    const replay::MoverTune& tune = *activeTune_2F0;
    if (tune.autoCreateObstacle_50) {
        // Let go of the mover's own obstacle (the graph may be re-carved: hold the area weakly).
        if (area) {
            r23::WeakProxy* hold = r23::AcquireWeakProxy(AsWeakTarget(area));
            ++hold->holders_4;
            ReleaseHeldObstacle();
            restTime_49C = 0;
            --hold->holders_4;
            if (!hold->target_0) area = nullptr;
            r23::ReleaseWeakProxy(hold);
        } else {
            ReleaseHeldObstacle();
            restTime_49C = 0;
        }
    }

    Vec3 pos = Row(transform, 3);
    if (!area) {
        spatial::AreaFilter filter{tune.obstacleMode_48, tune.obstacleBlockageFlags_4C, tune.areaUsageFlags_F8};
        if (anyArea) filter.exclusion_4 = 0;
        area = spatial::FindClosestAreaInLayer(*space_10->PlanLayers(), pos, tune.planLayer_3C, &filter);
        if (!area) return;
    }
    r23::BehaviourAgent& agent = agent_138;
    agent.point_10.Set(pos, const_cast<area::Area*>(area));
    agent.targets_64->SetFirst(pos, AsWeakTarget(area));
    if (r23::GroundProbe* probe = agent.probe_14C) {
        const Vec3 up = r23::EffectiveUpForArea(*area, *agent.contact_7C.settings_4);
        if (!small2::IsSystemSub38Active() && small2::GetSystemSub38Byte8() && keepHeight)
            probe->SetOffsetAlong(pos, agent.point_10.position_4, up);
        else
            probe->Probe(agent.PlanLayer(), area, agent.point_10.position_4, up);
    }

    // The link's orientation at the behaviour's (re-placed) position.
    small3::Mat44 placed = transform;
    const Vec3 at = behaviours_2F4.active_18->Position();
    placed.m[3][0] = at.x;
    placed.m[3][1] = at.y;
    placed.m[3][2] = at.z;
    agent.contact_7C.blendTime_84 = 0;
    agent.contact_7C.blending_8C = 0;
    agent.contact_7C.SetArea(area);
    agent.contact_7C.FaceDirectionCopy(Row(placed, 0));

    const int32_t mode = behaviours_2F4.mode_0;
    if (mode == r23::BehaviourSlots::kJumping || mode == r23::BehaviourSlots::kWalker) {
        auto startWalker = [&] {
            behaviours_2F4.SetMode(r23::BehaviourSlots::kWalker, placed, const_cast<area::Area*>(area), &agent);
            behaviours_2F4.walker_4->TakeClientMotion(velocity, Row(placed, 0));
        };
        if (goal_3BC.kind_0 == MoverGoal::kStop) {
            small3::Mat44 here;
            agent.contact_7C.TransformAt(agent.point_10.position_4, here);
            behaviours_2F4.SetMode(r23::BehaviourSlots::kDeferring, here, CurrentArea(), &agent);
            ReleasePath();
            StopFollowing();
        } else if (goal_3BC.kind_0 == MoverGoal::kTarget) {
            startWalker();
            Mover* leader = leader_2A0 && leader_2A0->object_0 ? reinterpret_cast<Mover*>(leader_2A0->object_0) : nullptr;
            FollowLeader(leader, true);
        } else {
            startWalker();
            MoveToGoal(startPos_320, range_36C, true);
            StopFollowing();
        }
    } else {
        behaviours_2F4.active_18->ResumeAt(placed, velocity, area);
    }
    lastGraphPos_434 = behaviours_2F4.active_18->Position();
    // NOTE: speed_2D8/field_2DC are one CountAndVec (count, vector) in the original.
    speed_2D8 = 0;
    field_2DC = lastGraphPos_434;
    flags_388 &= ~kFlagTurningToLink;
}

// @func 0x006ADCC0 Mover::FinishCustomLink
void Mover::FinishCustomLink() {
    small3::Mat44 transform;
    behaviours_2F4.jumping_C->GetTransform(&transform);
    // Carry on along the landing heading with the forward part of the velocity (capped at
    // the mover's current top speed).
    const Vec3 forward = Row(transform, 0);
    const float maxSpeed = agent_138.tune_4->speed_0 * agent_138.SpeedScale() * agent_138.FollowSpeedScale();
    const float speed = std::min(maxSpeed, std::max(0.0f, Dot(forward, velocity_440)));
    const Vec3 velocity = Scale(forward, speed);
    const area::Area* area = nullptr;
    if (!behaviours_2F4.jumping_C->IsInCustomLink())
        area = static_cast<const area::Area*>(agent_138.targets_64->ResolvedFirstArea());
    ResumeAfterLink(transform, area, velocity, true, false);
    if (goalPendingInCustomLink_408 && goal_3BC.kind_0 == 1) MoveToGoal(goal_3BC.direction_4, goal_3BC.range_1C, true);
}
// @func 0x006A2074 Mover::ReleaseHeldObstacle
void Mover::ReleaseHeldObstacle() {
    if (!holdSpace_4B4) return;
    if (refs::RefBlock* handle = heldObstacle_4A0) {
        if (handle->object_0) {
            // NOTE: the handle's target is the obstacle.
            auto* planner = static_cast<area::PlanLayerTable*>(holdSpace_4B4->Module(kPlannerModule));
            obstacles::DestroyObstacle(*planner, reinterpret_cast<obstacles::Obstacle*>(handle->object_0));
        } else {
            // Not created yet: take the request off the mover module's creation queue.
            refs::RefPtr ref{nullptr};
            const refs::RefPtr held{handle};
            ref.Assign(held);
            const auto* movers = static_cast<const r23::MoverRegistry*>(holdSpace_4B4->Module(kMoverModule));
            const_cast<r23::MoverRegistry*>(movers)->obstacleQueue_24.Cancel(ref);
            ref.Release();
        }
    }
    restTime_49C = 0;
    holdSpace_4B4 = nullptr;
}

// @func 0x006A23AC Mover::DropHeldObstacle
void Mover::DropHeldObstacle() {
    ReleaseHeldObstacle();
    if (heldObstacle_4A0) refs::DropReference(heldObstacle_4A0);
    heldObstacle_4A0 = nullptr;
}

namespace {
Vec3 SafeNormal(const Vec3& v, float length) {
    return Scale(v, length > 1.0842022e-19f ? 1.0f / length : 0.0f);
}
}  // namespace

// @func 0x0069E4C4 BehaviourAgent::SteerFollowing
// Follow-the-leader spacing for a follower `self` of `leader`. `target` is the follower's
// own follow goal, `ownVelocity` its velocity. Sets the follower's speed weight
// (followWeight_2A4: slows down while it is in the leader's way, speeds up to catch up) and
// sideways offset (followOffset_2A8: pushes it off the leader's line when the leader is
// coming through), arms a short yield timer (followFrame_288[1]) when the leader is about
// to run into it, and gives the repulsor the tune's startup bulk.
// `blend` (0..1) moves the "behind the leader" weight from the startup slowness to 1.
// NOTE: the original takes the agent (mover + 0x138) and reaches the mover around it.
static void SteerFollowing(Mover& self, const Vec3& target, Mover& leader, const Vec3& ownVelocity, float blend,
                           const r8::SpeedSettings& speed) {
    constexpr float kMoving = 0.0009765625f;  // 2^-10
    r23::BehaviourAgent& agent = self.agent_138;
    const replay::MoverTune& tune = *agent.tune_4;
    const replay::FollowerTune& follower = tune.follower_100;

    const Vec3 leaderVel = Scale(leader.velocity_440, leader.slowTime_2BC);
    const float leaderSpeed = Length(leaderVel);
    const float ownSpeed = Length(ownVelocity);
    const Vec3 pos = agent.ProbedPosition();
    const float toTarget = Length(Sub(target, pos));
    const float radius = tune.radius_8.radius;
    const Vec3 leaderPos = leader.behaviours_2F4.active_18->Position();
    const replay::MoverTune leaderTune = *leader.activeTune_2F0;
    const bool leaderMoving = leaderSpeed > kMoving;
    const Vec3 fromLeader = Sub(pos, leaderPos);

    // Is the follower in the leader's way?
    bool inTheWay = false;
    if (leaderMoving && Dot(leaderVel, fromLeader) > 0.0f) {
        const float reach = leaderTune.radius_8.radius + leaderTune.radius_8.outerCushion +
                            leaderTune.radius_8.innerCushion + radius;
        const float dist = Length(fromLeader);
        if (reach * 1.1f >= dist) {
            inTheWay = true;
        } else if (speed.speed_4 * 1.5f >= dist) {
            if (tune.speed_0 * 0.85f > leaderSpeed) {
                inTheWay = true;
            } else {
                // Does the leader's motion relative to us cross our circle soon?
                const Vec3 rel = Sub(leaderVel, ownVelocity);
                const Vec3 dir = SafeNormal(rel, Length(rel));
                const Vec3 origin = leader.behaviours_2F4.active_18->Position();
                // NOTE: the miss sentinel is a FLT_MAX-style global (0x011AE6B8 + 0xBC).
                const float t = r18::RayCircleEntry(origin, dir, pos, reach * 0.99f);
                inTheWay = t < r18::g_rayMissDistance && t >= 0.0f;
            }
        }
        if (inTheWay) self.followFrame_288[1] = 0.2f;
    }

    const bool leaderNearStart = leader.followers_4B8 && leader.followers_4B8->leaderNearStart_1C;
    if (leaderNearStart || inTheWay) {
        const Vec3 leaderDir = SafeNormal(leaderVel, leaderSpeed);
        const float along = Dot(fromLeader, leaderDir);
        if (!(along >= 0.0f)) {
            // Behind the leader: plain startup weight.
            self.followWeight_2A4 = follower.startupSlowness + (1.0f - follower.startupSlowness) * blend;
        } else {
            // Ahead of the leader: step aside, harder the closer and the more in front.
            Vec3 lateral = Sub(fromLeader, Scale(leaderDir, along));
            if (Dot(lateral, lateral) < kMoving) {
                Vec3 up;
                r22::GetSystemReferenceVector(&up);
                lateral = Cross(up, leaderDir);
            }
            const float dist = Length(fromLeader);
            const float near = 2.0f * small2::GetCurrentContextValue();
            const float span = std::max(near - (radius + leaderTune.radius_8.radius), 1.0842022e-19f);
            const float closeness = std::clamp((near - dist) / span, 0.0f, 1.0f);
            const float cosAngle = std::clamp(Dot(leaderDir, SafeNormal(fromLeader, dist)), -1.0f, 1.0f);
            const float angle = std::acos(cosAngle) * 57.29578f;
            const float inFront = std::clamp((90.0f - angle) / 90.0f, 0.0f, 1.0f);
            self.followOffset_2A8 = Scale(SafeNormal(lateral, Length(lateral)), closeness + inFront);
        }
    } else {
        const float slack = radius * 0.75f;
        bool weighted = false;
        if (toTarget >= slack && ownSpeed > kMoving && leaderMoving) {
            // Heading the leader's way but behind the goal: catch up (weight 1..4).
            const Vec3 ownDir = SafeNormal(ownVelocity, ownSpeed);
            const Vec3 leaderDir = SafeNormal(leaderVel, leaderSpeed);
            if (Dot(leaderDir, ownDir) > std::cos(0.7853982f)) {
                const float t = std::clamp((toTarget - slack) / (radius * 10.0f - slack), 0.0f, 1.0f);
                self.followWeight_2A4 = t * 3.0f + 1.0f;
                weighted = true;
            }
        }
        if (!weighted) {
            const float cruise = tune.speed_0 * 0.9f;
            if (leaderSpeed < cruise && ownSpeed > leaderSpeed && ownSpeed > kMoving && toTarget < slack) {
                // At the goal behind a slow leader: match its pace.
                self.followWeight_2A4 = 1.0f - std::clamp((cruise - leaderSpeed) / cruise, 0.0f, 1.0f);
            } else {
                self.followWeight_2A4 = 1.0f;
            }
        }
        self.followOffset_2A8 = small::g_defaultVector;
    }

    self.followFrame_288[2] = follower.startupBulk;
    if (agent.repulsor_60) agent.repulsor_60->bulk_34 = follower.startupBulk * tune.bulk_14;
}

// @func 0x006A8028 Mover::PrepareStep
void Mover::PrepareStep(float dt) {
    if (!EnsureOnGraph()) return;
    if (leader_2A0 && leader_2A0->object_0) {
        const r8::SpeedSettings speed = goal_3BC.speed_40;
        SteerFollowing(*this, prevPos_338, *reinterpret_cast<Mover*>(leader_2A0->object_0), velocity_440, 0.0f, speed);
    }
    const float scaled = dt * slowTime_2BC;
    if (behaviours_2F4.mode_0 == r23::BehaviourSlots::kWalker && scaled != 0.0f)
        behaviours_2F4.walker_4->PrepareStep(scaled);
    // Tell the followers whether this (leader) mover is still near its start.
    if (followers_4B8) followers_4B8->leaderNearStart_1C = IsNearStartInModeOne();
}

// @func 0x006AF770 Mover::Step
void Mover::Step(float dtIn) {
    const float dt = dtIn * slowTime_2BC;
    if (g_recordMoverArrivals || (field_2B4 & 2)) {
        for (int32_t i = 0; i < arrivals_474.count; ++i) arrivals_474.data[i].age_1C += dt;
    }
    ResolveObstacles(dt);
    if (arrivalPending_38C) {
        ApplyGotoPos(arrivalGoal_390, arrivalRange_39C, arrivalForced_3B8);
        arrivalPending_38C = false;
    }

    sap::Body* repulsor = agent_138.repulsor_60;
    const auto syncRepulsor = [&] {
        if (!repulsor) return;
        repulsor->SetPosition(behaviours_2F4.active_18->Position());
        repulsor->velocity_1C = velocity_440;
    };
    if ((flags_388 & kFlagFrozen) || behaviours_2F4.mode_0 == kMoverModePuppet) {
        syncRepulsor();
        return;
    }
    if (!EnsureOnGraph()) return;
    if (flags_388 & kFlagTranslationFrozen) {
        // Only turning: the contact moves with the client while the position stays.
        if (behaviours_2F4.mode_0 == r23::BehaviourSlots::kJumping) return;
        const Vec3 pos = behaviours_2F4.active_18->Position();
        agent_138.contact_7C.TurnTowardsFacing(pos, velocity_440, dt, pos, forceClientMotion_2E8);
        return;
    }

    const auto leader = [&]() -> Mover* {
        return leader_2A0 && leader_2A0->object_0 ? reinterpret_cast<Mover*>(leader_2A0->object_0) : nullptr;
    };
    // Walker: has the target moved away from what the walk was started for?
    if (behaviours_2F4.mode_0 == r23::BehaviourSlots::kWalker) {
        bool restart = true;
        if (agent_138.targets_64->HasPath()) {
            const r23::LinkHalf* held = HeldLink(linkRef_318);
            // Compare against the watched goal unless the next link differs from a usable
            // held one.
            if (!agent_138.targets_64->NextPathLink() || (held && held->Usable())) {
                const float tolerance = activeTune_2F0->radius_8.radius * 0.01f;
                if (field_350 == 0) {
                    const Vec3 d = Sub(field_354, *agent_138.targets_64->ResolvedSecondPoint());
                    restart = Dot(d, d) > tolerance * tolerance;
                } else if (field_350 == 1) {
                    const r23::LinkHalf* next = agent_138.targets_64->NextPathLink();
                    restart = !next || !small3::SegmentsCoincide(next->entry_8, {field_354, field_360}, tolerance);
                } else {
                    restart = false;
                }
            }
        }
        if (restart) {
            if (Mover* lead = leader()) {
                FollowLeader(lead);
            } else {
                MoveToGoal(prevPos_338, range_36C, true);
                if (goal_3BC.kind_0 == MoverGoal::kStop) {
                    replay::StopSpec spec{goal_3BC.stop_3B.a != 0};
                    spec.stopRequested = goal_3BC.stop_3B.b != 0;
                    behaviours_2F4.walker_4->Stop(spec);
                }
            }
        }
    }

    // NOTE: the follower list's per-step hook (0x0069D9E8) does nothing.
    behaviours_2F4.active_18->Update(dt);

    const auto handleLanding = [&] {
        if (!behaviours_2F4.jumping_C->HasLanded()) return;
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
    };
    if (Mover* lead = leader()) {
        if (behaviours_2F4.mode_0 == r23::BehaviourSlots::kJumping)
            handleLanding();
        else
            FollowLeader(lead);
    } else if (behaviours_2F4.mode_0 == r23::BehaviourSlots::kWalker) {
        // Walking along the path: custom links on the way, and coming to rest.
        r23::WalkerBehavior* walker = behaviours_2F4.walker_4;
        const r23::LinkHalf* next = agent_138.targets_64->NextPathLink();
        if (goal_3BC.kind_0 == MoverGoal::kStop && walker->IsIdle()) {
            SwitchToDeferring();
        } else if (!next) {
            if (walker->IsIdle()) SwitchToDeferring();
        } else {
            const LinkApproach state = LinkApproachState();
            bool enter = false;
            if (flags_388 & kFlagTurningToLink) {
                // Stopped to turn towards the link: jump once the walker has come to rest.
                if (walker->HasStopped()) {
                    flags_388 &= ~kFlagTurningToLink;
                    enter = true;
                } else {
                    enter = state == kLinkWaiting;
                }
            } else if (state == kLinkMustTurn) {
                flags_388 |= kFlagTurningToLink;
                walker->Stop(replay::StopSpec{false});
            } else {
                enter = state == kLinkReady || state == kLinkWaiting;
            }
            if (enter) StartCustomLinkJump(HeldLink(linkRef_318)->type_30->entryMode_24 == 1);
        }
    } else if (behaviours_2F4.mode_0 == r23::BehaviourSlots::kJumping) {
        handleLanding();
    }

    // Follow state (the r13::CooldownState view of +0x288): two count-down timers, and the
    // leader's current speed.
    for (int i = 0; i < 2; ++i)
        if (followFrame_288[i] > 0) followFrame_288[i] = std::max(0.0f, followFrame_288[i] - dt);
    if (Mover* lead = leader()) followFrame_288[3] = Length(Scale(lead->velocity_440, lead->slowTime_2BC));

    // How long the mover has been (nearly) standing still while walking (r22::StayTimer
    // over +0x2D8: time and anchor point).
    if (behaviours_2F4.walker_4 && !behaviours_2F4.walker_4->IsIdle()) {
        r22::StayTimer stay{speed_2D8, field_2DC};
        const float speed = agent_138.tune_4->speed_0 * agent_138.SpeedScale() * agent_138.FollowSpeedScale();
        stay.Update(behaviours_2F4.active_18->Position(), speed, activeTune_2F0->radius_8.radius, dt);
        speed_2D8 = stay.time_0;
        field_2DC = stay.anchor_4;
    } else {
        speed_2D8 = 0;
    }

    // Publish the new state: repulsor body, target, rotation, trail and rest state.
    const Vec3 pos = behaviours_2F4.active_18->Position();
    const area::Area* area = CurrentArea();
    if (repulsor) {
        repulsor->SetPosition(pos);
        repulsor->velocity_1C = velocity_440;
        SetWeak(repulsor->area_50, AsWeakTarget(area));
    }
    behaviours_2F4.active_18->SetTargetPoint(pos, AsWeakTarget(area));
    small3::Mat44 transform;
    behaviours_2F4.active_18->GetTransform(&transform);
    const small3::QuatWxyz rotation = r23::QuatFromMatrix(transform);
    rotation_45C[0] = rotation.w;
    rotation_45C[1] = rotation.x;
    rotation_45C[2] = rotation.y;
    rotation_45C[3] = rotation.z;
    if (trail_46C) trail_46C->Add(behaviours_2F4.active_18->Position());
    UpdateRestState();

    if (g_moverStepLog) {
        const Vec3 p = behaviours_2F4.active_18->Position();
        std::fprintf(g_moverStepLog, "moverID=%d, state=%d, pos.m_x=%.15f, pos.m_y=%.15f, pos.m_z=%.15f\n",
                     static_cast<int>(replayId_140), static_cast<int>(behaviours_2F4.mode_0), p.x, p.y, p.z);
    }
}

namespace {
Vec3 Added(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Mover& LeaderOf(refs::RefBlock* const& leader) { return *reinterpret_cast<Mover*>(leader->object_0); }
// Next random value in [0, 1) from the leader's seed.
float NextLeaderRandom(Mover& leader) {
    leader.replayIdCopy_2EC = small::HashId16(leader.replayIdCopy_2EC);
    return static_cast<float>(leader.replayIdCopy_2EC) * (1.0f / 65536.0f);
}
Vec3 TowardsLeader(Mover& leader, const Vec3& anchor) {
    const Vec3 d = Sub(leader.behaviours_2F4.active_18->Position(), anchor);
    const float len = std::sqrt(Dot(d, d));
    return len >= 1.0842022e-19f ? Scale(d, 1.0f / len) : Vec3{0, 0, 0};
}
}  // namespace

// @func 0x0069EED0 FollowPointAlongLeaderAxis
Vec3 FollowPointAlongLeaderAxis(refs::RefBlock* const& leaderRef, const Vec3& anchor, Mover* follower, float maxDist,
                                float minDist) {
    Mover& leader = LeaderOf(leaderRef);
    const Vec3 selfPos = follower->behaviours_2F4.active_18->Position();
    const Vec3 leaderPos = leader.behaviours_2F4.active_18->Position();
    Vec3 dir = TowardsLeader(leader, anchor);
    const float dist = std::fabs(NextLeaderRandom(leader)) * (maxDist - minDist) + minDist;
    const Vec3 velocity = Scale(follower->velocity_440, follower->slowTime_2BC);
    if (Dot(Sub(selfPos, leaderPos), velocity) < 0.0f) dir = Scale(dir, -1.0f);
    return Added(follower->behaviours_2F4.active_18->Position(), Scale(dir, dist));
}

// @func 0x0069F1AC FollowPointInLeaderCone
Vec3 FollowPointInLeaderCone(refs::RefBlock* const& leaderRef, const Vec3& anchor, const Vec3& base, float maxDist,
                             float minDist) {
    Mover& leader = LeaderOf(leaderRef);
    const Vec3 dir = TowardsLeader(leader, anchor);
    const float random = NextLeaderRandom(leader);
    const float dist = std::fabs(random) * (maxDist - minDist) + minDist;
    const float angleDegrees = random * 40.0f - 20.0f;
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    const small3::QuatWxyz q = r23::QuatFromAxisAngle(angleDegrees * 0.017453292f, up);
    const small3::QuatWxyz conj{q.w, -q.x, -q.y, -q.z};
    const small3::QuatWxyz turned = small3::QuatMultiply(small3::QuatMultiply(q, {0.0f, dir.x, dir.y, dir.z}), conj);
    return Added(base, Scale({turned.x, turned.y, turned.z}, dist));
}

// @func 0x0069DE80 FlockCentre
Vec3 FlockCentre(const Mover& mover, sap::Body* const* bodies, uint32_t count, uint32_t* members) {
    const Mover* const leader = mover.leader_2A0 ? reinterpret_cast<const Mover*>(mover.leader_2A0->object_0) : nullptr;
    Vec3 lo = mover.behaviours_2F4.active_18->Position();
    Vec3 hi = lo;
    *members = 1;
    for (uint32_t i = 0; i < count; ++i) {
        // NOTE: the port's body handle is its mover (null for bodies without one).
        const auto* other = static_cast<const Mover*>(bodies[i]->handle_58);
        if (!other) continue;
        const Mover* otherLeader =
            other->leader_2A0 ? reinterpret_cast<const Mover*>(other->leader_2A0->object_0) : nullptr;
        if (otherLeader != leader) continue;
        const Vec3 p = other->behaviours_2F4.active_18->Position();
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        ++*members;
    }
    return {lo.x + (hi.x - lo.x) * 0.5f, lo.y + (hi.y - lo.y) * 0.5f, lo.z + (hi.z - lo.z) * 0.5f};
}

namespace {
// Rotates `v` by `angle` radians about `axis` (q v q*).
Vec3 RotateAbout(const Vec3& v, float angle, const Vec3& axis) {
    const small3::QuatWxyz q = r23::QuatFromAxisAngle(angle, axis);
    const small3::QuatWxyz conj{q.w, -q.x, -q.y, -q.z};
    const small3::QuatWxyz r = small3::QuatMultiply(small3::QuatMultiply(q, {0.0f, v.x, v.y, v.z}), conj);
    return {r.x, r.y, r.z};
}
Mover* FollowerOf(const api::FollowerEntry& e) {
    return e.follower_0 && e.follower_0->object_0 ? reinterpret_cast<Mover*>(e.follower_0->object_0) : nullptr;
}
// A fresh circulate time for the follower's slot (advances the follower's random seed).
float DrawCirculateTime(Mover& follower, const replay::FollowerTune& tune) {
    follower.replayIdCopy_2EC = small::HashId16(follower.replayIdCopy_2EC);
    const float random = static_cast<float>(follower.replayIdCopy_2EC) * (1.0f / 65536.0f);
    return random * (tune.circulateMaxTime - tune.circulateMinTime) + tune.circulateMinTime;
}
}  // namespace

// @func 0x0069F458 Mover::UpdateFollowerSlots
// Leader side of follow-the-leader: places the slot points of the movers following this one.
// Formation mode 0 lines them up on rings behind the leader (nearest followers on the inner
// ring, each ring ordered by bearing); mode 1 lets them flock around the leader, drifting
// with it and re-drawing their slot from time to time.
void Mover::UpdateFollowerSlots(float dt) {
    api::FollowerList* list = followers_4B8;
    if (!list) return;
    const Vec3 leaderPos = behaviours_2F4.active_18->Position();
    const replay::FollowMoverSpec& formation = list->formation_10;
    const Vec3 velocity = Scale(velocity_440, slowTime_2BC);

    if (formation.formation == 0) {
        // Direction behind the leader: against its motion, or against its facing at rest.
        Vec3 back;
        if (Dot(velocity, velocity) > kTinyLength) back = Scale(Normalized(velocity), -1.0f);
        else back = Scale(agent_138.contact_7C.DirectionAtAngle(), -1.0f);

        struct Candidate {
            float bearingDegrees;
            float distance;
            api::FollowerEntry* entry;
        };
        std::vector<Candidate> candidates;
        for (int32_t i = 0; i < list->count_4; ++i) {
            api::FollowerEntry& entry = list->data_0[i];
            Mover* follower = FollowerOf(entry);
            if (!follower) continue;
            const Vec3 offset = Sub(follower->behaviours_2F4.active_18->Position(), leaderPos);
            const float distance = Length(offset);
            if (distance < kTinyLength) continue;
            const Vec3 dir = Scale(offset, 1.0f / distance);
            Vec3 up;
            r22::GetSystemReferenceVector(&up);
            const float bearing = std::atan2(Dot(dir, Cross(up, back)), Dot(back, dir)) * 57.29578f;
            candidates.push_back({bearing, distance, &entry});
        }
        if (candidates.empty()) return;
        std::sort(candidates.begin(), candidates.end(),
                  [](const Candidate& a, const Candidate& b) { return a.distance < b.distance; });

        const replay::MoverTune& tune = *agent_138.tune_4;
        const float spacing = 2.0f * (tune.radius_8.radius + tune.follower_100.packingPadding);
        float ringRadius = formation.followDistance;
        size_t next = 0;
        while (next < candidates.size()) {
            // Followers that fit on this ring's arc.
            int32_t fit = static_cast<int32_t>(formation.arcSpread * kDegToRad * ringRadius / spacing);
            if (fit <= 0) fit = 1;
            const size_t count = std::min(static_cast<size_t>(fit), candidates.size() - next);
            std::vector<Candidate> ring(candidates.begin() + next, candidates.begin() + next + count);
            next += count;
            std::sort(ring.begin(), ring.end(),
                      [](const Candidate& a, const Candidate& b) { return a.bearingDegrees < b.bearingDegrees; });

            const float step = spacing / ringRadius;  // angle between neighbours on the ring
            Vec3 ringBack;
            if (Dot(velocity, velocity) > 0.0009765625f) {
                ringBack = Scale(Normalized(velocity), -1.0f);
            } else {
                small3::Mat44 frame;
                behaviours_2F4.active_18->GetTransform(&frame);
                ringBack = Scale(Row(frame, 0), -1.0f);
            }
            // Centre the arc on the back direction.
            const Vec3 first = RotateAbout(ringBack, static_cast<float>(ring.size() - 1) * step * -0.5f,
                                           agent_138.contact_7C.EffectiveUp());
            for (size_t k = 0; k < ring.size(); ++k) {
                const Vec3 dir = RotateAbout(first, static_cast<float>(k) * step, agent_138.contact_7C.EffectiveUp());
                ring[k].entry->offset_4 = {leaderPos.x + ringRadius * dir.x, leaderPos.y + ringRadius * dir.y,
                                           leaderPos.z + ringRadius * dir.z};
            }
            ringRadius += spacing;
        }
        return;
    }
    if (formation.formation != 1) return;

    // ---- flocking ----
    const Vec3 drift = Scale(velocity, dt);
    spatial::PodArray<sap::Body*> neighbours;
    agent_138.repulsor_60->CollectOverlaps(neighbours, true);
    uint32_t members = 0;
    const Vec3 centre = FlockCentre(*this, neighbours.data, static_cast<uint32_t>(neighbours.count), &members);
    neighbours.Release();

    list->leaderNearStart_1C = IsNearStartInModeOne();
    const float radius = formation.followDistance;
    const float minDistance = 2.0f * agent_138.tune_4->radius_8.radius;

    // New followers get a slot near the leader.
    for (int32_t i = 0; i < list->count_4; ++i) {
        api::FollowerEntry& entry = list->data_0[i];
        if (!FollowerOf(entry) || entry.flockState_10 != 0) continue;
        entry.flockState_10 = 1;
        entry.offset_4 = FollowPointInLeaderCone(entry.follower_0, centre, leaderPos, radius, minDistance);
        Mover* follower = FollowerOf(entry);
        if (!follower) continue;
        const replay::FollowerTune& ftune = follower->agent_138.tune_4->follower_100;
        if (!ftune.circulateEnable) continue;
        entry.circulateTimer_14 = DrawCirculateTime(*follower, ftune);
        entry.offset_4 = FollowPointInLeaderCone(entry.follower_0, centre, leaderPos, radius, minDistance);
    }

    for (int32_t i = 0; i < list->count_4; ++i) {
        api::FollowerEntry& entry = list->data_0[i];
        Mover* follower = FollowerOf(entry);
        if (!follower) continue;
        const float distance = Length(Sub(leaderPos, follower->behaviours_2F4.active_18->Position()));
        bool addDrift = true;
        if (list->leaderNearStart_1C) {
            // Line up behind a leader that has not got going yet.
            if (entry.flockState_10 != 3) {
                entry.offset_4 = FollowPointAlongLeaderAxis(entry.follower_0, centre, this, radius, minDistance);
                entry.flockState_10 = 3;
                entry.circulateTimer_14 = 0;
            }
        } else {
            if (entry.flockState_10 == 3) entry.flockState_10 = 1;
            if (entry.circulateTimer_14 > 0.0f) {
                entry.circulateTimer_14 -= dt;
                if (entry.circulateTimer_14 <= 0.0f) entry.circulateTimer_14 = 0.0f;
            }
            const replay::FollowerTune& ftune = follower->agent_138.tune_4->follower_100;
            if (entry.flockState_10 == 1) {
                if (radius * 1.1f < distance) {
                    // Fell behind: new slot, pulled back from now on.
                    entry.circulateTimer_14 = 0;
                    entry.flockState_10 = 2;
                    entry.offset_4 = FollowPointInLeaderCone(entry.follower_0, centre, leaderPos, radius, minDistance);
                    addDrift = false;
                } else if (ftune.circulateEnable && entry.circulateTimer_14 == 0.0f) {
                    entry.circulateTimer_14 = DrawCirculateTime(*follower, ftune);
                    entry.offset_4 = FollowPointInLeaderCone(entry.follower_0, centre, leaderPos, radius, minDistance);
                }
            } else if (entry.flockState_10 == 2) {
                if (radius >= distance) entry.flockState_10 = 1;
                // Keep the slot within the flock radius.
                const Vec3 offset = Sub(entry.offset_4, leaderPos);
                if (radius * radius < Dot(offset, offset)) {
                    const Vec3 dir = Normalized(offset);
                    entry.offset_4 = {leaderPos.x + dir.x * radius, leaderPos.y + dir.y * radius,
                                      leaderPos.z + dir.z * radius};
                }
            } else {
                addDrift = false;
            }
        }
        if (addDrift) entry.offset_4 = {entry.offset_4.x + drift.x, entry.offset_4.y + drift.y, entry.offset_4.z + drift.z};
    }
}

// @func 0x006A8620 Mover::PostStep
// After the step: syncs the repulsor body with the behaviour's position (when the body
// follows the mover), derives the velocity from the distance moved and updates the slots of
// the mover's followers.
void Mover::PostStep(float dtIn) {
    if (dtIn == 0.0f) return;
    const float dt = dtIn * slowTime_2BC;
    if (sap::Body* body = agent_138.repulsor_60; body && body->flag_5C) {
        behaviours_2F4.active_18->SyncPosition();
        body->SetPosition(behaviours_2F4.active_18->Position());
    }
    const Vec3 pos = behaviours_2F4.active_18->Position();
    velocity_440 = dt > kTinyLength ? Scale(Sub(pos, lastGraphPos_434), 1.0f / dt) : Vec3{0, 0, 0};
    lastGraphPos_434 = pos;
    UpdateFollowerSlots(dt);
}

}  // namespace navpower
