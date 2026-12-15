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

namespace navpower::api {
using navpower::Space;
struct FollowerList;
}  // namespace navpower::api

namespace navpower {

// Interface of the mover's behaviour objects (+0x2FC..+0x30C). Only the slots the mover
// calls are declared; slot numbers are those of the original vtable.
struct MoverBehaviour {
    virtual ~MoverBehaviour() = default;
    virtual small::Vec3 Position() = 0;                            // slot 7
    virtual bool Slot10() = 0;                                     // NOTE: purpose unknown
    virtual void Slot11() = 0;                                     // NOTE: purpose unknown
    virtual void Slot12() = 0;                                     // NOTE: purpose unknown
    virtual void Slot13() = 0;                                     // NOTE: purpose unknown
    virtual small::Vec3 DesiredVelocity() = 0;                     // slot 15 (space local)
    virtual void OnClientMotion() = 0;                             // slot 16
    virtual bool GetGoal(small3::GoalInfo* out) = 0;               // slot 17
    virtual void QueryMode(int32_t* out) = 0;                      // slot 18
    virtual bool IsFast() = 0;                                     // slot 23
    virtual bool HasLinkInfo() = 0;                                // slot 25 (NOTE: name inferred)
    virtual void SetCustomLinkPos(const small::Vec3& pos) = 0;     // slot 26
    virtual void SetCustomLinkRot(const small::Vec4& rot) = 0;     // slot 27
    virtual bool IsInCustomLink() = 0;                             // slot 29
    // slot 30: leave custom-link mode through the default jump (speed may be null)
    virtual void SwapToDefaultJump(const float* initialSpeed) = 0;
};

// Client motion source of puppet mode (+0x308).
struct PuppetBehaviour {
    virtual ~PuppetBehaviour() = default;
    virtual small::Vec3 GetPosition() = 0;                     // slot 7
    virtual void SetPuppetPos(const small::Vec3& pos) = 0;     // slot 22
    virtual void SetPuppetRot(const small::Vec4& rot) = 0;     // slot 23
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

struct Mover {
    ~Mover();
    static void operator delete(void* p);
    // ---- header ----------------------------------------------------------------------
    uint32_t field_4 = 0;
    uint32_t secondaryRefs_C = 1;            // count of the secondary (handle) base
    api::Space* space_10 = nullptr;
    bool createdOffGraph_14 = false;         // set when no area was found at creation
    replay::MoverTune tune_18{};             // private copy of the client's tune

    // ---- agent base (0x138..0x2F4) ---------------------------------------------------
    const replay::MoverTune* tune_13C = nullptr;  // = &tune_18 (the agent base's view)
    uint32_t replayId_140 = 0;
    small2::LinkedPosition linked_148{};     // nav graph attachment (area + position)
    small::Vec3 pos_14C{};                   // current position (space local)
    Mover* self_194 = nullptr;
    r13::LinkTraversal* link_198 = nullptr;  // link being traversed, if any
    r13::ParamCache* params_19C = nullptr;
    uint32_t flockId_1A0 = 0;
    struct TurnRate {               // +0x1B4: turning speed (radians per second)
        float current_10 = 0;       // NOTE: read by 0x0068A8C4
        float target_18 = 0;        // NOTE: written by 0x0068A8CC
    } turnRate_1B4;
    // Follow-the-leader state (reset by StopFollowing).
    float followFrame_288[4] = {0, 0, 1, 0};
    int32_t followSlot_298 = -1;
    refs::RefBlock* leader_2A0 = nullptr;    // counted reference to the leader mover
    float followWeight_2A4 = 1.0f;
    small::Vec3 followOffset_2A8{};
    float speedX_2B8 = 0;
    float slowTime_2BC = 0;
    float timer_2C8 = 0;  // NOTE: kept in step between overlapping movers; purpose unknown
    small::Vec3 externalForce_2CC{};
    float speed_2D8 = 0;
    bool forceClientMotion_2E8 = false;
    bool skidTurnAllowed_2E9 = false;
    uint32_t replayIdCopy_2EC = 0;
    const replay::MoverTune* activeTune_2F0 = nullptr;  // = &tune_18

    // ---- behaviours --------------------------------------------------------------------
    int32_t mode_2F4 = kMoverModeNormal;
    small3::TargetListener* listener_2F8 = nullptr;
    MoverBehaviour* speedPolicy_2FC = nullptr;   // optional "is moving fast" override
    MoverBehaviour* customLink_300 = nullptr;    // link traversal behaviour (custom-link mode)
    MoverBehaviour* defaultBehaviour_304 = nullptr;
    PuppetBehaviour* puppet_308 = nullptr;       // client motion source in puppet mode
    MoverBehaviour* behaviour_30C = nullptr;     // active behaviour
    char* debugName_310 = nullptr;           // heap copy of the client's debug name
    uint32_t field_314 = 0, field_318 = 0, field_31C = 0;

