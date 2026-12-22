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
namespace navpower::sap { struct BodyState; }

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
// the original vtables (this base's is 0x00F2C668); the defaults do nothing. The original
// base ends at slot 21: later slots belong to the concrete behaviours, which number theirs
// independently.
struct MoverBehaviour {
    // @func 0x00A77F9C MoverBehaviour::~MoverBehaviour
    // @func 0x00A77F60 MoverBehaviour::~MoverBehaviour  (deleting destructor)
    virtual ~MoverBehaviour() = default;
    static void operator delete(void* p) { small::FreeNavObject(p); }
    // Slot 2: name of the behaviour and its state, for the debug label.
    virtual const char* GetStateName() const = 0;
    // Facing requests (slots 3..6); the mover stores the request at +0x1A4 first.
    // @func 0x00A77E28 MoverBehaviour::OrientInDirectionOfTravel
    virtual void OrientInDirectionOfTravel() {}
    // @func 0x00A77E2C MoverBehaviour::OrientStrictlyInDirectionOfTravel
    virtual void OrientStrictlyInDirectionOfTravel() {}
    // @func 0x00A77E30 MoverBehaviour::OrientTowardsTargetPos
    virtual void OrientTowardsTargetPos(const small::Vec3&) {}     // world point
    // @func 0x00A77E34 MoverBehaviour::OrientInDirection
    virtual void OrientInDirection(const small::Vec3&) {}          // world direction
    virtual small::Vec3 Position() = 0;                            // slot 7
    virtual void GetTransform(small3::Mat44* out) = 0;             // slot 8
    // Slot 9: carry on from `transform` with `velocity` on `area` (after a custom link).
    virtual void ResumeAt(const small3::Mat44& transform, const small::Vec3& velocity, const area::Area* area) = 0;
    // Surface-slide notifications (slots 10..13), reached from SurfacePoint::SlideStep
    // through the agent's forwarder.
    // Slot 10: may the sliding point cross into `area`?
    virtual bool CanEnterArea(const area::Area* area) = 0;
    // Slot 11: the point moved from `oldPos` on `oldArea` to `newPos` on `newArea` across an
    // edge running along `edgeDir`.
    virtual void OnAreaChanged(const small::Vec3& oldPos, const void* oldArea, const small::Vec3& newPos,
                               const area::Area* newArea, const small::Vec3& edgeDir) = 0;
    // Slot 12: the point pushed against a blocking edge (`outward` = edge normal in plane).
    // @func 0x00A77E38 MoverBehaviour::OnEdgeBlocked
    virtual void OnEdgeBlocked(const small::Vec3&) {}
    // Slot 13: sliding along the border stopped in a corner between edge directions a and b.
    // @func 0x00A77E3C MoverBehaviour::OnCornerStop
    virtual void OnCornerStop(const small::Vec3&, const small::Vec3&) {}
    // Slot 14: advances the behaviour by `dt` seconds (Mover::Step).
    virtual void Update(float dt) = 0;
    // Slot 15: the velocity the behaviour wants (space local).
    // @func 0x00A77E40 MoverBehaviour::DesiredVelocity
    virtual small::Vec3 DesiredVelocity() { return small::g_defaultVector; }
    // Slot 16: the client moved the mover with `velocity` (space local; Mover::ApplyClientMotion).
    // @func 0x00A77E68 MoverBehaviour::OnClientMotion
    virtual void OnClientMotion(const small::Vec3&) {}
    // @func 0x00A77E6C MoverBehaviour::GetGoal
    virtual bool GetGoal(small3::GoalInfo*) { return false; }      // slot 17
    // Slot 18: how other bodies may push the mover (the mover's repulsor body state).
    // @func 0x00A77E74 MoverBehaviour::QueryPushable
    virtual void QueryPushable(sap::BodyState*) {}
    // Slot 19: re-reads the behaviour's cached position from its agent (the mover's post
    // step, before it moves the repulsor body). Only the walker caches one.
    // @func 0x00A77E78 MoverBehaviour::SyncPosition
    virtual void SyncPosition() {}
    // Slot 20: the behaviour's agent targets `point` on `area` (the jump ignores it).
    // @func 0x00A77E7C MoverBehaviour::SetTargetPoint
    virtual void SetTargetPoint(const small::Vec3&, r23::WeakTarget*) {}
    // Slot 21: debug drawing.
    // @func 0x00A77E80 MoverBehaviour::DebugDraw
    virtual void DebugDraw() {}
};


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
