// openTIT - Game services of the later script commands (ScriptServices.h).
#include "sly/levels/ScriptServices.h"
#include "ape/core/ApeString.h"
#include "sly/levels/LevelServices.h"

#include <vector>

#include "agl/AglParticleProps.h"
#include "agl/AglResources.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeInstances.h"
#include "ape/xml/ApeXml.h"
#include "sly/components/Binocucom.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/ControlComponents.h"
#include "sly/components/RadarComponent.h"
#include "sly/components/SplineFollower.h"
#include "sly/components/WeaponComponent.h"
#include "sly/entity/Abilities.h"
#include "sly/entity/ActorEntities.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/PropEntities.h"
#include "sly/entity/RopeEntity.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/WorldObjectView.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/GameMessages.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/game/PlayerAbilities.h"
#include "sly/game/SlyGame.h"
#include "sly/game/Upgrades.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudMap.h"
#include "sly/gameplay/MinigameClasses.h"
#include "sly/gameplay/SequenceCommands.h"
#include "sly/gameplay/SequenceCommands2.h"
#include "sly/gameplay/SequenceCommands3.h"
#include "sly/gameplay/SequenceUiCommands.h"
#include "sly/gameplay/Sequencer.h"
#include "sly/levels/ai/AIBehaviours.h"
#include "sly/levels/script/ScriptVars.h"
#include "sly/objects/HoverVehicle.h"

