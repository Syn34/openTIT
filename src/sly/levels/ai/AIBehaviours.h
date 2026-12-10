// openTIT - Level AI behaviours: the controller classes the AI component
// builds (see AIComponent.h for the type hashes).
//
// Class names are descriptive guesses: "Critter" and "Player" are the type
// names; El Jefe, Ms Decibel, Bismarque and Paradox are named after the
// tuning variables and level objects their code uses; the rest after what
// their settings describe.
#pragma once

#include "sly/levels/ai/AIController.h"
#include "sly/levels/ai/AIHooks.h"
#include "sly/game/GameMath.h"
#include "ape/memory/ApeTArray.h"
#include "sly/components/Components.h"

#include <array>
#include <cstring>
#include <vector>

namespace ape { class ApeAnimScriptIntVar; }
namespace ape::world { class ApeObj; class ApeSplineInstance; class ApeCameraDef; class ApeSplineDef; struct ApeTagData; }
namespace agl { class AglRenderTarget; class AglMaterial; }
namespace sly::hud { class HudObject; }
namespace sly { class Spawner; class WorldObject; }
namespace sly::entity { class GameCamera; class ActorEntity; class EntityDef; struct EntityHitRecord; }
namespace sly::camera { class CameraMode; class StrafeCameraMode; }
namespace sly { class WindSystem; }

namespace sly {
namespace levels {
namespace ai {

// Ambient critters (vtable 0x00B0E028, 0x1A0 bytes; settings 0x00F94784..).
class CritterAI : public AIController {
public:
    ~CritterAI() override;
    float AgentRadius() override;
    float Slot16() override;
    int Slot17() override;
    uint32_t Slot18() override;
    bool IsEngaged() override;
    bool WritesEntityTransform() override;
    bool HasNoSpawnClip() override;
    float RootMotionScale() override;
    // States (AIController::state). NOTE: names from use.
    enum State {
        kState_Spawn = 0,
        kState_Idle = 1,
        kState_ScriptAnim = 2,    // plays a clip a script asked for
        kState_Move = 3,
        kState_GoTo = 4,          // walks to a point a script named
        kState_Approach = 5,      // NOTE: names of 5-7 from what they lead to
        kState_Wait = 6,
        kState_Return = 7,
        kState_Flee = 8,
        kState_FleeTurn = 9,
        kState_Charge = 0x0A,
        kState_Attack = 0x0B,
        kState_Notice = 0x0C,
        kState_Dead = 0x0D,
        kState_Gone = 0x0E,
        kState_Perch = 0x0F,      // NOTE: flies to a perch point (see 0x00020100)
        kState_Land = 0x10,
        kState_Perched = 0x11,
        kState_TakeOff = 0x12,
        kState_Hit = 0x13,
    };

    void Attach(Entity* entity) override;
    void Update(float dt) override;
    void OnMessage(const entity::EntityMessage& msg) override;
    float FacingLockRadius() override;
    bool AllowsInteraction() override;
    const char* StateName(int s) override;
    void ExitState() override;
    void OnProxyPointReached() override;
    bool UsesNavigation() override;
    // Slot 52: critters ignore body contacts.
    // @func 0x0001ECC4 CritterAI::OnContact
    void OnContact(physics::ContactPointEvent& event) override { (void)event; }

    void TickEntity(float dt) override;
    void OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value) override;
    void ChooseState() override;
    bool Think(float dt) override;
    void EnterState() override;
    void UpdateState(float dt) override;

    // `point` kept inside the area the critter may roam: the spawner's
    // alternative object box (shrunk by the wander margin), else the
    // bounding radius around the spawn point (0x000212B8).
    ape::Vec3 ClampToWanderArea(const ape::Vec3& point);
    // Flight clip for the way the critter is heading: up, banking left or
    // right, or the move clip (0x000210F8).
    void UpdateFlightClip();
    // Clip played while moving (0x0001F330).
    void SetMoveClip(uint32_t clipHash);
    // Keeps the critter on the ground (0x0001D548) with a probe between two
    // points (0x0001D1E0, TODO).
    void SnapToGround(bool fromSpawnHeight);
    static bool GroundProbe(const ape::Vec3& top, const ape::Vec3& bottom, ape::Vec3& hit);
    // Point to run to, away from the threat `toThreat` points at (0x0001E420).
    ape::Vec3 FleePoint(const ape::Vec3& toThreat);
    // Quick turn while fleeing (part of Think) and a perch point on a rail
    // (TODO 0x00020100).
    void QuickTurn(const Entity& player);
    // Random point to wander to: inside the spawner's alternative object
    // box, else around the spawn point within the bounding radius; kept at
    // the current height unless the critter flies (0x0001E068).
    ape::Vec3 RandomWanderPoint();
    bool FindPerch();

    // Slot 6: the transform goes to the entity only while the critter
    // moved within the last second; avoidance first (when the settings ask
    // for it), and a rigid body that is not driven by the body component
    // is moved along (0x00023B00).
    void ApplyTransform(float dt) override;
    // Slot 65: keeps out of the way of the nearest controller: a player
    // that comes too close makes it flee; others are kept at twice the
    // avoidance radius, the facing turned to pass them (0x00023420).
    void OnNavStep() override;

    float idleDelay = 0.0f;           // +0x138
    float movedTime = 0.0f;           // +0x13C counts down from 1 s after every move
    float quickTurnDelay = 0.0f;      // +0x140
    float wanderMargin = 0.0f;        // +0x144 kept from the edge of the wander area
    float poiDelay = 0.0f;            // +0x148 time until the next point of interest
    ape::Vec3 poiPosition{};          // +0x150
    ape::Vec3 poiDirection{};         // +0x160
    ape::Vec3 boundsMin{};            // +0x170
    ape::Vec3 boundsMax{};            // +0x180
    uint32_t moveClip = 0;            // +0x190
    uint32_t idleClip = 0;            // +0x194
    Entity* attacker = nullptr;       // +0x198 sender of the last hit
    uint32_t hitArgument = 0;         // +0x19C
};

// Player buddies driven by the AI (vtable 0x00B0E1B8, 0x1B0 bytes; settings
// FollowDist / AttackDist / Murray / Bentley).
class PlayerAI : public AIController {
public:
    // Buddy states. NOTE: names from what each state does.
    enum State : int32_t {
        kState_Idle         = 0,    // stands; joins in when the player is threatened or a target shows up
        kState_PlayClip     = 1,    // plays a clip given by a script ("anim" command)
        kState_Follow       = 2,    // keeps its place next to the player
        kState_FollowEntity = 3,    // follows an entity named by a script
        kState_Carry        = 4,    // walks to an entity while the body is driven by root motion
        kState_Attack       = 5,    // goes for the target
        kState_TurnToJump   = 6,    // turns towards a nav goal across a gap
        kState_Jump         = 7,    // jumps to the nav goal
        kState_Walk8        = 8,    // NOTE: entered with a 1 m leash, no other code found
        kState_GotoPos      = 9,    // walks to a point instance ("gotopos" command)
        kState_LinkStep     = 10,   // walks to the next platform of a platform link
        kState_PlatformLink = 11,   // crosses a platform link one platform at a time
        kState_Alerted      = 12,   // the player is threatened: plays the alert clip
        kState_Calm         = 13,   // threat over: plays the calm-down clip, then pops
    };
    ~PlayerAI() override;
    void TickEntity(float dt) override;
    bool Slot24() override;
    bool IsAlly() override;
    bool Slot36() override;
    int NavFilter() override;
    // Byte +0x1A0.
    enum BuddyFlags : uint8_t {
        kBuddy_Flag20 = 0x20,   // set by message 0x50A63D95: joins in when the player is threatened
        kBuddy_Flag40 = 0x40,   // set by 0x00764FA9, cleared by 0x7D2BB408: ignores targets
        kBuddy_LinkReversed = 0x80,   // the platform link is crossed backwards
    };

    void Attach(Entity* entity) override;
    void SetActive(bool active) override;
    void Update(float dt) override;
    void PreUpdate(float dt) override;
    void OnMessage(const entity::EntityMessage& msg) override;
    bool IsSettled() override;
    // Script commands: "Idle", "follow", "anim" (clip in arg1), "return",
    // follow/carry an entity (arg2 names it, value is the leash) and
    // "gotopos" (arg2 names a point instance, value its radius, arg1 the
    // speed "Walk" / "Run" / "Sprint") (0x00024B50).
    void OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value) override;
    const char* StateName(int s) override;
    void OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info) override;
    void ChooseState() override;
    bool Think(float dt) override;
    void EnterState() override;
    void UpdateState(float dt) override;
    void ExitState() override;
    void OnNavGoalChanged() override;
    // The path crosses a platform link: the platforms are woken and kept
    // visible, the link's ends (snapped to the nav mesh) are remembered and
    // the buddy starts crossing (0x000276C4).
    void OnPlatformLink(const NavJumpLink* link, bool reversed) override;

    // Follow mode (0 and 1 lock out hits) (0x00024048).
    void SetMode(int mode);
    // Pops the state stack and resumes the state below.
    void PopState();
    // Puts the buddy next to `point` facing it (0x00024670).
    void WarpTo(const ape::Vec3& point);
    // Re-reads the character and body components (0x0002550C).
    void RefreshComponents();
    // Pad input of the ControlAI component of the buddy's character
    // (0x000250A0): walk along the facing while away from the goal, run
    // (or sprint) when far behind, press attack every fourth frame while
    // the target is in reach.
    void FillControlInput(components::ControlComponent::Input& input);

    // +0x140 place next to the player the AI manager assigns (in the
    // player's frame).
    ape::Vec3 surroundOffset{};
    float carryTime = 0.0f;           // +0x150 time the character has been carrying something while attacking
    // +0x154 targets are only handed over within this distance of
    // startPosition (none when not positive).
    float field_154 = 20.0f;
    // +0x158 speed of the "gotopos" walk: 0 walk, 1 run, 2 sprint. NOTE:
    // Update puts it back to 1 every frame (as on the console).
    int32_t moveSpeed = 0;
    int32_t mode = 0;                 // +0x15C
    ape::Vec3 startPosition{};        // +0x160 guard point (the player's place, or the "gotopos" point)
    const NavJumpLink* platformLink = nullptr;   // +0x170 link being crossed
    int32_t platformStep = 0;         // +0x174 platforms of the link done (the next one is this index)
    Entity* followEntity = nullptr;   // +0x178 entity a script told the buddy to follow
    ape::Vec3 linkStart{};            // +0x180 start of the platform link (on the nav mesh)
    ape::Vec3 linkEnd{};              // +0x190 end of the platform link (on the nav mesh)
    uint8_t buddyFlags = 0;           // +0x1A0

private:
    // Where to stand on a platform entity: its "Land" locator (NOTE: name of
    // hash 0x2AF3A6AD unknown), else the top centre of its body's or its
    // own bounds (0x00025F00).
    static ape::Vec3 PlatformPoint(Entity* platform);
    // The platform to make for next while crossing the link: the link end
    // after the last platform, else the platform before platformStep (in
    // crossing order); linkStart before the first (0x000261BC).
    ape::Vec3 PreviousPlatformPoint() const;
    // Platform `index` in crossing order (null past the end).
    Entity* PlatformAt(int index) const;
    // Requests a nav path to `point` (snapped to the nav mesh) and makes the
    // agent's goal the home position; returns the snapped point.
    ape::Vec3 MoveHomeTo(const ape::Vec3& point);
};

