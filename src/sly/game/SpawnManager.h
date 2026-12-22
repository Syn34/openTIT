// openTIT - Spawners, spawner groups and the spawn manager.
//
// A Spawner is created from a "Spawner Setting" level object and bound to a
// spawn point instance. It creates world objects (AI characters, pickups...)
// at that point, limited by how many may be alive at once and how many may
// be spawned in total. Spawners can be collected into a SpawnGroup that
// decides which of its spawners fires. The SpawnManager (global at
// 0x00F65BE8) owns every spawner and group and ticks the active ones.
#pragma once

#include "ape/math/ApeMath.h"
#include "sly/game/GameMessages.h"

#include <cstdint>
#include <vector>

namespace ape::setting { class Setting; }
namespace ape::world { class ApeSplineInstance; }

namespace sly {

class WorldObject;
class SpawnGroup;

// How a spawner/group places its objects (setting property hashed by name).
// NOTE: the two non-default modes are only known by their hashes
// (0x74BC7BAD and 0x95E51416).
enum SpawnPlacement : int32_t {
    kPlacement_Default = 0,     // "SpawnAtBegining"
    kPlacement_74BC7BAD = 1,    // "SpawnBaseOnTrigger"
    kPlacement_95E51416 = 2,    // "SpawnBaseOnScript"
};

// Values of the spawner setting objects ("Sly_EntitySpawner" and, through
// AISpawnerSettings, "Sly_AISpawner"). The console reads them from the
// setting object on demand through the parameter descriptors named in the
// comments (sai_params); the port copies them when the setting is
// associated (SpawnerSettingsRead.cpp). NOTE: the field names predate the
// parameter names and are partly inferred from use.
struct SpawnerSettings {
    bool useAltSpawnPoint = false;      // IsSpawnField: spawn at a random point of the spawn field
    bool useGroupSpawnPoint = false;    // UseSpawnerGroupSpawnField: ...preferring the group's object
    bool flatSpawn = false;             // UseSpawnFieldCenterPlane: no height offset in the field
    float maxPlayerDistance = 0.0f;     // SpawnRadius: 0 = no limit
    float minPlayerDistance = 0.0f;     // NoSpawnRadius: 0 = use the AI tuning default
    bool trackSpawned = true;           // TrackSpawnedObjects: keep a list of live objects
    float respawnDelay = 0.0f;          // RespawnDelayTime
    float initialDelay = 0.0f;          // SpawnDelayTime
    float randomDelay = 0.0f;           // RandomSpawnTime: extra random delay range
    float activateChance = 100.0f;      // SpawnProbability: percent
    uint32_t placementHash = 0;         // SpawnMode
    int32_t maxAlive = 1;               // NumOfSpawnBurst
    int32_t spawnLimit = 0;             // LimitSpawnCount: total spawns, 0 = see 'infinite'
    bool infinite = false;              // IsKeepRespawn
    const char* triggerName = nullptr;  // LinkedObject: hashed into triggerHash
    const char* secondName = nullptr;   // SpawnerGroup
    const char* linkedObjectName = nullptr; // MovementBoxName
    const char* entityDefName = nullptr;    // EntityDefName: definition to spawn
    const char* spawnObjName = nullptr;     // SpawnObjName: name given to the spawn
    bool forceSpawnerNameAsObjName = false; // ForceUseSpawnerNameAsObjName
    bool lockToWorldY = false;              // LockToWorldY: spawn upright
    bool noCull = false;                    // NoCull: spawns are never culled
    // Launch of physical targets: speed along the spawn point's forward axis,
    // spin (per axis, in the spawn point's frame) and the scatter of the
    // launch direction (degrees about each axis), each +- its variance.
    float spawnSpeed = 0.0f;                // SpawnSpeed
    float spawnSpeedVariance = 0.0f;        // SpawnSpeedVariance
    ape::Vec3 angularVelocity{};            // SpawnAngularVelocityX/Y/Z
    ape::Vec3 angularVelocityVariance{};    // SpawnAngularVelocityVarianceX/Y/Z
    ape::Vec3 scatterRange{};               // SpawnScatterRangeX/Y/Z
    // SettingName, SettingNameAlt1, SettingNameAlt2: the entity setting
    // objects a spawn can take.
    const char* settingNames[3] = {};
};

// Values of the "Sly_SpawnerGroup" setting object.
struct SpawnGroupSettings {
    uint32_t selectionHash = 0;         // GroupType
    int32_t maxActive = 0;              // MaxSpawns: spawners firing at once, 0 = all
    int32_t maxTotal = 0;               // LimitSpawnCount: total spawns, 0 = unlimited
    uint32_t placementHash = 0;         // SpawnMode
    // NOTE: names inferred from PickSpawner.
    int32_t maxEnemiesFlagged = 0;      // MinHeavies: live enemies whose AI setting has the flag
    int32_t maxEnemiesOther = 0;        // MinLights: live enemies without it
    float minPlayerDistance = 0.0f;     // MinDistFromPlayer: 0 = no limit
};

// Copies the values of a spawner / spawner group setting object.
void ReadSpawnerSettings(const ape::setting::Setting& setting, SpawnerSettings& out);
void ReadSpawnGroupSettings(const ape::setting::Setting& setting, SpawnGroupSettings& out);

// Called when a spawned object goes away; installed by the group owner.
using SpawnCallback = void (*)(class Spawner* spawner, int32_t spawnerIndex, void* userData);
// Called with every object a spawner creates.
using SpawnedCallback = void (*)(WorldObject* object, void* userData);

// The track the racers of a spawner follow (the level AI's RaceTracker).
struct SpawnerPath {
    uint32_t field_00 = 0;
    ape::world::ApeSplineInstance* spline = nullptr;   // +0x04
    // The System Cracker game marks tracks a player figure is near; the
    // racers then keep to the part of the track around it.
    bool playerNear = false;                           // +0x08
    float playerParam = 0.0f;                          // +0x0C closest spline parameter to that figure
};

class Spawner : public GameEventListener {
public:
    enum Flags : uint8_t {
        kFlag_Suspended   = 0x04,  // set by default; cleared when activated
        kFlag_Pending     = 0x08,  // deactivated by the manager, reactivate later
        kFlag_OffscreenOnly = 0x10, // only spawn while the point is not in view
        kFlag_AutoReset   = 0x20,
        kFlag_ResetQueued = 0x40,
        kFlag_Active      = 0x80,
    };

