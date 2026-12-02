// openTIT - The West boss ("WestBoss" definitions; entity vtable 0x00B11E88,
// 0x2E0 bytes, constructor 0x000B9020; definition vtable 0x00B11E50, 0x310
// bytes, constructor 0x000B76E4, factory 0x000BB4B0; code 0x000B2C00-
// 0x000C0B80 and the destructors at 0x00743A04-0x00744300).
//
// The boss fights from three furnaces ("Furnace1".."Furnace3", entities with
// a point instance each) in an arena (a point instance whose bounds limit
// where things land). The fight has three rounds. Phase 1 of a round runs a
// list of actions (throwing entities at the player, grabbing with an arm,
// laying mines that span a laser field), the player turns valves; phase 2 is
// the leaping attack: the boss jumps around the arena, fires projectiles and
// runs scripts on a timeline, then is vulnerable to the player's attack
// (the "stuck" camera of the West boss tuning). Cut scenes start and end
// the phases. The anim script states and the event messages carry the flow.
//
// The entity is a state machine with three layers: layer 0 the phase
// (1 intro, 2 phase 1, 3 phase 1 cut scene, 4 phase 2, 5 phase 2 cut scene,
// 6 defeated), layer 1 the step within the phase, layer 2 the step within
// the current action; the per-layer state data (0x80 bytes) holds the
// current action's parameters.
#pragma once

#include "sly/entity/ScriptedEntity.h"
#include "sly/game/GameMath.h"
#include "ape/math/ApeBounds.h"
#include "ape/memory/ApeTArray.h"

#include <array>
#include <cstdint>

namespace ape::world { class ApeObj; struct ApeSkeletonBone; struct ApeLocator; }
namespace sly { struct LaserField; }
namespace sly::objects { class DamageTrigger; struct ScriptedInstanceDesc; }
namespace sly::camera { class FixedCameraMode; class StrafeCameraMode; }

