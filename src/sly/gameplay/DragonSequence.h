// openTIT - Dragon boss attack sequences (0x002F7D60-0x002FE634).
//
// The dragon boss definition (vtable 0x00B1D5C8) loads "phases" from XML;
// a phase is a list of collections, a collection a set of threads that run
// in parallel, and a thread an ordered list of commands (wait, play an
// attack on a body part, switch a part's state, enable another thread,
// start the next collection). Commands drive "actions" on the dragon's body
// parts (the three heads, the root and the laser).
//
// The dragon entity itself (vtable 0x00B1D7C0, 0x470 bytes) is DragonBoss;
// only the members its code uses are modelled.
#pragma once

#include "ape/memory/ApeTArray.h"
#include "sly/entity/ActorEntities.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; }
namespace sly { class WindSystem; }
namespace ape { namespace xml { class XmlElement; } }

namespace sly {
namespace gameplay {

class DragonBoss;
struct DragonPhase;
struct DragonThread;

// One animated body part of the dragon (0x48 bytes): the three heads, the
// root and the laser.
struct DragonBodyPart {
    // 0x00767C20: copies the name (and keeps its hash), the animation layer,
    // bone, part id and neck bone; the part starts available and alive.
    DragonBodyPart(const char* partName, uint32_t layer, int32_t bone, uint32_t partId, uint32_t neckBoneName);

    char name[0x20] = {};                           // +0x00 "HeadA", "Root", ...
    // +0x20 HashNameNoCase(name); 0x0416F661 ("HeadA") / 0x0416F663
    // ("HeadC") pick the second and third group of six bound objects.
    uint32_t nameHash = 0;
    uint32_t field_24 = 0;                          // +0x24 part id handed to effects (the head's name hash, 0 for root/laser)
    uint32_t field_28 = 0;                          // +0x28 animation layer of a head (0x5DF8CDD3 + i)
    uint32_t neckBone = 0;                          // +0x2C name hash of the neck bone ("NeckA_1", ...)
    int32_t field_30 = -1;                          // +0x30 bone the part's fireballs leave from
    ape::ApeAnimScriptInstance* script = nullptr;   // +0x34
    DragonBoss* dragon = nullptr;                   // +0x38
    uint32_t field_3C = 0;                          // +0x3C copied by the flame action (its field_28)
    int32_t field_40 = 0;                           // +0x40 reset to 1 with field_3C when the part recovers
    bool available = true;                          // +0x44 not used by a thread right now
    bool alive = true;                              // +0x45
    bool busy = false;                              // +0x46
    bool field_47 = false;                          // +0x47

    // 0x002F9424: sets the part's script state and forwards it to the
    // head's attached models.
    void SetState(uint32_t state);
    // 0x002F9540: same, then advances the script by a tenth of a second.
    void SetStateAndStep(uint32_t state);
};

// The dragon entity (vtable 0x00B1D7C0, 0x470 bytes; an actor entity).
// The members the sequencer and the update use are modelled.
class DragonBoss : public entity::ActorEntity {
public:
    static constexpr int kHeadCount = 3;

    // 0x002F6578: builds the body parts and their scripts, finds the head
    // entities and models, the breath / wind instances, the flame triggers,
    // spawners, finisher points and platforms of the level, spawns a hidden
    // target guide per head, makes the (disabled) wind field and starts the
    // idle clip.
    explicit DragonBoss(const objects::ActorInstanceDesc& desc);

