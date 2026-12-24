// openTIT - Small actor classes of 0x001AA000-0x001B2000 whose own code is a
// handful of overrides (their destructors live in the helper range
// 0x0075xxxx). Names are descriptive; each gives its console vtable.
#pragma once

#include "sly/entity/ActorEntities.h"
#include "sly/entity/ActorDefs.h"

namespace sly::objects { struct InputMoverActorInstanceDesc; }
namespace ape { class ApeAnimScriptFloatVar; }

namespace sly::objects { struct PullHookActorInstanceDesc; }
namespace ape::world { struct ApeSkeletonBone; }
namespace sly::objects { struct ActorGroupInstanceDesc; struct DamageMoverActorInstanceDesc; struct ActorInstanceDesc; struct RollerActorInstanceDesc; struct SpringboardActorInstanceDesc; }
namespace ape { class ApeAnimScriptVar; }
namespace sly::camera { class CameraMode; }

namespace sly {
namespace entity {


// A group of member actors that react together (vtable 0x00B15310;
// destructor 0x00751314).
class ActorGroup : public ActorEntity {
public:
    // @func 0x00751314 ActorGroup::~ActorGroup
    // @func 0x0075140C ActorGroup::~ActorGroup (deleting)
    // @func 0x0075184C ActorGroup::~ActorGroup (thunk, +0x17C)
    // @func 0x00751638 ActorGroup::~ActorGroup (deleting thunk, +0x17C)
    // @func 0x00751750 ActorGroup::~ActorGroup (thunk, +0x180)
    // @func 0x00751520 ActorGroup::~ActorGroup (deleting thunk, +0x180)
    ~ActorGroup() override = default;
    // Takes every attached child as a member: back to state 0, its script
    // in the first slot state and its group variable cleared (0x001A990C).
    explicit ActorGroup(const objects::ActorGroupInstanceDesc& desc);
    // @func 0x001AA5E0 ActorGroup::Release
    bool Release(bool kill) override { return ActorEntity::Release(kill); }
    // A hurt member plays its second slot state and enters state 1.
    void HandleMessage(const EntityMessage& msg) override;   // slot 43
    // Slot 5: steps the members through states 1-3 by their times; once
    // enough members (field_1D4, all when negative) wait in state 2 the group
    // enters state 1 and reports it; the group leaves state 1 after its own
    // time.
    bool PostUpdate(float dt) override;
    // Slot 11: the group and every member back to their first state.
    void ResetState() override;
    void ForgetLostMembers();

    struct Member {
        Entity* entity;
        void* record;        // NOTE: its word +0x14 takes the group's counter
    };
    ape::ApeTArray<Member> members;      // 0x1A8
    // 0x1BC the group's own script variable 0xBBBC16FF, or null.
    ape::ApeAnimScriptVar* groupVar = nullptr;
    // Times (placement field_F0[0..3]): the group's state 1, then the
    // members' states 1, 2 and 3; each also becomes the value of the
    // variables when the next state starts.
    float stateTimes[4] = {};            // 0x1C0
    bool anyState = false;               // 0x1D0 members react in any state
    int32_t field_1D4 = -1;              // 0x1D4
};

// Counts hits from players (vtable 0x00B15550; destructor 0x00751AA4).
class DamageMoverActor : public ActorEntity {
public:
    // @func 0x00751AA4 DamageMoverActor::~DamageMoverActor
    // @func 0x00751B5C DamageMoverActor::~DamageMoverActor (deleting)
    // @func 0x00751E90 DamageMoverActor::~DamageMoverActor (thunk, +0x17C)
    // @func 0x00751D00 DamageMoverActor::~DamageMoverActor (deleting thunk, +0x17C)
    // @func 0x00751DD4 DamageMoverActor::~DamageMoverActor (thunk, +0x180)
    // @func 0x00751C2C DamageMoverActor::~DamageMoverActor (deleting thunk, +0x180)
    ~DamageMoverActor() override = default;
    // Placement values, the two script variables (cleared) and, as the key,
    // the body of the part the definition names (0x001AACEC).
    explicit DamageMoverActor(const objects::DamageMoverActorInstanceDesc& desc);
    // @func 0x001ABAF8 DamageMoverActor::Release
    bool Release(bool kill) override { return ActorEntity::Release(kill); }
    void HandleMessage(const EntityMessage& msg) override;   // slot 43
    void OnHitCategory4(EntityHitRecord& hit) override;      // slot 87
    // Slot 88: takes no damage; counts the player hits instead.
    bool Damage(float amount, Entity* source, uint32_t type) override;