// Boss that runs state patterns per level and spawns ghosts (vtable
// 0x00B0E2F0, 0x180 bytes).
class PatternBossAI : public AIController {
public:
    ~PatternBossAI() override;
    // Slot 2: engaged from the start, the home point where it stands, the
    // arena's height (instance 0xF857B41A) and the timing values; an actor
    // boss takes projectiles only from in front (HitFromFront), starts with
    // full health and fills the boss meter (0x00027A00).
    void Attach(Entity* entity) override;
    // Projectile filter of the boss actor: hits in front of its effect bone
    // (forward along the bone's z axis) and within 1.2 units of its height
    // (0x0002B430).
    static bool HitFromFront(entity::ActorEntity* actor, entity::EntityHitRecord& hit);
    void TickEntity(float dt) override;
    bool IsCharacterDead() override;
    int NavFilter() override;
    void Update(float dt) override;
    void PreUpdate(float dt) override;
    void OnMessage(const entity::EntityMessage& msg) override;
    void OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info) override;
    void ChooseState() override;
    bool Think(float dt) override;
    void ExitState() override;

    // Starts or stops the looping effect script (0x00027E98).
    void SetLoopScript(bool on);
    // Moves the pattern cursor on (wrapping) and enters the state of the
    // pattern step `step` that was due: "Shoot" 4, 0x040A726F 3, "Idle" 2,
    // 0xFB4F8FFE 7, 0xFB497E59 10, anything else "Idle" (0x000296BC).
    void RunPatternStep(uint32_t step);
    // Knocks back the physical entities within 7 m of the boss's effect
    // bone 0x001F31A2 (0x00029118).
    void ShoveNearbyEntities();
    // Traces the beam from the effect bone, burns what blocks it and kills
    // physical entities under it; sizes the beam effect (0x00029868).
    void UpdateBeam();
    void EnterState() override;
    void UpdateState(float dt) override;
    // Next pattern step, or `fallback` without a pattern.
    void NextStep(int fallback);
    // States 2/6/9: takes hits, staggers on the seventh, moves on to `next`
    // after five seconds (part of 0x0002A1B0).
    void UpdateVulnerable(ape::ApeAnimScriptIntVar* hitVar, int next);

    ape::Vec3 bossHome{};                              // +0x140 where it stood when attached
    float invArenaHeight = 1.0f;                       // +0x150 one over the arena's top (instance 0xF857B41A)
    float field_154 = 1.0f;                            // +0x154
    float field_158 = 0.2f;                            // +0x158
    float field_15C = 40.0f;                           // +0x15C
    uint32_t hitCount = 0;                             // +0x160 hits taken while open (seven stagger it)
    ape::ApeAnimScriptInstance* loopScript = nullptr;   // +0x164
    // The attack pattern: step names (hashes) run in turn. NOTE: filled by
    // code not ported yet.
    uint32_t patternCount = 0;                         // +0x168
    const uint32_t* pattern = nullptr;                 // +0x16C
    uint32_t patternCursor = 0;                        // +0x170
    uint32_t field_174 = 0;                            // +0x174
    bool field_178 = false;                            // +0x178
    // NOTE: the console keeps this in the AIController byte at +0x133.
    bool hitReacting = false;
};

// Racer (vtable 0x00B0E428, 0x170 bytes): spawned by a spawner that keeps
// a race track; the spawner ranks its racers by their progress along it.
class RacerAI : public AIController {
public:
    void TickEntity(float dt) override;
    int NavFilter() override;
    void UpdateMovement(float dt) override;
    // racerFlags (+0x164).
    enum RacerFlags : uint32_t {
        // A bounce is pending: `bounceNormal` holds the normal of the contact
        // and the next steering update turns away from it.
        kRacer_Bounce = 1u << 29,
        kRacer_Bit30 = 1u << 30,
        kRacer_Racing = 1u << 31,   // the entity is a racer with a turret model (+0x1FC)
    };
    // Racer states (hash ids; NOTE: the names are descriptions of what the
    // states do, the strings are not known).
    enum RacerState : uint32_t {
        kRacerState_Wander     = 0x82EC0A56u,   // random throttle, reflects off walls, shoots
        kRacerState_Meander    = 0x809A1AA0u,   // heading drifts randomly
        kRacerState_Strafe     = 0xD865EA8Au,   // keeps its distance from the nearest player, shoots
        kRacerState_WaitPlayer = 0xC66F66EFu,   // races once the player is level with it
        kRacerState_Mounted    = 0x9B04E5C6u,   // turret follows the body
        kRacerState_Flee       = 0x04861257u,   // weaves away from the nearest player
        kRacerState_Race       = 0x04102685u,   // follows the spawner's race track
        kRacerState_AlignMove  = 0x026F1EA5u,
        kRacerState_Chase      = 0x7BF02FB1u,   // weaves towards the nearest player, aims the turret
        kRacerState_Orbit      = 0x3F5F1D81u,   // circles the nearest player
        kRacerState_Rank       = 0x001FF464u,
        kRacerState_Stack      = 0x0001223Fu,
        kRacerState_241C53     = 0x00241C53u,
    };

    ~RacerAI() override;
    void Attach(Entity* entity) override;
    void Update(float dt) override;
    void PreUpdate(float dt) override;
    void OnMessage(const entity::EntityMessage& msg) override;
    void OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value) override;
    void OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info) override;
    bool IsCharacterDead() override;
    void ChooseState() override;
    bool Think(float dt) override;
    void EnterState() override;
    void UpdateState(float dt) override;
    void ExitState() override;
    // Slot 75: place in the race (0 = first).
    virtual void SetRacePosition(float position);
    // The entity (type bit 9) moves the way it faces: its heading follows
    // the direction of its z axis (0x0002D8C8).
    void AlignMoveHeading();

    // State handlers (called from UpdateState).
    void UpdateOrbit(float dt);      // 0x0002C518
    void UpdateMeander();            // 0x0002C9A8
    void Shoot();                    // 0x0002CC64
    void UpdateWander(float dt);     // 0x0002CEB0
    void UpdateStrafe(float dt);     // 0x0002D130
    void UpdateFlee(float dt);       // 0x0002D618
    void UpdateRace();               // 0x0002D9B8
    void UpdateTurretAim();          // 0x0002DC20
    void UpdateChase(float dt);      // 0x0002DE70

    float fleeTime = 0.0f;            // +0x134 (the base's settings word; racers keep a timer there)
    float chaseTime = 0.0f;           // +0x138 weave phase while chasing
    float racePosition = 0.0f;        // +0x13C place in the race
    float orbitRadius = 0.0f;         // +0x140 wanted distance from the player
    float orbitAngle = 0.0f;          // +0x144 angle around the player (strafe: side)
    float actionTime = 0.0f;          // +0x148 shot timer / sway phase
    float progress = 0.0f;            // +0x14C position along the race track
    ape::Vec3 bounceNormal{};         // +0x150 see kRacer_Bounce
    hud::HudObject* hud = nullptr;    // +0x160 HUD element 0x2508CAD1
    uint32_t racerFlags = 0;          // +0x164
};

// Race state of a spawner (spawner +0x50, 0x10 bytes).
class RaceTracker {
public:
    // Takes the first level spline whose origin lies within the spawner's
    // radius as the race track (0x0002B870).
    explicit RaceTracker(SpawnerRef* spawner);
    // Re-ranks the racers of `spawner` by their progress along the track and
    // tells each its place (0x0002B618).
    void UpdateRanking(SpawnerRef* spawner);

    uint32_t field_00 = 0;
    ape::world::ApeSplineInstance* track = nullptr;   // +0x04
    // +0x08: racers keep to a band of the track around `bandCentre`
    // (NOTE: set outside the racer code).
    bool useBand = false;
    float bandCentre = 0.0f;                          // +0x0C
};

// Standard enemy (vtable 0x00B0E5B8, 0x1E0 bytes): patrol, cover, turret and
// combat settings.
class EnemyAI : public AIController {
public:
    // Slot 52: a shrunk enemy touched by the player gets the squash
    // message from the player (0xB939F916); in state 40 contacts are
    // disabled; thrown (state 42) it hits the other entity (a non-player
    // gets the message from it), is told once when kEA_Bit1 is set, and
    // turns to face the first wall it hits (0x00033BB0).
    void OnContact(physics::ContactPointEvent& event) override;
    // The target is within the longer of the ranged and far attack ranges
    // and, when the settings ask for it, in sight (0x00034444).
    bool TargetInAttackRange();
    // May attack the target now: always without one; against a player (or
    // an entity without AI) with Enemy.AttackControllerUseTimer only while
    // on screen, one attack every AI.AttackFrequency seconds among all
    // enemies; against characters of type bit 4 one time in four
    // (0x00033568).
    bool AttackAllowed();
    // Picks the next point to search around the attach position and makes it
    // home: search step (field_1C8) 0 the attach position itself, 1 a random
    // horizontal direction Enemy.SearchRange away, later ones that direction
    // turned by 90 degrees each time; snapped to the nav mesh. Heavy enemies
    // keep the attach position with a leash of 5 (0x00030CE0).
    void PickSearchPoint();
    void TickEntity(float dt) override;
    float AgentRadius() override;
    float Slot16() override;
    int Slot17() override;
    uint32_t Slot18() override;
    float TurnInPlaceAngle() override;
    bool CanBeSneakedUpOn() override;
    bool Slot27() override;
    bool Slot28() override;
    void Slot29() override;
    bool IsListedActive() override;
    bool HasNoSpawnClip() override;
    bool IsHeavy() override;
    int Slot46() override;
    // Byte +0x1D0.
    enum EnemyFlagsA : uint8_t {
        kEA_Bit0  = 0x01,   // cleared when pushed
        kEA_Bit1  = 0x02,   // movement held (no root motion); set while pushed
        kEA_Bit3  = 0x08,   // kept when activated
        kEA_Taunt = 0x40,   // wants to taunt
        kEA_Bit7  = 0x80,   // set by event 0
    };
    // Byte +0x1D1.
    enum EnemyFlagsB : uint8_t {
        kEB_Bit1      = 0x02,   // in combat range checks
        kEB_AimPitch  = 0x08,   // the aim follows the target's height
        kEB_Aim       = 0x10,   // bend the spine towards the target
        kEB_LookAt    = 0x20,   // the head looks at the target
        kEB_FarSearch = 0x40,   // nav search radius 500 instead of 50
    };
    // Byte +0x1D2.
    enum EnemyFlagsC : uint8_t {
        kEC_CoverB = 0x40,      // cover clip B ends on the nav mesh (tested when A does not)
        kEC_CoverA = 0x80,      // cover clip A ends on the nav mesh
        kEC_Dead = 0x10,        // Kill() ran
        kEC_Bit5 = 0x20,        // set by slot 29. NOTE: meaning unknown
    };

    ~EnemyAI() override;
    // Settings from the AI component, scale, a stand on the ground below,
    // the cover clips that would end on the nav mesh, health, the movement
    // clip and the first state (turret, combat, patrol or idle); the spawn
    // clip when the settings name one (0x0002EE28).
    void Attach(Entity* entity) override;
    void SetActive(bool active) override;
    void PreUpdate(float dt) override;
    void OnEvent(int kind) override;
    bool AllowsInteraction() override;
    bool IsEngaged() override;
    bool IsCalm() override;
    bool CanBeTakenDown() override;
    bool IsHelpless() override;
    bool IsCharacterDead() override;
    const char* StateName(int s) override;
    void OnAlarm() override;
    void OnAttacked(Entity* attacker) override;
    void OnTauntChance() override;
    float NavSearchRadius() override;
    int NavFilter() override;
    void OnTurnInPlace() override;
    ape::Vec3 FilterRootMotion(const ape::Vec3& step) override;
    void SetTarget(Entity* target) override;
    void UpdateMovement(float dt) override;
    float GravitySpeed() override;
    // Slot 70: after the base, the perception of the target (or the
    // player): engaged enemies keep a target they can see within the combat
    // vision distance; aware ones notice it in their vision cone (heavies:
    // in the cylinder under their flashlight), or anything not disguised and
    // not attacking that comes within the too-close cylinder. Noticing
    // engages (state 0x11) unless a disguise only makes the enemy suspicious
    // (state 0x0E) or plays a clip at it (state 0x0D); a suspicious enemy
    // gives up once the target is far or behind it (0x0003AA78).
    void UpdateTargetInfo(float dt) override;

    void OnProxyPointReached() override;
    void OnNavGoalChanged() override;
    // Slot 12: nothing while caught-up (state 11); the player-caught message
    // takes the player's control away, frames the enemy's head with a fixed
    // camera and engages (state 11); noises are investigated (searching from
    // where they came from, the quiet one only within the hearing height);
    // calls for help are answered within the help height; script messages
    // switch the look-at, aim and aim pitch, scare / shrink reactions, kills
    // and forced states; the rest goes to the base (0x00031008).
    void OnMessage(const entity::EntityMessage& msg) override;
    // Slot 63: walks to the nearest point of the link's landing edge (its
    // start edge when crossed in reverse) (0x0003B984).
    void OnPlatformLink(const NavJumpLink* link, bool reversed) override;

