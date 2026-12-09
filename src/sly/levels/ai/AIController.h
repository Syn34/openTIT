// openTIT - Level AI: the controller that drives one AI character, and the
// level's AI manager.
//
// Every AI driven entity gets a controller object (console vtable
// 0x00B0DC70, about 0x138 bytes) that installs itself as the entity's
// listener (+0xF4). The controller keeps its own copy of the entity's
// transform, runs a small state machine (state stack of four), steers the
// entity along the nav mesh or a proxy point patrol path and holds the
// entity it is currently interested in ("target", usually the player).
// Boss and creature behaviours derive from it (vtables 0x00B0E028 ..
// 0x00B0EDA0).
//
// The manager (console pointer 0x00F557F0) lists the live controllers,
// remembers where the player was last seen and owns the priority target
// list.
//
// NOTE: neither class name is known. Virtual slots are given with their
// number on the console vtable; the one-line defaults (0x007383F8..
// 0x007387A0) are written inline.
#pragma once

#include "ape/math/ApeMath.h"
#include "sly/entity/Entity.h"
#include "sly/levels/ai/AIPriorityTargets.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; }
namespace agl { class AglRenderTarget; }
namespace ape::anim { class AnimClipManager; }

namespace sly {
namespace physics { struct ContactPointEvent; }
namespace levels {
struct AIProxyPoint;
struct NavJumpLink;

namespace ai {

class PropertyBlock;
using entity::Entity;
using entity::EntityComponent;

// Navigation agent of a controller (NavPower; opaque here).
struct NavAgent;

class AIController;

// A place around the player an enemy can claim (the AI manager keeps eight,
// 0x40 bytes each): the spot `radius` along `direction` from the player's
// last position, snapped to the nav mesh and checked for sight and screen.
// Standard enemies claim the best one in reach (EnemyAI::Update fills in
// controller and radius while testing a record).
struct AISurroundRecord {
    AIController* controller = nullptr;            // +0x00 enemy holding (or testing) the record
    ape::Vec3 lastGoodPoint{};                     // +0x10 last nav point that was seen and on screen
    ape::Vec3 direction{};                         // +0x20
    float radius = 0.0f;                           // +0x30
    float goodTime = 0.0f;                         // +0x34 seconds, 0..2: up while good, down otherwise
    bool inRange = false;                          // +0x38 the nav point is near the spot
    bool onScreen = false;                         // +0x39 the nav point is inside the main view
    bool visible = false;                          // +0x3A the target can be seen from the nav point
};

class AIController : public entity::EntityListener {
public:
    // Controller flags (+0x130).
    enum Flags0 : uint8_t {
        kF0_Bit0          = 0x01,  // reported by slot 22
        kF0_PatrolReverse = 0x02,  // walking the patrol path backwards
        kF0_Leashed       = 0x04,  // stays within leashRadius of homePosition
        kF0_NavRetry      = 0x08,  // nav request failed for lack of a nav graph; retry
        kF0_NavMoving     = 0x10,  // following a nav path
        kF0_Messaged      = 0x20,  // set/cleared by messages 0x7B5D8742/0xFB303547
        kF0_Bit6          = 0x40,  // reported (inverted) by slot 23
        kF0_NoApply       = 0x80,  // do not push the transform to the entity
    };
    // Controller flags (+0x131).
    enum Flags1 : uint8_t {
        kF1_BodyEnabled   = 0x01,  // physics body wanted on
        kF1_Bit1          = 0x02,
        kF1_ForceRethink  = 0x04,  // choose a new state every frame
        kF1_Bit3          = 0x08,
        kF1_HitLocked     = 0x10,  // ignore hits until the state changes
        kF1_FreeFacing    = 0x20,  // facing may point up or down
        kF1_FlatFacing    = 0x40,  // facing is always horizontal
        kF1_Hit           = 0x80,  // hit since the last state change
    };
    // Controller flags (+0x132).
    enum Flags2 : uint8_t {
        kF2_SightDirty    = 0x40,  // line of sight to the target needs a new test
        kF2_TargetVisible = 0x80,
    };

    AIController() = default;
    ~AIController() override;

