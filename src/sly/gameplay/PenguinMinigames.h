// openTIT - The penguin minigames ("Getting Stronger" HUD): the per-game
// actor records.
//
// Each minigame keeps a record for its penguin (or other opponent) that owns
// the spawned world entity at +0x04; the only virtual member is the
// destructor, which hands the entity back to the world for removal.
// The penguin games also share a few small helpers (namespace penguin).
#pragma once

#include "ape/core/ApeString.h"
#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; }
namespace ape::world { class ApeObj; class ApeSplineInstance; }

namespace sly {

class SlyGame;
namespace entity { class Entity; class GameCamera; }
namespace camera { class FixedCameraMode; }
namespace components { class AnimComponent; }
namespace hud { class HudObject; }

namespace gameplay {

class PenguinDodgeMinigame;
struct PenguinDodgeConfig;

// Helpers shared by the penguin games (inlined on the console).
namespace penguin {

// Spawns an entity of definition `defName` at `at`: a placement registered
// under the definition's name is reused (moved to `at`), else a fresh one
// named `placementName`. Null without the definition.
entity::Entity* SpawnActor(uint32_t defName, const char* placementName, const ape::Matrix34& at);
// Hands a spawned entity back to the world (removed at the end of the
// frame) and forgets it.
void Retire(entity::Entity*& entity);
// The entity's animation component (null without one).
components::AnimComponent* AnimOf(entity::Entity* entity);
// Plays `clip` on the default layer at normal speed with a 0.25 s blend.
void PlayClip(entity::Entity* entity, uint32_t clip);
// Stops an animation layer of the entity.
void StopLayer(entity::Entity* entity, uint32_t layer);
// The default layer's clip has ended (a looping clip never does).
bool ClipEnded(entity::Entity* entity);
// The default layer loops or its clip has ended.
bool ClipIdle(entity::Entity* entity);
// Left stick of the player driving the game, mapped from the square
// stick range onto the unit circle; returns the length (at most 1) and
// leaves the direction (normalised when not tiny) in x/y.
float ReadStick(SlyGame* game, float& x, float& y);
// Point instance of the level (null when missing).
ape::world::ApeObj* FindPoint(uint32_t nameHash);
// Sets the matrix variable `var` of the entity's anim script to its
// transform and moves the script to `state`.
void SetScriptTransform(entity::Entity* entity, uint32_t var, uint32_t state);
// Fixed camera mode looking through the camera definition `cameraName`
// (`fov` -1: the definition's).
camera::FixedCameraMode* CreateCamera(entity::GameCamera* owner, uint32_t cameraName, float fov);
void AimCamera(camera::FixedCameraMode* mode, uint32_t cameraName, float fov);
// Shows variant `variant` of a popup element (the console's 0x0036EA80,
// filed as HudPowMeter::SetLevel).
void SetPopupVariant(hud::HudObject* popup, int32_t variant);
// Two uniform values from one double step of the game's random generator
// (the first is the generator's pending value, the second the
// intermediate one).
void RandomPair(float aMin, float aMax, float& a, float bMin, float bMax, float& b);
// Integer in [0, count) from the generator's seed, advancing it by a
// double step.
int RandomIndex(int count);
// `steps` steps of the generator (1: a single step, 2: a double step...):
// out[0] is the generator's pending value, out[1..steps-1] the values of
// the intermediate steps, each 0..65535.
void RandomSteps(int steps, uint16_t* out);

} // namespace penguin

class MinigameActorRecord {
public:
    MinigameActorRecord() = default;
    virtual ~MinigameActorRecord();
    MinigameActorRecord(const MinigameActorRecord&) = delete;
    MinigameActorRecord& operator=(const MinigameActorRecord&) = delete;

