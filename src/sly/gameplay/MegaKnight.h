// openTIT - Mega knight boss (entity vtable 0x00B1DAB0, 0x440 bytes) and its
// twelve phases (0x00303D38-0x0031AF50).
//
// The boss is an actor whose layer 0 state is the index of the running phase.
// Each phase is a small state machine (vtable base 0x00B1DCA8) with an anim
// script; its layer 0 states are named by a per-phase table and entering a
// state switches the script to the state of the same name. When a phase
// reports it is done the boss picks the next one from the behaviour lists of
// its definition (MegaKnightBehavior.h).
//
// Only part of the boss is ported: the phase framework, the small phase
// methods, the phase switch and the helpers they use. The big per-frame
// functions (boss Update 0x0030F798, the phases' updates, the behaviour
// runner 0x0030E1E0) are TODO.
#pragma once

#include "sly/entity/ActorEntities.h"
#include "sly/game/GameMath.h"
#include "sly/game/Tween.h"
#include "sly/gameplay/MegaKnightBehavior.h"
#include "sly/gameplay/StateMachine.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; }
namespace ape::world { class ApeObj; class ApeSplineInstance; }
namespace sly { class Spawner; }
namespace sly::camera { class FixedCameraMode; }
namespace sly::entity { class GameCamera; }

namespace sly {
namespace gameplay {

class MegaKnight;

// Phase ids (the boss's layer 0 state; names from the table 0x00AD9928).
enum MegaKnightPhaseId : int32_t {
    kMKPhase_Idle = 0,
    kMKPhase_Laser = 1,
    kMKPhase_LaserQuick = 2,
    kMKPhase_GroundSmash = 3,
    kMKPhase_MonitorPlatform = 4,
    kMKPhase_ShootPlatform = 5,
    kMKPhase_BlockShot = 6,
    kMKPhase_RopeAttached = 7,
    kMKPhase_ShoulderHit = 8,
    kMKPhase_Struggle = 9,
    kMKPhase_TargetHit = 10,
    kMKPhase_TowerShake = 11,
    kMKPhase_Count = 12,
    kMKPhase_None = 0xFF,
};

// Two objects shown or hidden together (0x0C bytes; boss +0x32C and +0x338).
struct MegaKnightObjectPair {
    entity::Entity* objects[2] = {};   // +0x00 / +0x04
    bool shown[2] = {};                // +0x08 / +0x09

    // 0x0030C018: shows or hides both.
    void SetShown(bool on);
    // 0x0030C14C: hiding hides both; showing shows only the first (`first`)
    // or the second object.
    void Show(bool on, bool first);

private:
    void Apply(int index, bool on);
};

// The floor ripple (0x20 bytes, boss +0x348): rings of a level object rise
// in turn; whatever stands on a raised ring is knocked away.
struct MegaKnightFloorRipple {
    // 0x0030419C: binds the ring object chain of the entity named `entityName`.
    void Init(MegaKnight* owner, uint32_t entityName);
    // 0x0030C5C8: height of the ring under `target` (0 when it stands on no
    // raised ring).
    float HeightAt(const entity::Entity* target) const;
    // 0x0030C6F8: kills the boss's spawned entities on a raised ring and
    // throws the player up, at most once per HitCooldown.
    void Update(float dt);

    MegaKnight* boss = nullptr;                    // +0x00
    entity::Entity* entity = nullptr;              // +0x04
    ape::ApeTArray<ape::world::ApeObj*> rings;     // +0x08 innermost first (capacity 32)
    float cooldown = 0.0f;                         // +0x1C
};

// The laser beam of the fight (0x70 bytes, boss +0x368): geometry object
// 0x6F3D51EA stretched from field_10 towards `position`, with an anim script
// at each end. NOTE: named "platform" before its update was decoded; it is
// the beam the knight sweeps over the arena.
struct MegaKnightPlatform {
    // 0x00303D38: takes (or instantiates) geometry 0x6F3D51EA and starts the
    // scripts.
    explicit MegaKnightPlatform(MegaKnight* owner);
    ~MegaKnightPlatform();
    // 0x00308F5C: stops the scripts and switches the boss's platform script
    // state; `full` also shows the object and resets the hit values.
    void Reset(bool full);
    // 0x0030A53C: lays the beam, cuts the ropes it crosses and places its
    // object and end scripts.
    void Update(float dt);
    // 0x00309AC8: the beam against the world (see the definition).
    void UpdateBeam(float dt, ape::Matrix34& frame, ape::Vec3& scale);