namespace sly {
namespace entity {

class LaserFieldDef;
class WestBossEntity;

constexpr uint32_t kDefClass_WestBoss = 0x00100000;

// -- definition blocks ---------------------------------------------------------

// One action of a round's phase 1 list (0x14 bytes, read by 0x000BA318 from
// the round elements of "Phase1"). The kind picks the attack; the four words
// are its parameters (copied into the layer 1 state data when it starts).
struct WestBossAction {
    enum Kind : uint32_t {
        kThrow = 0,   // throw entities: min/max count (0xC56330D7/0xC5632FE9), repeats (0x2751B533), pause (0x2A4032AA)
        kGrab  = 1,   // the arm: tracking time (0x6C038E80), turn rate (0x2D3AC4D0, degrees in the file)
        kMines = 2,   // mines: min/max count (0xF0150938/0xF015084A)
        kTaunt = 3,   // an animation for at least a time (0x00274ACD)
        kWait  = 4,   // wait for a time (0x00274ACD)
    };
    union Param {
        int32_t i;
        float f;
    };
    uint32_t kind = 0;
    Param params[4] = {};
};

// One event of a round's phase 2 timeline (0x14 bytes, 0x000B9908).
struct WestBossEvent {
    enum Kind : uint32_t {
        kFire       = 0,   // a projectile from a point towards another point
        kFireAtPlayer = 1, // a homing projectile at the player
        kScript     = 2,   // a script of the boss library
    };
    uint32_t kind = 0;
    // Seconds after the previous event (attribute 0x89979442); a negative
    // value on a homing shot waits for that projectile (at most `param2`).
    float delay = 0.0f;
    uint32_t point = 0;   // +0x08 attribute 0xB9B6CDC6: point instance fired from
    union {
        float speed;      // +0x0C kFire 0x04B70827, kFireAtPlayer 0xE6DF8EF6
        uint32_t script;  // +0x0C kScript 0x9178C4CB
    };
    union {
        uint32_t target;  // +0x10 kFire 0x04C14205: point instance aimed at
        float timeout;    // +0x10 kFireAtPlayer 0x43B894DB: longest wait (also given to the projectile)
    };
    WestBossEvent() : speed(0.0f), target(0) {}
};

// The phase 2 settings of one round (0x30 bytes, 0x000B9908).
struct WestBossRound {
    ape::ApeTArray<WestBossEvent> events{0x10};   // +0x00
    float vulnerableTime = 0.0f;   // +0x14 attribute 0x8F61D65B (strafe camera time)
    float healthLeft = 0.0f;       // +0x18 attribute 0x564F61BC: health at the end of the round
    int32_t minLeaps = 0;          // +0x1C attribute 0x15219E72
    int32_t maxLeaps = 0;          // +0x20 attribute 0x15219D84
    float leapDistance = 0.0f;     // +0x24 attribute 0xE8624EBF: longest leap
    float leapTime = 0.0f;         // +0x28 attribute 0xD585ED7A (also the lead on the player)
    float stuckTime = 0.0f;        // +0x2C attribute 0x535B8D4E
};

// The throw attack (def +0x1F0, element kind 0 of "Phase1").
struct WestBossThrowDesc {
    ape::Vec3 offset{};            // +0x00 attribute 0x6A8E77E1
    uint32_t spawnPart = 0;        // +0x10 "SpawnPart" (locator, bone or object)
    uint32_t entityDef = 0;        // +0x14 attribute 0xAEDAEEAD (a laser field class definition)
    float radius = 0.0f;           // +0x18 attribute 0xB9D556E7: keeps landing spots apart
    float spread = 0.0f;           // +0x1C attribute 0xE998BF37: random extra distance
    float flightTime = 0.0f;       // +0x20 attribute 0xA2DDBF5E (also the lead on the player)
};

// The arm (def +0x220, element kind 1).
struct WestBossGrabDesc {
    uint32_t entity = 0;           // +0x00 attribute 0xD0A12D53
    uint32_t part = 0;             // +0x04 attribute 0xF4ED3EBA (bone or object)
    float returnTime = 0.0f;       // +0x08 attribute 0xE0D094B8
    float trackDelay = 0.0f;       // +0x0C attribute 0x73F8C1C4
};

// The mine attack (def +0x230, element kind 2).
struct WestBossMinesDesc {
    ape::ApeTArray<uint32_t> points{4};   // +0x00 "MinePoint" names (0xD03BFCFD, Name)
    ape::Vec3 offset{};            // +0x20 attribute 0x6A8E77E1
    uint32_t center = 0;           // +0x30 child 0x4856CB5F, Name
    uint32_t spawnPart = 0;        // +0x34 "SpawnPart"
    uint32_t laserField = 0;       // +0x38 "LaserField": the field the mines span
    uint32_t entityDef = 0;        // +0x3C attribute 0x9E7F122F
    float mineRadius = 0.0f;       // +0x40 "MineRadius" NOTE: not read by the attack
    float flightTime = 0.0f;       // +0x44 attribute 0x562C2C1C (also the wait for the landing)
    float growTime = 0.0f;         // +0x48 attribute 0xC3D02A1A
    float startRadius = 0.0f;      // +0x4C attribute 0x8078D810
};

// Instance description of the boss: nothing beyond the scripted one.

// Description of WestBoss definitions (ScriptedEntityDefDesc + 0x250 bytes,
// vtable 0x00B11E40, constructor 0x007430AC).
struct WestBossDefDesc : ScriptedEntityDefDesc {
    explicit WestBossDefDesc(const EntityDefDesc& loader);
    ~WestBossDefDesc();
    // The scripted attributes, then the boss's own; another WestBoss as
    // `parent` supplies the defaults (0x000BAAC8).
    void Parse(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
               const EntityDef* parent);
    // Takes the defaults from a parent definition.
    void CopyFrom(const class WestBossDef& def);
    // "Phase1" element (0x000BA618) and its action lists (0x000BA318), the
    // mine attack element (0x000BA084), "Phase2" (0x000B9C88) and its round
    // timelines (0x000B9908).
    void ParsePhase1(ape::xml::XmlElement* elem, const WestBossDefDesc& defaults);
    void ParsePhase2(ape::xml::XmlElement* elem, const WestBossDefDesc& defaults);