    // Slot 5 (0x001ABB30): the actor post-update, then by state. 0: hits
    // since the last frame raise the target (field_1A8[1] each, up to
    // field_1A8[0]); without them it decays at field_1A8[3] per second.
    // NOTE: while counterFlags bit 29 is clear (no shielded hit) the target
    // is simply the maximum, as on the console. The count moves toward the
    // target at field_1A8[2] per second and shows on variable 0x3F5805D6
    // (as a ratio); the script hears when it starts (0xFF9E2141), empties
    // (0xA1089B95) and changes direction (0xB7FE9E32); with counterFlags
    // bit 31 a full target ends counting (0x42CAAF85, state 1). 1: the
    // count fills up, then variable 0xBBBC16FF takes field_1A8[4], the
    // script plays 0x217D75A4, the game records event 0x18 and state 2
    // follows. 2: after field_1A8[4] seconds the script plays 0xDF44A69D
    // and state 3 follows. Every frame the hits and bit 29 are cleared.
    bool PostUpdate(float dt) override;

    float field_1A8[5] = {};             // 0x1A8 placement field_F0: maximum, per hit, fill rate, decay rate, hold time
    ape::ApeAnimScriptVar* var1BC = nullptr;   // 0x1BC script variable 0xBBBC16FF
    ape::ApeAnimScriptVar* var1C0 = nullptr;   // 0x1C0 script variable 0x3F5805D6
    uint32_t hits = 0;                   // 0x1C4
    float count = 0.0f;                  // 0x1C8 shown count
    float targetCount = 0.0f;            // 0x1CC
    // 0x1D0 message argument that counts as a hit: the rigid body of the
    // definition's part (DamageMoverActorDef::field_144), 0 for none.
    uint32_t key = 0;
    uint32_t counterFlags = 0;           // 0x1D4 bit 30 shields projectiles of damage bit 5, bit 29 shielded one
};

// Waits for a named entity to be killed or picked up (vtable 0x00B15778;
// destructor 0x00751FD4).
class DispenserActor : public ActorEntity {
public:
    // @func 0x00751FD4 DispenserActor::~DispenserActor
    // @func 0x0075208C DispenserActor::~DispenserActor (deleting)
    // @func 0x007523C0 DispenserActor::~DispenserActor (thunk, +0x17C)
    // @func 0x00752230 DispenserActor::~DispenserActor (deleting thunk, +0x17C)
    // @func 0x00752304 DispenserActor::~DispenserActor (thunk, +0x180)
    // @func 0x0075215C DispenserActor::~DispenserActor (deleting thunk, +0x180)
    ~DispenserActor() override = default;
    // Waits (state 1) once the definition it watches for exists, else idles
    // in state 0 (0x001AC1E8).
    explicit DispenserActor(const objects::ActorInstanceDesc& desc);
    // @func 0x001ACA78 DispenserActor::Release
    bool Release(bool kill) override { return ActorEntity::Release(kill); }
    void HandleMessage(const EntityMessage& msg) override;   // slot 43
    // Slot 4 (0x001ACAA8): the actor update; while waiting (layer 0 state
    // 1): layer 1 state 0 spawns the watched definition where the actor
    // stands and attaches it (on the definition's part field_130), marks it
    // with class bit 16 (and 17 unless definition flag 30), sets variable
    // 0xBBBC16FF to the definition's time and plays 0xCF24AC3C (layer 1 ->
    // 1); layer 1 state 1, after that time, plays "OnDispenseEnd", clears class
    // bit 16 of a live watched entity, lets it go (unless definition flag
    // 31) and returns to state 0.
    bool Update(float dt) override;

