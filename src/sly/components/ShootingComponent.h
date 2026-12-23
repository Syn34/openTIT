// openTIT - <Shooting> component (type 0x25, vtable 0x00B1D070, 0x2D0 bytes;
// constructor 0x00253390, members 0x002C2378-0x002CB8A0).
//
// The aim-and-shoot mode of the playable characters (Bentley's crossbow and
// the other ranged gadgets): while aiming, an over-the-shoulder camera mode
// is pushed, the right stick turns the aim direction (slowed down on a
// target), the spine bones of the character are bent towards it and an
// optional lock-on picks the best target in front of the camera through a
// private targeting component. Shots follow the stance's shooting attacks
// (windup, active and follow-through phases with their animations); every
// shot starts the firing machine, which launches the projectile of the
// selected shot kind (normal, charged, upgraded) and spaces the shots by
// the kind's rate. The charged "super shot" hits its target directly
// through the camera's line of sight. Crack-shot markers (an effect over
// marked entities) and the kill counter of the crack-shot award belong to
// the same component.
//
// On the console the component derives from both the entity component and
// the gameplay state machine (base at +0x18, vtable 0x00B1D0BC) whose
// messages drive the aim states; the port keeps that machine as a member.
#pragma once

#include "sly/components/ComponentDescs2.h"
#include "sly/entity/Entity.h"
#include "sly/gameplay/StateMachine.h"

#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; }
namespace ape::world { class ApeObj; class ApeDef; struct ApeLocator; }
namespace sly::camera { class ShoulderCameraMode; }
namespace sly::hud { class HudObject; }

namespace sly {
namespace components {

class ShootingAttack;
class TargetingComponent;

class ShootingComponent : public entity::EntityComponent {
public:
    // The aim state machine is in the super shot state (2).
    // @func 0x0074E6CC ShootingComponent::InSuperShot
    bool InSuperShot() const { return aim.GetState(0) == 2; }
    // Current aim direction (+0xD0), xyz.
    // @func 0x0074D01C ShootingComponent::AimDirection
    ape::Vec3 AimDirection() const { return {aimDirection.x, aimDirection.y, aimDirection.z, 0.0f}; }
    using Message = gameplay::StateMachine::Message;

    explicit ShootingComponent(const ShootingComponentDesc* desc);
    ~ShootingComponent() override;

    // Slot 2: the input block the controller fills in (+0x40).
    // @func 0x00765850 ShootingComponent::DataBlockA
    void* DataBlockA() override { return &input; }
    // Slot 4: back to the idle state (aim mode left, markers and target
    // dropped, attack reset).
    void ResetState() override;
    // Slot 6: skipped while the owner is busy (flags 0x20 / 0x40): the aim
    // states, the reticle, the spine, the attack phases and the firing
    // machine run; the crack-shot kill window is counted.
    void Update(float dt) override;
    // Slot 8: places the crack-shot marker effects over their entities,
    // facing the camera and scaled with the distance.
    void RenderInstance() override;
    // Slot 16: messages of the aim state machine (state 0 idle, 1 aiming,
    // 2 super shot, 3 dodge). The aim is held with the lock-on input, the
    // super shot with the aim input; a super shot marks targets in slow
    // motion while its input is held (draining the player's power meter),
    // then turns onto each marked target and shoots it.
    virtual bool OnAimMessage(const Message& message);

    // -- target --------------------------------------------------------------
    // Replaces the target (one reference held; null drops it).
    void SetTarget(entity::Entity* target);
    // Best target for the lock-on: the first candidate of the targeting
    // component that can be shot at (characters and targets, not busy props),
    // in plain sight from the camera and, with `maxAngle` > 0, within that
    // angle of the camera's look direction. Null without a camera.
    entity::Entity* FindAutoTarget(float maxAngle) const;
    // Where the line of fire starts and ends (see HasClearShot).
    enum ShotFrom : int { kFrom_Position = 0, kFrom_Center, kFrom_AimPoint, kFrom_AimLocator, kFrom_Camera };
    enum ShotTo : int { kTo_Position = 0, kTo_Center, kTo_AimPoint };
    // True when the first physical body each ray from `from` to `target`
    // meets is the target itself; with `radius` > 0 four rays aimed around
    // the target point (at that distance, across the line of fire) must all
    // hit it.
    bool HasClearShot(entity::Entity* target, int from, int to, float radius) const;