    Spawner();
    // 'spawnPoint' is the placed instance, 'settings' the setting object.
    Spawner(WorldObject* spawnPoint, const SpawnerSettings* settings);
    ~Spawner() override;

    // Virtual interface (console vtable 0x00B21988).
    // Slot 2: message 0x879F2BDA with our trigger hash stops the spawner.
    void OnGameMessage(const entity::EntityMessage& msg) override;
    virtual void Reset();                       // slot 3
    virtual void Start();                       // slot 4
    virtual bool IsCharacterSpawner() const;    // slot 5 NOTE: guessed meaning
    virtual bool Activate();                    // slot 6
    // Slot 7: stops the spawner; with `despawn` its live objects are removed
    // by the manager's next update.
    virtual void Deactivate(bool despawn);
    // Slot 8: an object this spawner created went away. Removing the object
    // named like the trigger stops the spawner; otherwise the live list,
    // the respawn delay, the group counters and the "spawner exhausted" /
    // "group exhausted" game events are updated.
    virtual void OnSpawnedRemoved(WorldObject* object);
    // Slot 9: a spawned object was killed; tells the owner of the group.
    virtual void NotifyOwner(WorldObject* object);
    // Slot 10: name of the entity definition to spawn (the setting's
    // EntityDefName).
    // @func 0x004562B8 Spawner::SpawnDefName
    virtual const char* SpawnDefName() const { return settings ? settings->entityDefName : nullptr; }
    // Slot 11: name of an object to spawn instead (none by default).
    // @func 0x0077E8A4 Spawner::SpawnObjectName
    virtual const char* SpawnObjectName() const { return nullptr; }