    ape::world::ApeObj* object = nullptr;            // +0x00
    MegaKnight* boss = nullptr;                      // +0x04
    ape::Vec3 field_10{};                            // +0x10 start of the beam
    ape::Vec3 position{};                            // +0x20 where the beam aims (starts at console global 0x01164B30)
    ape::Vec3 field_30{};                            // +0x30 end of the beam (stopped at what it hits)
    float field_40 = 0.0f;                           // +0x40 drawn part of the beam (0..1)
    float height = 1.0f;                             // +0x44 height of the object's world box
    float field_48 = 0.0f;                           // +0x48 damage to the player
    float field_4C = 0.0f;                           // +0x4C knock-back of the player
    ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};            // +0x50 direction the player is knocked
    ape::ApeAnimScriptInstance* scriptB = nullptr;   // +0x60 script 0x048D2280 (at the start)
    ape::ApeAnimScriptInstance* scriptA = nullptr;   // +0x64 script 0x454F68A7 (at the end)
    bool field_68 = false;                           // +0x68 the player was hurt by this sweep
    bool field_69 = false;                           // +0x69 hurt with reaction 0x2DA0A51D
};

// Camera controller of the fight (0xCC bytes, boss +0x290): a fixed camera
// mode on the game camera whose framing values blend between the
// definition's cameras.
struct MegaKnightCamera {
    // 0x00305828: starts on `defaultCamera` and builds the fixed mode from the
    // game camera's current view.
    MegaKnightCamera(MegaKnight* owner, entity::GameCamera* gameCamera, const MegaKnightCameraDef* defaultCamera);
    ~MegaKnightCamera();
    // 0x003055E8: blends the framing values to `def` (the default camera
    // when null) over `ease` seconds, or jumps there when `immediate`.
    void SetCamera(float ease, const MegaKnightCameraDef* def, bool immediate);
    // 0x00304FD0: advances the blends and updates the mode. TODO.
    void Update(float dt);

    camera::FixedCameraMode* mode = nullptr;            // +0x00
    MegaKnight* boss = nullptr;                         // +0x04
    entity::GameCamera* gameCamera = nullptr;           // +0x08
    const MegaKnightCameraDef* defaultCamera = nullptr; // +0x0C
    char cameraName[0x20] = {};                         // +0x10
    FloatTween blends[4];                               // +0x30 values 0..3 (value 3 decays to 0)
    ApproachFloat hitFraction;                          // +0xC0
};

// One missile of the knight's volleys (0x90 bytes; "stamp" in the
// original's data names). A reticle on the ground marks where it will come
// down. States: 1 rising (a missile fired from launchPoint straight up),
// 2 waiting, 3 falling (a missile fired from params.field_34 above the
// target down onto it while the reticle grows and turns), 4 landed (a
// scorch mark may be left on the ground; the record is then dropped).
struct MegaKnightStampRecord {
    enum State : int32_t { kRising = 1, kWaiting = 2, kFalling = 3, kLanded = 4 };

    // 0x003081C8: enters `state`, firing or dropping the missile.
    void SetState(int32_t newState);
    // 0x003087C0: spawns the reticle (reticleDef) at `position`, scaled to
    // Missile.ReticleScaleMin and, with Missile.ReticleRotRandom, turned at
    // random; nothing when there already is one.
    void SpawnReticle(const ape::Vec3& position);
    // 0x00308C98: runs the state timers; while falling the reticle turns by
    // Missile.ReticleRotSpeed and grows from ReticleScaleMin to
    // ReticleScaleMax over ReticleScaleTime, and the missile's end lands it.
    void Update(float dt);
    // Takes `missile` as the record's missile (the previous one released,
    // the new one referenced and given the player's render id).
    void ReplaceMissile(entity::Entity* missile);

    MegaKnight* boss = nullptr;                 // +0x00
    ape::Vec3 launchPoint{};                    // +0x10 (0, 5, 0) when made by DropStamp
    ape::Vec3 target{};                         // +0x20 point on the ground it comes down on
    MegaKnightMoveParams params;                // +0x30 field_30 radius, field_34 drop height,
                                                //       field_38 rise time, field_3C wait time
    entity::EntityDef* missileDef = nullptr;    // +0x50
    entity::EntityDef* reticleDef = nullptr;    // +0x54
    int32_t state = 0;                          // +0x58
    float timer = 0.0f;                         // +0x5C time in the state
    entity::Entity* entity = nullptr;           // +0x60 the missile
    entity::Entity* effect = nullptr;           // +0x64 the reticle
    ape::Vec3 requestedPoint{};                 // +0x70 point asked for (before spreading out)
    bool field_80 = false;                      // +0x80 NOTE: set once the record is made, never read here
    uint32_t ownerRenderId = 0;                 // +0x84 the player's render id (given to the missiles)
    bool leaveScorch = false;                   // +0x88 a landed missile leaves entity 0x5F9739CF
    uint32_t serial = 0;                        // +0x8C running number (console global 0x0106A3FC)
};

// A stamp set being played (0x70 bytes): the stamps of the set come down one
// after another, placed in `transform`, each followed by its delay.
struct MegaKnightPendingStamp {
    // 0x0030AFF0: counts the delay down and drops the next stamps; true once
    // the set is played out (or empty).
    bool Update(float dt);