    // -- aiming --------------------------------------------------------------
    // Enters the aim mode: the aim starts along the camera, the shoulder
    // camera mode is pushed and, with `autoTarget`, the lock-on target is
    // picked and aimed at.
    void BeginAim(bool autoTarget);
    // Leaves the aim mode (camera mode removed, target dropped, charge
    // stopped).
    void EndAim();
    // The aim direction, kept within the heading limit of the reference
    // direction (when one is set) and the pitch range; a climbing owner
    // turns it at most by its climb turn rate.
    void SetAimDirection(const ape::Vec3& direction);
    // Stick input of the aim mode: lock-on, yaw and pitch turns (slowed on a
    // target, following the inversion options) and the lock-on assist. True.
    bool UpdateAimInput(float dt);
    // Aim direction eased towards the lock point (+0x1E0) along a smooth
    // curve; the angle that was left before the step.
    float SteerAimToLockPoint(float dt);
    // Angle between the aim direction and the direction from the camera to
    // `point` (0 without a camera or for a point at the camera).
    float AngleToPoint(const ape::Vec3& point) const;
    // Bends the two upper spine bones (half the turn each) from the
    // character's facing towards the aim direction (at most 90 degrees).
    void AimSpine(float dt);

    // -- attacks -------------------------------------------------------------
    // Attack slot of the current stance (ground 0, air 3, climb 6) plus 1
    // while aiming or 2 in the super shot state; 0 without a character
    // component.
    uint32_t CurrentAttackSlot() const;
    // The shooting attack of the current slot (null when none is named).
    ShootingAttack* CurrentAttack() const;
    // Runs the attack phases (idle, windup, active, follow-through).
    void UpdateAttack(float dt);
    // Back to the idle attack phase (the charge effect stops).
    void CancelAttack();
    // The charge shot lifetime script ("<prefix>_ChargeShotLifetime") on or
    // off.
    void SetChargeEffect(bool on);
    // The charged shot at `target`: hits it at once (projectile hit with
    // the super shot damage) when the camera has a clear line of fire,
    // counts a kill for the crack-shot award and starts the hit effect
    // script at the hit point. False when it did not fire.
    bool FireSuperShot(entity::Entity* target);
    // While aiming or in the super shot state, the dodge animation (clip
    // 0xC9C4A7A6) of the current anim set interrupts the attack and starts
    // the dodge state. NOTE: the clip name is not known.
    bool TryAimDodge();
    // Pad rumble for a player character.
    void Rumble(float intensity, float duration) const;

    // -- aim states (parts of OnAimMessage) -------------------------------------
    void EnterAimState(int state);
    void ExitAimState(int state, int nextState);
    bool UpdateIdle(float dt);
    bool UpdateAiming(float dt);
    bool UpdateSuperShot(float dt);
    bool UpdateDodge(float dt);
    // Fire and charge input of the idle and aiming states.
    void UpdateFireInput(float dt);
    // The owner may start aiming (or a super shot) in its current state.
    bool AimAllowed();
    bool SuperShotAllowed();

    // -- slow motion ----------------------------------------------------------
    // Slows the game down to `scale` (<= 0: 1) while the character and the
    // camera keep their speed.
    void EnterSlowMotion(float scale);
    void ExitSlowMotion();

    // -- crack-shot markers -----------------------------------------------------
    // Marks `target` (once): the marker effect is created over it and its
    // type 4 component switched off until it is unmarked. False when it was
    // already marked or for null.
    bool AddMarker(entity::Entity* target);
    // Unmarks everything.
    void ClearMarkers();
    // The first marked entity (null when none).
    entity::Entity* FirstMarked() const;
    // Unmarks the first marked entity.
    void PopMarker();

    // -- HUD ------------------------------------------------------------------
    // The reticle follows the aim mode; its target state shows whether the
    // target is in the line of fire.
    void UpdateReticle(float dt);
    // The marker counter element (+0x1A8) shown or hidden.
    void ShowMarkerCounter(bool show);
    // The lock element (+0x1B4) shown (in its "Locked0" state) or hidden.
    void ShowLockHud(bool show);
    // State "Shot<n>" / "Locked<n>" of the lock element.
    void SetLockHudState(int index, bool shot);

    // The input record (+0x34 previous, +0x40 current).
    struct Input {
        // Bits 31-26 of the flag word. NOTE: the action names are guesses
        // from the aim states that read them.
        enum Bits : uint32_t {
            kInput_Fire    = 0x80000000u,
            kInput_Bit30   = 0x40000000u,
            kInput_Charge  = 0x20000000u,
            kInput_Aim     = 0x10000000u,
            kInput_Bit27   = 0x08000000u,
            kInput_LockOn  = 0x04000000u,
            kInput_Mask    = 0xFC000000u,
        };
        uint32_t flags = 0;          // +0x00
        float stick[2] = {};         // +0x04 right stick (yaw, pitch)
    };