    // Object the spawn is placed relative to (null: use the spawn point).
    WorldObject* AltSpawnObject() const;
    // Name hash of the spawn point (WorldObjectKey).
    uint32_t PointKey() const;
    // The spawn point's transform block (spawnPoint + 0x50).
    const void* SpawnTransform() const;
    // Player distance gate (min/max distance settings).
    bool IsPlayerInRange() const;
    // Removes every tracked live object; optionally kills them first.
    void DespawnAll(bool kill);
    // Per-frame tick while in the manager's active list. Returns false once
    // the spawner can be dropped from the list.
    bool Update(float dt);
    // Resets the spawn counters and clears the transient flags.
    void ClearCounters();
    // Picks the delay before the first spawn after activation.
    void ChooseInitialDelay();
    // Spawns one object now (0x00452058): an entity of the spawner's
    // definition at the spawn point (launched with the configured speed,
    // scatter and spin when it is a physical target), or the object a
    // "Sly_Teleporter" setting describes. Returns the spawned object.
    WorldObject* SpawnOne();
    // A random point of the spawn field object (in world space) written to
    // `out`; false (and `out` untouched) without a spawn field (0x00451E80).
    bool RandomSpawnPoint(ape::Vec3& out) const;

    const SpawnerSettings* settings = nullptr;  // +0x30
    SpawnGroup* group = nullptr;                // +0x08
    float delayTimer = 0.0f;                    // +0x0C
    float respawnTimer = 0.0f;                  // +0x10
    std::vector<WorldObject*> spawned;          // +0x14/+0x18 live objects
    int32_t maxAlive = 0;                       // +0x1C
    int32_t totalSpawned = 0;                   // +0x20
    int32_t spawnLimit = 0;                     // +0x24 0 = unlimited
    uint32_t triggerHash = 0;                   // +0x28
    uint32_t secondHash = 0;                    // +0x2C
    SpawnPlacement placement = kPlacement_Default; // +0x34
    WorldObject* linkedObject = nullptr;        // +0x38
    WorldObject* spawnPoint = nullptr;          // +0x3C
    // +0x40 called with every object spawned (and +0x44 its user data); set
    // by SpawnGroup::SetSpawnerValues.
    SpawnedCallback onSpawned = nullptr;
    void* onSpawnedData = nullptr;
    Spawner* nextInGroup = nullptr;             // +0x48
    int32_t indexInGroup = -1;                  // +0x4C
    SpawnerPath* path = nullptr;                // +0x50 made by the first racer it spawns
    uint8_t flags = 0;                          // +0x58
};

class SpawnGroup {
public:
    SpawnGroup(const SpawnGroupSettings* settings, WorldObject* levelObject);
    ~SpawnGroup() = default;

    // Activates every spawner; with 'tick' also runs one zero-length update.
    void Activate(bool tick);
    // Initial spawn when the level starts.
    void Start();
    // Clears counters and resets every spawner.
    void Reset();
    // Deactivates the group and its spawners.
    void Deactivate(bool immediate);
    // Despawns the live objects of every tracking spawner.
    void DespawnAll(bool kill);
    // Activates the spawner with the given index.
    void ActivateSpawner(int32_t index);
    // Fires the initial set of spawners (all of them, or 'maxActive' picks).
    void SpawnInitial();
    Spawner* FindSpawner(int32_t index) const;
    void SetSpawnerValues(SpawnedCallback callback, void* userData);
    // Adds a spawner at the head of the list.
    void AddSpawner(Spawner* spawner);
    // Chooses the next spawner to fire: the first usable one from a random
    // start, wrapping around once. Null when none can spawn.
    Spawner* PickSpawner(bool initial);