    entity::Entity* entity = nullptr;   // +0x04
};

// Penguin of the balance game (vtable 0x00B20840, 0xB0 bytes): hops onto
// the board beside the player, weighs it down for a while and jumps off
// into the water.
class PenguinBalanceRecord : public MinigameActorRecord {
public:
    enum State : int32_t {
        kState_Spawned  = 0,
        kState_HopOn    = 1,
        kState_Standing = 2,
        kState_JumpOff  = 3,
        kState_Done     = 4,   // removed by the game
    };

    ~PenguinBalanceRecord() override;
    // 0x003F6920: takes the game's configuration words, picks a random
    // side and spot and spawns the penguin facing across the board.
    void Init(const uint32_t* config, class PenguinBalanceMinigame* owner);
    // 0x003F7D20 / 0x003F7660 / 0x003F70C8: the three live states.
    void UpdateHopOn(float dt);
    void UpdateStanding(float dt);
    void UpdateJumpOff(float dt);

    // Configuration word `i` as a float.
    float Word(int i) const;
    // Where the penguin stands relative to the board: beside the camera's
    // x axis (flattened onto the board) at `lateral`.
    ape::Vec3 StandOffset() const;
    // Moves the entity to `offset` from the board, keeping its orientation.
    void PlaceAtBoard(const ape::Vec3& offset);

    uint32_t configCopy[23] = {};           // +0x08 the game's configuration words
    class PenguinBalanceMinigame* game = nullptr;   // +0x64
    int32_t state = kState_Spawned;         // +0x68
    float timer = 0.0f;                     // +0x6C
    float duration = 0.0f;                  // +0x70
    float along = 0.0f;                     // +0x74 signed distance along the camera x axis it hops in from
    float lateral = 0.0f;                   // +0x78 signed distance from the board centre it stands at
    ape::Vec3 hopFrom{};                    // +0x80 camera x axis * along
    ape::Vec3 standAt{};                    // +0x90 camera x axis * lateral
    float side = 1.0f;                      // +0xA0 -1 / 1
};

// Penguin of the dodge game (vtable 0x00B208E8, 0xC0 bytes): jumps from
// the lane's start point to its end point and, once resolved, flies off.
class PenguinDodgeRecord : public MinigameActorRecord {
public:
    enum State : int32_t {
        kState_Spawned  = 0,
        kState_Ready    = 2,
        kState_Jumping  = 3,
        kState_HitPlayer = 5,   // knocked the player and bounces away
        kState_Dodged   = 7,    // flew past and bounces away
        kState_Done     = 8,    // removed by the game
    };
    // Definition of the thrown penguins.
    static constexpr uint32_t kDef = ape::NameHash("PenguinMiniBalance");

    ~PenguinDodgeRecord() override;
    // 0x003FF920: takes the game's configuration, spawns the penguin of
    // definition `def` at the lane start `from` aimed at `to`.
    void Init(const PenguinDodgeConfig& config, PenguinDodgeMinigame* game, uint32_t def, uint32_t from,
              uint32_t to, int32_t laneIndex);
    // 0x00400728: the jump; resolves the dodge near its end.
    void UpdateJump(float dt);
    // 0x003FFFF0 / 0x004003A0: the flight after a dodge / after a hit.
    void UpdateDodgedFlight(float dt);
    void UpdateHitFlight(float dt);

    // Shared by the two flights; `bounceClip`: the dodged flight plays the
    // landing clip on every bounce (lanes 0-3).
    void Fly(float dt, bool bounceClip);
    // Starts the flight with `velocity` in `state`.
    void Launch(int32_t newState, float duration, const ape::Vec3& velocity);

