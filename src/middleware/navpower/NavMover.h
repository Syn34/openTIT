// The NavPower mover (bfxMover): one steering agent moving over a nav graph.
//
// Layout follows the constructor at 0x006A904C (0x4C0 bytes). The object has two vtables:
// the mover's own (0x00F2C6E8) and a counted secondary base at +8 (vtable 0x00F2C70C,
// reference count +0xC, starts at 1). Field names carry their original offsets. The block
// 0x138..0x2F4 is set up by the shared agent base (0x006872D8) before the mover body runs.
//
// The mover owns up to five behaviour objects (+0x2FC..+0x30C). They implement different
// slices of the behaviour vtable, so each pointer is typed with the interface it is used
// through; +0x30C is the active behaviour and +0x304 the default (follow-path) one.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavMoverTypes.h"
#include "middleware/navpower/NavRound23.h"

namespace navpower::sap { struct Body; }

namespace navpower {

// The last movement request given to the mover (+0x3BC).
struct MoverGoal {
    enum Kind : int32_t { kNone = 0, kStop = 2, kMoveInDirection = 3, kTarget = 4 };
    int32_t kind_0 = kNone;
    small::Vec3 direction_4{};               // move-in-direction request (goto: the goal position)
    float speed_10 = 0;
    bool field_14 = false;
    refs::RefPtr target_18{nullptr};         // counted reference to the goal object
    r8::RangeSettings range_1C{};
    replay::MoveInDirectionSpec moveSpec_38{};
    small::TripleBytes stop_3B{};            // a: stop immediately, b: stop requested
    r8::SpeedSettings speed_40{};

    // Makes `object` the goal (kind kTarget) with the given speed settings.
    void SetTarget(refs::ObjectWithBlock* object, const r8::SpeedSettings& speed);
    void DropTarget();  // releases target_18
    // Copies `other`, sharing its goal object reference. NOTE: inlined in the original.
    void Assign(const MoverGoal& other);
};

// What a mover is doing, saved so it can be restored on a replacement mover.
struct MoverGoalState {
    MoverGoal goal_0{};
    int32_t facing_4C = 0;
    small::Vec3 facingPoint_50{};
    bool frozen_5C = false;
    bool translationFrozen_5D = false;
    bool inPuppetMode_5E = false;
};

// Settings of the mover module read at creation (system->+8->+0x10 in the original;
// filled at run time, so the port keeps its own defaults).
struct MoverCreationSettings {
    float maxCreateDistance = 1.0e30f;   // +0x30: farther from the graph counts as off it
    bool keepClientStart = false;        // +0x29: with the debug start flag, keep the exact start
    float defaultColor[4] = {0, 0, 0, 1};  // 0x011AE7BC +0x70: initial override colour
    // +0x0C: "no limit": a puppet's repulsor bulk (it never gives way) and the starting
    // distance of the custom-link reach check.
    float huge = 3.4028235e38f;
};
extern MoverCreationSettings g_moverCreation;

struct Mover : refs::DetachingHolder {
    // Creates a mover in `space` at `pos` (space local) with rotation `rot`, a private copy
    // of `tune`, flock `flockId` and replay id `replayId`. It starts in the deferring
    // behaviour on the closest area of its plan layer; when there is none within the
    // creation distance it is created off the graph (reported) at `pos`. The repulsor body
    // is enabled and the mover joins the space's mover registry.
    Mover(api::Space* space, const small::Vec3& pos, const small3::QuatWxyz& rot,
          const replay::MoverTune& tune, uint32_t flockId, uint32_t replayId);
    ~Mover() override;
    // Per-step updates driven by the mover registry (vtable slots 2 and 3): steering
    // preparation, then the movement itself, each for `dt` seconds.
    void PrepareStep(float dt);
    void Step(float dt);
    // After the step (mover vtable slot 4): repulsor sync, velocity, follower slots.
    void PostStep(float dt);
    // Places the slot points of this (leader) mover's followers (followers_4B8).
    void UpdateFollowerSlots(float dt);
    // ---- header ----------------------------------------------------------------------
    uint32_t secondaryRefs_C = 1;            // count of the secondary (handle) base
    api::Space* space_10 = nullptr;
    bool createdOffGraph_14 = false;         // set when no area was found at creation
    replay::MoverTune tune_18{};             // private copy of the client's tune