    ape::ApeTArray<uint32_t> valves{4};             // +0x80 "Valve" names
    ape::ApeTArray<uint32_t> trapDoors{4};          // +0x94 "TrapDoor" names
    struct Cutscenes { uint32_t phase1 = 0, phase2 = 0; };
    Cutscenes cutscenes[3];                          // +0xA8 per round (0xBAA6494F, 0xC257EEAE)
    ape::ApeTArray<WestBossAction> actions[3] = {ape::ApeTArray<WestBossAction>{0x10},
                                                 ape::ApeTArray<WestBossAction>{0x10},
                                                 ape::ApeTArray<WestBossAction>{0x10}};   // +0xC0
    WestBossRound rounds[3];                         // +0xFC
    struct Furnace { uint32_t name = 0, point = 0; };
    Furnace furnaces[3];                             // +0x18C ("Furnace%i": Name, "AttachPt")
    float introDelay = 0.0f;                         // +0x1A4
    float phase1Delay = 0.0f;                        // +0x1A8
    WestBossThrowDesc throwAttack;                   // +0x1B0
    WestBossGrabDesc grabAttack;                     // +0x1E0
    WestBossMinesDesc minesAttack;                   // +0x1F0
    ape::Vec3 bodyOffset{};                          // +0x240 attribute 0x0A146036
    ape::Vec3 triggerOffset{};                       // +0x250 attribute 0xCF76A788
    ape::Vec3 halfExtents{};                         // +0x260 box of the body and damage trigger
    uint32_t damageType = 0;                         // +0x270 attribute 0x6F830E8A
    float damageAmount = 0.0f;                       // +0x274 attribute 0x7D873487
    float damageKnockback = 0.0f;                    // +0x278 attribute 0x3000B249
    float phase2Delay = 0.0f;                        // +0x27C
    float leapHeight = 0.0f;                         // +0x280 attribute 0xE7E0104F
    float leapApex = 0.0f;                           // +0x284 attribute 0xD08693FA: where the arc peaks
    uint32_t targetPoint = 0;                        // +0x288 attribute 0x68A7D152
    uint32_t cameraPoint = 0;                        // +0x28C attribute 0x6885DB46
    float cameraFov = 0.0f;                          // +0x290 attribute 0xA83567AB
    float cameraBlendIn = 0.0f;                      // +0x294 attribute 0x1A08DA22
    float cameraBlendOut = 0.0f;                     // +0x298 attribute 0x706EAC4B
    uint32_t projectile = 0;                         // +0x29C attribute 0xA7FD77A6
    uint32_t homingProjectile = 0;                   // +0x2A0 attribute 0x1C705693
    float hitDamage = 0.0f;                          // +0x2A4 attribute 0xAC8D9D61
    float pushRadius = 0.0f;                         // +0x2A8 attribute 0x90DD5E33
    float pushAngle = 0.0f;                          // +0x2AC attribute 0x65C5D708 (degrees in the file)
    float field_2B0 = 0.0f;                          // +0x2B0 attribute 0x585F7EA5
    float field_2B4 = 0.0f;                          // +0x2B4 attribute 0x17326A5C
    float field_2B8 = 0.0f;                          // +0x2B8 attribute 0x1210F240
    uint32_t arena = 0;                              // +0x2C0 attribute 0x26327DB9 (point instance)
    uint32_t hudContext = 0;                         // +0x2C4 "HealthMeter"
    float minThrowDistance = 0.0f;                   // +0x2C8 attribute 0xA7A2BFFC
};

// The WestBoss definition (vtable 0x00B11E50; the definition fields are the
// description's, 0x40 bytes further on).
class WestBossDef : public ScriptedEntityDef {
public:
    explicit WestBossDef(const WestBossDefDesc& desc);
    ~WestBossDef() override;
    // Slot 7: a boss for the placement (0x000B9738).
    Entity* Spawn(EntityPlacement* placement) override;