    // Lets go of the target and any claim when engaged (0x0002EC04).
    void Disengage();
    // Enters combat against `target`; the first time also posts the alert
    // game event unless the settings say "CombatAlways" (0x0003094C).
    void Engage(Entity* target);
    // Looks for a better target (0x0002F900).
    void RefreshTarget();
    // Takes over the entity's animation (0x00030A70).
    void LockEntityAnimation();
    // Calls nearby enemies for help (0x00035D44).
    void CallForHelp();
    // Death (once): components and the game are told, the controller leaves
    // combat and the manager, the character's pieces (component 0x12) and
    // component 0x14 are hidden and the body switched off (0x00030AD0).
    void Kill();
    // Slot 51: turns its back, plays the stagger event and lets the body fly
    // with `velocity` for a frame (0x00033A40).
    void ApplyPush(const ape::Vec3& velocity) override;
    // Slot 65: while walking close past the nearest other controller, the
    // facing is turned to pass it 45 degrees off (0x0003BC40).
    void OnNavStep() override;
    // Starts the patrol interaction `clip` with the nearest enemy when the
    // two face each other and both may (0x00039470).
    void TryPatrolInteraction(uint32_t clip);

    // Two patrolling enemies may play an interaction clip with each other:
    // `other` is close enough (between PatrolInteractionMinDist and MaxDist),
    // enough time has passed, the character has the clip and is in one of
    // the calm states (0x00039314).
    bool CanStartPatrolInteraction(AIController* other, uint32_t clip);
    // Turns to `other` and enters the interaction state (13), after a turn
    // in place when it is more than 45 degrees off (0x00039178).
    void StartPatrolInteraction(AIController* other, uint32_t clip);

    // Slot 56: after the base, the clip (and movement, facing, script
    // state) of the new state: idle and return home, turret, cover, patrol,
    // interactions, the attack chooser (close / mid / far / ranged by
    // range, angle and height), reactions, knock-downs and deaths
    // (0x00036DF0).
    void EnterState() override;
    void ExitState() override;
    // Slot 54: reactions that override the state machine: a hit (knock-down,
    // stagger, counter attack or death, by health, weight and whether the
    // enemy was engaged), fatal and ordinary falls, the scare / confuse /
    // shrink reaction (state 0x27) and answering a call for help (combat);
    // true when it chose a state (0x00035DE0).
    bool Think(float dt) override;
    // Part of Think: the reaction to the hit taken since the last update.
    bool ReactToHit(Entity* player);
    // Slot 53: the state that follows the current one once its clip ends
    // (or a rethink is forced): the taunt, the player-down reaction, idle
    // and patrol, turret and cover, the search after an alert, chase and
    // attack choices by range, and the knock-down / stun / sleep chains
    // (0x00034598).
    void ChooseState() override;
    // Slot 57: per-state timers and checks: turret attack and cover timers,
    // the patrol idle timer and following an entity, the chase (attack, or
    // give up and search once the player has been out of sight too long),
    // easing back into cover and to the spawn point, landing from falls and
    // knock-downs, stun and sleep times (0x00039670).
    void UpdateState(float dt) override;
    // Script commands: "Idle", "follow" (an entity), "gotopos", walk a
    // proxy point patrol, "anim", "Turn", "Attack", guard, "return", and
    // forced states (stunned, knocked down, dead...) (0x00032A78).
    void OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value) override;

    // Slot 5: shrink timer (scale), timers, facing (a watched entity, the
    // target or straight ahead), taunts and the player-down reaction, a
    // target check, and the claim of a surround record around the player
    // (giving up and raising the alarm after 8 s without one); then the
    // base update (0x0002F9C0).
    void Update(float dt) override;
    // Slot 49: hits while not dead, not locked out and not blinking: the
    // hit direction by category, stun / shrink / scare / confuse reactions,
    // otherwise damage to the character, and the attacker becomes the
    // target (0x00031E58).
    void OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info) override;
    // Pose callback of the character (installed through the anim event
    // listener): the head looks at the target, the aim weight eases in or
    // out, the aim pitch follows the target's height (plus
    // Enemy.TorsoIKAngleOffset) and the three spine bones (0xB3521F35..37)
    // each get a third of the pitch, weighted, as rotation overrides of the
    // next pose (0x00033F10).
    void UpdateAimPose();
    // Claims the best free surround record around the player (part of Update).
    void ClaimSurroundRecord(float dt);

    Entity* followEntity = nullptr;   // +0x138 entity a script told the enemy to follow
    Entity* faceEntity = nullptr;     // +0x13C entity the enemy keeps facing (cleared when the call for help ends)
    float followDistance = 0.0f;      // +0x140 distance kept from followEntity
    int32_t stateAfterTurn = 0;       // +0x144 state entered once a turn in place ends
    uint8_t field_180 = 0;            // +0x180 hit by a silent attack (kind 8): a non-engaged enemy is knocked out
    uint8_t field_181 = 0;            // +0x181 a call for help was heard (answered by Think)
    uint32_t proxyClip = 0;           // +0x184 clip named by the reached proxy point
    uint32_t moveClip = 0;            // +0x188 movement clip a script asked for ("Walk" by default)
    uint32_t lastHitReaction = 0;     // +0x128 reaction of the last hit
    ape::Vec3 hitDirection{};         // +0x150 direction of the last hit (flat, unit)
    float lastDt = 0.0f;              // +0x18C frame time of the last update
    float field_194 = 0.0f;           // +0x194 counts up every update. NOTE: reader not ported
    ape::Vec3 field_160{};            // +0x160 direction faced in the interaction states (9, 10)
    float field_190 = 0.0f;           // +0x190 height of the entity when a knock-down / fall state began
    float attackTimer = 0.0f;         // +0x198 (InitialAttackTime on activation; turret attack interval)
    float idleTimer = 0.0f;           // +0x19C PatrolIdleMinTime..MaxTime when idling on patrol or as a turret
    float field_1A0 = 0.0f;           // +0x1A0 suspicion time left (3 s after the disguise clip 0xCF24F066)
    float fallTime = 0.0f;            // +0x1A4 time spent higher than AI.FatalFallDist above the ground
    float reactionTime = 0.0f;        // +0x1AC length of the last scare / confuse / shrink reaction
    float field_1B0 = 0.0f;           // +0x1B0 NOTE: interactions are refused while positive
    // +0x1B4 NOTE: compared with PatrolInteractionMinTime (seconds since the
    // last patrol interaction).
    float patrolInteractionTime = 0.0f;
    float field_1B8 = 0.0f;           // +0x1B8 time engaged without a surround record
    float aimPitch = 0.0f;            // +0x1BC pitch (radians) to the target the spine bends by
    float field_1C0 = 0.0f;           // +0x1C0
    float aimWeight = 0.0f;           // +0x1C4 0..1, eases in while aiming (2 per second)
    // +0x1A8 shrink time left (AI.ShrinkTime when shrunk): the scale eases
    // to AI.ShrinkScale over AI.ShrinkInterpTime and back at the end.
    float shrinkTimer = 0.0f;
    uint32_t field_1C8 = 0;           // +0x1C8
    int32_t visionBone = -1;          // +0x1CC bone named by Enemy_VisionAttachBone
    uint8_t enemyFlagsA = 0;          // +0x1D0
    uint8_t enemyFlagsB = 0;          // +0x1D1
    uint8_t enemyFlagsC = 0;          // +0x1D2
};

// Watcher with awareness, vision and detection cylinder settings (vtable
// 0x00B0E750, 0x150 bytes) and a variant of it (vtable 0x00B0EDA0, 0x1F0
// bytes; its code lies outside this range).
class SentryAI : public AIController {
public:
    ~SentryAI() override;
    float Slot16() override;
    int Slot17() override;
    uint32_t Slot18() override;
    bool CanPitch() override;
    void Attach(Entity* entity) override;
    void Update(float dt) override;
    void OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info) override;
    float GravitySpeed() override;
    bool CanBeSneakedUpOn() override;
    bool IsSettled() override;
    bool ShouldApplyGravity(const ape::Vec3& velocity) override;
    void ExitState() override;
    void OnProxyPointReached() override;
    void UpdateMovement(float dt) override;
    // Slot 41: the entity is woken (slot 44 with false) and the command
    // picks the state: 0x7BF02FB1 alert `arg2`'s entity (state 2),
    // 0x2D1F6F46 play clip `arg1` in state 0, 0x002237D4/0x9EA78345 idle
    // (state 0, clip `arg1`), 0xA4244B56 go to proxy point `arg2` (state 1),
    // 0x8FE13130 stop the animation and choose a state (0x0003C650).
    void OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value) override;
    // Slot 70: with awareness on, the (scripted) player is noticed inside
    // the detection cylinder, or seen from the vision bone (vision cone and
    // line of sight); the sentry then turns to state 4 and alerts its
    // receiver (0x0003C208).
    void UpdateTargetInfo(float dt) override;
    // Slot 12: alarms and hits alert the sentry (state 4), noises within
    // the audio alert cylinder make it investigate (state 3), switches for
    // vision (field_13E) and noise escalation (field_13D), and the "player
    // caught" message 0x9A986484 takes the player's control away (0x0003C990).
    void OnMessage(const entity::EntityMessage& msg) override;
    // Slot 53 (0x0003D0D8).
    void ChooseState() override;
    // Slots 56/57 (0x0003D350 / 0x0003D7C8). States: 0 idle, 1 walking to a
    // proxy point, 2 keeping formation with the alert receiver, 3
    // investigating a noise, 4 alerted, 5 after the alert.
    void EnterState() override;
    void UpdateState(float dt) override;

    Entity* alertReceiver = nullptr;  // +0x138 told when the sentry is hit
    uint8_t settled = 0;              // +0x13C
    uint8_t field_13D = 0;            // +0x13D
    uint8_t field_13E = 1;            // +0x13E
    uint32_t idleClip = 0;            // +0x140
    uint32_t field_144 = 0;           // +0x144 clip played while moving
    ape::Vec3 noisePosition{};        // +0xF0 (controller block) where the last noise came from
};
// The variant is Grizz's ice cave sentry ("Entity.BismarqueIceCave.*"
// tuning): between actions it either plays an impatient animation facing its
// digging machine or looks around (away from the machine or at the player),
// and hits are only counted on its butt (a capsule along a bone).
class SentryAIVariant : public SentryAI {
public:
    ~SentryAIVariant() override;
    static constexpr int kDartCount = 3;

    void Attach(Entity* entity) override;
    void Detach() override;
    void Update(float dt) override;
    void OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info) override;
    bool IsSeeThroughLayer(int layer) override;

    float actionTimer = 0.0f;          // +0x148 time to the next idle action
    Entity* diggingMachine = nullptr;  // +0x154 ("DiggingMachineInst"; referenced)
    int32_t buttHits = 0;              // +0x158
    // +0x15C attached children released on detach. NOTE: assumed to be the
    // darts stuck in it ("DartDef").
    Entity* darts[kDartCount] = {};
};

