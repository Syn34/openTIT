// openTIT - Spawners, spawner groups and the spawn manager.
#include "sly/game/SpawnManager.h"

#include "ape/core/ApeString.h"
#include "ape/math/ApeMath.h"
#include "sly/entity/Entity.h"
#include "sly/game/SlyGame.h"
#include "agl/AglRenderTarget.h"
#include "sly/game/GameEvent.h"
#include "sly/game/WorldInterface.h"
#include "sly/tuning/AiSpawnTuning.h"
#include <cmath>
#include "sly/objects/EntityPlacements.h"
#include "sly/game/SAISettings.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/ActorEntities.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeDef.h"
#include "ape/setting/ApeSetting.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/math/ApeBounds.h"

#include <algorithm>

namespace sly {

SpawnManager* g_spawnManager = nullptr;

namespace {

// Message sent to spawners by triggers; carries the trigger's name hash.
constexpr uint32_t kMsg_StopSpawner = ape::NameHash("Destroy");

SpawnPlacement PlacementFromHash(uint32_t hash)
{
    if (hash == ape::NameHash("SpawnBaseOnTrigger"))
        return kPlacement_74BC7BAD;
    if (hash == ape::NameHash("SpawnBaseOnScript"))
        return kPlacement_95E51416;
    return kPlacement_Default;
}

const SpawnerSettings& DefaultSpawnerSettings()
{
    static const SpawnerSettings s_defaults{};
    return s_defaults;
}

bool ManagerBusy()
{
    return g_spawnManager && g_spawnManager->busy;
}

} // namespace

// ---------------------------------------------------------------------------
// Spawner
// ---------------------------------------------------------------------------

// @func 0x004558BC Spawner::Spawner
Spawner::Spawner()
    : settings(&DefaultSpawnerSettings())
{
}

// @func 0x004551C8 Spawner::Spawner
// @func 0x00455954 Spawner::Spawner (thunk)
Spawner::Spawner(WorldObject* point, const SpawnerSettings* setting)
    : settings(setting ? setting : &DefaultSpawnerSettings()), spawnPoint(point)
{
    placement = PlacementFromHash(settings->placementHash);
    flags = 0;

    maxAlive = settings->maxAlive;
    int32_t limit = settings->spawnLimit;
    if (limit == 0 && !settings->infinite)
        limit = 1;
    if (limit == 1 && settings->infinite)
        limit = 0;
    else if (limit > 0 && limit < maxAlive)
        limit = maxAlive;
    spawnLimit = limit;

    spawned.reserve(maxAlive > 0 ? (size_t)maxAlive : 0);
    triggerHash = ape::HashNameNoCase(settings->triggerName);
    secondHash = ape::HashNameNoCase(settings->secondName);
    if (settings->linkedObjectName)
        linkedObject = FindLevelInstance(ape::HashNameNoCase(settings->linkedObjectName));
}

// @func 0x00455974 Spawner::~Spawner
// @func 0x00455A94 Spawner::~Spawner (copy 2)
// @func 0x004559F8 Spawner::~Spawner (deleting)
Spawner::~Spawner() = default;

namespace {

// Class bit of the target definitions spawned with a launch (TargetableDefC;
// the same bit marks their placements). NOTE: the name is inferred.
constexpr uint32_t kDefClass_Launchable = 0x20;
// Definition registry flag of teleporters.
constexpr uint32_t kRegistry_Teleporter = 0x2;
// "Sly_Teleporter" setting type.
constexpr uint32_t kSettingType_Teleporter = ape::NameHash("Sly_Teleporter");
constexpr float kDegToRad = 0.0174533f;

uint32_t HashOf(const char* text)
{
    return text ? ape::HashNameNoCase(text) : 0u;
}

ape::Vec3 RowsTimes(const ape::Matrix34& m, const ape::Vec3& v)
{
    return {m.xAxis.x * v.x + m.yAxis.x * v.y + m.zAxis.x * v.z,
            m.xAxis.y * v.x + m.yAxis.y * v.y + m.zAxis.y * v.z,
            m.xAxis.z * v.x + m.yAxis.z * v.y + m.zAxis.z * v.z, 0.0f};
}

ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x * inv, v.y * inv, v.z * inv, 0.0f};
}

} // namespace

