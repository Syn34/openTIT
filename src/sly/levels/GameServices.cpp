// openTIT - The game systems used by the level and script code (GameServices.h).
// Entities reach the scripts as opaque WorldObject pointers; a missing object
// gives the value the original gives for one.
#include "sly/levels/GameServices.h"

#include "sly/components/AnimComponent.h"
#include "sly/components/Binocucom.h"
#include "sly/entity/Awards.h"
#include "sly/entity/Character.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/WorldObjectView.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/FxManager.h"
#include "sly/game/GameMessages.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SoundZones.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/Upgrades.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/levels/PlayerNotifyFlags.h"
#include "sly/levels/script/ScriptVars.h"

namespace sly {
namespace levels {

namespace {
entity::GameCamera* AsCamera(WorldObject* camera)
{
    return static_cast<entity::GameCamera*>(AsEntity(camera));
}
hud::HudObject* AsHud(void* object) { return static_cast<hud::HudObject*>(object); }
} // namespace

WorldObject* FindEntity(uint32_t nameHash) { return ToWorldObject(entity::FindEntity(nameHash)); }
uint32_t EntityName(const WorldObject* entity) { return entity ? AsEntity(entity)->nameHash : 0; }
uint32_t EntityDefName(const WorldObject* entity) { return entity ? AsEntity(entity)->DefNameHash() : 0; }
bool EntityIsAlive(const WorldObject* entity) { return entity && AsEntity(entity)->IsAlive(); }
bool EntityIsCharacter(const WorldObject* entity) { return EntityHasClassFlag(entity, kEntityClass_Character); }
bool EntityHasClassFlag(const WorldObject* entity, uint32_t mask)
{
    return entity && (AsEntity(entity)->typeBits[0] & mask) != 0;
}
ape::ApeRefCounted* EntityWorldObject(const WorldObject* entity) { return EntitySceneObject(entity); }
ape::world::ApeObj* EntitySceneObject(const WorldObject* entity)
{
    return entity ? AsEntity(entity)->object : nullptr;
}
float EntityTimeScale(const WorldObject* entity)
{
    // NOTE: entity::Entity names the field cullDistance; it is the time scale.
    return AsEntity(entity)->cullDistance;
}
WorldObject* EntityFromWorldObject(ape::ApeRefCounted* object, bool searchParents, bool searchLinks)
{
    return ToWorldObject(entity::EntityFromWorldObject(AsSceneObject(object), searchParents, searchLinks));
}
ape::world::ApeObj* FindPointObject(uint32_t nameHash)
{
    return ape::world::FindObject(nameHash, ape::world::kObjType_PointInstance);
}
WorldObject* FindPointInstance(uint32_t nameHash) { return ToWorldObject(FindPointObject(nameHash)); }
void WorldObjectSetUserData(WorldObject* object, uint32_t tag, void* data)
{
    if (!object)
        return;
    AsSceneObject(object)->field_114 = reinterpret_cast<void*>(uintptr_t(tag));
    AsSceneObject(object)->field_118 = data;
}
uint32_t WorldObjectUserTag(const ape::ApeRefCounted* object)
{
    const ape::world::ApeObj* sceneObject = AsSceneObject(object);
    return sceneObject ? uint32_t(reinterpret_cast<uintptr_t>(sceneObject->field_114)) : 0;
}
void* WorldObjectUserData(const ape::ApeRefCounted* object)
{
    const ape::world::ApeObj* sceneObject = AsSceneObject(object);
    return sceneObject ? sceneObject->field_118 : nullptr;
}

void* EntityCharacter(WorldObject* entity) { return entity ? AsEntity(entity)->GetCharacterComponent() : nullptr; }
void CharacterSetAnimLayerWeight(void* character, float weight, int32_t layer)
{
    static_cast<components::AnimComponent*>(static_cast<entity::EntityComponent*>(character))
        ->SetLayerSpeed(weight, uint32_t(layer));
}
void EntitySetAnimLayerWeight(WorldObject* entity, float weight, int32_t layer)
{
    AsEntity(entity)->SetAnimWeight(weight, uint32_t(layer));
}
bool CharacterCanAttach(const WorldObject* character)
{
    // The ability with the state byte +0x2C0: owned and not blocked.
    constexpr int kAbility_CarryAttach = 0x2C0 - 0x290;
    return static_cast<const entity::Character*>(AsEntity(character))->AbilityUsable(kAbility_CarryAttach);
}
void CharacterAttachTo(WorldObject* character, WorldObject* target, const uint32_t* part,
                       const ape::Vec3* offset, const ape::Vec4* rotation, bool ignoreRotation)
{
    static_cast<entity::Character*>(AsEntity(character))
        ->SetCarried(AsEntity(target), part, offset, rotation, ignoreRotation);
}
void EntitySetAttachMode(WorldObject* entity, int mode)
{
    // Only carriable targets (type bit 5) have the mode.
    if (!entity || !AsEntity(entity)->HasTypeBit(5))
        return;
    auto* target = static_cast<entity::ItemBase*>(AsEntity(entity));
    target->targetFlags = uint16_t((target->targetFlags & ~0x0300u) | ((uint32_t(mode) & 3u) << 8));
}
void CharacterUpdateSkin(WorldObject* character, float /*blend*/, bool flag)
{
    // NOTE: the function on the console ignores the blend time it is given.
    static_cast<entity::Character*>(AsEntity(character))->UpdateSkin(flag);
}

WorldObject* PlayerEntity() { return ToWorldObject(entity::PlayerEntity(0)); }
WorldObject* GameCamera() { return g_game ? ToWorldObject(static_cast<entity::Entity*>(g_game->camera)) : nullptr; }
void CameraSetEase(WorldObject* camera, float value) { AsCamera(camera)->RestartBlend(value); }
void CameraSetEaseRate(WorldObject* camera, float rate) { AsCamera(camera)->resetTimer = rate; }
void CameraPlayAnim(WorldObject* camera, uint32_t anim, float speed, bool loop, const void* /*owner*/, bool flag)
{
    AsCamera(camera)->PlayAdditiveAnim(speed, anim, loop, flag);
}
void CameraStopAnim(WorldObject* camera, bool removeAnimation) { AsCamera(camera)->SetAnimPaused(removeAnimation); }
void* PlayerBinocucom(WorldObject* player) { return player ? entity::EntityGadget(AsEntity(player)) : nullptr; }
void BinocucomClose(void* binocucom)
{
    if (binocucom)
        static_cast<components::BinocucomComponent*>(static_cast<entity::EntityComponent*>(binocucom))->Close();
}
WorldObject* EntityAttachParent(const WorldObject* entity)
{
    return entity ? ToWorldObject(AsEntity(entity)->attachParent) : nullptr;
}
void SetClimbHighlightsEnabled(bool value)
{
    if (g_game)
        g_game->climbHighlightsEnabled = value;
}
void SetMusicStatesEnabled(bool value) { audio::SetMusicStatesEnabled(value); }
void SetDarkScreen(bool enable, float distance, float ramp, float minValue)
{
    sly::SetDarkScreen(distance, ramp, minValue, enable);
}
void EntityDetach(WorldObject* parent, WorldObject* child) { AsEntity(parent)->DetachChild(AsEntity(child)); }
void MarkEpisodeEntityFound(uint32_t entityName)
{
    if (game::JobManager* manager = game::GetJobManager())
        manager->MarkEpisodeEntityFound(entityName);
}
void ClearCameraShakes()
{
    // The effect manager's camera shake count (+0x2C).
    if (game::FxManager* fx = game::GetFxManager())
        fx->ClearShakes();
}
uint8_t GameWorldFlags2C() { return g_game ? g_game->stateFlags : 0; }
uint8_t GameWorldFlags2D() { return g_game ? g_game->flags2D : 0; }
bool TextFieldParse(ape::xml::XmlElement* element, TextField* text) { return ParseScriptBinding(element, text); }
bool TextDisplayAvailable()
{
    game::JobManager* manager = game::GetJobManager();
    return manager && manager->instance;
}
void TextDisplayShow(TextField& text)
{
    if (game::JobManager* manager = game::GetJobManager(); manager && manager->instance)
        manager->instance->LoadText(text);
}
void TextFieldNotify(ape::ApeAnimScriptInstance* instance, const TextField& text)
{
    ApplyScriptBinding(instance, text, nullptr, false, false);
}
void AwardTrophyByName(uint32_t awardName) { sly::AwardTrophyByName(awardName); }
void* FindHudObject(uint32_t nameHash) { return hud::Find(nameHash); }
void HudPlayAnim(void* hud, int mode, uint32_t anim, bool loop) { AsHud(hud)->SetStateAnim(mode, anim, loop); }
void HudSetAnimMode(void* hud, uint32_t mode) { hud::SetFieldAnimMode(AsHud(hud), mode); }
void HudSetAnimRate(void* hud, float rate) { hud::SetFieldAnimPeriod(AsHud(hud), rate); }
ape::ApeAnimScriptInstance* HudScriptInstance(void* hud)
{
    return static_cast<ape::ApeAnimScriptInstance*>(AsHud(hud)->animScript);
}
bool EntityIsDead(WorldObject* entity)
{
    return static_cast<entity::ScriptedEntity*>(AsEntity(entity))->IsDead();
}
uint32_t FindCollectableId(uint32_t nameHash)
{
    // The collectable is a spawner of the level; the query below takes the
    // spawner's name again.
    return g_spawnManager && g_spawnManager->FindSpawner(nameHash) ? nameHash : 0;
}
int GameStateCollectableQuery(uint32_t id)
{
    const game::JobManager* manager = game::GetJobManager();
    const Spawner* spawner = g_spawnManager ? g_spawnManager->FindSpawner(id) : nullptr;
    return manager && spawner ? manager->MaskSpawnerAvailable(spawner, 0) : 1;
}
bool PlayerNotifyFlagIsSet(int playerIndex, uint32_t flag)
{
    const PlayerNotifyFlags flags = PlayerNotifyFlagsOf(playerIndex);
    return flags && flags.IsSet(flag);
}
void CameraBlendWeight(float weight, float duration, float exponent)
{
    if (g_game)
        g_game->SetListenerCameraWeight(weight, duration, exponent);
}
void KillSequence(uint32_t name) { gameplay::StopSequenceByName(name); }
uint32_t CurrentLevelName() { return g_game ? g_game->pendingLevelHash : 0; }
void RestartLevel() { sly::RequestLevelRestart(); }
void ChangeLevel(uint32_t levelName)
{
    if (g_game)
        g_game->RequestLevel(levelName, false);
}
// World objects here are entities (opaque to this module).
void SendGameEvent(WorldObject* sender, WorldObject* receiver, uint32_t event, uintptr_t data, bool immediate)
{
    PostGameMessage(reinterpret_cast<entity::Entity*>(sender), receiver, event, static_cast<uint32_t>(data),
                    immediate);
}
void BroadcastGameEvent(WorldObject* sender, uint32_t group, uint32_t event, uintptr_t data)
{
    PostToListeners(reinterpret_cast<entity::Entity*>(sender), group, event, static_cast<uint32_t>(data));
}
void BroadcastGameEventInRange(WorldObject* sender, uint32_t group, uint32_t event, uintptr_t data, float range)
{
    if (sender)
        PostToListenersInRange(range, reinterpret_cast<entity::Entity*>(sender), group, event,
                               static_cast<uint32_t>(data));
}
WorldObject* EntityFindChild(WorldObject* entity, uint32_t childName)
{
    return entity ? ToWorldObject(AsEntity(entity)->FindDescendant(childName)) : nullptr;
}
WorldObject* EntityVarValue(ape::ApeAnimScriptVar* var)
{
    // The caller has checked the type (kVarType_Trigger).
    return static_cast<ScriptTriggerVar*>(var)->GetValue();
}
void GoalSetComplete(uint32_t goal, bool complete, bool notify)
{
    // NOTE: the goal becomes the tracked one; the flags keep the players
    // where they are and ask for the goal's level.
    if (game::JobManager* manager = game::GetJobManager())
        manager->SelectGoalByName(goal, complete, notify);
}
void EnablePlayersTargeting() { game::SetPlayersTargeting(true); }
void BroadcastBlast(entity::EntityHitRecord& hit) { entity::BroadcastBlast(hit); }

const audio::MixState* FindMixState(uint32_t nameHash) { return audio::FindMixState(nameHash); }
audio::SoundName* FindSoundName(uint32_t soundHash, uint32_t bankHash) { return audio::CreateSoundName(soundHash, bankHash); }

} // namespace levels
} // namespace sly
