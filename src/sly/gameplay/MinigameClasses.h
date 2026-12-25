// openTIT - The minigame classes (all derived from Minigame, vtables
// 0x00B20338..0x00B20C30). Each game's code is in its own file
// (BartenderMinigame.cpp, FishingMinigame.cpp, PenguinDodge.cpp, ...); the
// destructors and small virtual overrides (0x0077AF08-0x0077F4E8) are in
// MinigameClasses.cpp.
#pragma once

#include "sly/gameplay/Minigame.h"
#include "sly/gameplay/PenguinMinigames.h"
#include "ape/memory/ApeTArray.h"
#include "sly/entity/EntityInterfaces.h"
#include "sly/game/GameMessages.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/goals/GoalTypes.h"

#include <array>
#include <map>
#include <cstring>

#include <vector>

namespace agl { class AglRenderTarget; class AglTexture; class AglMaterial; }
namespace ape { class ApeGuiFile; class ApeGuiObject; class ApeAnimScriptIntVar; class ApeAnimScriptInstance; }
namespace ape::world { class ApeCameraDef; class ApeObj; class ApeSplineInstance; struct ApeSkeletonBone; }
namespace ape::xml { class XmlElement; }

namespace sly {
class SpawnGroup;
class WorldObject;
struct AppPlayer;
namespace camera { class FixedCameraMode; }
namespace audio { struct SoundName; struct SoundRequest; }
namespace goals { class PenguinGameGoal; struct FishingConfig; }
namespace hud { class HudObject; }
namespace physics { class Body; }
namespace entity { class EntityDef; struct EntityMessage; class ScriptedEntity; class GameCamera; class CompoundEntity; class EntityComponent; class RigidProp; }
namespace camera { class CameraMode; }
namespace gameplay {

// Game-side event listener base (vtable 0x00B21A30, destructor 0x0048F6B0):
// leaving every listener group is all its destructor does.
class MinigameListener {
public:
    virtual ~MinigameListener();
    // Slot 2: a message posted to a group the listener joined.
    virtual void OnListenerMessage(const void* message) { (void)message; }
    bool joined = false;   // +0x04 the listener is in some group
};

// The bartender minigame (vtable 0x00B20220 + contact listener 0x00B2028C at
// +0x38, entity listener 0x00B202B4 at +0x3C, game event listener 0x00B202D8
// at +0x40; constructor 0x003A3B30). The player slides a beer along the
// bar from one of the goal's <SLOT>s to the customer sitting there; the
// customers (three sizes) arrive at random free slots, want a number of
// beers within their patience and leave. A beer that lands anywhere but in
// a waiting customer's hand is a miss; enough misses lose the game, enough
// served customers win it. The sequencer enables the controls step by step
// in the tutorial (SeqMinigameControlCommand).
class BartenderMinigame : public Minigame,
                          public entity::EntityInterface17C,
                          public entity::EntityInterface180,
                          public GameEventListener {
public:
    using Config = goals::GoalBartenderGame::Config;
    using SlotEntry = goals::GoalBartenderGame::Entry;

    // Bits of `controls` (+0x1A8), set by the sequencer.
    enum Controls : uint32_t {
        kControl_SpawnCustomers = 0x1,
        kControl_Move           = 0x2,
        kControl_Throw          = 0x4,
        // Thrown beers are not marked as "served" (property "IgnoreBeer").
        // NOTE: name from use; the tutorial throws before this is enabled.
        kControl_Bit3           = 0x8,
        kControl_All            = 0xF,
    };
    // Bits of `gameFlags` (+0x1AC).
    enum GameFlags : uint32_t {
        kGame_PlayerDisarmed = 0x20000000,   // the player's targets were cleared
        kGame_Won            = 0x40000000,
        kGame_Lost           = 0x80000000,
    };
    // What the bartender is doing (+0x17C).
    enum PlayerState : int32_t {
        kPlayer_Idle     = 0,
        kPlayer_Moving   = 1,   // sliding to the target slot
        kPlayer_Throwing = 2,
    };
    // What a seat's customer is doing.
    enum SeatState : int32_t {
        kSeat_Arriving = 0,   // intro clip
        kSeat_Waiting  = 1,   // waiting for a beer (the patience runs)
        kSeat_Leaving  = 2,   // outro clip, then the seat cools down
        kSeat_Drinking = 3,   // drinking the beer it caught
    };
    // A queued input command (8 bytes, ring at +0x100).
    struct Command {
        enum Type : int32_t { kMoveLeft = 0, kMoveRight = 1, kThrow = 2 };
        int32_t type = kMoveLeft;
        bool flag = false;   // kThrow: the beer is "served" (bit 31 of the second word)
    };
    static constexpr int kCommandCapacity = 16;
    // One <SLOT> along the bar (0x50 bytes).
    struct Seat {
        ape::world::ApeObj* stand = nullptr;      // +0x00 point: where the bartender and the customer stand
        ape::world::ApeObj* target = nullptr;     // +0x04 point the beers are slid towards
        ape::world::ApeObj* marker = nullptr;     // +0x08 the slot's marker in the marker geometry
        ape::world::ApeObj* beerParts[3] = {};    // +0x0C beers still wanted, in the thought bubble
        const Config::Customer* customerType = nullptr;   // +0x18 null while free
        int32_t state = kSeat_Waiting;            // +0x1C SeatState
        entity::Entity* customer = nullptr;       // +0x20
        entity::Entity* heldBeer = nullptr;       // +0x24 the beer in the customer's hand
        ape::world::ApeObj* bubble = nullptr;     // +0x28 the customer's thought bubble (a clone)
        ape::world::ApeObj* fillA = nullptr;      // +0x2C patience fills of the bubble
        ape::world::ApeObj* fillB = nullptr;      // +0x30
        ape::world::ApeObj* partC = nullptr;      // +0x34 NOTE: looked up but never used
        ape::world::ApeObj* partD = nullptr;      // +0x38 NOTE: looked up but never used
        float cooldown = 0.0f;                    // +0x3C after a customer left: time until the slot is free again
        float patience = 0.0f;                    // +0x40 time waited
        float patienceLimit = 0.0f;               // +0x44
        uint32_t beersWanted = 0;                 // +0x48
        int32_t beersInFlight = 0;                // +0x4C thrown at this slot and not landed yet
        // 0x003A67C0: both patience fills show `ratio` (0..1).
        void SetPatienceFill(float ratio);
    };

    // 0x003A3B30
    BartenderMinigame(SlyGame* game, const Config* config, const ape::ApeTArray<SlotEntry>* slots,
                      uint32_t scriptLibrary, void* owner);
    ~BartenderMinigame() override;

    // Slot 9 (0x003A8C30): the update runs the bartender, the customers,
    // the beers and the scoring; the late update only the scoring.
    bool OnMessage(const Message& message) override;
    // Slot 12 (0x003A92A0): draws the impatience text over every impatient
    // customer's thought bubble.
    void PrepareRender() override;
    // Slot 15: while the game HUD is hidden the score element shows and
    // the misses popup is enabled (0x003A9160).
    void SetHudHidden(bool hidden) override;
    // Slot 20 (0x003A4030): builds the seats, the camera, the bartender and
    // the HUD for a new game.
    void Reset() override;
    // Slot 21 (0x003A52D0): takes everything down again.
    void CleanUp() override;
    // Contact listener slot 5 (0x003A96F8, thunk 0x003A9C1C): a thrown beer
    // touched something.
    void Interface17CSlot5(const void* event) override;
    // Entity listener slot 6 (0x003A9C44, copy 0x003A9D7C): a beer's body
    // is being deleted.
    void Interface180Slot6(void* body) override;
    // Event listener slot 2 (0x003AA9F0, copy 0x003AAA64): the bartender's
    // throw clip events (pick up the beer, let go of it).
    void OnGameMessage(const entity::EntityMessage& msg) override;

    // Sequencer control (SeqMinigameControlCommand).
    // @func 0x003A4010 BartenderMinigame::DisableControls
    void DisableControls() { controls = 0; }
    // @func 0x003A4000 BartenderMinigame::EnableAllControls
    void EnableAllControls() { controls |= kControl_All; }
    // @func 0x003AAAE0 BartenderMinigame::EnableMoving
    void EnableMoving() { controls |= kControl_Move; }
    // @func 0x003AAAF0 BartenderMinigame::EnableThrowing
    void EnableThrowing() { controls |= kControl_Throw; }
    // 0x003AAB08: shows the score element.
    void ShowScore();
    // 0x003AAB54: enables the misses popup.
    void ShowMisses();

private:
    // 0x003A3F90: the fill geometry's U channel is driven by the game.
    static void BindFill(ape::world::ApeObj* fill);
    // 0x003A5108: a beer's body stops reporting to the minigame; the beer goes.
    void ReleaseBeer(entity::Entity* beer);
    // 0x003A57E8: the served count changed.
    void OnServedChanged();
    // 0x003A5A00: beers that landed anywhere are taken away.
    void ProcessSpilledBeers();
    // 0x003A5D80: beers that reached a customer.
    void ProcessCaughtBeers();
    // 0x003A6880: the customers' patience and clips.
    void UpdateSeats(float dt);
    // 0x003A7264: size of the next customer (by the difficulty).
    int RandomCustomerType() const;
    // 0x003A7368: customers sit down at free slots.
    void SpawnCustomers();
    // 0x003A7CF8: input, the command queue and the bartender's movement.
    void UpdateBartender(float dt);
    // 0x003A95F4: a beer touched a customer (queued for ProcessCaughtBeers).
    void AddCaughtBeer(entity::Entity* beer, entity::Entity* customer);
    // 0x003A9EF8: the beer leaves the bartender's hand towards the slot.
    void ThrowBeer();
    // 0x003AA638: a new beer appears in the bartender's hand.
    void SpawnBeerInHand();
    // Command ring helpers (inline on the console).
    bool PushCommand(int32_t type, bool flag = false);
    void PopCommand();
    // Clip on layer 0 of an entity (through its animation component when it
    // has one); `duration` > 0 fits the clip into that time.
    static void PlayClip(entity::Entity* entity, uint32_t clip, float duration, float blend, bool loop,
                         uint32_t layer = 0, float speed = -1.0f);
    void UpdateDifficulty();

public:
    // A body of a thrown beer and its entity (sorted map at +0x48 on the console).
    struct LiveBeer {
        void* body = nullptr;
        entity::Entity* beer = nullptr;
    };
    // A beer that touched a customer (+0x60).
    struct CaughtBeer {
        entity::Entity* beer = nullptr;
        entity::Entity* customer = nullptr;
    };
    // A beer that touched the world, by its name hash (sorted map at +0x74).
    struct SpilledBeer {
        uint32_t name = 0;
        entity::Entity* beer = nullptr;
    };

    std::vector<LiveBeer> liveBeers;           // +0x48
    std::vector<CaughtBeer> caughtBeers;       // +0x60
    std::vector<SpilledBeer> spilledBeers;     // +0x74
    std::vector<Seat> seats;                   // +0x8C
    entity::EntityDef* customerDefs[3] = {};   // +0xA0 by customer type
    std::vector<uint32_t> freeSeats;           // +0xAC seat indices
    std::vector<uint32_t> occupiedSeats;       // +0xC0 seat indices
    const Config* config = nullptr;            // +0xD4
    const ape::ApeTArray<SlotEntry>* slots = nullptr;   // +0xD8
    camera::FixedCameraMode* cameraMode = nullptr;      // +0xDC
    entity::EntityDef* beerDef = nullptr;      // +0xE0
    ape::ApeGuiObject* impatienceGui = nullptr;    // +0xE4 "InGame.BartenderMinigame"
    ape::ApeGuiObject* impatienceText = nullptr;   // +0xE8 its text child
    ape::world::ApeObj* bubbleTemplate = nullptr;  // +0xEC thought bubble cloned for every seat
    ape::world::ApeObj* markers = nullptr;         // +0xF0 slot marker geometry
    hud::HudObject* scoreHud = nullptr;        // +0xF4
    hud::HudObject* missesHud = nullptr;       // +0xF8 popup showing the misses
    Command commands[kCommandCapacity];        // +0x100 ring (pointers and count up to +0x117)
    uint32_t commandRead = 0;
    uint32_t commandCount = 0;
    ape::Vec4 moveRotFrom{0.0f, 0.0f, 0.0f, 1.0f};   // +0x120 quaternions of the slide
    ape::Vec4 moveRotTo{0.0f, 0.0f, 0.0f, 1.0f};     // +0x130
    ape::Vec3 movePosFrom{};                   // +0x140
    ape::Vec3 movePosTo{};                     // +0x150
    float moveElapsed = 0.0f;                  // +0x160
    float moveDuration = 0.0f;                 // +0x164
    entity::Entity* beerInHand = nullptr;      // +0x170
    entity::Entity* bartender = nullptr;       // +0x174
    float repeatTimer = 0.0f;                  // +0x178 stick/d-pad key repeat
    int32_t playerState = kPlayer_Idle;        // +0x17C PlayerState
    // +0x180: key repeat stages and the thrown beer's flag.
    bool leftHeld = false;                     // bit 31: first step done
    bool leftRepeating = false;                // bit 30
    bool rightHeld = false;                    // bit 29
    bool rightRepeating = false;               // bit 28
    bool throwServed = false;                  // bit 27: the beer being thrown is "served"
    uint32_t currentSlot = 0;                  // +0x190
    uint32_t targetSlot = 0;                   // +0x194
    uint32_t difficulty = 0;                   // +0x198 threshold block in use (0..4)
    uint32_t served = 0;                       // +0x19C customers that got all their beers
    uint32_t misses = 0;                       // +0x1A0
    uint32_t customersPresent = 0;             // +0x1A4
    uint32_t controls = 0;                     // +0x1A8 Controls
    uint32_t gameFlags = 0;                    // +0x1AC GameFlags
    ape::ApeAnimScriptIntVar* missesVar = nullptr;   // +0x1B0 director script variable 0x6CA5F0FA
};

// The fishing minigame (vtable 0x00B20428, constructor 0x003B3148): the
// player hooks a fish and reels it in while its pull moves through the
// configured tracking bands; the director script and the scripts of the
// fish and of the hooked catch follow the game's states.
class FishingMinigame : public Minigame {
public:
    // 0x003B3148: driven by the goal's lifetime script from the shared goal
    // script library.
    FishingMinigame(SlyGame* game, const goals::FishingConfig* config, uint32_t scriptLibrary, void* owner);
    ~FishingMinigame() override;
    // Slot 15 (0x003B6F68): with the game HUD hidden the capture text
    // shows; when it returns the capture text is put away.
    void SetHudHidden(bool hidden) override;

    // Slot 20 (0x003B39A8): a new round: the counters clear, the player
    // gives up targeting and its body, the capture texts show the catch
    // count, the spawn group starts making catches, the fish gets its
    // capsule body (in the pond frame raised by the visual offset) and is
    // spawned there, and the fixed camera of the start camera definition
    // eases in looking at the fish.
    void Reset() override;
    // 0x003B3298: the fish plays its slow or fast swim clip (by its speed)
    // whenever the last one ended and, unless the game holds it, its script
    // follows with the matching state.
    void UpdateFishAnimation();
    // 0x003B4D24: the tracking band of `percent` (how far into the reel-in
    // the pull is); entering a new band switches the fish, the catch and
    // the director script to the band's state.
    void SetTrackBand(float percent);
    // 0x003B4A44: the catch is over: landed (`caught`) or lost (`snapped`:
    // the line broke, `tooFast`: reeled too hard, else by the band reached).
    void EndCatch(bool caught, bool snapped, bool tooFast);
    // 0x003B5388: the fish, the hooked catch and the director script get
    // the track value (configuration track_E965B9B4) and the track state.
    void PublishTrackValue();
    // 0x003B6420: the camera eases its field of view (wider while a catch
    // is hooked) and slides along its view axis to stay level with the
    // point at the camera offset from the fish.
    void UpdateCamera(float dt);