    // The firing machine (+0x270, vtable 0x00B1D040): idle (0), firing (1)
    // and the pause between shots (2).
    class FireMachine : public gameplay::StateMachine {
    public:
        explicit FireMachine(ShootingComponent* owner) : gameplay::StateMachine(2, 8, 0), component(owner) {}
        ~FireMachine() override;
        // Update messages only: a pending shot fires, the pause lasts
        // 60 / rate seconds of the shot kind (shorter with the auto fire
        // upgrade), after which a pending shot fires again.
        bool OnMessage(const Message& message) override;
        // Launches the projectile of the selected shot kind from the aim
        // locator (or the character) towards the shot target, else along
        // the aim; the triple shot upgrade adds two shots turned by the
        // spread angle; the kind's script plays on the character.
        void Fire();

        // One shot kind (per "Type": normal, charged and the two upgrades).
        struct ShotKind {
            uint32_t projDefName = 0;   // +0x00
            uint32_t script = 0;        // +0x04 played on the character per shot
            float rate = 100.0f;        // +0x08 shots per minute
        };
        ShootingComponent* component = nullptr;      // +0x1C
        float autoFireRate = 1.0f;                   // +0x20 rate scale of the auto fire upgrade
        ShotKind kinds[4];                           // +0x24
        uint8_t kind = 0;                            // +0x54 kind of the pending shot
        bool pending = false;                        // +0x55
        entity::Entity* target = nullptr;            // +0x58 (one reference held)
        float spread = 0.0f;                         // +0x5C triple shot spread (radians)
    };

    // A crack-shot marker (12-byte records).
    struct Marker {
        entity::Entity* entity = nullptr;        // +0x00 (one reference held)
        ape::world::ApeObj* effect = nullptr;    // +0x04 marker geometry instance
        bool restoreComponent = false;           // +0x08 its type 4 component was on
    };

    // The aim state machine (console base subobject at +0x18): its messages
    // go to OnAimMessage.
    class AimMachine : public gameplay::StateMachine {
    public:
        explicit AimMachine(ShootingComponent* owner) : gameplay::StateMachine(2, 8, 0), component(owner) {}
        bool OnMessage(const Message& message) override;
        ShootingComponent* component = nullptr;
    };