    ape::world::ApeObj* target = nullptr;   // +0x08 lane end point
    ape::world::ApeObj* source = nullptr;   // +0x0C lane start point
    uint32_t configCopy[19] = {};           // +0x10 the game's configuration words
    PenguinDodgeMinigame* game = nullptr;   // +0x5C
    int32_t state = kState_Spawned;         // +0x60
    float timer = 0.0f;                     // +0x64
    float duration = 0.0f;                  // +0x68
    float jumpHeight = 0.0f;                // +0x6C
    int32_t lane = 0;                       // +0x70
    bool resolved = false;                  // +0x74 the dodge was checked
    float spinX = 0.0f;                     // +0x78 tumble angles and rates of the flight
    float spinXRate = 0.0f;                 // +0x7C
    float spinY = 0.0f;                     // +0x80
    float spinYRate = 0.0f;                 // +0x84
    ape::Vec4 orientation{0.0f, 0.0f, 0.0f, 1.0f};   // +0x90 quaternion
    ape::Vec3 velocity{};                   // +0xA0
    ape::Vec3 position{};                   // +0xB0
};

// Penguin of the punch game (vtable 0x00B20990, 0xE0 bytes): walks along
// the approach spline, is tossed up in an arc towards the player's punch
// point and, punched at the right height, flies off along one or a blend
// of four paths; missed, it lands on the point and costs a life.
class PenguinPunchRecord : public MinigameActorRecord {
public:
    enum State : int32_t {
        kState_Spawned  = 0,
        kState_Waiting  = 1,    // on the approach spline, frozen while no new penguins come
        kState_Walking  = 2,
        kState_Tossed   = 3,    // the walk ended: the toss is set up
        kState_TossLow  = 6,    // NOTE: other toss set-ups (lower, slower); setters not identified
        kState_TossSlow = 9,
        kState_InAir    = 10,
        kState_Punched  = 11,
        kState_Flying   = 12,
        kState_Gone     = 13,   // flew away
        kState_Landed   = 14,   // was not punched
    };
    // Definition of the punch penguins.
    static constexpr uint32_t kDef = ape::NameHash("PenguinMiniBalance");

    ~PenguinPunchRecord() override;
    // 0x00405560: takes the game's configuration, spawns the penguin of
    // definition `def` at the start of the spline `spline` and finds the
    // punch point.
    void Init(const struct PenguinPunchConfig& config, class PenguinPunchMinigame* owner, uint32_t def,
              uint32_t spline);
    // 0x00407130: one frame of the state machine.
    void Update(float dt);
    // 0x00407520: a punch now hits the penguin when it will be at punch
    // height 0.2 s from now.
    bool TryPunch();

    void Walk(float dt);          // 0x00406E60
    void FlyTowardsPoint(float dt);   // 0x00406A40 (missed)
    void FlyPunched(float dt);    // 0x00405FB8 (until the punch lands)
    void FlyAway(float dt);       // 0x00405C18
    // Starts the toss towards the point.
    void Toss(float time, float height, uint32_t clip);
    // Height of the toss at fraction `t` of its time.
    float TossHeight(float t) const;
    // Position of the toss at fraction `t` (the entity keeps its rotation).
    void PlaceOnToss(float t);

    ape::world::ApeSplineInstance* approach = nullptr;   // +0x08
    ape::world::ApeSplineInstance* paths[4] = {};        // +0x0C flight paths after the punch
    ape::world::ApeObj* point = nullptr;    // +0x1C where the toss lands (the punch point)
    uint32_t configCopy[13] = {};           // +0x20 the game's configuration words
    class PenguinPunchMinigame* game = nullptr;   // +0x54
    ape::Vec3 tossStart{};                  // +0x60
    int32_t state = kState_Spawned;         // +0x70
    float timer = 0.0f;                     // +0x74
    float punchTime = 0.0f;                 // +0x78 when the punch lands (timer value)
    float duration = 0.0f;                  // +0x7C
    float tossHeight = 0.0f;                // +0x80
    float spinX = 0.0f;                     // +0x84 tumble angles and rates of the flight
    float spinXRate = 0.0f;                 // +0x88
    float spinY = 0.0f;                     // +0x8C
    float spinYRate = 0.0f;                 // +0x90
    ape::Vec4 orientation{0.0f, 0.0f, 0.0f, 1.0f};   // +0xA0 quaternion at the punch
    ape::Vec3 velocity{};                   // +0xB0 NOTE: set at the punch, not read afterwards
    ape::Vec3 position{};                   // +0xC0
    float pathWeights[4] = {};              // +0xD0
};

// Penguin of the slingshot game (vtable 0x00B20A38, constructor 0x0040AB98,
// 0x180 bytes): walks onto the slingshot's seat, rides the band while it
// is pulled back and, released, flies in an arc towards the point of the
// pterodactyl's spline the shot was aimed at. Hitting the pterodactyl's
// target it bounces off and drops; otherwise it flies on and is removed.
class PenguinSlingshotRecord : public MinigameActorRecord {
public:
    enum State : int32_t {
        kState_Spawn    = 0,
        kState_WalkIn   = 1,
        kState_WalkInAimed = 2,  // NOTE: never entered
        kState_Seated   = 3,
        kState_Pulled   = 4,    // in the band while it is pulled
        kState_Flying   = 6,
        kState_Bounce   = 8,    // hit the target
        kState_Falling  = 9,
        kState_Gone     = 12,   // removed by the game
    };
    // Definition of the penguins.
    static constexpr uint32_t kDef = ape::NameHash("PenguinMiniBalance");