    // ---- positions / settings -----------------------------------------------------------
    small::Vec3 startPos_320{}, lastPos_32C{}, prevPos_338{}, field_344{};
    int32_t field_350 = 3;
    small::Vec3 field_354{}, field_360{};
    r8::RangeSettings range_36C{};
    uint64_t flags_388 = 0;  // bit 61 translation frozen, bit 62 frozen; top 4 bits cleared
    bool field_38C = false;
    small::Vec3 field_390{};
    r8::RangeSettings range_39C{};
    bool field_3B8 = false;
    uint32_t field_3BC = 0;
    small::Vec3 field_3C0{};
    float field_3CC = 0;
    bool field_3D0 = false;
    uint32_t field_3D4 = 0;
    r8::RangeSettings range_3D8{};
    small::TripleBytes flags_3F4{}, flags_3F7{};
    r8::SpeedSettings speed_3FC{};
    bool field_408 = false, field_409 = false;
    uint32_t field_40C = 0;
    CustomLinkSpec customLink_410{};
    small::Vec3 field_434{};
    small::Vec3 velocity_440{};
    float overrideColor_44C[4] = {};
    float rotation_45C[4] = {};              // creation rotation (w, x, y, z)
    uint32_t field_46C = 0;
    bool field_470 = false;
    uint32_t field_474 = 0, field_478 = 0, field_47C = 0, field_480 = 0;
    small::Vec3 desiredVel_484{};  // last desired velocity handed out (space local)
    small::Vec3 clientVel_490{};   // last client motion velocity (space local)
    float field_49C = 0;
    uint32_t field_4A0 = 0;
    small::Vec3 field_4A4{};
    bool field_4B0 = false;
    uint32_t field_4B4 = 0;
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

    void SetDebugName(const char* name);
    // Client motion mode: the client reports the velocity and turn speed (degrees per
    // second) it actually used. Ignored unless the tune enables client motion.
    void ApplyClientMotion(const small::Vec3& worldVel, float rotSpeedDegrees);
    // The behaviour's desired velocity (world) and turn speed (degrees per second).
    void GetDesiredMotion(replay::DesiredMotion* out);

    // ---- internal (space-local) operations ----------------------------------------------
    void SetName(const char* name);  // replaces the heap copy of the debug name
    // Puppet mode: hand the client's motion to the puppet behaviour.
    void ApplyPuppetRot(const small::Vec4& rot);
    void ApplyPuppetPos(const small::Vec3& pos);
    // Custom-link mode: hand the client's link motion to the link behaviour.
    void ApplyCustomLinkRot(const small::Vec4& rot);
    void ApplyCustomLinkPos(const small::Vec3& pos);
    void ApplySwapToDefaultJump(const float* initialSpeed);
    // False in puppet mode; otherwise the linked position, when there is one.
    bool TryGetLinkedPosition(small::Vec3* out) const;
    bool IsFast() const;
    // When this mover and `other` overlap (distance below the sum of their radii and
    // cushions) both get the same timer_2C8: the larger of the two while both move
    // normally, the system time scale otherwise.
    void SyncTimerWhenOverlapping(Mover& other);
    bool GetGoal(small3::GoalInfo* out) const;
    void NotifyTarget(void* target);
    // Forwarders to the active behaviour (NOTE: purpose unknown, named by vtable slot).
    bool ForwardSlot10();
    void ForwardSlot11();
    void ForwardSlot12();
    void ForwardSlot13();
    // Mode 1 only: true when the +0x2F8 behaviour reports slot 29 and the active behaviour's
    // position is within 15 radii of the start position.
    bool IsNearStartInModeOne();
    // While a custom link is set up (link behaviour present and reporting slot 25): true,
    // and `out` (may be null) gets the link in space coordinates plus whether the mover is
    // in the link now.
    bool GetCustomLinkInfo(r23::LocalLinkSpec* out);
};

// Locked API entry: logs the destruction for replay and destroys the mover.
// NOTE: with profiling enabled the original also times this call into a profiler slot.
void DestroyMover(Mover* mover);

// Movement state reported by the active behaviour; 0 when there is no mover, it is not
// attached to the nav graph (outside puppet mode), was created off the graph, is frozen
// (either way) or has no behaviour.
void QueryMoverMode(const Mover* mover, int32_t* out);

// Current position of a mover (the default vector for no mover).
small::Vec3 MoverGetPos(const Mover* mover);

}  // namespace navpower