    // ---- agent base (0x138..0x2F4) ---------------------------------------------------
    // The agent part (+0x138..+0x288) as the movement behaviours see it: space, tune,
    // surface point (+0x148), target pair (+0x19C), surface contact (+0x1B4) and the
    // optional ground probe (+0x284).
    r23::BehaviourAgent agent_138{};
    uint32_t replayId_140 = 0;
    bool agentFlag_144 = false;
    // NOTE: +0x198 repulsor, +0x1A0 flock id and +0x1A4/+0x1A8 facing request belong to the
    // agent part: agent_138.repulsor_60 / flockId_68 / facing_6C / facingPoint_70.
    // Follow-the-leader state (reset by StopFollowing).
    float followFrame_288[4] = {0, 0, 1, 0};
    int32_t followSlot_298 = -1;
    int32_t followRing_29C = 0;  // NOTE: ring of the slot (shown as a letter); never set in the port
    refs::RefBlock* leader_2A0 = nullptr;    // counted reference to the leader mover
    float followWeight_2A4 = 1.0f;
    small::Vec3 followOffset_2A8{};
    uint32_t debugFlags_2B4 = 0;  // what to draw / record for this mover (MoverDebugFlags)
    float speedX_2B8 = 0;
    float slowTime_2BC = 0;
    // Caution slow-down (agent +0x188/+0x18C): speed factor and the stopping distance that
    // triggered it (WalkerBehavior::CheckCaution).
    float cautionSpeedScale_2C0 = 1.0f, cautionDistance_2C4 = 0;
    float timer_2C8 = 0;  // NOTE: kept in step between overlapping movers; purpose unknown
    small::Vec3 externalForce_2CC{};
    float stayTime_2D8 = 0;
    small::Vec3 stayAnchor_2DC{};                  // NOTE: agent +0x1A4, starts at the default vector
    bool forceClientMotion_2E8 = false;
    bool skidTurnAllowed_2E9 = false;
    uint32_t replayIdCopy_2EC = 0;
    const replay::MoverTune* activeTune_2F0 = nullptr;  // = &tune_18

    // ---- behaviours --------------------------------------------------------------------
    // One behaviour object per mode (walker +0x2F8, move-in-direction +0x2FC, jumping
    // +0x300, deferring +0x304, puppet +0x308) and the active one (+0x30C).
    r23::BehaviourSlots behaviours_2F4{};
    char* debugName_310 = nullptr;           // heap copy of the client's debug name
    r23::OwnedObject* owned_314 = nullptr;  // NOTE: helper object owned by the mover (never set in the port)
    refs::RefBlock* linkRef_318 = nullptr;   // NOTE: counted reference dropped when a custom link ends
    refs::RefBlock* pathRef_31C = nullptr;   // counted reference to the path being followed (MoverPath)

    // ---- positions / settings -----------------------------------------------------------
    small::Vec3 startPos_320{}, lastPos_32C{}, prevPos_338{}, field_344{};
    int32_t field_350 = 3;
    small::Vec3 field_354{}, field_360{};
    r8::RangeSettings range_36C{};
    uint64_t flags_388 = 0;  // bit 61 translation frozen, bit 62 frozen; top 4 bits cleared
    // Arrival watch armed by WatchArrival (cleared when a new goal is given).
    bool arrivalPending_38C = false;
    small::Vec3 arrivalGoal_390{};
    r8::RangeSettings arrivalRange_39C{};
    bool arrivalForced_3B8 = false;
    MoverGoal goal_3BC{};
    // A goal given in custom-link / puppet mode waits until the mode ends.
    bool goalPendingInCustomLink_408 = false, goalPendingInPuppet_409 = false;
    uint32_t field_40C = 0;
    CustomLinkSpec customLink_410{};
    small::Vec3 lastGraphPos_434{};  // behaviour position when last (re)attached to the graph
    small::Vec3 velocity_440{};
    float overrideColor_44C[4] = {};
    float rotation_45C[4] = {};              // creation rotation (w, x, y, z)
    r22::PositionTrail* trail_46C = nullptr;  // debug trail of step positions (optional)
    bool atRest_470 = false;                  // last UpdateRestState result
    spatial::PodArray<ArrivalRecord> arrivals_474{};  // debug arrival history
    small::Vec3 desiredVel_484{};  // last desired velocity handed out (space local)
    small::Vec3 clientVel_490{};   // last client motion velocity (space local)
    // Obstacle the mover holds (+0x49C..+0x4B4; see ReleaseHeldObstacle).
    float restTime_49C = 0;                      // time at rest (see ResolveObstacles)
    refs::RefBlock* heldObstacle_4A0 = nullptr;  // handle; its target stays null while queued
    small::Vec3 restPosition_4A4{};              // where a puppet was last seen moving
    bool restPositionValid_4B0 = false;
    const navpower::Space* holdSpace_4B4 = nullptr;  // space the obstacle was created in
    api::FollowerList* followers_4B8 = nullptr;  // movers following this one (leader side)