    // Something to catch (0x40-byte records, one per entity the spawn
    // group made).
    struct Catch {
        // States of a catch (+0x30).
        enum State : uint32_t {
            kFree = 0,     // swims about and may be hooked
            kStunned = 1,  // got away: not offered until `timer` runs out
            kLanded = 2,   // landed: swings onto the fish over the landing time, then goes
        };
        // +0x00 / +0x10: when landed, the catch's rotation and its offset in
        // the fish's frame (the swing onto the fish starts from them).
        ape::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};
        ape::Vec3 offset{};
        entity::Entity* entity = nullptr;   // +0x20 (holds a reference)
        // +0x24: hooked, the time it has been tracked (up to the track time
        // track_E965B9B4); stunned / landed, the time left.
        float timer = 0.0f;
        float speedScale = 1.0f;            // +0x28 root motion scale (eases to the target)
        float targetSpeedScale = 1.0f;      // +0x2C 1, or the track speed scale while hooked
        uint32_t state = kFree;             // +0x30 State
        uint8_t field_34[0x0C] = {};
    };
    // 0x003B34B0: the fish follows its physics body (when the body is in
    // the world) and the detect point follows the fish's detect part; the
    // fish's component 0xA848D08E shows while nothing is hooked; with a
    // catch hooked the line object of the fish's script is stretched to
    // reach it (its length variable, default 5) and the line update
    // callback is queued.
    void UpdateFishPosition();
    // 0x003B5170: the point of `target` the fish goes for: the move block's
    // offset +0xF0 in the target's frame plus the offset +0xE0 in the spawn
    // group's frame. Zero without a target.
    ape::Vec3 GrabPoint(entity::Entity* target) const;
    // 0x003B55B8: the free catch whose grab point is nearest to `point` in
    // the ground plane, within the tracking distance; null when none.
    Catch* FindNearestCatch(const ape::Vec3& point);
    // 0x003B4EC0: attaches `catchEntity` to the fish where it is now
    // (keeping its own rotation); `offset` (optional) receives the offset in
    // the fish's frame.
    void AttachCatch(entity::Entity* catchEntity, ape::Vec3* offset);
    // 0x003B6C30: the game is lost once the goal failed (the fish hears of
    // it, a hooked catch gets away); updates move the fish by the player's
    // input and queue the rod callback (and the capture prompt unless the
    // screen fades); late updates count down to the moment the director
    // script starts the game (once enough catches exist and nothing else
    // runs), then place the fish, the camera and run the catching logic.
    bool OnMessage(const Message& message) override;
    // Slot 21 (0x003B4670): the game ends: the prompts go, the fish is
    // removed, its body leaves the physics world, the catches are let go,
    // the spawn group stops, the fishing camera leaves (over the ease-out
    // time) and the player gets back their targeting, activity and body;
    // the capture texts and the health meter return.
    void CleanUp() override;
    // 0x003B6760: the fish's physics body swims by the left stick (or the
    // pad's motion with the motion setting), scaled per axis between the
    // input ranges (faster with button 0x200), in the body's frame.
    void SteerFish();
    // 0x003B5720: hooking, reeling and landing. Without a hooked catch the
    // nearest free one in reach is hooked. The hooked catch is tracked while
    // it stays in reach until the track time is up (the band follows the
    // share of it); then the player has the reaction time to press button
    // 0x80 (landing it) or it gets away. The other catches swim at their
    // speed scale, lifted towards the pond by the move offset as their timer
    // runs; stunned ones recover, landed ones swing onto the fish and are
    // then removed (the goal event goes out once enough are landed).
    void UpdateCatching(float dt);
    // 0x003B8338: callback list 0 entry queued every update.
    static void RodCallback(void* unused, void* context);
    // 0x003B7050: the rod follows the pad's motion.
    void UpdateRod();
    // 0x003B77D8: the spawn group made `object`: it becomes a catch (up to
    // 0x20), referenced and listening to the fishing messages.
    static void OnCatchSpawned(WorldObject* object, void* minigame);
    // 0x003B8314: callback list 1 entry queued while a catch is hooked.
    static void LineCallback(void* unused, void* context);
    // 0x003B7998: lays the line's bones between the fish and the catch.
    void UpdateLine();

    ape::ApeTArray<Catch> catchList;   // +0x38 (capacity 0x20)
    ape::Vec3 detectPoint{};           // +0x50 world position of the lure's detect part
    const goals::FishingConfig* config = nullptr;   // +0x60
    camera::FixedCameraMode* cameraMode = nullptr;   // +0x64 follows the fish
    // +0x68 the player's fish (spawned from the configuration's entity
    // definition).
    entity::Entity* fish = nullptr;
    // +0x6C the hkpCharacterRigidBody wrapping the fish body on the console
    // (the port uses a plain body; always null).
    void* field_6C = nullptr;
    physics::Body* fishBody = nullptr; // +0x70 the fish's physics body (the fish follows it)
    ape::world::ApeObj* detectObject = nullptr;   // +0x74 object of the fish named by the detect part
    ape::world::ApeSkeletonBone* detectBone = nullptr;   // +0x78 bone of that name (preferred)
    // +0x7C: while set the fish's script is left to the game (set when a
    // catch is hooked, cleared by EndCatch).
    uint32_t holdFishScript = 0;
    SpawnGroup* spawnGroup = nullptr;  // +0x80 makes the catches (its level object gives the pond frame)
    Catch* hooked = nullptr;           // +0x84
    int32_t trackBand = -1;            // +0x88 current tracking band (-1: none)
    float reactionTime = 0.0f;         // +0x8C time since the landing prompt showed
    uint32_t catches = 0;              // +0x90 fish landed so far
    bool lost = false;                 // +0x94 bit 31: the goal failed
    bool started = false;              // +0x95 the director script was started
    float startDelay = 0.0f;           // +0x98 countdown before the start
    // +0xA0 NOTE: copied by Reset from the local player's application input
    // block (app +0xE0 + index * 0x2EC0, not modelled in AppPlayer); no user
    // was found.
    ape::Vec4 field_A0{};
};

// The hideout minigame (vtable 0x00B20488) is HideoutMinigame
// (sly/gameplay/HideoutMinigame.h).

// The ping pong sub game of the hideout (vtable 0x00B204E8, constructor
// 0x003C6CC0): Sly and Bentley play at the hideout's table. Each player is
// either driven by a pad or by the computer; a ball record at +0x190
// does the ball physics. The update runs from slot 25 (the base OnMessage
// is kept).
class PingPongMinigame : public Minigame {
public:
    // The ball (record of 0x70 bytes at +0x190). Gravity pulls it at
    // 10 units/s^2; the table surface is at height 1.
    struct Ball {
        enum State : int32_t {
            kState_None = 0,
            kState_Hidden = 1,     // out of play: hidden
            kState_Held = 2,       // in a player's hand (moved by the player)
            kState_Dropping = 3,   // falls until it meets the table
            kState_Bouncing = 4,   // bounces on the table until it stops
            kState_Flying = 5,     // free flight after a shot
            kState_Arc = 6,        // follows an arc from `arcFrom` to `arcTo`
        };
        // 0x003CB968: steps the ball by `dt` (scaled by `timeScale`).
        void Update(float dt);
        // 0x003CB808 free flight (the floor stops it), 0x003CB260 arc,
        // 0x003CB430 bouncing, 0x003CB618 dropping.
        void UpdateFlying(float dt);
        void UpdateArc(float dt);
        void UpdateBouncing(float dt);
        void UpdateDropping(float dt);
        // One gravity step of position and velocity.
        void Integrate(float dt);
        // 0x003CBC24: spawns the ball entity (definition 0xBCA1B969) at the
        // first serve point, without physics or targeting, active.
        void Spawn(const ape::world::ApeObj* servePoint);
        // The entity moves to `position`, keeping its rotation.
        void PlaceEntity();

        int32_t state = kState_None;     // +0x00
        uint8_t field_04[0x1C] = {};
        ape::Vec3 position{};            // +0x20
        ape::Vec3 velocity{};            // +0x30
        ape::Vec3 arcFrom{};             // +0x40
        ape::Vec3 arcTo{};               // +0x50
        float arcTime = 0.0f;            // +0x60
        float arcDuration = 1.0f;        // +0x64
        float timeScale = 1.0f;          // +0x68 >1.8 shows the fast trail
        entity::Entity* entity = nullptr;   // +0x6C
    };
    // One side of the table (0x90 bytes at +0x70 / +0x100).
    struct Player {
        PingPongMinigame* owner = nullptr;   // +0x00
        entity::Entity* character = nullptr; // +0x04 the player's character (not released)
        // +0x08 how fast the character follows the ball; +0x0C NOTE: a
        // second skill value. Losing a point raises both (0.02 / 0.1),
        // winning one lowers them again (not below 0.3 / about 0.7).
        float moveSpeed = 0.53f;
        float field_0C = 1.0f;
        ape::Vec3 position{};                // +0x10 where the character stands (on `path`)
        ape::Vec3 velocity{};                // +0x20 the character's speed along `path`
        ape::Vec3 restPoint{};               // +0x30 where the character waits (middle of `path`)
        // +0x40..+0x48: the side's point objects (set up by 0x003D28C8).
        // NOTE: the update needs all three.
        ape::world::ApeObj* points[3] = {};
        // +0x4C: the player's state; 7 and 8 end the rally (NOTE: names
        // unknown).
        int32_t state = 0;
        int32_t nextState = 0;               // +0x50 state entered from state 0 (Reset: 1 / 4)
        int32_t side = 0;                    // +0x54 0 / 1
        int32_t index = 0;                   // +0x58 0 / 1

        // 0x003CCC68: the character goes to the point of `path` nearest to
        // `target` and plays its side step (or idle) clip.
        void MoveToward(const ape::Vec3& target);
        // Plays `clip` on the character unless it is already the current
        // one; a new clip waits until a non-looping one has finished.
        void PlayClip(uint32_t clip, bool waitForEnd);
        // Plays `clip` at once and makes it the current one.
        void ForceClip(uint32_t clip);
        // Ends the point: the next state is `next`, the ball is reset.
        void EndPoint(int32_t next, bool receiving);

        // State handlers (pad and computer players share them).
        // 0x003CFA18 states 1-2: the ball sits in the hand for 0.3 s, then
        // is tossed up (state 3).
        void UpdateToss(float dt);
        // 0x003D1268 state 1: the server wanders to a random spot of its
        // side, settles, then takes the ball in hand (state 2).
        void UpdateServe(float dt);
        // 0x003D0598 state 3 (computer): follows the ball and returns it.
        void UpdateRally(float dt);
        // 0x003CDEA0: the paddle (`paddleFrame`) hits the ball toward
        // `aim`: it flies in a 1 s arc to a spot of the far half of the
        // table, chosen along the table's width.
        void HitBall(const ape::Matrix34& paddleFrame, const ape::Vec3& aim);
        // 0x003D03A0 state 4: walks back toward `restPoint`.
        void UpdateReturn(float dt);
        // 0x003D0158 state 5: the point is won (the score goes up), then
        // serve.
        void UpdatePointWon(float dt);
        // 0x003CFF28 state 7 / 0x003CFD10 state 8: the game is won / lost.
        void UpdateGameWon(float dt);
        void UpdateGameLost(float dt);

        // Pad player handlers (sounds for the first player, a rematch on
        // the pad's cross button once the game is over).
        // 0x003CCA60 state 5, 0x003CC720 state 7, 0x003CC420 state 8.
        void UpdatePadPointWon(float dt);
        void UpdatePadGameWon(float dt);
        void UpdatePadGameLost(float dt);
        // 0x003CF0F8 serve (1), 0x003CC068 toss (2), 0x003CE2C0 rally (3),
        // 0x003CD4A0 waiting (4).
        void UpdatePadServe(float dt);
        void UpdatePadToss(float dt);
        void UpdatePadRally(float dt);
        void UpdatePadWait(float dt);
        // The pad's swing buttons (part of 0x003CD4A0 and 0x003CE2C0).
        void PadSwings();
        // 0x003CD290: the pad's left stick (or the d-pad) moves the
        // character along its path; `velocity` follows.
        void PadMove(float dt);
        // Both sides start the next game: `winner` serves.
        static void StartRematch(Player& winner, Player& loser);
        // The pad of this side (application player block).
        AppPlayer& Pad() const;
        bool computer = false;               // +0x5C played by the computer (else by a pad)
        bool backhand = false;               // +0x5D the last swing was a backhand (a faster ball)
        bool field_5E = false;               // +0x5E set on the second player while the first serves (NOTE)
        float stateTime = 0.0f;              // +0x60 time in `state`
        float swingTime = 0.0f;              // +0x64 time left in the current swing
        float pathParam = 0.5f;              // +0x68 the character's place on `path`
        ape::world::ApeSplineInstance* path = nullptr;   // +0x6C the side's movement spline
        Ball* ball = nullptr;                // +0x70 the ball record (+0x190)
        bool field_74 = false;               // +0x74 NOTE: cleared when a rally starts
        Player* opponent = nullptr;          // +0x78
        bool field_7C = false;               // +0x7C NOTE: cleared when a serve starts
        uint8_t field_7D[3] = {};
        uint32_t currentAnim = 0;            // +0x80 clip last played on the character
        entity::Entity* paddle = nullptr;    // +0x84
        uint8_t field_88[8] = {};
    };

    // 0x003C6CC0: a sub game of `game` with the director script `scriptName`
    // of `scriptLibrary`; becomes the active instance.
    PingPongMinigame(SlyGame* game, uint32_t scriptLibrary, uint32_t scriptName, void* owner);
    // The instance is no longer the active one (0x00F65844), its callback
    // list 0 entry goes, the effects of the ball entity are killed and the
    // ball stops updating.
    ~PingPongMinigame() override;
    // Slot 21 (0x003D3190): the table camera mode goes, the paddles' and
    // characters' effects are killed (the paddles stop updating) and the
    // score elements hide.
    void CleanUp() override;
    // Slot 20 (0x003D2CD0): pushes the table camera, finds the table's
    // points, sets up both sides and spawns the ball; the scores show 0.
    void Reset() override;
    // 0x003D28C8: side `index` is played by `character` along spline
    // `pathName`; its paddle spawns at `home`.
    void SetUpPlayer(int index, entity::Entity* character, uint32_t pathName, ape::world::ApeObj* home,
                     ape::world::ApeObj* near, ape::world::ApeObj* far);
    virtual bool Slot22();
    virtual bool Slot23();
    virtual bool Slot24();
    // Slot 25 (0x003D280C): the update: the director script's start state
    // plays once, then the camera, the players, the ball and the score
    // elements update and the paddle attachment callback is queued.
    virtual void Update25(float dt);
    // 0x003D2514: each player updates (pad or computer) while its points
    // are set up; the time in an unchanged state grows. NOTE: while the
    // first player is in state 7 or 8 the update stops after it (and the
    // words +0x50 / +0x54 are cleared).
    void UpdatePlayers(float dt);
    // 0x003D1AD8 computer player (state machine), 0x003CF648 pad player.
    static void UpdateComputer(Player& player, float dt);
    static void UpdateHuman(Player& player, float dt);
    void UpdateCamera();
    void UpdateBall(float dt);
    void UpdateScore(float dt);
    // 0x003D35E8: game callback queued by the update (0x003D33AC paddles).
    static void AttachPaddlesCallback(void* context, entity::Entity* owner);
    // 0x003D33AC: the paddles follow the characters' hands.
    void AttachPaddles();

    // 0x003CE128: a rally of Mechanic.PingPong.Award.NumHits returns
    // marks the hideout; all Award.NumLevels marked give the trophy.
    void CheckRallyAward();

    // 0x00F65844: the running instance.
    static PingPongMinigame* s_active;

    camera::CameraMode* tableCamera = nullptr;   // +0x38 pushed by Reset
    uint32_t field_3C[5] = {};
    int32_t scores[2] = {};                      // +0x50 / +0x54 points of the players; 11 wins
    entity::Entity* characters[2] = {};          // +0x58 / +0x5C the players' characters
    entity::Entity* paddles[2] = {};             // +0x60 / +0x64
    Player* players[2] = {};                     // +0x68 / +0x6C
    Player playerA;                              // +0x70
    Player playerB;                              // +0x100
    Ball ball;                                   // +0x190 (+0x1FC the ball entity)
    // +0x200..+0x210: the table's points (0xFE7A85EF, the two sides'
    // 0x4B0DC7B7 / 0x4B0DC7B8, the serve points 0x55CF649C / 0x55CF649D).
    ape::world::ApeObj* tablePoints[5] = {};
    ape::ApeAnimScriptInstance* director = nullptr;   // +0x214 NOTE: the script whose start state plays
    bool started = false;                        // +0x218
    float field_21C = 0.0f;                      // +0x21C set to 1 while a player serves (states 1 / 2)
    float winPulseTime = 0.0f;                   // +0x220 phase of the winner's score pulse (0..1)
    ape::Vec3 scoreScale{};                      // +0x230 the score elements' field scale
    // +0x244 NOTE: without it the second player is also pad driven.
    int32_t rallyHits = 0;                       // +0x240 returns in the current rally
    bool field_244 = false;
    bool field_245 = false;
};

// A shake prompt of the quick time events (record at QteMinigame +0x1CC):
// the first pad's motion sensors must exceed `threshold` before `timeout`.
struct QteShakeDetector {
    // 0x003D360C: while time remains, a strong enough motion triggers (and
    // restarts the timer); otherwise the timer runs.
    void Update(float dt);

    float threshold = 0.0f;   // +0x00 motion magnitude needed
    float timeout = 0.0f;     // +0x04
    float timer = 0.0f;       // +0x08
    bool triggered = false;   // +0x0C
};

// The quick time event minigame (vtable 0x00B20558, constructor 0x003D3704).
// The goal's configuration lists timed events; each event has a runtime
// record (status, HUD prompt), each animation set a progress record, and the
// controllable character's health picks one of the three prompt levels.
class QteMinigame : public Minigame {
public:
    using Config = goals::GoalQteGame::Config;
    using Event = goals::GoalQteGame::Event;

