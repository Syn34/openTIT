// openTIT - Calls of the game shell into modules that are not ported yet.
// Each declaration names the console function it stands for; the bodies in
// GameShellHooks.cpp are safe defaults until those modules land.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace ape::world { class ApeObj; }

namespace sly {
namespace entity { class Entity; class EntityComponent; }

// Power (POW) of a character entity with class bit 10: current (+0x294)
// and maximum (+0x298); zero for others.
int32_t CharacterPower(const entity::Entity* character);
int32_t CharacterPowerMax(const entity::Entity* character);
// Sets the power of such a character (0x001753C0, refreshes its meter).
void CharacterSetPower(entity::Entity* character, int32_t power);
// Bombs carried by such a character (+0x2D4) and the setter that clamps to
// three and updates the bomb HUD icons (0x0016B5F0).
int32_t CharacterBombs(const entity::Entity* character);
void CharacterSetBombs(entity::Entity* character, int32_t bombs);
// The job manager collects a mask pickup (0x002E58C8).
void JobManagerCollectMask(entity::Entity* pickup);

// The binocucom gadgets (list 0x00F64A58) let the game pause: none is in
// modes 6..9 (0x002AB3E0).
bool GadgetsAllowPause();
// Pauses or resumes every binocucom gadget (0x002AB340; nested count
// 0x010592E8).
void SetGadgetsPaused(bool paused);
// The entity a travel dialog was opened for is told the player declined
// (0x002B7704).
void TravelTargetDeclined(entity::Entity* target);
// An AI controller component of type 0x1B takes the contextual marker
// object (0x002B7EA0).
void AiSetContextualMarker(entity::EntityComponent* controller, ape::world::ApeObj* marker);
// A gadget component goes back to its holster (0x002A8AE0).
void GadgetPutAway(entity::EntityComponent* gadget, bool a, bool b, bool c);
// A gadget component shows the meter variant (0x002ABB60).
void GadgetSetMeterVariant(entity::EntityComponent* gadget, bool on);
// Debug switch of the level AI object (0x00F557F0 +0x1C) that forces the
// meter variant on.
bool AiDebugMeterSwitch();
// State of a character's state machine layer (entity virtual slot 8).
int CharacterState(const entity::Entity* character, uint32_t layer);
// The camera mode of type 1 follows `target` (camera::FollowCameraMode::
// SetTarget, 0x001088E4; no such mode is ever made in the shipped game).
void CameraMode1SetTarget(void* mode, entity::Entity* target);
// A character is thrown (0x0012B908) or dropped (0x0012BB9C) towards a
// point.
void CharacterThrowTowards(entity::Entity* character, const ape::Vec3& target);
void CharacterDropTowards(entity::Entity* character, const ape::Vec3& target);
// Component 0x24 back to its start (0x002549F8) with its flag.
void Component24Restart(entity::EntityComponent* component, bool flag);

// HUD element 0xB7E98FE4 plays its intro (0x004902B8).
void ShowCharacterHint();
// Closes the GUI popup over the game and its event handler (0x004645AC,
// 0x00464804).
void CloseGuiPopup();
// Camera of a vehicle definition: its kind (definition +0xF0: 0 vehicle, 1
// follow, 2 Havok vehicle, 3 orthographic) and field of view (+0x2B0).
int VehicleDefCameraKind(const void* def);
float VehicleDefCameraFov(const void* def);
// Default start transform of a character slot (0x00486460).
void DefaultSpawnTransform(int slot, ape::Matrix34* out);
// Shows or hides the AI entities (0x0048A068).
void SetAiEntitiesVisible(bool visible);
// HUD per-frame steps around the world update (hud::BeginFrame 0x00365F28
// before the first callback list runs, hud::EndFrame 0x00366710 after the
// entities).
void HudFrameBegin(float dt);
// 0x00599024: stores `mask` in three engine bytes (0x01194550, 0x01194570,
// 0x010DDA70) read by the world's emitter and light updates and the
// renderer. NOTE: meaning unknown; the game shell sets 0xFF.
void SetEngineUpdateMasks(uint8_t mask);
void HudFrameEnd(float dt);

// Loading screen GUI (objects 0x00F558E8..0x00F558F0, sly/LoadingScreen.cpp):
// LoadingScreenGuiHide (0x000AC39C) hides it and clears its labels;
// LoadingScreenGuiShow (LoadingScreenPrepareGui, 0x000AC698) shows it over
// a fresh render target ("RenderTarget_LoadingScreenGUI");
// LoadingScreenGuiResource (LoadingScreenGuiImage, 0x000AC83C) names the
// image of that target the main loop releases once the frame is done with it.
void LoadingScreenGuiHide();
void LoadingScreenGuiShow();
void* LoadingScreenGuiResource();
// The loading screen thread exists (its id, 0x00F9CDE8, is not zero).
bool LoadingScreenThreadRunning();
// The application's system poll (0x0045C6AC): false when it must stop.
bool AppPollSystemState();
// Callback run while the main thread blocks on a load (the loading screen
// sets its pump while it runs; null clears it). NOTE: the console keeps it
// in an engine wait record (0x011DE094 +0x14); nothing in the port calls
// RunLoadingScreenPump yet.
void SetLoadingScreenPump(void (*pump)());
void RunLoadingScreenPump();
// The physics memory system collects its free blocks (Havok
// hkMemorySystem::getInstance() 0x007D3B80, virtual slot 16).
void PhysicsMemoryGarbageCollect();

} // namespace sly