    EntityDef* watchedDef = nullptr;     // 0x1A8 DispenserActorDef::field_134
    Entity* watched = nullptr;           // 0x1AC
    ape::ApeAnimScriptVar* var1B0 = nullptr;   // 0x1B0 script variable 0xBBBC16FF
};

// A roller a player turns by running on it; full, it plays a state and sends
// an event (vtable 0x00B15C20; destructor 0x007526AC).
class RollerActor : public ActorEntity {
public:
    // @func 0x007526AC RollerActor::~RollerActor
    // @func 0x00752764 RollerActor::~RollerActor (deleting)
    // @func 0x00752A98 RollerActor::~RollerActor (thunk, +0x17C)
    // @func 0x00752908 RollerActor::~RollerActor (deleting thunk, +0x17C)
    // @func 0x007529DC RollerActor::~RollerActor (thunk, +0x180)
    // @func 0x00752834 RollerActor::~RollerActor (deleting thunk, +0x180)
    ~RollerActor() override = default;
    // @func 0x001B06CC RollerActor::Release
    bool Release(bool kill) override { return ActorEntity::Release(kill); }
    void HandleMessage(const EntityMessage& msg) override;   // slot 43
    // The body of the part the definition names (flags_174 top byte) and
    // that part's +0x68 value, the placement values (0x001AF6A0).
    explicit RollerActor(const objects::RollerActorInstanceDesc& desc);

    bool Update(float dt) override;                          // slot 4
    // Slot 5: a player running on the part's body turns it about the
    // definition's direction, which fills the signal's progress (0x001B0AC0).
    bool PostUpdate(float dt) override;

    void* partBody = nullptr;            // 0x1A8
    // 0x1AC/0x1B0 the script's float variables, looked up on the first update.
    ape::ApeAnimScriptVar* progressVar = nullptr;   // 0x1AC
    ape::ApeAnimScriptVar* speedVar = nullptr;      // 0x1B0 turnSpeed / maxTurnSpeed
    float spinAngle = 0.0f;              // 0x1B4 radians the part has turned
    float turnSpeed = 0.0f;              // 0x1B8 radians per second, follows the runner
    float maxTurnSpeed = 3.4028235e38f;  // 0x1BC the part's field_60[2]
    float progress = 0.0f;               // 0x1C0 radians turned towards goalAngle
    float goalAngle = 0.0f;              // 0x1C4 placement field_F0[0] (radians)
    float windBackSpeed = 0.0f;          // 0x1C8 placement field_F0[1] (radians)
    float resetTimer = 0.0f;             // 0x1CC counts up to resetAfter
    float resetAfter = 0.0f;             // 0x1D0 placement field_F0[2]; cleared by the signal
    uint32_t signalFlags = 0;            // 0x1D4 bits 30/31 from the placement
};

// vtable 0x00B15E60 (destructor 0x00752CB0).
class PullHookActor : public ActorEntity {
public:
    // @func 0x00752CB0 PullHookActor::~PullHookActor
    // @func 0x00752D68 PullHookActor::~PullHookActor (deleting)
    // @func 0x0075309C PullHookActor::~PullHookActor (thunk, +0x17C)
    // @func 0x00752F0C PullHookActor::~PullHookActor (deleting thunk, +0x17C)
    // @func 0x00752FE0 PullHookActor::~PullHookActor (thunk, +0x180)
    // @func 0x00752E38 PullHookActor::~PullHookActor (deleting thunk, +0x180)
    ~PullHookActor() override = default;
    // @func 0x001B2A1C PullHookActor::Release
    bool Release(bool kill) override { return ActorEntity::Release(kill); }

    // An extending part: the definition names a spline (the rail riders
    // stand on) and two anchors (bones of the actor's skeleton or objects
    // below it). The second anchor slides away from the first along the line
    // between them while riders are on the rail, and back when they leave.
    // NOTE: the class name and the "rail" reading are inferred from the
    // character rail query; the script state names are unknown.
    // Placement values, anchors and direction (0x001B1990).
    explicit PullHookActor(const objects::PullHookActorInstanceDesc& desc);
    // Slot 4: resolves the spline once, then the rider logic.
    bool Update(float dt) override;
    // Slot 5: moves the extent toward the end it is heading for and poses
    // the sliding anchor.
    bool PostUpdate(float dt) override;
    // Position of the fixed anchor (zero without one) (0x001B18A0).
    ape::Vec3 AnchorPosition() const;
    // Riders arriving and leaving start the extension or the retraction
    // (0x001B2A48).
    void UpdateRiders(float dt);
    // Poses the sliding bone at the frame (0x001B3420); queued from
    // PostUpdate as a world callback (0x001B37C0).
    void PoseEndBone();
    static void PoseEndBoneCallback(void* unused, Entity* actor);