// Bosses (vtables 0x00B0E888, 0x00B0E9C0, 0x00B0EAF8, 0x00B0EC30).
// Bismarque's attack patterns: per fight phase three lists of steps (the
// normal one and two alternatives picked by the controller's mode bits).
struct BismarqueStep {          // 0x2C bytes
    int32_t kind = 0;           // +0x00 0-12, see BismarqueAI::EnterStepState
    // +0x04 animation choices: each entry names up to three clips (picked by
    // the caller), `entryCount` of them are used.
    struct ClipSet {
        uint32_t clips[3];
    };
    ClipSet entries[3] = {};
    uint32_t entryCount = 0;    // +0x28
    // The wait and lunge steps (states 0 and 32) keep a time in seconds
    // in the first word instead of a clip.
    float Duration() const
    {
        float seconds;
        std::memcpy(&seconds, &entries[0].clips[0], sizeof(seconds));
        return seconds;
    }
};
struct BismarqueStepList {
    const BismarqueStep* steps = nullptr;   // +0x00
    uint32_t field_04 = 0;
    uint16_t count = 0;                     // +0x08
    uint16_t field_0A = 0;
};
struct BismarquePhase {         // 0x74 bytes
    float healthScale = 1.0f;   // +0x00 Bismarque's health in this phase (times Entity.Bismarque.Health)
    void* const* qteSets = nullptr;    // +0x04 the QTE pattern sets (BismarqueAI::QtePatternSet), count at +0x0C
    uint32_t field_08 = 0;
    uint16_t field_0C = 0;      // +0x0C
    uint16_t field_0E = 0;
    uint8_t field_10[8];
    BismarqueStepList normal;   // +0x18
    uint8_t field_24[0x08];
    // +0x2C names of the barrier attack's parts that spawn the alternative
    // barrier (BismarqueAI::attackDefs[2]); the other parts spawn attackDefs[1].
    BismarqueStepList altBarrierParts;     // items are uint32_t names
    uint8_t field_38[0x08];
    BismarqueStepList modeB;    // +0x40 controller mode bit 31
    uint8_t field_4C[0x08];
    BismarqueStepList modeC;    // +0x54 controller mode bit 30 (wins over bit 31)
    uint8_t field_60[0x08];
    uint32_t stalactiteCount = 0;   // +0x68 ground markers BismarqueAI::SpawnStalactiteMarkers places
    uint32_t splineName = 0;    // +0x6C level spline of the phase (when it has normal steps)
    float field_70 = 0.0f;      // +0x70 scaled by Entity.Bismarque.Health into BismarqueAI +0x2FC
};
// Bismarque's fight description: the component of type 0x30 his character
// returns from virtual slot 17.
struct BismarquePattern : entity::EntityComponent {
    static constexpr uint32_t kComponentType = 0x30;
    // A level data list: entries and their count.
    template <class T> struct List {
        const T* items = nullptr;   // +0x00
        uint32_t field_04 = 0;
        uint16_t count = 0;         // +0x08
        uint16_t field_0A = 0;
        uint32_t field_0C = 0;
        uint32_t field_10 = 0;
    };
    // Two point instances (by name) making one retreat point.
    struct RetreatPointNames {
        uint32_t point = 0;
        uint32_t partner = 0;
    };
    uint8_t field_18[0x08];
    List<uint32_t> spawnerNames;           // +0x20 spawners the attacks use
    List<RetreatPointNames> retreatPoints; // +0x34
    // +0x48 parts of the barrier attack entity (attackDefNames[0]) where
    // the barriers spawn.
    struct NameList {
        const uint32_t* items = nullptr;
        uint32_t field_04 = 0;
        uint16_t count = 0;         // +0x08
        uint16_t field_0A = 0;
        uint32_t field_0C = 0;
    };
    NameList barrierParts;
    BismarquePhase phases[3];              // +0x58, one per fight phase
    uint32_t field_1B4 = 0;
    uint32_t travelSplineName = 0;         // +0x1B8 level spline of the travel steps
    uint32_t attackDefNames[3] = {};       // +0x1BC entity definitions of the attacks
};

