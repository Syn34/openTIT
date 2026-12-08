// openTIT - Wind sources: per-object wind contributions that fade in and
// out, and the system that switches them all on or off.
#pragma once

#include "ape/math/ApeMath.h"
#include "sly/game/Tween.h"

#include <cstdint>
#include <vector>

namespace sly {

class WorldObject;
namespace entity { class Entity; class EntityDef; }

enum WindState : int32_t {
    kWind_Off       = 0,
    kWind_FadingIn  = 1,
    kWind_On        = 2,
    kWind_FadingOut = 3,
};

struct WindDef {
    float fadeInTime = 0.0f;    // +0x64 seconds for a full fade in
    float fadeOutTime = 0.0f;   // +0x68 seconds for a full fade out
};

// The wind acting on one entity inside a wind field. On the console it is a
// Havok unary action (0xA0 bytes) on the entity's rigid body (+0x18); this
// port keeps only the game side.
class WindInstance {
public:
    WindInstance();

    // Switches state; fades are scaled by how far the weight has to move.
    void SetState(WindState newState);
    // Per frame: the gust ramps up while the owner's body is in the air and
    // back down once it is not, the position follows the owner and the fade
    // runs to its end state (0x004AC820).
    void Update(float dt);

    entity::Entity* owner = nullptr;   // +0x1C
    const WindDef* def = nullptr;   // +0x20
    WindState state = kWind_Off;    // +0x2C
    FloatTween fade;                // +0x30 writes 'weight'
    FloatTween gust;                // +0x54
    ape::Vec3 position{};           // +0x80 copied from the owner each frame
    float weight = 0.0f;            // +0x90
    float gustTime = 0.0f;          // +0x94 seconds for a full gust ramp
    bool gustEnabled = false;       // +0x9C
};

// Settings of a wind field (the block 0x004ACD68 copies; the wind triggers
// and the dragon's breath fill it).
struct WindFieldDesc {
    uint32_t name = 0;                  // +0x00 fields of the same name form a group
    // +0x04 shape of the wind: 0 blows along the frame's z axis, 1 away from
    // its origin, 2 towards it (see WindSystem::DirectionAt).
    uint32_t kind = 0;
    ape::Matrix34 frame{};              // +0x10
    float strength = 0.0f;              // +0x50
    float rampUp = 0.0f;                // +0x54
    float rampDown = 0.0f;              // +0x58
    float field_5C = 0.0f;              // +0x5C
    float airDampeningTime = 0.0f;      // +0x60
    float airDampeningPercent = 0.0f;   // +0x64
    bool field_68 = false;              // +0x68
};

class WindSystem;
// The wind fields registered under one name (0x18-byte record kept in the
// global sorted map 0x010C1D50).
struct WindGroup {
    uint32_t name = 0;                  // +0x00
    std::vector<WindSystem*> fields;    // +0x04
};

// A wind field (vtable 0x00B21BF0, a Havok referenced object of 0xB0 bytes):
// the wind instances of the entities inside it, fading in or out. Wind
// triggers and Bismarque's blizzard own one.
class WindSystem {
public:
    // Copies the settings, joins (or starts) the group of its name
    // (0x004ACD68).
    explicit WindSystem(const WindFieldDesc& desc);
    // Takes every instance out and leaves its group; the last field of a
    // group deletes it (0x004AD154; deleting form 0x004AD298).
    virtual ~WindSystem();

    // Takes every instance out of the physics world and empties both lists
    // (0x004AD088).
    void RemoveAllInstances();
    // Moves the field (0x004ACCD0).
    void SetTransform(const ape::Matrix34& transform);
    // Updates every instance; drops those whose owner is gone, and faded
    // out ones once their owner neither rises nor falls (0x004AD7C8).
    void Update(float dt);
    // Direction of the wind at `point` (unit, w = 0): the field's z axis, or
    // away from (kind 1) / towards (kind 2) its origin; `out` is left alone
    // within 0.5 (squared) of the origin and for other kinds (0x004AD340).
    void DirectionAt(const ape::Vec3& point, ape::Vec3& out) const;

    // Fades every source out (false) or back in (true).
    void SetEnabled(bool enabled);
    bool IsEnabled() const { return enabled; }
    // True if any source (active or fading) belongs to 'owner'.
    bool HasSourceFor(const entity::Entity* owner) const;

    uint32_t name = 0;                  // +0x10
    uint32_t kind = 0;                  // +0x14
    ape::Matrix34 transform{};          // +0x20
    float strength = 0.0f;              // +0x60
    float rampUp = 0.0f;                // +0x64
    float rampDown = 0.0f;              // +0x68
    float field_6C = 0.0f;              // +0x6C
    float airDampeningTime = 0.0f;      // +0x70
    float airDampeningPercent = 0.0f;   // +0x74
    bool field_78 = false;              // +0x78
    std::vector<WindInstance*> active;  // +0x80 on or fading in
    std::vector<WindInstance*> fading;  // +0x94 fading out
    WindGroup* group = nullptr;         // +0xA8
    bool enabled = true;                // +0xAC
};

// Removes every occurrence of 'value' from a group's field list by moving
// the list's last element into its slot. NOTE: the original keeps using the
// element count from before the loop.
void RemoveFromPointerArray(std::vector<WindSystem*>& array, WindSystem* value);

// A request to throw collectibles (coins and the like) out of an entity, as
// the loot of a broken object or the "SpawnRequest" script command makes
// it. NOTE: it was first taken for wind parameters, hence its place here.
struct ThrowCollectibleParams {
    // +0x00 offset of the throw origin from the spawner
    // (Game.Economy.ThrowCollectible.FromSpawnerOffset).
    ape::Vec3 offset{};
    WorldObject* spawner = nullptr;   // +0x10 entity the collectibles come out of
    int32_t playerIndex = 0;          // +0x14 player who receives them
    uint32_t locator = 0;             // +0x18 locator of the spawner's object to throw from
    // +0x1C name whose count range replaces minCount/maxCount (0x000F816C).
    uint32_t countSource = 0;
    int32_t minCount = 0;             // +0x20
    int32_t maxCount = 0;             // +0x24
    float scale = 1.0f;               // +0x28 NOTE: scales the count range
    bool flag2C = true;               // +0x2C NOTE: meaning unknown
    bool flag2D = false;              // +0x2D NOTE: meaning unknown
    bool flag2E = false;              // +0x2E NOTE: meaning unknown
    bool flag2F = false;              // +0x2F NOTE: meaning unknown
};

void InitThrowCollectibleParams(ThrowCollectibleParams& params);
// Throws the collectibles of a request (0x004AED50, TODO).
void ThrowCollectibles(const ThrowCollectibleParams& params);
void SetDefaultWindDirection(const ape::Vec3& direction);
// Current global wind strength (0x010C2478).
float GlobalWindStrength();
void SetGlobalWindStrength(float strength);
// Clears the cached wind globals (resources looked up by name hash).
void ResetWindGlobals();
// Look up the two entity definitions the wind code uses (cached) and
// return them. NOTE: B (0x02D45643) is also what El Jefe's roar spawns.
entity::EntityDef* CacheWindResourceA();
entity::EntityDef* CacheWindResourceB();

} // namespace sly