    // Deletes the body parts' scripts; the arrays release themselves.
    ~DragonBoss() override;
    bool PostUpdate(float dt) override;                          // slot 5
    // Slot 43: the dragon's level messages (only for the dragon named
    // 0xCBA9012D) (0x00301C48).
    void HandleMessage(const entity::EntityMessage& msg) override;
    void PlayCoupDeGrace();
    // Per-frame part of the update (Update): homingSource
    // follows the player (dropped to the ground below when the player has a
    // physics component); its height is only taken the first time.
    void UpdateHomingSource();
    // Slot 4 (0x00300078): the fight's stage machine (field_210), see the
    // definition.
    bool Update(float dt) override;
    // 0x002FF9B8: when a finishable head's finisher point is within
    // FinishMoveRadius of the player (who stands on the ground in normal
    // play), starts its coup de grace. True when it started.
    bool TryStartCoupDeGrace();
    // 0x002FF1E8: the coup de grace on `head`: the encounter stops, the other
    // living heads idle, the finished head plays its finish state and the
    // finisher cut-scene is queued with the head's eye, cameras and targets.
    void StartCoupDeGrace(DragonBodyPart* head);
    // Slot 10: on a kill the encounter is reset (spawners, objects, heads,
    // phases), the HUD context dropped and the dragon stops listening.
    bool Release(bool kill) override;
    // Hits are handled by the body part logic, not the actor base.
    void OnHitCategory0(entity::EntityHitRecord& hit) override;  // slots 83-87
    void OnHitCategory1(entity::EntityHitRecord& hit) override;
    void OnHitCategory2(entity::EntityHitRecord& hit) override;
    void OnHitCategory3(entity::EntityHitRecord& hit) override;
    void OnHitCategory4(entity::EntityHitRecord& hit) override;
    // Primary slot 98 / +0x17C slot 5: contacts are ignored.
    void Interface17CSlot5(const void* event) override;

    int32_t mode = 0;                         // +0x1B0 (1: the head models get states too)
    float field_1B8 = 0.0f;                   // +0x1B8 2 in mode 1
    DragonPhase* currentPhase = nullptr;      // +0x1BC
    entity::EntityDef* projectileDef = nullptr;     // +0x1CC "ProjectilePhase%i_NumHeads%i"
    entity::EntityDef* projectileDefAlt = nullptr;  // +0x1D0 definition 0x1AA5830E
    DragonBodyPart* randomPartA = nullptr;    // +0x1C4 part picked for random threads 0x0416F651
    DragonBodyPart* randomPartB = nullptr;    // +0x1C8 part picked for random threads 0x0416F652
    ape::Vec3 homingSource{};                 // +0x1E0 NOTE: where the homing fireballs wait (name from use)
    bool field_1F0 = false;                   // +0x1F0 NOTE: while set the held fireballs are destroyed
    float field_1F4 = 0.0f;                   // +0x1F4 1 when mode 2 starts without the mode 1 intro
    bool field_1F8 = false;                   // +0x1F8 set with field_1F4
    DragonBodyPart* finishingHead = nullptr;  // +0x1FC head of the running coup de grace
    int32_t field_200 = 0;                    // +0x200 NOTE: while set no phase runs (3 when a mode starts)
    // +0x210 stage of the fight (see Update): 1 idle, 2 coup de grace
    // cut-scene, 3 failed finish, 4 head going down, 5 root reacting, 6/7
    // pauses, 8 mode 2 intro, 9/10 fighting, 11 defeated.
    int32_t field_210 = 0;
    int32_t resumeStage = 0;                  // +0x214 stage to go back to after a finish
    // +0x218 cleared once the contextual help line (0xCC1574B5) has played
    // for an interrupted flame. NOTE: the constructor clears it as well, so
    // the line only plays once something else sets it.
    bool field_218 = false;
    bool field_219 = false;                   // +0x219
    DragonBodyPart root;                      // +0x21C
    DragonBodyPart laser;                     // +0x264
    DragonBodyPart headParts[kHeadCount];     // +0x2AC
    DragonBodyPart* heads[kHeadCount] = {};   // +0x384
    // +0x390 the head the coup de grace is played on (set from outside;
    // NOTE: not filled by the ported code).
    DragonBodyPart* field_390 = nullptr;
    // Per head: two attached models that receive the head's states
    // (+0x394 + i*8, +0x398 + i*8; the first only in mode 1).
    void* headModelA[kHeadCount] = {};
    void* headModelB[kHeadCount] = {};
    // Per head (+0x3B8): an entity shown while the head is targetable.
    // NOTE: its class is not identified (transform at +0x160, flag +0x1BC).
    entity::Entity* headTargets[kHeadCount] = {};
    // Per head (+0x3AC): the head's actor entity (0x37C9BF3C + i). Its
    // projectile filter reports hits (NotifyHeadEvent); actor flag bit 30
    // is set while the head's flame runs.
    entity::ActorEntity* headEntities[kHeadCount] = {};
    // Arrays released with the dragon (+0x3C4 .. +0x44C).
    ape::ApeTArray<void*> objectsA{6};        // +0x3C4 wind instances "INST_DragonWind1..6"
    ape::ApeTArray<void*> objectsB{18};       // +0x3D8 breath instances "INST_DragonBreath1..18"
    ape::ApeTArray<void*> bodies{18};         // +0x3EC flame trigger entities "TriggerFlame01_01..18"
    ape::ApeTArray<void*> field_408{16};      // +0x408 spawners 0x5E747DE4..0x5E747DEC
    ape::ApeTArray<void*> spawners{9};        // +0x41C NOTE: not filled by the constructor
    ape::ApeTArray<void*> field_430{3};       // +0x430 finisher points "spawn_finisher_interact_01..03"
    ape::ApeTArray<void*> field_44C{64};      // +0x44C platform entities "INST_ENPlatformAA1".."AD10"
    // +0x400 the dragon's wind field (made disabled), deleted on release.
    WindSystem* wind = nullptr;
    void* field_404 = nullptr;                // +0x404
    bool field_444 = false;                   // +0x444
    uint32_t field_448 = 0;                   // +0x448 cut-scene sequence queued for the coup de grace
    uint64_t field_460 = 0;                   // +0x460