    // -- virtual interface ------------------------------------------------------------
    // Slot 2: takes over `entity` and registers with the manager.
    virtual void Attach(Entity* entity);
    // Slot 3: lets go of the entity, the target and every manager list.
    virtual void Detach();
    // Slot 4: AI on/off.
    virtual void SetActive(bool active);
    // Slot 5: per-frame update.
    virtual void Update(float dt);
    // Slot 6: pushes the controller transform to the entity.
    virtual void ApplyTransform(float dt);
    // Slot 7: ticks the entity (unless an ally is in charge of it). Most
    // behaviours replace it with nothing.
    virtual void TickEntity(float dt);
    // Slot 10: first step of Update. NOTE: some behaviours look up bones here.
    virtual void PreUpdate(float dt);
    // Slot 12.
    void OnMessage(const entity::EntityMessage& msg) override;
    // Slot 13: moves controller (optionally) and entity to `transform`.
    virtual void Teleport(const ape::Matrix34& transform, bool moveController);
    // Slot 14: where the target is, or the player's last known position.
    virtual ape::Vec3 GetTargetPosition();
    // Slot 20 (+0x50): NOTE: maximum yaw error (degrees) before the controller
    // turns on the spot; 0 disables it.
    // @func 0x00738470 AIController::TurnInPlaceAngle
    virtual float TurnInPlaceAngle() { return 0.0f; }
    // Slot 19 (+0x4C): NOTE: within this distance of the goal the controller
    // keeps its facing instead of turning around.
    // @func 0x00738458 AIController::FacingLockRadius
    virtual float FacingLockRadius() { return 0.0f; }
    // Slot 21 (EntityListener).
    // @func 0x00738480 AIController::AllowsInteraction
    bool AllowsInteraction() override { return true; }
    // Slot 30 (+0x78): kept in the manager's "active" list.
    // @func 0x007384D8 AIController::IsListedActive
    virtual bool IsListedActive() { return false; }
    // Slot 31 (+0x7C): ally of the player; allies do not own their target and
    // their character is listed separately.
    // @func 0x007384E0 AIController::IsAlly
    virtual bool IsAlly() { return false; }
    // Slot 32 (+0x80): the transform is written straight into the entity
    // instead of through EntitySetTransform.
    // @func 0x007384E8 AIController::WritesEntityTransform
    virtual bool WritesEntityTransform() { return false; }
    // Slot 33 (+0x84): facing may tilt (flyers).
    // @func 0x007384F0 AIController::CanPitch
    virtual bool CanPitch() { return false; }
    // Slot 44 (+0xB0): gravity applies to the body velocity being built
    // (only its y is filled in at that point). The base version
    // (0x00738690) applies it while not moving up.
    // @func 0x00738690 AIController::ShouldApplyGravity
    virtual bool ShouldApplyGravity(const ape::Vec3& velocity) { return velocity.y < 1e-05f; }
    // Slot 11 (+0x2C): NOTE: event from outside (0 and 1 are handled by the
    // standard enemy).
    // @func 0x00738400 AIController::OnEvent
    virtual void OnEvent(int kind) { (void)kind; }
    // Slot 21 is AllowsInteraction (EntityListener). Slots 22/23/25 (+0x58,
    // +0x5C, +0x64): NOTE: state queries asked by other modules; the base
    // answers from flags0.
    // @func 0x00738488 AIController::IsEngaged
    virtual bool IsEngaged() { return (flags0 & kF0_Bit0) != 0; }
    // @func 0x00738494 AIController::IsCalm
    virtual bool IsCalm() { return !(flags0 & kF0_Bit6); }
    // @func 0x007384B4 AIController::CanBeTakenDown
    virtual bool CanBeTakenDown() { return false; }
    // Slot 26 (+0x68): NOTE: the player may sneak up on this one.
    // @func 0x007384BC AIController::CanBeSneakedUpOn
    virtual bool CanBeSneakedUpOn() { return false; }
    // Slot 38 (+0x98): NOTE: true in the states where the enemy is helpless.
    // @func 0x00738518 AIController::IsHelpless
    virtual bool IsHelpless() { return false; }
    // Slot 39 (+0x9C): the controlled character has no health left.
    virtual bool IsCharacterDead();
    // Slot 40 (+0xA0): NOTE: false while the behaviour is still on its way
    // somewhere (meaning inferred from the buddy override).
    // @func 0x00738568 AIController::IsSettled
    virtual bool IsSettled() { return true; }
    // Slot 41 (+0xA4): command from a script (hash, two arguments and a value).
    // @func 0x00738570 AIController::OnScriptCommand
    virtual void OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value)
    {
        (void)command; (void)arg1; (void)arg2; (void)value;
    }
    // Slot 42 (+0xA8): debug name of a state.
    virtual const char* StateName(int s);
    // Slot 43 (+0xAC): NOTE: the alarm went off; the base version (0x007385A0)
    // drops the target.
    // @func 0x007385A0 AIController::OnAlarm
    virtual void OnAlarm() { DropTarget(); }
    // Slot 47 (+0xBC): attacked by `attacker` (standard enemies may dodge).
    // @func 0x007386D0 AIController::OnAttacked
    virtual void OnAttacked(Entity* attacker) { (void)attacker; }
    // Slot 48 (+0xC0): chance to taunt.
    // @func 0x007386D4 AIController::OnTauntChance
    virtual void OnTauntChance() {}
    // Slot 49 (+0xC4): damage taken. The base version (0x007386E0) sets
    // kF1_Hit unless hits are locked out.
    // @func 0x007386E0 AIController::OnDamaged
    virtual void OnDamaged(float amount, uint32_t kind, const struct AIDamageInfo* info)
    {
        (void)kind; (void)info;
        if (amount > 0.0f && !(flags1 & kF1_HitLocked))
            flags1 |= kF1_Hit;
    }
    // Slot 53 (+0xD4): picks the next state.
    virtual void ChooseState();
    // Slot 54 (+0xD8): behaviour specific thinking; true when it chose a state.
    virtual bool Think(float dt);
    // Slot 55 (+0xDC).
    virtual void SetState(int state);
    // Slots 56-58 (+0xE0..+0xE8).
    virtual void EnterState();
    virtual void UpdateState(float dt);
    virtual void ExitState();
    // Slot 59 (+0xEC): advances the nav path: retries a failed request, keeps
    // the agent with the controller and, once the state has run a moment,
    // faces the next path point or reacts to a jump link ahead.
    virtual void UpdateNavigation();
    // Slots 60/61 (+0xF0/+0xF4): settings of the nav agent: search radius and
    // the proxy point / nav filter (1 heavy, 2 light; see "Filter").
    // @func 0x00738730 AIController::NavSearchRadius
    virtual float NavSearchRadius() { return 0.0f; }
    // @func 0x00738740 AIController::NavFilter
    virtual int NavFilter() { return 0; }
    // Slot 62 (+0xF8): a nav request produced a new goal.
    // @func 0x00738748 AIController::OnNavGoalChanged
    virtual void OnNavGoalChanged() {}
    // Slot 64 (+0x100): the facing error got larger than TurnInPlaceAngle().
    // @func 0x00738750 AIController::OnTurnInPlace
    virtual void OnTurnInPlace() {}
    // Slot 65 (+0x104): a nav path step was taken.
    // @func 0x00738754 AIController::OnNavStep
    virtual void OnNavStep() {}
    // Slot 66 (+0x108): arrived at the current proxy point.
    virtual void OnProxyPointReached();
    // Slot 67 (+0x10C): uses the nav mesh.
    // @func 0x00738758 AIController::UsesNavigation
    virtual bool UsesNavigation() { return true; }
    // Slot 68 (+0x110): NOTE: scale of the root motion step.
    // @func 0x00738768 AIController::RootMotionScale
    virtual float RootMotionScale() { return 1.0f; }
    // Slot 69 (+0x114): lets a behaviour change the root motion step (local
    // translation) before it is applied.
    // @func 0x00738778 AIController::FilterRootMotion
    virtual ape::Vec3 FilterRootMotion(const ape::Vec3& step) { return step; }
    // Slot 70 (+0x118): refreshes the direction/distance to the target.
    virtual void UpdateTargetInfo(float dt);
    // Slot 71 (+0x11C).
    virtual void SetTarget(Entity* target);
    // Slot 72 (+0x120): the line of sight passes through collision layer
    // `layer` (the base blocks on layers 1-4, 8, 12 and 28).
    virtual bool IsSeeThroughLayer(int layer);
    // Slot 73 (+0x124): turning, root motion and body velocity.
    virtual void UpdateMovement(float dt);
    // Slot 74 (+0x128): vertical speed added when gravity applies.
    // @func 0x007387A0 AIController::GravitySpeed
    virtual float GravitySpeed() { return 0.0f; }