    struct MegaKnightStampManager* owner = nullptr;   // +0x00
    const MegaKnightStampSet* set = nullptr;  // +0x04
    ape::Matrix34 transform{};                // +0x10 frame the stamp offsets / angles are in
    uint32_t index = 0;                       // +0x50 next stamp of the set
    float offsetScale = 1.0f;                 // +0x54 scales the stamp distances (1 when not positive)
    float delayScale = 1.0f;                  // +0x58 scales the stamp delays (1 when not positive)
    float countdown = 0.0f;                   // +0x5C
    const MegaKnightMoveParams* params = nullptr;   // +0x60 missile values of the stamps
    bool scorch = false;                      // +0x64 stamps with their flag leave scorch marks
};

// The stamp manager (0xC0 bytes, boss +0x294): the knight's missiles. It
// plays stamp sets, fires volleys at the player (aimed ahead of where the
// player runs) and keeps the missiles in flight.
struct MegaKnightStampManager {
    // 0x00304D94
    explicit MegaKnightStampManager(MegaKnight* owner);
    ~MegaKnightStampManager();
    // 0x0030B4AC: releases the missiles' entities and forgets every
    // missile and stamp set.
    void Clear();
    // Clear() after resetting the counters (inline at its users).
    void Reset();
    // 0x0030BE48: queues stamp set `set` to be played in `transform`.
    // NOTE: the console takes two more arguments it does not use.
    void QueueStamp(const MegaKnightStampSet* set, float offsetScale, float delayScale,
                    const MegaKnightMoveParams* params, const ape::Matrix34& transform, bool scorch);
    // 0x0030A900: drops a missile on the ground under `point` (cast from
    // 25 above playerPosition's height, the ground must be within 1 of
    // height 0), first pushed out of the other missiles' radii when
    // `spreadOut`; `alternate` uses the second missile definition, whose
    // missiles leave scorch marks.
    void DropStamp(const MegaKnightMoveParams& params, const ape::Vec3& point, bool spreadOut, bool alternate);
    // Idle phase test: no volley running, at most `count` missiles in
    // flight, no stamp set queued.
    bool Settled(uint32_t count) const;
    // 0x0030B6D8: follows the player, fires the volley's next missile when
    // due, and updates the missiles and stamp sets (dropping finished ones).
    void Update(float dt);
    void ClearPending();

