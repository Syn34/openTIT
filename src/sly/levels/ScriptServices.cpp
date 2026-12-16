// openTIT - TODO stubs for the game services used by the script commands #83-#269.
// Each returns what the original returns for a missing object.
#include "sly/entity/Entity.h"
#include "sly/entity/EntityHooks.h"
#include "sly/levels/ScriptServices.h"
#include "sly/gameplay/MinigameClasses.h"
#include "sly/components/SplineFollower.h"
#include "sly/components/Binocucom.h"
#include "sly/components/RadarComponent.h"
#include "sly/components/WeaponComponent.h"

#include <vector>
#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/RopeEntity.h"
#include "sly/entity/ActorEntities.h"
#include "sly/gameplay/SequenceCommands3.h"
#include "sly/game/SlyGame.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/goals/GoalTypes.h"

#include "ape/xml/ApeXml.h"
#include "sly/game/PlayerAbilities.h"
#include "sly/game/Upgrades.h"

namespace sly {
namespace levels {

// Player block `index`'s character (inlined player block read in the original).
WorldObject* PlayerEntityByIndex(int index) { return reinterpret_cast<WorldObject*>(entity::PlayerEntity(index)); }
void PlayerEnableAllButtons(WorldObject* player, bool enable) { (void)player; (void)enable; }
void PlayerEnableButton(WorldObject* player, uint32_t button, bool enable) { (void)player; (void)button; (void)enable; }
void PlayerSetControlEnabled(WorldObject* player, bool enable) { (void)player; (void)enable; }
void EntityVirtualCommand(WorldObject* entity, int a, int b) { (void)entity; (void)a; (void)b; }

void GameWorldResumeObject12847C() {}
void GameStateSetPauseFlag(bool value) { (void)value; }
void GameWorldShowOverlay(const char* name, const float scale[2], const float offset[2])
{
    (void)name; (void)scale; (void)offset;
}

void ScreenColorFade(const ape::xml::Color8& start, const ape::xml::Color8& end, float duration, bool flag)
{
    (void)start; (void)end; (void)duration; (void)flag;
}
void GameWorldQueueCutscene(uint32_t script, uint32_t library, bool flag,
                            const std::vector<TextField>& texts, int32_t spawnPoint,
                            ape::ApeAnimScriptInstance* instance)
{
    // The console passes no resume, become-Sly or playing flags here.
    if (g_game)
        g_game->QueueCutscene(script, library, flag, texts.empty() ? nullptr : texts.data(), texts.size(),
                              spawnPoint, instance, false, false, false);
}
void EntityShowMessages(WorldObject* entity, const std::vector<TextField>& texts,
                        ape::ApeAnimScriptInstance* instance)
{
    // The command only calls this for killable (scripted) entities.
    reinterpret_cast<entity::ScriptedEntity*>(entity)->ShowMessages(texts, instance);
}
void EntityRegisterListener(WorldObject* entity, uint32_t group, bool flag) { (void)entity; (void)group; (void)flag; }
void* EntityTargetingGadget(WorldObject* entity)
{
    return components::EntityRadar(reinterpret_cast<entity::Entity*>(entity));
}
void GadgetSetTarget(void* gadget, WorldObject* target)
{
    if (gadget)
        static_cast<components::RadarComponent*>(gadget)->RemoveMarker(target);
}

bool EntityHasClassFlag2(const WorldObject* entity, uint32_t mask) { (void)entity; (void)mask; return false; }
void CharacterReset1F4460(WorldObject* character) { (void)character; }
void CharacterReset1ED9D4(WorldObject* character) { (void)character; }
void SetGameWorldFlag2D(uint8_t mask, bool value) { (void)mask; (void)value; }
void BinocucomSetMode(void* binocucom, uint32_t mode)
{
    if (binocucom)
        static_cast<components::BinocucomComponent*>(static_cast<entity::EntityComponent*>(binocucom))->SetUsage(mode);
}

void BinocucomSetLocked(void* binocucom, bool locked)
{
    if (binocucom)
        static_cast<components::BinocucomComponent*>(static_cast<entity::EntityComponent*>(binocucom))->SetLocked(locked);
}
void BinocucomSetPower(float power) { components::BinocucomComponent::SetPower(power); }
void BinocucomSetViewType(void* binocucom, int type)
{
    if (binocucom)
        static_cast<components::BinocucomComponent*>(static_cast<entity::EntityComponent*>(binocucom))->visionIndex = uint32_t(type);
}
void BinocucomSetScript(uint32_t scriptName) { components::BinocucomComponent::SetGadgetScript(scriptName); }
void SetGlobalRate010592F4(float rate) { (void)rate; }
bool ObjectIsRenderInstance(const ape::ApeRefCounted* object) { (void)object; return false; }
void RenderInstanceSetAlpha(ape::ApeRefCounted* object, uint8_t alpha, bool flag) { (void)object; (void)alpha; (void)flag; }
int CharacterFindAbility(uint32_t abilityName) { (void)abilityName; return 0; }
void CharacterSetAbilityBlocked(WorldObject* character, int ability, bool blocked) { (void)character; (void)ability; (void)blocked; }
void CharacterSetAbilityEnabled(WorldObject* character, int ability, bool enabled) { (void)character; (void)ability; (void)enabled; }
void CharacterRestoreDefaultController(WorldObject* character) { (void)character; }
void CharacterResetController(WorldObject* character) { (void)character; }
void CharacterEnableController(WorldObject* character, bool enable) { (void)character; (void)enable; }

void* EntityFindComponent(WorldObject* entity, uint32_t componentId) { (void)entity; (void)componentId; return nullptr; }
int ComponentKind(const void* component) { (void)component; return 0; }
void ScriptComponentSetScript(void* component, uint32_t script)
{
    static_cast<entity::InteractionComponent*>(component)->SetScript(script);
}
void ComponentSetVisible(void* component, bool visible, bool flag) { (void)component; (void)visible; (void)flag; }
const char* EntityDefNameString(WorldObject* entity) { (void)entity; return nullptr; }
const char* EntityNameString(WorldObject* entity) { (void)entity; return nullptr; }
void ControllerRumble(int controllerIndex, float strength, float duration) { (void)controllerIndex; (void)strength; (void)duration; }
void TextFieldApplyVar(TextField* text, ape::ApeAnimScriptVar* var) { (void)text; (void)var; }
void TextDisplayShowMessage(const TextField& text)
{
    if (game::JobManager* manager = game::GetJobManager(); manager && manager->instance)
        manager->instance->StoreText(text);
}
void GameStateSetLimit(float limit)
{
    // The job manager's running countdown goal (+0x50).
    game::JobManager* manager = game::GetJobManager();
    if (manager && manager->timerGoal)
        static_cast<goals::GoalTimer*>(manager->timerGoal)->remaining = limit;
}
WorldObject* PlayerCharacterSlot(int index) { (void)index; return nullptr; }
void CharacterSetTimer(WorldObject* character, float time, bool forceDisplay, bool flag) { (void)character; (void)time; (void)forceDisplay; (void)flag; }

void* EntityGetComponent(WorldObject* entity, int kind)
{
    return entity ? reinterpret_cast<entity::Entity*>(entity)->GetComponent(uint32_t(kind)) : nullptr;
}
void SplineFollowerSetSpline(void* follower, uint32_t spline)
{
    static_cast<components::SplineFollowerComponent*>(follower)->SetSpline(spline);
}
void SplineFollowerSetSpeed(void* follower, float speed)
{
    static_cast<components::SplineFollowerComponent*>(follower)->SetSpeed(speed);
}
void SplineFollowerSetAxis(void* follower, uint32_t axis, uint32_t part, bool doTarget)
{
    static_cast<components::SplineFollowerComponent*>(follower)->SetAxis(axis, part, doTarget);
}
void SplineFollowerSetFreeMotion(void* follower, float value, float rate)
{
    static_cast<components::SplineFollowerComponent*>(follower)->SetFreeMotion(value, rate);
}
void EntitySetFlags64(WorldObject* entity, uint64_t mask, bool set) { (void)entity; (void)mask; (void)set; }
void EntityVirtualSwitch44(WorldObject* entity, bool value) { (void)entity; (void)value; }
void EntityVirtualSwitch54(WorldObject* entity, bool value) { (void)entity; (void)value; }
void* EntityBrain(WorldObject* entity) { (void)entity; return nullptr; }
void MsDecibelSetRange(void* brain, uint32_t point0, uint32_t point1) { (void)brain; (void)point0; (void)point1; }

float EntityMaxHealth(WorldObject* entity) { (void)entity; return 0.0f; }
void EntitySetHealth(WorldObject* entity, float health) { (void)entity; (void)health; }
void EntityHeal(WorldObject* entity, float amount) { (void)entity; (void)amount; }
void EntityClearStatus(WorldObject* entity, uint32_t mask) { (void)entity; (void)mask; }
void GameWorldSetValue48C82C(float value) { (void)value; }
void GameWorldResetValue48C840() {}
void* FindObject35B908() { return nullptr; }
void Object35B908SetFlag(void* object, bool value) { (void)object; (void)value; }
void* EntityInteraction(WorldObject* entity) { (void)entity; return nullptr; }
void InteractionSetEnabled(void* interaction, bool enabled) { (void)interaction; (void)enabled; }
void EntitySetStateFlag(WorldObject* entity, uint32_t flag, bool value, bool extra) { (void)entity; (void)flag; (void)value; (void)extra; }
WorldObject* PointInstanceFromObject(ape::ApeRefCounted* object) { (void)object; return nullptr; }
void PlayerSetLeash(WorldObject* player, float radiusSquared, float duration, WorldObject* point) { (void)player; (void)radiusSquared; (void)duration; (void)point; }
void PlayerSetLeashEnabled(WorldObject* player, bool enabled) { (void)player; (void)enabled; }
uint32_t RenderInstanceLightGroupMask(const ape::ApeRefCounted* object) { (void)object; return 0; }
void RenderInstanceSetLightGroupMask(ape::ApeRefCounted* object, uint32_t mask) { (void)object; (void)mask; }
void BinocucomSetPower2(float power) { components::BinocucomComponent::SetPowerMax(power); }

void MusicPlay(audio::SoundName* music, bool flag18, bool flag19) { (void)music; (void)flag18; (void)flag19; }
void MusicSetRegister(int registerIndex, float value, float time) { (void)registerIndex; (void)value; (void)time; }
void EntitySetStatusBits(WorldObject* entity, uint32_t mask, bool set) { (void)entity; (void)mask; (void)set; }
void EntitySetOutline(WorldObject* entity, const ape::xml::Color8& color, float thickness) { (void)entity; (void)color; (void)thickness; }
void ObjectSetOutline(ape::ApeRefCounted* object, const ape::xml::Color8& color, float thickness) { (void)object; (void)color; (void)thickness; }
void GameWorldSetPlayerEntity(int playerIndex, uint32_t entityDef, bool flag) { (void)playerIndex; (void)entityDef; (void)flag; }
// Inline in the script commands (no address): tests `mask` against the second
// word of the entity type bitset (Entity +0xC4, type bits 32..63).
bool EntityHasClassFlag3(const WorldObject* entity, uint32_t mask)
{
    const entity::Entity* e = reinterpret_cast<const entity::Entity*>(entity);
    return e && (e->typeBits[1] & mask) != 0;
}
void MountableAttachPlayer(WorldObject* mount, WorldObject* player)
{
    // Only the mountable interactive props (entity type bit 62) take riders.
    entity::Entity* entity = reinterpret_cast<entity::Entity*>(mount);
    if (entity && entity->HasTypeBit(62))
        static_cast<entity::InteractivePropC*>(entity)->ScriptMount(reinterpret_cast<entity::Entity*>(player));
}
void MountableDetachPlayer(WorldObject* mount, WorldObject* player)
{
    entity::Entity* entity = reinterpret_cast<entity::Entity*>(mount);
    if (entity && entity->HasTypeBit(62))
        static_cast<entity::InteractivePropC*>(entity)->ScriptSeat(reinterpret_cast<entity::Entity*>(player));
}

int ProfileFindAbility(uint32_t abilityName) { return game::FindAbility(abilityName); }
void ProfileSetAbilityBlocked(int playerIndex, int ability, bool blocked) { (void)playerIndex; (void)ability; (void)blocked; }
void ProfileSetAbilityEnabled(int playerIndex, int ability, bool enabled) { (void)playerIndex; (void)ability; (void)enabled; }
void LockableSetLocked(WorldObject* entity, bool flag, bool value) { (void)entity; (void)flag; (void)value; }
void GadgetSetActiveDuration(void* gadget, float duration)
{
    if (gadget)
        static_cast<components::RadarComponent*>(gadget)->SetActiveDuration(duration);
}
void GadgetSetRefreshDuration(void* gadget, float duration)
{
    if (gadget)
        static_cast<components::RadarComponent*>(gadget)->SetRefreshDuration(duration);
}
void EntitySetNoGravity(WorldObject* entity, bool noGravity)
{
    if (!entity)
        return;
    auto* rope = reinterpret_cast<entity::RopeEntity*>(entity);
    if (noGravity)
        rope->ropeFlags |= entity::RopeEntity::kRope_2000;
    else
        rope->ropeFlags &= uint16_t(~entity::RopeEntity::kRope_2000);
}
// The "SetGravity" command's entities are ropes (class flag 3 gravity).
void PhysicsEntityReset1BD540(WorldObject* entity)
{
    if (entity)
        reinterpret_cast<entity::RopeEntity*>(entity)->RecloneSpline();
}
void PhysicsEntitySet1BD450(WorldObject* entity, bool flag)
{
    if (entity)
        reinterpret_cast<entity::RopeEntity*>(entity)->SetRopeObjectVisible(flag);
}
bool RenderInstanceShown(const ape::ApeRefCounted* object) { (void)object; return false; }
void RenderInstanceSetShown(ape::ApeRefCounted* object, bool shown) { (void)object; (void)shown; }
void RenderInstanceRefresh(ape::ApeRefCounted* object) { (void)object; }
void* EntitySkin(WorldObject* entity) { (void)entity; return nullptr; }
void SkinSetScript(void* skin, uint32_t script, int partIndex)
{
    if (skin)
        static_cast<components::WeaponComponent*>(static_cast<entity::EntityComponent*>(skin))->SetPointScript(script, uint32_t(partIndex));
}

void SetGlobalValue0108562C(float value) { gameplay::g_sparkRunnerRailSpeed = value; }
void EntitySetTimeScale(WorldObject* entity, float scale) { (void)entity; (void)scale; }
void GameWorldSetTimeScale(int channel, float scale, float duration, bool flag)
{
    if (g_game)
        g_game->SetTimeScale(channel, scale, duration, flag);
}
void* RenderInstanceFindMaterial(ape::ApeRefCounted* object, uint32_t materialHash) { (void)object; (void)materialHash; return nullptr; }
void* MaterialAnimData(void* material) { (void)material; return nullptr; }
void MaterialAnimSetUSpeed(void* anim, float speed) { (void)anim; (void)speed; }
void MaterialAnimSetVSpeed(void* anim, float speed) { (void)anim; (void)speed; }
void EntityRunScript(WorldObject* entity, uint32_t script) { (void)entity; (void)script; }
void WeaponSetShooting(void* weapon, bool shooting) { (void)weapon; (void)shooting; }
void GameWorldShowPrompt(WorldObject* player, const char* message, const char* buttons) { (void)player; (void)message; (void)buttons; }
void GameWorldCall482B20(bool force)
{
    if (g_game)
        g_game->ShowLevelHeadline(force);
}

void HudShowText(void* hud, const char* text, float displayTime, bool forceStart, bool flag) { (void)hud; (void)text; (void)displayTime; (void)forceStart; (void)flag; }
void HudStopByName(uint32_t hudName, bool flag, bool forceStop) { (void)hudName; (void)flag; (void)forceStop; }
void AudioStopTrackedVoice(uint32_t exclusivityGroup) { audio::StopTrackedVoice(exclusivityGroup); }
void AudioStopCategory(uint32_t category, bool flag) { audio::StopCategoryByHash(category, flag); }
void AudioStopAll() { audio::StopAllSounds(); }

void SoundVarStop(ape::ApeAnimScriptVar* var, bool flag) { (void)var; (void)flag; }
void AudioSetVoiceRegister(uint32_t voice, int32_t reg, int8_t value) { audio::SetVoiceRegister(voice, reg, value); }
void AudioSetGlobalRegister(int32_t reg, int8_t value) { audio::SetGlobalRegister(reg, value); }
// TODO(0x010AFEA4): the audio port keeps the music voice private.
uint32_t AudioMusicVoice() { return 0; }
void MusicStop(bool flag) { audio::StopMusic(flag); }
void CharacterSwapBinocucom(WorldObject* character, uint32_t componentDef) { (void)character; (void)componentDef; }
void EntitySwapInventory(WorldObject* entity, uint32_t componentDef) { (void)entity; (void)componentDef; }
void EntitySwapMarker(WorldObject* entity, uint32_t componentDef) { (void)entity; (void)componentDef; }
void EntitySwapReceptacle(WorldObject* entity, uint32_t componentDef) { (void)entity; (void)componentDef; }

void GameStateUnlockDisguise(bool value) { (void)value; }
void GameStateUnlockMovie(uint32_t movieName) { (void)movieName; }
void ObjectSetFlag45(ape::ApeRefCounted* object, uint8_t value) { (void)object; (void)value; }
ape::ApeRefCounted* ObjectFirstChild(ape::ApeRefCounted* object) { (void)object; return nullptr; }
ape::ApeRefCounted* ObjectNextSibling(ape::ApeRefCounted* object) { (void)object; return nullptr; }

void SequenceAddMixState(float crossfade, bool activate, const audio::MixState* mixState) { (void)crossfade; (void)activate; (void)mixState; }
void SequenceAddPostEvent(uint32_t group, uint32_t event, uint32_t data) { (void)group; (void)event; (void)data; }
void SequenceAddCameraRelease(float time, ape::ApeAnimScriptInstance* instance, bool wait) { (void)time; (void)instance; (void)wait; }
void SequenceAddCameraShake(uint32_t entity, const SequenceShakeParams& params, bool wait) { (void)entity; (void)params; (void)wait; }
void SequenceAddMoveToPoint(uint32_t entity, WorldObject* point, bool wait) { (void)entity; (void)point; (void)wait; }
void SequenceAddAttach(uint32_t parentEntity, uint32_t childEntity) { (void)parentEntity; (void)childEntity; }

void SequenceAddEnableComponent(uint32_t entity, uint32_t component, bool enable) { (void)entity; (void)component; (void)enable; }
void SequenceAddEnablePhysics(uint32_t entity, bool enable, bool flag) { (void)entity; (void)enable; (void)flag; }
void SequenceAddPlayerControl(bool enable, bool reset) { (void)enable; (void)reset; }
void SequenceAddEndSequence() {}
void SequenceEnd() {}
void SequenceAddPlayAnimation(uint32_t entity, uint32_t state, bool flag14, bool flag15) { (void)entity; (void)state; (void)flag14; (void)flag15; }
void SequenceAddSuppressAudio(uint32_t entity, bool suppress) { (void)entity; (void)suppress; }
void SequenceAddColorFilter(float start, float end, float duration, int32_t value, bool flag, bool wait) { (void)start; (void)end; (void)duration; (void)value; (void)flag; (void)wait; }
void SequenceAddDepthOfField(float value0, float value1, float duration, float value3, bool flag, bool wait) { (void)value0; (void)value1; (void)duration; (void)value3; (void)flag; (void)wait; }

void SequenceAddEnableSpawner(uint32_t spawner, bool enable, bool disable, bool flag12, bool flag13,
                              bool reset, bool flag15)
{
    (void)spawner; (void)enable; (void)disable; (void)flag12; (void)flag13; (void)reset; (void)flag15;
}
void SequenceAddEnableSpawnerGroup(uint32_t group, bool enable, bool disable, bool flag12, bool reset,
                                   bool flag14)
{
    (void)group; (void)enable; (void)disable; (void)flag12; (void)reset; (void)flag14;
}
void SequenceAddEnqueueStream(audio::SoundName* sound, uint32_t exclusivityGroup, int32_t priority,
                              bool flag20, bool wait, bool flag22)
{
    (void)sound; (void)exclusivityGroup; (void)priority; (void)flag20; (void)wait; (void)flag22;
}

void SequenceAddFocusPull(uint32_t target, const float values[7], int32_t iterations, bool flag30, bool wait, bool flag32) { (void)target; (void)values; (void)iterations; (void)flag30; (void)wait; (void)flag32; }
void SequenceAddShoot(uint32_t shooter, uint32_t target, uint32_t hash, int32_t index, bool flag) { (void)shooter; (void)target; (void)hash; (void)index; (void)flag; }
void SequenceAddCameraWeight(float weight, float duration, float exponent) { (void)weight; (void)duration; (void)exponent; }
void SequenceAddJumpTo(uint32_t entity, WorldObject* point, uint32_t anim, bool flag, bool wait) { (void)entity; (void)point; (void)anim; (void)flag; (void)wait; }
void SequenceAddRemoveEntity(uint32_t entity, bool flag) { (void)entity; (void)flag; }
void SequenceAddLookAt(float duration, float value, float fov, uint32_t entity, uint32_t target, uint32_t entity2, uint32_t target2)
{
    gameplay::AddSequenceCommand(new gameplay::SeqLookAtCommand(duration, value, fov, entity, target, entity2, target2));
}
void* FindLevelSpline(uint32_t splineName) { (void)splineName; return nullptr; }
void SequenceAddMoveAlong(uint32_t entity, void* spline, uint32_t anim, float startOffset, float speed, bool forward, bool sprint, bool wait) { (void)entity; (void)spline; (void)anim; (void)startOffset; (void)speed; (void)forward; (void)sprint; (void)wait; }
void SequenceAddMoveCamera(float fov, float value18, float value1C, float moveTime, float value28, uint32_t startPoint, uint32_t endPoint, uint32_t lookPoint)
{
    gameplay::AddSequenceCommand(new gameplay::SeqMoveCameraCommand(fov, value18, value1C, moveTime, value28,
                                                                    startPoint, endPoint, lookPoint));
}

void SequenceAddHudCounter(bool pause) { (void)pause; }
void SequenceAddPauseEntities(bool pause) { (void)pause; }
void SequenceAddShowHud(bool pause) { (void)pause; }
void SequenceAddPauseHavok(bool pause) { (void)pause; }
void SequenceAddHudElement(bool wait) { (void)wait; }
void SequenceAddMessageBox(const char* name, const float scale[2], const float offset[2], bool wait) { (void)name; (void)scale; (void)offset; (void)wait; }

void SequenceAddScreenTint(float duration, const ape::xml::Color8& start, const ape::xml::Color8& end, ape::ApeAnimScriptInstance* instance, bool flag, bool wait) { (void)duration; (void)start; (void)end; (void)instance; (void)flag; (void)wait; }
void SequenceAddWaitForButton(float waitTime, int32_t playerNum, uint32_t button, uint32_t hash, uint32_t failEvent) { (void)waitTime; (void)playerNum; (void)button; (void)hash; (void)failEvent; }
void SequenceAddTransitionPrompt(int32_t playerNum) { (void)playerNum; }
void SequenceAddArcQte(float value, float arcAngle, float lookTime, int32_t playerNum)
{
    gameplay::AddSequenceCommand(new gameplay::SeqArcQteCommand(value, arcAngle, lookTime, playerNum));
}
void SequenceAddParisChaseQte(uint32_t hash, bool flag10, bool flag11)
{
    gameplay::AddSequenceCommand(new gameplay::SeqParisChaseQteCommand(hash, flag10, flag11));
}
void SequenceAddSpawnEntity(void* def, const char* entityName, WorldObject* point, uint32_t hash60, uint32_t part,
                            const ape::Vec3& offsetPos, const ape::Vec3& offsetRot, const bool flags[6])
{
    gameplay::AddSequenceCommand(new gameplay::SeqSpawnEntityCommand(static_cast<entity::EntityDef*>(def), entityName,
                                                                     point, hash60, part, offsetPos, offsetRot, flags));
}
void SequenceAddActorQte(int32_t player, uint32_t button, float value28, float value2C, float value30, float value34,
                         const SequenceQteActor* actors, size_t actorCount)
{
    std::vector<gameplay::SeqActorQteCommand::Actor> list(actorCount);
    for (size_t i = 0; i < actorCount; ++i) {
        list[i].entityName = actors[i].entity;
        list[i].clip = actors[i].clip;
        list[i].restClip = actors[i].restClip;
    }
    gameplay::AddSequenceCommand(new gameplay::SeqActorQteCommand(value28, value2C, value30, value34, player, button,
                                                                  list.data(), list.size()));
}
void SequenceAddEnableScriptedEntities(bool enabled) { (void)enabled; }
void SequenceAddMinigameControl(const bool flags[6]) { (void)flags; }
void SequenceAddHudType(uint32_t type, bool visible, bool force, uint32_t left, uint32_t right, bool wait, bool flag)
{
    // NOTE: the script command's +0x20 flag and +0x18 entity hash are never
    // read from the XML, so they are always clear.
    gameplay::AddSequenceCommand(
        new gameplay::SeqHudTypeCommand(type, visible, force, left, right, wait, flag, false, 0));
}

void SequenceAddTimeLimit(float limit) { (void)limit; }
void SequenceAddCutsceneFlag(bool skippable) { (void)skippable; }
void SequenceAddSetEntityUpdate(uint32_t entity, bool update) { (void)entity; (void)update; }
void SequenceAddEnablePart(ape::ApeRefCounted*, uint32_t, bool, bool) {}
void SequenceAddSetEntityVisible(uint32_t entity, uint32_t child, bool visible, bool recursive, bool flag16, bool processComponents, bool flag18) { (void)entity; (void)child; (void)visible; (void)recursive; (void)flag16; (void)processComponents; (void)flag18; }
void SequenceAddEmitterParam(uint32_t entity, int32_t value) { (void)entity; (void)value; }
void SequenceAddLetterbox(bool visible, bool wait) { (void)visible; (void)wait; }
void SequenceAddSetMusic(audio::SoundName* music, bool flag18, bool flag19) { (void)music; (void)flag18; (void)flag19; }
void SequenceAddPauseAi(bool allowed) { (void)allowed; }
void SequenceAddPausePlayer(bool allowed) { (void)allowed; }

void SequenceAddStartAnimation(uint32_t entity, uint32_t state, bool recursive) { (void)entity; (void)state; (void)recursive; }
void SequenceAddGroupVolume(float volume, uint32_t channel) { (void)volume; (void)channel; }
void SequenceAddLevelHeadline() {}
void SequenceAddStopSound(uint32_t soundGroup, uint32_t exclusivityGroup, bool flag) { (void)soundGroup; (void)exclusivityGroup; (void)flag; }
void SequenceAddStopMusic(bool flag) { (void)flag; }
void SequenceAddSwapAnimSet(uint32_t entity, uint32_t def, bool flag14, bool flag15, bool wait) { (void)entity; (void)def; (void)flag14; (void)flag15; (void)wait; }
void SequenceAddWaitForSound(uint32_t group, uint32_t exclusivityGroup) { (void)group; (void)exclusivityGroup; }
void SequenceAddScreenFade(float distance, float ramp, float minValue, float fadeTime, bool enable) { (void)distance; (void)ramp; (void)minValue; (void)fadeTime; (void)enable; }

} // namespace levels
} // namespace sly