namespace sly {
namespace levels {

namespace {

entity::Character* AsCharacter(WorldObject* object) { return static_cast<entity::Character*>(AsEntity(object)); }
entity::ScriptedEntity* AsScripted(WorldObject* object)
{
    return static_cast<entity::ScriptedEntity*>(AsEntity(object));
}

// The player's pad controller, when it is the one in charge.
components::ControlPlayerComponent* PlayerControl(WorldObject* player)
{
    return player ? dynamic_cast<components::ControlPlayerComponent*>(AsCharacter(player)->field_17C) : nullptr;
}

ape::world::ApeRenderObj* AsGeometry(ape::ApeRefCounted* object)
{
    return dynamic_cast<ape::world::ApeGeomInstance*>(object);
}
const ape::world::ApeRenderObj* AsGeometry(const ape::ApeRefCounted* object)
{
    return dynamic_cast<const ape::world::ApeGeomInstance*>(object);
}

// The job manager's running countdown goal (+0x50).
goals::GoalTimer* RunningTimer()
{
    game::JobManager* manager = game::GetJobManager();
    return manager ? static_cast<goals::GoalTimer*>(manager->timerGoal) : nullptr;
}

// The profile a player block refers to (its byte +0x1070).
game::PlayerProfileRef PlayerProfile(int playerIndex)
{
    game::PlayerProfileRef ref;
    ref.profile = g_game ? uint8_t(g_game->Player(playerIndex).index) : 0;
    return ref;
}

} // namespace

// Player block `index`'s character (inlined player block read in the original).
WorldObject* PlayerEntityByIndex(int index) { return reinterpret_cast<WorldObject*>(entity::PlayerEntity(index)); }
void PlayerEnableAllButtons(WorldObject* player, bool enable)
{
    if (components::ControlPlayerComponent* control = PlayerControl(player))
        control->EnableAllActions(enable);
}
void PlayerEnableButton(WorldObject* player, uint32_t button, bool enable)
{
    if (components::ControlPlayerComponent* control = PlayerControl(player))
        control->EnableAction(button, enable);
}
void PlayerSetControlEnabled(WorldObject* player, bool enable)
{
    entity::Entity* entity = AsEntity(player);
    if (entity->HasTypeBit(3)) {
        uint8_t& flags = static_cast<entity::Character*>(entity)->flags3C8;
        flags = uint8_t(enable ? (flags | entity::Character::kFlag3C8_Bit7) : (flags & ~entity::Character::kFlag3C8_Bit7));
    } else if (entity->typeBits[2] & 0x400u) {
        uint32_t& flags = static_cast<objects::VehicleEntity*>(entity)->vehicleFlags;
        constexpr uint32_t kFlag = objects::VehicleEntity::kVehicle_ShowHelp;
        flags = enable ? (flags | kFlag) : (flags & ~kFlag);
    }
}
void EntityVirtualCommand(WorldObject* entity, int a, int b)
{
    AsEntity(entity)->SetState(uint32_t(a), b);
}

void GameWorldResumeObject12847C()
{
    if (g_game)
        g_game->CompleteReturnTreasure();
}
void GameStateSetPauseFlag(bool value)
{
    if (goals::GoalTimer* timer = RunningTimer())
        timer->paused = value;
}
void GameWorldShowOverlay(const char* name, const float scale[2], const float offset[2])
{
    if (g_game)
        g_game->ShowMessageBox(name, scale, offset);
}

void ScreenColorFade(const ape::xml::Color8& start, const ape::xml::Color8& end, float duration, bool flag)
{
    if (g_game)
        g_game->screenFade.Start(duration, start, end, flag, false);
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
void EntityRegisterListener(WorldObject* entity, uint32_t group, bool flag)
{
    RegisterListener(AsEntity(entity), group, flag);
}
void* EntityTargetingGadget(WorldObject* entity)
{
    return components::EntityRadar(reinterpret_cast<entity::Entity*>(entity));
}
void GadgetSetTarget(void* gadget, WorldObject* target)
{
    if (gadget)
        static_cast<components::RadarComponent*>(gadget)->RemoveMarker(target);
}

bool EntityHasClassFlag2(const WorldObject* entity, uint32_t mask)
{
    return entity && (AsEntity(entity)->typeBits[2] & mask) != 0;
}
void CharacterReset1F4460(WorldObject* character)
{
    static_cast<entity::TweenActor*>(AsEntity(character))->PutAwayProps();
}
void CharacterReset1ED9D4(WorldObject* character)
{
    static_cast<entity::TweenActor*>(AsEntity(character))->ReleaseAllOwned();
}
void SetGameWorldFlag2D(uint8_t mask, bool value)
{
    if (g_game)
        g_game->flags2D = uint8_t(value ? (g_game->flags2D | mask) : (g_game->flags2D & ~mask));
}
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
void SetGlobalRate010592F4(float rate)
{
    components::BinocucomComponent::SetPowerRate(rate);
}
bool ObjectIsRenderInstance(const ape::ApeRefCounted* object)
{
    return AsGeometry(object) != nullptr;
}
void RenderInstanceSetAlpha(ape::ApeRefCounted* object, uint8_t alpha, bool flag)
{
    AsSceneObject(object)->VirtualSlot13(alpha, flag);
}
int CharacterFindAbility(uint32_t abilityName)
{
    return entity::FindAbility(abilityName);
}
void CharacterSetAbilityBlocked(WorldObject* character, int ability, bool blocked)
{
    AsCharacter(character)->SetAbilityBlocked(ability, blocked);
}
void CharacterSetAbilityEnabled(WorldObject* character, int ability, bool enabled)
{
    uint8_t& state = AsCharacter(character)->abilities.state[ability];
    state = uint8_t(enabled ? (state | entity::kAbility_Available) : (state & ~entity::kAbility_Available));
}
void CharacterRestoreDefaultController(WorldObject* character)
{
    AsCharacter(character)->field_17C = AsCharacter(character)->controller;
}
void CharacterResetController(WorldObject* character)
{
    AsCharacter(character)->UseAIController();
}
void CharacterEnableController(WorldObject* character, bool enable)
{
    if (entity::EntityComponent* controller = AsCharacter(character)->field_17C)
        controller->SetOption(enable);
}

void* EntityFindComponent(WorldObject* entity, uint32_t componentId)
{
    return entity ? AsEntity(entity)->FindComponentById(componentId) : nullptr;
}
int ComponentKind(const void* component)
{
    return int(static_cast<const entity::EntityComponent*>(component)->type);
}
void ScriptComponentSetScript(void* component, uint32_t script)
{
    static_cast<entity::InteractionComponent*>(component)->SetScript(script);
}
void ComponentSetVisible(void* component, bool visible, bool flag)
{
    static_cast<entity::EntityComponent*>(component)->SetVisibleFromOwner(visible, flag);
}
const char* EntityDefNameString(WorldObject* entity)
{
    return entity && AsEntity(entity)->def ? AsEntity(entity)->def->name : nullptr;
}
const char* EntityNameString(WorldObject* entity)
{
    return entity ? AsEntity(entity)->GetDebugName() : nullptr;
}
void ControllerRumble(int controllerIndex, float strength, float duration)
{
    if (controllerIndex >= 0 && controllerIndex < kLocalPlayerCount)
        GetAppRuntime().players[controllerIndex].Rumble(strength, duration);
}
void TextFieldApplyVar(TextField* text, ape::ApeAnimScriptVar* var)
{
    CopyScriptVarToBinding(*text, var);
}
void TextDisplayShowMessage(const TextField& text)
{
    if (game::JobManager* manager = game::GetJobManager(); manager && manager->instance)
        manager->instance->StoreText(text);
}
void GameStateSetLimit(float limit)
{
    if (goals::GoalTimer* timer = RunningTimer())
        timer->remaining = limit;
}
WorldObject* PlayerCharacterSlot(int index)
{
    return g_game ? ToWorldObject(g_game->pausedEntities[index]) : nullptr;
}
void CharacterSetTimer(WorldObject* character, float time, bool forceDisplay, bool flag)
{
    entity::Character* c = AsCharacter(character);
    c->promptTime = time;
    c->promptsForced = forceDisplay;
    c->promptsHidden = flag;
    c->ShowHudPrompts(true);
}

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
void EntitySetFlags64(WorldObject* entity, uint64_t mask, bool set)
{
    AsEntity(entity)->SetClassBit(mask, set);
}
void EntityVirtualSwitch44(WorldObject* entity, bool value)
{
    AsEntity(entity)->SetActive(value);
}
void EntityVirtualSwitch54(WorldObject* entity, bool value)
{
    AsEntity(entity)->SetFlag20(value);
}
void* EntityBrain(WorldObject* entity)
{
    return entity ? AsEntity(entity)->listener : nullptr;
}
void MsDecibelSetRange(void* brain, uint32_t point0, uint32_t point1)
{
    if (auto* boss = dynamic_cast<ai::MsDecibelAI*>(static_cast<entity::EntityListener*>(brain)))
        boss->SetSplineStretch(point0, point1);
}

float EntityMaxHealth(WorldObject* entity)
{
    return AsScripted(entity)->maxHealth;
}
void EntitySetHealth(WorldObject* entity, float health)
{
    AsScripted(entity)->health = health;
}
void EntityHeal(WorldObject* entity, float amount)
{
    AsScripted(entity)->AddHealth(amount);
}
void EntityClearStatus(WorldObject* entity, uint32_t mask)
{
    AsScripted(entity)->stateFlags &= ~mask;
}
void GameWorldSetValue48C82C(float value)
{
    SetLodYInfluence(value);
}
void GameWorldResetValue48C840()
{
    if (g_game)
        ApplyLevelLodYInfluence(*g_game);
}
void* FindObject35B908()
{
    constexpr uint32_t kQuickMenuElement = ape::NameHash("MapMenu");  // 0x00F64D48
    return hud::FindType10000(kQuickMenuElement);
}
void Object35B908SetFlag(void* object, bool value)
{
    uint32_t& flags = static_cast<hud::HudType10000*>(static_cast<hud::HudObject*>(object))->mapFlags;
    flags = value ? (flags | (1u << 20)) : (flags & ~(1u << 20));
}
void* EntityInteraction(WorldObject* entity)
{
    return entity ? entity::EntityComponent03(AsEntity(entity)) : nullptr;
}
void InteractionSetEnabled(void* interaction, bool enabled)
{
    // The entity's combat component (type 3).
    uint32_t& word =
        static_cast<components::CombatComponent*>(static_cast<entity::EntityComponent*>(interaction))->field_28;
    constexpr uint32_t kFlag = components::CombatComponent::kWord_12;
    word = enabled ? (word | kFlag) : (word & ~kFlag);
}
void EntitySetStateFlag(WorldObject* entity, uint32_t flag, bool value, bool extra)
{
    AsEntity(entity)->SetClassBits(flag, value, extra);
}
WorldObject* PointInstanceFromObject(ape::ApeRefCounted* object)
{
    ape::world::ApeObj* sceneObject = AsSceneObject(object);
    return sceneObject && sceneObject->GetType() == ape::world::kObjType_PointInstance ? ToWorldObject(sceneObject)
                                                                                        : nullptr;
}
void PlayerSetLeash(WorldObject* player, float radiusSquared, float duration, WorldObject* point)
{
    static_cast<objects::HoverVehicle*>(AsEntity(player))
        ->SetLeash(radiusSquared, duration, AsSceneObject(point)->GetWorldPosition());
}
void PlayerSetLeashEnabled(WorldObject* player, bool enabled)
{
    static_cast<objects::HoverVehicle*>(AsEntity(player))->SetLeashEnabled(enabled);
}
uint32_t RenderInstanceLightGroupMask(const ape::ApeRefCounted* object)
{
    const ape::world::ApeRenderObj* instance = AsGeometry(object);
    return instance ? instance->m_lightGroupMask : 0;
}
void RenderInstanceSetLightGroupMask(ape::ApeRefCounted* object, uint32_t mask)
{
    if (ape::world::ApeRenderObj* instance = AsGeometry(object))
        instance->SetLightGroupMask(mask);
}
void BinocucomSetPower2(float power) { components::BinocucomComponent::SetPowerMax(power); }

void MusicPlay(audio::SoundName* music, bool flag18, bool flag19)
{
    audio::SetPendingMusic(music, flag18, flag19);
}
void MusicSetRegister(int registerIndex, float value, float time)
{
    audio::FadeBusVolume(uint32_t(registerIndex), value, time);
}
void EntitySetStatusBits(WorldObject* entity, uint32_t mask, bool set)
{
    uint32_t& flags = AsScripted(entity)->stateFlags;
    flags = set ? (flags | mask) : (flags & ~mask);
}
void EntitySetOutline(WorldObject* entity, const ape::xml::Color8& color, float thickness)
{
    const uint8_t rgba[4] = {color.r, color.g, color.b, color.a};
    AsEntity(entity)->SetTint(thickness, rgba, true);
}
void ObjectSetOutline(ape::ApeRefCounted* object, const ape::xml::Color8& color, float thickness)
{
    const uint8_t rgba[4] = {color.r, color.g, color.b, color.a};
    entity::ObjectSetTint(thickness, AsSceneObject(object), rgba);
}
void GameWorldSetPlayerEntity(int playerIndex, uint32_t entityDef, bool flag)
{
    if (g_game)
        g_game->SwitchPlayerCharacter(uint32_t(playerIndex), entityDef, nullptr, flag, false, false, false);
}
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
void ProfileSetAbilityBlocked(int playerIndex, int ability, bool blocked)
{
    PlayerProfile(playerIndex).SetAbilityBlocked(uint32_t(ability), blocked);
}
void ProfileSetAbilityEnabled(int playerIndex, int ability, bool enabled)
{
    PlayerProfile(playerIndex).SetAbilityOwned(uint32_t(ability), enabled);
}
void LockableSetLocked(WorldObject* entity, bool flag, bool value)
{
    static_cast<entity::PushBlock*>(AsEntity(entity))->SetLocked(flag, value);
}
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
bool RenderInstanceShown(const ape::ApeRefCounted* object)
{
    const ape::world::ApeRenderObj* instance = AsGeometry(object);
    return instance && (instance->m_flags142 & 0x80) != 0;
}
void RenderInstanceSetShown(ape::ApeRefCounted* object, bool shown)
{
    if (ape::world::ApeRenderObj* instance = AsGeometry(object))
        instance->m_flags142 = uint8_t(shown ? (instance->m_flags142 | 0x80) : (instance->m_flags142 & ~0x80));
}
void RenderInstanceRefresh(ape::ApeRefCounted* object)
{
    if (ape::world::ApeObj* sceneObject = AsSceneObject(object))
        sceneObject->OnBoundsChanged();
}
void* EntitySkin(WorldObject* entity)
{
    return entity ? entity::EntitySkin(AsEntity(entity)) : nullptr;
}
void SkinSetScript(void* skin, uint32_t script, int partIndex)
{
    if (skin)
        static_cast<components::WeaponComponent*>(static_cast<entity::EntityComponent*>(skin))->SetPointScript(script, uint32_t(partIndex));
}

void SetGlobalValue0108562C(float value) { gameplay::g_sparkRunnerRailSpeed = value; }
void EntitySetTimeScale(WorldObject* entity, float scale)
{
    // NOTE: Entity calls its time scale the cull distance.
    AsEntity(entity)->SetCullDistance(scale, false);
}
void GameWorldSetTimeScale(int channel, float scale, float duration, bool flag)
{
    if (g_game)
        g_game->SetTimeScale(channel, scale, duration, flag);
}
void* RenderInstanceFindMaterial(ape::ApeRefCounted* object, uint32_t materialHash)
{
    return FindMaterialInHierarchy(AsSceneObject(object), materialHash);
}
void* MaterialAnimData(void* material)
{
    return static_cast<agl::AglMaterial*>(material)->anim;
}
void MaterialAnimSetUSpeed(void* anim, float speed)
{
    static_cast<agl::AglMaterialAnim*>(anim)->u.speed = speed;
}
void MaterialAnimSetVSpeed(void* anim, float speed)
{
    static_cast<agl::AglMaterialAnim*>(anim)->v.speed = speed;
}
void EntityRunScript(WorldObject* entity, uint32_t script)
{
    AsScripted(entity)->SetScript(script);
}
void WeaponSetShooting(void* weapon, bool shooting)
{
    uint32_t& flags = static_cast<components::WeaponComponent*>(static_cast<entity::EntityComponent*>(weapon))->flags;
    constexpr uint32_t kFlag = components::WeaponComponent::kFlag_Firing;
    flags = shooting ? (flags | kFlag) : (flags & ~kFlag);
}
void GameWorldShowPrompt(WorldObject* player, const char* message, const char* buttons, bool optionA, bool optionB)
{
    if (g_game)
        g_game->ShowPrompt(AsEntity(player), message, buttons, nullptr, nullptr, nullptr, nullptr, optionA, optionB);
}
void GameWorldCall482B20(bool force)
{
    if (g_game)
        g_game->ShowLevelHeadline(force);
}

void HudShowText(void* hud, const char* text, float displayTime, bool forceStart, bool flag)
{
    static_cast<hud::HudObject*>(hud)->ShowText(displayTime, text, forceStart, flag);
}
void HudSetTextScript(void* hud, const void* script) { static_cast<hud::HudObject*>(hud)->textScript = script; }
void HudStopByName(uint32_t hudName, bool flag, bool forceStop)
{
    hud::ShowByName(hudName, flag, forceStop, false);
}
void AudioStopTrackedVoice(uint32_t exclusivityGroup) { audio::StopTrackedVoice(exclusivityGroup); }
void AudioStopCategory(uint32_t category, bool flag) { audio::StopCategoryByHash(category, flag); }
void AudioStopAll() { audio::StopAllSounds(); }

void SoundVarStop(ape::ApeAnimScriptVar* var, bool flag)
{
    auto* sound = static_cast<ScriptSoundVar*>(var);
    audio::StopVoice(sound->GetVoice(), flag);
    sound->SetVoice(0);
}
void AudioSetVoiceRegister(uint32_t voice, int32_t reg, int8_t value) { audio::SetVoiceRegister(voice, reg, value); }
void AudioSetGlobalRegister(int32_t reg, int8_t value) { audio::SetGlobalRegister(reg, value); }
uint32_t AudioMusicVoice() { return audio::MusicVoice(); }
void MusicStop(bool flag) { audio::StopMusic(flag); }
void CharacterSwapBinocucom(WorldObject* character, uint32_t componentDef)
{
    AsCharacter(character)->SetGadget(componentDef);
}
void EntitySwapInventory(WorldObject* entity, uint32_t componentDef)
{
    AsEntity(entity)->ReplaceComponent12(componentDef);
}
void EntitySwapMarker(WorldObject* entity, uint32_t componentDef)
{
    AsEntity(entity)->ReplaceComponent1E(componentDef);
}
void EntitySwapReceptacle(WorldObject* entity, uint32_t componentDef)
{
    AsEntity(entity)->ReplaceCarryComponent(componentDef);
}

void GameStateUnlockDisguise(bool value)
{
    if (game::JobManager* manager = game::GetJobManager())
        manager->SetCurrentEpisodeFlag(value);
}
void GameStateUnlockMovie(uint32_t movieName)
{
    game::UnlockByKey(movieName);
}
void ObjectSetFlag45(ape::ApeRefCounted* object, uint8_t value)
{
    auto* emitter = dynamic_cast<ape::world::ApeEmitterInstance*>(object);
    auto* def = emitter ? static_cast<ape::world::ApeEmitterDef*>(emitter->GetDef()) : nullptr;
    if (def && def->m_particleDef)
        def->m_particleDef->field_45 = value != 0;
}
ape::ApeRefCounted* ObjectFirstChild(ape::ApeRefCounted* object)
{
    const ape::world::ApeObj* sceneObject = AsSceneObject(object);
    return sceneObject ? sceneObject->GetFirstChild() : nullptr;
}
ape::ApeRefCounted* ObjectNextSibling(ape::ApeRefCounted* object)
{
    const ape::world::ApeObj* sceneObject = AsSceneObject(object);
    return sceneObject ? sceneObject->GetNextSibling() : nullptr;
}

void SequenceAddMixState(float crossfade, bool activate, const audio::MixState* mixState)
{
    gameplay::AddSequenceCommand(new gameplay::SeqMixStateCommand(crossfade, activate, mixState));
}
void SequenceAddPostEvent(uint32_t group, uint32_t event, uint32_t data)
{
    gameplay::AddSequenceCommand(new gameplay::SeqPostMessageCommand(group, event, data));
}
void SequenceAddCameraRelease(float time, ape::ApeAnimScriptInstance* /*instance*/, bool wait)
{
    gameplay::AddSequenceCommand(new gameplay::SeqCameraReleaseCommand(time, wait));
}
void SequenceAddCameraShake(uint32_t entity, const SequenceShakeParams& params, bool wait)
{
    gameplay::AddSequenceCommand(new gameplay::SeqCameraShakeCommand(entity, ToCameraShake(params), wait));
}
void SequenceAddMoveToPoint(uint32_t entity, WorldObject* point, bool wait)
{
    gameplay::AddSequenceCommand(new gameplay::SeqCharacterAction4Command(entity, AsSceneObject(point), wait));
}
void SequenceAddAttach(uint32_t parentEntity, uint32_t childEntity)
{
    gameplay::AddSequenceCommand(new gameplay::SeqAttachCommand(parentEntity, childEntity));
}

void SequenceAddEnableComponent(uint32_t entity, uint32_t component, bool enable)
{
    gameplay::AddSequenceCommand(new gameplay::SeqEnableComponentCommand(entity, component, enable));
}
void SequenceAddEnablePhysics(uint32_t entity, bool enable, bool flag)
{
    gameplay::AddSequenceCommand(new gameplay::SeqEnablePhysicsCommand(entity, enable, flag));
}
void SequenceAddPlayerControl(bool enable, bool reset)
{
    gameplay::AddSequenceCommand(new gameplay::SeqPlayerControlCommand(enable, reset));
}
void SequenceAddEndSequence() { gameplay::AddSequenceCommand(new gameplay::SeqEndSequenceCommand()); }
void SequenceEnd() { gameplay::EndSequence(); }
void SequenceAddPlayAnimation(uint32_t entity, uint32_t state, bool flag14, bool flag15)
{
    gameplay::AddSequenceCommand(new gameplay::SeqPlayAnimationCommand(entity, state, flag14, flag15));
}
void SequenceAddSuppressAudio(uint32_t entity, bool suppress)
{
    gameplay::AddSequenceCommand(new gameplay::SeqSuppressAudioCommand(entity, suppress));
}
void SequenceAddColorFilter(float start, float end, float duration, int32_t value, bool flag, bool wait)
{
    gameplay::AddSequenceCommand(new gameplay::SeqColorFilterCommand(start, end, duration, uint32_t(value), flag, wait));
}
void SequenceAddDepthOfField(float value0, float value1, float duration, float value3, bool flag, bool wait)
{
    gameplay::AddSequenceCommand(new gameplay::SeqDepthOfFieldCommand(value0, value1, duration, value3, flag, wait));
}

void SequenceAddEnableSpawner(uint32_t spawner, bool enable, bool disable, bool flag12, bool flag13,
                              bool reset, bool flag15)
{
    gameplay::AddSequenceCommand(new gameplay::SeqHudScreenCommand(spawner, enable, disable, flag12, flag13, reset, flag15));
}
void SequenceAddEnableSpawnerGroup(uint32_t group, bool enable, bool disable, bool flag12, bool reset,
                                   bool flag14)
{
    gameplay::AddSequenceCommand(new gameplay::SeqHudLayerCommand(group, enable, disable, flag12, reset, flag14));
}
void SequenceAddEnqueueStream(audio::SoundName* sound, uint32_t exclusivityGroup, int32_t priority,
                              bool flag20, bool wait, bool flag22)
{
    gameplay::AddSequenceCommand(new gameplay::SeqEnqueueStreamCommand(sound, exclusivityGroup, uint32_t(priority), flag20, wait, flag22));
}

void SequenceAddFocusPull(uint32_t target, const float values[7], int32_t iterations, bool flag30, bool wait, bool flag32)
{
    gameplay::AddSequenceCommand(new gameplay::SeqFocusPullCommand(values, target, uint32_t(iterations), flag30, flag32, wait));
}
void SequenceAddShoot(uint32_t shooter, uint32_t target, uint32_t hash, int32_t index, bool flag)
{
    gameplay::AddSequenceCommand(new gameplay::SeqSkinAttachCommand(shooter, target, hash, uint32_t(index), flag));
}
void SequenceAddCameraWeight(float weight, float duration, float exponent)
{
    gameplay::AddSequenceCommand(new gameplay::SeqAmbientTintCommand(weight, duration, exponent));
}
void SequenceAddJumpTo(uint32_t entity, WorldObject* point, uint32_t anim, bool flag, bool wait)
{
    gameplay::AddSequenceCommand(new gameplay::SeqCharacterAction3Command(entity, AsSceneObject(point), anim, flag, wait));
}
void SequenceAddRemoveEntity(uint32_t entity, bool flag)
{
    gameplay::AddSequenceCommand(new gameplay::SeqRemoveEntityCommand(entity, flag));
}
void SequenceAddLookAt(float duration, float value, float fov, uint32_t entity, uint32_t target, uint32_t entity2, uint32_t target2)
{
    gameplay::AddSequenceCommand(new gameplay::SeqLookAtCommand(duration, value, fov, entity, target, entity2, target2));
}
void* FindLevelSpline(uint32_t splineName)
{
    return ape::world::FindObject(splineName, ape::world::kObjType_SplineInstance);
}
void SequenceAddMoveAlong(uint32_t entity, void* spline, uint32_t anim, float startOffset, float speed, bool forward, bool sprint, bool wait)
{
    gameplay::AddSequenceCommand(new gameplay::SeqCharacterAction2Command(
        startOffset, speed, entity, static_cast<ape::world::ApeObj*>(spline), anim, forward, sprint, wait));
}
void SequenceAddMoveCamera(float fov, float value18, float value1C, float moveTime, float value28, uint32_t startPoint, uint32_t endPoint, uint32_t lookPoint)
{
    gameplay::AddSequenceCommand(new gameplay::SeqMoveCameraCommand(fov, value18, value1C, moveTime, value28,
                                                                    startPoint, endPoint, lookPoint));
}

void SequenceAddHudCounter(bool pause) { gameplay::AddSequenceCommand(new gameplay::SeqHudCounterCommand(pause)); }
void SequenceAddPauseEntities(bool pause) { gameplay::AddSequenceCommand(new gameplay::SeqHideHudCommand(pause)); }
void SequenceAddShowHud(bool pause) { gameplay::AddSequenceCommand(new gameplay::SeqShowHudCommand(pause)); }
void SequenceAddPauseHavok(bool pause) { gameplay::AddSequenceCommand(new gameplay::SeqLockInputCommand(pause)); }
void SequenceAddHudElement(bool wait) { gameplay::AddSequenceCommand(new gameplay::SeqHudElementCommand(wait)); }
void SequenceAddMessageBox(const char* name, const float scale[2], const float offset[2], bool wait)
{
    gameplay::AddSequenceCommand(new gameplay::SeqMessageBoxCommand(name, scale, offset, wait));
}

void SequenceAddScreenTint(float duration, const ape::xml::Color8& start, const ape::xml::Color8& end, ape::ApeAnimScriptInstance* /*instance*/, bool flag, bool wait)
{
    const uint8_t from[4] = {start.r, start.g, start.b, start.a};
    const uint8_t to[4] = {end.r, end.g, end.b, end.a};
    gameplay::AddSequenceCommand(new gameplay::SeqExposureRampCommand(duration, from, to, flag, wait));
}
void SequenceAddWaitForButton(float waitTime, int32_t playerNum, uint32_t button, uint32_t hash, uint32_t failEvent)
{
    gameplay::AddSequenceCommand(new gameplay::SeqWaitForButtonCommand(waitTime, playerNum, button, hash, failEvent));
}
void SequenceAddTransitionPrompt(int32_t playerNum)
{
    gameplay::AddSequenceCommand(new gameplay::SeqTransitionPromptCommand(uint32_t(playerNum)));
}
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
void SequenceAddEnableScriptedEntities(bool enabled)
{
    gameplay::AddSequenceCommand(new gameplay::SeqEnableScriptedEntitiesCommand(enabled));
}
void SequenceAddMinigameControl(const bool flags[6])
{
    gameplay::AddSequenceCommand(new gameplay::SeqMinigameControlCommand(flags[0], flags[1], flags[2], flags[3], flags[4], flags[5]));
}
void SequenceAddHudType(uint32_t type, bool visible, bool force, uint32_t left, uint32_t right, bool wait, bool flag,
                        bool flag20, uint32_t entity)
{
    gameplay::AddSequenceCommand(
        new gameplay::SeqHudTypeCommand(type, visible, force, left, right, wait, flag, flag20, entity));
}

void SequenceAddTimeLimit(float limit) { gameplay::AddSequenceCommand(new gameplay::SeqHudTimerCommand(limit)); }
void SequenceAddCutsceneFlag(bool skippable)
{
    gameplay::AddSequenceCommand(new gameplay::SeqCutsceneFlagCommand(skippable));
}
void SequenceAddSetEntityUpdate(uint32_t entity, bool update)
{
    gameplay::AddSequenceCommand(new gameplay::SeqSetEntityUpdateCommand(entity, update));
}
void SequenceAddEnablePart(ape::ApeRefCounted* object, uint32_t part, bool enable, bool recursive)
{
    gameplay::AddSequenceCommand(new gameplay::SeqSetRenderFlagCommand(ToWorldObject(AsSceneObject(object)), part, enable, recursive));
}
void SequenceAddSetEntityVisible(uint32_t entity, uint32_t child, bool visible, bool recursive, bool flag16, bool processComponents, bool flag18)
{
    gameplay::AddSequenceCommand(new gameplay::SeqSetEntityVisibleCommand(entity, child, visible, recursive, flag16, processComponents, flag18));
}
void SequenceAddEmitterParam(uint32_t entity, int32_t value)
{
    gameplay::AddSequenceCommand(new gameplay::SeqEmitterParamCommand(entity, uint32_t(value)));
}
void SequenceAddLetterbox(bool visible, bool wait)
{
    gameplay::AddSequenceCommand(new gameplay::SeqLetterboxCommand(visible, wait));
}
void SequenceAddSetMusic(audio::SoundName* music, bool flag18, bool flag19)
{
    gameplay::AddSequenceCommand(new gameplay::SeqMusicCommand(music, flag18, flag19));
}
void SequenceAddPauseAi(bool allowed) { gameplay::AddSequenceCommand(new gameplay::SeqPauseAiCommand(allowed)); }
void SequenceAddPausePlayer(bool allowed)
{
    gameplay::AddSequenceCommand(new gameplay::SeqPausePlayerCommand(allowed));
}

void SequenceAddStartAnimation(uint32_t entity, uint32_t state, bool recursive)
{
    gameplay::AddSequenceCommand(new gameplay::SeqStartAnimationCommand(entity, state, recursive));
}
void SequenceAddGroupVolume(float volume, uint32_t channel)
{
    gameplay::AddSequenceCommand(new gameplay::SeqTimeScaleCommand(int(channel), volume));
}
void SequenceAddLevelHeadline() { gameplay::AddSequenceCommand(new gameplay::SeqLevelHeadlineCommand()); }
void SequenceAddStopSound(uint32_t soundGroup, uint32_t exclusivityGroup, bool flag)
{
    gameplay::AddSequenceCommand(new gameplay::SeqStopSoundCommand(soundGroup, exclusivityGroup, flag));
}
void SequenceAddStopMusic(bool flag) { gameplay::AddSequenceCommand(new gameplay::SeqStopMusicCommand(flag)); }
void SequenceAddSwapAnimSet(uint32_t entity, uint32_t def, bool flag14, bool flag15, bool wait)
{
    gameplay::AddSequenceCommand(new gameplay::SeqSwapAnimSetCommand(entity, def, flag14, flag15, wait));
}
void SequenceAddWaitForSound(uint32_t group, uint32_t exclusivityGroup)
{
    gameplay::AddSequenceCommand(new gameplay::SeqWaitForSoundCommand(group, exclusivityGroup));
}
void SequenceAddScreenFade(float distance, float ramp, float minValue, float fadeTime, bool enable)
{
    gameplay::AddSequenceCommand(new gameplay::SeqScreenFadeCommand(distance, ramp, minValue, fadeTime, enable));
}

} // namespace levels
} // namespace sly
