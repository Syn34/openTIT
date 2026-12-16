// openTIT - Default bodies of the game world state machine's calls into
// unported modules (see GameStateHooks.h).
#include "sly/physics/PhysicsResources.h"
#include "sly/game/HavokMemory.h"
#include "middleware/havok/hkBaseSystem.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkWorldComponents.h"

namespace hk::game_copies { void registerGameProductFeatures(); }
#include "sly/save/SaveGame.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/components/Binocucom.h"
#include "sly/components/TargetingComponent.h"
#include "ape/world/ApeRegions.h"
#include "agl/AglSceneDraw.h"
#include "agl/AglParticleEmitter.h"
#include "agl/AglRenderThread.h"
#include "agl/AglStencilShadow.h"
#include "ape/world/ApeRenderPasses.h"
#include "sly/anim/AnimController.h"
#include "sly/anim/AnimStream.h"
#include "ape/level/ApeGuiMovie.h"
#include "sly/game/LevelEditorPieces.h"
#include "sly/game/GameStateHooks.h"
#include "sly/levels/ai/AIController.h"
#include "sly/gameplay/MinigameClasses.h"
#include "sly/gameplay/HideoutMinigame.h"
#include "sly/game/SlyGameRender.h"
#include "sly/game/SlyGame.h"
#include "sly/entity/Character.h"
#include "sly/entity/GameCamera.h"
#include "sly/entity/ClimbHighlights.h"
#include "sly/game/EntityModuleApi.h"
#include "sly/game/goals/JobManager.h"
#include "sly/game/FxManager.h"
#include "sly/levels/ARServer.h"
#include "sly/components/Components.h"
#include "sly/game/hud/HudCostumeWheel.h"
#include "sly/entity/Character.h"
#include "sly/game/hud/HudMap.h"
#include "sly/game/AppRuntime.h"
#include "sly/components/ProcAnim.h"
#include "sly/components/RadarComponent.h"

#include "sly/game/PhysicsJobQueue.h"