    ape::ApeTArray<uint32_t> valves;                 // 0xC0
    ape::ApeTArray<uint32_t> trapDoors;              // 0xD4
    WestBossDefDesc::Cutscenes cutscenes[3];         // 0xE8
    ape::ApeTArray<WestBossAction> actions[3];       // 0x100
    WestBossRound rounds[3];                         // 0x13C
    WestBossDefDesc::Furnace furnaces[3];            // 0x1CC
    float introDelay = 0.0f;                         // 0x1E4
    float phase1Delay = 0.0f;                        // 0x1E8
    WestBossThrowDesc throwAttack;                   // 0x1F0
    WestBossGrabDesc grabAttack;                     // 0x220
    WestBossMinesDesc minesAttack;                   // 0x230
    ape::Vec3 bodyOffset{};                          // 0x280
    ape::Vec3 triggerOffset{};                       // 0x290
    ape::Vec3 halfExtents{};                         // 0x2A0
    uint32_t damageType = 0;                         // 0x2B0
    float damageAmount = 0.0f;                       // 0x2B4
    float damageKnockback = 0.0f;                    // 0x2B8
    float phase2Delay = 0.0f;                        // 0x2BC
    float leapHeight = 0.0f;                         // 0x2C0
    float leapApex = 0.0f;                           // 0x2C4
    uint32_t targetPoint = 0;                        // 0x2C8
    uint32_t cameraPoint = 0;                        // 0x2CC
    float cameraFov = 0.0f;                          // 0x2D0
    float cameraBlendIn = 0.0f;                      // 0x2D4
    float cameraBlendOut = 0.0f;                     // 0x2D8
    uint32_t projectile = 0;                         // 0x2DC
    uint32_t homingProjectile = 0;                   // 0x2E0
    float hitDamage = 0.0f;                          // 0x2E4
    float pushRadius = 0.0f;                         // 0x2E8
    float pushAngle = 0.0f;                          // 0x2EC radians
    float field_2F0 = 0.0f;                          // 0x2F0
    float field_2F4 = 0.0f;                          // 0x2F4
    float field_2F8 = 0.0f;                          // 0x2F8
    uint32_t arena = 0;                              // 0x300
    uint32_t hudContext = 0;                         // 0x304
    float minThrowDistance = 0.0f;                   // 0x308
};

// 0x000BB4B0.
EntityDef* CreateWestBossDef(ape::xml::XmlElement* root, ape::xml::XmlElement* elem, const EntityDefDesc& loader,
                             const EntityDef* parent);

// -- attacks --------------------------------------------------------------------

// Where things land: the arena's frame and its bounds in that frame
// (entity +0x180 / +0x1C0).
struct WestBossArena {
    ape::Matrix34 frame{};
    ape::Aabb bounds{};
};

// Base of the three attacks (vtable 0x00B11DC4): its boss and whether it
// runs (the boss updates running attacks).
struct WestBossAttack {
    explicit WestBossAttack(WestBossEntity* owner) : boss(owner) {}
    // @func 0x007438B0 WestBossAttack::~WestBossAttack
    // @func 0x007438C0 WestBossAttack::~WestBossAttack (deleting)
    virtual ~WestBossAttack() = default;
    // Slot 2: per-frame work while running.
    // @func 0x00743904 WestBossAttack::Update
    virtual void Update(float dt) { (void)dt; }
    // Slot 3: stops the attack.
    // @func 0x00743908 WestBossAttack::Stop
    virtual void Stop() { running = false; }
    // Slot 4: entity `name` left the world (message 0xCCF83851).
    // @func 0x00743918 WestBossAttack::OnEntityReleased
    virtual void OnEntityReleased(uint32_t name) { (void)name; }

    WestBossEntity* boss = nullptr;            // 0x04
    bool running = false;                      // 0x08 bit 31
};

// The throw attack (vtable 0x00B11DE0, 0x38 bytes, constructor 0x000B2C00):
// entities thrown from the spawn part to spots around the player.
struct WestBossThrowAttack : WestBossAttack {
    WestBossThrowAttack(WestBossEntity* owner, const WestBossThrowDesc* desc, const WestBossArena* arena);
    // The destructor releases the thrown list.
    // @func 0x0074391C WestBossThrowAttack::~WestBossThrowAttack
    // @func 0x00743984 WestBossThrowAttack::~WestBossThrowAttack (deleting)
    ~WestBossThrowAttack() override = default;
    // Every living thrown entity is sent to state 0x879D1B7A and released.
    void Stop() override;
    // Forgets thrown entities that are gone or named `name`.
    void OnEntityReleased(uint32_t name) override;
    // Throws a random number of entities in [minCount, maxCount] (0x000B3A60).
    void Throw(int minCount, int maxCount);

