// openTIT - TODO stubs for the world/engine API used by the gameplay systems
// (see GameplayWorld.h). They return safe defaults until the world, camera
// and HUD modules provide the real implementations.
#include "sly/gameplay/GameplayWorld.h"
#include "ape/world/ApeObj.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDefTypes.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/Entity.h"
#include "sly/entity/Character.h"
#include "sly/entity/EntityDef.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/game/AudioVoices.h"
#include "sly/game/Subtitles.h"

#include "sly/game/AppRuntime.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/SlyGame.h"
#include "sly/gameplay/Minigame.h"
#include "sly/game/WorldInterface.h"
#include "sly/objects/Trigger.h"

namespace sly {
namespace gameplay {

// -- entities ----------------------------------------------------------------
uint32_t EntityNameHash(const WorldObject* entity) { return WorldObjectKey(entity); }
namespace {
entity::Entity* AsEntity(WorldObject* object) { return reinterpret_cast<entity::Entity*>(object); }
const entity::Entity* AsEntity(const WorldObject* object) { return reinterpret_cast<const entity::Entity*>(object); }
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
bool EntityShowsWhenControlled(const WorldObject*) { return false; }
bool EntityIsTrigger(const WorldObject* entity) { return entity && AsEntity(entity)->HasTypeBit(22); }
bool EntityIsShown(const WorldObject*) { return true; }
bool EntityHasCollision(const WorldObject*) { return true; }
bool EntityIsInWorld(const WorldObject* entity) { return SpawnedIsAlive(entity); }
void EntitySetShown(WorldObject*, bool) {}
void EntitySetSequenceControlled(WorldObject*, bool) {}
void EntitySetCollision(WorldObject*, bool) {}
void EntitySetVisibility(WorldObject*, bool, bool, bool, bool) {}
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
void EntityDespawn(WorldObject*) {}
void EntityPlayAnimation(WorldObject*, uint32_t, bool) {}
bool EntityRenderFlag12(const WorldObject*) { return false; }
bool EntityRenderFlag10(const WorldObject*) { return false; }
void EntitySetRenderFlag12(WorldObject*, bool) {}
void EntitySetRenderFlag10(WorldObject*, bool) {}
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
void EntityResetPose(WorldObject*) {}
void CharacterSuspendAi(WorldObject*, bool) {}
void EntityAttach(WorldObject*, WorldObject*) {}
void EntitySuppressAudio(WorldObject*, bool) {}
WorldObject* EntityFindChild(WorldObject*, uint32_t) { return nullptr; }
bool EntityEnableComponent(WorldObject*, uint32_t, bool) { return false; }
void CharacterEnablePhysics(WorldObject*, bool, bool) {}
void EntityStartMover(WorldObject*, uint32_t, uint32_t, uint32_t, float) {}
bool EntityMoverDone(WorldObject*) { return true; }
bool EntityControllerIsScripted(WorldObject*) { return false; }
void EntitySetEmitterParam(WorldObject*, uint32_t) {}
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
// TODO: the listener classes' slots 36 and 13 are not reconstructed.
bool EntityListenerAllowsSettle(WorldObject*) { return true; }
void EntityListenerPlaced(WorldObject*, const ape::Matrix34&) {}
void CharacterSettle(WorldObject* character, float time)
{
    entity::CharacterSettleAfterMove(reinterpret_cast<entity::Entity*>(character), time, -1, -1);
}
void CharacterStoreRestore(WorldObject* character)
{
    entity::CharacterStoreRestorePoint(reinterpret_cast<entity::Entity*>(character));
}
WorldObject* FindWorldEntity(uint32_t nameHash) { return FindLevelInstance(nameHash); }
int WorldEntityCount() { return 0; }
WorldObject* WorldEntityAt(int) { return nullptr; }
WorldObject* PlayerCharacter(int player) { return g_game ? reinterpret_cast<WorldObject*>(g_game->PlayerCharacter(player)) : nullptr; }
int PlayerPadIndex(int player) { return player; }

// -- game world ----------------------------------------------------------------
WorldFlags& GetWorldFlags()
{
    static WorldFlags flags;
    return flags;
}

int GameMode() { return 0; }
void SetLetterbox(bool on) { SlyGame::SetLetterbox(on); }
void SetHudVisible(bool) {}
void ShowLevelHeadline()
{
    if (g_game)
        g_game->ShowLevelHeadline(false);
}
void RequestGameTransition(uint32_t) {}

namespace {
float g_screenFade = 1.0f;   // 0x010BA01C
float g_timeScale = 1.0f;    // 0x00F65B4C
} // namespace

void SetScreenFade(float, float, float alpha, bool) { g_screenFade = alpha; }
float CurrentScreenFade() { return g_screenFade; }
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
void SetAmbientTint(float, float, float) {}
void ShowMessageBox(const char*, const int32_t*, const int32_t*) {}
void ShowYesNoPrompt(WorldObject*, const char*, const char*, PromptCallback, PromptCallback onNo,
                     void* user)
{
    // Without a HUD the prompt is answered with "no" at once.
    if (onNo != nullptr)
        onNo(user);
}
void PostScriptMessage(WorldObject*, uint32_t, uint32_t, uint32_t) {}
void SetHudCounterVisible(bool) {}
void SetHudTimer(float) {}
void StartCameraShake(const CameraShakeParams&) {}
bool AnyCameraShakeActive() { return false; }
void StartCameraMover(uint32_t, uint32_t, uint32_t, float) {}
void SetGameTimeScale(float scale) { g_timeScale = scale; }

bool PadPressed(int padIndex, uint32_t mask)
{
    if (padIndex < 0 || padIndex >= kLocalPlayerCount)
        return false;
    const AppPlayer& player = GetAppRuntime().players[padIndex];
    return (player.inputFlags & player.inputMask & mask) != 0;
}

uint32_t CharacterAcceptedButtons(WorldObject*, uint32_t) { return 0; }

void StopAllSounds() { audio::StopAllSounds(); }
bool IsSoundCategoryPlaying(int category) { return audio::IsCategoryPlaying(static_cast<audio::SoundCategory>(category)); }
bool IsTrackedVoicePlaying(uint32_t key) { return audio::IsTrackedVoicePlaying(key); }
void PlayMusicStream(audio::SoundName*, bool) {}

// -- sound requests ------------------------------------------------------------
bool StreamSystemIdle(audio::SoundRequest* request) { return audio::IsRequestReady(request); }

// -- misc ----------------------------------------------------------------------
Minigame* ActiveMinigame() { return g_game ? g_game->minigame : nullptr; }
void GuiPlayAnimation(float, void*, const void*, bool) {}
void EntityActivate(WorldObject*) {}
void EntityDeactivate(WorldObject*) {}
void* FindHudElement(uint32_t) { return nullptr; }
void HudPlayElement(void*) {}
bool HudElementDone(void*) { return true; }
void ShowSpeakerDialog(const DialogSpeaker*, int, const char*, const char*, uint32_t, uint32_t,
                       bool) {}
bool SpeakerDialogBusy() { return false; }
void HudScreenNotifyDialog(uint32_t) {}
void ShowDialogPages(const char (*)[0x80], int, const float*, const float*, bool, bool,
                     const uint8_t*, const uint8_t*) {}
bool EvaluateScriptCondition(const ScriptCondition*) { return true; }
void* FindGuiScreen(const char*) { return nullptr; }
void GuiStopAnimation(const char*, void*) {}
GuiAnimation* GuiStartAnimation(const char*, void*, bool) { return nullptr; }
bool GuiAnimationRunning(const GuiAnimation*) { return false; }
void GuiAnimationDelete(GuiAnimation*) {}

// -- second batch (SequenceCommands2, super attacks, minigames) ---------------
bool EntityIsVehicle(const WorldObject*) { return false; }
bool EntityIsMount(const WorldObject*) { return false; }
bool EntityIsCreature(const WorldObject*) { return false; }
bool EntityIsRiding(const WorldObject*) { return false; }
bool EntityAcceptsAttachments(const WorldObject*) { return false; }
void EntitySetSequenceAnimated(WorldObject*, bool) {}
void EntitySetAnimSetOverridden(WorldObject*, bool) {}
WorldObject* EntityLinkedParent(const WorldObject*) { return nullptr; }
void EntityApplyPlacement(WorldObject*, const EntityPlacement&) {}
void EntityCommitPlacement(WorldObject*) {}
void WalkEntityChildren(WorldObject*, EntityVisitor, void*) {}
void EntitySetRenderFlag8(WorldObject*, bool) {}
void EntitySetActive(WorldObject*, bool, bool) {}
void CharacterActivateState(WorldObject*, CharacterStateSlot) {}
bool CharacterHasActiveState(const WorldObject*) { return false; }
bool CharacterActiveStateIs(const WorldObject*, CharacterStateSlot) { return false; }
void* CharacterStartAction(WorldObject*, int) { return nullptr; }
bool CharacterActionRunning(const WorldObject*) { return false; }
void* EntityStartAction(WorldObject*, int) { return nullptr; }
bool EntityActionRunning(const WorldObject*) { return false; }
bool EntityHasAction(const WorldObject*) { return false; }
void EntityFinishAction(WorldObject*) {}
void CharacterEnableHeadTracking(WorldObject*, bool) {}
void CharacterEnableBody(WorldObject*, bool, bool) {}
void CharacterResetMovement(WorldObject*) {}
void CharacterReturnToIdle(WorldObject*) {}
void CharacterResetAnimState(WorldObject*) {}
int CharacterStateId(WorldObject*) { return 0; }
void CharacterStopAction(WorldObject*) {}
// The "animation set" of a character is its definition: the swap is a
// character swap, animated (keeping the state) when temporary.
void CharacterSwapAnimSet(WorldObject* character, void* animSet, bool temporary)
{
    reinterpret_cast<entity::Character*>(character)->SwapCharacter(static_cast<entity::EntityDef*>(animSet),
                                                                    temporary);
}
void MountSwapAnimSet(WorldObject*, void*, bool) {}
void* FindAnimSet(uint32_t nameHash) { return entity::FindEntityDef(nameHash); }
void CharacterRefreshBody(WorldObject* character)
{
    auto* entity = reinterpret_cast<entity::Entity*>(character);
    if (entity::EntityComponent* body = entity->GetComponent00())
        static_cast<components::PhysicsComponent*>(body)->SetMovementMode(components::kPhysMode_Ground);
}
void CharacterEnableDefaultState(WorldObject*, bool) {}
void VehicleEnableControl(WorldObject*, bool) {}
void RiderEnableControl(WorldObject*, bool) {}
void EntityRefresh(WorldObject*) {}
void CharacterApplyHit(WorldObject*, const HitInfo&) {}
void ActorDamage(WorldObject*, float, int32_t) {}
float ActorHealth(const WorldObject*) { return 1.0f; }
float ActorMaxHealth(const WorldObject*) { return 1.0f; }
void ActorSetHealth(WorldObject*, float) {}
bool ActorIsDying(WorldObject*) { return false; }
bool ActorControllerReady(const WorldObject*) { return true; }
ape::Vec3 EntityForward(const WorldObject*) { return {0.0f, 0.0f, 1.0f, 0.0f}; }
void ActorPlayScriptClip(WorldObject*, uint32_t, float, bool) {}
void ActorSetClipSpeed(WorldObject*, float) {}
bool ActorClipFinished(WorldObject*) { return true; }
float EntityAnimTime(WorldObject*) { return 0.0f; }
float EntityAnimLength(WorldObject*) { return 1.0f; }
void ShowButtonHint(uint32_t) {}
float PadAxis(int padIndex, int axis)
{
    return padIndex >= 0 && padIndex < kLocalPlayerCount ? GetAppRuntime().players[padIndex].GetAnalog(uint32_t(axis)) : 0.0f;
}
EntitySkin* EntityActiveSkin(WorldObject*) { return nullptr; }
EntitySkin* SkinPrevious(const EntitySkin*) { return nullptr; }
bool EntitySwitchSkin(WorldObject*, EntitySkin*) { return false; }
void EntityRemoveSkin(WorldObject*, EntitySkin*) {}
void SkinAttach(EntitySkin*, WorldObject*, uint32_t) {}
bool EntityPlayClip(WorldObject*, uint32_t, uint32_t, float, float, bool, uint32_t) { return false; }
bool EntityClipDone(WorldObject*, uint32_t) { return true; }
void EntityClipFailed(WorldObject*) {}
void EntityResetAnimTime(WorldObject*) {}
GameCamera* TopCamera() { return nullptr; }
GameCamera* NextCamera(GameCamera*) { return nullptr; }
int CameraType(GameCamera*) { return 0; }
void PopCameraBlended(float) {}
void KillCamera(GameCamera*) {}
void ResetCameraManager() {}
bool HasCameraManager() { return false; }
Binocucom* CharacterBinocucom(WorldObject*) { return nullptr; }
WorldObject* BinocucomOwner(Binocucom*) { return nullptr; }
void BinocucomSetPortrait(Binocucom*, int, uint32_t) {}
WorldObject* BinocucomPortrait(Binocucom*, int) { return nullptr; }
bool BinocucomIsVisible(const Binocucom*) { return false; }
void BinocucomSetVisible(Binocucom*, bool, uint32_t, bool) {}
void BinocucomSetFlag12(Binocucom*, bool) {}
int BinocucomState(const Binocucom*) { return 0; }
void BinocucomShowSpeaker(Binocucom*, float, const char*, uint32_t) {}
bool BinocucomSpeakerBusy(const Binocucom*) { return false; }
ape::Matrix34 CameraManagerTransform()
{
    ape::Matrix34 m{};
    m.xAxis.x = m.yAxis.y = m.zAxis.z = 1.0f;
    return m;
}
float CameraManagerFov() { return 53.5f; }
void SetCameraView(const CameraView&) {}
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
const ape::Matrix34* LocatorMatrix(const WorldObject*) { return nullptr; }
const uint8_t* DefaultCameraColor()
{
    static const uint8_t color[4] = {0, 0, 0, 0};
    return color;
}
void HudShowAll() {}
void HudHideAll() {}
HudScreen* FindHudScreenByHash(uint32_t) { return nullptr; }
void HudScreenSetPersistent(HudScreen*, bool) {}
void HudScreenRestart(HudScreen*) {}
void HudScreenShow(HudScreen*, bool) {}
void HudScreenSkipToEnd(HudScreen*) {}
HudLayer* FindHudLayerByHash(uint32_t) { return nullptr; }
void HudLayerSetPersistent(HudLayer*, bool) {}
void HudLayerRestart(HudLayer*) {}
void HudLayerShow(HudLayer*, bool) {}

// -- debug network sockets (no socket layer yet: everything fails) -------------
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
uint8_t GoalOwnerState(const WorldObject*) { return 0; }
void EntityMarkForRemoval(WorldObject*) {}
void ListenerLeaveAllGroups(void*) {}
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
void PrepareSoundRequest() {}
uint32_t PlaySoundRequest(audio::SoundRequest* request, const audio::SoundParams& params)
{
    return audio::ReleaseRequestVoice(request, &params);
}
uint32_t EntityPlaySoundRequest(WorldObject*, audio::SoundRequest*, const audio::SoundParams&,
                                uint32_t)
{
    return 0;
}
bool SubtitlesEnabled() { return false; }
void ShowSubtitle(const char* textKey, uint32_t param, audio::SoundRequest* request)
{
    sly::ShowSubtitle(textKey, param, nullptr, nullptr, request);
}
bool EntityUsesAltSoundBus(const WorldObject*) { return false; }

} // namespace gameplay
} // namespace sly
