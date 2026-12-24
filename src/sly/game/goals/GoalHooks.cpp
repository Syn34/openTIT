// openTIT - The goal module's calls into the systems around it (see GoalHooks.h).
#include "agl/AglRenderTarget.h"
#include "ape/core/ApeString.h"
#include "ape/world/ApeObj.h"
#include "sly/components/Binocucom.h"
#include "sly/components/Components.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/entity/Awards.h"
#include "sly/entity/Character.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/GameEntityHooks.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/entity/ActorEntities.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/FileStreaming.h"
#include "sly/game/GameMessages.h"
#include "sly/game/Upgrades.h"
#include "sly/objects/Trigger.h"
#include "sly/objects/TriggerFx.h"

#include <iterator>

#include "sly/gameplay/Lasers.h"
#include "sly/game/goals/GoalHooks.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/components/RadarComponent.h"

#include "sly/game/hud/HudRadar.h"

#include "sly/game/goals/JobManager.h"
#include "sly/game/SlyGame.h"
#include "sly/gameplay/BvpFighter.h"
#include "sly/gameplay/Minigame.h"
#include "sly/gameplay/MinigameClasses.h"

namespace sly {
namespace goals {

namespace {
// A point instance of the loaded level.
ape::world::ApeObj* PointInstance(uint32_t name)
{
    return ape::world::FindObject(name, ape::world::kObjType_PointInstance);
}
} // namespace

// Jobs / job manager
uint32_t JobGoalCount(const Job* job) { return job ? job->goals.Count() : 0; }
Goal* JobGoalAt(const Job* job, uint32_t index)
{
    return job && index < job->goals.Count() ? const_cast<Job*>(job)->goals[index] : nullptr;
}
uint32_t JobGoalSaveWord(const Job* job, int slot)
{
    return job && slot >= 0 && slot < int(std::size(job->goalSaveWords)) ? job->goalSaveWords[slot] : 0;
}
void JobSetGoalSaveWord(Job* job, int slot, uint32_t value)
{
    if (job && slot >= 0 && slot < int(std::size(job->goalSaveWords)))
        job->goalSaveWords[slot] = value;
}
int JobTakeGoalSaveSlot(Job* job)
{
    if (!job)
        return 0;
    const uint32_t slot = job->jobStateBits >> 20;
    job->jobStateBits = (job->jobStateBits & 0x000FFFFFu) | ((slot + 1) << 20);
    return int(slot);
}
uint8_t JobOwnerFlag(const Job* job) { return job && job->character ? uint8_t(job->character->flags >> 24) : 0; }
bool IsGoalInLiveJob(const Goal* goal)
{
    game::JobManager* manager = game::GetJobManager();
    return manager && manager->IsGoalLive(goal);
}
void JobManagerGoalFailed(Goal* goal, uint8_t ownerFlag)
{
    if (game::JobManager* manager = game::GetJobManager())
        manager->OnGoalFailed(goal, ownerFlag);
}
void JobManagerBeforeFailSequence()
{
    if (game::JobManager* manager = game::GetJobManager())
        manager->FlushPendingRequest();
}
Goal* JobManagerTrackedGoal()
{
    game::JobManager* manager = game::GetJobManager();
    return manager ? manager->trackedGoal : nullptr;
}
Goal* JobManagerGoalAfterTracked()
{
    game::JobManager* manager = game::GetJobManager();
    return manager ? manager->GoalAfterTracked() : nullptr;
}
const GoalScriptBinding* JobManagerJobBindings(size_t* count)
{
    static_assert(sizeof(GoalScriptBinding) == sizeof(TextField), "a goal script binding is a text field record");
    *count = 0;
    game::JobManager* manager = game::GetJobManager();
    if (!manager || !manager->instance || manager->instance->texts.Count() == 0)
        return nullptr;
    *count = manager->instance->texts.Count();
    return reinterpret_cast<const GoalScriptBinding*>(manager->instance->texts.Data());
}
void JobManagerSetTimerGoal(Goal* goal)
{
    if (game::JobManager* manager = game::GetJobManager())
        manager->timerGoal = goal;
}
void JobManagerGroupAdvanced() { game::SetPlayersTargeting(true); }
uint16_t GameHudLockCount(SlyGame* game) { return game ? uint16_t(game->cutsceneQueue.Count()) : uint16_t(0); }
bool PlayerPosition(float out[3])
{
    out[0] = out[1] = out[2] = 0.0f;
    const void* character = PlayerCharacter(0);
    if (!character)
        return false;
    EntityPosition(character, out);
    return true;
}
void EntityPosition(const void* entity, float out[3])
{
    const ape::Vec3& at = static_cast<const entity::Entity*>(entity)->Position();
    out[0] = at.x;
    out[1] = at.y;
    out[2] = at.z;
}

// Sequences and scripts
void SequenceStreamRequest(uint32_t name) { game::StartStreamGroup(name); }
bool SequenceStreamRelease(uint32_t name) { return game::CancelStreamGroup(name); }
void SequenceStreamLoadNow(uint32_t name) { game::LoadStreamGroupNow(name); }
bool GameIsSequenceQueued(SlyGame* game, uint32_t name) { return game && game->IsSequenceQueued(name); }
void GameQueueSequence(SlyGame* game, uint32_t name, uint32_t library, const GoalScriptBinding* bindings,
                       size_t count, bool flag)
{
    if (game)
        game->QueueCutscene(name, library, flag, reinterpret_cast<const TextField*>(bindings), count, 0, nullptr, flag,
                            false, false);
}
void GameMarkStreamsChanged(SlyGame* game)
{
    if (game)
        game->flags2D |= 0x02;
}
void BindScriptVariables(ape::ApeAnimScriptInstance* instance, const GoalScriptBinding* bindings, size_t count)
{
    ApplyScriptBindings(instance, reinterpret_cast<const TextField*>(bindings), count, nullptr, false, false);
}

// Hint targets
void* HintFindEntity(uint32_t name) { return entity::FindEntity(name); }
bool HintEntityTargetable(const void* entity) { return (static_cast<const entity::Entity*>(entity)->typeBits[0] & 0x00400000u) != 0; }
bool HintEntityNeedsRefresh(const void* entity) { return (static_cast<const entity::Entity*>(entity)->typeBits[0] & 0x80000000u) != 0; }
void HintEntityRefresh(void* entity) { static_cast<objects::FxTrigger*>(static_cast<entity::Entity*>(entity))->RestartScript(); }
bool HintEntityInteractable(const void* entity) { return (static_cast<const entity::Entity*>(entity)->typeBits[2] & 0x2u) != 0; }
void* HintEntityInteraction(void* entity) { return entity::EntityInteraction(static_cast<entity::Entity*>(entity)); }
void* HintFindLaserGroup(uint32_t name) { return GetLaserManager() ? GetLaserManager()->FindGroup(name) : nullptr; }
void* HintFindLaser(uint32_t name) { return GetLaserManager() ? GetLaserManager()->FindLaser(name) : nullptr; }
void* HintFindLaserField(uint32_t name) { return GetLaserManager() ? GetLaserManager()->FindField(name) : nullptr; }
void HintEntitySetEnabled(void* entity, bool enable)
{
    static_cast<objects::TriggerBase*>(static_cast<entity::Entity*>(entity))->SetEnabled(enable);
}
void HintInteractableSetEnabled(void* entity, bool enable)
{
    static_cast<entity::TeleporterActor*>(static_cast<entity::Entity*>(entity))->SetEnabled(enable);
}
int HintInteractionState(const void* interaction)
{
    return static_cast<const entity::InteractionComponent*>(interaction)->state;
}
void HintInteractionSetState(void* interaction, int state)
{
    static_cast<entity::InteractionComponent*>(interaction)->SetState(state);
}
void HintLaserGroupEnable(void* group, bool enable) { static_cast<LaserGroup*>(group)->SetEnabled(enable, false, false); }
void HintLaserEnable(void* laser, bool enable) { static_cast<Laser*>(laser)->SetEnabled(enable, false, false); }
void HintLaserFieldEnable(void* field, bool enable) { static_cast<LaserField*>(field)->SetEnabled(enable, false, false); }

// Players / entities
void* PlayerCharacter(int player) { return g_game ? g_game->PlayerCharacter(player) : nullptr; }
int ObjectPlayerIndex(const void* entity) { return entity ? int8_t(static_cast<const entity::Entity*>(entity)->flags >> 24) : 0; }
bool EntityIsCharacter(const void* entity) { return static_cast<const entity::Entity*>(entity)->HasTypeBit(3); }
uint32_t EntityGroupName(const void* entity)
{
    const entity::EntityDef* def = entity ? static_cast<const entity::Entity*>(entity)->def : nullptr;
    return def ? def->nameHash : 0;
}
uint32_t EntityGroupField_C0(const void* entity)
{
    return static_cast<const entity::CharacterDef*>(static_cast<const entity::Entity*>(entity)->def)->characterName;
}
bool EntityIsSlyClass(const void* entity) { return (static_cast<const entity::Entity*>(entity)->classBits & 0x20u) != 0; }
uint8_t CharacterAbilityBits(const void* character, int ability)
{
    return static_cast<const entity::Character*>(static_cast<const entity::Entity*>(character))->abilities.state[ability];
}

void CharacterSetState(void* character, int layer, int state)
{
    static_cast<entity::Entity*>(character)->SetState(uint32_t(layer), uint8_t(state));
}
uint32_t CharacterActionButtons(void* character, uint32_t action)
{
    const auto* control = static_cast<const components::ControlComponent*>(
        static_cast<entity::Character*>(static_cast<entity::Entity*>(character))->field_17C);
    return control ? control->ButtonForAction(action) : 0;
}
const void* PlayerPad(int player) { return g_game ? &g_game->Player(player).Pad() : nullptr; }
uint32_t PadButtonsDown(const void* pad) { return pad ? static_cast<const AppPlayer*>(pad)->ButtonsPressed() : 0; }
float PadStickAxis(const void* pad, int axis)
{
    return pad ? static_cast<const AppPlayer*>(pad)->GetAnalog(uint32_t(axis)) : 0.0f;
}
float BinocucomPowerLevel() { return components::BinocucomComponent::Power(); }
GoalMarker& GoalAddEntityMarker(GoalMarkerList* list, void* entity, const ape::Vec3& offset, uint32_t kind,
                                uint32_t markerDef, uint32_t flags78)
{
    GoalMarker marker;
    marker.entity = entity;
    marker.position[0] = offset.x;
    marker.position[1] = offset.y;
    marker.position[2] = offset.z;
    marker.kind = kind;
    marker.field_28 = markerDef;
    marker.flags78 = 0x80000000u | flags78;
    list->markers.PushBack(marker);
    return list->markers[list->markers.Count() - 1];
}
uint32_t ReadMarkerOptions(ape::xml::XmlElement* xml)
{
    // NOTE: the names of the three "always shown" attributes are unknown.
    constexpr uint32_t kAttr_MarkerAndArrowAlwaysShown = 0x3B66FD69u;
    constexpr struct { uint32_t attribute; uint32_t bit; } kOptions[] = {
        {ape::NameHash("HideMarker"), components::kMarkerHidden},
        {ape::NameHash("HideMarkerFooter"), components::kMarkerNoFooter},
        {ape::NameHash("HideArrow"), components::kMarkerNoArrow},
        {ape::NameHash("HideRadarBlip"), components::kMarkerNoRadarBlip},
        {0x04656B91u, components::kMarkerAlwaysShown},
        {0x310F51B2u, components::kMarkerArrowAlwaysShown},
    };
    uint32_t bits = 0;
    for (const auto& option : kOptions) {
        bool on = false;
        xml->GetBool(option.attribute, &on, false);
        if (on)
            bits |= option.bit;
    }
    bool both = false;
    xml->GetBool(kAttr_MarkerAndArrowAlwaysShown, &both, false);
    if (both)
        bits |= components::kMarkerAlwaysShown | components::kMarkerArrowAlwaysShown;
    return bits;
}
uint32_t ShiftedMarkerOptions(uint32_t options)
{
    const uint32_t kept = components::kMarkerAlwaysShown | components::kMarkerHidden |
                          components::kMarkerNoFooter | components::kMarkerNoArrow;
    return (options & kept) |
           ((options & components::kMarkerArrowAlwaysShown) ? components::kMarkerNoRadarBlip : 0u);
}
uint32_t GoalMarkerBits(const Goal& goal)
{
    return (goal.field_8B4 ? 1u << 23 : 0u) | (goal.field_8B5 ? 1u << 22 : 0u);
}
void* GoalFindEntity(uint32_t name) { return entity::FindEntity(name); }
void* EntityFindDescendant(void* entity, uint32_t name) { return static_cast<entity::Entity*>(entity)->FindDescendant(name); }

bool GoalEntityAlive(const void* entity) { return static_cast<const entity::Entity*>(entity)->IsAlive(); }
float GoalEntityHealth(const void* entity) { return static_cast<const entity::ScriptedEntity*>(static_cast<const entity::Entity*>(entity))->health; }
float GoalEntityMaxHealth(const void* entity)
{
    return static_cast<const entity::ScriptedEntity*>(static_cast<const entity::Entity*>(entity))->maxHealth;
}
bool GoalEntityIsActor(const void* entity) { return static_cast<const entity::Entity*>(entity)->HasTypeBit(1); }
namespace {
components::RadarComponent* JobOwnerRadar(const Job* job)
{
    return components::EntityRadar(static_cast<entity::Entity*>(JobOwnerCharacter(job)));
}
} // namespace

void JobOwnerUntarget(const Job* job, uint32_t entityName)
{
    if (components::RadarComponent* radar = JobOwnerRadar(job))
        radar->RemovePathsFor(entityName);
}
void JobOwnerAddTarget(const Job* job, void* entity)
{
    components::RadarComponent* radar = JobOwnerRadar(job);
    GoalMarker* marker = radar ? radar->AddMarker() : nullptr;
    if (!marker)
        return;
    marker->entity = entity;
    marker->position[0] = marker->position[1] = marker->position[2] = 0.0f;
    marker->kind = 1;
    marker->field_28 = ape::NameHash("MurrayGoalMarker");  // NOTE: marker definition, name unknown
    marker->flags78 &= ~(components::kMarkerAlwaysShown | components::kMarkerHidden | components::kMarkerNoArrow |
                         components::kMarkerArrowAlwaysShown);
    marker->flags78 |= components::kMarkerNoFooter;
}
void JobOwnerRemoveTarget(const Job* job, void* entity)
{
    if (components::RadarComponent* radar = JobOwnerRadar(job))
        radar->RemoveMarker(entity);
}
void GoalReportStat(void* object, uint32_t category, uint32_t stat, int amount)
{
    PostToListeners(static_cast<entity::Entity*>(object), category, stat, uint32_t(amount));
}
void GoalListenTo(Goal* goal, uint32_t group) { RegisterListener(static_cast<GameEventListener*>(goal), group, false); }
void GoalStopListening(Goal* goal) { UnregisterListener(static_cast<GameEventListener*>(goal), false); }
// The helper appears at a point instance of the level.
void* SpawnMousetrapHelper()
{
    constexpr uint32_t kDef_Helper = ape::NameHash("ENFireBulbBoat");  // NOTE: definition and
    constexpr uint32_t kPoint_Helper = 0x9155EF4Cu;   // point names unknown
    entity::EntityPlacement placement;
    entity::Entity* helper = entity::SpawnEntity(kDef_Helper, placement);
    if (!helper)
        return nullptr;
    if (const ape::world::ApeObj* point = PointInstance(kPoint_Helper))
        helper->SetTransform(point->GetWorld());
    return helper;
}
void* GoalEntityParent(const void* entity) { return static_cast<const entity::Entity*>(entity)->attachParent; }
// Triggers are not marked while they are switched off.
bool GoalEntityMarkerSuppressed(const void* entity)
{
    const auto* object = static_cast<const entity::Entity*>(entity);
    return (object->typeBits[0] & 0x00400000u) && !static_cast<const objects::TriggerBase*>(object)->IsEnabled();
}
bool GoalEntityAllowsMarker(const void* entity) { return ((static_cast<const entity::Entity*>(entity)->classBits >> 35) & 1) != 0; }
void HudSetFollowWarning(bool on)
{
    if (hud::HudRadar* element = hud::HudRadar::FollowElement())
        element->SetAlert(on);
}
bool GoalEntityPhotographable(const void* entity) { return ((static_cast<const entity::Entity*>(entity)->classBits >> 34) & 1) != 0; }
void GoalEntityAddRef(void* entity) { ++static_cast<entity::Entity*>(entity)->interactionCount; }
void GoalEntityRelease(void* entity) { static_cast<entity::Entity*>(entity)->Release(false); }
uint32_t GoalEntityName(const void* entity) { return static_cast<const entity::Entity*>(entity)->nameHash; }
bool PlayerBinocucomActive()
{
    const auto* gadget = static_cast<const components::BinocucomComponent*>(CharacterBinocucom(PlayerCharacter(0)));
    return gadget && gadget->Mode() == 3;
}
bool GameCameraFrame(float position[3], float forward[3])
{
    position[0] = position[1] = position[2] = 0.0f;
    forward[0] = forward[1] = forward[2] = 0.0f;
    if (!g_game || !g_game->camera)
        return false;
    const ape::Matrix34& frame = g_game->camera->transform;
    position[0] = frame.translation.x;
    position[1] = frame.translation.y;
    position[2] = frame.translation.z;
    forward[0] = frame.zAxis.x;
    forward[1] = frame.zAxis.y;
    forward[2] = frame.zAxis.z;
    return true;
}
bool GameWorldToScreen(const float* position, float screen[2])
{
    screen[0] = screen[1] = 0.0f;
    if (!g_game || !g_game->mainView)
        return false;
    float point[4] = {};
    g_game->mainView->WorldToScreen(point, ape::Vec3{position[0], position[1], position[2], 0.0f});
    screen[0] = point[0];
    screen[1] = point[1];
    return true;
}
bool InteractionFlag22(const void* interaction)
{
    return (static_cast<const entity::InteractionComponent*>(interaction)->interactFlags &
            entity::InteractionComponent::kFlag_Started) != 0;
}
void* InteractionOwner(const void* interaction)
{
    return static_cast<const entity::InteractionComponent*>(interaction)->owner;
}
void InteractionTouch(void* interaction) { static_cast<entity::InteractionComponent*>(interaction)->Withdraw(); }

// HUD
void* HudFind(uint32_t name) { return hud::Find(name); }
bool HudIsShown(const void* hudObject)
{
    return (static_cast<const hud::HudObject*>(hudObject)->stateFlags & hud::HudObject::kState_Shown) != 0;
}
void HudHide(void* hudObject, bool a, bool b, bool c) { static_cast<hud::HudObject*>(hudObject)->Show(a, b, c); }
void HudSetText(void* hudObject, const char* text, bool flag)
{
    hud::SetFieldText(static_cast<hud::HudObject*>(hudObject), text, flag ? 1u : 0u);
}
void HudShowText(void* hudObject, const char* text, bool flag)
{
    static_cast<hud::HudObject*>(hudObject)->ShowText(-1.0f, text, flag, false, nullptr, nullptr);
}
// The countdown stands still while the pause element is up.
bool HudCountdownPaused()
{
    const hud::HudObject* element = hud::FindScreen(ape::NameHash("HackingWipe"));  // NOTE: element name unknown
    return element && (element->animState >> 1) != 0;
}
bool HudTimerSlotBusy()
{
    const hud::HudObject* element = hud::Find(0x0001447Bu);   // NOTE: element name unknown
    return element && element->object && hud::ObjectVisible(element->object);
}
uint32_t HudCountdownName() { return ape::NameHash("Timer"); }

// Minigames
gameplay::Minigame* GameActiveMinigame(SlyGame* game) { return game ? game->minigame : nullptr; }
void GameInstallMinigame(SlyGame* game, gameplay::Minigame* minigame) { if (game) game->SetMinigame(minigame); }
void GameEndActiveMinigame(SlyGame* game) { if (game) game->EndMinigame(); }
void MinigameStart(gameplay::Minigame* minigame) { if (minigame) minigame->Begin(); }
void MinigameCollectMarkers(gameplay::Minigame* minigame, GoalMarkerList* list)
{
    if (minigame)
        minigame->CollectMarkers(list);
}
void GoalAwardTrophy(uint32_t name) { AwardTrophyByName(name); }
// The goal script library the minigame goals pass (0x7719A548).
constexpr uint32_t kGoalScriptLibrary = 0x7719A548u;
gameplay::Minigame* CreateMinigame(MinigameKind kind, SlyGame* game, const void* config, Goal* owner)
{
    switch (kind) {
    case MinigameKind::Bartender: {
        // The bartender game also needs the goal's <SLOT> list.
        auto* goal = static_cast<GoalBartenderGame*>(owner);
        return new gameplay::BartenderMinigame(game, static_cast<const GoalBartenderGame::Config*>(config),
                                               &goal->entries, kGoalScriptLibrary, owner);
    }
    case MinigameKind::PenguinDodge:
        return new gameplay::PenguinDodgeMinigame(game, config, kGoalScriptLibrary, owner);
    case MinigameKind::PenguinPunch:
        return new gameplay::PenguinPunchMinigame(game, config, kGoalScriptLibrary, owner);
    case MinigameKind::PenguinSlingshot:
        return new gameplay::PenguinSlingshotMinigame(game, config, kGoalScriptLibrary, owner);
    case MinigameKind::PenguinSumo:
        return new gameplay::PenguinSumoMinigame(game, config, kGoalScriptLibrary, owner);
    case MinigameKind::PenguinWhack:
        return new gameplay::WhackPenguinMinigame(game, config, kGoalScriptLibrary, owner);
    case MinigameKind::PenguinBalance:
        return new gameplay::PenguinBalanceMinigame(game, config, kGoalScriptLibrary, owner);
    case MinigameKind::Fencing:
        return new gameplay::FencingMinigame(game, config, kGoalScriptLibrary, 0, owner);
    case MinigameKind::Fishing:
        return new gameplay::FishingMinigame(game, static_cast<const FishingConfig*>(config),
                                             kGoalScriptLibrary, owner);
    case MinigameKind::Qte:
        return new gameplay::QteMinigame(game, static_cast<const GoalQteGame::Config*>(config),
                                         kGoalScriptLibrary, owner);
    case MinigameKind::PenguinMontage:
        return new gameplay::PenguinMontageMinigame(
            game, static_cast<const gameplay::PenguinMontageMinigame::Desc*>(config), kGoalScriptLibrary, owner);
    case MinigameKind::BentleyVsPenelope:
        return new gameplay::BvpBattle(game, kGoalScriptLibrary, owner);
    default:
        return nullptr;
    }
}

void* JobOwnerCharacter(const Job* job) { return job ? job->character : nullptr; }
void* CharacterBinocucom(void* character)
{
    return character ? entity::EntityGadget(static_cast<entity::Entity*>(character)) : nullptr;
}
bool BinocucomViewUp(void* binocucom)
{
    return binocucom && static_cast<components::BinocucomComponent*>(binocucom)->IsVisible();
}
void BinocucomSetPhotoFilter(void* binocucom, void* filter)
{
    static_cast<components::BinocucomComponent*>(binocucom)->viewPoint = static_cast<ape::world::ApeObj*>(filter);
}
void BinocucomSetPhotoFlag(void* binocucom, bool on)
{
    static_cast<components::BinocucomComponent*>(binocucom)->SetLocked(on);
}
void* FindPhotoFilter(uint32_t name) { return PointInstance(name); }
// The ability behind +0x2C7 is blocked while the goal runs.
void CharacterSetPhotoFlag(void* character, bool on)
{
    uint8_t& state = static_cast<entity::Character*>(static_cast<entity::Entity*>(character))->abilities.state[0x37];
    state = on ? uint8_t(state | entity::kAbility_Blocked) : uint8_t(state & ~entity::kAbility_Blocked);
}
void CharacterInputMapSetBit(void* character, uint32_t bit)
{
    auto* control = static_cast<entity::Character*>(static_cast<entity::Entity*>(character))->field_17C;
    if (control)
        *static_cast<uint32_t*>(control->DataBlockA()) |= bit;
}
ape::Matrix34 GoalEntityBoneTransform(void* entity, uint32_t bone)
{
    return static_cast<entity::Entity*>(entity)->BoneTransformByName(bone, true, true);
}

} // namespace goals
} // namespace sly

namespace sly {
namespace goals {
void* FindLevelTableObject(uint32_t name) { return PointInstance(name); }
void PlayerTargeting29F428(bool value) { hud::HudRadar::SetFollowElementBlocked(value); }
void EntityComponent16Set(void* entity, bool value)
{
    if (auto* body = static_cast<components::PhysicsComponent*>(static_cast<entity::Entity*>(entity)->GetComponent00()))
        body->SetBodyEnabled(value);
}
} // namespace goals
} // namespace sly