    MegaKnight* boss = nullptr;                          // +0x00
    ape::Vec3 playerPosition{};                          // +0x10 tracking field_1C0
    ape::Vec3 aimPoint{};                                // +0x20 player position plus the lead
    float volleyTimer = 0.0f;                            // +0x30
    ape::ApeTArray<MegaKnightStampRecord*> landed;       // +0x34 missiles in flight
    ape::ApeTArray<MegaKnightPendingStamp*> pending;     // +0x48 stamp sets being played
    int32_t volleyShots = 0;                             // +0x5C missiles left in the volley
    int32_t field_60 = 0;                                // +0x60
    ape::Vec3 field_70{};                                // +0x70
    ape::Vec3 field_80{};                                // +0x80
    // +0x90 missile values of the volleys: field_40 is the time between
    // shots, field_44 the lead distance ("Missile.LeadDist").
    MegaKnightMoveParams volleyParams;
    entity::EntityDef* stampDef = nullptr;               // +0xB0 definition 0xD4A3F67A
    entity::EntityDef* stampDefB = nullptr;              // +0xB4 definition 0xB267EAFB
    entity::EntityDef* effectDef = nullptr;              // +0xB8 definition 0x8F7C1D39 (the reticle)
};

// Tracking block at +0x1B0: the player's position history and debounced
// player state flags.
struct MegaKnightTracking {
    // 0x00768298: zero vectors, no bone or camera, an empty history of 16
    // records and the debounced states with their hold times (0.75 s,
    // 0.5 s, 0.5 s, 1 s, the others none).
    MegaKnightTracking();
    ape::Vec3 anchor{};                 // +0x1B0 copied to the boss's focus point by idle phases
    ape::Vec3 field_1C0{};              // +0x1C0
    ape::Vec3 field_1D0{};              // +0x1D0
    int32_t bone = 0;                   // +0x1E0 boss bone 0x0021C5E0
    entity::GameCamera* camera = nullptr;   // +0x1E4 the game camera
    int32_t field_1E8 = -1;             // +0x1E8
    // +0x1EC the player's last 16 velocities (y dropped), fed by the stamp
    // manager; +0x210 their average.
    static constexpr uint32_t kHistoryCapacity = 16;
    ape::Vec3 velocityStorage[kHistoryCapacity] = {};
    Vec3History velocities;
    ape::Vec3 averageVelocity{};        // +0x210
    DelayedState state220;              // +0x220 (0.75 s)
    DelayedState fightActive;           // +0x22C (0.5 s) NOTE: name from its uses
    DelayedState state238;              // +0x238 (0.5 s)
    DelayedState state244;              // +0x244 (1 s)
    DelayedState state250;              // +0x250
    DelayedState onArm[3];              // +0x25C the player is on arm 0..2. NOTE: name assumed
    DelayedState ropesHeld;             // +0x280 NOTE: cleared when the ropes are reset
};

// The mega knight boss entity.
class MegaKnight : public entity::ActorEntity {
public:
    // 0x00305A44: the helper objects (camera controller on the definition's
    // camera 0x001EFED1, stamp manager, platform), the twelve phases, the arm
    // marker spawners, the level's ropes, arms, shoulder and heart targets,
    // the floor ripple, the bones, the boss scripts and the aim pose hook;
    // the boss listens to three game events.
    explicit MegaKnight(const objects::ActorInstanceDesc& desc);
    ~MegaKnight() override;
    // The character component's pose hook (0x003120F8): runs the aim IK.
    static void AimPoseHook(void* boss);
    // 0x00311A60: turns the aim bone towards the smoothed look-at point
    // (yaw and pitch, clamped, scaled by glow.value).
    void UpdateAimIK();
    // Puts the state block (+0x298..+0x2BD) back to its start values: all
    // three arms intact, nothing running (0x00768478).
    void ResetStateBlock();
    bool Update(float dt) override;                         // slot 4
    bool PostUpdate(float dt) override;                     // slot 5
    bool Release(bool kill) override;                       // slot 10
    // Slot 43 (0x00310980): fight start / final half, shoulder target
    // pairs, events for the running phase, the arms' and ropes' reports
    // (voice lines, the rope phase, the rope bucket the player is at), a
    // chance of a pickup when hit, and debug messages naming a phase.
    void HandleMessage(const entity::EntityMessage& msg) override;
    // The boss takes no hits through the hit categories.
    void OnHitCategory0(entity::EntityHitRecord& hit) override;
    void OnHitCategory1(entity::EntityHitRecord& hit) override;
    void OnHitCategory2(entity::EntityHitRecord& hit) override;
    void OnHitCategory3(entity::EntityHitRecord& hit) override;
    void OnHitCategory4(entity::EntityHitRecord& hit) override;
    // Primary slot 98 / +0x17C slot 5: contacts are ignored.
    void Interface17CSlot5(const void* event) override;