    ape::ApeTArray<Entity*> thrown{4};         // 0x0C
    const WestBossThrowDesc* desc = nullptr;   // 0x20
    const WestBossArena* arena = nullptr;      // 0x24
    LaserFieldDef* entityDef = nullptr;        // 0x28
    const ape::world::ApeLocator* locator = nullptr;   // 0x2C
    int32_t bone = -1;                         // 0x30
    ape::world::ApeObj* object = nullptr;      // 0x34
};

// The arm (vtable 0x00B11E00, 0xF0 bytes, constructor 0x000B45CC): an
// object (a whole entity, one of its bones or sub-objects) that turns to
// follow the player, then swings back to its rest pose.
struct WestBossGrabAttack : WestBossAttack {
    enum Phase : int32_t { kIdle = 0, kTracking = 1, kReturning = 2, kDone = 3 };

    WestBossGrabAttack(WestBossEntity* owner, const WestBossGrabDesc* desc);
    // Unbinds the boss script's arm variable and drops the arm entity
    // (0x000B48FC, deleting 0x000B4A34).
    ~WestBossGrabAttack() override;
    void Update(float dt) override;           // 0x000B4E88
    // Back to idle (0x000B566C).
    void Stop() override;
    // Takes the rest pose and starts tracking at `turnRate` (radians per
    // second) (0x000B4B90).
    void Start(float turnRate);
    // Swings back to the rest pose over the description's return time.
    void Return();
    // Puts the current pose on the arm (0x000B56B0).
    void ApplyPose();
    // World callback form of ApplyPose (0x000B5CF0).
    static void ApplyPoseCallback(void* unused, void* attack);

    ape::Matrix34 restPose{};                  // 0x10
    ape::Matrix34 returnFrom{};                // 0x50
    ape::Matrix34 pose{};                      // 0x90
    const WestBossGrabDesc* desc = nullptr;    // 0xD0
    Entity* entity = nullptr;                  // 0xD4 (counted reference)
    ape::world::ApeObj* object = nullptr;      // 0xD8 sub-object of the entity
    ape::world::ApeSkeletonBone* boneParent = nullptr;   // 0xDC bone the arm bone hangs from
    ape::world::ApeSkeletonBone* bone = nullptr;         // 0xE0
    int32_t phase = kIdle;                     // 0xE4 Phase
    float timer = 0.0f;                        // 0xE8
    float turnRate = 0.0f;                     // 0xEC
};

// The mine attack (vtable 0x00B11E20, 0x98 bytes, constructor 0x000B5D14):
// mines thrown onto mine points; once they land the laser field grows from
// a ring around the first mine out to its outline.
struct WestBossMinesAttack : WestBossAttack {
    enum Phase : int32_t {
        kIdle = 0, kFlying = 1, kLanded = 2, kSpanning = 3, kGrowing = 4, kArmed = 5, kCleared = 6,
    };
    struct Mine {
        Entity* entity = nullptr;
        uint32_t point = 0;                    // index into `points`
    };

    WestBossMinesAttack(WestBossEntity* owner, const WestBossMinesDesc* desc);
    // @func 0x00743A04 WestBossMinesAttack::~WestBossMinesAttack
    // @func 0x00743AEC WestBossMinesAttack::~WestBossMinesAttack (deleting)
    ~WestBossMinesAttack() override = default;
    void Update(float dt) override;           // 0x000B6C50
    void Stop() override;                     // 0x000B7384
    // Forgets mines that are gone or named `name`; their points become free.
    void OnEntityReleased(uint32_t name) override;   // 0x000B7574
    // Throws [minCount, maxCount] mines to free points, farthest from the
    // player first; the tutorial throws exactly one (0x000B6208).
    void Throw(int minCount, int maxCount);

