// openTIT - The penguin minigames ("Getting Stronger" HUD): the per-game
// actor records.
//
// Each minigame keeps a record for its penguin (or other opponent) that owns
// the spawned world entity at +0x04; the only virtual member is the
// destructor, which hands the entity back to the world for removal.
// The penguin games also share a few small helpers (namespace penguin).
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace ape { class ApeAnimScriptInstance; }
namespace ape::world { class ApeObj; }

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

} // namespace penguin

class MinigameActorRecord {
public:
    MinigameActorRecord() = default;
    virtual ~MinigameActorRecord();
    MinigameActorRecord(const MinigameActorRecord&) = delete;
    MinigameActorRecord& operator=(const MinigameActorRecord&) = delete;

    entity::Entity* entity = nullptr;   // +0x04
};

// Penguin of the balance game (vtable 0x00B20840, 0xB0 bytes).
class PenguinBalanceRecord : public MinigameActorRecord {
public:
    ~PenguinBalanceRecord() override;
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
    static constexpr uint32_t kDef = 0x802B5FF9u;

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

// Penguin of the punch game (vtable 0x00B20990, 0xE0 bytes).
class PenguinPunchRecord : public MinigameActorRecord {
public:
    ~PenguinPunchRecord() override;
};

// Penguin of the slingshot game (vtable 0x00B20A38, 0x180 bytes).
class PenguinSlingshotRecord : public MinigameActorRecord {
public:
    ~PenguinSlingshotRecord() override;
};

// Penguin of the sumo game (vtable 0x00B20AE0, 0xB4 bytes); it also owns two
// arrays (+0x8C, +0xA0). NOTE: element types unknown.
class PenguinSumoRecord : public MinigameActorRecord {
public:
    // Definition of the sumo penguin.
    static constexpr uint32_t kDef = 0x6D063C90u;

    ~PenguinSumoRecord() override;
    // 0x00413290: takes the game's configuration words 0-8, spawns the
    // penguin on its start point and measures its distance to the middle
    // between that point and the player's.
    void Init(const void* config, class PenguinSumoMinigame* owner);
    // The point the penguin starts on (configuration word 1).
    uint32_t StartPoint() const { return configCopy[1]; }

    uint32_t configCopy[9] = {};   // +0x08 the game's configuration words 0-8
    class PenguinSumoMinigame* game = nullptr;   // +0x4C
    uint32_t field_50 = 0;         // +0x50
    uint32_t field_5C = 0;         // +0x5C
    uint32_t field_60 = 0;         // +0x60
    uint32_t field_64 = 0;         // +0x64
    uint32_t field_68 = 0;         // +0x68
    float ringRadius = 0.0f;       // +0x6C horizontal distance to the ring's middle

    void* listA = nullptr;   // +0x8C ApeTArray storage
    void* listB = nullptr;   // +0xA0 ApeTArray storage
};

// Target of the whack-a-penguin game (vtable 0x00B20B88, 0xB0 bytes).
class WhackPenguinRecord : public MinigameActorRecord {
public:
    ~WhackPenguinRecord() override;
};

} // namespace gameplay
} // namespace sly
