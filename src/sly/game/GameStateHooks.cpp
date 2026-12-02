// openTIT - Default bodies of the game world state machine's calls into
// unported modules (see GameStateHooks.h).
#include "sly/game/GameStateHooks.h"
#include "sly/components/RadarComponent.h"

namespace sly {

void UpdateGadgetsIdle(float) {}
void UpdateGadgetViewEntities(float) {}
void PostUpdateGadgetViewEntities(float) {}
void CharacterPreUpdate(entity::Entity*) {}
void UpdateEconomyTimers(float) {}
void TrackPlayerUpdate(void*, float) {}
void TrackPlayerLevelStart(void*) {}
void TrackPlayerResetAll(void*) {}
void JobManagerUpdateGoals(float) {}
void JobManagerUpdateGoalHud() {}
void JobManagerCheckJobEnd() {}
void JobManagerStartLevelGoals() {}
void AnimStreamerUpdate(void*, float) {}
void AnimStreamerEndFrame(void*) {}
uint32_t AnimStreamerBytesQueued(void*) { return 0; }
uint32_t AnimStreamerField118(void*) { return 0; }
void AnimFinishPoses() {}
void FxManagerUpdate(float) {}
void WaitForPhysicsStep() {}
void ResetEntities(bool) {}
void TrackPlayerDestroy(void*) {}
void WorldClearLevelObjects() {}
void ReleaseLevelArrays() {}
void AnimStreamingShutdown() {}
void AnimStreamerDestroy(void*) {}
void AnimClipsShutdown() {}
void PhysicsLevelShutdown() {}
void GadgetsLevelSetup() {}
void GadgetsResetDisplay() {}
bool HudWheelLocked(const void*) { return false; }
bool CharacterCanOpenWheel(entity::Entity*) { return false; }
void CharacterResumeFromCutscene(entity::Entity*) {}
bool GadgetViewActive(entity::EntityComponent*) { return false; }
bool GadgetCanStop(entity::EntityComponent*) { return false; }
void GadgetCheckCutscene(entity::EntityComponent*) {}
uint32_t GadgetSelection(entity::EntityComponent*) { return 0; }
uint32_t GadgetKind(entity::EntityComponent*) { return 0; }
uint32_t Component24Busy(entity::EntityComponent*) { return 0; }
void TargetingSetCarrying(entity::EntityComponent* targeting, bool on)
{
    if (targeting)
        static_cast<components::RadarComponent*>(targeting)->RequestRefresh(on);
}
void TargetingSetFlag923(entity::EntityComponent* targeting, bool on)
{
    if (targeting)
        static_cast<components::RadarComponent*>(targeting)->blocked = on;
}
void TargetingEnable(entity::EntityComponent* targeting, bool on, bool flag)
{
    if (targeting)
        targeting->SetVisible(on, flag);
}
void BodySetEnabled(void*, bool) {}
void ControlSetEnabled(entity::Entity*, bool) {}
bool ControlWheelButtonEnabled(entity::Entity*) { return false; }
bool CharacterUpgradeReady(const entity::Entity*, uint32_t) { return false; }
bool CharacterUpgradeLocked(const entity::Entity*, uint32_t) { return false; }
bool CharacterDefHasAbility(const entity::Entity*, uint32_t) { return false; }
components::TargetingComponent* CharacterTargetList(entity::Entity*) { return nullptr; }
bool CharacterInteractEnabled(entity::Entity*) { return false; }
bool DefAllowsAltInteraction(const void*) { return false; }
void TargetingSetFlag921(entity::EntityComponent* targeting)
{
    if (targeting)
        static_cast<components::RadarComponent*>(targeting)->jobTextPending = true;
}
uint32_t CharacterDefName(const entity::Entity*) { return 0; }
int EntityStateOf(entity::Entity*, uint32_t) { return 0; }
void EntitySetVisible(entity::Entity*, bool) {}
gameplay::Minigame* CreateLevelMode2(SlyGame&) { return nullptr; }
gameplay::Minigame* CreateLevelMode3(SlyGame&, const void*) { return nullptr; }
gameplay::Minigame* CreateLevelMode4(SlyGame&, const void*) { return nullptr; }
entity::GameCamera* CreateDefaultGameCamera(agl::AglRenderTarget*) { return nullptr; }
void SettingManagerLevelReload() {}
uint32_t CurrentHubLevel() { return 0; }
void ClearLevelFlagBB7FD() {}
void* GuiMovieCreate(const char*, int32_t, int32_t) { return nullptr; }
void GuiMovieDestroy(void*) {}
void GuiMovieSetPosition(void*, int32_t, int32_t) {}
void GuiMovieSetScale(void*, float) {}
void GuiMovieSize(void*, uint32_t*, uint32_t*) {}
uint32_t GuiMovieFrame(void*) { return 0; }
bool GuiMovieFinished(void*) { return false; }
void ResetMovieMemory() {}
bool MovieSystemBusy() { return false; }
bool MovieFramesReleased() { return false; }
void SetMovieReleased(bool) {}
void* ActiveBinocucom() { return nullptr; }
bool GadgetViewOpen(void*) { return false; }
const GadgetCamera* GadgetViewCamera(void*, uint32_t) { return nullptr; }
void GadgetViewGradient(void*, uint32_t, uint8_t top[4], uint8_t bottom[4])
{
    for (int i = 0; i < 4; ++i)
        top[i] = bottom[i] = 0;
}
entity::Entity* GadgetViewEntity(void*, uint32_t) { return nullptr; }
agl::AglMaterial* GadgetViewMaterial(void*, uint32_t) { return nullptr; }
bool GadgetsActive() { return false; }
void GadgetsDraw() {}
void AiNotifyMainView(agl::AglRenderTarget*) {}
void WorldPrepareView(agl::AglRenderTarget*) {}
void WorldObjectDrawCallback(void*, bool) {}
void HudDrawWorldElements() {}
void TimeSourceDraw(void*) {}
void MinigameDrawView(gameplay::Minigame*, agl::AglRenderTarget*) {}
void MinigameEndFrame(void*) {}
void ARDrawTargets() {}
void AbortSystemDialog() {}
void ScriptVarObjectSetDistance(ape::ApeAnimScriptVar*, float) {}
int32_t SaveErrorCode() { return 0; }
void SetAppLoading(bool) {}
void SetFrameInterval(uint32_t) {}
uint32_t DefaultFrameInterval() { return 0; }
void NotifyGadgetView(bool) {}
bool DebugForce30Hz() { return false; }

// TODO(0x00341A78 / 0x003430F8 / 0x003451C0 / 0x00348B54 / 0x00349EAC /
// 0x0034A8DC): the animation streaming and clip modules' level set-up.
void PhysicsLevelInit() {}
// TODO(0x00386560 / 0x00386140): the map element's show and hide.
void MapScreenShow(hud::HudObject*) {}
void MapScreenHide(hud::HudObject*) {}
// TODO(0x00475F70 / 0x00472470): the cloud save pages.
void CloudUploadPageUpdate(SlyGame&, bool) {}
void CloudDownloadPageUpdate(SlyGame&, bool) {}
void ControlTick(entity::Entity*, float) {}

void AnimStreamingLevelInit() {}
void* CreateAnimStreamer() { return nullptr; }
void AnimStreamerLevelStart() {}
void AnimClipsLevelStart() {}
void AnimLoadFile(const char*, uint32_t) {}
void AnimLoadSkeletonFile(const char*, uint32_t) {}
gameplay::Minigame* CreateLevelMode1(SlyGame&, const void*) { return nullptr; }
// TODO(0x0031F6D8 / 0x0031FB90): the track player.
void* CreateTrackPlayer(const void*) { return nullptr; }
void TrackPlayerStart(void*) {}
void SetEntitySuspendDistance(float) {}
void SetLevelAiSwitches(bool, bool, bool, bool) {}

} // namespace sly