    // 0x003D3704: `config` is the goal's configuration (the console copies
    // it into the minigame; it is read only here and outlives the minigame).
    QteMinigame(SlyGame* game, const Config* config, uint32_t scriptLibrary, void* owner);
    ~QteMinigame() override;
    // Slot 10 (0x003D8A80): pausing hides the button objects of the button
    // events (resuming leaves them to the game).
    void OnGamePaused(bool paused) override;
    // Slot 21 (0x003D4934): tears down the button objects and scripts, the
    // controllable, the HUD frame, the progress records and the sequence.
    void CleanUp() override;
    // Slot 20 (0x003D3FD0): starts the sequence over: fresh event and set
    // records, the controllable spawned as the player's character, the HUD
    // frame, music, the director, the prompt HUD and the button objects.
    void Reset() override;
    // Slot 9 (0x003D75A8): the per-frame update. Playing (state 1): starts
    // the music once loaded, follows its stream position as the sequence
    // clock, places the button objects on the scrolling lane, starts and
    // updates the events and ends after the last one; state 2 waits the end
    // delay and fades out, state 3 reports the win. Every state keeps the
    // controllable on its prompt level's idle animation.
    bool OnMessage(const Message& message) override;

    // Runtime status of an event (+0x00 of its record at +0x188).
    enum EventStatus : int32_t {
        kStatus_Pending = 0,
        kStatus_Active = 1,      // NOTE: inferred
        kStatus_Succeeded = 2,
        kStatus_Failed = 3,
    };
    // Status of an animation set (AnimSetProgress::status).
    enum SetStatus : int32_t {
        kSet_Idle = 0,
        kSet_Running = 1,
        kSet_Completed = 2,      // every event of the set succeeded
        kSet_Failed = 3,
    };
    // Bits of `flags` (+0x1C8).
    enum Flags : uint32_t {
        kFlag_Running     = 0x80000000u,   // NOTE: set by the constructor and every success
        kFlag_Hit         = 0x40000000u,   // a button was hit in this frame
        kFlag_Missed      = 0x20000000u,   // an event was missed in this frame
        kFlag_10000000    = 0x10000000u,   // NOTE: only ever cleared
        kFlag_MusicStarted = 0x08000000u,
        kFlag_AnimsLocked = 0x04000000u,   // a set finished: no more character animations
        kFlag_02000000    = 0x02000000u,
        kFlag_01000000    = 0x01000000u,
    };
    // Bits of `buttonInput` (+0x1C0): one per GoalQteGame::Button; the high
    // nibble repeats them for buttons held from an earlier frame.
    static constexpr uint32_t kHeldShift = 4;

    // The runtime record of an event (0x28 bytes on the console).
    struct EventState {
        int32_t status = kStatus_Pending;            // +0x00 EventStatus
        uint32_t cutscene = 0;                       // +0x04 sequence event: the cutscene queued
        // Button events: the prompt scales from `promptScaleFrom` to
        // `promptScaleTo` over `promptGrowTime` seconds from `promptGrowStart`
        // (+0x04..+0x20 on the console, overlapping `cutscene`).
        float promptScaleFrom[3] = {};
        float promptScaleTo[3] = {};
        float promptGrowStart = 0.0f;
        float promptGrowTime = 0.0f;
        ape::ApeGuiObject* prompt = nullptr;         // +0x24 HUD prompt
        // NOTE: on the console these two live in the minigame's copy of the
        // event (data words 6 and 7 of a button event).
        ape::world::ApeObj* buttonObject = nullptr;
        ape::ApeAnimScriptInstance* buttonScript = nullptr;
    };
    // Progress of an animation set (8 bytes, keyed by set id at +0x170).
    struct AnimSetProgress {
        uint32_t successes = 0;
        int32_t status = kSet_Idle;
    };

    // 0x003D4C70: switches the director to the prompt level's reaction
    // state (`previousLevel` says from which side it came) and plays the
    // level's idle animation on the controllable.
    void OnPromptLevelChanged(int previousLevel);
    // 0x003D7408: the same for entering the current level without a change.
    void PlayPromptLevelState();
    // 0x003D7310: latches the face buttons of the first pad.
    void LatchButtons();
    // 0x003D5100: books the result of event `index` into its animation set;
    // false when the event has no set (or the set already failed).
    bool BookEventResult(uint32_t index);
    // 0x003D4E34: replaces the prompts of a failed set's events.
    void ReplaceSetPrompts(int setId);
    // Template of ReplaceSetPrompts (a constant null object on the console).
    ape::ApeGuiObject* promptTemplate = nullptr;
    ape::ApeGuiObject* promptTemplateParent = nullptr;
    void* promptTemplateOwner = nullptr;
    // 0x003D5CC8: event `index` succeeded: rewards the controllable, picks
    // the prompt level from its health and ends the minigame after the last
    // event.
    void OnEventSucceeded(int index);
    // 0x003D54D8: event `index` (-1: a press outside any event) was missed:
    // damages the controllable, plays the miss and rumbles the pad.
    void OnEventFailed(int index);
    // 0x003D58E8: button event `index` was hit in time: heals the
    // controllable and plays the combo state of the run of hits.
    void OnButtonSucceeded(int index);
    // 0x003D6C18: event `index` comes up: a button event opens (or counts
    // as hit when its time has passed), a shake starts the shake prompt, a
    // sequence queues its cutscene (picked by the controllable's health),
    // scripts, state changes and input switches run at once. The
    // presses that fall into the reward of a set (its coins and dance) are
    // left out, unless the player failed the set.
    void StartEvent(uint32_t index);
    // 0x003D5EE8: per-frame update of event `index`: the press window of a
    // button event (hit, wrong button, too late) and the growing prompt, the
    // shake window of a shake event, the end of a sequence's cutscene.
    void UpdateEvent(uint32_t index, float dt);
    // The shake event `index` ended (`succeeded` or not): plays its result
    // animation and resumes the sequence (or plays the result camera clip).
    void EndShake(uint32_t index, bool succeeded);
    // Shows the button prompt when the next waiting event after `index` is
    // a button event.
    void ShowPromptIfButtonNext(uint32_t index);
    void UpdatePlaying(float dt);
    // Places the button objects of the button events inside the visible
    // part of the lane (and hides the others).
    void PlaceButtonObjects();
    // Starts the events that are due and updates the active ones.
    void RunEvents(float dt);
    // Debug text of the play state (Mechanic.QTEGame.DebugDraw): camera clip,
    // the controllable's animation and the sequence clock.
    void DrawPlayingDebug() const;
    void UpdatePromptLevel();
    void FinishAfterEvent(int index);
    void DropPrompt(uint32_t index);

    const Config* config = nullptr;
    std::vector<EventState> eventStates;                  // +0x188 one per event
    std::map<int32_t, AnimSetProgress> setProgress;       // +0x170
    entity::ScriptedEntity* controllable = nullptr;       // +0x19C
    audio::SoundName* soundName = nullptr;                // +0x1A0 config.bgMusic
    audio::SoundRequest* voice = nullptr;                 // +0x1A4 the music's request
    uint32_t musicVoice = 0;                              // +0x1A8 audio::VoiceId of the started music
    ape::ApeGuiObject* guiFrame = nullptr;                // +0x1AC config.guiParentFrame
    int32_t promptLevel = 2;                              // +0x1B0 0 low, 1 medium, 2 high
    float field_1B4 = 0.0f;                               // +0x1B4 config.field_10C
    float field_1B8 = 0.0f;                               // +0x1B8 config.field_10C
    int32_t field_1BC = -1;
    uint32_t buttonInput = 0;                             // +0x1C0
    int32_t comboCount = 0;                               // +0x1C4 hits since the last miss
    uint32_t flags = kFlag_Running;                       // +0x1C8 Flags
    QteShakeDetector shake;                               // +0x1CC
    uint8_t field_1DC = 0;
    uint8_t field_1DD = 0;
    uint32_t field_1E0 = 0;
    ape::ApeAnimScriptIntVar* eventVar = nullptr;         // +0x1E4 director variable 0x58203278 (event index)
    int32_t field_1E8 = -1;
    ape::world::ApeObj* promptParts[5] = {};             // +0x1EC parts of the prompt HUD element
};

// The fencing minigame (vtable 0x00B205B8 + listener 0x00B2061C at +0x38;
// constructor 0x003D8B34).
class FencingMinigame : public Minigame, public MinigameListener {
public:
    // 0x003D8B34: `config` is the goal's configuration block (+0xA14 of the
    // fencing goal); the goal passes its script library and no script.
    FencingMinigame(SlyGame* game, const void* config, uint32_t scriptLibrary, uint32_t scriptName, void* owner);
    ~FencingMinigame() override;
    // Slots 10 and 12: nothing (own copies of the base behaviour).
    void OnGamePaused(bool paused) override;
    void PrepareRender() override;
    // Slot 14: answers "no" (the base says yes).
    bool DrivesHud() override;

    // Slot 21 (0x003DAA70): the camera leaves the fencer (its mode removed),
    // the listener stops and the fencer is sent to its end state, put to
    // rest and released.
    void CleanUp() override;
    // Slot 20 (0x003DA570): starts the duel against entity 0xFB7FA14D: the
    // player's character becomes the fencer, the game camera rides on it
    // with an opening clip, both fencers go idle and every duel counter is
    // cleared. Nothing happens while an opponent is already set.
    void Reset() override;

    entity::Entity* fencer = nullptr;      // +0x40 NOTE: the player's fencer
    entity::Entity* opponent = nullptr;    // +0x44
    entity::GameCamera* camera = nullptr;  // +0x48 attached to the fencer
    camera::CameraMode* cameraMode = nullptr;   // +0x4C pushed on `camera`
    const void* config = nullptr;      // +0x64 the goal's configuration

    // 0x003DB698: the button prompt. While `promptTime` runs, a press of
    // one of the four face buttons ends it (the right one sets phase 2 and
    // `promptHit`), and button 0x08 records game event 0x0D; afterwards any
    // face button press sets phase 1. NOTE: names of the phases unknown.
    void UpdateButtonPrompt();
    int32_t phase = 0;                 // +0x54
    int32_t promptButton = 0;          // +0x58 1..4, the button the prompt asks for
    float promptTime = 0.0f;           // +0x84
    bool promptHit = false;            // +0xAE

    // Listener slot 2 (0x003DA128, thunk 0x003DA528 at +0x38): the fencers'
    // animation events (hashes of the event names; names not recovered).
    void OnListenerMessage(const void* message) override;
    // Duel states shared by both fencers (the clip each plays is listed in
    // SetFencerState / SetOpponentState). NOTE: names inferred from the
    // events that select them.
    enum DuelState {
        kDuel_Idle = 0, kDuel_Attack = 1, kDuel_Parried = 2, kDuel_Staggered = 3,
        kDuel_Parry = 4, kDuel_Counter = 5, kDuel_Hit = 6, kDuel_KnockedOff = 7,
        kDuel_Clash = 8, kDuel_Finish = 9,   // 9: only recorded, its clip is played by UpdateDuel
    };
    // 0x003D95E0: puts the player's fencer (+0x40) into `state`, playing its
    // clip at the fencing speed. An attack picks the next attack variant and
    // pushes both fencers' targets back down the track; every
    // AttacksUntilCounter attacks (with CounterAttack on, while the fencer
    // is not past 0.75 of the track) it also draws the counter combo
    // length. A parry continues from the opponent's attack time; the clash
    // also plays the camera's clash clip.
    void SetFencerState(int state);
    // 0x003D8C10: same for the opponent (+0x44): its attack draws the delay
    // before the next attack and pushes the targets up the track.
    void SetOpponentState(int state);
    // Plays `clip` on layer 0 of `who` at the fencing speed (0x003D8C10/0x003D95E0 inline).
    static void PlayDuelClip(entity::Entity* who, uint32_t clip);
    // Moves both target parameters by `delta`, clamped so the moved one
    // (the fencer's target when `fencerSide`) stays in [0, 1].
    void PushTargets(float delta, bool fencerSide);
    int32_t fencerState = 0;           // +0x5C
    int32_t opponentState = 0;         // +0x60
    float fencerTarget = 0.0f;         // +0x6C spline parameter the fencer moves to
    float opponentTarget = 0.0f;       // +0x74 same for the opponent
    float opponentAttackDelay = 0.0f;  // +0x78 drawn in [AttackMinTime, AttackMaxTime]
    float clashTime = 0.0f;            // +0x80 time spent in the clash
    int32_t clashInputs = 0;           // +0x90 presses during the clash
    int32_t opponentCombo = 0;         // +0x94 attacks/parries since the opponent was hit
    int32_t fencerAttacks = 0;         // +0x98 attacks since the last counter draw / hits on the stunned opponent
    int32_t fencerParries = 0;         // +0x9C
    int32_t counterHits = 0;           // +0xA0 length of the drawn counter combo
    int32_t attackVariant = 0;         // +0xA8 0..3, picks the attack/parry clip

    // Slot 9 (0x003DC860): each update while both fencers are alive
    // and the duel is not over (+0xB0) runs the duel step, the
    // button prompt and the follow-up step. Always answers true.
    bool OnMessage(const Message& message) override;
    // 0x003DB840: the duel step, run on the fencers' layer-0 clips: the
    // clash (button mashing against ClashDuration / ClashInputsToWin), the
    // end of the opponent's counter and hit, the opponent's attack timer
    // and counter combos, and the player's input (phase 1 attack, phase 2
    // parry) once the fencer's clip allows it. See the tuning names used.
    void UpdateDuel(float dt);
    // 0x003DB140: the step after the button prompt. Enough hits on the
    // opponent record game event 0x0D. The fencer is kept 4 units in front
    // of the opponent, facing it; after 5 frames the duel track is the
    // spline nearest the opponent (within 5 units; the fencers then start
    // 4 units apart around its middle) and the fencers glide towards their
    // targets. While the prompt runs both fencers play at the tell's time
    // scale and the camera zooms in (with CameraZoomDuringParryWindow),
    // otherwise they play at normal speed and the zoom eases out (not while
    // the fencer is hit). Then the camera follows; a fencer without health
    // records game event 0x0E and ends the duel.
    void UpdateAfterPrompt(float dt);
    // 0x003DABB8: places the duel camera (a fixed mode pushed on the first
    // call) beside the fencers: behind the fencer's side axis at a distance
    // blending from CameraDist to CameraZoomDist with the zoom, shifted
    // along its forward axis by CameraXOffset (less when zoomed), raised by
    // CameraHeight and looking at their midpoint raised by CameraTargetHeight.
    void UpdateCamera();
    float zoom = 0.0f;                 // +0x88 0 wide .. 1 zoomed in
    int32_t framesBeforeTrack = 0;     // +0x8C frames counted until the track is looked up
    bool field_B1 = false;             // +0xB1 set by every UpdateAfterPrompt
    bool duelOver = false;             // +0xB0 NOTE: name inferred from its use here

    // 0x003DAED0: both fencers stand on `track` at their parameters, upright
    // (side axis level), facing each other along the spline.
    void PlaceFencersOnTrack();
    ape::world::ApeSplineInstance* track = nullptr;   // +0x50 the duel's spline
    float fencerParam = 0.0f;          // +0x68 normalised spline parameter of the fencer
    float opponentParam = 0.0f;        // +0x70 same for the opponent

    float opponentAttackTime = 0.0f;   // +0x7C opponent layer-0 time when its attack resolved
    int32_t opponentHits = 0;          // +0xA4 hits landed on the opponent
    bool flagAC = false;               // +0xAC NOTE: set together with +0xAD by one event
    bool flagAD = false;               // +0xAD
    bool flagAF = false;               // +0xAF
};

// Spacing of the System Cracker's units (SystemCrackerGame +0x140): positions
// recorded this frame go into one list while queries read the other (the
// lists swap between frames).
struct CrowdSeparation {
    static constexpr float kRadius = 5.0f;     // neighbours further away are ignored
    static constexpr float kStrength = 3.0f;   // push at zero distance

    // 0x003DC924: both lists empty, recording into the first.
    void Reset();
    // 0x003DC940: records a position for the next frame's queries.
    void Add(const ape::Vec3& position);
    // 0x003DC9F8: average push away from the recorded neighbours within
    // kRadius, falling off linearly with distance (zero without any).
    ape::Vec3 Separation(const ape::Vec3& position) const;

    // The lists swap roles and the new recording list starts empty.
    void Flip()
    {
        std::swap(current, previous);
        lists[current].clear();
    }
    // @func 0x0077CE0C CrowdSeparation::SetCentre
    void SetCentre(const ape::Vec3& position) { centre = {position.x, position.y, position.z, centre.pad}; }