class BismarqueAI : public AIController {
public:
    // Slot 52: the player's body passes through his while he charges
    // (states 13/14); running into a wall (static geometry, layers 1 and
    // 23, steeper than 60 degrees) ends the charge run (3 -> 4, 13 -> 14)
    // (0x00048D30).
    void OnContact(physics::ContactPointEvent& event) override;
    // Empty lists and pool, no attack running, the counter attack and QTE
    // intro timers at their tuning maxima (0x000175FC).
    BismarqueAI();
    // Frees the boss's lists (their element types are not decoded).
    ~BismarqueAI() override;
    bool AllowsInteraction() override;
    bool IsBoss() override;
    // Slot 3: gives the two cull handles back, drops the target, clears the
    // player's +0x1AC reference, leaves the listener groups, releases the
    // effect object and the markers, the QTE buttons and the attack, the
    // fight camera and the player's follow element block, then the base
    // (0x0003F4E0).
    void Detach() override;
    void OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info) override;
    int NavFilter() override;
    ape::Vec3 GetTargetPosition() override;
    bool Think(float dt) override;
    float GravitySpeed() override;
    // Slot 5: the base update, then the blizzard wind field follows the
    // character, and the target is always the player (0x0003F8B0).
    void Update(float dt) override;

    // Moves the two ground markers to their anchors (0x0004399C).
    void UpdateMarkers();
    // Shows or hides the two ground markers (0x00043A80).
    void SetMarkersVisible(bool first, bool second);
    // Weight of moving to `point` facing `direction`: lower distance and
    // turning count better with the default (negative) weights (0x00044318).
    float ScoreTargetPoint(const ape::Vec3& point, const ape::Vec3& direction) const;
    // Walks the travel spline from the point nearest Bismarque both ways in
    // steps of half a metre (16 each) and makes home the last point found
    // that scores better than the starting one; field_240 takes the tangent
    // of the last point tried (0x000443F8).
    void PickTravelPoint();
    // Counter attack cool-down ran out and the player is close (0x00046638).
    bool CounterAttackReady(float dt);
    // Once the current clip is done (or the idle clip plays): plays a turn
    // clip toward the side of `facing` while it is more than
    // Entity.Bismarque.TurnAnimMinAngle off the forward axis, else the idle
    // clip of the state (0x000463A8).
    void UpdateTurnClip();

    // Step list of the current phase for the current mode.
    const BismarqueStepList& CurrentSteps() const;
    // The current step (0x0003E040).
    const BismarqueStep& CurrentStep() const;
    // Moves to the next step; past the last one the attack ends (0x00042D5C).
    void AdvanceStep();
    // Enters the AI state of the current step's kind (0x0003E0CC).
    void EnterStepState();

    uint32_t modeFlags = 0;                // +0x204 bit 30 mode C, bit 31 mode B
    // Where the player character (when it has type bit 1) will be `dt`
    // seconds from now, extrapolated with field_210 (NOTE: read as the
    // player's velocity; its writer is not ported); the origin without a
    // player (0x007353C8).
    ape::Vec3 PredictPlayerPosition(float dt) const;
    // +0x220 effect manager handles of the two foot trails (the ice
    // skating ribbons; the low half is cleared when one ends).
    uint32_t footTrails[2] = {};
    // Slot 7: the boss meters show (hidden in states 23-25); a queued hit
    // is applied (stopping at the phase's health threshold, which in the
    // beatdown state 27 ends the phase: the phase script's state, and
    // state 28 or, after the last phase, 30); the foot trails follow his
    // feet while they are at the ice level (0x0003FAE8).
    void TickEntity(float dt) override;
    // +0x2FC..+0x308 a hit waiting for TickEntity. NOTE: the writer is not
    // ported.
    float phaseHealthThreshold = 0.0f;     // +0x2FC
    Entity* queuedHitSource = nullptr;     // +0x300
    float queuedHitAmount = 0.0f;          // +0x304
    bool hitQueued = false;                // +0x308 bit 31
    // +0x270 the script whose states mark the beatdown phases. NOTE: the
    // writer is not ported.
    ape::ApeAnimScriptInstance* phaseScript = nullptr;
    AICameraMode* fightCamera = nullptr;   // +0x26C the strafe camera mode of the fight
    // Slot 2: sets up the fight: listener groups, health, the playfield
    // centre, the blizzard (off), the pattern and its spawners, retreat
    // points and travel spline, the QTE HUD, markers, button templates and
    // triggers, the strafe camera, then the first phase (or a debug jump
    // to the minigame or beatdown states) and the two hand bones (0x0003E4D8).
    void Attach(Entity* entity) override;
    int32_t bones[2] = {-1, -1};           // +0x228 the feet: bones 0x7BF1ACBB / 0x7BF1ACC1 of the character
    EntityComponent* fxComponent = nullptr;     // +0x268 the character's FX power component (type 0x17)
    // +0x274 entity definitions 0x3F039EAC, 0x28CF76CC and 0xF393A4E2.
    // NOTE: names not known.
    entity::EntityDef* spawnDefs[3] = {};
    entity::EntityDef* attackDefs[3] = {};      // +0x2DC the pattern's attackDefNames
    // +0x284 the blizzard: a wind field that follows the character (deleted
    // on detach).
    WindSystem* blizzard = nullptr;
    uint32_t field_2B8 = 0;                // +0x2B8 index of the QTE button in play
    int32_t currentAttack = -1;            // +0x250 -1 between attacks
    int32_t stepIndex = 0;                 // +0x254
    const BismarquePattern* pattern = nullptr;   // +0x264
    int32_t phase = 0;                     // +0x2CC
    ape::world::ApeObj* markers[2] = {};   // +0x290
    ape::world::ApeObj* anchors[2] = {};   // +0x298
    float counterCooldown = 0.0f;          // +0x2EC
    // Lists whose element types are not decoded (records of the sizes the
    // constructor gives).
    template <size_t N> struct Record { uint8_t bytes[N]; };
    // +0x134 the buttons of the QTE game (0x70 bytes each). NOTE: only the
    // fields used by the ported code are named.
    // One button of a QTE pattern (0x14 bytes).
    struct QteKey {
        uint32_t kind;                        // +0x00 which button (0-3, picks the template and script)
        float time;                           // +0x04 when the button is due
        uint32_t field_08;
        uint32_t field_0C;
        uint8_t field_10;                     // +0x10 NOTE: handed to the button script (0x71FE8003)
        uint8_t field_11[3];
    };
    // A QTE pattern: its keys in order.
    struct QteKeyList {
        const QteKey* keys;                   // +0x00
        uint32_t field_04;
        uint16_t count;                       // +0x08
    };
    // The patterns one QTE round picks from (one at random).
    struct QtePatternSet {
        const QteKeyList* const* patterns;    // +0x00
        uint32_t field_04;
        uint16_t count;                       // +0x08
    };
    struct QteButton {
        ape::Vec3 position;                   // +0x00 where it starts moving
        // +0x10 / +0x20 inner control points of the Bezier curve the button
        // follows towards the player's side.
        ape::Vec3 control1;
        ape::Vec3 control2;
        ape::Vec3 target;                     // +0x30 where it moves to
        const QteKey* key;                    // +0x40
        ape::world::ApeObj* object;           // +0x44 the button's object
        ape::world::ApeObj* locator;          // +0x48 the child named after the button's kind
        float locatorZ;                       // +0x4C the locator's local z
        ape::ApeAnimScriptInstance* script;   // +0x50
        float interpTime;                     // +0x54
        float delay;                          // +0x58
        float revealTimer;                    // +0x5C question mark shows when it runs out
        float pressTimer;                     // +0x60 the button stays shifted while it runs
        bool done;                            // +0x64
        uint8_t field_65[0xB];
    };
    ape::ApeTArray<QteButton> qteButtons{0x10};          // +0x134
    // Sends the buttons not done yet back to the start line beside the
    // first anchor (their targets along the detect bar by their key time),
    // one after another (the last first, `skip` buttons fewer) (0x00043784).
    void RestartQteButtons(int skip);
    // A new QTE round: the buttons still out fly off to the end of the
    // detect bar one after another, the first QTE trigger is enabled, the
    // effect script goes to its QTE state (0x8C0A3A7E), a random pattern of
    // the phase's QTE set field_2B0 is made into buttons (template clones
    // with their script), the ground markers are shown at their anchors and
    // the new buttons are brought in (0x00043BC0).
    void StartQteRound();
    // +0x2A0 button templates by key kind (3, 1, 2, 0). NOTE: writer not ported.
    ape::world::ApeObj* qteTemplates[4] = {};
    int32_t qteSet = 0;                    // +0x2B0 QTE pattern set of the phase. NOTE: writer not ported
    int32_t qteSetCount = 0;               // +0x2B4 number of QTE sets of the phase
    // In state 0x19 and with no cutscene queued: hides (or shows) the two
    // ground markers and switches the attack effect scripts to their hidden
    // (0x8C3F8D2E) or shown (0x28298107) state (0x00041A08).
    void SetFightVisualsHidden(bool hidden);
    // +0x148 the spawners of the pattern (one per spawner name) and the
    // indices into it that are free (+0x15C).
    ape::ApeTArray<Spawner*> spawners{0x40, nullptr, true};    // +0x148
    ape::ApeTArray<uint32_t> freeIds{0x40, nullptr, true};    // +0x15C ids returned by ClearAttackRecords
    // +0x170 the stalactite ground markers placed at spawners
    // (SpawnStalactiteMarkers); a record holds its spawner slot until cleared.
    struct AttackRecord {
        ape::Vec3 field_00;                   // +0x00 zero when created
        Spawner* spawner;                     // +0x10
        // +0x14 the stalactite that fell (or the spawner's live object);
        // set: the id is not recycled.
        WorldObject* stalactite;
        Entity* entity;                       // +0x18
        uint32_t field_1C;
        uint32_t id;                          // +0x20
        uint8_t field_24[0x0C];
    };
    ape::ApeTArray<AttackRecord> attackRecords{0x40, nullptr, true}; // +0x170
    // +0x184 the points Bismarque retreats to (each a world object and a
    // word not read here).
    struct RetreatPoint {
        ape::world::ApeObj* object;
        ape::world::ApeObj* partner;    // NOTE: the second point of the pair, not read here
    };
    ape::ApeTArray<RetreatPoint> retreatPoints{8};      // +0x184
    // The retreat point farthest from the player and Bismarque together (on
    // the ground plane) that lies ahead of Bismarque; a random one when none
    // does; null without points (0x000447E8).
    RetreatPoint* PickRetreatPoint();
    // +0x198 shock-wave rings expanding from where Bismarque stood (message
    // 0xC3BDFD8D, which also spawns the spawnDefs[2] effect entity there):
    // UpdateState grows them by AttackRing.Speed and hits the player on the band.
    struct AttackRing {
        ape::Vec3 position;
        float radius;
        uint8_t field_14[0x0C];
    };
    ape::ApeTArray<AttackRing> attackRings{4};
    // Where a ray from one metre above `point` straight down (20 m, layer
    // filter 5) first hits; one metre above `point` when nothing is hit
    // (0x00040AE8).
    static ape::Vec3 GroundBelow(const ape::Vec3& point);
    // A ground marker for a falling stalactite near where the player will be
    // (Stalactite.PredictFutureTime ahead, a metre off in a random
    // direction), pushed clear of the other markers (Stalactite.Diameter)
    // and kept in the playfield; its record holds the drop point
    // Stalactite.GroundOffset above the ground (inlined in OnMessage).
    void AddStalactiteMarker();
    // Slot 12: the fight script's messages: stalactite markers (placed,
    // turned mid / end coloured, dropped, spawner driven), the blizzard on
    // and off, the barrier attack and its throw, barriers and stalactites
    // going away, the effect phase script, skate blur, the fight visuals,
    // repelling the player, health loot and pickups; then the base
    // (0x00041B78).
    void OnMessage(const entity::EntityMessage& msg) override;
    // +0x1AC the player's last ten velocities; field_210 is their average.
    ape::Vec3 playerVelocitySamples[10] = {};
    Vec3History playerVelocities;
    // Slot 55: per-frame state logic: the player's velocity average, the
    // attack rings, the step timer, the thrown barriers, the strafe camera
    // settings of the state (beatdown, ice barrier close / far, normal), then
    // the state's own work (travel, chase, charge with the whale splash hit,
    // the super ice slice range, retreat, ground smash start, the QTE button
    // flights and the button game itself, the beatdown punches, the next
    // phase), facing the goal while walking and the state clock (0x00046718).
    void UpdateState(float dt) override;
    // Copies one camera tuning set into the strafe camera's target settings.
    void SetFightCamera(float fov, float interp, float fovInterp, float gimbalRadius, float angleHome,
                        const float* targetOffset);
    // The QTE button game step of hud state 1 (the buttons reach Bismarque's
    // bar and he plays their clips) or 3 (the player presses them as they
    // cross the player's bar) (inline in UpdateState).
    void UpdateQteGame(float dt, int side);
    // +0x1C4 ice barriers spawned this attack, waiting to be thrown.
    ape::ApeTArray<Entity*> pendingBarriers{0x40, nullptr, true};
    // +0x1D8 barriers of the current attack that are the alternative kind.
    ape::ApeTArray<Entity*> altBarriers{0x40, nullptr, true};
    // Places Entity.Bismarque phase's stalactiteCount ground markers
    // (spawnDefs[1]) below the free spawners nearest the player, each
    // taking its spawner slot into an attack record (0x000404E0).
    void SpawnStalactiteMarkers();
    // Starts the ice barrier attack: spawns the attack entity (attackDefs[0])
    // above Bismarque (Entity.Bismarque.IceBarrier.YOffset) and a barrier at
    // each of its parts, then repels the player and enters the first step's
    // state (0x00041314).
    void StartBarrierAttack();
    // +0x1EC ice barriers being thrown, each with its throw delay.
    struct ThrownBarrier {
        Entity* entity;
        float delay;
    };
    ape::ApeTArray<ThrownBarrier> thrownBarriers{0x40, nullptr, true};
    Entity* field_200 = nullptr;           // +0x200 an entity the attack spawned (killed by ClearAttack)
    // Kills what the current attack spawned (the barriers' scripts hear
    // 0x879F2BDA first) and forgets the attack (0x0003F260).
    void ClearAttack();
    // Moves the waiting barriers to the thrown list, every second one
    // delayed by Entity.Bismarque.IceBarrier.ThrowOffsetTimemax, and clears
    // the player character's +0x1AC reference (0x00040208).
    void ThrowBarriers();
    // Releases a QTE button's object and ends its script (0x0003F444).
    void ReleaseQteButton(QteButton& button);
    // Switches the two QTE trigger volumes on or off (0x00043B20).
    void SetQteTriggersEnabled(bool first, bool second);
    // Keeps `pos` inside the playfield circle around the centre object,
    // `margin` (plus `ring` times twice the margin) inside its bound
    // radius (0x00040E90).
    void ClampToPlayfield(float margin, ape::Vec3& pos, uint32_t ring) const;
    // Throws the player character away from Bismarque when it stands within
    // Entity.Bismarque.RepelPlayer.MaxDist on the ground plane: up at
    // RepelPlayer.UpAngle, with the air force when it is AirHeight or more
    // above him, playing the knock back clip (0x00040FB0).
    void RepelPlayer();
    // Enters the current phase: health, phase timer, spline and the effect
    // script's phase states (0x0003E280).
    void StartPhase();
    // Plays clip `which` of the current step's current entry (0x000446A0).
    void PlayStepClip(int which);
    // Kills the entities of the attack records and recycles their ids (0x0004038C).
    void ClearAttackRecords();
    // Slot 41: script commands switch states or phases (0x000400D4).
    void OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value) override;
    // Slot 19: distance the current clip's root motion still covers (0x00048F48).
    float FacingLockRadius() override;
    Entity* qteTriggers[2] = {};           // +0x2BC
    // Slot 58: leaving the QTE game (25) or its failure state (27) ends the
    // effect script's state, gives the player back to its own controller and
    // idles its AI; the QTE game also closes its HUD element, disables the
    // QTE triggers, hides the markers, releases the buttons, enables the
    // 0x2C4 trigger and the player's follow element and marks the player
    // (class bit 0). States 0, 3, 13, 18, 20 and the QTE game clear the
    // flags0 bits 2 and 4 (0x00048750).
    void ExitState() override;
    // Slot 56: the set-up of each state (once per entry; a step state
    // re-entered without a step change is skipped): the travel and retreat
    // moves pick their goal and start walking, the attack states play their
    // clip (some with the effect script's matching state), the QTE game
    // takes over the player, the cutscene states queue their cutscene, the
    // ground smash scales its root motion to reach the playfield centre
    // (0x000449A8).
    void EnterState() override;
    float stepTimer = 0.0f;                // +0x2E8 time left in a timed step (wait, stun, barrier throw)
    float field_2F8 = 0.0f;                // +0x2F8 NOTE: zeroed when the QTE fails
    RetreatPoint* retreatTarget = nullptr; // +0x280 the retreat point of states 17/18
    // Slot 53: the state after the one that ended (once the clip is done):
    // most attack states end their step (AdvanceStep, some first clearing
    // the flags0 bits 2 and 4), the multi-clip attack (11) replays state 9
    // for each clip set of the step, others chain to their follow-up state;
    // state 21 freezes the root motion; unknown states reset the clip loops
    // (0x00042E30).
    void ChooseState() override;
    // Ends the current step: the flags0 bits 2 and 4 are cleared first
    // (inline in ChooseState).
    void EndStep();
    // The spline the next travel step follows becomes the current one
    // (+0x2D8 / +0x2F0) (inline in ChooseState).
    void TakeNextTravelSpline();
    ape::world::ApeObj* nextTravelSpline = nullptr;   // +0x2D0 NOTE: writer not ported
    ape::world::ApeObj* travelSpline = nullptr;       // +0x2D8
    float travelLength = 0.0f;             // +0x2F0 length of travelSpline (0 without)
    int32_t qteHudState = 0;               // +0x288 NOTE: 2/3 play the HUD element's state 4 first
    hud::HudObject* qteHud = nullptr;      // +0x28C NOTE: writer not ported
    Entity* qteEndTrigger = nullptr;       // +0x2C4 NOTE: writer not ported
    ape::world::ApeObj* playfieldCentre = nullptr;   // +0x25C
    int32_t clipEntry = 0;                 // +0x258 entry of the current step's clip sets
    ape::ApeAnimScriptInstance* effectScript = nullptr;   // +0x270
    void* phaseSpline = nullptr;           // +0x2D4
    float phaseTimer = 0.0f;               // +0x2FC
    ape::Vec3 field_210{};                 // +0x210 velocity PredictPlayerPosition extrapolates with
    uint16_t field_220 = 0, field_222 = 0; // +0x220
    uint16_t field_224 = 0, field_226 = 0; // +0x224
    uint32_t field_230 = 0;                // +0x230
    ape::Vec3 field_240{0.0f, 0.0f, 1.0f, 0.0f};   // +0x240 a direction (the engine's default forward)
    float qteIntroDelay = 0.0f;            // +0x2C8 Entity.Bismarque.QTE.Game.IntroDelayTimeMax
    // +0x308 beatdown flags: bit 31 a punch landed (damage pending), bit 30
    // the next punch comes from the other side, bit 29 the health loot was
    // thrown.
    uint32_t field_308 = 0;
    enum BeatdownFlags : uint32_t {
        kBeat_Landed   = 0x80000000u,
        kBeat_LeftSide = 0x40000000u,
        kBeat_Looted   = 0x20000000u,
    };
    float punchCooldown = 0.0f;            // +0x2F4
    Entity* beatdownPuncher = nullptr;     // +0x300 the player who landed the last punch
    float beatdownDamage = 0.0f;           // +0x304 damage of the pending punch
    // While beaten down: the player's punch buttons (pad 0 bits 4/5), once
    // the cool-down is over, or `forced`, play the next punch clip (sides
    // alternate) and make the player character play the matching idle
    // clip; the first unforced punch throws out the health loot; the punch
    // lands with Entity.Bismarque.BeatdownSmackDamage (1000 when forced)
    // (0x000460A0).
    void BeatdownPunch(float dt, bool forced);
};
class ElJefeAI : public AIController {
public:
    ~ElJefeAI() override;
    void SetActive(bool active) override;
    void TickEntity(float dt) override;
    bool IsBoss() override;
    // One fight stage (0x14 bytes from +0x19C).
    struct Stage {
        Entity* trigger = nullptr;       // +0x00 the stage's trigger volume ("Trigger_EJA_S..")
        AIProxyPoint* point = nullptr;   // +0x04 where El Jefe stands
        AIProxyPoint* head = nullptr;    // +0x08 first point of the stage's chain
        uint32_t field_0C = 0;           // +0x0C compared with field_6DC
        uint32_t field_10 = 0;
    };
    static constexpr int kMaxStages = 32;     // +0x19C..+0x41B (cleared as one block on attach)
    static constexpr int kMaxSpawned = 0x80;  // NOTE: capacity assumed (array runs up to +0x91C)