    // Running phase (layer 0 state) and its object (null when invalid).
    int CurrentPhaseIndex() const;
    class MegaKnightPhase* CurrentPhase() const;
    // 0x0030D2B8: leaves the running phase and enters `phase` (unless the
    // phase is invalid or the "StateLocked" tuning switch is on).
    void SwitchPhase(uint32_t phase);
    // 0x0030932C / 0x0030912C helpers: forwards an event to the running phase.
    void PhaseEventA();
    // 0x0030912C: the first rope the segment [from, to] cuts plays the cut
    // sound script, tells the running phase (OnEventB) and puts the rope's
    // interaction into state 4.
    void CheckRopeCut(const ape::Vec3& from, const ape::Vec3& to);
    // 0x0030C3F0 / 0x0030C2B4: marks an entity as a target on the player's
    // targeting gadget (with a marker offset) / takes the mark off.
    void AddMarkedTarget(entity::Entity* target, const ape::Vec3& offset);
    void RemoveMarkedTarget(entity::Entity* target);
    void ClearMarkedTargets();
    // 0x0030DBF0: switches the fight camera to the definition's camera
    // `name` over `ease` seconds (< 0: the camera's own time); only while the
    // fight is active unless `force`.
    void SetCamera(float ease, uint32_t name, bool force);
    // Plays a clip on the boss unless it is already playing (the blend is
    // skipped once after skipBlend was set).
    void PlayAnim(uint32_t clip, float speedScale, bool loop);
    // Slides the glow blend (+0x400) to `target` at 0.5 per second.
    void BlendGlowTo(float target);
    // Puts the three ropes back and forgets that they are held.
    void ResetRopes();
    // 0x0030E1E0: picks the next phase from the behaviour lists. TODO.
    uint32_t ChooseNextPhase();
    // 0x00304298: stops the arm marker spawners and releases the marker objects.
    void ClearArmMarkers();
    // 0x0030EEE0: follows the player (tracking block, arm/rope states). TODO.
    void UpdateTracking(float dt);
    // 0x003117E0: arm `arm` was destroyed (outer arms count hits and play
    // voice lines; in the second half their physics part leaves the world).
    void OnArmDestroyed(uint32_t arm);
    // 0x0030D5C0: a player hanging on rope 0 or 2 close enough to the
    // boss's matching bone starts the shoulder hit.
    void CheckShoulderReach();
    // 0x0030EBF0: runs the current phase (switching to the next one when it
    // is done) and the scripts of finished phases; false once the fight was
    // reset.
    bool UpdatePhases(float dt);
    // 0x0030D8E0 / 0x0030DD50: put the arena back (stamps, spawns, ropes,
    // markers, camera) and tell the level (event 0x58516C64 / 0x5850F805).
    // The second also hides five level entities and restarts in the idle
    // phase. NOTE: which reset is which half of the fight is not known.
    void ResetFight();
    void RestartFight();
    // 0x0030FD68: the fight (re)starts: the boss HUD and health, the state
    // block in the second half, arm clips, ropes back and named, the
    // shoulder/heart targets, the player's states, the beam, the fight
    // camera, the spawned entities cleared, and the start idle.
    void StartFight();
    // 0x003104D0: the fight's final half: StartFight, then the ropes'
    // interactions back to state 0, half health, two level entities gone,
    // the other shoulder targets and rope names, no marked targets,
    // secondHalf cleared and the boss's anim layers stopped. NOTE: this is
    // where secondHalf goes false, so the flag's name is likely backwards.
    void StartFinalHalf();
    // 0x003059EC: the tracking block follows the game camera and the
    // tracking bone.
    void BindTracking();
    // 0x0030D434: world transform of skeleton bone `bone` (left unchanged
    // without the bone).
    void BoneWorldTransform(int bone, ape::Matrix34& out) const;
    // 0x0030FC90: picks the behaviour list for the current half and the
    // number of arms down, from its first action.
    void SelectBehavior();
    // 0x00309440: hurts and throws the player. TODO.
    void HurtPlayer(entity::Entity* source, uint32_t flags, float damage, float dt,
                    const ape::Vec3& direction, float impulse);
    // 0x00311590: the marker object over arm `arm`: the current one is
    // retired (script state 0x879D1B7A), and with `on` a new one comes from
    // the arm's spawner of the current half.
    void SetArmMarker(uint32_t arm, bool on);
    // 0x00307CC8: spawns an entity of the definition `defName` at
    // `transform` (null when there is no such definition).
    entity::Entity* SpawnAt(uint32_t defName, const ape::Matrix34& transform);

    // -- members (offsets on the console) ---------------------------------
    MegaKnightTracking tracking;                       // 0x1B0..0x28B
    MegaKnightCamera* cameraController = nullptr;      // 0x290
    MegaKnightStampManager* stampManager = nullptr;    // 0x294
    // State block (built by 0x00768478).
    bool field_298 = false;                            // 0x298
    // NOTE: switches the clip and value sets; while it is set the behaviour
    // lists "Phase1ArmN" are used (else "Phase2ArmN"), so the name may be
    // backwards.
    bool secondHalf = false;                           // 0x299
    uint32_t currentAnim = 0;                          // 0x29C
    uint32_t currentCamera = 0;                        // 0x2A0
    bool armIntact[3] = {true, true, true};            // 0x2A4 arms 0..2
    bool resetRequested = false;                       // 0x2A7 NOTE: name from UpdatePhases
    int32_t field_2A8 = 0;                             // 0x2A8
    int32_t hitCount = 0;                              // 0x2AC
    bool field_2B0 = false;                            // 0x2B0
    void* behavior = nullptr;                          // 0x2B4 running behaviour (MegaKnightBehavior)
    int32_t behaviorAction = 0;                        // 0x2B8
    bool skipBlend = false;                            // 0x2BC the next clip starts without a blend
    bool restartBehavior = false;                      // 0x2BD
    class MegaKnightPhase* phases[kMKPhase_Count] = {};   // 0x2C0
    // Arm marker spawners (second half of the fight at 0x2F0, first half at 0x2FC).
    Spawner* armSpawners[2][3] = {};                   // 0x2F0
    entity::Entity* ropes[3] = {};                     // 0x308
    entity::Entity* field_314[3] = {};                 // 0x314 the three arm entities (0xCB89BB10, ..0F, ..0E)
    entity::Entity* armTargets[2] = {};                // 0x320 / 0x324 NOTE: marked while arms 0 / 2 stand
    entity::Entity* field_328 = nullptr;               // 0x328
    MegaKnightObjectPair pair32C;                      // 0x32C
    MegaKnightObjectPair pair338;                      // 0x338
    entity::Entity* heartTarget = nullptr;             // 0x344 NOTE: name from the marker offset it gets
    MegaKnightFloorRipple floorRipple;                 // 0x348
    MegaKnightPlatform* platform = nullptr;            // 0x368
    ape::ApeTArray<entity::Entity*> spawned;           // 0x36C entities the boss spawned (capacity 64)
    entity::Entity* armObject = nullptr;               // 0x380
    ape::ApeTArray<entity::Entity*> retiredArmObjects; // 0x384 (capacity 8)
    ape::ApeTArray<entity::Entity*> markedTargets;     // 0x398
    ape::ApeAnimScriptInstance* script3AC = nullptr;   // 0x3AC
    ape::ApeAnimScriptInstance* scripts3B0[3] = {};    // 0x3B0
    int32_t field_3BC = -1;                            // 0x3BC bone the player reaches from rope 0
    int32_t field_3C0 = -1;                            // 0x3C0 bone the player reaches from rope 2
    int32_t field_3C4 = -1;                            // 0x3C4 bone 0x8C7522BE
    int32_t field_3C8 = -1;                            // 0x3C8
    int32_t field_3CC = -1;                            // 0x3CC bone 0x8C7522C4
    ApproachVec3 lookAt;                               // 0x3D0 target (+0x3E0): point the boss looks at; rate (+0x3F0) IKBlend
    FloatTween glow;                                   // 0x400 NOTE: name assumed (0..1 blend); its value weights the aim IK
    int32_t targetArm = 0;                             // 0x424 NOTE: a bone (0x7ECCF86D) the laser starts from
    bool field_428 = false;                            // 0x428
    bool tooCloseLinePlayed = false;                   // 0x42C
    bool fightLinePlayed = false;                      // 0x42D
    float offPlatformTimer = 0.0f;                     // 0x430 counts down to the "off the platform" line