    std::vector<ape::Vec3> lists[2];   // +0x00 / +0x14
    int current = 0;                   // +0x28 list being recorded
    int previous = 1;                  // +0x2C list queries read
    ape::Vec3 centre{};                // +0x30 player 0's figure (minigame +0x170)
};

// Minigame of vtable 0x00B20630 (constructor 0x003DCCB4, scripted UI
// "Scripts/UI/%s.xml"): the System Cracker hacking game. Its views are
// named "SystemCracker: TopLayer/BottomLayer/CompLayer" and its top layer
// uses the Mechanic.SystemCracker tunables (SystemCrackerViews.cpp).
class SystemCrackerGame : public Minigame, public GameEventListener {
public:
    // 0x003DCCB4: `desc` is the goal's data (its first word is kept); no
    // director script. Accepts sequencer control (flags1C bit 8), listens
    // to game event group 0x93BE1B3F and creates the layer views.
    SystemCrackerGame(SlyGame* game, const uint32_t* desc, void* owner);
    ~SystemCrackerGame() override;
    // 0x003DCB40: the three layer views. The top layer draws into a screen
    // sized texture (sharing the back buffer's depth) with the System
    // Cracker scene draw; the bottom and composite layers are views of
    // pass 2 drawing into the back buffer.
    void CreateLayerViews();

    // Slots 11 and 12: own copies of the base behaviour (true / nothing).
    bool Slot11() override;
    void PrepareRender() override;
    // Slot 16: true while the global value 0x010854AC is not above zero.
    // NOTE: the value's meaning is unknown.
    bool AllowsSpawning() override;
    // Slot 21 (0x003DF4D0), the game ends: the item collect HUD lifetime
    // comes back, the pause backdrop goes off at once, the round's score is
    // carried over, the fixed camera comes off the game camera when on top,
    // the level's light distances come back and the score HUD hides.
    void CleanUp() override;
    // Item collect HUD lifetime replaced during the game (0x01089D04; saved
    // by Reset).
    static float s_savedHudCollectLifetime;
    // Slot 20 (0x003DEE58), a new game: HUD lifetime saved and zeroed,
    // remembered figures forgotten, state 0, far light distances, player 0
    // becomes the ship (full health), the arcade table and carried score
    // are shown, the crowd lists are emptied and the "play" prompt shows.
    void Reset() override;

    // Slot 9 (0x003E1020), the game's states (layer 0):
    //  0 set-up: each player's figure is placed on its ground point (0.7 up,
    //    2 apart in z) with the SystemCracker gravity factor and filter
    //    layer 8, the score handed over, and fixed cameras (the camera
    //    definition named by descWord, CameraDist along its z axis, else
    //    CameraDist straight above) pushed on the game camera and on each
    //    split view camera; then 1.
    //  1 the figures' worlds get -Gravity and the figures stand still for
    //    0.5 s; then 4 (arcade level without flag bit 20) or 2.
    //  2 play: the figures update (playing), player 0's score goes to the
    //    HUD, the cameras follow (split screen or shared); when player 0's
    //    figure dies a new high score goes to 5, an arcade level to 6,
    //    otherwise 3 and the game state 5.
    //  4 the paused overlay: 0x80 resumes (2), 0x40 restarts the level's
    //    retry job or leaves to the exit level.
    //  5 high score entry, 6 leaves for the next job (once), 7 game over.
    // Late update: every spawner path notes whether a player figure is
    // within 30 units of it (and the closest spline parameter).
    bool OnMessage(const Message& message) override;
    // 0x003DF818: per-frame initials entry of a new high score (state 5
    // without field_8C), as AlterEgoGame::EnterInitials; the fourth
    // letter clears the figures' scores and the carried score and leaves
    // (state 6).
    void EnterInitials(float dt);
    // 0x003E02A0: while split, each playing figure's view camera eases
    // (a tenth of the gap a frame) to CameraDist * field_60 above it (or
    // back along the camera definition's z axis), and the figure aims in
    // that camera's frame.
    void UpdateSplitCameras();
    // 0x003E0720: one camera for every playing figure: zoom (field_5C,
    // 0.87..1.1) out while they spread over half the screen and in while
    // within 0.4; it frames their mean point (camera definition: eased 0.8
    // a frame, along its z axis; else a tenth of the gap, straight above)
    // and every figure aims in its frame.
    void UpdateSharedCamera();
    // Split screen (one view per playing pad, only with level flag bit 23 or
    // Mechanic.SystemCracker.SplitScreen) or the shared view; with
    // `moveCameras` the matching camera update runs too. `playing` counts
    // the local players with a character and a connected pad.
    void ChooseViews(uint32_t playing, bool moveCameras);
    // Fixed camera over `figure` (camera definition or straight above).
    camera::FixedCameraMode* MakeFigureCamera(entity::GameCamera* camera, entity::Entity* figure);

    camera::FixedCameraMode* viewCameras[4] = {};     // +0x40 one per split view
    camera::FixedCameraMode* mainCamera = nullptr;    // +0x50
    uint32_t descWord = 0;                            // +0x54 first word of the goal's data (camera definition name)
    const ape::world::ApeCameraDef* cameraDef = nullptr;     // +0x58
    float field_5C = 1.0f;
    float field_60 = 1.0f;
    uint32_t field_64 = 0;                            // +0x64 the round's score
    // +0x8D: the figures play (SystemCrackerShip state 3 updates only while set).
    bool playing = false;
    bool leaving = false;                             // +0x8E state 6 has started the next job
    agl::AglTexture* topLayerTexture = nullptr;       // +0x124
    agl::AglRenderTarget* topLayer = nullptr;         // +0x128
    agl::AglRenderTarget* bottomLayer = nullptr;      // +0x12C
    agl::AglRenderTarget* compLayer = nullptr;        // +0x130
    bool layerViewsCreated = false;                   // +0x134
    // +0x135: the level's bloom / desaturation / depth of field settings
    // are copied into the layer views at the next view set-up.
    bool levelEffectsPending = false;
    // 0x003DD2A0: per-frame set-up of the three layer views from `view`
    // (SystemCrackerViews.cpp).
    void SetupLayerViews(agl::AglRenderTarget* view);
    CrowdSeparation crowd;                            // +0x140

    // Health of the figures (SystemCrackerShip) that left the game alive, by
    // model: a figure of the same model spawned later takes it back.
    // 0x003DE47C: records `health` for `model` (replacing an older entry).
    void RememberFigure(uint32_t model, float health);
    // 0x003DE5F0: the recorded health of `model`, zero without an entry.
    // NOTE: the console also keeps the last answer in global 0x011DE488.
    float RememberedFigure(uint32_t model) const;
    // 0x003DDA78: every recorded figure is forgotten.
    void ForgetFigures();
    std::map<uint32_t, float> figureHealth;           // +0x94 (AVL tree with its walk stack up to +0xF8)

    // Game event listener slot 2 (0x003DE1C0, thunk 0x003DE454 at +0x38):
    // event 0xD77F98D6 with argument 0x14FBC ends a round. Outside a level
    // with level-params flag bit 21 the game goes to state 7. In a level
    // whose +0x15C8 word is clear, a new high score (EnterHighScore)
    // resets the round fields and goes to state 5; otherwise the remembered
    // figures are forgotten and the game goes to state 6.
    void OnGameMessage(const entity::EntityMessage& msg) override;
    // 0x003DDBB8: in an arcade level (level flag bit 21) checks `field_64`
    // (the round's score) against the level's arcade high score table
    // (LevelParams +0x15CC). A new high score is inserted at its rank (the
    // lower entries move down, the HUD element 0x2508CAD1 showing them),
    // reported to the job manager, given blank initials and highlighted.
    // Always resets field_90 (0.6) and field_110. Answers whether the score
    // made the table.
    bool EnterHighScore();
    // Sends the camera back (0x003F2990) to the nearest checkpoint that
    // lies behind its current progress and more than 10 units away (the
    // first checkpoint without one): rewinding stops at 80% of the way
    // from the section start to it.
    void RewindToCheckpoint();
    int32_t highScoreRank = 0;     // +0x68
    char initials[5] = {};         // +0x70 four letters being entered and a NUL
    bool newHighScore = false;     // +0x76
    // Closes the paused overlay (0x003DEBF8): HUD element 0x2508CAD1 off,
    // the hidden HUD items back on, blur and desaturation ramp out over the
    // pause outro time (same as AlterEgoGame::CloseOverlay).
    void CloseOverlay();
    // Opens the paused overlay (0x003DE790): blur and desaturation ramp in
    // over the pause outro time, HUD element 0x2508CAD1 comes up and the
    // visible elements 0xC0E4A7C9, 0xA9A7866C and meter B are hidden (kept
    // in overlayItems).
    void OpenOverlay();
    bool overlayShown = false;     // +0x75
    ape::ApeTArray<hud::HudObject*> overlayItems;  // +0x78 HUD elements hidden while the overlay is up
    uint8_t backdropSlot = 0;      // +0xFC desaturation fade of the overlay backdrop
    float rankFieldScale[3] = {};  // +0x100 HUD scale of the new entry's score field
    ape::Vec3 stickDir{};          // +0x110 stick direction of the initials entry
    float letterRepeat = 0.0f;     // +0x120 stick repeat delay of the initials entry
    uint32_t initialsCursor = 0;   // +0x6C
    bool field_8C = false;         // +0x8C
    float blinkTime = 0.0f;        // +0x90 0.6 s blink cycle of the initials cursor
};

// Scene draw of the System Cracker's top layer view (0x003E3428).
void DrawSystemCrackerTopLayer();
// Scene draws of the bottom layer (the game's main scene draw, 0x0048C874)
// and of the composite layer (depth and colour cleared first, 0x003E4310).
void DrawSystemCrackerBottomLayer();
void DrawSystemCrackerCompLayer();
// End of the main thread's frame: hands the frame's layer views to the
// render thread (0x003DDA50).
void SystemCrackerEndFrame();
// Render thread: the views of the frame, layered or the plain scene view
// of `view` (0x003DD974).
void SystemCrackerRenderViews(agl::AglRenderTarget* view);

// The Spark Runner hacking game (vtable 0x00B206A8, 0x980 bytes): the level
// game mode 2. The player tilts the board (the left stick, or the motion
// sensor of a pad that has one) to roll the spark ball (the player's
// character, "SparkRunner_Ball", a RigidProp) around the maze; close to the
// start of a rail spline the ball snaps on and rides it, and from a rail it
// can jump to a rail in one of the four stick directions. A 64-point trail
// follows the ball and is drawn as a camera-facing ribbon; a top-down camera
// follows it, leading along its averaged velocity. Arcade levels keep a high
// score table (see AlterEgoGame for the shared pause overlay and initials
// entry). States (layer 0) are SparkRunnerState in SparkRunnerGame.cpp.
class SparkRunnerGame : public Minigame {
public:
    // 0x00787E74: the mode of `game`, created by `owner` (null for a level).
    SparkRunnerGame(SlyGame* game, void* owner);
    ~SparkRunnerGame() override;
    // Slot 9 (0x003E7D78): enter starts the jump marker scripts and takes
    // the ball's sounds, exit lets them go, update runs the game; every
    // message ends with the camera update.
    bool OnMessage(const Message& message) override;
    // Slot 12 (0x003E43B0): draws the trail.
    void PrepareRender() override;
    // Slot 20 (0x003E6058): starts the game over. Slot 21 (0x003E6698): shuts
    // it down.
    void Reset() override;
    void CleanUp() override;
    // Slot 11: own copy of the base behaviour (true).
    bool Slot11() override;
    // Slot 17: no pause once the round is over.
    bool AllowsPause(bool forPrompt) override;

    // One point of the trail (0x20 bytes): its strength (0 or less: unused)
    // and position.
    struct TrailPoint {
        float strength = 0.0f;
        uint32_t field_04[3] = {};
        ape::Vec3 position{};
    };
    static constexpr int kTrailPoints = 64;
    // Markers shown towards the rails the ball can jump to (one per stick
    // direction).
    static constexpr int kJumpMarkers = 4;

    // -- the update (SparkRunnerGame.cpp) ----------------------------------------
    // The update message (the part of 0x003E7D78 for message 2).
    void Update(entity::RigidProp* ball, float dt);
    // State bodies of the update.
    void UpdateSetup(entity::RigidProp* ball);
    void UpdateStart(entity::RigidProp* ball);
    void UpdateRolling(entity::RigidProp* ball, float dt);
    void UpdateToRail(entity::RigidProp* ball, float dt, int state);
    void UpdateOnRail(entity::RigidProp* ball, float dt);
    void UpdateFallen(entity::RigidProp* ball, float dt);
    bool UpdatePaused(entity::RigidProp* ball);
    void UpdateHighScore(entity::RigidProp* ball, float dt);
    void UpdateLeave(entity::RigidProp* ball);
    void UpdateCountdown(entity::RigidProp* ball);
    // The round has been won (tracked goal 0x14FBC): zooms out over the
    // exit and hands out the time bonus.
    void UpdateRoundWon(entity::RigidProp* ball, float dt);
    // The round is over for `ball` (fell, time out): new high score entry,
    // leaving (arcade) or the lost state.
    void EndRound(entity::RigidProp* ball);
    // Holds the ball still where it is kept between rounds (holdPosition).
    void HoldBall(entity::RigidProp* ball);
    // The input arrow and the camera, run after every message.
    void UpdateCamera(const ape::Vec3& ballVelocity);
    // Jump markers: every marker hidden (state 0x21D542) and forgotten.
    void HideJumpMarkers();

    // Gravity of the board from the pad's motion sensor (0x003E7550):
    // the average tilt over the last quarter second (straight down without
    // a motion pad), scaled to twice Mechanic.SparkRunner.Gravity. The
    // ball's spin quaternion follows the tilt.
    static ape::Vec3 TiltGravity();
    // Stick flicks of player 0 (0x003E73A8): the buttons pressed this frame
    // plus bit 1/2 for a flick up/down and 4/8 for a flick left/right. A
    // flick needs the stick back inside Mechanic.SparkRunner.AnalogStickDeadZone
    // before it counts again.
    uint32_t ReadFlicks();
    // The rail closest to `point` within `radius` of its bounds (0x003E7030):
    // visible splines of kinds 2-15 (and a visible parent) other than the
    // rail being ridden, that leave at least MinJumpSplineTime of riding
    // from the closest point. Parameter and distance of that point go to
    // `outParam` / `outDistance` (0 / FLT_MAX without a rail).
    ape::world::ApeSplineInstance* FindRail(const ape::Vec3& point, float radius, float* outParam,
                                            float* outDistance) const;
    // Points the object variable `objectVar` of `script` along `dir`
    // (0x003E6A60): its local rotation becomes the 90 degree x-turned frame
    // with z along dir; with `scaleVar`, a float variable, it is scaled by
    // that value times the length of dir.
    static void AimScriptObject(ape::ApeAnimScriptInstance* script, uint32_t objectVar, const ape::Vec3& dir,
                                uint32_t scaleVar);

    // -- pause overlay and high scores (as AlterEgoGame) ---------------------------
    // 0x003E5970 / 0x003E5DF8.
    void OpenOverlay();
    void CloseOverlay();
    // 0x003E4884: true for a new high score (initials entry starts).
    bool EnterHighScore();
    // 0x003E4EB0: initials entry; the fourth letter ends in the leave state.
    void EnterInitials(float dt);

    ape::world::ApeSplineInstance* rail = nullptr;   // +0x38 rail being ridden or jumped to
    float railParam = 0.0f;                    // +0x3C
    camera::FixedCameraMode* cameraMode = nullptr;   // +0x40 top-down camera
    agl::AglMaterial* trailMaterial = nullptr; // +0x48 sprite material of texture 0x70E5F9DF (made on first draw)
    TrailPoint trail[kTrailPoints];            // +0x50
    uint32_t trailHead = 0;                    // +0x850 the newest point
    float trailPointAge = 0.0f;                // PC: seconds since the newest point was added
    uint8_t field_854[2] = {1, 1};             // +0x854 NOTE: set again by slot 21, never read here
    // The ball definition's sounds (RigidPropDef field_EC[0], [3], [2], [4]):
    // rolling, riding a rail, jumping, start.
    audio::SoundName* rollSound = nullptr;     // +0x858
    audio::SoundName* railSound = nullptr;     // +0x85C
    audio::SoundName* jumpSound = nullptr;     // +0x860
    audio::SoundName* startSound = nullptr;    // +0x864
    uint32_t rollVoice = 0;                    // +0x868
    uint32_t railVoice = 0;                    // +0x86C
    ape::Vec3 cameraPosition{};                // +0x870
    ape::Vec3* velocitySamples = nullptr;      // +0x880 ring of ball velocities for the camera lead
    int32_t velocitySample = 0;                // +0x884 next slot
    int32_t velocitySampleCount = 1;           // +0x888
    ape::Vec3 inputDirection{};                // +0x890 gravity of the board in the plane
    uint8_t flickArmedX = 1;                   // +0x8A0
    uint8_t flickArmedY = 1;                   // +0x8A1
    ape::world::ApeSplineInstance* jumpTargets[kJumpMarkers] = {};   // +0x8A4 rail shown by each marker
    ape::ApeAnimScriptInstance* jumpMarkers[kJumpMarkers] = {};      // +0x8B4 marker scripts on the ball
    ape::Vec3 ballPosition{};                  // +0x8D0 newest trail point (camera focus)
    ape::Vec3 holdPosition{};                  // +0x8E0 where the ball is held between rounds
    float zoom = 1.0f;                         // +0x8F0 camera height scale (eases to zoomTarget at the end)
    float zoomTarget = 0.6f;                   // +0x8F4
    float zoomTime = 1.0f;                     // +0x8F8
    float zoomTimer = 0.0f;                    // +0x8FC
    hud::HudObject* startText = nullptr;       // +0x900 the start banner (type 0x4000 element 0xF6B16611)
    uint32_t score = 0;                        // +0x904
    int32_t highScoreRank = 0;                 // +0x908
    uint32_t initialsCursor = 0;               // +0x90C
    char initials[5] = {};                     // +0x910 four letters being entered and a NUL
    bool overlayShown = false;                 // +0x915
    bool newHighScore = false;                 // +0x916
    bool roundWon = false;                     // +0x917 the round was won: no pause any more
    uint8_t field_918 = 0;                     // +0x918 NOTE: 1 while playing, reader not identified
    float blinkTime = 0.0f;                    // +0x91C
    bool leaving = false;                      // +0x920
    ape::ApeTArray<hud::HudObject*> overlayItems;   // +0x924 HUD elements hidden while the overlay is up
    float timeLeft = 0.0f;                     // +0x93C the countdown goal's time, turned into bonus points
    uint8_t backdropSlot = 0;                  // +0x940
    uint8_t bonusCount = 0;                    // +0x941 highest ball pick-up count seen (field_1C4)
    float rankFieldScale[3] = {};              // +0x950
    ape::Vec3 stickDir{};                      // +0x960
    float letterRepeat = 0.0f;                 // +0x970