// @func 0x00451E80 Spawner::RandomSpawnPoint
bool Spawner::RandomSpawnPoint(ape::Vec3& out) const
{
    if (!settings->useAltSpawnPoint)
        return false;
    WorldObject* field = nullptr;
    if (settings->useGroupSpawnPoint && group)
        field = group->levelObject;
    if (!field)
        field = spawnPoint;
    if (!field)
        return false;
    // NOTE: spawn fields are placed level instances.
    const auto* object = reinterpret_cast<const ape::world::ApeObj*>(field);
    ape::Vec3 local;
    ape::AabbRandomPoint(object->m_def->GetBounds(), local);
    if (settings->flatSpawn)
        local.y = 0.0f;
    const ape::Matrix34& m = object->GetWorld();
    out = {m.xAxis.x * local.x + m.yAxis.x * local.y + m.zAxis.x * local.z + m.translation.x,
           m.xAxis.y * local.x + m.yAxis.y * local.y + m.zAxis.y * local.z + m.translation.y,
           m.xAxis.z * local.x + m.yAxis.z * local.y + m.zAxis.z * local.z + m.translation.z, 0.0f};
    return true;
}

// @func 0x00452058 Spawner::SpawnOne
WorldObject* Spawner::SpawnOne()
{
    if (!spawnPoint)
        return nullptr;
    // The spawn point's frame, at a random point of the spawn field if any.
    const auto* point = reinterpret_cast<const ape::world::ApeObj*>(spawnPoint);
    ape::Matrix34 at = point->GetWorld();
    RandomSpawnPoint(at.translation);
    const ape::Vec3 forward = at.zAxis;
    if (settings->lockToWorldY) {
        // Upright: the forward axis loses its vertical part.
        const ape::Vec3 up{0.0f, 1.0f, 0.0f, 0.0f};
        ape::Vec3 flat{forward.x, 0.0f, forward.z, 0.0f};
        // NOTE: the console tests the flattened axis against the up axis
        // (which it can never equal) and falls back to +z.
        if (std::fabs(flat.x - up.x) < 1e-5f && std::fabs(flat.y - up.y) < 1e-5f && std::fabs(flat.z - up.z) < 1e-5f)
            flat = {0.0f, 0.0f, 1.0f, 0.0f};
        else
            flat = Normalized(flat);
        at.zAxis = flat;
        at.yAxis = up;
        at.xAxis = {up.y * flat.z - up.z * flat.y, up.z * flat.x - up.x * flat.z, up.x * flat.y - up.y * flat.x, 0.0f};
    }

    // The spawn's name: the spawn point's (when asked to) or SpawnObjName.
    const char* objName = nullptr;
    if (settings->forceSpawnerNameAsObjName) {
        const char* name = point->GetName();
        if (name && *name)
            objName = name;
    }
    if (!objName)
        objName = settings->spawnObjName;

    entity::Entity* spawned = nullptr;
    const char* defName = SpawnDefName();
    if (const uint32_t defHash = HashOf(defName)) {
        entity::EntityDef* def = entity::FindEntityDef(defHash);
        if (!def) {
            ape::TempFormat("Spawner %s: entity definition %s (%s) not found", point->GetName(), defName,
                            ape::TempHexString(defHash));
            return nullptr;
        }
        entity::EntityPlacement local(objName, def, nullptr, ape::world::kWorldIdentity,
                                      ape::world::kWorldUnitScale, true, false, 0);
        entity::EntityPlacement* placement = &local;
        if (entity::EntityPlacement* registered = entity::FindEntityPlacement(HashOf(objName))) {
            placement = registered;
            registered->def = def;
        }
        if (!(def->classBits & kDefClass_Launchable)) {
            placement->transform = at;
            placement->spawner = this;   // the entity finds its spawner through it
            spawned = def->Spawn(placement);
        } else {
            // A target: launched along the (scattered) forward axis.
            const auto* targetDef = static_cast<const entity::TargetableDefC*>(def);
            objects::TargetableCPlacement physical(100.0f, objName, def, nullptr, ape::world::kWorldIdentity,
                                                   ape::world::kWorldUnitScale, true,
                                                   (targetDef->hitFlags & 0x80000000u) == 0);
            physical.flags |= kDefClass_Launchable;
            objects::TargetableCPlacement* use = &physical;
            if (placement->flags & kDefClass_Launchable)
                use = static_cast<objects::TargetableCPlacement*>(placement);
            use->spawner = this;

            const ape::Vec3& range = settings->scatterRange;
            const ape::Vec3 scatter{ape::RandomRange(-range.x, range.x, ape::g_gameRandom),
                                    ape::RandomRange(-range.y, range.y, ape::g_gameRandom),
                                    ape::RandomRange(-range.z, range.z, ape::g_gameRandom), 0.0f};
            ape::Vec3 direction = forward;
            if (scatter.x != 0.0f || scatter.y != 0.0f || scatter.z != 0.0f) {
                // Scatter angles (degrees) about the three axes.
                const float hx = scatter.x * kDegToRad * 0.5f;
                const float hy = scatter.y * kDegToRad * 0.5f;
                const float hz = scatter.z * kDegToRad * 0.5f;
                const float cx = ape::FastCos(hx), cy = ape::FastCos(hy), cz = ape::FastCos(hz);
                const float sx = ape::FastSin(hx), sy = ape::FastSin(hy), sz = ape::FastSin(hz);
                const ape::Quat q{sy * sz * cx + cy * cz * sx, cz * sy * cx + cy * sz * sx,
                                  cy * sz * cx - cz * sy * sx, cy * cz * cx - sy * sz * sx};
                ape::Matrix34 turn;
                ape::Matrix34FromQuat(turn, q, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
                direction = Normalized(RowsTimes(turn, forward));
            }
            // NOTE: the console draws the speed first and the spins after
            // it from one generator advance; the order of the values used is
            // speed, x, y, z as here.
            auto vary = [](float base, float variance) {
                return base + ape::RandomRange(-variance, variance, ape::g_gameRandom);
            };
            const float speed = vary(settings->spawnSpeed, settings->spawnSpeedVariance);
            const ape::Vec3& baseSpin = settings->angularVelocity;
            const ape::Vec3& spinVariance = settings->angularVelocityVariance;
            ape::Vec3 angular{};
            angular.x = vary(baseSpin.x, spinVariance.x);
            angular.y = vary(baseSpin.y, spinVariance.y);
            angular.z = vary(baseSpin.z, spinVariance.z);
            use->settings.field_00 = {direction.x * speed, direction.y * speed, direction.z * speed, 0.0f};
            use->settings.rotation = RowsTimes(at, angular);
            use->transform = at;
            spawned = def->Spawn(use);
        }
    } else {
        if (IsCharacterSpawner())
            return nullptr;
        // A setting object; only teleporters are spawned this way.
        // NOTE: the console draws random numbers for the alternative setting
        // names but always takes the first one.
        if (settings->settingNames[2]) {
            if (ape::RandomInt(ape::g_gameRandom, 0, 2) != 0 && settings->settingNames[1])
                ape::RandomUnit(ape::g_gameRandom);
        } else if (settings->settingNames[1]) {
            ape::RandomUnit(ape::g_gameRandom);
        }
        const char* settingName = settings->settingNames[0];
        if (!settingName || !g_saiSettingManager)
            return nullptr;
        ape::setting::Setting* setting = g_saiSettingManager->FindSetting(HashOf(settingName));
        if (!setting) {
            ape::TempFormat("Spawner: setting %s not found", settingName);
            return nullptr;
        }
        if (!setting->def || setting->def->GetTypeHash() != kSettingType_Teleporter)
            return nullptr;
        entity::EntityDef* def = entity::FindEntityDef(HashOf(setting->Value(sai_params::TeleporterDef).str));
        if (!def || !(def->registryFlags & kRegistry_Teleporter))
            return nullptr;
        objects::ObjectActorInstanceDesc desc(objName, def, nullptr, at, ape::world::kWorldUnitScale, true, false);
        desc.typeBits[2] |= 2;   // type bit 65
        desc.destObj = HashOf(setting->Value(sai_params::DestObj).str);
        desc.destLevel = HashOf(setting->Value(sai_params::DestLevel).str);
        spawned = new entity::ObjectActor(desc);
    }
    if (!spawned)
        return nullptr;
    WorldObject* object = reinterpret_cast<WorldObject*>(spawned);

    // Spawns whose listener allows it reset with the spawner (and, with
    // IsKeepRespawn, may only come back off screen).
    if (spawned->listener && !SpawnedListenerQuery(object, 31) && !SpawnedListenerQuery(object, 34)) {
        flags |= kFlag_AutoReset;
        if (settings->infinite) {
            if (SpawnedListenerQuery(object, 35))
                flags |= kFlag_OffscreenOnly;
            else
                flags &= ~kFlag_OffscreenOnly;
        }
    }
    if (settings->noCull) {
        spawned->SetBusyFlag(true);
        SpawnedDisableCulling(object);
    }
    if (settings->trackSpawned && int32_t(this->spawned.size()) < maxAlive) {
        this->spawned.push_back(object);
        ++totalSpawned;
    }
    if (SpawnGroup* owner = group) {
        ++owner->aliveCount;
        if (IsCharacterSpawner()) {
            const int kind = CharacterSpawnerEnemyKind(this);
            if (kind == 1)
                ++owner->field_14;
            else if (kind == 2)
                ++owner->field_18;
        }
        if (owner->aliveCount == 0 && owner->totalSpawned == owner->field_0C) {
            GameEvent event;
            InitEvent12(event, *owner);
            g_game->RecordEvent(0, event);
        }
        ++owner->totalSpawned;
    }
    // The owner's spawn callback (SpawnGroup::SetSpawnerValues).
    if (onSpawned)
        onSpawned(object, onSpawnedData);
    return object;
}

// NOTE: the base Reset/Start/IsCharacterSpawner bodies live in other
// translation units on the console; these are the observable defaults.
void Spawner::Reset()
{
    ClearCounters();
}

// @func 0x00455BA8 Spawner::Start
void Spawner::Start()
{
    // The trigger entity learns its spawner (the special name 0x5E71DA39
    // picks the entity nearest the spawn point).
    if (triggerHash != 0) {
        constexpr uint32_t kNearestEntity = ape::NameHash("Closest");
        entity::Entity* trigger = triggerHash == kNearestEntity
                                      ? entity::FindNearestEntity(InstancePosition(spawnPoint))
                                      : entity::FindEntity(triggerHash);
        if (trigger)
            trigger->field_DC = this;
    }
    if (group)
        placement = group->placement;
    if (!(flags & kFlag_Suspended) && placement == kPlacement_Default)
        Activate();
}

// @func 0x0077E89C Spawner::IsCharacterSpawner
bool Spawner::IsCharacterSpawner() const
{
    return false;
}

// @func 0x00451E08 Spawner::AltSpawnObject
WorldObject* Spawner::AltSpawnObject() const
{
    if (!settings->useAltSpawnPoint)
        return nullptr;
    if (settings->useGroupSpawnPoint && group && group->levelObject)
        return group->levelObject;
    return spawnPoint;
}

// @func 0x00452024 Spawner::SpawnTransform
// NOTE: the console returns the address of a block 0x50 bytes into the
// spawn point object; on PC the spawn point itself identifies it.
const void* Spawner::SpawnTransform() const
{
    return spawnPoint;
}

// @func 0x00453350 Spawner::IsPlayerInRange
bool Spawner::IsPlayerInRange() const
{
    float minDist = settings->minPlayerDistance;
    const float maxDist = settings->maxPlayerDistance;
    if (minDist == 0.0f && IsCharacterSpawner() && spawnLimit != 1)
        minDist = g_defaultNoSpawnDist;

    if (maxDist <= 0.0f && minDist <= 0.0f)
        return true;

    WorldObject* player = g_game ? reinterpret_cast<WorldObject*>(g_game->PlayerCharacter(0)) : nullptr;
    if (!player)
        return false;

    WorldObject* point = AltSpawnObject();
    if (!point)
        point = spawnPoint;

    const ape::Vec3 p = CharacterPosition(player);
    const ape::Vec3 s = InstancePosition(point);
    const float dx = p.x - s.x;
    const float dy = p.y - s.y;
    const float dz = p.z - s.z;
    const float distSq = dx * dx + dy * dy + dz * dz;

    if (maxDist > 0.0f && distSq >= maxDist * maxDist)
        return false;
    if (minDist > 0.0f && distSq <= minDist * minDist)
        return false;
    return true;
}

// @func 0x00453578 Spawner::DespawnAll
void Spawner::DespawnAll(bool kill)
{
    if (!settings->trackSpawned)
        return;
    std::vector<WorldObject*> objects;
    objects.swap(spawned);
    for (WorldObject* object : objects) {
        if (!SpawnedIsAlive(object))
            continue;
        if (kill)
            SpawnedKill(object);
        --totalSpawned;
        SpawnedRelease(object);
    }
}

// @func 0x004536C0 Spawner::Update
bool Spawner::Update(float dt)
{
    if (flags & kFlag_ResetQueued) {
        flags &= ~kFlag_ResetQueued;
        DespawnAll(false);
    }
    if (!(flags & kFlag_Active))
        return false;

    if (delayTimer > 0.0f) {
        delayTimer -= dt;
        return true;
    }
    if (respawnTimer > 0.0f) {
        respawnTimer -= dt;
        return true;
    }
    // A group with an active-spawner budget decides when we fire.
    if (group && group->settings && group->settings->maxActive >= 1)
        return true;

    const bool roomForMore = (int32_t)spawned.size() < maxAlive || !settings->trackSpawned;
    const bool underLimit = spawnLimit == 0 || totalSpawned < spawnLimit;
    if (!roomForMore || !underLimit)
        return true;

    if ((flags & kFlag_OffscreenOnly) && !ManagerBusy()) {
        WorldObject* point = spawnPoint;
        if (point && IsPointInCameraView(InstancePosition(point)))
            return true;
    }

    if (SpawnGateAllows() && IsPlayerInRange()) {
        SpawnOne();
        respawnTimer = settings->respawnDelay;
    }
    return true;
}

// @func 0x0045477C Spawner::DespawnAndReset
// Used as the Reset override of tracking spawners.
void SpawnerDespawnAndReset(Spawner& spawner)
{
    spawner.DespawnAll(false);
    spawner.Reset();
}

// @func 0x00455B7C Spawner::ClearCounters
void Spawner::ClearCounters()
{
    delayTimer = 0.0f;
    respawnTimer = 0.0f;
    spawned.clear();
    totalSpawned = 0;
    flags &= 0x73;  // clears Active, Pending and Suspended
}

// @func 0x00455C78 Spawner::ChooseInitialDelay
void Spawner::ChooseInitialDelay()
{
    float delay = 0.0f;
    if (settings->initialDelay > 0.0f)
        delay = settings->initialDelay;
    delayTimer = delay;
    if (settings->randomDelay > 0.0f)
        delayTimer = settings->randomDelay * ape::RandomUnit(ape::g_gameRandom) + delay;
}

// @func 0x00455D68 Spawner::Activate
bool Spawner::Activate()
{
    if (flags & kFlag_Active)
        return false;
    if (settings->activateChance < 100.0f) {
        const float roll = ape::RandomUnit(ape::g_gameRandom) * 100.0f;
        if (settings->activateChance < roll)
            return false;
    }
    flags = (uint8_t)((flags & ~kFlag_Suspended) | kFlag_Active);
    ChooseInitialDelay();
    if (g_spawnManager && !g_spawnManager->AddActive(this))
        ape::TempFormat("Cannot activate spawner (%s) because out of active spawner space!",
                        WorldObjectName(spawnPoint));
    return true;
}

// @func 0x00455F34 Spawner::Deactivate
void Spawner::Deactivate(bool despawn)
{
    flags = (uint8_t)((flags & ~(kFlag_Active | kFlag_ResetQueued)) | kFlag_Suspended |
                      (despawn ? kFlag_ResetQueued : 0));
}

// @func 0x0077CF70 Spawner::PointKey
uint32_t Spawner::PointKey() const { return WorldObjectKey(spawnPoint); }

// @func 0x00455B18 Spawner::OnGameMessage
void Spawner::OnGameMessage(const entity::EntityMessage& msg)
{
    if (msg.id == kMsg_StopSpawner && msg.argument == triggerHash)
        Deactivate(false);
}

// @func 0x00455F54 Spawner::OnSpawnedRemoved
void Spawner::OnSpawnedRemoved(WorldObject* object)
{
    if (WorldObjectNameHash(object) == triggerHash) {
        Deactivate(false);
        return;
    }
    if (settings->trackSpawned) {
        auto it = std::find(spawned.begin(), spawned.end(), object);
        if (it != spawned.end()) {
            // The first free slot after being full restarts the respawn delay.
            if (int32_t(spawned.size()) == maxAlive)
                respawnTimer = settings->respawnDelay;
            *it = spawned.back();
            spawned.pop_back();
        }
        if (spawned.empty() && totalSpawned == spawnLimit) {
            GameEvent event;
            InitEvent11(event, *this);
            g_game->RecordEvent(0, event);
        }
    }
    if (SpawnGroup* owner = group) {
        if (owner->onRelease)
            owner->onRelease(this, indexInGroup, owner->onReleaseData);
        --owner->aliveCount;
        if (IsCharacterSpawner()) {
            const int kind = CharacterSpawnerEnemyKind(this);
            if (kind == 1)
                --owner->field_14;
            else if (kind == 2)
                --owner->field_18;
        }
        if (owner->aliveCount == 0 && owner->totalSpawned == owner->field_0C) {
            GameEvent event;
            InitEvent12(event, *owner);
            g_game->RecordEvent(0, event);
        }
    }
}

// @func 0x00456258 Spawner::NotifyOwner
void Spawner::NotifyOwner(WorldObject*)
{
    if (group && group->onSpawn)
        group->onSpawn(this, indexInGroup, group->onSpawnData);
}

// ---------------------------------------------------------------------------
// SpawnGroup
// ---------------------------------------------------------------------------

// @func 0x004555F4 SpawnGroup::SpawnGroup
SpawnGroup::SpawnGroup(const SpawnGroupSettings* setting, WorldObject* object)
    : settings(setting), levelObject(object)
{
    static const SpawnGroupSettings s_defaults{};
    if (!settings)
        settings = &s_defaults;

    if (settings->selectionHash == ape::NameHash("Sequential"))
        selection = 1;
    else if (settings->selectionHash == 0xFD81u)
        selection = 2;
    else
        selection = 0;
    if (settings->maxActive == 0)
        selection = 2;

    placement = PlacementFromHash(settings->placementHash);
}

void SpawnGroup::AddSpawner(Spawner* spawner)
{
    spawner->group = this;
    spawner->nextInGroup = firstSpawner;
    spawner->indexInGroup = firstSpawner ? firstSpawner->indexInGroup + 1 : 0;
    firstSpawner = spawner;
    ++spawnerCount;
}

namespace {

// A character spawner may fire while the group's enemy counts allow its
// kind (an enemy kind that is full blocks it; when both are full the
// console lets it fire anyway).
bool EnemyLimitsAllow(const SpawnGroup& group, const Spawner* spawner)
{
    const bool roomFlagged = group.field_14 < group.settings->maxEnemiesFlagged;
    const bool roomOther = group.field_18 < group.settings->maxEnemiesOther;
    if (roomFlagged && roomOther)
        return true;
    const int kind = CharacterSpawnerEnemyKind(spawner);
    if (kind == 0)
        return true;
    if (roomFlagged)
        return kind == 1;
    if (!roomOther)
        return true;
    return kind == 2;
}

} // namespace

// @func 0x00453A68 SpawnGroup::PickSpawner
Spawner* SpawnGroup::PickSpawner(bool initial)
{
    if (spawnerCount == 0)
        return nullptr;
    const int32_t start = ape::RandomInt(ape::g_gameRandom, 0, spawnerCount - 1);

    // Distances are measured from the player, else from the main camera.
    ape::Vec3 viewer{};
    if (entity::Entity* player = g_game->players[0].character)
        viewer = CharacterPosition(reinterpret_cast<const WorldObject*>(player));
    else if (g_game->mainView)
        viewer = g_game->mainView->camera.translation;
    float minDistanceSq = settings->minPlayerDistance;
    if (minDistanceSq > 0.0f)
        minDistanceSq *= minDistanceSq;

    // Spawners from the random start to the end, then from the first one
    // up to the start.
    int32_t index = 0;
    bool wrapped = false;
    for (Spawner* s = firstSpawner; s;) {
        if ((index >= start) == wrapped) {
            if (wrapped)
                return nullptr;
        } else if (s->flags & Spawner::kFlag_Active) {
            bool usable = true;
            if (int32_t(s->spawned.size()) >= s->maxAlive && s->settings->trackSpawned)
                usable = false;
            else if (s->spawnLimit != 0 && s->totalSpawned >= s->spawnLimit)
                usable = false;
            else if ((s->flags & Spawner::kFlag_OffscreenOnly) && !g_spawnManager->busy &&
                     !IsPointInCameraView(InstancePosition(s->spawnPoint)))
                usable = false;   // NOTE: the console tests two view planes with a margin
            else if (!SpawnGateAllows())
                usable = false;
            else if (minDistanceSq > 0.0f && !initial) {
                const ape::Vec3 p = InstancePosition(s->spawnPoint);
                const float dx = viewer.x - p.x, dy = viewer.y - p.y, dz = viewer.z - p.z;
                if (dx * dx + dy * dy + dz * dz < minDistanceSq)
                    usable = false;
            }
            if (usable && (!s->IsCharacterSpawner() || EnemyLimitsAllow(*this, s)))
                return s;
        }
        s = s->nextInGroup;
        ++index;
        if (!s) {
            index = 0;
            wrapped = true;
            s = firstSpawner;
        }
    }
    return nullptr;
}

// @func 0x00454220 SpawnGroup::Activate
void SpawnGroup::Activate(bool tick)
{
    if (spawnerCount == 0)
        ape::TempFormat("Spawn group %s contains no spawners", WorldObjectName(levelObject));
    active = true;
    for (Spawner* s = firstSpawner; s; s = s->nextInGroup) {
        s->Activate();
        if (tick)
            s->Update(0.0f);
    }
}

// @func 0x00454320 SpawnGroup::Start
void SpawnGroup::Start()
{
    if (!active || placement != kPlacement_Default)
        return;
    if (spawnerCount == 0)
        ape::TempFormat("Spawn group %s contains no spawners", WorldObjectName(levelObject));
    active = true;
    for (Spawner* s = firstSpawner; s; s = s->nextInGroup)
        s->Activate();

    int32_t count = settings->maxActive;
    if (settings->maxTotal == 0 && count == 0)
        count = spawnerCount;
    for (int32_t i = 0; i < count; ++i) {
        if (Spawner* s = PickSpawner(true))
            s->SpawnOne();
    }
}

// @func 0x0045488C SpawnGroup::Reset
void SpawnGroup::Reset()
{
    totalSpawned = 0;
    aliveCount = 0;
    active = true;
    for (Spawner* s = firstSpawner; s; s = s->nextInGroup)
        SpawnerDespawnAndReset(*s);
}

// @func 0x004562F4 SpawnGroup::Deactivate
void SpawnGroup::Deactivate(bool immediate)
{
    active = false;
    for (Spawner* s = firstSpawner; s; s = s->nextInGroup)
        s->Deactivate(immediate);
}

// @func 0x004563A0 SpawnGroup::DespawnAll
void SpawnGroup::DespawnAll(bool kill)
{
    for (Spawner* s = firstSpawner; s; s = s->nextInGroup)
        s->DespawnAll(kill);
}

// @func 0x00456500 SpawnGroup::ActivateSpawner
void SpawnGroup::ActivateSpawner(int32_t index)
{
    if (Spawner* s = FindSpawner(index))
        s->Activate();
}

// @func 0x00456568 SpawnGroup::SpawnInitial
void SpawnGroup::SpawnInitial()
{
    if (settings->maxActive == 0) {
        for (Spawner* s = firstSpawner; s; s = s->nextInGroup) {
            s->Activate();
            s->Update(0.0f);
        }
        return;
    }
    for (int32_t i = 0; i < settings->maxActive; ++i) {
        if (Spawner* s = PickSpawner(true))
            s->SpawnOne();
    }
}

// @func 0x0045666C SpawnGroup::FindSpawner
Spawner* SpawnGroup::FindSpawner(int32_t index) const
{
    for (Spawner* s = firstSpawner; s; s = s->nextInGroup) {
        if (s->indexInGroup == index)
            return s;
    }
    return nullptr;
}

// @func 0x0045669C SpawnGroup::SetSpawnerValues
void SpawnGroup::SetSpawnerValues(SpawnedCallback callback, void* userData)
{
    for (Spawner* s = firstSpawner; s; s = s->nextInGroup) {
        s->onSpawned = callback;
        s->onSpawnedData = userData;
    }
}

// ---------------------------------------------------------------------------
// SpawnManager
// ---------------------------------------------------------------------------

// @func 0x004518D0 SpawnManager::SpawnManager
SpawnManager::SpawnManager()
{
    spawners.reserve(kMaxSpawners);
    groups.reserve(kMaxGroups);
    active.reserve(kMaxSpawners);
    g_spawnManager = this;
}

// @func 0x00451A6C SpawnManager::~SpawnManager
SpawnManager::~SpawnManager()
{
    // NOTE: the console only frees its tables here (the game clears the
    // manager before deleting it); the port also deletes what is left.
    if (g_spawnManager == this)
        g_spawnManager = nullptr;
    Clear();
}

// @func 0x00454C88 SpawnManager::Unload
void SpawnManager::Unload()
{
    Clear();
}

// Puts every spawner of the level into the group of its placed object: the
// group named by the spawner's second name, or else the group object the
// spawn point is a child of.
// @func 0x00451B70 SpawnManager::LinkGroups
void SpawnManager::LinkGroups()
{
    for (Entry& entry : spawners) {
        Spawner* spawner = entry.spawner;
        if (!spawner)
            continue;
        SpawnGroup* target = nullptr;
        if (spawner->secondHash != 0) {
            target = FindGroup(spawner->secondHash);
        } else {
            if (spawner->group || !spawner->spawnPoint)
                continue;
            WorldObject* parent = WorldObjectParent(spawner->spawnPoint);
            if (!parent || !WorldObjectIsGroup(parent))
                continue;
            target = FindGroup(WorldObjectKey(parent));
        }
        if (target)
            target->AddSpawner(spawner);
    }
}

// Level start: every spawner back to its initial counters, every group's
// spawn budget from its settings (or the sum of its spawners' limits).
// @func 0x00451CC8 SpawnManager::PrepareLevel
void SpawnManager::PrepareLevel()
{
    busy = true;
    for (Entry& entry : spawners) {
        if (entry.spawner)
            entry.spawner->Reset();
    }
    for (GroupEntry& entry : groups) {
        SpawnGroup* group = entry.group;
        group->field_0C = group->settings->maxTotal;
        if (group->field_0C == 0) {
            int32_t total = 0;
            Spawner* spawner = group->firstSpawner;
            for (int32_t i = group->spawnerCount; i > 0; --i) {
                total += spawner->spawnLimit;
                group->field_0C = total;
                spawner = spawner->nextInGroup;
            }
        }
    }
}

// @func 0x004544B0 SpawnManager::Start
void SpawnManager::Start()
{
    busy = true;
    for (Entry& e : spawners)
        e.spawner->Start();
    for (GroupEntry& g : groups)
        g.group->Start();
    Update(0.0f);
    busy = false;
}

// @func 0x004545B0 SpawnManager::Clear
void SpawnManager::Clear()
{
    for (GroupEntry& g : groups)
        delete g.group;
    groups.clear();
    for (Entry& e : spawners)
        delete e.spawner;
    spawners.clear();
    active.clear();
}

// @func 0x004549D0 SpawnManager::Reset
void SpawnManager::Reset()
{
    busy = true;
    for (Entry& e : spawners)
        e.spawner->Reset();
    for (GroupEntry& g : groups)
        g.group->Reset();
    active.clear();
    busy = false;
}

bool SpawnManager::AddSpawner(Spawner* spawner)
{
    if ((int)spawners.size() >= kMaxSpawners) {
        ape::TempFormat("Number of spawner is more than %d, please increase the max number of "
                        "the spawner in SpawnManager",
                        kMaxSpawners);
        return false;
    }
    spawners.push_back(Entry{WorldObjectKey(spawner->spawnPoint), spawner});
    return true;
}

// @func 0x00454CAC SpawnManager::AddGroup
bool SpawnManager::AddGroup(SpawnGroup* group)
{
    if ((int)groups.size() >= kMaxGroups) {
        ape::TempFormat("Run out of space for spawner group (%d), spawner group (%s) will not "
                        "add to the system!",
                        kMaxGroups, WorldObjectName(group->levelObject));
        return false;
    }
    groups.push_back(GroupEntry{WorldObjectKey(group->levelObject), group});
    return true;
}

// @func 0x00454DBC SpawnManager::ReactivatePending
void SpawnManager::ReactivatePending()
{
    busy = true;
    for (Entry& e : spawners) {
        Spawner* s = e.spawner;
        if (s->flags & Spawner::kFlag_Pending) {
            s->flags &= ~Spawner::kFlag_Pending;
            s->Activate();
        }
    }
    busy = false;
}

// @func 0x00454E88 SpawnManager::DeactivateOutOfRange
void SpawnManager::DeactivateOutOfRange()
{
    for (Entry& e : spawners) {
        Spawner* s = e.spawner;
        if (!(s->flags & Spawner::kFlag_Active))
            continue;
        if (!s->IsCharacterSpawner() && !(s->flags & Spawner::kFlag_AutoReset))
            continue;

        std::vector<WorldObject*> objects;
        objects.swap(s->spawned);
        s->flags |= Spawner::kFlag_Pending;
        for (WorldObject* object : objects) {
            if (SpawnedIsAlive(object) && !SpawnedIsPersistent(object)) {
                --s->totalSpawned;
                SpawnedRelease(object);
            }
        }
        s->Deactivate(false);
    }
}

// @func 0x00453FC4 SpawnManager::Update
void SpawnManager::Update(float dt)
{
    // Groups with a budget fire one spawner per tick while under budget.
    for (GroupEntry& entry : groups) {
        SpawnGroup* g = entry.group;
        if (!g || g->aliveCount >= g->settings->maxActive)
            continue;
        if (g->settings->maxTotal != 0 && g->totalSpawned >= g->settings->maxTotal)
            continue;
        Spawner* s = g->PickSpawner(false);
        if (s && s->IsPlayerInRange())
            s->SpawnOne();
    }

    // Tick the active spawners; drop the ones that are done. Spawners added
    // while ticking are picked up next frame.
    const size_t count = active.size();
    std::vector<Spawner*> keep;
    keep.reserve(active.size());
    for (size_t i = 0; i < count; ++i) {
        Spawner* s = active[i];
        if (s->Update(dt))
            keep.push_back(s);
    }
    for (size_t i = count; i < active.size(); ++i)
        keep.push_back(active[i]);
    active.swap(keep);
}

bool SpawnManager::AddActive(Spawner* spawner)
{
    active.push_back(spawner);
    return true;
}

Spawner* SpawnManager::FindSpawner(uint32_t key) const
{
    for (const Entry& e : spawners) {
        if (e.key == key)
            return e.spawner;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Level loaders
// ---------------------------------------------------------------------------

// The AI spawner variant (character spawners) is
// levels::ai::LoadCharacterSpawnerSetting.

// @func 0x00455468 LoadSpawnerSetting
void LoadSpawnerSetting(const SpawnerSettings* settings, const char* settingName,
                        const char* spawnPointName)
{
    if (!spawnPointName || !g_spawnManager)
        return;
    WorldObject* point = FindLevelInstance(ape::HashNameNoCase(spawnPointName));
    if (!point) {
        ape::TempFormat("Cannot find the spawn point object instance (%s) to associate with "
                        "Spawner Setting (%s)",
                        spawnPointName, settingName);
        return;
    }
    Spawner* spawner = new Spawner(point, settings);
    if (!g_spawnManager->AddSpawner(spawner))
        delete spawner;
}

// @func 0x00455728 LoadSpawnGroupSetting
void LoadSpawnGroupSetting(const SpawnGroupSettings* settings, const char* settingName,
                           const char* groupObjectName, const std::vector<uint32_t>& spawnerKeys)
{
    if (!groupObjectName || !g_spawnManager)
        return;
    WorldObject* object = FindLevelInstance(ape::HashNameNoCase(groupObjectName));
    if (!object) {
        ape::TempFormat("Cannot find the spawn group object instance (%s) to associate with "
                        "Entity Spawn Group Setting (%s)",
                        groupObjectName, settingName);
        return;
    }
    SpawnGroup* group = new SpawnGroup(settings, object);
    g_spawnManager->AddGroup(group);
    for (uint32_t key : spawnerKeys) {
        Spawner* spawner = g_spawnManager->FindSpawner(key);
        if (spawner && !spawner->group)
            group->AddSpawner(spawner);
    }
}

} // namespace sly