    // 0x0040AB98.
    PenguinSlingshotRecord();
    ~PenguinSlingshotRecord() override;
    // 0x0040AD98: takes the game's configuration words, spawns the penguin
    // on the seat point (configuration word 5) and keeps its frame.
    void Init(const void* config, class PenguinSlingshotMinigame* owner);

    void Spawn();                  // 0x0040D230 (state 0)
    void WalkIn(float dt);         // 0x0040CFA0 (state 1)
    void WalkInAimed(float dt);    // 0x0040CA90 (state 2)
    void WaitSeated();             // 0x0040C848 (state 3)
    void RideBand();               // 0x0040C330 (state 4)
    void Fly(float dt);            // 0x0040BD30 (state 6)
    void Bounce(float dt);         // 0x0040B6F0 (state 8)
    void Fall(float dt);           // 0x0040B3C0 (state 9)

    // Sets up the flight towards the point of the pterodactyl's spline the
    // band was aimed at (inlined into states 2 and 4).
    void Launch();
    // Position along the seat's side axis, `offset` units off the seat.
    ape::Vec3 BesideSeat(float offset) const;
    // The rest orientation spun by `spin` about the vertical, at `position`.
    void ApplySpin();
    // Gravity step of the bounce and the fall.
    void Ballistic(float dt, float gravity);

    uint32_t configCopy[18] = {};  // +0x08 the game's configuration words
    class PenguinSlingshotMinigame* game = nullptr;   // +0x50
    int32_t state = kState_Spawn;  // +0x54
    float timer = 0.0f;            // +0x58
    float duration = 0.0f;         // +0x5C
    ape::Vec3 position{};          // +0x60
    ape::Vec3 velocity{};          // +0x70
    ape::Vec4 field_80{0.0f, 0.0f, 0.0f, 1.0f};   // +0x80 identity quaternion NOTE: never read
    ape::Vec4 field_90{0.0f, 0.0f, 0.0f, 1.0f};   // +0x90 identity quaternion NOTE: never read
    ape::Vec3 seat{};              // +0xA0 the seat point
    ape::Vec3 seatForward{};       // +0xB0 the seat's z axis
    ape::Vec3 seatSide{};          // +0xC0 the seat's x axis
    ape::Matrix34 seatFrame{};     // +0xD0 the seat point's world matrix
    ape::Vec3 flightStart{};       // +0x110
    ape::Vec3 flightEnd{};         // +0x120
    ape::Vec3 pocket{};            // +0x130 the band's pocket (copied by the game every frame)
    ape::Vec3 pocketAtLoad{};      // +0x140
    ape::Vec3 positionAtLoad{};    // +0x150
    float arcHeight = 0.0f;        // +0x160
    float flightSpeed = 0.0f;      // +0x164 flight fraction per second
    float flightTime = 0.0f;       // +0x168 flight fraction
    float maxPull = 0.0f;          // +0x16C how far the band was pulled
    bool field_170 = false;        // +0x170 NOTE: cleared, never set
    float spin = 0.0f;             // +0x174 about the vertical during the bounce
};

// Penguin of the sumo game (vtable 0x00B20AE0, 0xB4 bytes; a member of the
// sumo minigame at +0x6C). A round: the two sides wait, then shove (two
// buttons alternately, state 3), then either a button prompt duel (states
// 5-8: three random face buttons, each answered in time pushes the penguin
// back, a late or wrong one pushes the stand-in) or a mash (states 9-11).
// Both sides stand on a line through their start points; `push` moves them
// along it and pushing either side past the ring's edge ends the game.
class PenguinSumoRecord : public MinigameActorRecord {
public:
    // Definition of the sumo penguin.
    static constexpr uint32_t kDef = ape::NameHash("PenguinSumo");