    // Item collect HUD lifetime replaced while the game runs (0x01089D38).
    static float s_savedHudCollectLifetime;
};

// Current rail speed of the Spark Runner (0x0108562C): Mechanic.SparkRunner.RailVel
// at the start of a round; scripts may change it.
extern float g_sparkRunnerRailSpeed;

// One enemy of a hacking shooter formation. NOTE: only the fields read by
// the ported code are named.
struct HackShooterEnemy {
    // Points around the target marker's ring.
    static constexpr int kRingPoints = 25;
    // `flags` bit: the enemy is shot down (no marker; it comes back once
    // its health regrows to 1.5 while a neighbour still stands).
    static constexpr uint32_t kFlag_Destroyed = 0x40000000u;

    // Works out the marker ring (0x003EC3A0): at each ring point the
    // neighbours in that direction (the two of its octant, weighted by
    // how close the point's angle is to each) pull the shape outwards;
    // the result scales with the health left, plus field_E0 and a slow
    // wobble, is clamped and then smoothed with the points on either side.
    // Nothing for a destroyed enemy.
    void UpdateRing();

    entity::Entity* entity = nullptr;  // +0x00
    float ringTargets[kRingPoints] = {};  // +0x04 unsmoothed ring radii
    float ringRadii[kRingPoints] = {}; // +0x68 radius of the marker at each ring point
    float ringBase = 1.0f;             // +0xCC ring weight before the neighbours
    float startHealth = 0.0f;          // +0xD0 the entity's health when the formation was built
    float phase = 0.0f;                // +0xD4 random in [0, 3)
    float field_D8 = 0.0f;             // +0xD8 random in [0, 1)
    uint8_t field_DC[0xE0 - 0xDC] = {};
    float field_E0 = 0.0f;             // +0xE0 grows when a neighbour is hit (0.1) or removed (0.5)
    float highlight = 0.0f;            // +0xE4 > 0: the marker's edge is drawn white (0.1 when hit)
    // Neighbours in the formation's grid (null at an edge): +0xE8 up (+y),
    // +0xEC down, +0xF0 left (-x), +0xF4 right, then the diagonals
    // +0xF8 up-left, +0xFC up-right, +0x100 down-left, +0x104 down-right.
    HackShooterEnemy* up = nullptr;
    HackShooterEnemy* down = nullptr;
    HackShooterEnemy* left = nullptr;
    HackShooterEnemy* right = nullptr;
    HackShooterEnemy* upLeft = nullptr;
    HackShooterEnemy* upRight = nullptr;
    HackShooterEnemy* downLeft = nullptr;
    HackShooterEnemy* downRight = nullptr;
    uint8_t field_108[4] = {};
    uint32_t flags = 0;                // +0x10C
    uint32_t field_110 = 0;            // +0x110
    uint8_t field_114[0x11C - 0x114] = {};
};

// The enemies of one formation in a wave description: entity names.
struct HackShooterFormationDesc {
    const uint32_t* names = nullptr;   // +0x00
    int32_t count = 0;                 // +0x04
};

struct HackShooterWave;

// A formation of enemies inside a wave (wave +0xA4 entries, 0x60 bytes).
struct HackShooterFormation {
    // Draws the target marker of every enemy (0x003EE1F0): the enemies are
    // sorted by their distance in front of the camera and drawn nearest
    // first, the nearest raised 2 units above its enemy, the raise
    // shrinking towards the farthest. Nothing while `hidden`.
    void DrawMarkers() const;
    // Collects the named entities into enemy records (0x003EBE68): each
    // entity is shown (its object hidden until the wave starts) and handed
    // the wave, and the enemies are linked to the neighbours that sit
    // one grid step (between 1.05 and 2.1 times the object's bounding
    // radius) away along x or y, then diagonally through those links.
    void Build(const HackShooterFormationDesc& desc, HackShooterWave* wave);
    // Recomputes the box around the enemies (0x003EE560): x and y
    // reach 3 units past the outermost enemies; z is the first enemy's.
    void UpdateBounds();
    // True when no enemy is near the screen (0x003EDB08): every enemy's
    // screen position is outside [-0.5, 1.5] on x or y.
    bool AllOffScreen() const;
    // `hidden` from the box (0x003ECBB0): set when the projected box lies
    // entirely left, right, above or below the screen.
    void UpdateHidden();
    // Marks `enemy` and every enemy linked to it hit (highlight 0.1), the
    // destroyed ones excepted (0x003EC950).
    void HighlightConnected(HackShooterEnemy* enemy);
    // An enemy was hit (0x003ECA98): its connected group lights up and
    // its neighbours' field_E0 grows by 0.1 (the upper one only while it
    // is not destroyed).
    void OnEnemyHit(HackShooterEnemy* enemy);
    // Drops the enemy of `entity` (0x003ED8D0): the entity forgets the
    // wave, the neighbours forget the enemy (and their field_E0 grows by
    // 0.5) and the record leaves the list. NOTE: the record is not freed.
    void RemoveEnemy(entity::Entity* entity);
    // Per frame (0x003ECD50), unless the formation is off screen: each
    // enemy's hit highlight fades, the nearest standing enemy to each ship
    // may become its target (always when it has none, else with a 30%
    // chance when closer), a health loss counts as a hit, health regrows
    // slowly (0.0005 a frame, 0.005 while destroyed), an enemy at 1 health
    // or less is destroyed and one regrown to 1.5 comes back while a
    // neighbour stands; standing enemies update their ring and share
    // their field_E0 with their standing neighbours.
    void Update(float dt);

    ape::ApeTArray<HackShooterEnemy*> enemies;  // +0x00
    uint32_t field_14 = 0;                      // +0x14
    uint32_t color[3] = {};                     // +0x18 random 0..255 each
    ape::Vec3 boundsMin{};                      // +0x30
    ape::Vec3 boundsMax{};                      // +0x40
    uint32_t field_50 = 0;                      // +0x50
    uint8_t field_54 = 0;                       // +0x54
    bool hidden = false;                        // +0x55
};

// A timed spawn entry of a wave description (0x5C bytes). NOTE: the same
// record doubles as the spline follower settings of the spawned entity
// (components::SplineFollowerSettings has the same size and is filled
// from it); the spawn fields sit in its padding.
struct HackShooterEventDesc {
    // Reads a spawn entry element (0x003F0530): point, entity and kind, the
    // spline follower settings for the kinds 0xD3002C3D and 0x922D3BD1
    // (0x922D3BD1 also names a spline), and for every kind the time and the
    // chance (a percentage in the file).
    void Parse(ape::xml::XmlElement* element);

    uint32_t point = 0;                // +0x00 attribute 0x048C5D70: level point the entity spawns at
    uint32_t entity = 0;               // +0x04 attribute 0x7A30D7E3: entity definition / placement spawned
    // +0x08 attribute 0x87E5B3B6: the spawn's kind (0xD3002C3D / 0x922D3BD1
    // follow a spline, 0x9260C26E plain). NOTE: the name is historical.
    uint32_t defName = 0;
    float time = 0.0f;                 // +0x0C when the first spawn happens
    float chance = 1.0f;               // +0x10 probability that the entry is used at all
    // The spline follower part (see components::SplineFollowerSettings).
    uint32_t spline = 0;               // +0x14 attribute 0x922D3BD1 (kind 0x922D3BD1 only)
    bool followFlag31 = false;         // +0x18 attribute 0x1F0FC3CA
    bool relativeMotion = false;       // +0x19 attribute "relativeMotion"
    bool followFlag27 = false;         // +0x1A attribute 0x19BBB415
    bool screenAnchored = false;       // +0x1B attribute 0xF520E524
    bool followFlag23 = false;         // +0x1C attribute 0x152D006A
    bool chained = false;              // +0x1D attribute 0x6C345908: repeats wait for the previous spawn instead of a fixed time
    bool playScriptA4 = false;         // +0x1E set when scriptA4 is given
    bool playScriptA0 = false;         // +0x1F set when scriptA0 is given
    int32_t count = 1;                 // +0x20 attribute 0xBA0E969C: number of spawns
    float interval = 0.0f;             // +0x24 attribute 0x6C95A6E8: time between the spawns
    float speedMin = 0.0f;             // +0x28 attribute 0xAF9EDCAB
    float speedMax = 0.0f;             // +0x2C attribute 0xAF9EDBBD
    float spinRateMin = 0.0f;          // +0x30 attribute 0xF72711F4
    float spinRateMax = 0.0f;          // +0x34 attribute 0xF7271106
    float value64Min = 0.0f;           // +0x38 attribute 0x313AA4BF
    float value64Max = 0.0f;           // +0x3C attribute 0x313AA3D1
    float chaseRange = 0.0f;           // +0x40 attribute 0xBD63705C
    float chaseSpeed = 0.0f;           // +0x44 attribute 0x8732C520
    uint32_t splineOnAlignX = 0;       // +0x48 attribute "PassSpline"
    uint32_t splineOnAlignY = 0;       // +0x4C attribute "ForwardSpline"
    uint32_t startInstance = 0;        // +0x50 attribute 0x048C5D70 (the point's attribute again)
    uint32_t scriptA4 = 0;             // +0x54 attribute "AttackScript"
    uint32_t scriptA0 = 0;             // +0x58 attribute 0x8D14DBDF
};

// One scheduled spawn of a wave (wave +0x70 entries, 0x50 bytes).
struct HackShooterSpawnEvent {
    entity::Entity** notify = nullptr; // +0x00 told the spawned entity
    entity::EntityComponent* follower = nullptr;  // +0x04 spline follower given to it
    entity::Entity* spawned = nullptr; // +0x08 the entity it spawned
    const HackShooterEventDesc* desc = nullptr;  // +0x0C
    bool live = false;                 // +0x10 its entity is out
    float time = 0.0f;                 // +0x14 when it happens (-100 for a chained repeat)
    float delay = 0.0f;                // +0x18 chained: wait after the previous spawn
    HackShooterSpawnEvent* next = nullptr;       // +0x1C chained: the spawn that follows this one
    bool despawnOffScreen = false;     // +0x20
    uint8_t field_21[0x50 - 0x21] = {};

    // The spawned entity is gone from view (0x003EBD30): live and
    // despawning off screen with the entity off screen (5% margin), or its
    // screen position outside [-1, 2].
    bool IsFarOffScreen() const;
    // Takes on the entity spawned for this entry (0x003EBB20): it joins
    // the shooter's collision group (its weapon's shots ignore the group)
    // and, for the definitions 0xD3002C3D and 0x922D3BD1, follows a spline
    // set up from the entry; `notify` gets the entity.
    void Attach(entity::Entity* entity);
};

// A group record of a wave (wave +0x90 entries, 0x40 bytes). NOTE: the
// wave update (0x003EF2B8) walks them without using them.
struct HackShooterGroup {
    uint8_t field_00[0x20] = {};
    ape::ApeTArray<void*> members;     // +0x20
};

// Description of a wave handed to AlterEgoGame::AddWave. NOTE: only the
// fields read by the port are named.
struct HackShooterWaveDesc {
    uint8_t field_00[8] = {};
    float splineParam = 0.0f;          // +0x08 where on the camera spline the wave waits
    int32_t eventCount = 0;            // +0x0C
    int32_t groupCount = 0;            // +0x10
    int32_t formationCount = 0;        // +0x14
    bool setsSpeed = false;            // +0x18
    float speed = 1.0f;                // +0x1C new minigame field_9C when setsSpeed
    uint32_t field_20 = 0;
    const HackShooterEventDesc* events = nullptr;          // +0x24
    const HackShooterFormationDesc* formations = nullptr;  // +0x28
    bool used = false;                 // +0x2C set once the wave is added
};

// One wave of the hacking shooter (field_70 entries; vtable 0x00B20710, 0xC0
// bytes). Its entities take it as their spawner (Entity::field_DC), which is
// how it hears that they went away.
struct HackShooterWave : Spawner {
    // 0x003EE694 / 0x003EE91C (deleting): the spawn entries, groups and
    // formations are freed; every spawned entity and enemy forgets the
    // wave and stops updating (kEnt2_NoUpdate).
    ~HackShooterWave() override;
    // Spawner slot 2: messages do not stop a wave.
    // @func 0x003EFE34 HackShooterWave::OnGameMessage
    void OnGameMessage(const entity::EntityMessage&) override {}
    // Spawner slot 6 (Activate): always succeeds, nothing to start.
    // @func 0x0077EDCC HackShooterWave::Activate
    bool Activate() override { return true; }
    // Spawner slot 7 (Deactivate): nothing to stop.
    // @func 0x0077EDD4 HackShooterWave::Deactivate
    void Deactivate(bool immediate) override { (void)immediate; }
    // Builds the wave from its description (0x003EE968): the spawn
    // schedule (entries kept with their chance, repeats either at fixed
    // times or chained one after another), the groups and the
    // formations; each formation is then split into its connected parts
    // (enemies linked through the grid neighbours), each part getting a
    // random colour, and the formations' boxes are computed.
    void Setup(const HackShooterWaveDesc& desc);
    // True when the wave is done with (0x003EFC28): active, its point
    // and every live spawn far off screen (outside [-0.5, 1.5]), its
    // groups empty and all its formations off screen.
    bool IsFinished() const;
    // Spawner slots 8 and 9 (0x003EFE40 / 0x003EFFA0, identical): `entity`
    // went away. A spawn entry of it is dropped (its chained follower now
    // waits from the current time), otherwise every formation drops it.
    void OnSpawnedRemoved(WorldObject* object) override;
    void NotifyOwner(WorldObject* object) override { OnSpawnedRemoved(object); }
    // Per frame (0x003EF2B8): spawns the entries whose time falls in this
    // frame (an entity of the entry's definition at its level point, or
    // through the level placement of that name); live spawns that came on
    // screen may despawn off screen, become a ship's target (the first, or
    // a closer one with a 30% chance) and are dropped once far off screen
    // (a chained follower is then scheduled); then the formations update
    // and the wave's clock advances. Nothing spawns or moves while dt is 0.
    void Update(float dt);

    ape::Vec3 position{};                         // +0x60 point of the camera spline at the wave
    ape::ApeTArray<HackShooterSpawnEvent*> events;   // +0x70
    const HackShooterWaveDesc* desc = nullptr;    // +0x8C
    ape::ApeTArray<HackShooterGroup*> groups;     // +0x90
    ape::ApeTArray<HackShooterFormation*> formations;   // +0xA4
    float time = 0.0f;                            // +0xB8 time since the wave started
    bool active = false;                          // +0xBC
};


// A checkpoint of the shooter's camera spline (pooled 0x14-byte node). It
// records the window of camera progress during which its level point was
// on screen: the camera restarts from there (RewindToCheckpoint).
struct HackShooterCheckpoint {
    // Tracks the point at camera progress `now` (0x003F0118): while it has
    // not left the screen yet, every call with the point inside the screen
    // widens the window and answers true; once it has been seen and goes
    // off screen the window is frozen. Afterwards the answer is whether
    // `now` falls inside the window.
    bool UpdateWindow(float now);