    int HeadIndex(const DragonBodyPart* part) const;
    // 0x00301868: starts the first mode of the fight: the encounter and the
    // heads (Phase1.HeadHP) are reset, the HUD meter shows "Dragon", the
    // intro help plays once, the spawners empty, the mode 1 clip loops and
    // the health is set from the living heads (plus three).
    void StartMode1();
    // 0x00301428: the same for the second mode (Phase2.HeadHP, its own clip
    // once, the head models released or the mode 2 start flags set).
    void StartMode2();
    // 0x003011E0: the living enemies of the dragon's spawners go: those
    // without an AI take their full health as damage, the others (unless
    // their AI is in state 13) run the death script 0x61D2ACD0.
    void KillSpawnedEnemies();
    // Plays `clip` on the dragon (layer 0) and on each living head that is
    // not used by a thread (on the head's layer, field_28) (0x002F63E0).
    void PlayClip(float blend, uint32_t clip, bool loop);
    // 0x002FEA20: despawns the spawners, hides the objects, switches the
    // bodies off and puts every head, the laser and the root back to idle.
    void ResetEncounter();
    // 0x002F9AC0: shows or hides the target entity of the head `part`; a
    // shown target is placed at the head's marker object.
    void SetHeadTargetActive(bool active, DragonBodyPart* part);
    // 0x002FEFB4: without a phase, picks the one made for the current mode
    // and number of living heads (and its projectile definitions); then
    // runs the phase.
    void UpdatePhase(float dt);
    // 0x002FBF00: fires a fireball of `kind` (0x952A45AC A, 0x952A45AD B: a
    // pair to either side, 0x952A45AE C: led ahead of the running player,
    // 0x0969AF51 homing) of definition `def` from `frame`, aimed past
    // homingSource; only a homing fireball is handed back (aimed at the
    // player). Nothing without a player body.
    entity::Entity* SpawnFireball(const ape::Matrix34& frame, uint32_t kind, entity::EntityDef* def);
    // Projectile filter of the head entities (their +0x1A0): tells the
    // listeners of group 0xA07A77E3 that one of the three heads (by name)
    // was hit (message 0x8024237B with the head's index, 0x0FFFFFFF for
    // other entities); the hit always goes through. False without an entity.
    static bool NotifyHeadEvent(entity::ActorEntity* head, entity::EntityHitRecord& hit);
};

// A projectile of `def` that `owner` holds at the position of `frame`
// (spawned without velocity at `speed`), aimed at `target` (0x002FBCC8).
entity::Entity* DragonSpawnHeldProjectile(float speed, entity::Entity* owner, entity::EntityDef* def,
                                          const ape::Matrix34& frame, const ape::Vec3& target);

// ---------------------------------------------------------------------------
// Actions

// Base of the actions a command runs on a body part (vtable 0x00B1D600).
class DragonAction {
public:
    DragonAction(DragonBoss* dragon, DragonBodyPart* part) : dragon(dragon), part(part) {}
    virtual ~DragonAction();
    // slot 2: starts the part's animation at `speed`.
    virtual void Start();
    // slot 3: releases the part; with `reset` it goes back to idle.
    virtual void Stop(bool reset);
    // slot 4
    virtual void Update(float dt);
    // slot 5: a projectile reported `event` (no-op by default).
    // @func 0x007684D0 DragonAction::OnProjectileEvent
    virtual void OnProjectileEvent(void* projectile, uint32_t event) { (void)projectile; (void)event; }
    // slot 6
    virtual bool IsDone();

