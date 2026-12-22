// openTIT - Spawner setting objects: reading their values and the level
// associations that create the spawners and spawner groups.
//
// The console keeps a pointer to the setting object and reads each value
// through its parameter descriptor; the port copies the values into the
// SpawnerSettings / SpawnGroupSettings views once, when the setting element
// is associated with its level object (the association callbacks below are
// installed into g_saiAssociationHooks). The copies are kept per setting
// object and rebuilt on every association, so a reloaded setting replaces
// its old values.
#include "sly/game/SpawnManager.h"

#include "ape/core/ApeString.h"
#include "sly/game/SAISettings.h"
#include "sly/game/WorldInterface.h"
#include "sly/levels/ai/AICharacterSpawner.h"

#include <memory>
#include <unordered_map>

namespace sly {

namespace {

using ape::setting::Setting;
namespace p = sai_params;

int32_t IntValue(const Setting& s, const ape::setting::SettingParam& param) { return s.Value(param).i; }
uint32_t HashValue(const Setting& s, const ape::setting::SettingParam& param) { return s.Value(param).u; }
float FloatValue(const Setting& s, const ape::setting::SettingParam& param) { return s.Value(param).f; }
bool BoolValue(const Setting& s, const ape::setting::SettingParam& param) { return s.Value(param).b; }
const char* StringValue(const Setting& s, const ape::setting::SettingParam& param) { return s.Value(param).str; }

// The parameters both spawner definitions share.
void ReadCommonSpawnerSettings(const Setting& s, SpawnerSettings& out)
{
    out.useAltSpawnPoint = BoolValue(s, p::IsSpawnField);
    out.useGroupSpawnPoint = BoolValue(s, p::UseSpawnerGroupSpawnField);
    out.flatSpawn = BoolValue(s, p::UseSpawnFieldCenterPlane);
    out.maxPlayerDistance = FloatValue(s, p::SpawnRadius);
    out.minPlayerDistance = FloatValue(s, p::NoSpawnRadius);
    out.trackSpawned = BoolValue(s, p::TrackSpawnedObjects);
    out.respawnDelay = FloatValue(s, p::RespawnDelayTime);
    out.initialDelay = FloatValue(s, p::SpawnDelayTime);
    out.randomDelay = FloatValue(s, p::RandomSpawnTime);
    out.activateChance = FloatValue(s, p::SpawnProbability);
    out.placementHash = HashValue(s, p::SpawnMode);
    out.maxAlive = IntValue(s, p::NumOfSpawnBurst);
    out.spawnLimit = IntValue(s, p::LimitSpawnCount);
    out.infinite = BoolValue(s, p::IsKeepRespawn);
    out.triggerName = StringValue(s, p::LinkedObject);
    out.secondName = StringValue(s, p::SpawnerGroup);
    out.linkedObjectName = StringValue(s, p::MovementBoxName);
    out.noCull = BoolValue(s, p::NoCull);
    out.spawnSpeed = FloatValue(s, p::SpawnSpeed);
    out.spawnSpeedVariance = FloatValue(s, p::SpawnSpeedVariance);
    out.angularVelocity = {FloatValue(s, p::SpawnAngularVelocityX), FloatValue(s, p::SpawnAngularVelocityY),
                           FloatValue(s, p::SpawnAngularVelocityZ), 0.0f};
    out.angularVelocityVariance = {FloatValue(s, p::SpawnAngularVelocityVarianceX),
                                   FloatValue(s, p::SpawnAngularVelocityVarianceY),
                                   FloatValue(s, p::SpawnAngularVelocityVarianceZ), 0.0f};
    out.scatterRange = {FloatValue(s, p::SpawnScatterRangeX), FloatValue(s, p::SpawnScatterRangeY),
                        FloatValue(s, p::SpawnScatterRangeZ), 0.0f};
}

// One record per setting: several spawn points can share it, and their spawners keep the
// pointer, so a record is refilled and never replaced.
template <class T>
T* CachedSettings(std::unordered_map<const Setting*, std::unique_ptr<T>>& cache, const Setting* setting)
{
    std::unique_ptr<T>& slot = cache[setting];
    if (!slot)
        slot = std::make_unique<T>();
    return slot.get();
}

std::unordered_map<const Setting*, std::unique_ptr<SpawnerSettings>> g_entitySpawnerSettings;
std::unordered_map<const Setting*, std::unique_ptr<levels::ai::AISpawnerSettings>> g_aiSpawnerSettings;
std::unordered_map<const Setting*, std::unique_ptr<SpawnGroupSettings>> g_groupSettings;

// "Sly_EntitySpawner": a spawner at the named spawn point (0x00455468).
void AssociateEntitySpawnerSetting(Setting* setting, const char* spawnPointName, bool reload)
{
    (void)reload;
    if (!setting || !spawnPointName)
        return;
    SpawnerSettings* settings = CachedSettings(g_entitySpawnerSettings, setting);
    ReadSpawnerSettings(*setting, *settings);
    LoadSpawnerSetting(settings, setting->name, spawnPointName);
}

// "Sly_AISpawner": a character spawner (0x00455038).
void AssociateAISpawnerSetting(Setting* setting, const char* spawnPointName, bool reload)
{
    (void)reload;
    if (!setting || !spawnPointName)
        return;
    levels::ai::AISpawnerSettings* settings = CachedSettings(g_aiSpawnerSettings, setting);
    ReadCommonSpawnerSettings(*setting, *settings);
    settings->spawnObjName = StringValue(*setting, p::SpawnObjName);
    settings->aiSettingName = StringValue(*setting, p::SpawnAISettingName);
    settings->aiSettingNameAlt1 = StringValue(*setting, p::AISettingNameAlt1);
    settings->aiSettingNameAlt2 = StringValue(*setting, p::AISettingNameAlt2);
    settings->patrolProxyPointName = StringValue(*setting, p::PatrolProxyPointName);
    settings->projectorType = HashValue(*setting, p::ProjectorType);
    levels::ai::LoadCharacterSpawnerSetting(settings, setting->name, spawnPointName);
}

// "Sly_SpawnerGroup": a group over the spawners whose spawn points sit
// directly under the group object (0x00455728).
void AssociateSpawnerGroupSetting(Setting* setting, const char* groupObjectName, bool reload)
{
    (void)reload;
    if (!setting || !groupObjectName)
        return;
    SpawnGroupSettings* settings = CachedSettings(g_groupSettings, setting);
    ReadSpawnGroupSettings(*setting, *settings);
    std::vector<uint32_t> spawnerKeys;
    if (const WorldObject* object = FindLevelInstance(ape::HashNameNoCase(groupObjectName)))
        ChildPointNameHashes(object, spawnerKeys);
    LoadSpawnGroupSetting(settings, setting->name, groupObjectName, spawnerKeys);
}

struct InstallAssociations {
    InstallAssociations()
    {
        g_saiAssociationHooks.entitySpawner = &AssociateEntitySpawnerSetting;
        g_saiAssociationHooks.aiSpawner = &AssociateAISpawnerSetting;
        g_saiAssociationHooks.spawnerGroup = &AssociateSpawnerGroupSetting;
    }
} s_installAssociations;

} // namespace

void ReadSpawnerSettings(const Setting& setting, SpawnerSettings& out)
{
    ReadCommonSpawnerSettings(setting, out);
    out.spawnObjName = StringValue(setting, p::SpawnObjName);
    out.forceSpawnerNameAsObjName = BoolValue(setting, p::ForceUseSpawnerNameAsObjName);
    out.lockToWorldY = BoolValue(setting, p::LockToWorldY);
    out.entityDefName = StringValue(setting, p::EntityDefName);
    out.settingNames[0] = StringValue(setting, p::SettingName);
    out.settingNames[1] = StringValue(setting, p::SettingNameAlt1);
    out.settingNames[2] = StringValue(setting, p::SettingNameAlt2);
}

void ReadSpawnGroupSettings(const Setting& setting, SpawnGroupSettings& out)
{
    out.selectionHash = HashValue(setting, p::GroupType);
    out.maxActive = IntValue(setting, p::MaxSpawns);
    out.maxTotal = IntValue(setting, p::GroupLimitSpawnCount);
    out.placementHash = HashValue(setting, p::GroupSpawnMode);
    out.maxEnemiesFlagged = IntValue(setting, p::MinHeavies);
    out.maxEnemiesOther = IntValue(setting, p::MinLights);
    out.minPlayerDistance = FloatValue(setting, p::MinDistFromPlayer);
}

} // namespace sly