    ape::world::ApeObj* point = nullptr;   // +0x00 level point of the checkpoint
    float start = -1.0f;               // +0x04 progress when the point came on screen
    float field_08 = 0.0f;             // +0x08
    float progress = 0.0f;             // +0x0C progress when it was last on screen
    bool frozen = false;               // +0x10 the point has left the screen
};

// The Alter Ego hacking game: the level mode 4 minigame (vtable 0x00B20748,
// constructor 0x003F02B8). Each player flies a CompoundEntity ship (the
// globals 0x00F65820 / 0x00F65824) through waves along a camera spline.
class AlterEgoGame : public Minigame {
public:
    // The description copied from the level parameters (+0x3C, 0x34 bytes).
    // NOTE: 0x34 bytes on the console; the two lists are pointers here.
    struct Config {
        uint32_t field_00;
        uint32_t cameraTarget;     // +0x04 (+0x40) camera definition whose view the camera starts with
        uint32_t cameraSpline;     // +0x08 (+0x44) name of the spline the camera follows
        // The config is handed to the ships as their tuning record
        // (entity::CompoundEntity::Tuning), which has these at the same places.
        float cameraSpeedLeft;     // +0x0C (+0x48)
        float cameraSpeedRight;    // +0x10 (+0x4C)
        float screenMin;           // +0x14 (+0x50)
        float screenMax;           // +0x18 (+0x54)
        float shipSpeedScale;      // +0x1C (+0x58)
        float damping;             // +0x20 (+0x5C)
        uint32_t waveCount;        // +0x24 (+0x60)
        HackShooterWaveDesc* waves;   // +0x28 (+0x64)
        uint32_t nodeCount;        // +0x2C (+0x68) checkpoints in `nodes`
        const uint32_t* nodeNames; // +0x30 (+0x6C) level points of the checkpoints
    };

    AlterEgoGame(SlyGame* game, const Config* config, void* owner);
    ~AlterEgoGame() override;
    // States of layer 0. NOTE: names from what each state does.
    enum State : uint8_t {
        kState_Intro = 0,       // carried part levels and score handed to the ships
        kState_Ready = 1,       // short wait, then play (or straight to a result)
        kState_Play = 2,
        kState_Lost = 3,        // the ships are destroyed outside the arcade
        kState_RetryPrompt = 5, // arcade: confirm restarts, back leaves the level
        kState_Initials = 6,    // a new high score: initials entry
        kState_Exit = 7,        // the minigame hands back to the job flow
        kState_Restart = 8,     // the outro cutscene, then play starts over
    };
    // Slot 9 (0x003F4198): every message first checks for the end of the
    // game (the tracked goal 0x17538BF3 or a ship whose minigame is over:
    // the camera turns to the ship); update messages then run the state.
    bool OnMessage(const Message& message) override;
    // Slot 11: own copy of the base behaviour (true).
    bool Slot11() override;
    // Slot 17: no pause while a ship is in state 3 or 5.
    bool AllowsPause(bool forPrompt) override;
    // Slot 18: stores field_105 in the profile's byte +0x158.
    void StoreProgress() override;
    // Slot 20 (0x003F2BA0): the minigame starts: the item collect HUD
    // lifetime is saved and zeroed, the ring tables are filled, the overlay
    // closes, every local player becomes an "AlterEgo_Bentley" ship facing
    // along x (the second at the first one's position), the formation
    // entities are hidden, the shooter camera mode goes on (along the
    // config's spline, starting with its camera definition's view), the
    // checkpoints and the two marker materials are made, and the score is
    // reset (or carried over between levels) with the arcade table shown.
    void Reset() override;
    // Slot 21: the minigame ends: pause backdrop off, waves deleted, camera
    // mode, sprite materials and node pool released, the ships' part levels
    // kept for the next level.
    void CleanUp() override;

    // Slot 12: draws the target markers of the active waves.
    void PrepareRender() override;
    // Adds a wave built from `desc` at its point of the camera spline
    // (0x003F3F50).
    void AddWave(HackShooterWaveDesc& desc);
    // Closes the paused overlay (0x003F2718): HUD element off, overlay items
    // closed, blur and desaturation ramp out over the pause outro time.
    void CloseOverlay();
    // Opens the paused overlay (0x003F22F8): the carried part levels are
    // forgotten, blur and desaturation ramp in over the pause outro time,
    // the overlay HUD element comes up and the visible shooter HUD and
    // meter B are hidden (kept in overlayItems). Element 0xC0E4A7C9 is
    // hidden every time.
    void OpenOverlay();
    // Arcade levels: puts the score into the level's high score table
    // (0x003F123C), moving the beaten rows down on the HUD board, and
    // starts the initials entry; true for a new high score.
    bool EnterHighScore();
    // Per-frame initials entry of a new high score: up/down (or the stick,
    // with a 0.4 s repeat) cycles the letter under the cursor through A..Z
    // and space, confirm moves on, back steps back; the cursor letter blinks
    // and the row's score pulses. The fourth letter ends the minigame
    // (state 7) with the ships' scores cleared (0x003F1868).
    void EnterInitials(float dt);
    // Sends the camera back (0x003F2990) to the nearest checkpoint that
    // lies behind its current progress and more than 10 units away (the
    // first checkpoint without one): rewinding stops at 80% of the way
    // from the section start to it.
    void RewindToCheckpoint();
    // Position of an object, the origin without one (0x003F0264).
    static ape::Vec3 ObjectPosition(const ape::world::ApeObj* object);
    // The shared id (0x003F11F0): a new collision group of the game physics
    // world taken on first use.
    static uint32_t SharedId();

    // The game is lost: the first ship has no health left. NOTE: the
    // console also tests the second ship but compares the first ship's
    // health again, so only the first counts (0x003F4118).
    static bool ShipsDestroyed();
    // The enemy each ship aims at and its distance (0x00F65828 / 0x00F6582C,
    // 0x00F65830 / 0x00F65834).
    static entity::Entity* s_targets[2];
    static float s_targetDistances[2];
    // The two ships (0x00F65820 / 0x00F65824).
    static entity::CompoundEntity* s_ships[2];
    // An id taken lazily from a counter of the app's world (0x00F6581C,
    // 0x003F11F0); forgotten when the minigame ends.
    static uint32_t s_sharedId;
    // Sprite materials made by the start (0x00F6583C / 0x00F65840).
    static agl::AglMaterial* s_materials[2];
    // Part level of each ship carried over between levels (0x01085D50).
    static uint32_t s_savedPartLevels[2];
    // The score kept across the minigame (0x010BB84C).
    static uint32_t s_savedA4;
    // Sine and cosine of the marker ring angles, i * 2pi / 25, the first
    // angle repeated at the end (0x01089D40 / 0x01089DA8, filled by the start).
    static float s_ringSin[HackShooterEnemy::kRingPoints + 1];
    static float s_ringCos[HackShooterEnemy::kRingPoints + 1];
    // Item collect HUD lifetime replaced during the minigame (0x01089E10).
    static float s_savedHudCollectLifetime;
    // Level the carried score was last taken into (0x00F65838).
    static uint32_t s_scoreLevel;

    camera::CameraMode* cameraMode = nullptr;  // +0x38 shooter camera mode
    Config config{};                   // +0x3C
    ape::ApeTArray<HackShooterWave*> waves;    // +0x70
    ape::ApeTArray<HackShooterCheckpoint*> nodes;   // +0x84 pooled checkpoints (BucketAlloc 0x14)
    float field_98 = 0.0f;             // +0x98 -1 from the start
    float field_9C = 1.0f;             // +0x9C
    float field_A0 = 1.0f;             // +0xA0
    uint32_t score = 0;                // +0xA4
    int32_t highScoreRank = 0;         // +0xA8 row of the arcade table the score went to
    uint32_t initialsCursor = 0;       // +0xAC
    char initials[5] = {};             // +0xB0 four letters being entered and a NUL
    bool overlayShown = false;         // +0xB5 the paused overlay is up
    // @func 0x0074DAA8 AlterEgoGame::IsOverlayShown
    bool IsOverlayShown() const { return overlayShown; }
    bool newHighScore = false;         // +0xB6
    uint8_t endHandled = 0;            // +0xB7 the end-of-game goal was handled (slot 9)
    uint8_t inPlay = 0;                // +0xB8 1 from the start, cleared when play stops
    float blinkTime = 0.0f;            // +0xBC 0.6 s blink cycle of the initials cursor
    float rankFieldScale[3] = {};      // +0xC0 HUD scale of the new entry's score field
    ape::Vec3 stickDir{};              // +0xD0 stick direction of the initials entry
    float letterRepeat = 0.0f;         // +0xE0 stick repeat delay of the initials entry
    uint8_t exitHandedOver = 0;        // +0xE4 the exit state handed over to the job flow
    ape::ApeTArray<hud::HudObject*> overlayItems;  // +0xE8 HUD elements hidden while the overlay is up
    uint16_t field_F0 = 0;             // +0xF0
    uint32_t field_FC = 0;             // +0xFC
    HackShooterCheckpoint* checkpoint = nullptr;  // +0x100 where the camera restarts
    // The level point of the restart checkpoint (null without one).
    // @func 0x0074D898 AlterEgoGame::CheckpointPoint
    ape::world::ApeObj* CheckpointPoint() const { return checkpoint ? checkpoint->point : nullptr; }
    uint8_t backdropSlot = 0;          // +0x104 desaturation slot of the pause backdrop
    uint8_t field_106 = 0;             // +0x106
};

class PenguinMinigame;

// The penguin montage (vtable 0x00B20C30, constructor 0x0041F1FC): runs
// rounds of the penguin games one after another.
class PenguinMontageMinigame : public Minigame {
public:
    // The montage's description: the goal's data from +0xA14 on (see
    // goals::GoalPenguinMontageGame): the director script name, then six
    // round descriptions and their count. NOTE: only the script name is
    // read through this record; the rounds are read through the owner goal.
    struct Desc {
        uint32_t scriptName;
    };
    PenguinMontageMinigame(SlyGame* game, const Desc* desc, uint32_t scriptLibrary, void* owner);
    ~PenguinMontageMinigame() override;
    // Slot 9 (0x00420148): runs the games of the first round one after
    // another (see the function).
    bool OnMessage(const Message& message) override;
    // Slot 12 does nothing for this game; slot 15 is the base behaviour.
    void PrepareRender() override;
    void SetHudHidden(bool hidden) override;
    // Slot 20 (0x0041F2C4): takes the player over and builds every round's
    // games in a shuffled order.
    void Reset() override;
    // Slot 21 (0x0041FB9C): gives the player back, ends and deletes every
    // round's games and brings the second health meter back.
    void CleanUp() override;
    // 0x004200E8: queues the cutscene script `script`.
    void PlayCutscene(uint32_t script);

    // A cutscene played when the games of a round played so far reach
    // `atGame` (the goal's "Weight", converted to an integer).
    struct Cue {
        int32_t atGame = 0;
        uint32_t cutscene = 0;     // the goal's "Name"
    };
    // One round (0x34 bytes): its cutscenes and the games still to play.
    struct Round {
        Round() = default;
        // The games still queued are ended (slots 24 and 21) and deleted.
        ~Round();
        Round(const Round&) = delete;
        Round& operator=(const Round&) = delete;
        ape::ApeTArray<Cue> cues;                  // +0x00
        ape::ApeTArray<PenguinMinigame*> games;    // +0x14
        int32_t losses = 0;                        // +0x28
        int32_t wins = 0;                          // +0x2C
        float speed = 1.0f;                        // +0x30 time scale of the games
    };

    const Desc* desc = nullptr;        // +0x38
    camera::FixedCameraMode* cameraMode = nullptr;   // +0x3C follows the running game's camera
    // +0x40 (top bit of a flag word): the result was posted (or the goal failed).
    bool resultPosted = false;
    bool started = false;              // +0x41 the start delay ran out
    bool gameStarted = false;          // +0x42 the first game of the queue got slot 23
    float startDelay = 0.0f;           // +0x44
    ape::ApeTArray<Round*> rounds;     // +0x48
    hud::HudObject* lifePopup = nullptr;   // +0x5C
    // +0x60: the game that just ended; it is ended and (as `finished`)
    // deleted on the next frame.
    PenguinMinigame* current = nullptr;
    PenguinMinigame* finished = nullptr;   // +0x64
    int32_t gameCount = 0;             // +0x68 games of the last round built
    int32_t gamesPlayed = 0;           // +0x6C
    int32_t shownLosses = 0;           // +0x70 losses the popup shows
    float popupDelay = 0.0f;           // +0x74 the popup is updated when this runs out
};

// Base of the six penguin minigames ("Getting Stronger", vtable
// 0x00B207A8): slots 22-34 with defaults. Slot 9 hands every message to
// slot 34 until a result is pending (slots 26/27 report a win or a loss),
// then posts the result event. NOTE: names of slots 22-25 and 31-33 are
// unknown; slots 22 and 25-27 report four per-game flags, 29/30 the byte
// +0x36.
class PenguinMinigame : public Minigame {
public:
    PenguinMinigame() = default;
    // The base members are set up inline by every game's constructor.
    PenguinMinigame(SlyGame* game, uint32_t scriptLibrary, uint32_t scriptName, void* owner)
        : Minigame(game, scriptLibrary, scriptName, owner) {}
    ~PenguinMinigame() override;
    // Slot 9 (0x003F63D8): keeps the second health meter off; while a result
    // is pending (and no cutscene or sequence runs) the player is shown
    // again and the won/lost game event is recorded, otherwise the message
    // goes to slot 34. During a cutscene the minigame's HUD is put away and
    // the player hidden.
    bool OnMessage(const Message& message) override;
    // Slot 20 (0x003F61DC): the three interactable penguin stands of the
    // level that this game uses are switched off while it runs, and the
    // player's held animation is dropped.
    void Reset() override;
    // Slot 21 (0x003F606C): the stands are switched back on and (outside
    // the montage) the second health meter comes back.
    void CleanUp() override;
    virtual bool Slot22();
    // Slots 23/24: a montage round starts / ends (the montage keeps the
    // game set up between rounds).
    virtual void Slot23();
    virtual void Slot24();
    virtual bool Slot25();
    // Slots 26/27: the game was won / lost.
    virtual bool Slot26();
    virtual bool Slot27();
    // Slot 28: one frame of the game while the montage runs it.
    virtual void Slot28(float dt);
    virtual bool Slot29();
    virtual void Slot30(bool value);
    virtual void Slot31();
    virtual void Slot32();
    virtual void Slot33();
    // Slot 34: the game's own handling of a state machine message.
    virtual bool HandleGameMessage(const Message& message);

    // -- shared set-up (inlined into every game on the console) --
    // The player is taken over: outside the montage it plays itself
    // (`standIn` becomes the player), inside a copy of its definition is
    // spawned under `placementName`. Both lose targeting and physics and
    // stay active; the player is referenced until GivePlayerBack.
    void TakeOverPlayer(entity::Entity*& standIn, const char* placementName);
    // Pushes a fixed camera mode looking through `cameraName`.
    void OpenCamera(uint32_t cameraName, float fov, float blend);
    // Removes and deletes the camera mode.
    void CloseCamera();
    // The player gets targeting, physics and control back (and, outside
    // the montage, is moved to the point `returnPoint` keeping its facing).
    void GivePlayerBack(uint32_t returnPoint);
    // The "GettingStronger" HUD file, loaded.
    static ape::ApeGuiFile* OpenHud();
    // The popup counting hits for `lives` lives (null if missing; keeps
    // `current` when the element does not exist at all).
    static hud::HudObject* FindLifePopup(int32_t lives, hud::HudObject* current);

