// openTIT - The game world state machine's calls into the other modules
// (see GameStateHooks.h).
#include "sly/SlyApp.h"
#include "sly/physics/PhysicsResources.h"
#include "sly/game/HavokMemory.h"
#include "middleware/havok/hkBaseSystem.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkWorldComponents.h"

namespace hk::game_copies { void registerGameProductFeatures(); }
#include "sly/save/SaveGame.h"
#include "ape/anim/ApeAnimScriptVars.h"
#include "ape/world/ApeDefTypes.h"
#include "ape/world/ApeObj.h"
#include "sly/game/hud/HudHooks.h"
#include "sly/components/WheelchairComponent.h"
#include "sly/tuning/PhysicsDebugTuning.h"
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
#include "sly/game/AlterEgoParams.h"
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

#include <cstring>

namespace sly {

void UpdateGadgetsIdle(float dt) { components::BinocucomComponent::UpdatePowerUnlessPaused(dt); }
void UpdateGadgetViewEntities(float dt) { components::BinocucomComponent::UpdateAll(dt); }
void PostUpdateGadgetViewEntities(float dt) { components::BinocucomComponent::PostUpdateAll(dt); }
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
// Tears down what PhysicsLevelInit set up: the base system, then the memory system.
void PhysicsLevelShutdown()
{
    hk::BaseSystem::quit();
    hk::MemoryInitUtil::quit();
}
void GadgetsLevelSetup() { components::BinocucomComponent::LevelInit(); }
void GadgetsResetDisplay() { components::BinocucomComponent::ForgetPowerMeter(); }
// The wheel's hide flag (the open wheel is always a costume wheel).
bool HudWheelLocked(const void* wheel)
{
    return static_cast<const hud::HudCostumeWheel*>(wheel)->IsHiding();
}
bool CharacterCanOpenWheel(entity::Entity* character)
{
    return static_cast<entity::Character*>(character)->CanToggleDisguise();
}
void CharacterResumeFromCutscene(entity::Entity* character)
{
    static_cast<entity::Character*>(character)->RespawnAtRestorePoint();
}
namespace {
components::BinocucomComponent* Binocucom(entity::EntityComponent* gadget)
{
    return static_cast<components::BinocucomComponent*>(gadget);
}
} // namespace
bool GadgetViewActive(entity::EntityComponent* gadget) { return Binocucom(gadget)->IsVisible(); }
bool GadgetCanStop(entity::EntityComponent* gadget) { return Binocucom(gadget)->IsPutAway(); }
void GadgetCheckCutscene(entity::EntityComponent* gadget) { Binocucom(gadget)->QueuePhotoRender(); }
uint32_t GadgetSelection(entity::EntityComponent* gadget) { return Binocucom(gadget)->Mode(); }
uint32_t GadgetKind(entity::EntityComponent* gadget) { return gadget->id; }
uint32_t Component24Busy(entity::EntityComponent* component)
{
    return static_cast<components::WheelchairComponent*>(component)->Mode();
}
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
void ControlSetEnabled(entity::Entity* character, bool on)
{
    if (auto* control = static_cast<entity::Character*>(character)->field_17C)
        control->SetOption(on);
}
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
bool CharacterInteractEnabled(entity::Entity* character)
{
    const auto* control = static_cast<entity::Character*>(character)->controller;
    return control && control->enabled;
}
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
uint32_t CharacterDefName(const entity::Entity* character) { return character->def ? character->def->nameHash : 0; }
int EntityStateOf(entity::Entity* entity, uint32_t layer) { return entity->GetState(layer); }
void EntitySetVisible(entity::Entity* entity, bool visible) { entity->SetVisible(visible, true, true, true); }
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
    // PC: the level keeps the block with its lists as vectors; the minigame takes pointers and counts.
    const auto& mechanic = *static_cast<const LevelParams::Mechanic*>(params);
    gameplay::MinigameB20748::Config config{};
    config.field_00 = mechanic.character;
    config.cameraTarget = mechanic.camera;
    config.cameraSpline = mechanic.spline;
    config.cameraSpeedLeft = mechanic.speedMin;
    config.cameraSpeedRight = mechanic.speedMax;
    config.screenMin = mechanic.offsetMin;
    config.screenMax = mechanic.offsetMax;
    config.shipSpeedScale = mechanic.field_1C;
    config.damping = mechanic.damping;
    if (AlterEgoWaves* const data = mechanic.alterEgo.get()) {
        data->views.clear();
        for (const AlterEgoWaveDesc& wave : data->waves) {
            gameplay::HackShooterWaveDesc& view = data->views.emplace_back();
            view.splineParam = wave.splineParam;
            view.eventCount = int32_t(wave.events.size());
            view.groupCount = int32_t(wave.groups.size());
            view.formationCount = int32_t(wave.formations.size());
            view.setsSpeed = wave.setsSpeed;
            view.speed = wave.speed;
            view.events = wave.events.data();
            view.formations = wave.formations.data();
        }
        config.waveCount = uint32_t(data->views.size());
        config.waves = data->views.data();
        config.nodeCount = uint32_t(data->tags.size());
        config.nodeNames = data->tags.data();
    }
    return new gameplay::MinigameB20748(&game, &config, nullptr);
}
entity::GameCamera* CreateDefaultGameCamera(agl::AglRenderTarget* view)
{
    entity::GameCameraDesc desc("Camera_Default", view, 0, 0);
    return new entity::GameCamera(desc);
}
// @func 0x004F4490 SettingManagerLevelReload
// Empty in the shipping build.
void SettingManagerLevelReload() {}
uint32_t CurrentHubLevel()
{
    const game::JobManager* jobs = game::GetJobManager();
    return jobs ? jobs->CurrentHideoutLevel() : 0;
}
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
// The decoder allocates from the host heap and is set up when it is created.
void ResetMovieMemory() {}
bool MovieSystemBusy() { return false; }
bool MovieFramesReleased() { return agl::WantsMovieMemory(); }
void SetMovieReleased(bool released) { agl::SetMovieMemoryRequested(released); }
void* ActiveBinocucom() { return components::BinocucomComponent::First(); }
namespace {
components::BinocucomComponent* Binocucom(void* gadget) { return static_cast<components::BinocucomComponent*>(gadget); }
} // namespace
bool GadgetViewOpen(void* gadget) { return Binocucom(gadget)->IsVisible() && Binocucom(gadget)->ViewType() != 0; }
bool GadgetViewCamera(void* gadget, uint32_t index, GadgetCamera& camera)
{
    const auto* def = static_cast<const ape::world::ApeCameraDef*>(Binocucom(gadget)->ModelCamera(index));
    if (!def)
        return false;
    camera.transform = def->m_transform;
    camera.fov = def->m_fov;
    return true;
}
void GadgetViewGradient(void* gadget, uint32_t index, uint8_t top[4], uint8_t bottom[4])
{
    const ape::xml::Color8 a = Binocucom(gadget)->ModelColorA(index);
    const ape::xml::Color8 b = Binocucom(gadget)->ModelColorB(index);
    std::memcpy(top, &a, 4);
    std::memcpy(bottom, &b, 4);
}
entity::Entity* GadgetViewEntity(void* gadget, uint32_t index) { return Binocucom(gadget)->ModelEntity(index); }
agl::AglMaterial* GadgetViewMaterial(void* gadget, uint32_t index) { return Binocucom(gadget)->ModelMaterial(index); }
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
// Empty on the console as well.
// @func 0x00365A50 HudDrawWorldElements
void HudDrawWorldElements() {}
void QueueWorldObjectDraw(void* object, bool children)
{
    hud::HudQueueObjectDraw2(static_cast<ape::world::ApeObj*>(object), children);
}
// Only the System Cracker minigame sets flags1C bit 8 (layered views).
void MinigameDrawView(gameplay::Minigame* minigame, agl::AglRenderTarget* view)
{
    if (minigame && (minigame->flags1C & 0x100u))
        static_cast<gameplay::MinigameB20630*>(minigame)->SetupLayerViews(view);
}
void MinigameEndFrame(void*) { gameplay::SystemCrackerEndFrame(); }
void ARDrawTargets() { levels::ARDrawTargetImages(); }
void ScriptVarObjectSetDistance(ape::ApeAnimScriptVar* var, float distance)
{
    if (ape::world::ApeObj* object = static_cast<ape::ApeAnimScriptObjectVar*>(var)->GetSceneObject())
        object->SetBoundingRadius(distance);
}
int32_t SaveErrorCode() { return 0; }
// While a level loads its loading screen has the display: no frame of the game is drawn.
// The game update sets the same flag when a change of level begins.
// @func 0x00787DB0 SetAppLoading
void SetAppLoading(bool on)
{
    g_tickWithoutRenderOverlap = on;
}
void SetFrameInterval(uint32_t interval)
{
    agl::SetDisplayFrameInterval(interval);
}
// The default interval is a byte (0x010B7850) that nothing in the shipped
// game writes, so it stays 0: no pacing, the game runs at the display rate.
static uint8_t g_defaultFrameInterval = 0;
uint32_t DefaultFrameInterval() { return g_defaultFrameInterval; }
void NotifyGadgetView(bool viewUp) { g_animationLoadBalanceEnable.SetBool(!viewUp); }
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
void ControlTick(entity::Entity* character, float dt)
{
    static_cast<entity::Character*>(character)->field_17C->Update(dt);
}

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
namespace entity { void SetEntitySuspendDistance(float distance); }   // EntityUpdateJobs.cpp
void SetEntitySuspendDistance(float distance) { entity::SetEntitySuspendDistance(distance); }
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