namespace sly {

void UpdateGadgetsIdle(float) {}
void UpdateGadgetViewEntities(float) {}
void PostUpdateGadgetViewEntities(float) {}
// The climb highlight search (0x0012D3B0) of a player character.
void CharacterPreUpdate(entity::Entity* character)
{
    entity::SearchClimbHighlights(static_cast<entity::Character*>(character));
}
void JobManagerUpdateGoals(float dt)
{
    if (game::JobManager* jobs = game::GetJobManager())
        jobs->UpdateGoals(dt);
}
void JobManagerUpdateGoalHud()
{
    if (game::JobManager* jobs = game::GetJobManager())
        jobs->UpdateGoalHud();
}
void JobManagerCheckJobEnd()
{
    if (game::JobManager* jobs = game::GetJobManager())
        jobs->CheckJobEnd();
}
void JobManagerStartLevelGoals()
{
    if (game::JobManager* jobs = game::GetJobManager())
        jobs->StartLevelGoals();
}
// Game update (0x0049287C / 0x004928F4 in 0x00491710): the level's physics
// world steps once per frame, and the ray casts queued during the frame run
// after the entity post-updates.
void AnimStreamerUpdate(void*, float dt)
{
    if (physics::World* world = physics::CurrentWorld())
        world->StepFrame(dt);
}
void AnimStreamerEndFrame(void*)
{
    if (physics::World* world = physics::CurrentWorld())
        world->RunQueuedRayCasts();
}
uint32_t PhysicsBodyCount(void* streamer)
{
    auto* manager = static_cast<physics::ResourceManager*>(streamer);
    return manager ? static_cast<uint32_t>(manager->BodyCount()) : 0;
}
uint32_t PhysicsPhantomCount(void* streamer)
{
    auto* manager = static_cast<physics::ResourceManager*>(streamer);
    return manager ? static_cast<uint32_t>(manager->PhantomCount()) : 0;
}
void AnimFinishPoses() { anim::FinishPendingPoses(); }
void FxManagerUpdate(float dt)
{
    if (game::FxManager* fx = game::GetFxManager())
        fx->Update(dt);
}
void WaitForPhysicsStep() { components::WaitForProcAnimJobs(); }
void ResetEntities(bool unload) { entity::ResetEntityModule(unload); }
void WorldClearLevelObjects() { ape::world::ClearQuadList(); }
void ReleaseLevelArrays() { ReleaseLevelEditorPieces(); }
// The physics job queue goes first (0x00341D5C), then the clip module
// (0x00348BFC).
void AnimStreamingShutdown()
{
    ShutDownPhysicsJobQueue();
    anim::ShutDownAnimModule();
}
// The slot at +0x1281D4 holds the level's physics resource manager; level
// teardown deletes it and clears the global.
void AnimStreamerDestroy(void* streamer)
{
    auto* manager = static_cast<physics::ResourceManager*>(streamer);
    if (physics::LevelResourceManager() == manager)
        physics::SetLevelResourceManager(nullptr);
    delete manager;
}
void AnimClipsShutdown() {}
// Tears down what PhysicsLevelInit set up: the base system, then the memory system.
void PhysicsLevelShutdown()
{
    hk::BaseSystem::quit();
    hk::MemoryInitUtil::quit();
}
void GadgetsLevelSetup() {}
void GadgetsResetDisplay() {}
// The wheel's hide flag (the open wheel is always a costume wheel).
bool HudWheelLocked(const void* wheel)
{
    return static_cast<const hud::HudCostumeWheel*>(wheel)->IsHiding();
}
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
        static_cast<components::RadarComponent*>(targeting)->SetBlocked(on);
}
void TargetingEnable(entity::EntityComponent* targeting, bool on, bool flag)
{
    if (targeting)
        targeting->SetVisible(on, flag);
}
void BodySetEnabled(void*, bool) {}
void ControlSetEnabled(entity::Entity*, bool) {}
// Action 15 (the item wheel) held on the character's control component.
bool ControlWheelButtonEnabled(entity::Entity* character)
{
    auto* control = static_cast<entity::Character*>(character)->field_17C;
    if (!control)
        return false;
    const auto* input = static_cast<const components::ControlComponent::Input*>(control->DataBlockB());
    return input && input->IsHeld(15);
}
bool CharacterUpgradeReady(const entity::Entity* character, uint32_t index)
{
    return static_cast<const entity::Character*>(character)->AbilityUsable(int(index));
}
bool CharacterUpgradeLocked(const entity::Entity* character, uint32_t index)
{
    return static_cast<const entity::Character*>(character)->AbilityBlocked(int(index));
}
bool CharacterDefHasAbility(const entity::Entity* character, uint32_t bit)
{
    return character->def && character->def->HasBit(bit);
}
// The character's targeting component sits in its third cached component
// slot, returned by virtual slot 94 (0x00738354 Character::GetComponent194).
components::TargetingComponent* CharacterTargetList(entity::Entity* character)
{
    return static_cast<components::TargetingComponent*>(
        static_cast<entity::Character*>(character)->GetComponent194());
}
bool CharacterInteractEnabled(entity::Entity*) { return false; }
// Definitions of the interactable entities (type bit 6) keep their
// interaction switches at +0x1C4.
struct InteractableDefView {
    uint8_t pad[0x1C4];
    uint32_t interactFlags;   // +0x1C4 bit 27: the alternate interaction is allowed
};
// @func 0x0074E738 DefAllowsAltInteraction
bool DefAllowsAltInteraction(const void* def)
{
    return (static_cast<const InteractableDefView*>(def)->interactFlags & (1u << 27)) != 0;
}
void TargetingSetFlag921(entity::EntityComponent* targeting)
{
    if (targeting)
        static_cast<components::RadarComponent*>(targeting)->jobTextPending = true;
}
uint32_t CharacterDefName(const entity::Entity*) { return 0; }
int EntityStateOf(entity::Entity*, uint32_t) { return 0; }
void EntitySetVisible(entity::Entity*, bool) {}
// The level mode 2 (0x00787E74): no owner entity.
gameplay::Minigame* CreateLevelMode2(SlyGame& game) { return new gameplay::MinigameB206A8(&game, nullptr); }
// The system-cracker level mode (0x0047DD68 / 0x00497600 inline): built from
// the level's mechanic block (level params +0x1C) with no owner entity.
gameplay::Minigame* CreateLevelMode3(SlyGame& game, const void* params)
{
    return new gameplay::MinigameB20630(&game, static_cast<const uint32_t*>(params), nullptr);
}
// The alter-ego level mode (0x0047DCAC / 0x004975AC inline): the hacking
// shooter, configured by the level's mechanic block, with no owner entity.
gameplay::Minigame* CreateLevelMode4(SlyGame& game, const void* params)
{
    return new gameplay::MinigameB20748(&game, static_cast<const gameplay::MinigameB20748::Config*>(params), nullptr);
}
entity::GameCamera* CreateDefaultGameCamera(agl::AglRenderTarget* view)
{
    entity::GameCameraDesc desc("Camera_Default", view, 0, 0);
    return new entity::GameCamera(desc);
}
// @func 0x004F4490 SettingManagerLevelReload
// Empty in the shipping build.
void SettingManagerLevelReload() {}
uint32_t CurrentHubLevel() { return 0; }
void ClearLevelFlagBB7FD() {}
void* GuiMovieCreate(const char* path, int32_t voLanguage, int32_t volume)
{
    return ape::GuiMovie::Create(path, voLanguage, volume);
}
void GuiMovieDestroy(void* movie)
{
    if (movie)
        static_cast<ape::GuiMovie*>(movie)->Release();
}
void GuiMovieSetPosition(void* movie, int32_t x, int32_t y)
{
    static_cast<ape::GuiMovie*>(movie)->SetPosition(x, y);
}
void GuiMovieSetScale(void* movie, float scale)
{
    static_cast<ape::GuiMovie*>(movie)->SetScale(scale);
}
void GuiMovieSize(void* movie, uint32_t* width, uint32_t* height)
{
    *width = static_cast<ape::GuiMovie*>(movie)->width;
    *height = static_cast<ape::GuiMovie*>(movie)->height;
}
uint32_t GuiMovieFrame(void* movie)
{
    return static_cast<ape::GuiMovie*>(movie)->Frame();
}
bool GuiMovieFinished(void* movie)
{
    return static_cast<ape::GuiMovie*>(movie)->Finished();
}
void ResetMovieMemory() {}
bool MovieSystemBusy() { return false; }
bool MovieFramesReleased() { return agl::WantsMovieMemory(); }
void SetMovieReleased(bool released) { agl::SetMovieMemoryRequested(released); }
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
bool GadgetsActive() { return components::BinocucomComponent::First() != nullptr; }
void GadgetsDraw() { components::BinocucomComponent::First()->DrawScanObjects(); }
void AiNotifyMainView(agl::AglRenderTarget* view)
{
    if (levels::ai::AIManager* ai = levels::ai::GetAIManager())
        ai->NotifyListener(view);
}
void WorldPrepareView(agl::AglRenderTarget* view)
{
    if (view)
        ape::world::PrepareReflectionPasses(*view);
}
void WorldObjectDrawCallback(void*, bool) {}
// Empty on the console as well.
// @func 0x00365A50 HudDrawWorldElements
void HudDrawWorldElements() {}
void TimeSourceDraw(void*) {}
// Only the System Cracker minigame sets flags1C bit 8 (layered views).
void MinigameDrawView(gameplay::Minigame* minigame, agl::AglRenderTarget* view)
{
    if (minigame && (minigame->flags1C & 0x100u))
        static_cast<gameplay::MinigameB20630*>(minigame)->SetupLayerViews(view);
}
void MinigameEndFrame(void*) { gameplay::SystemCrackerEndFrame(); }
void ARDrawTargets() { levels::ARDrawTargetImages(); }
void AbortSystemDialog() {}
void ScriptVarObjectSetDistance(ape::ApeAnimScriptVar*, float) {}
int32_t SaveErrorCode() { return 0; }
// @func 0x00787DB0 SetAppLoading
void SetAppLoading(bool on)
{
    GetAppRuntime().loading = on;
}
void SetFrameInterval(uint32_t interval)
{
    agl::SetDisplayFrameInterval(interval);
}
// The default interval is a byte (0x010B7850) that nothing in the shipped
// game writes, so it stays 0: no pacing, the game runs at the display rate.
static uint8_t g_defaultFrameInterval = 0;
uint32_t DefaultFrameInterval() { return g_defaultFrameInterval; }
void NotifyGadgetView(bool) {}
bool DebugForce30Hz() { return false; }