    const SpawnGroupSettings* settings = nullptr; // +0x00
    int32_t selection = 0;                      // +0x04
    int32_t totalSpawned = 0;                   // +0x08
    int32_t field_0C = 0;                       // +0x0C NOTE: compared with totalSpawned
    int32_t aliveCount = 0;                     // +0x10
    // Live enemies of the group's character spawners, split by a flag of
    // their AI setting (see CharacterSpawnerEnemyKind).
    int32_t field_14 = 0;                       // +0x14 flag set
    int32_t field_18 = 0;                       // +0x18 flag clear
    bool active = true;                         // +0x1C
    Spawner* firstSpawner = nullptr;            // +0x20
    int32_t spawnerCount = 0;                   // +0x24
    WorldObject* levelObject = nullptr;         // +0x28
    SpawnPlacement placement = kPlacement_Default; // +0x2C
    // Called when a spawned object goes away (Spawner::OnSpawnedRemoved) and
    // when one is killed (Spawner::NotifyOwner); the shooting gallery goal
    // installs the same handler in both.
    SpawnCallback onRelease = nullptr;          // +0x30
    void* onReleaseData = nullptr;              // +0x34
    SpawnCallback onSpawn = nullptr;            // +0x38 NOTE: misnamed, the "killed" callback
    void* onSpawnData = nullptr;                // +0x3C
};

// Kind of AI setting a character spawner spawns: 0 not an enemy setting
// (class type 0x9F641DC8), 1 an enemy whose setting flag 0x00F94B84 is set,
// 2 an enemy without it. Provided by the AI module.
int CharacterSpawnerEnemyKind(const Spawner* spawner);

class SpawnManager {
public:
    static constexpr int kMaxSpawners = 0x200;
    static constexpr int kMaxGroups = 0x32;

    SpawnManager();
    ~SpawnManager();

    void Start();
    void Clear();
    void Unload();
    void Reset();
    void LinkGroups();
    void PrepareLevel();
    bool AddSpawner(Spawner* spawner);
    bool AddGroup(SpawnGroup* group);
    // Reactivates spawners deactivated by DeactivateOutOfRange().
    void ReactivatePending();
    // Deactivates active spawners that report themselves out of range.
    void DeactivateOutOfRange();
    void Update(float dt);
    // Adds a spawner to the active list.
    bool AddActive(Spawner* spawner);
    Spawner* FindSpawner(uint32_t key) const;
    // The spawner of entry `index` of the registry, null past the end.
    // @func 0x0077CD74 SpawnManager::SpawnerAt
    Spawner* SpawnerAt(size_t index) const { return index < spawners.size() ? spawners[index].spawner : nullptr; }
    // Group registered under `key` (sorted map at +0x1C), or null.
    SpawnGroup* FindGroup(uint32_t key) const
    {
        for (const GroupEntry& entry : groups)
            if (entry.key == key)
                return entry.group;
        return nullptr;
    }

    bool busy = false;                          // +0x00 inside a bulk operation
    struct Entry { uint32_t key; Spawner* spawner; };
    struct GroupEntry { uint32_t key; SpawnGroup* group; };
    std::vector<Entry> spawners;                // +0x04
    std::vector<GroupEntry> groups;             // +0x1C
    std::vector<Spawner*> active;               // +0x34 (handle list on the console)
};

// Despawns the live objects of a spawner, then resets it (0x0045477C, the
// Reset override of tracking spawners).
void SpawnerDespawnAndReset(Spawner& spawner);

// The global spawn manager (0x00F65BE8).
extern SpawnManager* g_spawnManager;

// Level loader callbacks: create objects from setting elements.
void LoadSpawnerSetting(const SpawnerSettings* settings, const char* settingName,
                        const char* spawnPointName);
void LoadSpawnGroupSetting(const SpawnGroupSettings* settings, const char* settingName,
                           const char* groupObjectName,
                           const std::vector<uint32_t>& spawnerKeys);

} // namespace sly