    // Slots whose callers are not ported; named by their slot number.
    // NOTE: meanings unknown. Behaviours override some of them (see
    // AIBehaviours.h).
    // Slots 8/9: the render hooks of the controller the AI manager lists as
    // its render listener: the game thread's main view of the frame (to
    // record extra views), then on the render thread (to draw them).
    // @func 0x007383F8 AIController::OnMainView
    virtual void OnMainView(agl::AglRenderTarget* view) { (void)view; }
    // @func 0x007383FC AIController::OnRenderFrame
    virtual void OnRenderFrame() {}
    // NOTE: radius of the nav agent (critters answer their avoidance radius,
    // heavy enemies a larger value).
    // @func 0x00738410 AIController::AgentRadius
    virtual float AgentRadius() { return 1.0f; }
    // @func 0x00738428 AIController::Slot16
    virtual float Slot16() { return 1.0f; }
    // @func 0x00738438 AIController::Slot17
    virtual int Slot17() { return 0; }
    // @func 0x00738440 AIController::Slot18
    virtual uint32_t Slot18() { return 0xFFFFFFFFu; }
    // @func 0x007384AC AIController::Slot24
    virtual bool Slot24() { return false; }
    // @func 0x007384C4 AIController::Slot27
    virtual bool Slot27() { return false; }
    // @func 0x007384CC AIController::Slot28
    virtual bool Slot28() { return false; }
    // @func 0x007384D4 AIController::Slot29
    virtual void Slot29() {}
    // NOTE: true for the boss behaviours (Bismarque, El Jefe, Ms Decibel,
    // Paradox).
    // @func 0x007384F8 AIController::IsBoss
    virtual bool IsBoss() { return false; }
    // NOTE: true when the settings give no spawn animation clip.
    // @func 0x00738500 AIController::HasNoSpawnClip
    virtual bool HasNoSpawnClip() { return false; }
    // @func 0x00738508 AIController::Slot36
    virtual bool Slot36() { return false; }
    // NOTE: the "Heavy" enemy setting.
    // @func 0x00738510 AIController::IsHeavy
    virtual bool IsHeavy() { return false; }
    // Slot 45 (+0xB4): collision layer of the character's combat hit
    // volumes (CombatComponent::AddHitVolume).
    // @func 0x007386C0 AIController::AttackCollisionLayer
    virtual int AttackCollisionLayer() { return 0x0B; }
    // @func 0x007386C8 AIController::Slot46
    virtual int Slot46() { return 0; }
    // @func 0x00738718 AIController::Slot50
    virtual void Slot50() {}
    // Slot 51 (+0xCC): pushed by `velocity` (the standard enemy staggers
    // backwards). NOTE: name from the enemy override.
    // @func 0x0073871C AIController::ApplyPush
    virtual void ApplyPush(const ape::Vec3& velocity) { (void)velocity; }
    // Slot 52 (+0xD0): the character's body touched another body (the
    // controller may disable the contact). NOTE: the dispatcher (the
    // character body's contact listener) is not ported.
    // @func 0x00738720 AIController::OnContact
    virtual void OnContact(physics::ContactPointEvent& event) { (void)event; }
    // Slot 63 (+0xFC): the path crosses platform jump link `link` (in its
    // reverse direction when `reversed`).
    // @func 0x0073874C AIController::OnPlatformLink
    virtual void OnPlatformLink(const NavJumpLink* link, bool reversed) { (void)link; (void)reversed; }