// NOTE: Havok's per-level memory/base system set-up has no PC counterpart.
namespace {
// The game's memory router as the physics library's system allocator.
class HavokSystemAllocator final : public hk::MemoryAllocator {
public:
    void* blockAlloc(int numBytes) override { return HavokMemory::Instance().BlockAlloc(numBytes); }
    void blockFree(void* p, int numBytes) override { HavokMemory::Instance().BlockFree(p, numBytes); }
    void getMemoryStatistics(hk::MemoryStatistics&) override {}
    int getAllocatedSize(const void*, int numBytes) override { return numBytes; }
};
} // namespace

// The game's hkProductFeatures selection: the optional physics components the
// game links in, in the original order: plain and continuous simulation, then
// the five game-linked registrations (height-field agent 0x0085F3C0,
// multithreaded simulation 0x00955694, accurate inertia tensors 0x009DD0EC,
// 3-axis sweep 0x008680E0, tree broadphase 0x00987BA4) which
// hk::game_copies::registerGameProductFeatures() runs.
// @func 0x00491678 hkProductFeatures::initialize
void HavokProductFeaturesInit()
{
    hk::registerSimulation();
    hk::registerContinuousSimulation();
    hk::game_copies::registerGameProductFeatures();
}

// A 1 MB solver buffer, the default memory system on the game's router, and the
// base system reporting through HavokReport.
void HavokReport(const char* message, void* context);
void PhysicsLevelInit()
{
    static HavokSystemAllocator systemAllocator;
    if (hk::BaseSystem::isInitialized())
        return;
    hk::MemoryRouter* router = hk::MemoryInitUtil::initDefault(&systemAllocator, hk::MemorySystem::FrameInfo(0x100000));
    hk::BaseSystem::init(router, HavokReport, nullptr);
    // NOTE: on the console hkBaseSystem::init runs this itself.
    HavokProductFeaturesInit();
}

