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

namespace navpower::replay { struct StopSpec; struct MoveInDirectionSpec; }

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
    virtual void OrientTowardsTargetPos() {}                       // slot 5
    virtual void OrientInDirection() {}                            // slot 6
    virtual small::Vec3 Position() { return {}; }                  // slot 7
    virtual void GetTransform(small3::Mat44* out) { *out = {}; }   // slot 8
    virtual bool Slot10() { return false; }                        // NOTE: purpose unknown
    virtual void Slot11() {}                                       // NOTE: purpose unknown
    virtual void Slot12() {}                                       // NOTE: purpose unknown
    virtual void Slot13() {}                                       // NOTE: purpose unknown
    virtual small::Vec3 DesiredVelocity() { return {}; }           // slot 15 (space local)
    virtual void OnClientMotion() {}                               // slot 16
    virtual bool GetGoal(small3::GoalInfo*) { return false; }      // slot 17
    virtual void QueryMode(int32_t*) {}                            // slot 18
    // Puppet behaviour: the client's transform.
    virtual void SetPuppetPos(const small::Vec3&) {}               // slot 22
    virtual void SetPuppetRot(const small::Vec4&) {}               // slot 23
    // Move-in-direction behaviour:
    virtual void MoveInDirection(const small::Vec3&, float, const replay::MoveInDirectionSpec&) {}  // slot 22
    virtual bool IsFast() { return false; }                        // slot 23
    // Walker behaviour:
    virtual void Stop(const replay::StopSpec&) {}                  // slot 24
    virtual void SetTarget(void*) {}                               // slot 27
    // Jumping behaviour (custom links):
    virtual bool HasLinkInfo() { return false; }                   // slot 25 (NOTE: name inferred)
    virtual void SetCustomLinkPos(const small::Vec3&) {}           // slot 26
    virtual void SetCustomLinkRot(const small::Vec4&) {}           // slot 27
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