    DragonBoss* dragon = nullptr;   // +0x04
    DragonBodyPart* part = nullptr; // +0x08
    float speed = 1.0f;             // +0x0C
};

// Plays one script state on the part (vtable 0x00B1D678, 0x14 bytes).
class DragonStateAction : public DragonAction {
public:
    DragonStateAction(DragonBoss* dragon, DragonBodyPart* part, uint32_t state)
        : DragonAction(dragon, part), state(state) {}
    // @func 0x007681C4 DragonStateAction::~DragonStateAction
    // @func 0x007684D4 DragonStateAction::~DragonStateAction (deleting)
    ~DragonStateAction() override = default;
    void Start() override;
    void Update(float dt) override;

    uint32_t state = 0;   // +0x10
};

// Flame / wind attack (vtable 0x00B1D628, 0x30 bytes).
class DragonFlameAction : public DragonAction {
public:
    DragonFlameAction(DragonBoss* dragon, DragonBodyPart* part, int32_t kind, float a, float b)
        : DragonAction(dragon, part), kind(kind), field_1C(a), field_20(b) {}
    ~DragonFlameAction() override;
    void Start() override;
    void Update(float dt) override;
    bool IsDone() override;
    // slot 7: stops and drops the effect script.
    virtual void Release();
    // 0x002FA3F0: starts the flame effect script.
    void StartEffect();

    int32_t phase = 0;        // +0x10
    bool field_14 = false;    // +0x14
    int32_t kind = 0;         // +0x18 action type (8 start, 9 flame, 10 end)
    float field_1C = 0.0f;    // +0x1C
    float field_20 = 0.0f;    // +0x20
    float field_24 = 0.0f;    // +0x24
    uint32_t field_28 = 0;    // +0x28
    ape::ApeAnimScriptInstance* effect = nullptr;   // +0x2C
};

// Homing fireballs (vtable 0x00B1D650, 0x50 bytes).
class DragonHomingAction : public DragonAction {
public:
    enum Phase : int32_t { kPhase_Idle = 0, kPhase_Firing = 1, kPhase_Done = 2 };

    DragonHomingAction(DragonBoss* dragon, DragonBodyPart* part, uint32_t target);
    ~DragonHomingAction() override;
    void Start() override;
    void Update(float dt) override;
    void OnProjectileEvent(void* projectile, uint32_t event) override;
    bool IsDone() override;
    // 0x002FC600: a projectile hit (1) or missed (2).
    void OnProjectileResult(int result);