    // Placeholder for the layer 0 state of the console's state machine base
    // (the entity port does not model it).
    int32_t phaseIndex = kMKPhase_Idle;
};

// Base of the phases (vtable 0x00B1DCA8).
class MegaKnightPhase : public StateMachine {
public:
    // Inline on the console: layer 0 starts in state 0; the phase loads its
    // anim script and the hashes of its state names.
    MegaKnightPhase(MegaKnight* owner, uint32_t scriptName, const char* const* stateNames, int stateCount);
    ~MegaKnightPhase() override;

    bool OnMessage(const Message& message) override;     // slot 9
    // Slot 10 (+0x28): the boss switched to this phase.
    virtual void OnEnter();
    // Slot 11 (+0x2C): the boss leaves this phase for `next`.
    virtual void OnExit(uint32_t next);
    // Slots 12-15: events the boss forwards (12: 0x0030932C, 13: an
    // interaction (0x0030912C), 14: message 0x39F6520D, 15: message
    // 0xD39C61BE). NOTE: the meanings are not decoded.
    virtual void OnEventA();
    virtual void OnEventB();
    virtual void OnEventC();
    virtual void OnEventD();
    // Slot 16 (+0x40): where the boss looks while the phase runs.
    virtual void UpdateFocus();
    // Slots 17/18: NOTE: meaning unknown (0x00768924 / 0x0076892C defaults).
    // @func 0x00768924 MegaKnightPhase::Query17
    virtual bool Query17() const { return false; }
    // @func 0x0076892C MegaKnightPhase::Query18
    virtual bool Query18() const { return true; }
    // Slot 19 (+0x4C): the phase is over (default 0x00768934: always).
    // @func 0x00768934 MegaKnightPhase::IsDone
    virtual bool IsDone() { return true; }
    // Slot 20: the phase id (default 0x0076893C: -1).
    // @func 0x0076893C MegaKnightPhase::PhaseId
    virtual int PhaseId() const { return -1; }
    // Slot 21: name of a state (default 0x00768944: "Invalid").
    // @func 0x00768944 MegaKnightPhase::StateName
    virtual const char* StateName(int state) const { (void)state; return "Invalid"; }
    // Slot 22 (+0x58): per-frame update; false requests another pass.
    virtual bool UpdatePhase(float dt) = 0;

    // 0x003044B0: replaces the phase's anim script and binds the boss to it.
    void SetScript(uint32_t scriptName);
    // 0x00312274: switches the script to the state named `name`.
    void EnterScriptState(uint32_t name);