    ape::ApeTArray<ape::Vec3> outlineFrom{0x10};   // 0x0C
    ape::ApeTArray<ape::Vec3> outlineTo{0x10};     // 0x20
    ape::ApeTArray<Mine> mines{4};                 // 0x34
    ape::ApeTArray<ape::world::ApeObj*> points;    // 0x48 the mine points found
    // 0x5C indices into `points` without a mine. NOTE: the console's
    // constructor fills it with the description indices of the points found
    // (the same values when every point exists); the port uses `points`
    // indices throughout.
    ape::ApeTArray<uint32_t> freePoints;
    const WestBossMinesDesc* desc = nullptr;   // 0x70
    ape::world::ApeObj* center = nullptr;      // 0x74
    LaserFieldDef* entityDef = nullptr;        // 0x78
    const ape::world::ApeLocator* locator = nullptr;   // 0x7C
    int32_t bone = -1;                         // 0x80
    ape::world::ApeObj* object = nullptr;      // 0x84
    LaserField* field = nullptr;               // 0x88
    int32_t phase = kIdle;                     // 0x8C Phase
    float timer = 0.0f;                        // 0x90
    bool tutorial = false;                     // 0x94 one mine, "MineLaserField_Tutorial"
};

// -- entity -----------------------------------------------------------------------

class WestBossEntity : public ScriptedEntity {
public:
    enum Phase : int32_t {
        kPhase_None = 0, kPhase_Intro = 1, kPhase_One = 2, kPhase_OneCutscene = 3, kPhase_Two = 4,
        kPhase_TwoCutscene = 5, kPhase_Defeated = 6,
    };
    enum AttackSlot { kAttack_Throw = 0, kAttack_Grab = 1, kAttack_Mines = 2, kAttackSlots = 5 };

    // One of the three furnaces (+0x1F4, stride 0x0C).
    struct Furnace {
        Entity* entity = nullptr;              // counted reference
        uint32_t scriptVar = 0;                // "Furnace%i": the script variable bound to it
        ape::world::ApeObj* point = nullptr;   // where the boss lands on it
    };
    struct Valve {
        Entity* entity = nullptr;              // counted reference
        uint32_t scriptVar = 0;                // "Valve%i"
        bool finished = false;                 // bit 31 of the third word
    };
    struct TrapDoor {
        Entity* entity = nullptr;              // counted reference
        uint32_t scriptVar = 0;                // "TrapDoor%i"
    };
    // An event of the current round with its points resolved (+0x244, 0x0C bytes).
    struct TimelineEntry {
        const WestBossEvent* event = nullptr;
        ape::world::ApeObj* point = nullptr;
        ape::world::ApeObj* target = nullptr;
    };

    explicit WestBossEntity(const objects::ScriptedInstanceDesc& desc);   // 0x000B9020
    ~WestBossEntity() override;
    // Slot 4: the scripted update, the player's average velocity, the running
    // attacks, the hits, the phase handler, then the damage trigger and the
    // body follow the boss (0x000BC118).
    bool Update(float dt) override;
    // Slot 10: a kill also stops everything and lets go of the furnaces,
    // valves, trap doors, the damage trigger and the body (0x000BB8B0).
    bool Release(bool kill) override;
    // Slot 43: valves, released entities, mine landings and the phase
    // messages (0x000BCAB8).
    void HandleMessage(const EntityMessage& msg) override;
    // Slot 36: the boss's Havok body (+0x284). NOTE: see NOTES on slot 36.
    ape::world::ApeObj* GetRenderObject() override;
    // Only impacts affect the boss: they set one of the four hit bits of
    // hitFlags (damage bit 2, else the side of the linked record).
    void OnHitCategory0(EntityHitRecord& hit) override;
    void OnHitCategory1(EntityHitRecord& hit) override;
    void OnHitCategory2(EntityHitRecord& hit) override;
    void OnHitCategory3(EntityHitRecord& hit) override;
    void OnHitCategory4(EntityHitRecord& hit) override;