    // -- data (console offsets) -------------------------------------------------
    AimMachine aim;                              // 0x18
    Input previousInput;                         // 0x34
    Input input;                                 // 0x40
    uint32_t attacks[9] = {};                    // 0x4C attack per slot (see CurrentAttackSlot)
    float yawRate = 0.0f;                        // 0x70 radians per second at full stick
    float pitchRate = 0.0f;                      // 0x74
    float targetSlowdown = 0.0f;                 // 0x78 "AimSticky": turn rate scale on a target
    float pitchRange[2] = {};                    // 0x7C
    float field_84 = 0.0f;                       // 0x84 desc value4C
    float field_88 = 0.0f;                       // 0x88 desc value50
    float cameraBlendIn = 0.0f;                  // 0x8C
    float cameraBlendOut = 0.0f;                 // 0x90
    float autoTargetAngle = 0.0f;                // 0x94
    float targetingAngle = 0.0f;                 // 0x98 cone of the targeting component (half angle)
    hud::HudObject* reticle = nullptr;           // 0x9C
    float lockAssistRate = 0.0f;                 // 0xA0 radians per second
    float lockAssistAngle = 0.0f;                // 0xA4 full cone the assist works in
    float climbTurnRate = 0.0f;                  // 0xA8
    ape::world::ApeLocator* aimLocator = nullptr;   // 0xAC locator of the character the shots leave from
    float facingTolerance = 0.0f;                // 0xB0 angle the aim may differ from the facing at the shot
    float field_B4 = 0.0f;                       // 0xB4 desc value80
    bool field_B8 = false;                       // 0xB8 desc flag84
    float field_BC = 1.0f;                       // 0xBC desc value88
    bool field_C0 = false;                       // 0xC0
    bool cooldownRunning = false;                // 0xC1
    float cooldownLength = 0.0f;                 // 0xC4 desc value8C
    float cooldownTimer = 0.0f;                  // 0xC8
    bool canAim = true;                          // 0xCC
    bool canAttack = true;                       // 0xCD
    ape::Vec3 aimDirection{};                    // 0xD0
    uint32_t headingEntity = 0;                  // 0xE0 entity whose facing the heading limit uses
    ape::Vec3 headingReference{};                // 0xF0
    float maxHeading = -1.0f;                    // 0x100 heading limit (< 0: none)
    bool lockOnAlways = false;                   // 0x104 desc flag9D: the lock-on needs no button
    int32_t spineBones[3] = {};                  // 0x108 lower, middle, upper spine bone
    entity::Entity* character = nullptr;         // 0x114 the owner when it is a character
    camera::ShoulderCameraMode* cameraMode = nullptr;   // 0x118
    ape::ApeAnimScriptInstance* ownerScript = nullptr;  // 0x11C desc hash134
    bool hasTarget = false;                      // 0x120
    bool reticleShown = false;                   // 0x121
    bool reticleAllowed = false;                 // 0x122 set by the movement states that aim
    bool targetInSight = false;                  // 0x123
    TargetingComponent* targeting = nullptr;     // 0x124 "CompTargeting_Shooting", added to the owner
    entity::Entity* target = nullptr;            // 0x128 (one reference held)
    ShootingAttack* attack = nullptr;            // 0x12C
    enum AttackPhase : uint8_t { kPhase_Idle = 0, kPhase_Windup, kPhase_Active, kPhase_FollowThrough };
    uint8_t phase = kPhase_Idle;                 // 0x130
    float phaseTime = 0.0f;                      // 0x134
    float phaseLength = 0.0f;                    // 0x138
    bool attackRequested = false;                // 0x13C
    bool attackStarted = false;                  // 0x13D set for the frame an attack starts
    bool attackFired = false;                    // 0x13E set for the frame a shot leaves
    bool attackDone = false;                     // 0x13F set for the frame an attack ends
    bool charging = false;                       // 0x140
    float chargeTime = 0.0f;                     // 0x144
    ape::ApeAnimScriptInstance* chargeScript = nullptr;   // 0x148
    float field_14C = 0.0f;                      // 0x14C desc value130
    bool aiming = false;                         // 0x150
    bool aimChanged = false;                     // 0x151
    float aimTime = 0.0f;                        // 0x154
    bool field_158 = false;                      // 0x158
    float field_15C = 0.0f;                      // 0x15C desc angleA0
    uint32_t maxMarkers = 0;                     // 0x160 desc countA4
    ape::ApeTArray<Marker> markers;              // 0x164
    float field_178 = 0.0f;                      // 0x178 desc valueA8
    float field_17C = 0.0f;                      // 0x17C desc valueAC
    float slowMotionScale = 0.0f;                // 0x180 desc valueB0
    float superShotTimeScale = 0.0f;             // 0x184 desc valueB4 (attack phases run slower by this)
    float timeScale = 1.0f;                      // 0x188 game speed while the component slows it
    float field_18C = 0.0f;                      // 0x18C desc valueB8
    ape::Vec3 field_190{};                       // 0x190
    float field_1A0 = 0.0f;                      // 0x1A0 desc angleBC
    float field_1A4 = 0.0f;                      // 0x1A4 desc valueC0
    hud::HudObject* markerCounter = nullptr;     // 0x1A8
    int32_t lockHudIndex = 0;                    // 0x1AC
    uint32_t field_1B0 = 0;                      // 0x1B0
    hud::HudObject* lockHud = nullptr;           // 0x1B4
    ape::world::ApeDef* markerGeometry = nullptr;   // 0x1B8
    float field_1BC = 0.0f;                      // 0x1BC desc valueD0
    float field_1C0 = 0.0f;                      // 0x1C0 desc valueD4
    float superShotDamage = 0.0f;                // 0x1C4 desc valueD8
    float field_1C8 = 0.0f;                      // 0x1C8 desc angleDC
    float field_1CC = 0.0f;                      // 0x1CC desc angleE0
    float steerTime = 0.0f;                      // 0x1D0
    float steerLength = 1.0f;                    // 0x1D4
    ape::Vec3 lockPoint{};                       // 0x1E0
    ape::Vec3 field_1F0{};                       // 0x1F0
    float field_200 = 0.0f;                      // 0x200 desc angleE4
    uint32_t field_204 = 0;                      // 0x204 desc hashE8
    uint32_t field_208 = 0;                      // 0x208 desc hashEC
    float field_20C = 0.0f;                      // 0x20C desc valueF0
    float field_210 = 0.0f;                      // 0x210 desc valueF4
    float field_214 = -1.0f;                     // 0x214
    static constexpr int kKillSlots = 20;
    float killTimes[kKillSlots];                 // 0x218 age of the last kills (< 0: free)
    int32_t killIndex = 0;                       // 0x268 next slot
    float field_26C = 0.0f;                      // 0x26C
    FireMachine firing;                          // 0x270
};

} // namespace components
} // namespace sly
