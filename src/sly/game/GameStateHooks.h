// openTIT - Calls of the game world's state machine (SlyGame::OnMessage and
// its helpers) into modules that are not ported yet. Each declaration names
// the console function it stands for; the bodies in GameStateHooks.cpp are
// safe defaults until those modules land.
#pragma once

#include <cstddef>
#include <cstdint>

namespace agl { class AglRenderTarget; class AglMaterial; }
namespace ape { class ApeGuiObject; class ApeAnimScriptVar; }

namespace sly {

class SlyGame;
namespace entity { class Entity; class EntityComponent; class GameCamera; }
namespace gameplay { class Minigame; class DebugNetServer; }
namespace components { class TargetingComponent; }
namespace hud { class HudObject; }

// -- per-frame systems -----------------------------------------------------------
// The binocucom gadgets' idle update while no gadget pauses the game
// (0x002A3EBC; pause count 0x010592E8).
void UpdateGadgetsIdle(float dt);
// While a gadget view holds the world (world flag 2) only the gadgets'
// entities update (0x002AA8A0) and post-update (0x002AA938).
void UpdateGadgetViewEntities(float dt);
void PostUpdateGadgetViewEntities(float dt);
// The character's own step before the entity updates (0x0012D3B0).
void CharacterPreUpdate(entity::Entity* character);
// The economy timers (0x004AE498; records of 0x80 bytes at 0x010C2480).
void UpdateEconomyTimers(float dt);
// The level's track player (game world +0x1281F8): update 0x00320E68,
// level start 0x003200B4, reset 0x0031F968.
void TrackPlayerUpdate(void* player, float dt);
void TrackPlayerLevelStart(void* player);
void TrackPlayerResetAll(void* player);
// The job manager's goal update (0x002E4040), goal HUD markers
// (0x002E4AAC) and the end-of-job check (0x002E4750).
void JobManagerUpdateGoals(float dt);
void JobManagerUpdateGoalHud();
void JobManagerCheckJobEnd();
// The goals' level start (0x002DF198).
void JobManagerStartLevelGoals();
// The animation streamer (game world +0x1281D4): update 0x00345EB8, end of
// frame 0x0034688C. It is the level's physics::ResourceManager; the two
// statistics forward to ResourceManager::BodyCount (0x00346AF8) and
// ResourceManager::PhantomCount (0x00346B84).
void AnimStreamerUpdate(void* streamer, float dt);
void AnimStreamerEndFrame(void* streamer);
uint32_t PhysicsBodyCount(void* streamer);
uint32_t PhysicsPhantomCount(void* streamer);
// Pose blending pass of the animation module after the entities
// (0x0034F3A0).
void AnimFinishPoses();
// The effect manager's update (0x002EED60).
void FxManagerUpdate(float dt);
// Waits until no procedural animation (ProcAnim) job is in flight
// (components::WaitForProcAnimJobs, 0x00286300: spins on 0x0105CB80).
void WaitForPhysicsStep();
// Resets the entity module for a level (0x000CE110; `unload` also drops
// the level's entities).
void ResetEntities(bool unload);
// The binocucom gadgets' level set-up (0x002AAC48) and reset of their
// display flag (0x002AAEA8).
void GadgetsLevelSetup();
void GadgetsResetDisplay();

// The item wheel element (type 0x400) is still locked (+0xD8 bit 24,
// 0x00787604). NOTE: the wheel element class is not ported.
bool HudWheelLocked(const void* wheel);

// Level unload pieces: the track player is stopped and freed (0x0031FEE8
// and its arrays), the world's level object list is emptied (0x00579BCC on
// 0x011930A0), four arrays of 0x010BD588 are released, the animation
// physics job queue and clip systems shut down (0x00341D5C, 0x00348BFC; the
// streamer is deleted), the physics level goes (0x007DD478/0x007DD660/
// 0x007D3C5C) and the wave distortion grid is released (0x00429090).
void TrackPlayerDestroy(void* player);
void WorldClearLevelObjects();
void ReleaseLevelArrays();
void AnimStreamingShutdown();
void AnimStreamerDestroy(void* streamer);
void AnimClipsShutdown();
void PhysicsLevelShutdown();

// -- player characters -----------------------------------------------------------
// The character may open its item wheel now (0x0012B650).
bool CharacterCanOpenWheel(entity::Entity* character);
// The character is back from a cutscene (0x0012C250).
void CharacterResumeFromCutscene(entity::Entity* character);
// Gadget component queries: the gadget's view is up (0x002A6044), the
// gadget may be put away (0x0029A40C), it goes into the cutscene state
// (0x002ABE5C).
bool GadgetViewActive(entity::EntityComponent* gadget);
bool GadgetCanStop(entity::EntityComponent* gadget);
void GadgetCheckCutscene(entity::EntityComponent* gadget);
// The gadget's selection byte (component +0xF4 bits 20-27).
uint32_t GadgetSelection(entity::EntityComponent* gadget);
// The gadget kind (component +0x04).
uint32_t GadgetKind(entity::EntityComponent* gadget);
// Component 0x24's busy count (+0x180 bits 15-22).
uint32_t Component24Busy(entity::EntityComponent* component);
// The targeting component's "carrying a treasure" flag (0x0029D838), its
// byte +0x923 bit 7 and slot 12 (enable with a flag).
void TargetingSetCarrying(entity::EntityComponent* targeting, bool on);
void TargetingSetFlag923(entity::EntityComponent* targeting, bool on);
void TargetingEnable(entity::EntityComponent* targeting, bool on, bool flag);
// A body component (object of slot 16 of an entity) on or off (0x00260C14).
void BodySetEnabled(void* body, bool enabled);
// The control component of a character (entity +0x17C): slot 11 enables
// it; its state block (slot 3) answers whether the item wheel button is
// enabled (bit 15 of the two-bit table, 0x0074BFB0).
void ControlSetEnabled(entity::Entity* character, bool on);
bool ControlWheelButtonEnabled(entity::Entity* character);
// Upgrade slot `index` of a character: owned (byte +0x290 + index bit 7,
// not bit 6 "locked") (0x0074BB98) and known (bit 6) (0x00787E50).
bool CharacterUpgradeReady(const entity::Entity* character, uint32_t index);
bool CharacterUpgradeLocked(const entity::Entity* character, uint32_t index);
// The definition's ability bit `bit` (definition +0x14 bitset, 0x00787674).
bool CharacterDefHasAbility(const entity::Entity* character, uint32_t bit);
// The character's interaction target list (virtual slot 94) and whether
// its interaction block (+0x180, byte +0x10) is on.
components::TargetingComponent* CharacterTargetList(entity::Entity* character);
bool CharacterInteractEnabled(entity::Entity* character);
// A definition allows the second interaction ability (+0x1C4 bit 27).
bool DefAllowsAltInteraction(const void* def);
// The targeting component's byte +0x921 bit 4 is set.
void TargetingSetFlag921(entity::EntityComponent* targeting);
// The definition's character name hash (+0xC0).
uint32_t CharacterDefName(const entity::Entity* character);
// The entity's state machine layer (virtual slot 8).
int EntityStateOf(entity::Entity* entity, uint32_t layer);
// Shows or hides an entity (virtual slot 22).
void EntitySetVisible(entity::Entity* entity, bool visible);

// -- level --------------------------------------------------------------------------
// Constructors of the level game modes picked by the level parameters
// (+0x1544: 2 the 0x980-byte mode 0x00787E74, 3 the scripted UI minigame
// 0x003DCCB4, 4 the minigame 0x003F02B8).
gameplay::Minigame* CreateLevelMode2(SlyGame& game);
gameplay::Minigame* CreateLevelMode3(SlyGame& game, const void* params);
gameplay::Minigame* CreateLevelMode4(SlyGame& game, const void* params);
// The game camera of the level ("Camera_Default" on the main view; the
// description 0x00788078 and constructor 0x000F9854).
entity::GameCamera* CreateDefaultGameCamera(agl::AglRenderTarget* view);
// The setting manager's level hook (0x004F4490, empty).
void SettingManagerLevelReload();
// The hub level name of the running episode (0x00787534).
uint32_t CurrentHubLevel();
// The level state flag 0x010BB7FD (cleared on unload).
void ClearLevelFlagBB7FD();

// The object a script variable holds (+0x1C) is given a distance (its
// virtual slot 16). NOTE: the object class is not identified.
void ScriptVarObjectSetDistance(ape::ApeAnimScriptVar* var, float distance);

// -- frame submission ----------------------------------------------------------
struct GadgetCamera;
// The binocucom gadget in use (list 0x00F64A58), its views being open
// (0x002A6044 and +0xF4 bits 28-31), the camera of view `index`
// (0x002AB9F0), the view's background gradient (0x002ABA10 / 0x002ABAB8),
// the entity it shows (0x002AB9B0) and its screen material (0x002AB9D0).
void* ActiveBinocucom();
bool GadgetViewOpen(void* gadget);
const GadgetCamera* GadgetViewCamera(void* gadget, uint32_t index);
void GadgetViewGradient(void* gadget, uint32_t index, uint8_t top[4], uint8_t bottom[4]);
entity::Entity* GadgetViewEntity(void* gadget, uint32_t index);
agl::AglMaterial* GadgetViewMaterial(void* gadget, uint32_t index);
// The binocucom gadgets exist and draw their own parts (0x002AC808).
bool GadgetsActive();
void GadgetsDraw();
// The level AI is told the main view (0x0001BEE8 on 0x00F557F0).
void AiNotifyMainView(agl::AglRenderTarget* view);
// The world prepares the main view (0x005AC280).
void WorldPrepareView(agl::AglRenderTarget* view);
// World object draw records of the open pass (0x004A6DF0, called for each
// object of the world pass).
void WorldObjectDrawCallback(void* object, bool children);
// The HUD's world-space elements (0x00365A50).
void HudDrawWorldElements();
// The time source draws (its slot 11).
void TimeSourceDraw(void* timeSource);
// The minigame's own view (0x003DD2A0) and its end of frame (0x003DDA50).
void MinigameDrawView(gameplay::Minigame* minigame, agl::AglRenderTarget* view);
void MinigameEndFrame(void* minigame);
// Render thread: the minigame's views (0x003DD974); the plain scene view of
// `view` unless the minigame splits it.
void MinigameRenderViews(gameplay::Minigame* minigame, agl::AglRenderTarget* view);
// Render thread: the instance render pass views of the last frame
// (reflections, 0x005AC54C).
void RenderInstancePassViews();
// Level switch b (0x010DDAD5): the ink outlines are drawn after the
// translucent and z-translucent buckets instead of right after Translucent0.
bool LevelOutlinesLate();
// The HUD 3D view's usual drawScene (0x0048C91C): the renderer's sorted HUD
// scene draw (agl::DrawHudScene, 0x0051A918).
void HudViewDrawScene();
// The AR server's target images (0x000AB7B0).
void ARDrawTargets();

// -- front end ------------------------------------------------------------------------
// GUI movies (Bink through the GUI): created from a path with the voice
// over language and volume (0x004D245C), destroyed (0x004D22B0), placed
// (0x004D21B4) and scaled (+0x118/+0x11C); their size (+0x120/+0x124),
// frame number (0x004D2268: player +0x110 -> +0x0C) and end (+0x114).
void* GuiMovieCreate(const char* path, int32_t voLanguage, int32_t volume);
void GuiMovieDestroy(void* movie);
void GuiMovieSetPosition(void* movie, int32_t x, int32_t y);
void GuiMovieSetScale(void* movie, float scale);
void GuiMovieSize(void* movie, uint32_t* width, uint32_t* height);
uint32_t GuiMovieFrame(void* movie);
bool GuiMovieFinished(void* movie);
// The movie memory (linear allocator 0x01163FC8) is emptied.
void ResetMovieMemory();
// Movie system flags (0x01163F80..0x01163F82): a movie is being set up or
// torn down (either of the last two), and the "released" flag set when the
// last movie stops; 0x005319CC reports the renderer let go of the frames.
bool MovieSystemBusy();
bool MovieFramesReleased();
void SetMovieReleased(bool released);
// The system message dialog is taken down (0x00ABDAE4).
void AbortSystemDialog();
// Error code of the last save operation (0x00F9D1BC); the PC save layer
// keeps none.
int32_t SaveErrorCode();
// The "loading" flag of the app (+0x5E40 bit 7, 0x00787DB0).
void SetAppLoading(bool on);
// Display frame interval (0x010F0E68: 2 runs at 30 Hz) and its default
// (0x010B7850).
void SetFrameInterval(uint32_t interval);
uint32_t DefaultFrameInterval();
// An object of the HUD module is told whether the gadget view is up
// (0x0106BD1C, slot 3 with the inverse). NOTE: its class is unknown.
void NotifyGadgetView(bool viewUp);
// Debug override of the frame interval (0x010C5A42).
bool DebugForce30Hz();

// The map / status element (type 0x10000) is shown timed (0x00386560,
// fade -1) or hidden (0x00386140) by the menus. NOTE: not ported.
void MapScreenShow(hud::HudObject* map);
void MapScreenHide(hud::HudObject* map);
// The save system's online storage transfers of the progress block (same
// polling contract as SaveGameToList: kSave_Busy, then Success or Failed).
int32_t CloudUploadGame(const void* data, size_t size);    // 0x000AFE94
int32_t CloudDownloadGame(void* out, size_t size);         // 0x000AFFD0
// The control component of a character (entity +0x17C) ticks (its slot 6).
void ControlTick(entity::Entity* character, float dt);


// -- level entry (SlyGame::EnterMainState) --------------------------------------------
// Havok's per-level set-up: a 1 MB thread memory block (0x007D3B6C) handed to
// the memory system (0x007D3DE4), the base system with the report function
// 0x00F39E88 (0x007DD950) and a fresh error handler (vtable 0x00B21B00,
// 0x28 bytes, ctor 0x007DE2B4) replacing the old one (0x011E289C).
void PhysicsLevelInit();
// Havok report callback (0x0049B4DC): ignores the message.
void HavokReport(const char* message, void* context);
// The physics job queue's level start (0x00341A78, PhysicsJobQueue.h; the
// name is historical), the physics resource manager
// (0x70 bytes, ctor 0x003430F8; also kept in 0x00F64C98) and its level
// start (0x003451C0), the clip module's (0x00348B54), and the level's
// animation (0x00349EAC) and skeleton (0x0034A8DC) files.
void AnimStreamingLevelInit();
void* CreateAnimStreamer();
void AnimStreamerLevelStart();
void AnimClipsLevelStart();
void AnimLoadFile(const char* path, uint32_t id);
void AnimLoadSkeletonFile(const char* path, uint32_t id);
// Every spline instance of the level takes the kind named by its
// properties or its name prefix (SplineKinds.cpp).
void ClassifySplineInstances();
// The level's game mode 1 (constructor 0x003B835C).
gameplay::Minigame* CreateLevelMode1(SlyGame& game, const void* params);
// The track player of the level (0x48 bytes, constructor 0x0031F6D8 on the
// level parameters +0x08, started by 0x0031FB90).
void* CreateTrackPlayer(const void* params);
void TrackPlayerStart(void* player);
// Globals the level parameters set: the entity suspend distance
// (0x00F64734) and four AI switches (0x010DDAD4..6, 0x010F0A41).
void SetEntitySuspendDistance(float distance);
void SetLevelAiSwitches(bool a, bool b, bool c, bool d);

} // namespace sly