    uint32_t target = 0;                    // +0x10 attack state / target
    int32_t phase = kPhase_Idle;            // +0x14
    // +0x18 the fireballs launched and still held (PhysicalEntity, one
    // reference each).
    ape::ApeTArray<void*> projectiles;
    ape::Vec3 holdDirection{};              // +0x30 unit vector from the part towards homingSource
    int32_t splitCount = 0;                 // +0x40 counts the missed fireballs' splits (0..2)
};

// World transform of skeleton bone `bone` of `entity` (its model matrix
// carried by the world object); `out` is left alone without such a bone
// (0x002FBB44).
void DragonBoneTransform(entity::Entity* entity, int bone, ape::Matrix34& out);

// ---------------------------------------------------------------------------
// Commands

// Base of the thread commands (vtable 0x00B1D6A0).
class DragonCommand {
public:
    DragonCommand(DragonThread* thread, const char* name);
    // @func 0x00768518 DragonCommand::~DragonCommand
    // @func 0x00768528 DragonCommand::~DragonCommand (deleting)
    virtual ~DragonCommand() = default;
    // slot 2
    virtual void Parse(ape::xml::XmlElement* xml);
    // slot 3: `rearm` lets a fire-once command run again.
    virtual void Reset(bool rearm);
    // slot 4: returns true when the command is complete right away.
    virtual bool Start(DragonBodyPart* part);
    // slot 5
    virtual void Update(float dt) = 0;
    // slot 6
    // @func 0x0076856C DragonCommand::OnProjectileEvent
    virtual void OnProjectileEvent(void* projectile, uint32_t event) { (void)projectile; (void)event; }
    // slot 7
    virtual bool IsDone() = 0;
    // slot 8: kind of command (0 for the base).
    // @func 0x00768570 DragonCommand::Kind
    virtual int Kind() const { return 0; }

    DragonThread* thread = nullptr;   // +0x04
    char name[0x20] = {};             // +0x08
    bool fireOnce = false;            // +0x28
    bool fired = false;               // +0x29
};

// "Wait" (vtable 0x00B1D6D0): waits "Time" seconds.
class DragonWaitCommand : public DragonCommand {
public:
    using DragonCommand::DragonCommand;
    // @func 0x007681D4 DragonWaitCommand::~DragonWaitCommand
    // @func 0x00768580 DragonWaitCommand::~DragonWaitCommand (deleting)
    ~DragonWaitCommand() override = default;
    // @func 0x00768578 DragonWaitCommand::Kind
    int Kind() const override { return 1; }
    void Parse(ape::xml::XmlElement* xml) override;
    void Reset(bool rearm) override;
    bool Start(DragonBodyPart* part) override;
    void Update(float dt) override;
    bool IsDone() override;

    float duration = 0.0f;    // +0x2C
    float remaining = 0.0f;   // +0x30
};

// "StartNextCollection" (vtable 0x00B1D700).
class DragonNextCollectionCommand : public DragonCommand {
public:
    using DragonCommand::DragonCommand;
    // @func 0x007681E4 DragonNextCollectionCommand::~DragonNextCollectionCommand
    // @func 0x007685CC DragonNextCollectionCommand::~DragonNextCollectionCommand (deleting)
    ~DragonNextCollectionCommand() override = default;
    // @func 0x007685C4 DragonNextCollectionCommand::Kind
    int Kind() const override { return 2; }
    void Parse(ape::xml::XmlElement* xml) override;
    void Reset(bool rearm) override;
    bool Start(DragonBodyPart* part) override;
    void Update(float dt) override;
    bool IsDone() override;
};

// Prime/UnPrime/Rumble/Fireball*/Flame* (vtable 0x00B1D730): runs an action.
class DragonActionCommand : public DragonCommand {
public:
    enum ActionType : int32_t {
        kAction_Prime = 1, kAction_UnPrime = 2, kAction_Rumble = 3,
        kAction_FireballA = 4, kAction_FireballB = 5, kAction_FireballC = 6,
        kAction_FireballHoming = 7, kAction_FlameStart = 8, kAction_Flame = 9,
        kAction_FlameEnd = 10,
    };