    PenguinSumoRecord() = default;
    ~PenguinSumoRecord() override;
    // 0x00413290: takes the game's configuration words 0-16, spawns the
    // penguin on its start point and measures its distance to the middle
    // between that point and the player's.
    void Init(const void* config, class PenguinSumoMinigame* owner);
    // The point the penguin starts on (configuration word 1) and the one the
    // stand-in starts on (word 0).
    uint32_t StartPoint() const { return configCopy[1]; }
    uint32_t PlayerPoint() const { return configCopy[0]; }

    enum State : int32_t {
        kState_Start = 0,           // picks a random wait
        kState_Waiting = 1,
        kState_StartShove = 2,
        kState_Shove = 3,           // alternate the two buttons
        kState_EndShove = 4,        // slow shoving leads to the duel, fast to the mash
        kState_StartDuel = 5,       // three random face button prompts
        kState_DuelPause = 6,
        kState_DuelPrompt = 7,      // answer the front prompt in time
        kState_DuelAnswered = 8,
        kState_StartMash = 9,
        kState_Mash = 10,
        kState_EndMash = 11,
        kState_PenguinOut = 12,     // the penguin is pushed out of the ring
        kState_PenguinFalling = 13, // until the stand-in's clip ends, then the game is won
        kState_PlayerOut = 14,      // the stand-in is pushed out of the ring
        kState_PlayerFalling = 15,  // until the stand-in's clip ends, then the game is lost
    };
    // 0x004168B0: one frame: places both sides along the push line, runs
    // the state and checks for a ring out.
    void Update(float dt);
    // State handlers (the update calls them).
    void UpdateEndMash(float dt);         // 0x00414058 (11)
    void UpdateMash(float dt);            // 0x004142F0 (10)
    void StartMash();                     // 0x004149D0 (9)
    void UpdateDuelAnswered(float dt);    // 0x00414CB0 (8)
    void UpdateDuelPrompt(float dt);      // 0x00415088 (7)
    void UpdateDuelPause(float dt);       // 0x00415680 (6)
    void StartDuel();                     // 0x00415830 (5)
    void UpdateEndShove(float dt);        // 0x00415DA0 (4)
    void UpdateShove(float dt);           // 0x00415F10 (3)
    void StartShove();                    // 0x00416360 (2)
    // 0x00413DF8 (state 12): the stand-in cheers, the penguin falls.
    void StartPenguinOut();
    // 0x00413970 (state 14): the penguin cheers, the stand-in falls.
    void StartPlayerOut();
    // 0x00413804 (state 15): once the stand-in's clip ends the round is lost.
    void UpdatePlayerFalling();

    // Configuration words (copied from the goal; defaults from the game's
    // constructor). NOTE: names follow their use; the XML names are hashes.
    float RingOutDistance() const;        // word 3
    float MashPush() const;               // word 8: push per mash press (x 0.03 x dt)
    float PenguinPush() const;            // word 9: the penguin's push
    float MaxWait() const;                // word 11
    float MinWait() const;                // word 12
    float ShoveTime() const;              // word 13
    float PressInterval() const;          // word 14: time allowed between shove presses
    float ReactionTime() const;           // word 15: time allowed to answer a prompt
    float MashTime() const;               // word 16