    enum : uint32_t {
        kFlag_Extending     = 0x80000000u,   // heading for maxExtent
        kFlag_SplinePending = 0x40000000u,   // the spline is looked up on the next update
    };
    ape::Matrix34 frame;                     // 0x1B0 the sliding anchor's frame
    ape::Vec3 direction{};                   // 0x1F0 unit vector from the fixed anchor
    void* spline = nullptr;                  // 0x200 rail spline instance
    ape::world::ApeObj* anchorObject = nullptr;          // 0x204
    ape::world::ApeSkeletonBone* anchorParentBone = nullptr;   // 0x208
    ape::world::ApeSkeletonBone* anchorBone = nullptr;   // 0x20C
    ape::world::ApeObj* endObject = nullptr;             // 0x210
    ape::world::ApeSkeletonBone* endParentBone = nullptr;      // 0x214
    ape::world::ApeSkeletonBone* endBone = nullptr;      // 0x218
    float minExtent = 0.0f;                  // 0x21C
    float extent = 0.0f;                     // 0x220 distance of the sliding anchor
    float maxExtent = 0.0f;                  // 0x224
    float extendRate = 0.0f;                 // 0x228 units per second
    float retractRate = 0.0f;                // 0x22C units per second
    float delay = 0.0f;                      // 0x230 seconds before extending from rest
    float delayTimer = 0.0f;                 // 0x234
    uint32_t railFlags = 0;                  // 0x238
};

// Actor holding an object in an anim script variable (vtable 0x00B16438;
// destructor 0x00753C08).
class SpringboardActor : public ActorEntity {
public:
    // @func 0x00753C08 SpringboardActor::~SpringboardActor
    // @func 0x00753CC0 SpringboardActor::~SpringboardActor (deleting)
    // @func 0x00753FF4 SpringboardActor::~SpringboardActor (thunk, +0x17C)
    // @func 0x00753E64 SpringboardActor::~SpringboardActor (deleting thunk, +0x17C)
    // @func 0x00753F38 SpringboardActor::~SpringboardActor (thunk, +0x180)
    // @func 0x00753D90 SpringboardActor::~SpringboardActor (deleting thunk, +0x180)
    ~SpringboardActor() override = default;
    // Drops the script's held object and plays the release state.
    void HandleMessage(const EntityMessage& msg) override;   // slot 43
    // Only player interaction, and only in physics state kActorPhys_Enter.
    bool CanInteractWith(Entity* other, int kind, float* priority = nullptr) override;  // slot 76
    // Slot 4: while its bodies are in the world and interactive
    // (kActorPhys_Enter / kActorPhys_Active), every living player standing on
    // part 0 is thrown along the actor's Y axis turned by the
    // Euler angles field_1B0 at speed launchVel, with the jump clip and its
    // air state; field_1C4 >= 0 also gives the time to rise that high. The
    // script holds the player and plays the launch state (0x001BE078).
    bool Update(float dt) override;
    // Placement values, the definition's where the placement gives none
    // (inline in the spawn 0x001BDAE8).
    explicit SpringboardActor(const objects::SpringboardActorInstanceDesc& desc);