    // -- helpers ----------------------------------------------------------------------
    // Turns the transform to face `direction` (horizontal part only, up axis
    // straight up); ignored for a vertical direction (0x00015F90).
    void FaceDirection(const ape::Vec3& direction);
    // Sets the home position; while following a nav path the nav agent's
    // reachable goal is used instead (0x00015944).
    void SetHomePosition(const ape::Vec3& position);
    // Home becomes the current proxy point (0x000159EC).
    void ReturnToProxyPoint();
    // Sets the facing direction (normalised; flattened unless pitching is allowed).
    void SetFacing(const ape::Vec3& direction);
    void NormalizeFacing();
    // Lets go of the target (dropping our reference unless we are an ally).
    void DropTarget();
    // True while within the leash of the home position.
    bool IsWithinLeash() const;
    void SetTransform(const ape::Matrix34& transform);
    void SetPosition(const ape::Vec3& position);
    // Plays a clip on the character component and remembers it.
    void PlayClip(uint32_t clipHash);
    // Starts an anim script on the entity: the one-shot form runs detached,
    // the state form replaces the controller's state script.
    void StartOneShotScript(uint32_t scriptHash);
    void StartStateScript(uint32_t scriptHash);
    // Starts moving towards homePosition: leashed, facing the current
    // forward direction (flattened unless the controller may pitch), and with
    // a nav agent a path request whose goal replaces homePosition
    // (0x00014DA8).
    void BeginMove();
    // Creates the NavPower agent (needs a loaded nav graph).
    void CreateNavAgent();
    // Pushes a state on the state stack (at most four deep).
    void PushState(int state);
    // The physics body is keyframed (motion type 1).
    bool IsBodyKeyframed() const;
    // Steps along the patrol path of the current proxy point.
    void AdvancePatrol();
    // Nearest point the nav agent can stand on (0x000147B8, NavPower).
    ape::Vec3 NavSnapPoint(const ape::Vec3& point);
    // The target can be reached over the nav mesh (always for targets that
    // are not players) (0x00015AAC, NavPower).
    bool TargetReachable();
    // `point` lies on the nav mesh point the controller stands on: at most
    // 1 m below to 0.5 m above it and within 0.2 m horizontally (0x00015C98).
    bool IsAtNavPoint(const ape::Vec3& point);
    // Where the playing clip's remaining root motion (scaled by `scale`)
    // takes the controller is at its nav point (0x00015E40).
    bool ClipEndsAtNavPoint(float scale);
    // `point` lies in the vision cone of `eye` (z axis = view direction,
    // translation = eye position): the point, pulled one metre towards the
    // view ray, is within `range` of the eye, its height above the eye (or,
    // with `relativeToBase`, the point's own height above the controller)
    // is within [minDy, maxDy] and it is less than half of `fovDegrees` off
    // the view direction about the up axis (0x000167F0).
    bool InVisionCone(const ape::Matrix34& eye, const ape::Vec3& point, float range, float minDy, float maxDy,
                      float fovDegrees, bool relativeToBase) const;
    // Re-tests the line of sight to the target if needed.
    bool IsTargetVisible();
    // Line of sight test between two points (physics ray cast).
    bool TestLineOfSight(const ape::Vec3& from, const ape::Vec3& to, Entity* other);