    DragonActionCommand(DragonThread* thread, const char* name, ActionType type)
        : DragonCommand(thread, name), type(type) {}
    ~DragonActionCommand() override;
    // @func 0x00768610 DragonActionCommand::Kind
    int Kind() const override { return 3; }
    void Parse(ape::xml::XmlElement* xml) override;
    void Reset(bool rearm) override;
    bool Start(DragonBodyPart* part) override;
    void Update(float dt) override;
    void OnProjectileEvent(void* projectile, uint32_t event) override;
    bool IsDone() override;

    ActionType type = kAction_Prime;   // +0x2C
    DragonAction* action = nullptr;    // +0x30
    bool done = false;                 // +0x34
    bool field_35 = false;             // +0x35
    float flameA = 0.0f;               // +0x38 (XML 0x771571A7)
    float flameB = 0.0f;               // +0x3C (XML 0x5AC9E44E)
    uint32_t homingState = 0;          // +0x40 (XML 0x9178C4CB)
};

// "Wind" / "Laser" / "SpawnBabyDragons" (vtable 0x00B1D760): plays a state
// on a body part.
class DragonPartStateCommand : public DragonCommand {
public:
    using DragonCommand::DragonCommand;
    // @func 0x007681F4 DragonPartStateCommand::~DragonPartStateCommand
    // @func 0x00768620 DragonPartStateCommand::~DragonPartStateCommand (deleting)
    ~DragonPartStateCommand() override = default;
    // @func 0x00768618 DragonPartStateCommand::Kind
    int Kind() const override { return 4; }
    void Parse(ape::xml::XmlElement* xml) override;
    void Reset(bool rearm) override;
    bool Start(DragonBodyPart* part) override;
    void Update(float dt) override;
    bool IsDone() override;

    uint32_t state = 0;                // +0x2C (XML 0x9178C4CB)
    DragonBodyPart* target = nullptr;  // +0x30
};

// "EnableThread" (vtable 0x00B1D790).
class DragonEnableThreadCommand : public DragonCommand {
public:
    using DragonCommand::DragonCommand;
    // @func 0x00768204 DragonEnableThreadCommand::~DragonEnableThreadCommand
    // @func 0x0076866C DragonEnableThreadCommand::~DragonEnableThreadCommand (deleting)
    ~DragonEnableThreadCommand() override = default;
    // @func 0x00768664 DragonEnableThreadCommand::Kind
    int Kind() const override { return 5; }
    void Parse(ape::xml::XmlElement* xml) override;
    void Reset(bool rearm) override;
    bool Start(DragonBodyPart* part) override;
    void Update(float dt) override;
    bool IsDone() override;

    uint32_t threadName = 0;   // +0x2C "Name"
};

// ---------------------------------------------------------------------------
// Threads, collections, phases

struct DragonCollection;

// 0x58 bytes on the console.
struct DragonThread {
    DragonCollection* collection = nullptr;   // +0x00
    char name[0x20] = {};                     // +0x04
    uint32_t nameHash = 0;                    // +0x24
    uint32_t bodyPart = 0;                    // +0x28 (XML 0x9C939FA0)
    bool randomPart = false;                  // +0x2C (XML 0x98D03360)
    DragonBodyPart* part = nullptr;           // +0x30
    bool enabled = true;                      // +0x34
    bool startEnabled = true;                 // +0x35 (XML 0xCADB1721)
    uint32_t commandIndex = 0;                // +0x38
    DragonCommand* current = nullptr;         // +0x3C
    ape::ApeTArray<DragonCommand*> commands;  // +0x40
    bool finished = false;                    // +0x54