    // Slot 49: during a tower fight his own reflected projectiles count
    // towards the dizzy state; dizzy (state 18) he takes the damage and
    // plays a hit clip that depends on the player's move (0x0004E728).
    void OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info) override;
    // Slot 54: a hit that takes his health under the tower's threshold ends
    // the tower (state 16, or 20 at the last tower); enough reflected hits
    // make him dizzy (state 18) (0x0004F530).
    bool Think(float dt) override;
    int32_t reflectedHits = 0;          // +0x6E4
    bool dizzyStarted = false;          // +0x714
    void Detach() override;
    ape::Vec3 GetTargetPosition() override;
    void OnTauntChance() override;

    Stage stages[kMaxStages];           // +0x19C
    // +0x41C NOTE: read as a stage record (ChooseState tests its point);
    // writer not ported.
    Stage* field_41C = nullptr;
    // +0x420 the fire rings (five 8-byte records): a ring grows from his
    // proxy point until it passes FireRingRange.
    struct FireRing {
        bool active = false;            // +0x00
        bool large = false;             // +0x01 the Large* tunings apply
        float radius = 0.0f;            // +0x04
    };
    static constexpr int kFireRings = 5;
    FireRing fireRings[kFireRings];
    // Grows the fire rings; the player inside a ring's band (FireRingRadius
    // either side of it, up to FireRingHeight above its centre) is knocked
    // down; dynamic bodies there get a push of 10 away from the centre and
    // the scripted entities among them are collected into `spawned`
    // (0x0004C478). Nothing while the player is no scripted entity.
    void UpdateFireRings(float dt);
    // +0x6EC / +0x6F0 the grid attack (state 14): the next cell of the
    // tower's grid pattern (two characters per cell) and the cell count.
    int32_t field_6EC = 0;
    int32_t field_6F0 = 0;
    float gridTimer = 0.0f;             // +0x6E8 time to the next wave of the grid pattern
    // Slot 57: on the stage points (states 0-2) he stands on his proxy point
    // and starts the stage move (16) once the player is in the stage's
    // proxy trigger (outside the towers); the grid attack (14) throws the
    // next wave of the tower's grid pattern every GridAttackRate seconds;
    // dizzy (18) he recovers (19) after the tower's stunned time
    // (0x00050EB8).
    void UpdateState(float dt) override;
    bool field_715 = false;             // +0x715 NOTE: with field_6DC 1 the stage moves end in state 16
    uint8_t field_6F9 = 0;              // +0x6F9 cleared on every state exit
    uint8_t field_6FA = 0;              // +0x6FA cleared on every state exit
    // Slot 58: leaving the first walk of stage 4 collects the entities of
    // its arena box (once); leaving state 16 steps to the next proxy point,
    // stands him on it with his body on and switches off the stage's trigger
    // volumes; states 9-12 and 17 reset his time scale (17 also clears the
    // boss flag), 18 lets its script finish, 6 makes a default camera on top
    // reload its target settings. Every exit drops his hit volumes
    // (0x000515A4).
    void ExitState() override;
    // Slot 53: nothing while the game holds the AI back (game world
    // +0x128214) or once he has won (20) or lost (21); without a living
    // player state 21; the dizzy state (18) plays its loop again, state 14
    // repeats until field_6EC reaches field_6F0 (then 15), 13 goes on to 14
    // and 8 to 9; otherwise the tower pattern of the current tower (or of
    // the stage arena reached) runs its next letter, a stage move command
    // walks (state 5, or 4 / 16 at the ends) and other stages idle (0 or 4)
    // (0x0004EF38).
    void ChooseState() override;
    int32_t stageIndex = 0;             // +0x704
    // Stage set-ups of the arena (NOTE: names from their effects: the
    // trigger volumes, props and tower health thresholds they switch).
    // Kills (or, with `keep`, collects into `spawned`) the scripted entities
    // in the world box [min, max] (0x00049060).
    void ClearArenaBox(const ape::Vec3& min, const ape::Vec3& max, bool keep);
    void EnterStage1Arena();    // 0x0004979C
    void EnterStage1();         // 0x000499F8
    void EnterStage2();         // 0x00049C58
    void EnterStage3();         // 0x0004941C
    void ShowStage1Props();     // 0x000495A0
    // The player is alive, El Jefe is not in state 16, his current stage is
    // the one of `field_6DC` and the tower `towerName` names has been reached
    // (0x0004B200). NOTE: name from the checks.
    bool TowerReady() const;
    // Knocks the first collected entity out (a plain hit from El Jefe) and
    // lets go of it; the last one takes its place (0x0004B33C).
    void KnockOutSpawned();
    // Runs the current letter of a tower attack pattern and moves on to the
    // next one (wrapping); each letter starts an attack state, two of them
    // with their clip played at `speed` (0x0004E9E8). Without a tower ready
    // he goes back to state 0.
    void RunPatternStep(float speed, const char* pattern);
    int32_t patternPos = 0;             // +0x6E0 letter of the pattern played next
    // Counts the lightning timer down; when it runs out a random one of the
    // ten lightning scripts plays and the timer is re-armed (0x0004B4A8).
    void UpdateLightning(float dt);
    uint32_t field_6DC = 0;             // +0x6DC compared with the current stage's word +0x0C
    float lightningTimer = 0.0f;        // +0x700
    // +0x708 0x93D8EE68 / 69 / 6A: towers 1-3; other values say how the
    // stage point moves on (see Slot50).
    uint32_t towerName = 0;
    // Slot 50: moves the current stage's point along its chain as the
    // command in towerName says: to a random point, the next one (wrapping;
    // skipped once after field_713), the next one or none at the end, none,
    // or the one nearest the target (0x00051B5C).
    void Slot50() override;
    bool stage3Arena = false;           // +0x70E
    // +0x190.. the cliff trigger volumes of the towers ("TriggerCliff_Tower1"
    // to 3), switched per stage.
    Entity* stageTriggers[3] = {};
    // Slot 2: collects the arena's trigger volumes by name (proxy point
    // triggers, the stage triggers "Trigger_EJA_Sgg_nn" with their proxy
    // points "SAIProxyPt_EJA_nn_A", the tower cliffs), resets the fight,
    // restores the arena of the checkpoint the tracked job was saved at,
    // and puts him on his proxy point in state 4 (0x0004A5A8).
    void Attach(Entity* entity) override;
    // The arena after the second tower (0x00049E78).
    void EnterStage2Done();
    Entity* proxyTriggers[20] = {};     // +0x134 "Trigger_ProxyPt_ElJefe02".. (by number - 2)
    Entity* towerTriggers[3] = {};      // +0x184 stage triggers whose stage is a tower
    int32_t towerStages[3] = {};        // +0x6D0 the stage of each tower
    // +0x450 the cells of the grid attack (twenty 0x20-byte records): a
    // fire ball spawned at El Jefe arcs onto the cell, then the cell burns.
    // `timer` counts the three phases down: the throw (GridAttackTellDuration),
    // the arc landing (GridAttackArcDuration) and the damage
    // (GridAttackDamageDuration).
    struct GridCell {
        float timer = 0.0f;                 // +0x00 > 0 while the cell is active
        Entity* effect = nullptr;           // +0x04 the spawned fire ball entity
        uint32_t field_08[2] = {};
        ape::Vec3 position{};               // +0x10 where it lands
    };
    static constexpr int kGridCells = 20;
    GridCell gridCells[kGridCells];
    // Advances the grid attack cells: the fire balls fly from El Jefe to
    // their cells on an arc, land (script state 0x80F43146), burn (0x2D0C9231,
    // then 0x083FFBAD half a second before the end) and hurt the player
    // standing within 1.5 m with a knockback hit (0x0004B640).
    void UpdateGridAttack(float dt);
    // The electric beam: a box hit volume 26 m long (13 below the bone and
    // 0.5 x 1 wide, 0.5 x 3 in state 9) on bone `bone`, knocking down with
    // ElectricBeamDamage (0x0004BCF0).
    void AddBeamHitVolume(uint32_t bone);
    // Each frame of the beam: the combat hit volumes move (a new one is put
    // on `bone` with `restartVolume`), and every scripted entity with a
    // body within ElectricBeamRadius (measured flat) of the beam, which
    // runs ElectricBeamRange down the bone's y axis, takes a knockdown hit
    // (0x0004BE50).
    void UpdateElectricBeam(float dt, uint32_t bone, bool restartVolume);
    // +0x6F4 counts down to a tint flash of El Jefe (7.25, his opacity
    // colour). NOTE: the writer is not ported.
    float tintTimer = 0.0f;
    float beamTimer = 0.0f;             // +0x6FC a new beam hit volume every half second
    uint8_t field_711 = 0, field_716 = 0;
    bool towerScriptOn = false;         // +0x712 his tower script state (0x864CBFBB) is set
    // Slot 4: fire rings, beams (field_6F9 / field_6FA: bones 0x92915E04 /
    // 0x92915E05), grid attack; unless the character is out of play (flags
    // bits 5/6, outside state 16) the lightning, the collected entities'
    // knock-outs and the base update. With the player a scripted character:
    // the strafe camera between him and the player while a tower is ready
    // (settings by state), a spline camera on top looks at him in the
    // right stages, the tint timer, the stage props and triggers that come
    // with the player entering the arena triggers, the stage whose trigger
    // holds the player (or whose tower is ready) becomes current, facing the
    // target, and on a tower the paired action (state 17) once the player
    // is within PairedActionDist (0x0004CCF8).
    void Update(float dt) override;
    // Messages (then the base handling): the large / small fire ring
    // (the first one plays the stage's taunt), the roar throwing a nearby
    // player back, the beams on and off, the paired action's damage, the
    // spark thrown when he recovers from dizziness, the arena boxes cleared
    // and the step flag 0x713 (0x0004DC28).
    void OnMessage(const entity::EntityMessage& msg) override;
    // Slot 56: the clip (or one-shot setup) of each state: the stage moves
    // and attacks of the current tower command, the beams (9), the grid
    // attack's reset (14), the tower going down (16: camera and body off,
    // the stage's cut scene or set-up, the next stage), the paired action
    // (17: both characters placed, the camera cut, the tower's cut scene),
    // dizzy (18), the finale (20) (0x0004F7A8).
    void EnterState() override;
    bool stage1Arena = false;           // +0x70C
    bool stage2Reached = false;         // +0x70D
    bool stage2Cleared = false;         // +0x70F
    bool stage3Reached = false;         // +0x710
    uint8_t field_713 = 0;              // +0x713
    int32_t spawnedCount = 0;           // +0x718
    Entity* spawned[kMaxSpawned] = {};  // +0x71C entities the fight spawned
    AICameraMode* camera = nullptr;     // +0x91C
};
// Switches off the two trigger volumes of El Jefe's arena (0x000496CC).
void ElJefeDisableArenaTriggers();

