// Interfaces and small types shared by the NavPower mover and its behaviours. Split out of
// NavMover.h so headers that only need these do not need the full mover layout.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSpaces.h"

namespace navpower::api {
using navpower::Space;
struct FollowerList;
}  // namespace navpower::api

namespace navpower::area { struct Area; }
namespace navpower::replay { struct StopSpec; struct MoveInDirectionSpec; }
namespace navpower::r8 { struct RangeSettings; }
namespace navpower::r23 { struct WeakTarget; }

namespace navpower {
// Goal handed to the walker when the mover starts walking (walker vtable slot 23; built by
// Mover::StartWalking). The walker heads for the segment (a point when both ends agree),
// optionally turning to `faceDir` once there.
struct WalkGoal {
    small::Vec3 from_0{}, to_C{};          // segment to reach (custom link entry, or the goal point)
    bool face_18 = false;                  // turn to faceDir_1C at the end
    small::Vec3 faceDir_1C{};
    float faceToleranceDegrees_28 = 180.0f;  // facing accepted within this angle
    bool atLinkAlready_2C = false;         // NOTE: copy of the range's flag_18, or set when the
                                           // mover already stands in the link's start area
};
}  // namespace navpower

namespace navpower {

// Common interface of the mover's behaviour objects (walker, move-in-direction, jumping,
// deferring and puppet; see r23::BehaviourSlots at Mover +0x2F4). Slot numbers are those of
// the original vtables. The defaults do nothing: NOTE: the per-behaviour overrides are not
// ported yet, so each concrete behaviour currently answers with these defaults.
struct MoverBehaviour {
    virtual ~MoverBehaviour() = default;
    // Facing requests (slots 3..6); the mover stores the request at +0x1A4 first.
    virtual void OrientInDirectionOfTravel() {}                    // slot 3
    virtual void OrientStrictlyInDirectionOfTravel() {}            // slot 4
    virtual void OrientTowardsTargetPos(const small::Vec3&) {}     // slot 5 (world point)
    virtual void OrientInDirection(const small::Vec3&) {}          // slot 6 (world direction)
    virtual small::Vec3 Position() { return {}; }                  // slot 7
    virtual void GetTransform(small3::Mat44* out) { *out = {}; }   // slot 8
    // Slot 9: carry on from `transform` with `velocity` on `area` (after a custom link).
    // The walker's, move-in-direction's and jumping behaviour's are empty.
    virtual void ResumeAt(const small3::Mat44&, const small::Vec3&, const area::Area*) {}
    // Surface-slide notifications (slots 10..13), reached from SurfacePoint::SlideStep
    // through the agent's forwarder.
    // Slot 10: may the sliding point cross into `area`?
    virtual bool CanEnterArea(const area::Area*) { return false; }
    // Slot 11: the point moved from `oldPos` on `oldArea` to `newPos` on `newArea` across an
    // edge running along `edgeDir`.
    virtual void OnAreaChanged(const small::Vec3&, const void*, const small::Vec3&,
                               const area::Area*, const small::Vec3&) {}
    // Slot 12: the point pushed against a blocking edge (`outward` = edge normal in plane).
    virtual void OnEdgeBlocked(const small::Vec3&) {}
    // Slot 13: sliding along the border stopped in a corner between edge directions a and b.
    virtual void OnCornerStop(const small::Vec3&, const small::Vec3&) {}
    // Slot 14: advances the behaviour by `dt` seconds (Mover::Step).
    virtual void Update(float) {}
    virtual small::Vec3 DesiredVelocity() { return {}; }           // slot 15 (space local)
    virtual void OnClientMotion() {}                               // slot 16
    virtual bool GetGoal(small3::GoalInfo*) { return false; }      // slot 17
    virtual void QueryMode(int32_t*) {}                            // slot 18
    // Slot 19: re-reads the behaviour's cached position from its agent (the mover's post
    // step, before it moves the repulsor body). Only the walker caches one.
    virtual void SyncPosition() {}
    // Slot 20: the behaviour's agent targets `point` on `area` (the jump ignores it).
    virtual void SetTargetPoint(const small::Vec3&, r23::WeakTarget*) {}
    // Puppet behaviour: the client's transform.
    virtual void SetPuppetPos(const small::Vec3&) {}               // slot 22
    virtual void SetPuppetRot(const small::Vec4&) {}               // slot 23
    // Move-in-direction behaviour:
    virtual void MoveInDirection(const small::Vec3&, float, const replay::MoveInDirectionSpec&) {}  // slot 22
    virtual bool IsFast() { return false; }                        // slot 23
    // Walker behaviour:
    virtual void Stop(const replay::StopSpec&) {}                  // slot 24
    // Slot 23: start walking to `goal` with `range` as the arrival settings.
    virtual void SetWalkGoal(const WalkGoal&, const r8::RangeSettings&) {}
    // Slot 25: the walker came to rest at the end of its walk (NOTE: name inferred from the
    // custom link approach, which waits for it).
    virtual bool HasStopped() { return false; }
    // Slot 26: the walker has no walk going on (state 0).
    virtual bool IsIdle() { return false; }
    // Slot 28: steering preparation before the step (Mover::PrepareStep).
    virtual void PrepareStep(float) {}
    // Puppet behaviour: the mover's repulsor body was pushed (velocity, time step).
    virtual void OnRepulsorMove(const small::Vec3&, float) {}      // slot 24
    virtual void SetTarget(void*) {}                               // slot 27
    // Jumping behaviour (custom links):
    virtual bool HasLinkInfo() { return false; }                   // slot 25 (NOTE: name inferred)
    virtual bool HasLanded() { return false; }                     // slot 23: the flight is over
    virtual void SetCustomLinkPos(const small::Vec3&) {}           // slot 26
    virtual void SetCustomLinkRot(const small::Vec4&) {}           // slot 27
    // slot 28: client-driven custom-link mode on/off (the jump waits for the client)
    virtual void SetCustomLinkMode(bool) {}
    virtual bool IsInCustomLink() { return false; }                // slot 29
    // slot 30: leave custom-link mode through the default jump (speed may be null)
    virtual void SwapToDefaultJump(const float*) {}
};
using PuppetBehaviour = MoverBehaviour;

// Facing request kept at Mover +0x1A4 (with its point or direction at +0x1A8).
enum MoverFacing : int32_t {
    kFaceDirectionOfTravel = 0,
    kFaceStrictlyDirectionOfTravel = 1,
    kFaceTargetPos = 2,
    kFaceDirection = 3,
};

// Arrival history record (Mover +0x474, debug only): where the mover came to rest, where it
// started from, whether it was stopping, and how long ago (seconds, grown every step).
struct ArrivalRecord {
    small::Vec3 position_0{};
    small::Vec3 start_C{};
    bool wasStopping_18 = false;
    float age_1C = 0;
};

// Movement modes stored at +0x2F4.
enum MoverMode : int32_t {
    kMoverModeNormal = 0,
    kMoverModeCustomLink = 3,
    kMoverModePuppet = 4,
};

// Custom link description as the client passes it (world space, handles); the mover keeps
// one at +0x410.
struct CustomLinkSpec {
    refs::ObjectWithBlock* const* object_0 = nullptr;  // handle of the link's user object
    small::Vec3 start_4{};
    small::Vec3 end_10{};
    spaces::Trackable* const* startArea_1C = nullptr;   // area handles (may be null)
    spaces::Trackable* const* endArea_20 = nullptr;
};
namespace r23 { struct LocalLinkSpec; }

}  // namespace navpower