    // +0x35: the game runs inside the penguin montage (it then plays with a
    // stand-in of the player and leaves the meter alone).
    bool inMontage = false;
    int32_t montageSlot = 0;           // +0x38 index of the game in its montage round description
    camera::FixedCameraMode* cameraMode = nullptr;   // +0x3C
    goals::PenguinGameGoal* montageGoal = nullptr;   // +0x40 the goal that built it for the montage
    bool running = false;              // +0x44 between Reset and CleanUp
    float montageSpeed = 1.0f;         // +0x48 the montage round's speed (divides the balance game's clock)
    uint32_t montageRound = 0;         // +0x4C 1-based montage round
    uint8_t field_50 = 0;              // +0x50
    bool standDisabled[3] = {};        // +0x51 stands this game switched off
    bool usesStand[3] = {true, true, true};   // +0x54 stands the game takes over
    bool resultPending = false;        // +0x57 slot 9 reports the result next
};

// Penguin balance (vtable 0x00B20850, constructor 0x003F834C).
class PenguinBalanceMinigame : public PenguinMinigame {
public:
    // 0x003F834C. `config` is the goal's configuration (MinigameConfig
    // words: 0 the director script, 16 a factor read into field_104).
    PenguinBalanceMinigame(SlyGame* game, const void* config, uint32_t scriptLibrary, void* owner);
    ~PenguinBalanceMinigame() override;
    // Slot 23 (0x003FE750): a montage round starts: the counter and banner
    // texts show, the start script runs, the stand-in shows (its hidden
    // part stays hidden) and the game camera is pushed.
    void Slot23() override;
    // Slot 24 (0x003FE918): a running game puts all of that away again.
    void Slot24() override;
    // Slot 12 does nothing for this game; slot 15 is the base behaviour.
    void PrepareRender() override;
    void SetHudHidden(bool hidden) override;
    bool Slot22() override;
    bool Slot25() override;
    bool Slot26() override;
    bool Slot27() override;
    bool Slot29() override;
    // Slot 30: sets the byte +0x36 and hides the prop (+0x128) while it is
    // set; with the per-frame flag (+0x163) the prop follow-up runs again
    // after the frame (FollowCallback).
    void Slot30(bool value) override;
    // 0x003FF82C: game callback running FollowStandIn on the game.
    static void FollowCallback(void* context, entity::Entity* owner);
    // 0x003FEAB0, after every frame: the board object's pivot turns by the
    // rotation field_F0 (field_160[2]); then either the prop (+0x128) is
    // put on the stand-in's carry bone and shown with it (field_160[3]), or
    // the stand-in's two balance bones lean: their y axes turn towards the
    // camera's up direction rolled by `tilt` (one bone each way).
    void FollowStandIn();
    // 0x003FA970: the game is won. Outside the montage the job's win
    // counter goes up, the result text shows it and (once) the won
    // cutscene is queued; the counter goes away and the round-end script
    // runs. Inside the montage only the result flags are set.
    void Win();
    // 0x003FA828: points the game's camera mode through the configured
    // camera (configuration words 2 and 4: name and fov).
    void AimCamera();
    // 0x003FA110, once per frame while playing: the board bobs on three
    // sine waves (configuration word 8 the amplitude) above its base
    // position; the tilt (degrees) springs towards the clamped input
    // (configuration word 11 the limit) and the board's anim script goes to
    // its "tip right" / "tip left" state when the tilt starts moving the
    // other way; the board then turns so that its x axis follows the
    // camera's x axis rolled by the tilt.
    void UpdateBoard(float dt);
    // 0x003FAF68, once per frame: until the stand-in has fallen its balance
    // (-1..1) is pushed by the lean (configuration words 6/7: lean force
    // and damping, field_70 the mass); fast motion plays the player's
    // wobble states and reaching either end makes the player fall (script
    // state 0xEA31D667) unless the game is already won. The stand-in is
    // then placed on the board at field_E0, turned by the board tilt about
    // the z axis and the balance point's rotation, and shown without its
    // hidden part.
    void UpdateBalance(float dt);
    // 0x003FB600, once per frame: with `readMotion` the post-frame follow
    // callback is queued and the pad's averaged motion sensor tilt (last
    // 0.25 s) becomes motionTilt and the board pivot rotation field_F0.
    // The stand-in's two foot IK goals are placed on the board (camera
    // present only) and lifted/lowered by the board tilt + motionTilt;
    // the prop sits between the feet along the foot line (hopping there
    // from beside the player over propHop), the player is placed on the
    // prop rolled by the balance, and `tilt` becomes the pitch of the
    // foot line.
    void UpdateStandIn(bool readMotion);
    // 0x003FAB70, once per frame: with `allowSpawn` a new penguin is
    // spawned every configuration word 16 seconds until word 22 of them
    // came (passing a third and two thirds raises the progress flag); the
    // penguins run their states and the ones done are removed, the game
    // is won when all of them jumped off.
    void UpdatePenguins(float dt, bool allowSpawn);
    // Slot 28 (0x003FD8D0): one frame of the game. The first frame resets
    // the balance and drops the player and the prop 20 units above the
    // board and puts the stand-in on the balance point. Then: the intro
    // (start text, start clip, the stand-in placed on the board and the
    // round start script); while playing the balance time counts up to
    // configuration word 1 (won), the penguins, camera, board, stand-in
    // and balance update; once the stand-in fell it drops under gravity
    // and, sunk below the board, the round is lost.
    void Slot28(float dt) override;
    // Slot 20 (0x003F84E8): the round is set up: base reset (stands off),
    // the balance state and countdown (0.25 s) reset, the job variable
    // 0x0842F228 set, a running countdown goal paused; the stand-in is the
    // player (or, in the montage, a copy "PlayerBalance"), which loses
    // targeting and physics; the camera mode is pushed; the board
    // (configuration word 3) is found, its procedural animation paused and
    // its rest transform and the balance point's offset on it recorded;
    // the penguins are deleted; the stand-in's two arm IK goals are added;
    // the egg ("BalanceEgg", hidden) and the beam ("BalanceBeam") are
    // spawned at the balance point and dropped 20 units above it.
    void Reset() override;
    // Slot 21 (0x003F9A40): the stands come back (base) and a running game
    // is put away: the stand-in's IK goals go, the camera mode is removed,
    // the player gets targeting, physics and visibility back (outside the
    // montage it is moved to the return point keeping its facing), the
    // start text goes and the round end script runs, the penguins are
    // deleted, the spawned player / prop (and the montage's stand-in) are
    // handed back, the board returns to its rest transform with its
    // procedural animation running and the balance is reset.
    void CleanUp() override;
    // Slot 34 (0x003FC468): the game's own state machine messages (the
    // game outside the montage). Exit: the banner goes and the round end
    // script runs. Late update: the countdown, then the round is set up.
    // Update: the same game as Slot28 (intro, play, fall), with the lost
    // round reported to the goal (lost cutscene) and the penguins rushed
    // and the balance damped while the intro runs.
    bool HandleGameMessage(const Message& message) override;

    const uint32_t* config = nullptr;  // +0x58 the goal's configuration words
    float boardTilt = 0.0f;            // +0x7C degrees
    float field_80 = 0.0f;             // +0x80 NOTE: cleared with the board tilt, otherwise unused
    float boardTiltVelocity = 0.0f;    // +0x84
    float boardBob = 0.0f;             // +0x88 added to the bob, cleared every frame
    float boardTiltInput = 0.0f;       // +0x8C -1..1 scaled by configuration word 11, cleared every frame
    float boardBobPhase[3] = {};       // +0x90 times of the three bob waves
    ape::Matrix34 boardBase{};         // +0xA0 the board's rest transform
    entity::Entity* board = nullptr;   // +0x100 the balance board
    int32_t boardTipSide = 0;          // +0x170 sign of the last tilt velocity
    float balance = 0.0f;              // +0x68 -1..1, the stand-in falls at either end
    float balanceVelocity = 0.0f;      // +0x6C
    entity::Entity* player = nullptr;  // +0x124 the player whose anim script shows the wobble
    ape::Vec3 field_150{};             // +0x150 the foot line direction (UpdateStandIn); flipped/raised when the stand-in falls
    bool goalFailed = false;           // +0x5C bit 31 the owning goal failed (seen once)
    bool countdownDone = false;        // +0x5D
    float countdown = 0.0f;            // +0x60 seconds before the start (late update messages)
    float balanceTime = 0.0f;          // +0x64 seconds balanced so far (configuration word 1 wins)
    float field_70 = 1.0f;
    float field_74 = 1.0f;
    float motionTilt = 0.0f;           // +0x78 sideways pad tilt (motion sensor), radians added to the foot line
    ape::Vec3 field_E0{};              // +0xE0
    ape::Vec4 field_F0{0.0f, 0.0f, 0.0f, 1.0f};   // +0xF0 a rotation (identity)
    float spawnTimer = 1.0f;           // +0x104 counts down to the next penguin (configuration word 16)
    int32_t spawned = 0;               // +0x108 penguins spawned so far
    int32_t penguinsDone = 0;          // +0x10C penguins that jumped off
    ape::ApeTArray<PenguinBalanceRecord*> penguins;   // +0x110
    entity::Entity* prop = nullptr;    // +0x128 NOTE: a prop placed on the stand-in (FollowStandIn)
    entity::Entity* standIn = nullptr; // +0x12C the player, or the montage's copy of it
    float tilt = 0.0f;                 // +0x130 balance angle (radians) the stand-in leans by
    // +0x160: [1] the win was recorded, [2] the balance board's pivot
    // follows field_F0, [3] the prop rides on the stand-in (else the
    // stand-in's balance bones lean, see FollowStandIn).
    uint8_t field_160[4] = {};
    hud::HudObject* startText = nullptr;   // +0x164 the start text (found on the first intro frame)
    uint8_t flags[4] = {};             // +0x168
    float propHop = 0.0f;              // +0x16C 1..0 while the prop hops from the held spot under the feet
    ape::Vec3 standPos{};              // +0x140 where the balancing player stands (UpdateStandIn)
    bool placePending = false;         // +0x174 the stand-in still has to be put on the balance point
};

// Configuration of the dodge game (goal configuration words 0-18).
struct PenguinDodgeConfig {
    uint32_t playerStart = 0;          // +0x00 point the player stands on (XML "PlayerSpawn")
    uint32_t laneStart[4] = {};        // +0x04 points the penguins jump from, per lane
    uint32_t laneEnd[4] = {};          // +0x14 points they land on
    uint32_t cameraName = 0;           // +0x24 camera definition of the game's view
    float cameraFov = 0.0f;            // +0x28 (-1: the camera's own)
    float cameraBlend = 0.0f;          // +0x2C
    float field_30 = 0.0f;             // +0x30 XML "PenguinSpeed" NOTE: not read by the game
    int32_t field_34 = 0;              // +0x34 never read from the XML
    int32_t penguinCount = 0;          // +0x38 penguins thrown in total
    int32_t dodgesNeeded = 0;          // +0x3C dodged penguins that win the game
    int32_t field_40 = 0;              // +0x40 XML 0xF2813FD9 NOTE: not read by the game
    int32_t lives = 3;                 // +0x44 hits that lose the game
    uint32_t scriptName = 0;           // +0x48 director script
};

// Penguin dodge (vtable 0x00B208F8, constructor 0x004015D0, 0x100 bytes):
// penguins jump at the player along four lanes; the stick picks the lane
// the player ducks into. Every penguin in the ducked lane flies past; the
// others knock the player and cost a life.
class PenguinDodgeMinigame : public PenguinMinigame {
public:
    // 0x004015D0. `config` is the goal's configuration (MinigameConfig words).
    PenguinDodgeMinigame(SlyGame* game, const void* config, uint32_t scriptLibrary, void* owner);
    ~PenguinDodgeMinigame() override;
    // Slot 12 does nothing for this game; slot 15 is the base behaviour.
    void PrepareRender() override;
    void SetHudHidden(bool hidden) override;
    // Slot 20 (0x00401760): takes over the player (or spawns the montage's
    // stand-in), opens the game camera and HUD and clears the penguins.
    void Reset() override;
    // Slot 21 (0x00402218): gives the player back.
    void CleanUp() override;
    bool Slot22() override;
    void Slot23() override;   // 0x004051E0
    void Slot24() override;   // 0x00405358
    bool Slot25() override;
    bool Slot26() override;
    bool Slot27() override;
    void Slot28(float dt) override;   // 0x00404450
    bool HandleGameMessage(const Message& message) override;   // 0x004034F0

    // Callback list entry removed by slot 24 (0x00405490, empty).
    static void FrameCallback(void* owner, void* context);

    // Points the game camera mode at the configured camera (0x00402810).
    void RefreshCamera();
    // Stick input: ducks into a lane (0x00402970).
    void UpdateDodgeInput();
    // Throws, moves and retires the penguins (0x00403270).
    void UpdatePenguins(float dt);
    // Throws one penguin along a random lane (0x00402FE0).
    PenguinDodgeRecord* ThrowPenguin();

    // The stand-in plays its idle clip again once a dodge clip ended.
    void ReturnToIdle();
    // Moves the stand-in to the configured start point.
    void PlaceStandIn();

    PenguinDodgeConfig config;         // +0x58 (the console keeps a pointer to the goal's words)
    entity::Entity* standIn = nullptr; // +0x5C the player, or the montage's copy of it
    bool goalFailed = false;           // +0x60 bit 31: the goal reported a failure
    bool countdownDone = false;        // +0x61
    float countdown = 0.0f;            // +0x64 delay before the game starts
    ape::ApeTArray<PenguinDodgeRecord*> penguins;   // +0x68
    ape::Matrix34 standInStart{};      // +0x80
    ape::ApeGuiFile* gui = nullptr;    // +0xC0 "GettingStronger" HUD
    int32_t hits = 0;                  // +0xC4
    int32_t thrown = 0;                // +0xC8
    int32_t dodged = 0;                // +0xCC
    float throwInterval = 0.0f;        // +0xD0
    float throwTimer = 0.0f;           // +0xD4
    int32_t duckLane = -1;             // +0xD8 lane the player ducks into (-1: none)
    int32_t deflectLane = -1;          // +0xDC NOTE: lanes 4-7 are deflected when equal; never set
    int32_t heldLane = -1;             // +0xE0 lane of the stick (kept until it is released)
    bool introDone = false;            // +0xE4
    bool startClipDone = false;        // +0xE5
    hud::HudObject* startText = nullptr;   // +0xE8 the "start" text element
    // +0xEC: flags[0] finished, [1] won, [2] lost, [3] a third / two thirds
    // of the penguins were thrown.
    uint8_t flags[4] = {};
    bool cheered = false;              // +0xF0 the stand-in cheered after the last dodge
    hud::HudObject* lifePopup = nullptr;   // +0xF4 popup showing the hits taken
    bool placePending = false;         // +0xF8 the stand-in still has to be placed
};

// Configuration of the punch game (goal configuration words 0-12).
struct PenguinPunchConfig {
    uint32_t playerStart = 0;          // +0x00 XML "PlayerSpawn"
    uint32_t penguinPoint = 0;         // +0x04 XML 0xAE38532C (the point the penguins are tossed to)
    uint32_t approachSpline = 0;       // +0x08 XML "EnemySpline" (the spline the penguins walk along)
    uint32_t cameraName = 0;           // +0x0C
    float cameraFov = 0.0f;            // +0x10 (-1: the camera's own)
    float cameraBlend = 0.0f;          // +0x14
    float field_18 = 0.0f;             // +0x18 XML "PenguinSpeed" NOTE: not read by the game
    float approachTime = 5.0f;         // +0x1C XML "SplineTime" seconds of the walk
    int32_t penguinCount = 0;          // +0x20 XML "NumPenguins" penguins on the field at most
    int32_t field_24 = 0;              // +0x24 XML 0xF2813FD9 NOTE: not read by the game
    int32_t punchesNeeded = 0;         // +0x28 XML "NumHit"
    int32_t lives = 3;                 // +0x2C XML "NumMisses"
    uint32_t scriptName = 0;           // +0x30 director script
};

// Penguin punch (vtable 0x00B209A0, constructor 0x0040773C, 0xF4 bytes).
class PenguinPunchMinigame : public PenguinMinigame {
public:
    // 0x0040773C. `config` is the goal's configuration (MinigameConfig words).
    PenguinPunchMinigame(SlyGame* game, const void* config, uint32_t scriptLibrary, void* owner);
    ~PenguinPunchMinigame() override;
    // Slot 12 does nothing for this game; slot 15 is the base behaviour.
    void PrepareRender() override;
    void SetHudHidden(bool hidden) override;
    bool Slot22() override;
    bool Slot25() override;
    bool Slot26() override;
    bool Slot27() override;
    // Slot 20 (0x004078C8) / slot 21 (0x00408338): as the dodge game's.
    void Reset() override;
    void CleanUp() override;
    void Slot23() override;   // 0x0040A8E0
    void Slot24() override;   // 0x0040AA70
    // Callback list entry removed by slot 24 (0x0040AB94, empty).
    static void FrameCallback(void* owner, void* context);
    void Slot28(float dt) override;   // 0x00409EF0
    bool HandleGameMessage(const Message& message) override;   // 0x00409238

    // Points the game camera mode at the configured camera (0x004088A8).
    void RefreshCamera();
    // A new penguin on the approach spline, `fraction` of the walk done
    // already (0x004089F0).
    PenguinPunchRecord* SpawnPenguin(float fraction);
    // Moves the penguins and retires the finished ones; with `spawnNew`
    // a new penguin comes every two seconds while fewer than the
    // configured count were sent (0x00408B70).
    void UpdatePenguins(float dt, bool spawnNew);
    // The punch button (0x00408D78).
    void UpdatePunchInput();
    // Moves the stand-in to the configured start point.
    void PlaceStandIn();