class MsDecibelAI : public AIController {
public:
    ~MsDecibelAI() override;
    // Slot 2: binds the two glass block sets (groups from
    // Entity.MsDecibel.Glass.Row1-7), shows the two platform rigs, makes the
    // five lane spline definitions ("Spline_Rail_Music<n>", 37 points) with
    // their instances (tags of spline 0xD7B5B5E2), spawns the 256 lane notes
    // ("INST_MusicNoteA<n>"), resets the fight and enters state 0
    // (0x00052748).
    void Attach(Entity* entity) override;
    // Slot 56: per state the clip she plays; the intro (3) also resets the
    // lane notes, the shield burst (4) fires sixteen notes, the bounce
    // states keep her root motion vertical, the charge (18) lets the players
    // target again, the cut scene (23) stops her body and the end (25)
    // hides her and posts the fight's last goal event (0x00058A00).
    void EnterState() override;
    // Slot 57: the glass sequence (2), the lanes (3), the shield (4), the
    // beatdown time (5), the note spray (10), the projectile volley (14),
    // the trunk swipe (17) and the final dash at the satellites (19, 20)
    // (0x0005A6A0).
    void UpdateState(float dt) override;
    void TickEntity(float dt) override;
    bool IsEngaged() override;
    bool IsBoss() override;
    ape::Vec3 GetTargetPosition() override;
    float GravitySpeed() override;
    void OnTauntChance() override;
    void OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value) override;
    // Messages: the shock wave starts (two messages), the platform flag
    // (+0x1850) goes on or off, and she moves to the previous patrol point or
    // to the final phase's point (entering phase 9); then the base handling.
    void OnMessage(const entity::EntityMessage& msg) override;
    // Slot 49: hits only count while she is open to them (state 5, or state
    // 12 after three seconds) and come from the right attack (flag bit 12,
    // category 1); outside phase 9 they hurt her character. The side she
    // dodges to next is drawn at random unless the attack says.
    void OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info) override;

    // Slot 3: the script gets state 0xB39ED94D; the stage objects and the
    // fight's spawned entities are released, the player loses flag 6 of
    // byte +0x2C6, the fight camera goes, the manager's word +0x24 is
    // cleared, then the base (0x000530B8).
    void Detach() override;
    // Starts the fight (called by a level script command) (0x0005BB08).
    void Start();
    // The stretch of the fight spline between the point instances `from`
    // and `to` (their closest spline parameters; 0 and 1 without them)
    // (0x0005BA08, set by a level script command).
    void SetSplineStretch(uint32_t from, uint32_t to);
    // Switches the fight phase: the state it starts in, the attack pattern,
    // the platform rig and its lanes (phases 3 and 8), the strafe camera of
    // the final phase (9) and her health capped at the phase's threshold;
    // the player's radar is cleared and hidden (0x00053A80).
    void SetPhase(int phase);
    // Catches the fight up with the tracked goal of the job manager: each of
    // the fight's goals stands for a phase (and one for state 25)
    // (0x00054110).
    void SyncPhaseWithGoal();
    // A player that comes within Entity.MsDecibel.Platform.CounterAttackDist
    // (on the ground plane) while Ms Decibel is not in states 5, 9, 11 or 12
    // triggers the counter attack (state 9), using up one of the counted
    // ones (0x000544B8).
    void CheckCounterAttack();
    // A player that drops below the platform (y 42) is put back on it (at
    // y 42.3); in states 7-8 and 13-17 a player within the counter attack
    // distance triggers the counter attack like CheckCounterAttack
    // (0x000542C0).
    void KeepPlayerOnPlatform();
    // Grows the final phase's shock wave ring; a player standing on the ring
    // (within its height and radius) is hit. The ring ends at its range
    // (0x000545E0).
    void UpdateShockWave(float dt);
    float shockWaveRadius = 0.0f;   // +0x183C
    bool shockWaveActive = false;   // +0x1840
    bool field_1850 = false;        // +0x1850 NOTE: set and cleared by level messages, meaning unknown
    // Slot 58: leaving a state: the intro (3) hides the stage set-up, takes
    // the fight's spawned entities to script state 0x879F2BDA and drops the
    // intro camera; the glass block state (2) puts the blocks down; the
    // final camera (19) goes; the open pose (5) restores the time scale;
    // leaving state 23 puts her on her patrol point; state 0 shows her.
    // Afterwards a default camera on top of the camera stack reloads its
    // target settings (0x0005B430).
    void ExitState() override;
    Entity* stageEntities[2] = {};  // +0x6D0 / +0x6D4 NOTE: shown by the intro, roles unknown
    // +0x6DC the lane notes ("INST_MusicNoteA<n>"; released, killing them, on detach).
    static constexpr int kMaxSpawned = 256;
    Entity* spawned[kMaxSpawned] = {};
    // +0x13DC / +0x13F0 the five lanes of the platform set-up: spline
    // definitions rebuilt along the platform rig's bone chain and the spline
    // instances made of them (counted references).
    ape::world::ApeSplineDef* stageObjectsA[5] = {};
    ape::world::ApeObj* stageObjectsB[5] = {};
    // +0x6D8 the platform rig of the running platform phase (one of
    // stageEntities).
    Entity* laneRig = nullptr;
    // +0x140C tags the lane spline instances carry (those of spline 0xD7B5B5E2).
    ape::world::ApeTagData* laneTags = nullptr;
    float glassSequenceTime = 0.0f; // +0x144 time since the last glass group shattered (state 2)
    int32_t glassGroup = 0;         // +0x148 glass group (0..2) shattering next
    // The lane notes (+0x6DC spawned): a ring of the notes travelling down
    // the lanes from noteTail to noteHead.
    float noteSpawnTimer = 0.0f;    // +0x6C8 time since the last beat
    uint8_t noteHead = 0;           // +0x6CC
    uint8_t noteTail = 0;           // +0x6CD
    float noteTime[256] = {};       // +0xADC seconds each note has travelled
    int32_t noteLane[256] = {};     // +0xEDC lane of each note
    uint8_t field_12DC[256] = {};   // +0x12DC NOTE: cleared on launch, never read here
    // +0x1408 the lane the music camera follows (the player's spline, then the middle lane).
    ape::world::ApeSplineInstance* cameraLane = nullptr;
    bool field_1821 = false;        // +0x1821 NOTE: cleared by Attach
    // Launches the next lane note on `lane` with `time` already travelled.
    void LaunchNote(int lane, float time);
    // The final dash hits a satellite: her character takes damage, the
    // satellite is detached and destroyed and state 21 starts.
    void CrashIntoSatellite(int index);
    // Rebuilds the five lane splines along the rig's chain of 37 bones
    // (from bone 0x047052BE + 36 down to it), each offset sideways by -2, -4,
    // 0, 4 or 8 m and 0.2 m up, with tangents along the bones' z axes a third
    // of the distance to the previous point long (0x000533A0).
    void BuildLaneSplines();
    float musicNoteTime = 0.0f;     // +0x1410 time the final phase's notes have been flying
    entity::EntityDef* musicNoteDef = nullptr;   // +0x1414 definition 0x6ED5FCC6
    // Spawns a music note (an entity of musicNoteDef named
    // "INST_Shield_<state time>") at `frame`, flying along its z axis at
    // `speed`; it is kept (counted) until detach. Nothing happens once 256
    // are kept (0x00058488).
    void SpawnMusicNote(const ape::Matrix34& frame, float speed);
    // The final phase's note shield: every Entity.MsDecibel.ShieldSpawnRate
    // sixtieths of a second a note leaves from 7.2 units above her, turned
    // about the up axis by ShieldOffset1 plus ShieldSpinRate degrees per
    // second of the state, at ShieldSpeedBase plus a speed that swings
    // between ShieldSpeedAddMin and Max over ShieldCycleDuration (times
    // ShieldSpread) (0x0005A388).
    void SpawnShieldNotes();
    // The final phase's music notes: dead ones are dropped (released), a
    // live one within 1.5 units of the player hits the player (impact of
    // Entity.MsDecibel.Final.MusicNoteDamage away from Ms Decibel's
    // position) (0x000560A0).
    void UpdateMusicNotes(float dt);
    // +0x1418 entities released without killing on detach (count +0x1818):
    // the music notes of the final phase.
    static constexpr int kMaxReleased = 256;
    Entity* releasedOnDetach[kMaxReleased] = {};
    int32_t releasedCount = 0;      // +0x1818
    camera::CameraMode* introCamera = nullptr;    // +0x1404
    camera::CameraMode* finalCamera = nullptr;    // +0x1844 removed when state 19 ends
    AICameraMode* fightCamera = nullptr;   // +0x1848
    Entity* field_184C = nullptr;   // +0x184C the satellite the final camera frames (cleared with it)
    // +0x182C the four satellites of the final phase (SetUpFight).
    Entity* satellites[4] = {};
    // The final phase's satellite camera: with the player within
    // Entity.MsDecibel.Final.SatCamDist of the nearest satellite, a fixed
    // camera frames the satellite, Ms Decibel and the player from the side
    // (SatCamOffsetY up, backed off by SatCamOffsetZ plus the player's
    // distance from the satellite line times SatCamZMulSly and the line's
    // length times SatCamZMulSpread); it is replaced when the nearest
    // satellite changes and removed when none is close (0x00059E48).
    void UpdateSatelliteCamera();
    // The platform phases' lanes: the rig's lane lights, the lane splines
    // rebuilt, the lane attacks and the intro camera (0x00054880).
    void UpdatePlatformLanes(float dt);
    // Slot 4: keeps the player as her (counted) target; nothing while there
    // is none, while her character is out of play (flags bits 5/6, unless
    // in state 23) or in state 25. Base update, music notes and screen,
    // the fight's set-up two frames in; then the strafe camera of the
    // platform phases (2, 4, 7: shield settings, or the stunned ones by the
    // player's distance in state 5) and the final phase (9: the bounce
    // settings in states 11/12), her cull distance, the shock wave, the
    // counter attack checks, the win state (24) once the player is dead,
    // standing on her patrol point, facing the player and catching up with
    // the goal. While the game holds the AI back (or in state 23) only the
    // intro's lanes run (state 3) (0x00056468).
    void Update(float dt) override;
    // Slot 54: a hit (kF1_Hit) stops the player's scripted animation and
    // sends her script 0x04190F85; in the final phase enough hits make her
    // charge (state 18). Otherwise a platform phase whose health threshold
    // she has fallen to ends: the phase's goal event is posted, her health
    // capped, she steps back to the previous patrol point, the fight camera
    // goes and the cut scene state (23) starts (phases 4 and 7 with their
    // jump-off point and clip); above the threshold she staggers (state 5)
    // (0x00057E30).
    bool Think(float dt) override;
    // The fight's set-up (from the first update): the stage entities and the
    // four satellites ("8FA1420B".."0E" with type bit 1) are looked up, the
    // stage objects made, the phase caught up with the job's goal, and she
    // stands on the patrol point of the phase (unless in phase 9)
    // (0x00055A60).
    void SetUpFight();
    // Spawns the video screen ("JumboTron", entity definition 0x459E5C35)
    // and takes the fight spline (0x2102BA9E) with the parameters of its
    // stretch; the screen's view (the game world's silhouette view), camera,
    // geometry and material are looked up, the controller becomes the AI
    // manager's render listener and its render pass starts clean (0x00055558).
    void SpawnStage();
    // Slot 8: records the screen's view of the frame from the stage camera
    // with the main view's depth range and aspect (0x000570A4).
    void OnMainView(agl::AglRenderTarget* view) override;
    // Slot 9 (render thread): draws last frame's screen view (0x00057178).
    void OnRenderFrame() override;
    // The screen's view pass: the background gradient, the singer drawn
    // with her own light groups, and the view's texture put on the screen
    // material (0x00056ED0).
    void RecordScreenView(const agl::AglRenderTarget& mainView);
    // The screen can show a view: view, stage camera, screen material and
    // screen entity are all there.
    bool ScreenViewReady() const;
    Entity* screenEntity = nullptr;                  // +0x1828 child 0x4245F7C0 of field_1824
    agl::AglRenderTarget* screenView = nullptr;      // +0x1874 the game world's silhouette view
    ape::world::ApeObj* screenGeom = nullptr;        // +0x1878 geometry 0xA5C3BEA6
    agl::AglMaterial* screenMaterial = nullptr;      // +0x187C its material 0xE0228A41
    ape::world::ApeCameraDef* stageCamera = nullptr; // +0x1880 camera definition 0x55519E27
    Entity* singer = nullptr;                        // +0x1884 entity 0xFB7FA14D shown on the screen
    bool field_140 = false;         // +0x140 set by SetUpFight
    // +0x6CE set by SetUpFight unless the fight resumed in a platform phase:
    // the platform intro then plays (lights scroll in, lanes hidden).
    bool playPlatformIntro = false;
    Entity* field_1824 = nullptr;   // +0x1824 entity 0x03C5B722
    // +0x1854 the stage's video screen ("JumboTron") that slides along the
    // fight spline; released (killed) on detach when still alive.
    Entity* jumboTron = nullptr;
    float jumboTronParam = 0.0f;    // +0x1858 its spline parameter
    // Slides the video screen along the fight spline towards the point
    // closest to the player (or to a point in front of the camera with
    // Entity.MsDecibel.JumboTron.PosTypeCamera), at most
    // Entity.MsDecibel.JumboTron.MaxSpeed per second and within the stretch;
    // it faces along the spline, upright (0x00055E10).
    void MoveJumboTron(float dt);

    int32_t phase = 0;         // +0x134
    // +0x138 position in the current attack pattern; the counter attack
    // steps it back once so the interrupted attack comes again.
    int32_t patternStep = 0;
    // +0x13C attack pattern in use (Entity.MsDecibel.Pattern_*: Platform1-3,
    // Final1-4).
    int32_t pattern = 0;
    // The state of the pattern's next letter (W 16, M 13, H 7, B 11, anything
    // else or the end 12), stepping on.
    int NextPatternState();
    // Slot 53: the state after the one that just ended (the pattern's next
    // attack, the follow-ups of the multi-part attacks, the cut-scene
    // intro (3) and the open pose (5)) (0x00057848).
    void ChooseState() override;
    // One glass block of the stage (0x14 bytes): the block and the arm that
    // raises it ("INST_GlassBlockA<row><column>" / "INST_GlassBlockArmA..").
    struct GlassBlock {
        Entity* arm = nullptr;      // +0x00
        Entity* block = nullptr;    // +0x04
        float timer = 0.0f;         // +0x08
        int32_t state = 0;          // +0x0C 3 raising, 4 down
        uint32_t field_10 = 0;      // +0x10
        // Finds the block of row `row + rowBase` and column `column` (both
        // counted from 0) and its arm, marks both busy and hides them; the
        // block starts down (0x00052080).
        void Bind(int row, int column, int rowBase);
        // The block's cycle: down (0) until its timer runs out, then it
        // leaves its arm and resonates (1, wobbling up and down), shatters
        // back onto the arm (2), is reset (3, unless all reset at once) and
        // goes down again with a new random timer (0x00052250).
        void Update(float dt);
    };
    static constexpr int kGlassRows = 5;
    static constexpr int kGlassColumns = 7;
    // +0x14C two sets of blocks (phases up to 1 use the first).
    GlassBlock glassBlocks[2][kGlassRows][kGlassColumns];
    // Shows every block of the current set with its arm raised (script
    // state "Up", arm animation at its end) and starts it raising
    // (0x00058848).
    void RaiseGlassBlocks();
    ape::world::ApeSplineInstance* spline = nullptr;   // +0x185C
    ape::world::ApeObj* stretchFrom = nullptr;          // +0x1860
    ape::world::ApeObj* stretchTo = nullptr;            // +0x1864
    float stretchStart = 0.0f;                          // +0x1868
    float stretchEnd = 1.0f;                            // +0x186C
    int32_t hitsTaken = 0;     // +0x181C
    bool dodgeSide = false;    // +0x1820
    // +0x1870 set by Start(): the screen snaps to its place on the next move.
    bool started = false;
};
class ParadoxAI : public AIController {
public:
    ~ParadoxAI() override;
    void TickEntity(float dt) override;
    bool IsEngaged() override;
    bool IsBoss() override;
    bool Think(float dt) override;
    bool IsSettled() override;
    void OnTauntChance() override;
    void OnDamaged(float amount, uint32_t kind, const AIDamageInfo* info) override;
    float GravitySpeed() override;
    // Slot 41: command 0xCC65890A also switches to the camera of the
    // current phase; every command is kept with its value for the next
    // think (0x0005FA08).
    void OnScriptCommand(uint32_t command, uint32_t arg1, uint32_t arg2, float value) override;
    // Drops the phase camera, attaches the fight camera to the player
    // (once; it then forwards the player's animation) and plays the camera
    // clip `name` on it, blending over `interp` (0x0005E990). In phase 3
    // sixteen clips are swapped for their phase 3 versions.
    void PlayCamera(uint32_t name, float interp);
    // Carries out a script command the fight queued (OnScriptCommand) with
    // its value (0x0005D418): 0x7DC65D58 settles once Paradox's health would
    // fall to the phase's threshold (2/3, 1/3, 0 of the maximum) after a
    // hit, else enters state 9; 0x03D3B14D / 0x989ED0A3 enter states 7 /
    // 10; 0xCC65890A brings the hidden HUD bar back and hides bar 1 (or
    // settles when field_1FE asked for it). The value goes to field_1CC
    // (field_1D8 for 0xCC65890A).
    void RunCommand(uint32_t command, float value);
    // The QTE buttons player 0 just pressed (0x0005C228): button 1 in state
    // 9 strikes (Paradox and the player play the alternating strike clips,
    // or the phase ends at its health threshold), button 1 during the clash
    // plays the next clash pair (or settles after field_1D8 seconds), and
    // the button of the shown HUD bar (field_1E0) hides it, runs the
    // 0x3DD810B9 script and may play a random camera clip.
    void HandleQteInput();
    // Slot 2: the fight starts: the game camera becomes the fight camera
    // (blend restarted, reset every 0.1 s), Paradox and the player get a
    // bounding radius of 20, the boss meter shows Paradox, Paradox joins
    // listener group 0xF11D508E, the fight state is reset, the arena entity
    // 0x4E16D4BE and the four HUD bars are looked up, and state 0 begins.
    void Attach(Entity* entity) override;
    // Slot 3: leaves the listener groups and the boss state, takes the fight
    // camera off the player and its two modes off it, sends the player's
    // script state 0xBC1BA9E7 and deactivates the player, then the base.
    void Detach() override;
    // In states 0 and 1 a strafe camera keeps the player and Paradox in view
    // (created on the fight camera when missing, following the player's
    // height); in any other state it is removed (0x0005C848).
    void UpdateStrafeCamera();
    // Slot 5: the base update; then, with a player and a game camera (it
    // becomes the fight camera), a queued command runs (one think late), the
    // spline movement and the strafe camera update; the attack tell slows
    // Paradox, the player and the fight camera's clip to
    // Entity.Paradox.Attack.TellTimeScale; a hidden HUD bar comes back after
    // field_1C8 seconds (going on from state 7 to 8, or from state 10 to the
    // phase cut scene); the player is held still and the QTE input is read
    // (0x0005D728).
    void Update(float dt) override;
    // The spline movement (phase splines in phaseObjects, current one
    // traversalStep): in states 0 and 12 Paradox stands a quarter along the
    // spline facing along it; in state 1 he jumps from the previous spline
    // onto it in an arc; grinding (2, 3) he slides along at
    // Entity.Paradox.GrindSpeed, jumping to the next spline once he is
    // Entity.Paradox.GrindJumpLead along (state 3, the jump clip by
    // direction), turned on his side; in other states he stands on the
    // spline with the player four metres ahead, facing him (0x0005CA28).
    void UpdateSplineMove(float dt);
    ape::world::ApeSplineInstance* PhaseSpline(int index) const;