    // Pops the front prompt and its button.
    void PopPrompt();
    // Clears the prompts.
    void ClearPrompts();
    void AddPrompt(uint32_t script, uint32_t button);
    // Both sides play their clips (`standInClip`, `penguinClip`).
    void PlayClips(uint32_t standInClip, uint32_t penguinClip);
    // Eases the camera zoom towards `target` (the camera follow reads it).
    void ZoomTo(float target);

    uint32_t configCopy[17] = {};  // +0x08 the game's configuration words
    class PenguinSumoMinigame* game = nullptr;   // +0x4C
    int32_t state = kState_Start;  // +0x50 State
    float promptTimer = 0.0f;      // +0x54 time the front prompt has been shown
    float promptDelay = 0.2f;      // +0x58 delay before the prompt animates
    uint32_t field_5C = 0;         // +0x5C NOTE: cleared, never read
    float timer = 0.0f;            // +0x60
    float duration = 1.0f;         // +0x64
    float push = 0.0f;             // +0x68 offset of both sides along the push line
    float ringRadius = 0.0f;       // +0x6C horizontal distance to the ring's middle
    int32_t lastButton = -1;       // +0x70 shove: the button pressed last (0/1, -1: none)
    float pressTimer = 0.0f;       // +0x74 time since the last accepted press (or the prompt)
    float shoveTime = 0.0f;        // +0x78 time spent shoving
    int32_t presses = 0;           // +0x7C accepted shove presses
    float zoomBlend = 0.0f;        // +0x80 0..1 towards zoomTarget
    float zoomTarget = 1.0f;       // +0x84 field of view scale
    float zoom = 1.0f;             // +0x88 field of view scale the blend starts from
    ape::ApeTArray<uint32_t> prompts;   // +0x8C HUD scripts of the pending prompts
    ape::ApeTArray<uint32_t> buttons;   // +0xA0 their pad buttons
};

// Target of the whack-a-penguin game (vtable 0x00B20B88, 0xB0 bytes): a
// penguin (or a hazard that must not be hit) rises from one of the four
// holes, stays up for a while and sinks back; whacked, it ducks away.
class WhackPenguinRecord : public MinigameActorRecord {
public:
    enum State : int32_t {
        kState_Spawned = 0,
        kState_Rising  = 1,
        kState_Up      = 2,
        kState_Sinking = 3,
        kState_Whacked = 4,
        kState_Gone    = 5,     // whacked and down
        kState_Escaped = 6,     // sank back unhit
    };
    // Definitions of the penguins and the hazards.
    static constexpr uint32_t kDefPenguin = ape::NameHash("PenguinMiniBalance");
    static constexpr uint32_t kDefHazard = 0x5C16D7C0u;

    ~WhackPenguinRecord() override;
    // 0x0041A414: takes the game's configuration, spawns `def` on the point
    // `holePoint`.
    void Init(const struct WhackPenguinConfig& config, class WhackPenguinMinigame* owner, uint32_t def,
              uint32_t holePoint);
    // 0x0041AD08: one frame (hazards run at double speed).
    void Update(float dt);
    // 0x0041AB20: rising until the rise clip ends.
    void Rise(float dt);
    // 0x0041B200: a whack at hole `index`; true when it hit this target.
    bool Whack(int32_t index);

    uint32_t configCopy[17] = {};           // +0x08 the game's configuration words
    class WhackPenguinMinigame* game = nullptr;   // +0x4C
    int32_t state = kState_Spawned;         // +0x50
    float timer = 0.0f;                     // +0x54
    float duration = 0.0f;                  // +0x58
    ape::Matrix34 transform{};              // +0x60 the hole point (identity until placed)
    int32_t hole = -1;                      // +0xA0
    bool hazard = false;                    // +0xA4
};

} // namespace gameplay
} // namespace sly