    PenguinPunchConfig config;         // +0x58 (the console keeps a pointer to the goal's words)
    bool goalFailed = false;           // +0x5C bit 31
    bool countdownDone = false;        // +0x5D
    float countdown = 0.0f;            // +0x60 delay before the game starts
    ape::ApeTArray<PenguinPunchRecord*> penguins;   // +0x64
    ape::Matrix34 standInStart{};      // +0x80
    ape::ApeGuiFile* gui = nullptr;    // +0xC0 "GettingStronger" HUD
    int32_t hits = 0;                  // +0xC4 penguins that landed
    int32_t sent = 0;                  // +0xC8 penguins sent
    int32_t punched = 0;               // +0xCC
    float spawnInterval = 2.0f;        // +0xD0
    float spawnTimer = 0.0f;           // +0xD4
    hud::HudObject* startText = nullptr;   // +0xD8 the "start" text element
    entity::Entity* standIn = nullptr; // +0xDC the player, or the montage's copy of it
    // +0xE4: [0] finished, [1] won, [2] lost, [3] a third / two thirds of
    // the punches landed (cleared by slot 23).
    uint8_t flags[4] = {};
    bool introDone = false;            // +0xE8
    hud::HudObject* lifePopup = nullptr;   // +0xEC
    bool demoStarted = false;          // +0xF0 a penguin walks during the intro cutscene
    bool placePending = false;         // +0xF1 the stand-in still has to be placed
};

// Penguin slingshot (vtable 0x00B20A48, constructor 0x0040F244, 0x1EC
// bytes): the stand-in pulls the level's slingshot back with the stick and
// lets go to shoot the seated penguin at a target carried by a pterodactyl
// along one of three splines. Enough hits win; enough escaped targets lose.
class PenguinSlingshotMinigame : public PenguinMinigame {
public:
    // 0x0040F244. `config` is the goal's configuration (MinigameConfig words).
    PenguinSlingshotMinigame(SlyGame* game, const void* config, uint32_t scriptLibrary, void* owner);
    ~PenguinSlingshotMinigame() override;
    void SetHudHidden(bool hidden) override;
    bool Slot22() override;
    bool Slot25() override;
    bool Slot26() override;
    bool Slot27() override;
    // Slot 20 (0x0040F460): takes over the player, opens the camera and HUD,
    // finds the slingshot, hides the level's slingshot props.
    void Reset() override;
    // Slot 21 (0x00410300): gives the player back, shows the level's
    // slingshot props again and lets the band go slack.
    void CleanUp() override;
    void Slot23() override;   // 0x00412D50
    void Slot24() override;   // 0x00412EE0
    void Slot28(float dt) override;   // 0x00412640
    bool HandleGameMessage(const Message& message) override;   // 0x00411D30
    // 0x00413088 (callback list 0, queued every frame): the band follows
    // the stand-in's hands and the penguins learn where its pocket is.
    static void FrameCallback(void* owner, void* context);

    // Configuration (goal configuration words 0-17).
    struct Config {
        uint32_t scriptName = 0;       // +0x00 XML "LifetimeScript"
        uint32_t cameraName = 0;       // +0x04
        float cameraFov = 0.0f;        // +0x08 (-1: the camera's own)
        float cameraBlend = 0.0f;      // +0x0C
        uint32_t playerStart = 0;      // +0x10 XML "PlayerSpawn"
        uint32_t seatPoint = 0;        // +0x14 XML 0x33BEE3CF where the penguins sit
        uint32_t flightSplines[3] = {};   // +0x18 XML 0xB37A3E80..82 the pterodactyl's paths
        uint32_t words9to11[3] = {};   // +0x24 NOTE: not read by the game
        uint32_t pterodactylDef = 0;   // +0x30 XML 0x93116591
        float field_34 = 0.0f;         // +0x34 XML "PenguinSpeed" NOTE: not read by the game
        int32_t hitsNeeded = 0;        // +0x38 XML 0xB390E3A6
        int32_t field_3C = 0;          // +0x3C XML 0xBE36FB14 NOTE: not read by the game
        int32_t lives = 3;             // +0x40 XML "NumMisses" escaped targets that lose
        float field_44 = 0.0f;         // +0x44 XML 0x4359F70E NOTE: not read by the game
    };

    // The slingshot's band (+0xC0): the slingshot entity, whose band bone is
    // pulled back and sideways; held, it follows the holder's hands, free it
    // springs back.
    struct Band {
        entity::Entity* entity = nullptr;   // +0x00 the slingshot
        entity::Entity* holder = nullptr;   // +0x04 the stand-in
        uint32_t field_08 = 0;              // +0x08
        bool pulling = false;               // +0x0C
        float pull = 0.0f;                  // +0x10 back (0..3)
        float side = 0.0f;                  // +0x14 sideways (-3..3)
        float pullSpeed = 0.0f;             // +0x18 of the spring back
        float damping = 2.0f;               // +0x1C
        float stiffness = 70.0f;            // +0x20
        float releasedSide = 0.0f;          // +0x24 side offset when the band was let go
        ape::Vec3 pocket{};                 // +0x30 world position of the band bone
        // 0x0040DA8C: the band bone goes back to its rest offset and the
        // slingshot is let go.
        void Release();
        // 0x0040D428: poses the band bone and finds the pocket.
        void Update();
        // The spring back after a release.
        void Spring(float dt);
    };

    // The pterodactyl and its target (+0x100).
    struct Flyer {
        enum State : int32_t {
            kState_Spawn = 0,
            kState_Flying = 1,
            kState_Hit = 3,       // the target falls, the pterodactyl flies on
            kState_Escaped = 5,
        };
        // 0x0040DBA0: takes the configuration, picks a spline and spawns
        // the pterodactyl at its start.
        void Init(const Config& config, PenguinSlingshotMinigame* owner);
        // 0x0040EA08.
        void Update(float dt);
        void SpawnTarget();       // state 0 (inlined into Update)
        void Fly(float dt);       // 0x0040E6E0 (state 1)
        void FallAway(float dt);  // 0x0040E400 (state 3)
        // 0x0040BA58: a penguin at `at` hits the target (the target falls).
        bool TryHit(const ape::Vec3& at);
        // The spline of the current flight.
        ape::world::ApeSplineInstance* PickSpline(int index) const;

        Config config;                       // +0x00 copy of the game's words
        PenguinSlingshotMinigame* game = nullptr;   // +0x48
        entity::Entity* pterodactyl = nullptr;      // +0x4C
        entity::Entity* target = nullptr;           // +0x50
        ape::world::ApeSplineInstance* spline = nullptr;   // +0x54
        int32_t state = kState_Spawn;        // +0x58
        float timer = 0.0f;                  // +0x5C
        float duration = 5.0f;               // +0x60
        ape::Vec3 position{};                // +0x70 on the spline
        ape::Vec3 targetPosition{};          // +0x80
        ape::Vec3 targetVelocity{};          // +0x90
        ape::Vec3 velocity{};                // +0xA0 of the pterodactyl
        ape::Vec3 tangent{};                 // +0xB0
        float speed = 1.0f;                  // +0xC0
        bool reversed = false;               // +0xC4 flies the spline backwards
        bool stopped = false;                // +0xC5 the game is won: no new targets
    };

    // Points the game camera mode at the configured camera (0x00410D50).
    void RefreshCamera();
    // Moves the penguins and removes the finished ones (0x00410E98).
    void UpdatePenguins(float dt);
    // A new penguin when none is on its way or seated (0x0040C1E4).
    void SpawnPenguinIfNone();
    // The stick pulls the band; letting go shoots (0x00411088).
    void UpdateAimInput(float dt);
    // The game is won / lost (0x00411AB0 / 0x0040E220).
    void Win();
    void Lose();
    // The stand-in goes back to its start point and takes the band.
    void PlaceStandInAndBand();

    Config config;                     // +0x58 (the console keeps a pointer to the goal's words)
    entity::Entity* standIn = nullptr; // +0x5C the player, or the montage's copy of it
    bool goalFailed = false;           // +0x60 bit 31
    bool countdownDone = false;        // +0x61
    float countdown = 0.0f;            // +0x64
    bool introDone = false;            // +0x68
    ape::ApeGuiFile* gui = nullptr;    // +0x6C "GettingStronger" HUD
    hud::HudObject* startText = nullptr;   // +0x70
    ape::Vec3 standInStart{};          // +0x80
    ape::Vec3 aimForward{};            // +0x90 the start point's z axis
    int32_t heldPenguin = -1;          // +0xA0 NOTE: reset every frame, never read
    ape::ApeTArray<PenguinSlingshotRecord*> penguins;   // +0xA4
    Band band;                         // +0xC0
    Flyer flyer;                       // +0x100
    bool aiming = false;               // +0x1D0 the band is pulled
    bool returning = false;            // +0x1D1 the stand-in walks back after a shot
    bool settled = false;              // +0x1D2 the stand-in is back in its idle
    int32_t resolved = 0;              // +0x1D4 targets hit or escaped
    int32_t hits = 0;                  // +0x1D8
    // +0x1DC: [0] finished, [1] won, [2] lost, [3] a third / two thirds of
    // the hits landed (cleared by slot 23).
    uint8_t flags[4] = {};
    hud::HudObject* lifePopup = nullptr;   // +0x1E0
    int32_t misses = 0;                // +0x1E4 escaped targets
    bool placePending = false;         // +0x1E8
};

// Penguin sumo (vtable 0x00B20AF0, constructor 0x00416FA4, 0x1B4 bytes): the
// penguin's record is a member (+0x6C) and runs the rounds.
class PenguinSumoMinigame : public PenguinMinigame {
public:
    // 0x00416FA4. `config` is the goal's configuration (MinigameConfig words).
    PenguinSumoMinigame(SlyGame* game, const void* config, uint32_t scriptLibrary, void* owner);
    ~PenguinSumoMinigame() override;
    void Slot31() override;
    void Slot32() override;
    // Slot 12 does nothing for this game; slot 15 is the base behaviour.
    void PrepareRender() override;
    void SetHudHidden(bool hidden) override;
    bool Slot25() override;
    bool Slot26() override;
    bool Slot27() override;
    // Slot 22: more than two seconds into the round with the round flag set.
    // NOTE: the meaning of the timer and flag (both reset by slot 23) is a guess.
    bool Slot22() override;
    // Slot 20 (0x00417238): takes over the player, opens the camera, finds
    // the arena and sets up the penguin.
    void Reset() override;
    // Slot 21 (0x00417AF8): gives the player back (the stands and the meter
    // are left alone, unlike the base).
    void CleanUp() override;
    void Slot23() override;   // 0x00419CB8
    void Slot24() override;   // 0x00419F30
    // Slot 28 (0x00418EA8): one frame of a montage round.
    void Slot28(float dt) override;
    // Slot 33 (0x0041A0B0): after the game, the stand-in and the penguin
    // are shown again (or, during a cutscene, the penguin goes back to its
    // start point and both are hidden).
    void Slot33() override;
    // Slot 34 (0x004180E0).
    bool HandleGameMessage(const Message& message) override;
    static void FrameCallback(void* owner, void* context);   // 0x0041A350, empty
    // 0x00413BAC: the penguin is out of the ring; the game is won.
    void Win();
    // 0x00417EB8: zooms the game camera by the penguin's zoom blend and
    // eases it after the stand-in.
    void FollowCamera();

    // The penguin is put on its start point (shown).
    void PlacePenguin();
    // Both sides play the ready clip; the penguin waits on its start point.
    void PlayReadyClips();

    // Goal configuration words 0-16 (XML names in GoalMinigames.cpp).
    struct Config {
        uint32_t playerStart = 0;      // +0x00 XML "PlayerSpawn"
        uint32_t penguinStart = 0;     // +0x04 XML "OpponentSpawn"
        uint32_t scriptName = 0;       // +0x08 XML "LifetimeScript"
        float ringOutDistance = 0.0f;  // +0x0C XML "PlatformRadius"
        uint32_t arenaName = 0;        // +0x10 XML "platform"
        uint32_t cameraName = 0;       // +0x14
        float cameraFov = 0.0f;        // +0x18 (-1: the camera's own)
        float cameraBlend = 0.0f;      // +0x1C
        float floats8to16[9] = {};     // +0x20 see PenguinSumoRecord
    };
    Config config;                     // +0x58 (the console keeps a pointer to the goal's words)
    entity::Entity* standIn = nullptr; // +0x5C
    bool goalFailed = false;           // +0x60 bit 31
    bool countdownDone = false;        // +0x61
    float countdown = 0.0f;            // +0x64
    ape::world::ApeObj* arena = nullptr;   // +0x68 instance named by configuration word 4
    PenguinSumoRecord penguin;         // +0x6C
    ape::Matrix34 field_120;           // +0x120 identity NOTE: never read
    ape::Matrix34 field_160;           // +0x160 identity NOTE: never read
    bool readyDone = false;            // +0x1A0 the ready clips were played
    hud::HudObject* startText = nullptr;   // +0x1A4 the "start" text element
    uint8_t flags[3] = {};             // +0x1A8 [0] finished, [1] won, [2] lost
    float roundTime = 0.0f;            // +0x1AC
    uint8_t roundFlag = 0;             // +0x1B0 an exchange of the round ended
    bool placePending = false;         // +0x1B1
};

// Configuration of the whack-a-penguin game (goal configuration words
// 0-16; names from the goal's attribute table where known).
struct WhackPenguinConfig {
    uint32_t playerStart = 0;          // +0x00 XML "PlayerSpawn"
    // +0x04 XML "TriangleSpawn", "SquareSpawn", "XSpawn", "CircleSpawn": the four
    // holes' points; +0x14 XML "SpawnPattern": 1 keeps the targets from coming
    // (NOTE: meaning inferred).
    uint32_t words1to5[5] = {};
    uint32_t cameraName = 0;           // +0x18
    float cameraFov = 0.0f;            // +0x1C (-1: the camera's own)
    float cameraBlend = 0.0f;          // +0x20
    // +0x24 rise time, +0x28 time up, +0x2C sink time of the targets;
    // +0x30 NOTE: not read by the game.
    float floats9to12[4] = {};
    // +0x34 penguins sent in total, +0x38 whacks that win the game.
    int32_t ints13to14[2] = {};
    int32_t lives = 3;                 // +0x3C XML "NumMisses"
    uint32_t scriptName = 0;           // +0x40 director script (not read from the XML)
};

// Whack-a-penguin (vtable 0x00B20B98, constructor 0x0041BB54, 0x1F8 bytes).
class WhackPenguinMinigame : public PenguinMinigame {
public:
    // 0x0041BB54. `config` is the goal's configuration (MinigameConfig words).
    WhackPenguinMinigame(SlyGame* game, const void* config, uint32_t scriptLibrary, void* owner);
    ~WhackPenguinMinigame() override;
    // Slot 12 does nothing for this game; slot 15 is the base behaviour.
    void PrepareRender() override;
    void SetHudHidden(bool hidden) override;
    bool Slot22() override;
    bool Slot25() override;
    bool Slot26() override;
    bool Slot27() override;
    // Slot 20 (0x0041BE68): takes over the player, starts the targets'
    // spawn group, opens the camera and reads the four hole points.
    void Reset() override;
    // Slot 21 (0x0041CA68): stops the targets' spawn group and gives the
    // player back.
    void CleanUp() override;
    void Slot23() override;   // 0x0041EF90
    void Slot24() override;   // 0x0041F0C0
    static void FrameCallback(void* owner, void* context);   // 0x0041F1F8, empty
    void Slot28(float dt) override;   // 0x0041E6A8
    bool HandleGameMessage(const Message& message) override;   // 0x0041DEC0

    // Points the game camera mode at the configured camera (0x0041D000).
    void RefreshCamera();
    // Sends a wave of targets into random free holes when none is up, else
    // moves the targets and retires the finished ones (0x0041D83C).
    void UpdatePenguins(float dt);
    // The four whack buttons, one per hole (0x0041D158).
    void UpdateWhackInput(float dt);
    // The game is lost / won (0x0041A958 / 0x0041DCBC).
    void Lose();
    void Win();
    // The stand-in plays its idle clip again once a whack clip ended.
    void ReturnToIdle();
    // Moves the stand-in to the configured start point.
    void PlaceStandIn();

    WhackPenguinConfig config;         // +0x58 (the console keeps a pointer to the goal's words)
    SpawnGroup* targets = nullptr;     // +0x5C spawn group of the penguins to whack
    bool goalFailed = false;           // +0x60 bit 31
    bool countdownDone = false;        // +0x61
    float countdown = 0.0f;            // +0x64
    ape::ApeTArray<WhackPenguinRecord*> penguins;   // +0x68
    ape::Matrix34 standInStart;        // +0x80 the player's start point (identity at start)
    ape::Matrix34 holeTransforms[4];   // +0xC0 the points of configuration words 1-4
    ape::ApeGuiFile* gui = nullptr;    // +0x1C0 "GettingStronger" HUD
    int32_t misses = 0;                // +0x1C4 penguins that sank back unhit
    int32_t sent = 0;                  // +0x1C8 penguins sent
    int32_t whacked = 0;               // +0x1CC
    hud::HudObject* startText = nullptr;   // +0x1D0 the "start" text element
    entity::Entity* standIn = nullptr; // +0x1D4
    bool idle = false;                 // +0x1D8 the stand-in is in its idle clip
    int32_t field_1DC = -1;            // +0x1DC NOTE: reset to -1 with `idle`; never read
    // +0x1E0: [0] finished, [1] won, [2] lost, [3] a third / two thirds of
    // the whacks landed (cleared by slot 23).
    uint8_t flags[4] = {};
    bool cooldown = false;             // +0x1E4 a hazard was hit: no whacks for a moment
    float cooldownTimer = 0.0f;        // +0x1E8
    bool introDone = false;            // +0x1EC
    hud::HudObject* lifePopup = nullptr;   // +0x1F0
    bool placePending = false;         // +0x1F4
};

} // namespace gameplay
} // namespace sly