    int32_t enterCount = 0;                           // +0x1C
    MegaKnight* boss = nullptr;                       // +0x20
    float field_24 = 0.0f;                            // +0x24 cleared on entry
    ape::ApeAnimScriptInstance* script = nullptr;     // +0x28
    ape::ApeTArray<uint32_t> stateNames;              // +0x2C name hashes per state
};

// "Idle" (vtable 0x00B1DD18, 0x4C bytes).
class MKPhaseIdle : public MegaKnightPhase {
public:
    explicit MKPhaseIdle(MegaKnight* owner);   // 0x00304C14
    ~MKPhaseIdle() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    bool IsDone() override;
    // @func 0x00768950 MKPhaseIdle::PhaseId
    int PhaseId() const override { return kMKPhase_Idle; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    bool waitForStamps = false;   // +0x40
    uint32_t stampCount = 0;      // +0x44 stamps that must have landed
    float duration = 0.0f;        // +0x48 0: until the next behaviour
};

// "Laser" (vtable 0x00B1DD80, 0x80 bytes).
class MKPhaseLaser : public MegaKnightPhase {
public:
    explicit MKPhaseLaser(MegaKnight* owner);   // 0x00304A5C
    ~MKPhaseLaser() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    void OnEventA() override;
    void UpdateFocus() override;
    bool IsDone() override;
    // @func 0x0076896C MKPhaseLaser::PhaseId
    int PhaseId() const override { return kMKPhase_Laser; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    ape::Vec3 target{};           // +0x40
    float duration = 0.0f;        // +0x50 "Laser.DefaultDuration" when not set
    FloatTween sweep;             // +0x54
    bool interrupted = false;     // +0x78
};

// "LaserQuick" (vtable 0x00B1DDE8, 0x44 bytes).
class MKPhaseLaserQuick : public MegaKnightPhase {
public:
    explicit MKPhaseLaserQuick(MegaKnight* owner);
    ~MKPhaseLaserQuick() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    void OnEventA() override;
    void UpdateFocus() override;
    bool IsDone() override;
    // @func 0x00768988 MKPhaseLaserQuick::PhaseId
    int PhaseId() const override { return kMKPhase_LaserQuick; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    bool interrupted = false;     // +0x40
};

// "BlockShot" (vtable 0x00B1DE50, 0x4C bytes).
class MKPhaseBlockShot : public MegaKnightPhase {
public:
    explicit MKPhaseBlockShot(MegaKnight* owner);
    ~MKPhaseBlockShot() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    bool IsDone() override;
    // @func 0x007689A4 MKPhaseBlockShot::PhaseId
    int PhaseId() const override { return kMKPhase_BlockShot; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    uint32_t field_40 = 0;        // +0x40
    uint32_t swatAnim = 0;        // +0x44
    uint32_t field_48 = 0;        // +0x48
};

// "MonitorPlatform" (vtable 0x00B1DEB8, 0x5C bytes).
class MKPhaseMonitorPlatform : public MegaKnightPhase {
public:
    explicit MKPhaseMonitorPlatform(MegaKnight* owner);
    ~MKPhaseMonitorPlatform() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    void OnEventA() override;
    void OnEventC() override;
    void UpdateFocus() override;
    bool Query17() const override;
    bool IsDone() override;
    // @func 0x007689C0 MKPhaseMonitorPlatform::PhaseId
    int PhaseId() const override { return kMKPhase_MonitorPlatform; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    uint32_t anims[3] = {};       // +0x44 start, loop, end
    int32_t arm = -1;             // +0x54 arm the player stands on
    bool eventC = false;          // +0x58
};

// "ShootPlatform" (vtable 0x00B1DF20, 0x58 bytes).
class MKPhaseShootPlatform : public MegaKnightPhase {
public:
    explicit MKPhaseShootPlatform(MegaKnight* owner);
    ~MKPhaseShootPlatform() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    void OnEventA() override;
    void OnEventC() override;
    void UpdateFocus() override;
    bool Query17() const override;
    bool IsDone() override;
    // @func 0x007689DC MKPhaseShootPlatform::PhaseId
    int PhaseId() const override { return kMKPhase_ShootPlatform; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    uint32_t anims[3] = {};       // +0x44 charge, shoot, end
    bool aborted = false;         // +0x54
};

// "RopeAttached" (vtable 0x00B1DF88, 0xC0 bytes).
class MKPhaseRopeAttached : public MegaKnightPhase {
public:
    explicit MKPhaseRopeAttached(MegaKnight* owner);   // 0x00304834
    ~MKPhaseRopeAttached() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    void OnEventB() override;
    void UpdateFocus() override;
    bool IsDone() override;
    // @func 0x007689F8 MKPhaseRopeAttached::PhaseId
    int PhaseId() const override { return kMKPhase_RopeAttached; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    int32_t rope = -1;            // +0x40 rope the player holds (0 or 2)
    ape::world::ApeSplineInstance* spline = nullptr;   // +0x44 the laser's path
    ape::Vec3 laserPoint{};       // +0x50
    bool reversed = false;        // +0x60
    bool field_61 = false;        // +0x61
    bool eventB = false;          // +0x62
    float eventTime = 0.0f;       // +0x64 time in state of the last event B
    float field_68 = 0.0f;        // +0x68
    float field_6C = 0.0f;        // +0x6C
    float distance = 0.0f;        // +0x70
    int32_t field_74 = -1;        // +0x74
    uint8_t data_78[0x20] = {};   // +0x78
    float field_98 = 0.0f;        // +0x98
    float field_9C = 0.0f;        // +0x9C
    float field_A0 = 0.0f;        // +0xA0
    float field_A4 = 0.0f;        // +0xA4
    float field_A8 = 0.0f;        // +0xA8
    float field_AC = 0.0f;        // +0xAC
    bool field_B0 = false;        // +0xB0
    float field_B4 = 0.0f;        // +0xB4
};

// "GroundSmash" (vtable 0x00B1DFF0, 0x7C bytes).
class MKPhaseGroundSmash : public MegaKnightPhase {
public:
    explicit MKPhaseGroundSmash(MegaKnight* owner);   // 0x00304654
    ~MKPhaseGroundSmash() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    bool IsDone() override;
    // @func 0x00768A14 MKPhaseGroundSmash::PhaseId
    int PhaseId() const override { return kMKPhase_GroundSmash; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    ape::ApeTArray<char> pattern;   // +0x40 smash sequence ('S'/'F' per smash)
    int32_t patternIndex = 0;       // +0x54
    bool field_58 = false;          // +0x58
    bool field_59 = false;          // +0x59
    bool mirrored = false;          // +0x5A
    bool field_5B = false;          // +0x5B
    char patternText[0x20] = {};    // +0x5C
};

// "ShoulderHit" (vtable 0x00B1E058, 0x48 bytes).
class MKPhaseShoulderHit : public MegaKnightPhase {
public:
    explicit MKPhaseShoulderHit(MegaKnight* owner);
    ~MKPhaseShoulderHit() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    void OnEventD() override;
    bool IsDone() override;
    // @func 0x00768A30 MKPhaseShoulderHit::Query18
    bool Query18() const override { return false; }
    // @func 0x00768A38 MKPhaseShoulderHit::PhaseId
    int PhaseId() const override { return kMKPhase_ShoulderHit; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    int32_t side = 0;             // +0x40 (0 or 2 like the ropes)
    uint32_t sequence = 0;        // +0x44 cut scene played
};

// "Struggle" (vtable 0x00B1E0C0, 0x44 bytes).
class MKPhaseStruggle : public MegaKnightPhase {
public:
    explicit MKPhaseStruggle(MegaKnight* owner);
    ~MKPhaseStruggle() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    bool IsDone() override;
    // @func 0x00768A54 MKPhaseStruggle::Query18
    bool Query18() const override { return false; }
    // @func 0x00768A5C MKPhaseStruggle::PhaseId
    int PhaseId() const override { return kMKPhase_Struggle; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    int32_t rope = 0;             // +0x40
};

// "TargetHit" (vtable 0x00B1E128, 0x44 bytes).
class MKPhaseTargetHit : public MegaKnightPhase {
public:
    explicit MKPhaseTargetHit(MegaKnight* owner);
    ~MKPhaseTargetHit() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    bool IsDone() override;
    // @func 0x00768A78 MKPhaseTargetHit::Query18
    bool Query18() const override { return false; }
    // @func 0x00768A80 MKPhaseTargetHit::PhaseId
    int PhaseId() const override { return kMKPhase_TargetHit; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    int32_t rope = 0;             // +0x40
};

// "TowerShake" (vtable 0x00B1E190, 0x60 bytes).
class MKPhaseTowerShake : public MegaKnightPhase {
public:
    explicit MKPhaseTowerShake(MegaKnight* owner);
    ~MKPhaseTowerShake() override;
    void OnEnter() override;
    void OnExit(uint32_t next) override;
    bool Query17() const override;
    bool IsDone() override;
    // @func 0x00768A9C MKPhaseTowerShake::Query18
    bool Query18() const override { return false; }
    // @func 0x00768AA4 MKPhaseTowerShake::PhaseId
    int PhaseId() const override { return kMKPhase_TowerShake; }
    const char* StateName(int state) const override;
    bool UpdatePhase(float dt) override;

    uint32_t field_40 = 0;        // +0x40
    uint32_t igcSequence = 0;     // +0x44 cut scene of the "IGC" state
    uint32_t field_48 = 0;        // +0x48
    uint32_t startAnim = 0;       // +0x4C
    uint32_t field_50 = 0;        // +0x50
    uint32_t endAnim = 0;         // +0x54 NOTE: assumed from the state order
    bool skipStart = false;       // +0x5C enter straight in the "IGC" state
};

} // namespace gameplay
} // namespace sly