    Entity* GetEntity() const { return entity; }
    // @func 0x00734A80 AIController::Position
    ape::Vec3& Position() { return transform.translation; }
    int GetState() const { return state; }

    // -- data -------------------------------------------------------------------------
    int32_t state = -1;                          // +0x04
    int32_t stateStack[4] = {};                  // +0x08
    int32_t stateDepth = 0;                      // +0x18
    int32_t field_1C = -1;                       // +0x1C
    uint32_t currentClip = 0;                    // +0x20
    float stateTime = 0.0f;                      // +0x24
    float stateRandom = 0.0f;                    // +0x28 random [0,1] picked on entering a state
    int32_t stateRepeat = 0;                     // +0x2C times the same state was re-entered
    Entity* entity = nullptr;                    // +0x30
    // +0x34 nearest other updated controller (picked by the manager's tick
    // each frame) and its squared distance.
    AIController* partner = nullptr;
    float partnerDistSq = 0.0f;                  // +0x38
    Entity* character = nullptr;                 // +0x3C the entity if it is a character (type bit 3)
    EntityComponent* characterComp = nullptr;    // +0x40 entity slot 15
    EntityComponent* body = nullptr;             // +0x44 entity slot 16
    ape::ApeAnimScriptInstance* stateScript = nullptr;   // +0x48
    float turnRate = 0.0f;                       // +0x4C degrees per second, 0 = no turning
    ape::Vec3 lastPosition{};                    // +0x50
    ape::Vec3 homePosition{};                    // +0x60
    ape::Vec3 navGoal{};                         // +0x70
    ape::Matrix34 transform{};                   // +0x80
    ape::Vec3 facing{};                          // +0xC0
    float leashRadius = 1.0f;                    // +0xD0
    NavAgent* navAgent = nullptr;                // +0xD4
    void* navPoint = nullptr;                    // +0xD8 NavPower point handle (released in the destructor)
    AIProxyPoint* proxyPoint = nullptr;          // +0xE0 current patrol point
    ape::Vec3 field_F0{};                        // +0xF0 NOTE: the position on attach (EnemyAI)
    Entity* target = nullptr;                    // +0x100
    ape::Vec3 targetDir{};                       // +0x110
    float targetDist = 0.0f;                     // +0x120
    // +0x124 surround record of the AI manager this controller claimed.
    AISurroundRecord* claimSlot = nullptr;
    int32_t bodyMotion = 0;                      // +0x12C motion type of the body when attached
    uint8_t flags0 = 0;                          // +0x130 Flags0
    uint8_t flags1 = 0;                          // +0x131 Flags1
    uint8_t flags2 = 0;                          // +0x132 Flags2
    // +0x134 AI settings object; only filled in by the behaviours that read
    // settings (from the AI component, see AIComponent::GetSettings()).
    const PropertyBlock* settings = nullptr;
};

// Damage description handed to OnDamaged: the hit record the entity
// received (entity::EntityHitRecord, 0x80 bytes), read through the fields
// the AI uses. The category (flags bits 13-15) selects the payload:
//   0 collision  +0x20 contact normal
//   1 impact     +0x20 direction away from the source, +0x48 bit 31 knocks
//                down, bits 30-31 the swing side; +0x4C the linked record
//                of the swing (hitSource)
//   2 blast      +0x10 blast centre
//   3 knockback  +0x10 direction
//   4 projectile +0x20 direction, +0x3C knocks down
struct AIDamageInfo {
    uint32_t field_00 = 0;       // +0x00 (the record's vtable on the console)
    Entity* source = nullptr;    // +0x04
    uint32_t reaction = 0;       // +0x08 reaction hash (stun, shrink, scare, confuse...)
    uint16_t field_0C = 0;       // +0x0C damage bits. NOTE: bit 8 also read as "has a position"
    uint16_t flags = 0;          // +0x0E bit 12 from a player; bits 13-15 the category (EntityHitRecord)
    ape::Vec3 position{};        // +0x10 categories 2 and 3 (see above)
    ape::Vec3 direction{};       // +0x20 direction of the hit (categories 0, 1 and 4)
    uint8_t field_30[0xC] = {};  // +0x30
    bool knockdown = false;      // +0x3C category 4: the hit knocks down
    uint8_t field_3D[7] = {};    // +0x3D
    // +0x44 bits 26-29 of a linked swing record: kind of the attack (8: NOTE:
    // an attack that does not alert). Category 1 records keep the push
    // strength here.
    uint32_t flags44 = 0;
    // +0x48 category 1: bit 31 knocks down (not heavies); bits 30-31 the side
    // of the swing (2 one way, 1 the other).
    int32_t field_48 = 0;
    const AIDamageInfo* hitSource = nullptr;   // +0x4C category 1: the linked swing record