    // Starts the next action of the round's phase 1 list (0x000B6A58).
    void NextAction();
    // Reacts to the hits of the frame in phase 2 (0x000BBEA8).
    void ProcessHits();
    // Phase 1 begins: layer 1 waits phase1Delay (0x000BC728).
    void BeginPhaseOne();
    // A valve was turned (message 0x35A7B402, 0x000BC7C8).
    void OnValveTurned(Entity* valve);
    // Stops the attacks and drops the cameras (0x000BB660 with the common
    // prologue of the phase messages).
    void ResetAttacks();
    void ClearCameras();   // 0x000BB660

    WestBossArena arena;                           // 0x180
    WestBossAttack* attacks[kAttackSlots] = {};    // 0x1E0 (throw, grab, mines)
    Furnace furnaces[3];                           // 0x1F4
    ape::ApeTArray<Valve> valves;                  // 0x218
    ape::ApeTArray<TrapDoor> trapDoors;            // 0x22C
    uint32_t actionIndex = 0;                      // 0x240 next action of the phase 1 list
    ape::ApeTArray<TimelineEntry> timelines[3];    // 0x244 per round
    objects::DamageTrigger* damageTrigger = nullptr;   // 0x280 "%s_TrgDmg" (counted reference)
    void* body = nullptr;                          // 0x284 keyframed box body "%s_RB"
    camera::StrafeCameraMode* strafeCamera = nullptr;  // 0x288
    ape::world::ApeObj* targetPoint = nullptr;     // 0x28C
    ape::world::ApeObj* cameraPoint = nullptr;     // 0x290
    camera::FixedCameraMode* fixedCamera = nullptr;    // 0x294
    EntityDef* projectileDef = nullptr;            // 0x298
    EntityDef* homingProjectileDef = nullptr;      // 0x29C
    Entity* awaitedProjectile = nullptr;           // 0x2A0
    // +0x2A4 bits 28-31: impacts received this frame (31 damage bit 2, 30
    // side 1, 29 side 2, 28 other); consumed by ProcessHits.
    uint32_t hitFlags = 0;
    std::array<ape::Vec3, 10> velocityStore{};     // 0x2A8 (storage of the history)
    Vec3History velocityHistory;                   // 0x2A8 recent player velocities
    ape::Vec3 playerVelocity{};                    // 0x2C0 their average
    EntityComponent* animComponent = nullptr;      // 0x2D0 the character component, if any
    uint32_t round = 0;                            // 0x2D4

private:
    // Binds the furnaces' script variables (and the arena from the
    // definition); then the damage trigger, body and timelines (0x000B8028)
    // and the valves and trap doors (0x000B8BE8).
    void CreateBody();
    void FindValvesAndTrapDoors();
    // The phase handlers (state table 0x00F64628, by layer 0 state) and
    // the step handlers they dispatch to (tables 0x00F64660 / 0x00F64688,
    // by layer 1 state).
    void UpdateIntro();                // 0x000BD748
    void UpdatePhaseOne(float dt);     // 0x000BDAA8
    void UpdatePhaseOneCutscene();     // 0x000BDB70
    void UpdatePhaseTwo(float dt);     // 0x000BDCD8
    void UpdatePhaseTwoCutscene();     // 0x000BDDA0
    void StepWait();                   // 0x000BDF40
    void StepTaunt();                  // 0x000BE030
    void StepThrow();                  // 0x000BE18C
    void StepGrab();                   // 0x000BE3F0
    void StepMines();                  // 0x000BE7F0
    void StepTwoDelay();               // 0x000BE9DC
    void StepLeap();                   // 0x000BEAF8
    void StepTimeline(float dt);       // 0x000BF438
    void StepVulnerable();             // 0x000BFB78
    void StepRecover();                // 0x000BFD7C
    void StepStruck();                 // 0x000BFEE0
    void StepPushPlayer();             // 0x000C0690

    // Shared by the phase messages: a phase handler for layer 0 is
    // started with the health clamped to `ceiling`.
    void SetHealthCeiling(float ceiling);
    // The current animation is finished (animation component or entity).
    bool AnimDone(bool resetLoops);
    // Switches the boss's anim script to a state.
    void Script(uint32_t state);
    // State data of layer 1 (the current action's parameters).
    uint8_t* StepData();
};

} // namespace entity
} // namespace sly