// The report function PhysicsLevelInit hands to Havok's base system
// (descriptor 0x00F39E88): the release build drops every message.
// @func 0x0049B4DC HavokReport
void HavokReport(const char* message, void* context)
{
    (void)message;
    (void)context;
}
// The map element's show (0x00386560) and hide (0x00386140).
void MapScreenShow(hud::HudObject* map)
{
    static const uint8_t kNoTint[4] = {0, 0, 0, 0};   // 0x01164CA4
    if (map && (map->typeFlags & hud::kHud_Type10000))
        static_cast<hud::HudType10000*>(map)->Show(-1.0f, nullptr, false, nullptr, kNoTint);
}
void MapScreenHide(hud::HudObject* map)
{
    if (map && (map->typeFlags & hud::kHud_Type10000))
        static_cast<hud::HudType10000*>(map)->Hide(false, false);
}
// The online storage transfers (0x000AFE94 / 0x000AFFD0, save/SaveGame.cpp).
int32_t CloudUploadGame(const void* data, size_t size) { return sly::CloudUploadSave(data, size); }
int32_t CloudDownloadGame(void* out, size_t size) { return sly::CloudDownloadSave(out, size); }
void ControlTick(entity::Entity*, float) {}

// The level entry step at 0x0047CA88: the physics job queue (0x00341A78).
void AnimStreamingLevelInit() { SetUpPhysicsJobQueue(); }
// Level start (0x0047CAA4 in 0x0047C8A0): a 0x70-byte physics resource
// manager without a world yet, registered as the level's manager (0x00F64C98).
void* CreateAnimStreamer()
{
    auto* manager = new physics::ResourceManager(false);
    physics::SetLevelResourceManager(manager);
    return manager;
}
// Level start (0x0047CD20 in 0x0047C8A0), after the HVKF chunks are loaded:
// trigger bodies become phantoms and the static bodies enter the world.
// NOTE: the console reads the gravity the manager already holds; the PC
// manager takes it as an argument, so the Havok default is passed.
void AnimStreamerLevelStart()
{
    if (physics::ResourceManager* manager = physics::LevelResourceManager())
        manager->SetUpLevel(ape::Vec3{ 0.0f, -9.81f, 0.0f, 0.0f });
}
void AnimClipsLevelStart() { anim::InitAnimModule(); }   // 0x00348B54
void AnimLoadFile(const char* path, uint32_t id) { anim::LoadAnimationFromPath(path, id); }
void AnimLoadSkeletonFile(const char* path, uint32_t id) { anim::LoadSkeletonFromPath(path, id); }
// The hideout game mode (0x660 bytes, constructor 0x003B835C) on the
// level's hideout mechanic block; it has no owner.
gameplay::Minigame* CreateLevelMode1(SlyGame& game, const void* params)
{
    const auto* levelParams = static_cast<const LevelParams*>(params);
    return new gameplay::HideoutMinigame(&game, levelParams, &levelParams->mechanic.hideout, nullptr);
}
void SetEntitySuspendDistance(float) {}
// The first three are the renderer's scene switches (0x010DDAD4..6: render
// hook early, outlines late, emitter glow); the fourth selects the single
// sprite emitter list (0x010F0A41).
void SetLevelAiSwitches(bool a, bool b, bool c, bool d)
{
    agl::SetSceneSwitches(a, b, c);
    agl::SetSingleSpriteEmitterList(d);
}
bool LevelOutlinesLate() { return agl::GetSceneSwitches().outlinesLate; }
// The minigame's render-thread views (0x003DD974): the System Cracker's
// layered views when it ran this frame, otherwise the plain scene view.
void MinigameRenderViews(gameplay::Minigame*, agl::AglRenderTarget* view)
{
    gameplay::SystemCrackerRenderViews(view);
}
// The engine's instance render pass views (0x005AC54C).
void RenderInstancePassViews() { ape::world::RenderInstancePassViews(); }
// The HUD 3D view's drawScene: the renderer's sorted HUD scene.
// @func 0x0048C91C HudViewDrawScene
void HudViewDrawScene() { agl::DrawHudScene(); }

} // namespace sly