    // ---- locked public API (NavLocked.cpp) ---------------------------------------------
    void SetSpeedX(float speed);
    void SetSlowTime(float slowTime);
    void SetFlockID(uint32_t flockId);
    void SetExternalForce(const small::Vec3& worldForce);
    void ForceUseOfClientMotion(bool enable);
    void SetClientMotionSkidTurnAllowed(bool allowed);
    void OverrideColor(const float* rgba);
    void Freeze(bool freeze);
    void FreezeTranslation(bool freeze);
    void SetPuppetPos(const small::Vec3& worldPos);
    void SetPuppetRot(const small3::QuatWxyz& worldRot);
    void SetCustomLinkPos(const small::Vec3& worldPos);
    void SetCustomLinkRot(const small3::QuatWxyz& worldRot);
    bool IsBlockedByRepulsor();
    // True while a custom link is set up for the mover (see GetCustomLinkInfo).
    bool IsWaitingAtLink(r23::LocalLinkSpec* out);
    void SwapToDefaultJump(const float* initialSpeed);
    // Turns to face the end of the path, or `worldForward` (may be null) when given.
    void TurnToEnd(const small::Vec3* worldForward);

    // Leader side: drops `follower` from this mover's follower list.
    void RemoveFollower(const Mover* follower);
    // Follower side: detaches from the current leader and resets the follow state.
    void StopFollowing();
    // Drops the leader reference and puts the follow state (+0x288..+0x2B4) back to its
    // defaults. NOTE: the original runs on the follow-state block itself (mover + 0x288).
    void ResetFollowState();
    // Agent part constructor (+0x138): binds space, tune and replay id, resets the surface
    // point, surface contact, facing and follow state, creates the route state (target pair)
    // on the tune's plan layer and, when the tune asks for ground probing, the ground probe.
    void ConstructAgent(api::Space* space, const replay::MoverTune* tune, uint32_t replayId);
    // Agent part destructor: frees the ground probe and the route state, drops the leader
    // reference, empties the surface point's scratch arrays and releases its area.
    void DestroyAgent();

    // Creates (enable) or destroys the mover's repulsor body. The body sits at the active
    // behaviour's position with the mover's velocity, its radius is ten times the larger of
    // the tune radius and the current context value, it tracks the mover's area and hands
    // its state, motion and position to the mover.
    void EnableRepulsor(bool enable);
    // Repulsor body motion callback: a puppet passes the push to its behaviour; otherwise
    // the mover slides over the nav surface and retargets to where it ended up.
    void OnRepulsorMove(const small::Vec3& velocity, float dt);

    void SetDebugName(const char* name);
    // Client motion mode: the client reports the velocity and turn speed (degrees per
    // second) it actually used. Ignored unless the tune enables client motion.
    void ApplyClientMotion(const small::Vec3& worldVel, float rotSpeedDegrees);
    // The behaviour's desired velocity (world) and turn speed (degrees per second).
    void GetDesiredMotion(replay::DesiredMotion* out);