    uint32_t SwingSide() const { return uint32_t(field_48) >> 30; }
    uint32_t AttackKind() const { return (flags44 >> 26) & 0xF; }
};
// The record a category 1 hit links to (the swing it came from).
using AIHitSource = AIDamageInfo;

// One active melee attack volume (0x50 bytes on the console; sixteen in a
// pool). NOTE: the port names them "sightings" after an older reading; an
// attack started by the knowledge rules follows a point on the attacker
// (an attach locator or a bone) and hits the target once when the point
// passes close enough.
struct AISighting {
    Entity* entity = nullptr;                    // +0x00 attacker
    Entity* target = nullptr;                    // +0x04
    uint32_t kind = 0;                           // +0x08 attach point name (locator or bone)
    int32_t bone = -1;                           // +0x0C bone of the entity it refers to
    ape::Vec3 offset{};                          // +0x10 from the bone (or the attacker)
    ape::Vec3 position{};                        // +0x20 world position this frame
    float radius = 0.0f;                         // +0x30
    uint32_t field_34 = 0;                       // +0x34 NOTE: stored, not read by the manager
    uint32_t reaction = 0;                       // +0x38 hit record reaction
    float damage = 0.0f;                         // +0x3C
    float push = 0.0f;                           // +0x40
};

// Settings of a melee attack (AIManager::AddAttack).
struct AIAttackDesc {
    float damage = 0.0f;
    float push = 0.0f;
    float radius = 0.0f;
    ape::Vec3 offset{};          // from the attach point
    uint32_t field_34 = 0;
    uint32_t reaction = 0;
};

// The level's AI manager (console pointer 0x00F557F0).
class AIManager {
public:
    static constexpr int kMaxControllers = 256;
    static constexpr int kMaxAllies = 9;
    static constexpr int kMaxSightings = 16;

