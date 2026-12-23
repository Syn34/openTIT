// openTIT - The world and engine API used by the gameplay systems
// (GameplayWorld.h) on top of the real entity, camera, HUD, AI and spawner
// classes.
#include "sly/gameplay/GameplayWorld.h"
#include "ape/core/ApeString.h"

#include <algorithm>
#include <iterator>
#include <vector>

#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/tuning/ApeTuning.h"
#include "ape/level/ApeGui.h"
#include "ape/level/ApeGuiScript.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeObj.h"
#include "sly/anim/AnimController.h"
#include "sly/camera/CameraModes.h"
#include "sly/components/AnimComponent.h"
#include "sly/components/Binocucom.h"
#include "sly/components/ControlComponents.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/components/ProcEyes.h"
#include "sly/entity/Character.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityDef.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/WorldObjectView.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/FxManager.h"
#include "sly/game/GameMessages.h"
#include "sly/game/GameScripts.h"
#include "sly/game/Localization.h"
#include "sly/game/SlyGame.h"
#include "sly/game/SpawnManager.h"
#include "sly/game/Subtitles.h"
#include "sly/game/WorldInterface.h"
#include "sly/game/goals/GoalTypes.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/hud/HudHideoutMenu.h"
#include "sly/game/hud/HudManager.h"
#include "sly/game/hud/HudSubtitle.h"
#include "sly/gameplay/Minigame.h"
#include "sly/gameplay/SequenceUiCommands.h"
#include "sly/levels/ai/AIController.h"
#include "sly/objects/SimpleWheeledVehicle.h"
#include "sly/objects/Trigger.h"
#include "sly/objects/WheeledVehicle.h"
#include "sly/physics/PhysicsWorld.h"