    // 0x002F7D60
    void Parse(ape::xml::XmlElement* xml);
    // 0x002FCD4C
    void Update(float dt);
};

// 0x3C bytes on the console.
struct DragonCollection {
    char name[0x20] = {};                     // +0x00
    DragonPhase* phase = nullptr;             // +0x20
    ape::ApeTArray<DragonThread*> threads;    // +0x24
    bool waitForScripts = false;              // +0x38
    bool done = false;                        // +0x39
    bool running = false;                     // +0x3A

    // 0x002F892C
    void Parse(ape::xml::XmlElement* xml);
    // 0x002FCC8C: every enabled thread's part script has finished.
    bool ScriptsFinished() const;
    // 0x002FD0AC
    void Update(float dt);
    // 0x002FD1B0
    void Begin();
};

// 0x50 bytes on the console.
struct DragonPhase {
    char name[0x20] = {};                       // +0x00
    int32_t mode = 0;                           // +0x20 dragon mode the phase is for (XML 0x0489115B)
    int32_t headCount = 0;                      // +0x24 heads alive when it runs (XML 0xBE8976CD)
    uint32_t collectionIndex = 0;               // +0x2C
    DragonCollection* current = nullptr;        // +0x30
    ape::ApeTArray<DragonCollection*> collections;   // +0x34
    bool advance = false;                       // +0x48 set by StartNextCollection
    DragonBoss* dragon = nullptr;               // +0x4C

    // 0x002F8AFC
    void Parse(ape::xml::XmlElement* xml);
    // 0x002FD2A8
    void Update(float dt);
    // 0x002FD414
    void ForwardProjectileEvent(void* projectile, uint32_t event);
    // 0x002F6054: frees the collections, threads and commands.
    void Destroy();
    // 0x002F92C0: rewinds every collection and thread.
    void Reset(bool rearm);
};

// The dragon definition (vtable 0x00B1D5C8); only the phases are modelled.
// The dragon boss definition (vtable 0x00B1D5C8, 0x150 bytes; element
// 0xF8ADA400): the actor definition plus the fight's phases (<Phase>
// children, element 0x88B4A252).
class DragonBossDef : public entity::ActorDef {
public:
    explicit DragonBossDef(const entity::ActorDefDesc& desc) : ActorDef(desc) {}
    // Frees the phases.
    ~DragonBossDef() override;
    // Slot 7 (0x002F7BC4): a dragon for the placement (type bit 19).
    entity::Entity* Spawn(entity::EntityPlacement* placement) override;

    ape::ApeTArray<DragonPhase*> phases{0x20};   // +0x130
};

// Loader of the definition element (0x002F8EE0).
entity::EntityDef* CreateDragonBossDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                       const entity::EntityDefDesc& loader, const entity::EntityDef* parent);

// Hooks into the (unported) dragon entity / projectile code.
// Head target guide (a ScriptedObjectB193C8): shown flag (+0x1BC bit 7) and,
// when `placement` is given, its anchor (+0x160).
void DragonHeadTargetSet(entity::Entity* target, bool active, const ape::Matrix34* placement);
// A body of the dragon (+0x3EC array) is switched off (its slot 76).
void DragonBodyDisable(void* body);
// Head entity (an actor): actor flag bit 30 (no interactions). Set while
// the head's flame runs, cleared for the flame itself.
void DragonHeadSetFlag30(entity::ActorEntity* head, bool on);
// Head model virtual slot 32 (+0x80): plays a state.
void DragonModelSetState(void* model, uint32_t state);
// Sets a script variable of type 15 (its +0x14 field) to one of the
// dragon's bodies. NOTE: the variable type is not modelled.
void DragonSetScriptBodyVar(ape::ApeAnimScriptInstance* script, uint32_t var, void* body);
// Sets an object variable of a script instance (reference counted).
void DragonSetScriptObject(ape::ApeAnimScriptInstance* script, uint32_t var, ape::world::ApeObj* object);

} // namespace gameplay
} // namespace sly