    // Stops the mover (immediately when the spec says so).
    void Stop(const replay::StopSpec& spec);
    // Follows `leader` in the formation of `spec` (locked API, replay logged).
    void FollowMover(Mover* leader, const replay::FollowMoverSpec& spec);
    void ApplyFollowMover(Mover* leader, const replay::FollowMoverSpec& spec);
    void StartFollowing(const MoverGoal& goal);
    // Debug label of this follower's formation rank ("rank <ring letter>-<slot>") half a unit
    // above `pos`, while its leader keeps a ring formation.
    // Debug drawing of the mover on everything the module's features, the debug parameters and
    // its own flags ask for; its body and labels are left out when it lies outside `view`.
    void DebugDraw(const r13::PlaneRegion& view);
    // Whether the module or the mover's own flag asks for the goal / the arrival history.
    bool DebugsGoal() const;
    bool DebugsArrivals() const;
    // Counts the two follow timers of followFrame_288 down and notes the leader's speed.
    void TickFollowState(float dt);
    void DrawFollowRank(const small3::Mat44& frame, const small::Vec3& pos) const;
    // Leader side: adds `follower` to followers_4B8 (created on first use).
    void AddFollower(Mover* follower, const replay::FollowMoverSpec& formation);
    // In custom-link or puppet mode a new goal waits until the mode ends: remembers that one
    // is pending and returns true.
    bool DeferGoalWhileBusy();
    void MoveInDirection(const small::Vec3& worldDir, float speed, const replay::MoveInDirectionSpec& spec);
    void OrientInDirectionOfTravel();
    void OrientStrictlyInDirectionOfTravel();
    void OrientTowardsTargetPos(const small::Vec3& worldPos);
    void OrientInDirection(const small::Vec3& worldDir);

    // ---- internal (space-local) operations ----------------------------------------------
    // Keeps the mover attached to the nav graph. True while it is; otherwise looks for the
    // closest area of its plan layer and, when the behaviour's position is within ten
    // system units of it, re-attaches there (surface point, target, contact, ground probe).
    // Losing the graph is reported once.
    bool EnsureOnGraph();
    // Closest point to `pos` (space local) on an area reachable from the mover's area under
    // its tune; the mover's own position when there is none (or the mover is off the graph).
    small::Vec3 ApplyGetClosestReachablePos(const small::Vec3& pos);
    small::Vec3 ApplyGetClosestReachablePosFrom(const small::Vec3& pos, const area::Area* start);
    small::Vec3 GetClosestReachablePosFrom(const small::Vec3& worldPos, const spaces::AreaRef* start);
    // Public (locked, logged) form in world coordinates.
    small::Vec3 GetClosestReachablePos(const small::Vec3& worldPos);
    // Records the stop request; in walker mode the walker stops, in move-in-direction mode
    // the mover switches to the deferring behaviour where it stands. Custom-link and puppet
    // modes only note the request. Following stops either way.
    void ApplyStop(const replay::StopSpec& spec);
    // Starts (or updates) moving along goal_3BC's direction: from the walker or deferring
    // behaviour this switches to the move-in-direction behaviour (dropping the path).
    void ApplyMoveInDirectionGoal();
    // Records a move-in-direction goal (space-local direction) and, outside custom-link and
    // puppet modes, starts it; following stops.
    void ApplyMoveInDirection(const small::Vec3& dir, float speed, const replay::MoveInDirectionSpec& spec);
    // Stops using the followed path: one user less on it, then the reference is dropped.
    void ReleasePath();
    // Whether the mover has arrived: within range.arriveRadius_4 of `goal`, or (walker and
    // jumping modes) `pathEnd` is closer to `goal` than `arriveDistance`, or (other modes)
    // the mover is within min(arriveDistance, range.range_0) of it; with checkFacing_A the
    // facing (field_344 in walker/jumping modes, the contact heading otherwise) must also
    // be within 0.05 of range.vector_C.
    // Arms the arrival watch for `goal` unless (without `force`) the mover is already there
    // (checked from prevPos_338 with a tenth of the system unit as distance).
    void SaveGoalState(MoverGoalState* out) const;
    void WatchArrival(const small::Vec3& goal, const r8::RangeSettings& range, bool force);
    bool IsGoalReached(const small::Vec3& pathEnd, const small::Vec3& goal, const r8::RangeSettings& range,
                       float arriveDistance) const;
    // Switches to the deferring behaviour where the mover stands and drops the path.
    void SwitchToDeferring();
    // Leaves custom-link mode: the deferring behaviour takes over at the jumping behaviour's
    // transform on the targeted area; the path and link references are dropped.
    void LeaveCustomLink();
    // Leaves custom-link mode straight into the pending move-in-direction goal, starting
    // from the jumping behaviour's transform (snapped onto the closest area when the target
    // has none).
    void LeaveCustomLinkMovingInDirection();
    // The area the agent stands on (null when off the graph).
    area::Area* CurrentArea() const;
    // Space-local facing requests (each first makes sure the mover is on the graph).
    void ApplyOrientInDirectionOfTravel();
    void ApplyOrientStrictlyInDirectionOfTravel();
    void ApplyOrientTowardsTargetPos(const small::Vec3& pos);
    void ApplyOrientInDirection(const small::Vec3& dir);
    void SetName(const char* name);  // replaces the heap copy of the debug name
    // Puppet mode: hand the client's motion to the puppet behaviour.
    void ApplyPuppetRot(const small::Vec4& rot);
    void ApplyPuppetPos(const small::Vec3& pos);
    // Custom-link mode: hand the client's link motion to the link behaviour.
    void ApplyCustomLinkRot(const small::Vec4& rot);
    void ApplyCustomLinkPos(const small::Vec3& pos);
    void ApplySwapToDefaultJump(const float* initialSpeed);
    // False in puppet mode; otherwise the linked position, when there is one.
    bool TryGetSurfaceNormal(small::Vec3* out) const;
    bool IsBlocked() const;
    // When this mover and `other` overlap (distance below the sum of their radii and
    // cushions) both get the same timer_2C8: the larger of the two while both move
    // normally, the system time scale otherwise.
    void SyncTimerWhenOverlapping(Mover& other);
    bool GetGoal(small3::GoalInfo* out) const;
    void TurnWalkerToEnd(const small::Vec3* forward);
    // Surface-slide notifications forwarded to the active behaviour (MoverBehaviour slots 10..13).
    bool CanEnterArea(const area::Area* area);
    void OnAreaChanged(const small::Vec3& oldPos, const void* oldArea, const small::Vec3& newPos,
                       const area::Area* newArea, const small::Vec3& edgeDir);
    void OnEdgeBlocked(const small::Vec3& outward);
    void OnCornerStop(const small::Vec3& a, const small::Vec3& b);
    // Mode 1 only: true when the +0x2F8 behaviour reports slot 29 and the active behaviour's
    // position is within 15 radii of the start position.
    bool IsNearStartInModeOne();
    // While a custom link is set up (link behaviour present and reporting slot 25): true,
    // and `out` (may be null) gets the link in space coordinates plus whether the mover is
    // in the link now.
    bool GetCustomLinkInfo(r23::LocalLinkSpec* out);