namespace sly {

extern ape::TuningFloat g_gameDarkScreenMinValue;   // sly/tuning/GameTuning.cpp

namespace gameplay {

// -- entities ----------------------------------------------------------------
uint32_t EntityNameHash(const WorldObject* entity) { return WorldObjectNameHash(entity); }
namespace {
entity::Character* AsCharacter(WorldObject* object) { return static_cast<entity::Character*>(AsEntity(object)); }
const entity::Character* AsCharacter(const WorldObject* object)
{
    return static_cast<const entity::Character*>(AsEntity(object));
}
entity::ScriptedEntity* AsActor(WorldObject* object)
{
    return static_cast<entity::ScriptedEntity*>(AsEntity(object));
}
const entity::ScriptedEntity* AsActor(const WorldObject* object)
{
    return static_cast<const entity::ScriptedEntity*>(AsEntity(object));
}
bool HasFlag(const WorldObject* object, uint32_t bit) { return object && (AsEntity(object)->flags & bit) != 0; }
void SetFlag(WorldObject* object, uint32_t bit, bool on)
{
    uint32_t& flags = AsEntity(object)->flags;
    flags = on ? (flags | bit) : (flags & ~bit);
}
// Second class word (+0xC8) of an entity.
bool HasClass2(const WorldObject* object, uint32_t mask)
{
    return object && (AsEntity(object)->typeBits[2] & mask) != 0;
}
components::AnimComponent* AnimOf(WorldObject* object)
{
    return static_cast<components::AnimComponent*>(AsEntity(object)->GetCharacterComponent());
}
components::PhysicsComponent* PhysicsOf(WorldObject* object)
{
    return static_cast<components::PhysicsComponent*>(AsEntity(object)->GetComponent00());
}
anim::AnimController* ControllerOf(const WorldObject* object)
{
    return object ? static_cast<anim::AnimController*>(AsEntity(object)->animController) : nullptr;
}
levels::ai::AIController* AiOf(WorldObject* object)
{
    return object ? dynamic_cast<levels::ai::AIController*>(AsEntity(object)->listener) : nullptr;
}
// The state machine of a scripted controller (component +0x50).
StateMachine* ActionMachine(entity::EntityComponent* controller)
{
    auto* scripted = dynamic_cast<components::ControlScriptedComponent*>(controller);
    return scripted ? &scripted->machine : nullptr;
}
void* StartAction(entity::EntityComponent* controller, int action)
{
    StateMachine* machine = ActionMachine(controller);
    if (!machine)
        return nullptr;
    machine->SetState(0, action);
    return machine->StateData(0);
}
bool ActionRunning(entity::EntityComponent* controller)
{
    const StateMachine* machine = ActionMachine(controller);
    return machine && machine->GetState(0) != 0;
}
// The controller driving a wheeled vehicle ("mount") or the simple one
// ("creature").
entity::EntityComponent* VehicleController(const WorldObject* object)
{
    if (EntityIsMount(object))
        return static_cast<const objects::WheeledVehicle*>(AsEntity(object))->controller;
    if (EntityIsCreature(object))
        return static_cast<const objects::SimpleWheeledVehicle*>(AsEntity(object))->controller;
    return nullptr;
}
camera::CameraMode* AsMode(GameCamera* camera) { return reinterpret_cast<camera::CameraMode*>(camera); }
components::BinocucomComponent* AsGadget(Binocucom* gadget)
{
    return reinterpret_cast<components::BinocucomComponent*>(gadget);
}
const components::BinocucomComponent* AsGadget(const Binocucom* gadget)
{
    return reinterpret_cast<const components::BinocucomComponent*>(gadget);
}
goals::GoalTimer* RunningTimer()
{
    game::JobManager* manager = game::GetJobManager();
    return manager ? static_cast<goals::GoalTimer*>(manager->timerGoal) : nullptr;
}
} // namespace
void EntityAddRef(WorldObject* entity)
{
    if (entity)
        AsEntity(entity)->AddRef();
}
void EntityRelease(WorldObject* entity, bool destroy)
{
    if (entity)
        AsEntity(entity)->Release(destroy);
}
bool EntityIsActor(const WorldObject* entity) { return entity && AsEntity(entity)->HasTypeBit(1); }
bool EntityIsCharacter(const WorldObject* entity) { return entity && AsEntity(entity)->HasTypeBit(3); }
bool EntityHasController(const WorldObject* entity) { return entity && AsEntity(entity)->HasTypeBit(4); }
bool EntityShowsWhenControlled(const WorldObject* entity) { return HasClass2(entity, 0x100u); }
bool EntityIsTrigger(const WorldObject* entity) { return entity && AsEntity(entity)->HasTypeBit(22); }
bool EntityIsShown(const WorldObject* entity) { return HasFlag(entity, entity::kEnt_Active); }
bool EntityHasCollision(const WorldObject* entity) { return HasFlag(entity, entity::kEnt_08); }
bool EntityIsInWorld(const WorldObject* entity) { return SpawnedIsAlive(entity); }
void EntitySetShown(WorldObject* entity, bool shown) { AsEntity(entity)->SetActive(shown); }
void EntitySetSequenceControlled(WorldObject* entity, bool controlled) { AsEntity(entity)->SetFlag1(controlled); }
void EntitySetCollision(WorldObject* entity, bool enabled) { AsEntity(entity)->SetBusyFlag(enabled); }
void EntitySetVisibility(WorldObject* entity, bool visible, bool shadows, bool children, bool effects)
{
    AsEntity(entity)->SetVisible(visible, shadows, children, effects);
}
void TriggerSetEnabled(WorldObject* trigger, bool enabled)
{
    if (trigger)
        static_cast<objects::TriggerBase*>(AsEntity(trigger))->SetEnabled(enabled);
}
void EntitySetVisibleNow(WorldObject* entity, bool visible)
{
    if (entity)
        AsEntity(entity)->SetVisibilityDeferred(visible, false);
}
void EntityDespawn(WorldObject* entity)
{
    // Killed by its own full health.
    AsActor(entity)->Kill(nullptr, 0);
}
void EntityPlayAnimation(WorldObject* entity, uint32_t animHash, bool loop)
{
    AsEntity(entity)->SetTimeScale(animHash, loop);
}
bool EntityRenderFlag12(const WorldObject* entity)
{
    const anim::AnimController* controller = ControllerOf(entity);
    return controller && (controller->flags & anim::AnimController::kFlag_AlwaysAnimate) != 0;
}
bool EntityRenderFlag10(const WorldObject* entity)
{
    const anim::AnimController* controller = ControllerOf(entity);
    return controller && (controller->flags & anim::AnimController::kFlag_DistanceLod) != 0;
}
void EntitySetRenderFlag12(WorldObject* entity, bool value)
{
    if (anim::AnimController* controller = ControllerOf(entity)) {
        constexpr uint16_t kFlag = anim::AnimController::kFlag_AlwaysAnimate;
        controller->flags = uint16_t(value ? (controller->flags | kFlag) : (controller->flags & ~kFlag));
    }
}
void EntitySetRenderFlag10(WorldObject* entity, bool value)
{
    if (anim::AnimController* controller = ControllerOf(entity)) {
        constexpr uint16_t kFlag = anim::AnimController::kFlag_DistanceLod;
        controller->flags = uint16_t(value ? (controller->flags | kFlag) : (controller->flags & ~kFlag));
    }
}
// A disguised player character (character type bit, class bits 0x20 and
// player) turns back into Sly when a sequence takes it over.
void EntityApplySequenceAnimSet(WorldObject* object)
{
    constexpr uint32_t kChar_Sly = 0x00014120u;
    constexpr uint32_t kType_Character = 0x8u;
    auto* entity = reinterpret_cast<entity::Entity*>(object);
    if (!entity || !(entity->typeBits[0] & kType_Character) || !(entity->classBits & entity::kClass_20))
        return;
    entity::EntityDef* sly = entity::FindEntityDef(kChar_Sly);
    if (!sly || !(sly->classBits & kType_Character) || !(entity->classBits & 1))
        return;
    static_cast<entity::Character*>(entity)->SwapCharacter(sly, false);
}
void EntityResetPose(WorldObject* entity)
{
    // Lets the entity's first animation layer run (again).
    if (components::AnimComponent* anim = AnimOf(entity))
        anim->StopLayer(0);
    else
        AsEntity(entity)->SetAnimPaused(0, false);
}
void CharacterSuspendAi(WorldObject* entity, bool clearState)
{
    AsCharacter(entity)->ResetFade();
    if (clearState)
        AsCharacter(entity)->SetForceOpaque(true);
}
void EntityDetachChild(WorldObject* parent, WorldObject* child) { AsEntity(parent)->DetachChild(AsEntity(child)); }
void EntitySuppressAudio(WorldObject* entity, bool suppress) { AsEntity(entity)->SetSoundsMuted(suppress); }
WorldObject* EntityFindChild(WorldObject* entity, uint32_t childHash)
{
    return entity ? ToWorldObject(AsEntity(entity)->FindDescendant(childHash)) : nullptr;
}
bool EntityEnableComponent(WorldObject* entity, uint32_t componentHash, bool enable)
{
    entity::EntityComponent* component = AsEntity(entity)->FindComponentById(componentHash);
    if (!component)
        return false;
    component->SetOption(enable);
    return true;
}
void CharacterEnablePhysics(WorldObject* character, bool enable, bool alsoBody)
{
    components::PhysicsComponent* physics = PhysicsOf(character);
    if (!physics)
        return;
    if (alsoBody)
        physics->SetOption(enable);
    physics->SetBodyEnabled(enable);
}
void EntityStartMover(WorldObject* entity, uint32_t a, uint32_t b, uint32_t c, float time)
{
    if (levels::ai::AIController* controller = AiOf(entity))
        controller->OnScriptCommand(a, b, c, time);
}
bool EntityMoverDone(WorldObject* entity)
{
    levels::ai::AIController* controller = AiOf(entity);
    return !controller || controller->IsSettled();
}
bool EntityControllerIsScripted(WorldObject* entity)
{
    levels::ai::AIController* controller = AiOf(entity);
    return controller && controller->IsListedActive();
}
void EntitySetEmitterParam(WorldObject* entity, uint32_t value)
{
    // Moving eyes (component 0x10).
    constexpr uint32_t kComp_ProcEyes = 0x10;
    if (entity::EntityComponent* eyes = AsEntity(entity)->GetComponent(kComp_ProcEyes))
        static_cast<components::ProcEyesComponent*>(eyes)->SetConstant2(value);
}
ape::Vec3 EntityPosition(const WorldObject* entity) { return CharacterPosition(entity); }
ape::Matrix34 EntityTransform(const WorldObject* entity)
{
    return reinterpret_cast<const entity::Entity*>(entity)->transform;
}
void EntityMoveTo(WorldObject* entity, const ape::Matrix34& transform)
{
    auto* e = reinterpret_cast<entity::Entity*>(entity);
    e->SetTransform(transform);
    if (e->object)
        e->object->MarkDirty();
}
ape::Matrix34 EntityRootMotion(WorldObject* entity, float dt)
{
    ape::Matrix34 delta = ape::world::kWorldIdentity;
    // NOTE: the console leaves `consume` undefined; the base ignores it.
    reinterpret_cast<entity::Entity*>(entity)->RootMotionDelta(delta, false, 0, dt);
    return delta;
}
bool EntityPartTransform(const WorldObject* entity, uint32_t part, ape::Matrix34& out)
{
    const auto* e = reinterpret_cast<const entity::Entity*>(entity);
    if (!e)
        return false;
    const int bone = e->FindBone(part);
    if (bone != -1) {
        out = e->BoneTransform(bone, true, true);
        return true;
    }
    if (const ape::world::ApeObj* object = entity::EntityFindObject(e, part)) {
        out = object->GetWorld();
        return true;
    }
    return false;
}
ape::Matrix34 InstanceWorldTransform(const WorldObject* instance)
{
    return reinterpret_cast<const ape::world::ApeObj*>(instance)->GetWorld();
}
void EntityPlace(WorldObject* entity, const ape::Matrix34& transform)
{
    auto* e = reinterpret_cast<entity::Entity*>(entity);
    if (!e)
        return;
    e->SetLocalTransform(transform);
    if (e->object)
        e->object->UpdateWorld(false, false);
    e->SetTransform(transform);
}
bool EntityHasListener(const WorldObject* entity)
{
    const auto* e = reinterpret_cast<const entity::Entity*>(entity);
    return e && e->listener;
}
bool EntityListenerAllowsSettle(WorldObject* entity)
{
    levels::ai::AIController* controller = AiOf(entity);
    return controller && controller->Slot36();
}
void EntityListenerPlaced(WorldObject* entity, const ape::Matrix34& transform)
{
    if (levels::ai::AIController* controller = AiOf(entity))
        controller->Teleport(transform, true);
}
void CharacterSettle(WorldObject* character, float time)
{
    entity::CharacterSettleAfterMove(reinterpret_cast<entity::Entity*>(character), time, -1, -1);
}
void CharacterStoreRestore(WorldObject* character)
{
    entity::CharacterStoreRestorePoint(reinterpret_cast<entity::Entity*>(character));
}
WorldObject* FindWorldEntity(uint32_t nameHash) { return ToWorldObject(entity::FindEntity(nameHash)); }
int WorldEntityCount() { return int(entity::EntityCount(entity::kList_All)); }
WorldObject* WorldEntityAt(int index) { return ToWorldObject(entity::EntityAt(entity::kList_All, uint32_t(index))); }
WorldObject* PlayerCharacter(int player) { return g_game ? reinterpret_cast<WorldObject*>(g_game->PlayerCharacter(player)) : nullptr; }
int PlayerPadIndex(int player) { return g_game ? g_game->Player(player).padIndex : player; }

// -- game world ----------------------------------------------------------------
WorldFlags GetWorldFlags()
{
    static uint32_t noGameFlags28 = 0;
    static uint8_t noGameFlags[2] = {};
    if (!g_game)
        return {noGameFlags28, noGameFlags[0], noGameFlags[1]};
    return {g_game->worldFlags, g_game->flags2D, g_game->flags2E};
}

int GameMode() { return g_game ? g_game->GetState(1) : 0; }
void SetLetterbox(bool on) { SlyGame::SetLetterbox(on); }
void SetHudVisible(bool visible)
{
    if (g_game)
        g_game->SetMinigameHudVisible(visible);
}
void ShowLevelHeadline()
{
    if (g_game)
        g_game->ShowLevelHeadline(false);
}
void RequestGameTransition(uint32_t target)
{
    // `target` is the local player who opens the hideout menu.
    if (!g_game)
        return;
    g_game->SetActivePlayer(uint8_t(target));
    g_game->OpenMenu(7);
    if (auto* menu = static_cast<hud::HudHideoutMenu*>(hud::FindActiveType200()))
        menu->PlayTransition();
}

void SetScreenFade(float distance, float ramp, float minValue, bool enable)
{
    SetDarkScreen(distance, ramp, minValue, enable);
}
float CurrentScreenFade() { return g_gameDarkScreenMinValue.Get(); }
// The blur animation (+0x1283A8).
void StartColorFilter(float r, float g, float b, uint32_t mode, bool hold)
{
    if (g_game)
        g_game->blur.Start(r, g, b, mode, hold);
}
bool ColorFilterBusy() { return g_game && g_game->blur.active; }
// The slow-motion ramp (+0x1282A4), with `both` also the audio rate ramp.
void StartDepthOfField(float nearStart, float nearEnd, float farStart, float farEnd, bool both)
{
    if (!g_game)
        return;
    g_game->timeRamp.Start(nearStart, nearEnd, farStart, farEnd);
    if (both)
        g_game->audioRamp.Start(nearStart, nearEnd, farStart, farEnd);
}
bool DepthOfFieldBusy() { return g_game && g_game->timeRamp.active; }
// The depth of field animation (+0x1282DC): the command's first flag
// disables the effect at the end, the second switches the near blur on.
void StartFocusPull(const float* p, WorldObject* target, uint32_t mode, bool flag30, bool flag31)
{
    if (!g_game)
        return;
    g_game->dof.Start(p[0], p[1], p[2], p[3], p[4], p[5], p[6], reinterpret_cast<entity::Entity*>(target),
                      uint8_t(mode), flag30, flag31, false);
}
bool FocusPullBusy() { return g_game && g_game->dof.active; }
// The screen colour fade (+0x128290).
void StartExposureRamp(float time, const uint8_t* from, const uint8_t* to, bool hold)
{
    if (!g_game)
        return;
    g_game->screenFade.Start(time, ape::xml::Color8{from[0], from[1], from[2], from[3]},
                             ape::xml::Color8{to[0], to[1], to[2], to[3]}, hold, false);
}
bool ExposureRampBusy() { return g_game && g_game->screenFade.active; }
void SetAmbientTint(float weight, float time, float curve)
{
    if (g_game)
        g_game->SetListenerCameraWeight(weight, time, curve);
}
void ShowMessageBox(const char* text, const float position[2], const float size[2])
{
    if (g_game)
        g_game->ShowMessageBox(text, position, size);
}
void ShowYesNoPrompt(WorldObject* player, const char* text, const char* buttons, PromptCallback onYes,
                     PromptCallback onNo, void* user)
{
    if (g_game && g_game->ShowPrompt(AsEntity(player), text, buttons, onYes, user, onNo, user, true, true))
        return;
    // A prompt that cannot open is answered with "no" at once.
    if (onNo)
        onNo(user);
}
void PostScriptMessage(WorldObject* sender, uint32_t listenerKey, uint32_t message, uint32_t argument)
{
    PostToListeners(AsEntity(sender), listenerKey, message, argument);
}
void SetHudCounterVisible(bool paused)
{
    if (goals::GoalTimer* timer = RunningTimer())
        timer->paused = paused;
}
void SetHudTimer(float seconds)
{
    if (goals::GoalTimer* timer = RunningTimer())
        timer->remaining = seconds;
}
void StartCameraShake(const CameraShakeParams& params)
{
    if (game::FxManager* fx = game::GetFxManager())
        fx->AddCameraShake(params);
}
bool AnyCameraShakeActive()
{
    const game::FxManager* fx = game::GetFxManager();
    return fx && fx->shakes.Count() != 0;
}
void StartCameraMover(uint32_t command, uint32_t arg1, uint32_t arg2, float value)
{
    // Every AI controller of the level gets the command.
    if (levels::ai::AIManager* manager = levels::ai::GetAIManager())
        manager->BroadcastScriptCommand(command, arg1, arg2, value);
}
void SetGameTimeScale(float scale) { audio::g_volumeSettings.musicFade = scale; }   // 0x00F65B4C, a volume scale

bool PadPressed(int padIndex, uint32_t mask)
{
    if (padIndex < 0 || padIndex >= kLocalPlayerCount)
        return false;
    const AppPlayer& player = GetAppRuntime().players[padIndex];
    return (player.inputFlags & player.inputMask & mask) != 0;
}

uint32_t CharacterAcceptedButtons(WorldObject* character, uint32_t action)
{
    // The pad buttons bound to the action.
    auto* control = character ? dynamic_cast<components::ControlComponent*>(AsCharacter(character)->field_17C) : nullptr;
    return control ? control->ButtonForAction(action) : 0;
}

void StopAllSounds() { audio::StopAllSounds(); }
bool IsSoundCategoryPlaying(int category) { return audio::IsCategoryPlaying(static_cast<audio::SoundCategory>(category)); }
bool IsTrackedVoicePlaying(uint32_t key) { return audio::IsTrackedVoicePlaying(key); }
void PlayMusicStream(audio::SoundName* name, bool play) { audio::SetPendingMusic(name, play, false); }

// -- sound requests ------------------------------------------------------------
bool StreamSystemIdle(audio::SoundRequest* request) { return audio::IsRequestReady(request); }

// -- misc ----------------------------------------------------------------------
Minigame* ActiveMinigame() { return g_game ? g_game->minigame : nullptr; }
void GuiPlayAnimation(float speed, void* gui, const void* animation, bool restart)
{
    static_cast<hud::HudObject*>(gui)->ShowText(speed, static_cast<const char*>(animation), restart);
}
void* FindHudElement(uint32_t nameHash) { return hud::FindType4000(nameHash); }
void HudPlayElement(void* element) { hud::ReshowText(-1.0f, static_cast<hud::HudObject*>(element), nullptr, true); }
bool HudElementDone(void* element)
{
    return static_cast<hud::HudSubtitle*>(static_cast<hud::HudObject*>(element))->IsFinished();
}
void ShowSpeakerDialog(const DialogSpeaker* speakers, int count, const char* textKey, const char* soundKey,
                       uint32_t screenHash, uint32_t param, bool pauseGame)
{
    if (!g_game)
        return;
    std::vector<DialogSpeakerEntry> entries;
    for (int i = 0; i < count; ++i)
        entries.push_back({speakers[i].nameHash, speakers[i].entity, speakers[i].flags});
    g_game->StartSpeakerDialog(entries.data(), uint32_t(entries.size()), textKey, soundKey, screenHash, float(param),
                               pauseGame);
}
bool SpeakerDialogBusy() { return g_game && (g_game->dialog.flags & 0x40000000u) != 0; }
void HudScreenNotifyDialog(uint32_t screenHash)
{
    // The screen's script picks its layout by the language.
    constexpr uint32_t kVar_Language = ape::NameHash("Language");
    if (hud::HudObject* screen = hud::FindType4(screenHash))
        SetScriptIntVar(static_cast<ape::ApeAnimScriptInstance*>(screen->animScript), kVar_Language, CurrentLanguage());
}
void ShowDialogPages(const char (*pages)[0x80], int count, const float position[2], const float size[2],
                     bool flagA, bool flagB, const uint8_t colorA[4], const uint8_t colorB[4], bool optionB)
{
    if (g_game)
        g_game->ShowTextPages(pages, count, position, size, flagA, flagB, colorA, colorB, optionB);
}
bool EvaluateScriptCondition(const ScriptCondition* condition) { return condition->GetInt() != 0; }
void* FindGuiScreen(const char* name) { return ape::FindGuiObject(name, nullptr); }
void GuiStopAnimation(const char* name, void* screen)
{
    ape::StopGuiScripts(name, static_cast<ape::ApeGuiObject*>(screen));
}
GuiAnimation* GuiStartAnimation(const char* name, void* screen, bool autoDelete)
{
    return reinterpret_cast<GuiAnimation*>(
        ape::PlayGuiScript(name, static_cast<ape::ApeGuiObject*>(screen), autoDelete, false));
}
bool GuiAnimationRunning(const GuiAnimation* animation)
{
    const auto* player = reinterpret_cast<const ape::GuiScriptPlayer*>(animation);
    return player->currentStep || player->actions;
}
void GuiAnimationDelete(GuiAnimation* animation) { delete reinterpret_cast<ape::GuiScriptPlayer*>(animation); }

// -- second batch (SequenceCommands2, super attacks, minigames) ---------------
bool EntityIsVehicle(const WorldObject* entity) { return HasClass2(entity, 0x400u); }
bool EntityIsMount(const WorldObject* entity) { return HasClass2(entity, 0x800u); }
bool EntityIsCreature(const WorldObject* entity) { return HasClass2(entity, 0x2000u); }
bool EntityIsRiding(const WorldObject* entity) { return entity && AsEntity(entity)->HasTypeBit(7); }
bool EntityAcceptsAttachments(const WorldObject* entity) { return entity && AsEntity(entity)->HasTypeBit(0); }
void EntitySetSequenceAnimated(WorldObject* entity, bool value) { SetFlag(entity, entity::kEnt_RootMotion, value); }
void EntitySetAnimSetOverridden(WorldObject* entity, bool value) { SetFlag(entity, entity::kEnt_4000, value); }
WorldObject* EntityLinkedParent(const WorldObject* entity)
{
    return entity ? ToWorldObject(AsEntity(entity)->attachParent) : nullptr;
}
void EntityApplyPlacement(WorldObject* entity, const EntityPlacement& placement)
{
    entity::EntityChildLink link(AsEntity(placement.relativeTo));
    link.offset = placement.position;
    link.rotation = placement.rotation;
    link.partName = placement.nodeHash;
    link.childPartName = placement.field_28;
    link.flags = (placement.flag31 ? entity::kChild_ForwardAnim : 0u) |
                 (placement.flag25 ? entity::kChild_RestoreState : 0u) |
                 (placement.flag28 ? entity::kChild_KeepScale : 0u) |
                 (placement.flag29 ? entity::kChild_KeepRotation : 0u);
    AsEntity(entity)->AttachChild(link);
}
void EntityCommitPlacement(WorldObject* entity) { AsEntity(entity)->UpdateChildTransforms(); }
void WalkEntityChildren(WorldObject* root, EntityVisitor visit, void* user)
{
    struct Walk {
        EntityVisitor visit;
        void* user;
    } walk{visit, user};
    AsSceneObject(root)->ForEachInHierarchy(
        [](ape::world::ApeObj* node, void* arg) {
            const auto* w = static_cast<const Walk*>(arg);
            return w->visit(ToWorldObject(node), w->user);
        },
        &walk, false);
}
void EntitySetRenderFlag8(WorldObject* object, bool value)
{
    uint16_t& flags = AsSceneObject(object)->m_flags;
    flags = uint16_t(value ? (flags | ape::world::kObjFlag_0100) : (flags & ~ape::world::kObjFlag_0100));
}
void EntitySetActive(WorldObject* object, bool active, bool children)
{
    AsSceneObject(object)->SetVisible(active, children);
}
void CharacterActivateState(WorldObject* character, CharacterStateSlot slot)
{
    entity::Character* c = AsCharacter(character);
    c->field_17C = slot == CharacterStateSlot::Default ? c->controller
                   : slot == CharacterStateSlot::Idle  ? c->aiController
                                                       : c->extController;
}
bool CharacterHasActiveState(const WorldObject* character) { return AsCharacter(character)->field_17C != nullptr; }
bool CharacterActiveStateIs(const WorldObject* character, CharacterStateSlot slot)
{
    const entity::Character* c = AsCharacter(character);
    return c->field_17C == (slot == CharacterStateSlot::Default ? c->controller
                            : slot == CharacterStateSlot::Idle  ? c->aiController
                                                                : c->extController);
}
void* CharacterStartAction(WorldObject* character, int action)
{
    return StartAction(AsCharacter(character)->field_17C, action);
}
bool CharacterActionRunning(const WorldObject* character) { return ActionRunning(AsCharacter(character)->field_17C); }
void* EntityStartAction(WorldObject* entity, int action)
{
    if (EntityIsMount(entity))
        static_cast<objects::WheeledVehicle*>(AsEntity(entity))->GiveControlToScript();
    else if (EntityIsCreature(entity))
        static_cast<objects::SimpleWheeledVehicle*>(AsEntity(entity))->GiveControlToScript();
    return StartAction(VehicleController(entity), action);
}
bool EntityActionRunning(const WorldObject* entity) { return ActionRunning(VehicleController(entity)); }
bool EntityHasAction(const WorldObject* entity) { return VehicleController(entity) != nullptr; }
void EntityFinishAction(WorldObject* entity)
{
    if (EntityIsMount(entity))
        static_cast<objects::WheeledVehicle*>(AsEntity(entity))->GiveControlToPlayer();
    else if (EntityIsCreature(entity))
        static_cast<objects::SimpleWheeledVehicle*>(AsEntity(entity))->GiveControlToPlayer();
}
void CharacterEnableHeadTracking(WorldObject* character, bool enable)
{
    if (entity::EntityComponent* tracking = AsCharacter(character)->GetComponent194())
        tracking->SetOption(enable);
}
void CharacterEnableBody(WorldObject* character, bool enable, bool wake)
{
    components::PhysicsComponent* physics = PhysicsOf(character);
    if (!physics)
        return;
    if (wake)
        physics->ResetState();
    physics->SetOption(enable);
    physics->SetBodyEnabled(enable);
}
void CharacterResetMovement(WorldObject* character)
{
    entity::Character* c = AsCharacter(character);
    c->SetReference1A4(nullptr);
    c->skinMode = entity::Character::kSkin_Default;
    c->classBits &= ~uint64_t(0x80004);   // bits 2 and 19: the skin variants 2 and 5
    c->UpdateSkin(true);
}
void CharacterReturnToIdle(WorldObject* character) { AsCharacter(character)->UseAIController(); }
void CharacterResetAnimState(WorldObject* character) { AsCharacter(character)->EndScript19C(); }
int CharacterStateId(WorldObject* character) { return AsEntity(character)->GetState(0); }
void CharacterStopAction(WorldObject* character) { AsEntity(character)->SetState(0, 0); }
// The "animation set" of a character is its definition: the swap is a
// character swap, animated (keeping the state) when temporary.
void CharacterSwapAnimSet(WorldObject* character, void* animSet, bool temporary)
{
    reinterpret_cast<entity::Character*>(character)->SwapCharacter(static_cast<entity::EntityDef*>(animSet),
                                                                    temporary);
}
void MountSwapAnimSet(WorldObject* mount, void* animSet, bool /*temporary*/)
{
    static_cast<objects::WheeledVehicle*>(AsEntity(mount))
        ->ChangeDefinition(static_cast<objects::WheeledVehicleDef*>(static_cast<entity::EntityDef*>(animSet)));
}
void* FindAnimSet(uint32_t nameHash) { return entity::FindEntityDef(nameHash); }
void CharacterRefreshBody(WorldObject* character)
{
    auto* entity = reinterpret_cast<entity::Entity*>(character);
    if (entity::EntityComponent* body = entity->GetComponent00())
        static_cast<components::PhysicsComponent*>(body)->SetMovementMode(components::kPhysMode_Ground);
}
void CharacterEnableDefaultState(WorldObject* character, bool enable)
{
    if (entity::EntityComponent* controller = AsCharacter(character)->controller) {
        controller->SetOption(enable);
        controller->ResetState();
    }
}
void VehicleEnableControl(WorldObject* vehicle, bool enable)
{
    static_cast<objects::VehicleEntity*>(AsEntity(vehicle))->SetEnabled(enable);
}
void RiderEnableControl(WorldObject* rider, bool enable)
{
    // A remote controlled body: kept still while the player may not steer it.
    // NOTE: slot 36 of rigid body entities hands out the body.
    void* body = AsEntity(rider)->GetRigidBody();
    if (body && static_cast<physics::Body*>(body)->GetWorld())
        static_cast<physics::Body*>(body)->SetMotionType(enable ? physics::MotionType::Dynamic : physics::MotionType::Fixed);
}
void EntityRefresh(WorldObject* entity) { AsEntity(entity)->ResetState(); }
void CharacterApplyHit(WorldObject* character, const HitInfo& hit)
{
    entity::EntityHitRecord record;
    record.reaction = uint32_t(hit.mode);
    record.damageBits = hit.field_0C;
    record.flags = uint16_t(hit.kind << 13);
    record.vec10 = hit.direction;
    record.data.knock.amount = hit.force;
    record.data.knock.knockback = hit.lift;
    AsActor(character)->OnHitCategory3(record);
}
void ActorDamage(WorldObject* actor, float amount, int32_t mode)
{
    AsActor(actor)->Damage(amount, nullptr, uint32_t(mode));
}
float ActorHealth(const WorldObject* actor) { return AsActor(actor)->health; }
float ActorMaxHealth(const WorldObject* actor) { return AsActor(actor)->maxHealth; }
void ActorSetHealth(WorldObject* actor, float health) { AsActor(actor)->health = health; }
bool ActorIsDying(WorldObject* actor) { return AsActor(actor)->IsDead(); }
bool ActorControllerReady(const WorldObject* actor) 
{
    // A controller without a state yet is still being set up.
    const auto* controller = dynamic_cast<const levels::ai::AIController*>(AsEntity(actor)->listener);
    return !controller || controller->state != 0;
}
ape::Vec3 EntityForward(const WorldObject* entity) { return AsEntity(entity)->transform.zAxis; }
void ActorPlayScriptClip(WorldObject* actor, uint32_t clipHash, float speed, bool loop)
{
    if (components::AnimComponent* anim = AnimOf(actor))
        anim->PlayAnim(speed, 0.25f, 0.0f, 0.0f, clipHash, 0, loop, 0);
}
void ActorSetClipSpeed(WorldObject* actor, float speed)
{
    if (components::AnimComponent* anim = AnimOf(actor))
        anim->SetLayerSpeed(speed, 0);
}
bool ActorClipFinished(WorldObject* actor)
{
    const components::AnimComponent* anim = AnimOf(actor);
    return !anim || anim->IsDone(0, false);
}
float EntityAnimTime(WorldObject* entity) { return AsEntity(entity)->GetAnimElapsed(false, 0); }
float EntityAnimLength(WorldObject* entity) { return AsEntity(entity)->GetAnimDuration(0); }
void ShowButtonHint(uint32_t hintHash) { StartObjectScript(hintHash, nullptr, nullptr, true); }
float PadAxis(int padIndex, int axis)
{
    return padIndex >= 0 && padIndex < kLocalPlayerCount ? GetAppRuntime().players[padIndex].GetAnalog(uint32_t(axis)) : 0.0f;
}
bool EntityPlayClip(WorldObject* entity, uint32_t clipHash, uint32_t layer, float speed, float blend, bool loop,
                    uint32_t listener)
{
    if (components::AnimComponent* anim = AnimOf(entity))
        return anim->PlayAnim(speed, blend, 0.0f, 0.0f, clipHash, layer, loop, int(listener));
    return AsEntity(entity)->PlayClipByHash(speed, blend, 0.0f, clipHash, layer, loop, listener);
}
bool EntityClipDone(WorldObject* entity, uint32_t clipHash) { return AsEntity(entity)->IsAnimDone(clipHash, true); }
void EntityClipFailed(WorldObject* entity)
{
    (void)AsEntity(entity)->GetDebugName();   // for a warning the shipped game compiled out
}
void EntityResetAnimTime(WorldObject* entity)
{
    // The head stops looking at its target.
    anim::AnimController* controller = ControllerOf(entity);
    if (controller && controller->lookAt) {
        controller->lookAt->blendTarget = 0.0f;
        controller->lookAt->blend = 0.0f;
    }
}
GameCamera* TopCamera()
{
    return HasCameraManager() ? reinterpret_cast<GameCamera*>(g_game->camera->TopMode()) : nullptr;
}
GameCamera* NextCamera(GameCamera* camera)
{
    return reinterpret_cast<GameCamera*>(g_game->camera->ModeBelow(AsMode(camera)));
}
int CameraType(GameCamera* camera) { return AsMode(camera)->GetType(); }
void PopCameraBlended(float blendTime)
{
    entity::GameCamera* camera = g_game->camera;
    camera->animBlendTime = blendTime;
    camera->SetActiveVisual(false);
    camera->animBlendTime = -1.0f;
}
void KillCamera(GameCamera* camera)
{
    // The default mode takes its target's settings again and starts over.
    if (auto* mode = dynamic_cast<camera::DefaultCameraMode*>(AsMode(camera)))
        mode->LoadTargetSettings();
    AsMode(camera)->Activate();
}
void ResetCameraManager()
{
    if (HasCameraManager())
        g_game->camera->ResetObjectTransform();
}
bool HasCameraManager() { return g_game && g_game->camera; }
Binocucom* CharacterBinocucom(WorldObject* character)
{
    return character ? reinterpret_cast<Binocucom*>(static_cast<components::BinocucomComponent*>(
                           entity::EntityGadget(AsEntity(character))))
                     : nullptr;
}
WorldObject* BinocucomOwner(Binocucom* gadget) { return ToWorldObject(AsGadget(gadget)->owner); }
void BinocucomSetPortrait(Binocucom* gadget, int side, uint32_t modelHash)
{
    AsGadget(gadget)->SetModelStyle(uint32_t(side), modelHash);
}
WorldObject* BinocucomPortrait(Binocucom* gadget, int side)
{
    return ToWorldObject(AsGadget(gadget)->ModelEntity(uint32_t(side)));
}
bool BinocucomIsVisible(const Binocucom* gadget) { return AsGadget(gadget)->IsVisible(); }
void BinocucomSetVisible(Binocucom* gadget, bool visible, uint32_t style, bool flag)
{
    AsGadget(gadget)->Open(visible, style, flag);
}
void BinocucomSetFlag12(Binocucom* gadget, bool value)
{
    uint32_t& flags = AsGadget(gadget)->flags;
    constexpr uint32_t kFlag = components::BinocucomComponent::kFlag_Static;
    flags = value ? (flags | kFlag) : (flags & ~kFlag);
}
int BinocucomState(const Binocucom* gadget) { return int(AsGadget(gadget)->Mode()); }
void BinocucomShowSpeaker(Binocucom* gadget, float time, const char* name, uint32_t nameHash, uint32_t value68,
                          uint32_t value6C, audio::SoundRequest* request)
{
    AsGadget(gadget)->SetSubtitle(time, name, nameHash, value68, value6C, request);
}
bool BinocucomSpeakerBusy(const Binocucom* gadget)
{
    return AsGadget(gadget)->subtitleShown || AsGadget(gadget)->subtitlePending;
}
ape::Matrix34 CameraManagerTransform()
{
    return HasCameraManager() ? g_game->camera->transform : ape::world::kWorldIdentity;
}
float CameraManagerFov() { return HasCameraManager() ? g_game->camera->fov : 53.5f; }
void SetCameraView(const CameraView& view)
{
    if (!HasCameraManager())
        return;
    camera::CameraViewState state(view.transform, view.fov, view.nearClip);
    std::copy(std::begin(view.color), std::end(view.color), state.filterColor);
    g_game->camera->SetView(state, true);
}
// The camera records of the level (0x00F8F134 map) are camera definitions.
const ape::Matrix34* CameraObjectMatrix(const WorldObject* camera, float* fov)
{
    if (camera == nullptr)
        return nullptr;
    const auto* def = reinterpret_cast<const ape::world::ApeCameraDef*>(camera);
    if (fov != nullptr)
        *fov = def->m_fov;
    return &def->m_transform;
}
const ape::Matrix34* LocatorMatrix(const WorldObject* locator)
{
    return locator ? &AsSceneObject(locator)->GetWorld() : nullptr;
}
const uint8_t* DefaultCameraColor()
{
    static const uint8_t color[4] = {0, 0, 0, 0xFF};
    return color;
}
void HudShowAll()
{
    if (g_spawnManager)
        g_spawnManager->ReactivatePending();
}
void HudHideAll()
{
    if (g_spawnManager)
        g_spawnManager->DeactivateOutOfRange();
}
HudScreen* FindHudScreenByHash(uint32_t nameHash)
{
    return reinterpret_cast<HudScreen*>(g_spawnManager ? g_spawnManager->FindSpawner(nameHash) : nullptr);
}
void HudScreenSetPersistent(HudScreen* screen, bool value) { reinterpret_cast<Spawner*>(screen)->DespawnAll(value); }
void HudScreenRestart(HudScreen* screen) { SpawnerDespawnAndReset(*reinterpret_cast<Spawner*>(screen)); }
void HudScreenShow(HudScreen* screen, bool show)
{
    if (show)
        reinterpret_cast<Spawner*>(screen)->Activate();
    else
        reinterpret_cast<Spawner*>(screen)->Deactivate(false);
}
void HudScreenSkipToEnd(HudScreen* screen) { reinterpret_cast<Spawner*>(screen)->Update(0.0f); }
HudLayer* FindHudLayerByHash(uint32_t nameHash)
{
    return reinterpret_cast<HudLayer*>(g_spawnManager ? g_spawnManager->FindGroup(nameHash) : nullptr);
}
void HudLayerSetPersistent(HudLayer* layer, bool value) { reinterpret_cast<SpawnGroup*>(layer)->DespawnAll(value); }
void HudLayerRestart(HudLayer* layer) { reinterpret_cast<SpawnGroup*>(layer)->Reset(); }
void HudLayerShow(HudLayer* layer, bool show)
{
    if (show)
        reinterpret_cast<SpawnGroup*>(layer)->Activate(false);
    else
        reinterpret_cast<SpawnGroup*>(layer)->Deactivate(false);
}

// -- debug network sockets ------------------------------------------------------
// No PC meaning: the console's debug / companion server has nobody to talk to
// here, so the network reports itself as absent and the servers stay idle.
bool NetInitialize() { return false; }
bool NetLocalIpString(char*, size_t) { return false; }
int NetOpen(NetProtocol) { return -1; }
bool NetSetOption(int, NetOption) { return false; }
bool NetBind(int, const NetAddress&) { return false; }
bool NetListen(int, int) { return false; }
int NetAccept(int, NetAddress*) { return -1; }
int NetReceive(int, void*, size_t) { return -1; }
int NetSend(int, const void*, size_t) { return -1; }
int NetSendTo(int, const void*, size_t, const NetAddress&) { return -1; }
void NetClose(int) {}
const char* CurrentLevelName() { return g_game ? g_game->CurrentLevelName() : ""; }
uint8_t GoalOwnerState(const WorldObject* owner) { return reinterpret_cast<const goals::Goal*>(owner)->status; }
void EntityMarkForRemoval(WorldObject* entity) { AsEntity(entity)->flags2 |= entity::kEnt2_NoUpdate; }
void ListenerLeaveAllGroups(void* listener) { UnregisterListener(listener, false); }
uint32_t PlaySound2D(audio::SoundName* sound, const audio::SoundParams& params)
{
    return audio::PlaySoundWithParams(sound, &params);
}
uint32_t EntityPlaySound(WorldObject* entity, audio::SoundName* sound, const audio::SoundParams& params,
                         uint32_t attachType)
{
    // The sequencer plays at the entity itself, with register 3 set.
    audio::SoundParams copy = params;
    return reinterpret_cast<entity::Entity*>(entity)->PlaySound(sound, &copy, attachType, 0, false, true, 0);
}
void PrepareSoundRequest() {}   // the console only fetches a debug string here (0x004440F4)
uint32_t PlaySoundRequest(audio::SoundRequest* request, const audio::SoundParams& params)
{
    return audio::ReleaseRequestVoice(request, &params);
}
uint32_t EntityPlaySoundRequest(WorldObject* entity, audio::SoundRequest* request, const audio::SoundParams& params,
                                uint32_t attachType)
{
    audio::SoundParams copy = params;
    return AsEntity(entity)->HandOverSound(request, &copy, attachType);
}
bool SubtitlesEnabled()
{
    constexpr uint32_t kDisplay_Subtitles = 0x08000000u;
    return g_game && (g_game->settings.flags & kDisplay_Subtitles) != 0;
}
void ShowSubtitle(const char* textKey, uint32_t param, audio::SoundRequest* request)
{
    sly::ShowSubtitle(textKey, param, nullptr, nullptr, request);
}
bool EntityUsesAltSoundBus(const WorldObject* entity) { return entity && (AsEntity(entity)->classBits & 1u) != 0; }

} // namespace gameplay
} // namespace sly