    ape::Vec3 field_1B0{};               // 0x1B0 (zero: SpringboardActorDef::field_140)
    float launchVel = -1.0f;             // 0x1C0 (negative: SpringboardActorDef::launchVel)
    float field_1C4 = -1.0f;             // 0x1C4
    bool field_1C8[3] = {};              // 0x1C8
};

// Input mover (vtable 0x00B17990, destructor 0x00756154; class flag 1 of
// +0xC8); the definition element is "InputMover".
class InputMoverActor : public ActorEntity {
public:
    // The placement's vectors, values and control block; 2 pi, nothing else
    // yet; state 0 (0x001D5C14).
    explicit InputMoverActor(const objects::InputMoverActorInstanceDesc& desc);
    // @func 0x00756154 InputMoverActor::~InputMoverActor
    // @func 0x0075620C InputMoverActor::~InputMoverActor (deleting)
    // @func 0x00756540 InputMoverActor::~InputMoverActor (thunk, +0x17C)
    // @func 0x007563B0 InputMoverActor::~InputMoverActor (deleting thunk, +0x17C)
    // @func 0x00756484 InputMoverActor::~InputMoverActor (thunk, +0x180)
    // @func 0x007562DC InputMoverActor::~InputMoverActor (deleting thunk, +0x180)
    ~InputMoverActor() override = default;
    bool Release(bool kill) override;                 // slot 10
    // Slot 11: back to state 1, offering nothing.
    void ResetState() override;
    // The user stops using the mover (0x001D81F0): the two are detached, the
    // mover's camera goes (flags bits 30-31: 2 the animated camera of the
    // game camera, 1 an own mode, blending over field_1E0[2], or [3] when
    // `held`), the HUD element comes back, and the mover enters state 7
    // (held, script state 0x04A4252F) or state 8 (let go, 0x960A0FCF, the
    // interaction withdrawn with definition flag 25).
    void StopUsing(bool held);
    // Sets the input points (a fraction of the maximum when `scaled`) and
    // shows the fill ratio on the meter.
    void SetPoints(float points, bool scaled);
    // In button mode, replaces the buttons to press (0x001DBA44).
    void SetPressButtons(uint32_t buttons);
    // Slot 64: the user lets go: the two are detached (the user from the
    // mover, or with definition flag 26 the mover from the user), the user's
    // component 0x0D is switched off (its state kept in flag bit 28); before
    // state 5 the mover enters state 5 and its script the "released" state
    // (through "OnResetDone" from 0x04A4252F), flag bit 27 records `completed`;
    // the definition's HUD element is shown again (0x001DB784).
    void InteractionEnd(bool completed) override;
    // Slot 63: `user` takes hold of the mover (0x001DAAF8). A missing or dead
    // user drops it (StopUsing(false)). Otherwise the mover's camera comes on
    // (kind 2: the game camera's animated camera, kind 1: an own fixed view
    // at field_1C0/field_1D0 relative to the mover), the script variables
    // 0x4AB4CC17 (the user's object) and 0x55420520 (the user's side, x in
    // the mover's space) are set, and the two are attached (the user to the
    // mover with definition flag 26, else the mover to the user). With a
    // positive definition blend time (field_1A0) the attachment starts where
    // the user stands and state 2 blends it to the definition's offset and
    // rotation; otherwise state 3 snaps it there.
    bool InteractionBegin(Entity* user) override;

    // State data of layer 0 while the attachment blends in (state 2).
    struct AttachBlend {
        ape::Vec4 fromRotation;          // +0x00 the user's rotation relative to the mover
        ape::Vec4 toRotation;            // +0x10 definition rotation (field_160)
        ape::Vec4 fromOffset;            // +0x20 the user's position relative to the mover
        ape::Vec4 toOffset;              // +0x30 definition offset (field_150)
    };