    AIManager();

    // Adds a controller (and its lists) when it attaches.
    void Register(AIController* controller);
    // Takes a controller out of every list (0x00012544).
    void Unregister(AIController* controller);
    // Forgets the sighting of `entity` (0x0001285C).
    void ForgetSighting(Entity* entity);
    // Forgets the sightings of `entity` of the given kind whose bone still
    // exists (0x0001BCF4).
    void ForgetSighting(Entity* entity, uint32_t kind);
    // Nearest listed, living enemy within `radius` of `position` (optionally
    // only engaged ones) (0x0001AE6C).
    Entity* FindNearestEnemy(float radius, const ape::Vec3& position, bool engagedOnly) const;
    // The living, listed enemy within `range` of `position` that lies closest
    // to the direction `direction` (unit), if its angle off it is below
    // `maxAngle` radians (0x0001B028).
    Entity* FindEnemyInCone(const ape::Vec3& position, float range, const ape::Vec3& direction,
                            float maxAngle) const;
    // Drops priority targets that are no longer alive (0x0001A7C0).
    void PrunePriorityTargets();
    // Level start: links the proxy point patrol chains and sets the kill
    // height (0x000191B0).
    void OnLevelLoaded();
    void ClearSightings();       // 0x0001AC68
    // Leaving a cutscene; nothing to do (0x0001AC74).
    void OnCutsceneEnd();
    // A smoke cloud of `radius` at `position`: every listed, living
    // controller within the radius that can see the cloud (any of them with
    // `ignoreWalls`) loses its target (slot 43), and no new targets are
    // picked for `duration` seconds (0x0001B590).
    void AddSmoke(float radius, float duration, bool ignoreWalls, const ape::Vec3& position);
    // Level start / level end / reset of the AI systems (0x0001AA34,
    // 0x0001AB3C, 0x0001A840).
    void OnLevelStart();
    void OnLevelEnd();
    void Reset();
    // Set-up before a level runs: counters and the player sighting state
    // cleared, the eight surround directions, empty sightings (0x00018DD0).
    void Init();
    // The frame's work (0x00019AF0): render distances for a new render
    // zoom, timers, the list of controllers to update, the surround
    // records, the allies' places and targets around the player, nearest
    // partners, a few controllers' slot 6 in turn, the alert flag, the
    // player's last known position, the attack volumes and the player's nav
    // mesh tracker.
    void Tick(float dt);
    // Looks up the objects of the platform jump links (0x00019210).
    void ResolveJumpLinks();
    // Starts a melee attack of `attacker` on `target` from the attach point
    // `attachName` (a locator of the attacker's object definition, else a
    // bone); ignored when all sixteen volumes are in use (0x0001B8C0).
    void AddAttack(Entity* attacker, Entity* target, uint32_t attachName, const AIAttackDesc& desc);
    // Moves every attack volume with its attacker and hits the target the
    // volume's path passes (0x000193C0). Volumes of dead targets and
    // volumes that hit are dropped.
    void UpdateAttacks();
    // Shows or hides every non-ally AI entity (0x0001B2F4).
    void SetEntitiesVisible(bool visible);
    // Hands a script command to every controller in the active list
    // (0x0001B3BC).
    void BroadcastScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value);
    // Target for an enemy: the nearest priority target, else the nearest of
    // the player and the allies (0x0001AC80).
    Entity* PickTarget(const AIController* controller) const;
    // True (and restarted) when the chase voice-over may play (0x0001BE50).
    bool ConsumeChaseVO();
    // Restarts the recovery time after the player was attacked (0x0001BE8C).
    void RestartAttackRecovery();
    // Forwards the frame's render hooks to the listener: the render thread's
    // frame (slot 9, 0x0001BEA0) and the game thread's main view (slot 8,
    // 0x0001BEE8).
    void NotifyListener();
    void NotifyListener(agl::AglRenderTarget* mainView);