    // ---- stepping (NavMoverStep.cpp) ----------------------------------------------------
    static constexpr uint64_t kFlagFrozen = 1ull << 62;
    static constexpr uint64_t kFlagTranslationFrozen = 1ull << 61;
    static constexpr uint64_t kFlagHasGotoGoal = 1ull << 63;  // NOTE: set by ApplyGotoPos; never read here
    static constexpr uint64_t kFlagTurningToLink = 1ull << 60;  // stopped to face a custom link
    // Whether the mover is at rest (deferring, or a walker that stopped with its target in
    // its own area). Becoming at rest is added to the arrival history when the debug
    // option (or the mover's own flag, debugFlags_2B4 bit 1) records it.
    bool UpdateRestState();
    // Remaining path length to the current goal (the route state's PathLength).
    float PathDistanceToGoal();
    // Copies up to `maxCorners` upcoming path corners (space local) into `out`. While
    // jumping the start point is included and marked as a link corner of the current
    // custom link. False (out emptied) without a path.
    bool NextCorners(spatial::PodArray<r26::LocalCorner>& out, int32_t maxCorners);
    // How a walking mover stands towards the custom link it is heading for.
    enum LinkApproach : int32_t {
        kLinkNone = 0,          // not walking to a link, or not in reach yet
        kLinkFull = 1,          // stopped at the link but it has no room left
        kLinkWaiting = 2,       // stopped at the link
        kLinkReady = 3,         // in reach and facing the jump (or off the graph)
        kLinkMustTurn = 4,      // in reach but facing too far off the jump direction
    };
    LinkApproach LinkApproachState();
    // Takes the custom link the path reaches next: the jump goes from the walker's transform
    // at the link entry to the landing point on the area after the link (snapped to the
    // ground when the ground probe can measure it), facing along the jump.
    void StartCustomLinkJump(bool waiting);
    // Hands the walker its walk to the goal (or to the next custom link's entry).
    void StartWalking(const r8::RangeSettings& range);
    // Walks to `goal` within `range` (unless already there and not `force`d).
    void MoveToGoal(const small::Vec3& goal, const r8::RangeSettings& range, bool force);
    // Pieces of the step not ported yet (TODO stubs, see NavMoverStep.cpp).
    void ResolveObstacles(float dt);
    // Walks to this follower's slot next to `leader` (see FollowLeader in NavMoverStep.cpp).
    void FollowLeader(Mover* leader, bool force = false);
    // Goes to `goal` (clamped to sane coordinates) within `range`: records it as the goal
    // (kind 1), then walks there unless a custom link or puppet mode is in charge (the goal
    // then waits). A walk is restarted (forced) when the arrival settings got stricter.
    // Following stops; translation is unfrozen.
    void ApplyGotoPos(const small::Vec3& goal, const r8::RangeSettings& range, bool force);
    // The jump of a custom link is over: carry on from the landing transform.
    void FinishCustomLink();
    // Puts the mover at `pos` / `rot` (space local, rotation words in the client's order)
    // moving at `velocity`: a puppet just takes the transform; otherwise the mover re-attaches
    // to the graph there (on `area` when given), keeping its height unless snapping to the
    // graph is forced.
    void Teleport(const small::Vec3& pos, const small3::QuatWxyz& rot, const small::Vec3& velocity,
                  const area::Area* area);
    void ResumeAfterLink(const small3::Mat44& transform, const area::Area* area, const small::Vec3& velocity,
                         bool anyArea, bool keepHeight);
    // Destroys the held obstacle (or cancels its queued creation) and forgets the space; the
    // handle itself is kept.
    void ReleaseHeldObstacle();
    // ReleaseHeldObstacle, then drops the handle.
    void DropHeldObstacle();
    // Replaces the mover's tune with a validated copy of `tune` and applies it: repulsor
    // radii/type/flags, a plan layer switch (re-attaching to the closest area of the new layer,
    // or going off the graph when it is empty), the auto obstacle (released when switched
    // off), the ground probe (created, retimed or freed) and the route state's path spec,
    // flags and layer.
    void SetTune(const replay::MoverTune& tune);
    // Puppet mode: the client drives the mover's transform. Entering remembers the mode it
    // left (field_40C), drops the path and makes the repulsor body area-less with the puppet
    // bulk; leaving re-attaches to the graph (LeavePuppetMode) and resumes the goal given
    // while in puppet mode, else what the mover was doing before.
    void SetPuppetMode(bool enable);
    // Back from puppet mode: snaps the client's transform onto the closest area of the plan
    // layer (obstacles ignored when the tune lets puppets exit inside them), resumes there
    // in the deferring behaviour and gives the repulsor back its bulk and area.
    void LeavePuppetMode();
    // Re-applies a state saved with SaveGoalState (on a replacement mover): the goto / stop /
    // move-in-direction goal, the facing request, the freeze flags and puppet mode.
    void RestoreGoalState(const MoverGoalState& state);
    // Custom-link mode (the client animates the jump of a custom link). Enabling needs a
    // walking mover within the link's approach range of its entry (the link not full) or a
    // mover already jumping; false (reported) otherwise. Disabling finishes the link, or
    // resumes the goal given meanwhile.
    bool SetCustomLinkMode(bool enable);
};
// Public API (mover EnableCustomLinkMode): locked and logged Mover::SetCustomLinkMode.
bool MoverEnableCustomLinkMode(Mover* mover, bool enable);
// Public API (mover EnablePuppetMode): locked and logged Mover::SetPuppetMode.
void MoverEnablePuppetMode(Mover* mover, bool enable);
// Public API (mover TeleportToSpace): rebuilds the mover in place in `space` at the world pose
// pos / rot (same tune, flock and replay id), teleports it with `vel` (and onto `area` when it
// belongs to that space) and restores its goal state. Nothing happens when the space is gone.
void MoverTeleportToSpace(Mover* mover, const small3::SharedRef& space, const small::Vec3& pos,
                          const replay::Rotation& rot, const small::Vec3& vel, const spaces::AreaRef* area);
// Public API (mover SetTune): locked and logged Mover::SetTune.
void MoverSetTune(Mover* mover, const replay::MoverTune* tune);

// Locked API entry: logs the destruction for replay and destroys the mover.
// NOTE: with profiling enabled the original also times this call into a profiler slot.
void DestroyMover(Mover* mover);
// Public API (mover ReachedGoal): whether the mover has come to rest at its goal
// (Mover::UpdateRestState), logged for replay.
bool MoverReachedGoal(Mover* mover);
float MoverCalculatePathDistanceToGoal(Mover* mover);
// Public API (mover CalculateNextNCorners): up to `maxNumCorners` upcoming corners of the
// mover's path in world space (with counted link / area references); returns their count.
// Public API (mover Teleport): moves the mover to the world pose `pos` / `rot` with velocity
// `vel`, re-attaching on `area` when it names one.
void MoverTeleport(Mover* mover, const small::Vec3& pos, const replay::Rotation& rot, const small::Vec3& vel,
                   const spaces::AreaRef* area);
// Follow-the-leader helpers: a random point near the leader (each call advances the
// leader's random seed, replayIdCopy_2EC). `towards` is the leader's position minus
// `anchor`, normalised; the distance is drawn from [minDist, maxDist).
// Point `follower`'s position + distance along `towards` (reversed when the follower is
// closing in on the leader).
small::Vec3 FollowPointAlongLeaderAxis(refs::RefBlock* const& leader, const small::Vec3& anchor, Mover* follower,
                                       float maxDist, float minDist);
// Point `base` + distance along `towards` turned by up to 20 degrees either way about the
// world up vector.
small::Vec3 FollowPointInLeaderCone(refs::RefBlock* const& leader, const small::Vec3& anchor, const small::Vec3& base,
                                    float maxDist, float minDist);
namespace sap { struct Body; }
// Centre of the bounding box of `mover` and those of the `count` neighbour bodies whose
// movers follow the same leader (or, like `mover`, none); `members` receives how many
// movers the box covers (at least 1, the mover itself).
small::Vec3 FlockCentre(const Mover& mover, sap::Body* const* bodies, uint32_t count, uint32_t* members);
int32_t MoverCalculateNextNCorners(Mover* mover, int32_t maxNumCorners, r26::WorldCorner* outCorners);
// Sends the mover to the world position `goalPos` with the stop/orientation options of `spec`.
void MoverGotoPos(Mover* mover, const small::Vec3* goalPos, const replay::GotoPosSpec* spec, bool forceUpdate);
// Public API: creates a mover in `space` at the world pose `pos` / `rot`; null when the space
// is gone.
Mover* CreateMover(const small3::SharedRef& space, const small::Vec3& pos, const replay::Rotation& rot,
                   const replay::MoverTune& tune, uint32_t flockId);
// As MoverGotoPos; while an asynchronous step runs it only arms the arrival watch.
void MoverGotoPosAsync(Mover* mover, const small::Vec3* goalPos, const replay::GotoPosSpec* spec, bool forceUpdate);
// Public API (mover EnableRepulsor): turns the mover's repulsor body on or off.
void MoverEnableRepulsor(Mover* mover, bool enable);

// Movement state reported by the active behaviour; 0 when there is no mover, it is not
// attached to the nav graph (outside puppet mode), was created off the graph, is frozen
// (either way) or has no behaviour.
void QueryMoverPushable(const Mover* mover, sap::BodyState* out);

// Current position of a mover (the default vector for no mover).
small::Vec3 MoverGetPos(const Mover* mover);

// The mover around an agent (the agent is Mover::agent_138). NOTE: inlined pointer
// arithmetic in the original.
Mover& MoverOf(r23::BehaviourAgent& agent);
const Mover& MoverOf(const r23::BehaviourAgent& agent);

}  // namespace navpower