    // Phase 1 begins: the five objects named by the arena entity's script
    // (object variables 0x11A825BA, 0x7D63B6B9, 0xE91F47B8, 0x54DAD8B7,
    // 0xC09669B6; null when missing) become the phase objects, and the
    // controller returns to state 0 (0x0005E470).
    void StartPhaseOne();
    // Phase 3: the player's body stops, the level spline 0x829A7FC5 becomes
    // the only phase object, Paradox's health drops to a third and state 4
    // begins (0x0005DBA0).
    void StartPhaseThree();
    // The grind version of phase 3: the player's body stops, Paradox starts
    // GrindInitialLead along the first of the eleven grind splines
    // (0x48A30841..49, 0xCBBE000F/10, the phase objects), his health drops
    // to a third and state 2 begins (0x0005DD20). NOTE: the caller is not
    // known.
    void StartGrindPhase();
    // Phase 2: the player's body stops, the five objects named by the arena
    // script's variables 0xF9E58103, 0x65A11202, 0xD15CA301, 0xB6B2CE06 and
    // 0x226E5F05 become the phase objects, Paradox's health drops to two
    // thirds and state 0 begins (0x0005E178).
    void StartPhaseTwo();
    // The next of the four clash animation pairs (one to three steps on,
    // drawn at random): the player plays its half, Paradox the other
    // (0x0005BFD0).
    void PlayClashPair();
    // Slot 53: state 9 plays its clip, state 8 (after 0.1 s) plays the
    // phase's cut scene and goes on to state 6, whose clip Paradox and the
    // player play together; state 3 returns to 2 and state 1 to 0
    // (0x0005FAF8).
    void ChooseState() override;
    // Takes the fight camera off the player (when attached there) and
    // replaces the phase camera with a fixed camera at the current view
    // (0x0005FE40).
    void FreezeCamera();
    // Once a phase cut scene is pending (field_200): shows the HUD bar of
    // field_1D4 again (when field_1FF asked for it), takes the fight camera
    // off the player, gives the player character back (costumes on, inactive,
    // script state 0xBC1BA9E7, body stopped), stops the phase's sequence and
    // clears the game's boss flag (0x0005E6A4).
    void FinishPhaseSequence();
    // The phase cut scene begins (once, until FinishPhaseSequence): the
    // current game camera becomes the fight camera, an actor player
    // character drops its profile outfits, takes the weapon 0xFE11127C, is
    // activated and enters script state 0x24099D19, and the game's boss flag
    // is set (0x00060100).
    void BeginPhaseSequence();
    // Slot 57: per state, the clips Paradox (and the player) play; states
    // 5, 7, 9 and 10 also hide the current HUD bar; 4 begins the phase
    // sequence with its phase camera; 8 plays the fight camera's clip,
    // disables the phase sequence, pauses Paradox's and the player's
    // animation and starts two one-shot scripts; 13 freezes the camera and
    // puts the game in state 5 of layer 1 (0x00060238).
    void EnterState() override;
    // Hides the HUD bar of field_1D4 once (states 5, 7, 9, 10).
    void HideCurrentBar();
    // Shows HUD bar `bar` (-1: none) as the QTE prompt in the clash state 6,
    // putting back a hidden bar first and dropping the old prompt.
    void ShowPromptBar(int32_t bar);
    // Slot 12: nothing without a player character (type bit 1); the fight
    // scripts drive the bars (which bar is current, prompts, hide/show
    // and their timings), the phases (start one to three, the grind phase,
    // the end of the phase sequence with its "phase done" game event),
    // camera clips, the player's clips and damage, the test sequence, phase
    // splines, and the lose state 13; then the base handles it (0x0005ECB8).
    void OnMessage(const entity::EntityMessage& msg) override;
    // Slot 58: states 7, 9 and 10 end after field_1CC seconds (9 also plays
    // the phase cut scene), state 4 ends when the fight camera's clip is
    // done; in state 0 (not in phase 3) the player coming near makes the
    // arena play its next traversal step (state 1), or after the last one a
    // close player in state 3 starts the clash (state 4) (0x00061178).
    void UpdateState(float dt) override;
    // Slot 56: leaving states 7 and 10 marks Paradox settled and shows the
    // current HUD bar again (when it was hidden); leaving 8 stops the phase
    // sequence, leaving 6 clears field_1C0 (0x000616C4).
    void ExitState() override;

    int32_t phase = 0;            // +0x134
    int32_t traversalStep = 0;    // +0x138 arena traversal steps played this phase
    float splineParam = 0.0f;     // +0x13C where Paradox is on the current phase spline (0..1)
    ape::Vec3 grindJumpFrom{};    // +0x150 where the jump to the next spline started
    int32_t phaseObjectCount = 0;               // +0x140
    ape::ApeRefCounted* phaseObjects[16] = {};  // +0x160 (room up to +0x1A0)
    entity::GameCamera* fightCamera = nullptr;          // +0x1A0 attached to the player during the fight
    camera::StrafeCameraMode* strafeMode = nullptr;    // +0x1A4
    camera::CameraMode* cameraMode = nullptr;          // +0x1A8 the phase camera (PlayCamera)
    Entity* arena = nullptr;      // +0x1AC NOTE: the entity whose script names the phase objects
    float field_1BC = 1.0f;       // +0x1BC
    float tellTime = 0.0f;        // +0x1C0 attack tell: Paradox and the player play slowed down while positive
    float field_1C8 = 1.0f;       // +0x1C8
    float field_1C4 = 0.0f;       // +0x1C4 set to -field_1BC when the bar hides
    float field_1CC = 5.0f;       // +0x1CC
    float playerHoldTime = 0.0f;  // +0x1D0 the player's body is held still while positive
    uint32_t field_1D4 = 1;       // +0x1D4
    float field_1D8 = 0.0f;       // +0x1D8 value of the last 0xCC65890A command
    uint32_t field_1DC = 0;       // +0x1DC
    int32_t field_1E0 = -1;       // +0x1E0
    int32_t clashPair = 0;        // +0x1E4 index of the last clash animation pair
    uint32_t field_1E8 = 0;       // +0x1E8 one-shot script started with state 8
    hud::HudObject* bars[4] = {}; // +0x1EC clones (0x821DC31F) of HUD elements 0x392E4B66, 0xF92BBACF, 0xDD6C1E82, 0xE573C33A
    bool field_1FC = false;       // +0x1FC a strike or clash input is pending
    bool field_200 = false;       // +0x200
    bool field_1FD = false;       // +0x1FD
    bool field_1FE = false;       // +0x1FE
    bool field_1FF = false;       // +0x1FF
    bool field_202 = false;       // +0x202
    bool cameraOnPlayer = false;  // +0x203 the fight camera is attached to the player
    uint32_t pendingCommand = 0;  // +0x1B0
    float pendingValue = 0.0f;    // +0x1B4
    bool hasPendingCommand = false;   // +0x1B8
    uint8_t settled = 0;       // +0x201
};

} // namespace ai
} // namespace levels
} // namespace sly