    // Eight records at +0x50, one per compass direction around the player
    // (Init points `direction` 45 degrees apart); see AISurroundRecord.
    using Record50 = AISurroundRecord;
    static constexpr int kRecord50Count = 8;

    int32_t controllerCount = 0;                       // +0x00
    int32_t activeCount = 0;                           // +0x04
    int32_t allyCount = 0;                             // +0x10
    int32_t updateCount = 0;                           // +0x08 controllers updated this frame
    int32_t thinkCursor = 0;                           // +0x0C round-robin index into `updating`
    int32_t sightingCount = 0;                         // +0x18
    // +0x1C some listed, living controller is engaged (kept while one of
    // them still answers slot 23). NOTE: name assumed.
    bool alert = false;
    float killHeight = 0.0f;                           // +0x20 below this the AI snaps back to its entity
    // +0x24 the controller that gets the render hooks (slots 8/9; Ms
    // Decibel's video screen), cleared by Init.
    AIController* listener = nullptr;
    float targetingPause = 0.0f;                       // +0x28 no new targets while positive
    float timeSinceSeen = 0.0f;                        // +0x2C
    ape::Vec3 lastPlayerPosition{};                    // +0x30
    float field_40 = 1.0f;                             // +0x40 NOTE: meaning unknown
    // +0x44 counts down every tick; restarted (AI.AttackPlayerRecoveryTime)
    // after the player was attacked.
    float attackRecovery = 0.0f;
    float chaseVOTimer = 0.0f;                         // +0x48 counts down; AI.ChaseVOFrequency when the voice-over plays
    Record50 records50[kRecord50Count];                // +0x50 (0x40 bytes apart)
    AIController* controllers[kMaxControllers] = {};   // +0x250
    AIController* active[kMaxControllers] = {};        // +0x650
    AIController* updating[kMaxControllers] = {};      // +0xA50 rebuilt by every tick
    Entity* allies[kMaxAllies] = {};                   // +0xE50
    AIPriorityTargets priorityTargets;                 // +0x14 / +0xE74
    AISighting* sightings[kMaxSightings] = {};         // +0xE94 in use first, then free
    AISighting sightingPool[kMaxSightings];            // +0xEE0
    // One surround record's update (0x000182C0).
    void UpdateRecord50(Record50& record, float dt);
private:
    void ResetSightings();
    // Places the allies around the player and hands them targets (part of Tick).
    void AssignAllies(Entity* player);
    // Pairs every updated controller with its nearest updated neighbour.
    void PairPartners();
};

// The level's AI manager (null between levels).
AIManager* GetAIManager();
void SetAIManager(AIManager* manager);
// Takes down what the AI manager's constructor brought up: the nav
// manager, the proxy point table, the AI anim clip manager and the
// knowledge system; the manager itself is no longer current (0x00018B30).
void ShutdownAISystems();
// The AI anim clip manager (console object 0x00F557F8, the manager at +4).
ape::anim::AnimClipManager* AIAnimClips();

// Noise the enemies may hear (AlertEnemies kinds).
enum AINoise : int {
    kNoise_Normal = 0,      // fixed 15 m
    kNoise_Footsteps = 1,   // AI.AudioAlertRangeFootsteps
    kNoise_Bottle = 2,      // AI.AudioAlertRangeBottle
};
// Tells the enemies within the noise's range of `source` (0x0001B4A0).
// NOTE: the console passes an unused first argument.
void AlertEnemies(Entity* source, int noise, bool loud);

// Point on segment [a, b] closest to p (0x00013E40).
ape::Vec3 ClosestPointOnSegment(const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& p);
// Signed angle (radians) from `from` to `to` about the up axis (0x00016680).
float SignedAngle(const ape::Vec3& from, const ape::Vec3& to);

// Proxy point patrol chains: the head point lists its child points in a ring.
AIProxyPoint* ProxyPointNext(const AIProxyPoint* point);       // 0x000154AC
AIProxyPoint* ProxyPointRandom(const AIProxyPoint* point);     // 0x000155E0

} // namespace ai
} // namespace levels
} // namespace sly