    // The input points run down at the control's rate (field_08 per
    // second); once empty a held mover's script goes to the drained state
    // (through "OnResetDone"). The meter shows the fill ratio and the script
    // steps a frame (0x001D85C0).
    void DrainPoints(float dt);
    // Stick mode: without the control's stick flags 30/29 a full mover is
    // done: the user's component 0x0D goes off (its state kept in flags25C
    // bit 28), state 6, the HUD element shows and the script reaches the
    // filled state (through "OnResetDone"); otherwise the points drain
    // (0x001DA010).
    void UpdateStickFill(float dt);
    // The meter shows the fill ratio and the script steps a frame.
    void ShowFill();
    // Crank mode (control mode 3, 0x001D8718): the user turns a stick
    // (flags18 bit 31: the right one) round and round. The script goes
    // through grab (0xE11E8E77) -> turning (0xF9D49679) -> a full turn
    // (0xE8220A8C, worth field_14 points) -> 0x9BE2000E, and back through
    // release (0x28E81406 -> 0x8F32BC88) when the stick is let go (below
    // rangeSq); each step waits for the user's animation to end. Turns
    // count in the direction of flags18 bit 30 (backward turns only undo
    // forward progress). The shown points follow the target points at the
    // control's rate; once full (unless flags40 bit 30) the user lets go
    // as at the end of the interaction, the script plays 0x9A6EDC18, the
    // mover enters state 6 (filled) or with flags40 bit 29 state 5
    // (released) and the definition's HUD element comes back.
    void UpdateCrank(float dt);
    // Zone mode (control mode 2, 0x001D9028): the user swings one pad axis
    // (stick.stick) between zones: low (<= -values[0]), high (>= values[0])
    // and centre (|axis| < values[1]). After the stick has stayed in its
    // zone for that zone's hold time (values[5..7]) and no cooldown runs,
    // a move counts: after a high one, low or centre; otherwise high. The
    // zone reached becomes the target zone, starts its cooldown
    // (values[2..4], shown on the timer meter), plays its script state
    // (0xA1420B94 / 0xE8AB6CD4 / 0xCDF9F986) and adds its points
    // (values[8..10]). When the cooldown ends the script prompts the next
    // move (0xD38A3D16 / 0x98E0FE56 / 0xE5D5E208). Points then follow as
    // in crank mode (see StepPoints).
    void UpdateStickZones(float dt);
    // The shown points follow the target points at the control's rate and
    // the meter shows them; once full (unless flags40 bit 30) the user lets
    // go, the script plays 0x9A6EDC18 and the mover enters state 6 (filled)
    // or with flags40 bit 29 state 5 (released), and the definition's HUD
    // element comes back (shared by the crank and zone modes).
    void StepPoints(float dt);
    // Press mode (control mode 1, 0x001D9908): the control's buttons pressed
    // this frame add field_14 to the target points (with a repeat time
    // field_20 > 0 only every field_20 seconds), otherwise the target
    // drains at field_18 per second; the script shows press (0x22EE39B2) /
    // idle (0x53B53EE4). The shown points follow at the control's rate; at
    // zero the script shows 0x53BAE19A and after field_1C seconds empty the
    // user lets go (StopUsing(true)) or, with flags24 bit 31, the mover is
    // released (state 5); full: the user lets go and the mover is filled
    // (state 6).
    void UpdatePress(float dt);
    // Slot 4 (0x001DA2A0): the actor update, then by state: 0 binds the
    // script's meters ("InputPercent" fill, 0xBBBC16FF timer) and goes to 1
    // (script 0x9746AC9A); 1 waits to be used (UpdateStickFill); 2 blends
    // the attachment in over the definition's field_1A0 (eased) then 3
    // (script 0xE204C307); 3, once the user's animation ends (unless
    // definition flag 31), shows the HUD prompt, starts the control mode
    // (script 0xBFAFECA8) and goes to 4; 4 runs the mode (press, zones or
    // crank); 5 (released) drains the points and, once the user's
    // animation ends (unless definition flag 29 or flag bit 27), gives the
    // user back its component 0x0D and lets go (held); 6 (filled) likewise
    // after the animation (unless definition flag 30), let go; 7 returns
    // to 1 and resets the interaction.
    bool Update(float dt) override;
    // Enters the script state `wanted` (through "OnResetDone" when held).
    void EnterScriptState(uint32_t wanted);

    // The control's first value is the maximum of input points.
    float MaxPoints() const { return control.field_00; }

    // Zone mode (control mode 2).
    float zoneCooldown = 0.0f;           // 0x1A8 time before the next zone counts
    int32_t targetZone = 0;              // 0x1AC zone reached last (1 low, 2 high, 3 centre)
    float zoneHoldTime = 0.0f;           // 0x1B0 time the stick still has to stay in its zone
    int32_t stickZone = 0;               // 0x1B4 zone the stick is in
    ape::Vec3 field_1C0{};               // 0x1C0 placement vector
    ape::Vec3 field_1D0{};               // 0x1D0 placement vector
    float field_1E0[4] = {};             // 0x1E0 placement values ([2]/[3] camera blend times)
    InputMoverControl control;           // 0x1F0
    camera::CameraMode* cameraMode = nullptr;     // 0x234 own camera mode (kind 1)
    camera::CameraMode* animCameraMode = nullptr; // 0x238 game camera mode used with kind 2
    ape::ApeAnimScriptFloatVar* meter = nullptr;       // 0x240 script variable "InputPercent": fill ratio
    ape::ApeAnimScriptFloatVar* timerMeter = nullptr;  // 0x244 script variable 0xBBBC16FF: zone cooldown
    float points = 0.0f;                 // 0x248 shown points (follow shownPoints at the control's rate in crank mode)
    float shownPoints = 0.0f;            // 0x24C target points
    uint32_t scriptState = 0;            // 0x250 last state handed to the anim script
    float field_254 = 6.2831855f;        // 0x254 crank mode: last stick angle (2 pi: none yet)
    float field_258 = 0.0f;              // 0x258 crank mode: angle turned since the last full turn
    uint32_t flags25C = 0;               // 0x25C bits 30/31 from the placement
    float pressTimer = 0.0f;             // 0x260 press mode: time before the next press counts
};

} // namespace entity
} // namespace sly
