// openTIT - Calls from the world object classes into systems outside this directory.
//
// Every function here stands for a console function or object member in another
// module (physics, navigation, audio, game events, ...).
// The comment on each names what it stands for.
#pragma once

#include "ape/core/ApeString.h"
#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMath.h"

#include <cstdint>

namespace sly { namespace audio { struct SoundName; struct SoundZone; struct MixState; class AudioBus; } }
namespace sly { namespace audio { struct SoundName; } class WindSystem; }

namespace sly { namespace entity { class Entity; class EntityDef; class GameCamera; class EntityListener; } }
namespace sly { namespace camera { class CameraMode; } }
namespace sly { namespace physics { class WorldObject; } }
namespace ape { namespace world { struct ApeEmitterCullList; } }

namespace sly {
namespace objects {

using entity::Entity;
using entity::EntityDef;

// ---------------------------------------------------------------------------
// Physics trigger volumes (Havok hkpAabbPhantom / hkpShapePhantom on the console)
// ---------------------------------------------------------------------------
struct TriggerVolume;   // opaque: the level's phantom object

// On the PC a volume handle is an object of the physics world
// (sly/physics/PhysicsWorld.h): a phantom, or the body a collidable belongs to.
physics::WorldObject* VolumeObject(const TriggerVolume* volume);
TriggerVolume* VolumeHandle(physics::WorldObject* object);

enum VolumeShapeKind : int32_t {
    kVolumeShape_Sphere = 0,
    kVolumeShape_Box    = 3,
    kVolumeShape_None   = 0x22,   // no usable shape (also the "not set up" value)
};

// Property keys stored on volumes (hkpProperty; the keys are HashNameNoCase values).
constexpr uint32_t kVolumeProp_ColFlags  = ape::NameHash("ColFlags");  // "ColFlags": collision layer 0..5
constexpr uint32_t kVolumeProp_OwnerType = ape::NameHash("OwnerType");
constexpr uint32_t kVolumeProp_OwnerPtr  = ape::NameHash("OwnerPtr");  // "OwnerPtr": the owning entity
constexpr uint32_t kVolumeOwner_Trigger  = ape::NameHash("Entity");  // OwnerType value for triggers

// hkReferencedObject::addReference / removeReference (0x007D48C4 / 0x007D4EA8).
void VolumeAddRef(TriggerVolume* volume);
void VolumeRelease(TriggerVolume* volume);
// Whether the volume is in the physics world (hkpWorldObject::m_world, +0x08).
bool VolumeIsInWorld(const TriggerVolume* volume);
// hkpWorld::addPhantom on the game's physics world (0x00931D10) / removePhantom (0x00931F00).
void VolumeAddToWorld(TriggerVolume* volume);
void VolumeRemoveFromWorld(TriggerVolume* volume);
// Collision filter word (+0x2C) and hkpWorld::updateCollisionFilterOnPhantom (0x009315F0).
void VolumeSetCollisionFilter(TriggerVolume* volume, uint32_t filterInfo);
// Property lookup (+0x7C list): value of `key`, or `fallback` when absent.
uint64_t VolumeGetProperty(const TriggerVolume* volume, uint32_t key, uint64_t fallback);
bool VolumeHasProperty(const TriggerVolume* volume, uint32_t key);
// hkpWorldObject::removeProperty (0x0093FED8) / addProperty (0x0093FE00).
void VolumeRemoveProperty(TriggerVolume* volume, uint32_t key);
void VolumeAddProperty(TriggerVolume* volume, uint32_t key, uint64_t value);
// Phantom listeners: drops every installed listener and installs the trigger's own
// (0x00928828 removePhantomListener, 0x009288D8 addPhantomListener).
void VolumeInstallListener(TriggerVolume* volume, Entity* trigger);
void VolumeRemoveListener(TriggerVolume* volume, Entity* trigger);
// World-space bounds of the volume (virtual +0x20 of the phantom).
ape::Aabb VolumeGetAabb(const TriggerVolume* volume);
// hkpAabbPhantom::setAabb (0x00924B90).
void VolumeSetAabb(TriggerVolume* volume, const ape::Aabb& box);
// Phantom type (virtual +0x1C): 0 an AABB phantom, 1/2 shape phantoms (simple,
// caching), others unknown.
int VolumeGetType(const TriggerVolume* volume);
// hkpShapePhantom::setTransform (0x00929E98).
void VolumeSetTransform(TriggerVolume* volume, const ape::Matrix34& m);
// Shape of a shape phantom (+0x10): its kind (+0x08), sphere radius (+0x10) and box
// half extents (+0x20).
VolumeShapeKind VolumeGetShapeKind(const TriggerVolume* volume);
float VolumeGetSphereRadius(const TriggerVolume* volume);
ape::Vec3 VolumeGetBoxHalfExtents(const TriggerVolume* volume);
// Name of the volume (+0x78, low bit masked off).
const char* VolumeGetName(const TriggerVolume* volume);
// Transform of a shape phantom (its motion state, +0x18).
ape::Matrix34 VolumeGetTransform(const TriggerVolume* volume);
// Collidables currently overlapping the volume (virtual +0x4C fills an hkArray).
// Returns the number written to `out` (at most `capacity`).
int VolumeGetOverlaps(TriggerVolume* volume, const void** out, int capacity);
// World object of a collidable (hkpCollidable::getOwner) and its type (+0x18:
// 1 rigid body, 2 phantom).
TriggerVolume* CollidableWorldObject(const void* collidable, int* type);

// ---------------------------------------------------------------------------
// Navigation obstacles (0x000110EC AddNavObstacle / 0x000112D8 RemoveNavObstacle)
// ---------------------------------------------------------------------------
struct NavObstacleHandle { void* obstacle = nullptr; };
// Registers an obstacle box of `size` centred on `transform` (id 0xFFFF).
NavObstacleHandle NavAddObstacle(const ape::Matrix34& transform, const ape::Vec3& size,
                                 const char* name);
void NavRemoveObstacle(NavObstacleHandle& handle);
// Pending-trigger bookkeeping of entities with flags2 bit 3 (0x0012E824 add,
// 0x0012E8B0 remove): the entity remembers triggers it is queued in.
void EntityTrackTrigger(Entity* entity, Entity* trigger);
void EntityUntrackTrigger(Entity* entity, Entity* trigger);
// Frees the trigger's watcher adapter (PC only; called by ~TriggerBase).
void ReleaseTriggerWatcher(Entity* trigger);

// ---------------------------------------------------------------------------
// Game events (0x0046502C entered, 0x00465124 all-entered, 0x004650A8 left;
// queued through 0x00482D14 on the game world)
// ---------------------------------------------------------------------------
enum TriggerEventKind {
    kTriggerEvent_Entered,
    kTriggerEvent_AllPlayersEntered,
    kTriggerEvent_Left,
    kTriggerEvent_Alert,              // 0x00464F88: a player was spotted by an alert volume
};
void PostTriggerEvent(TriggerEventKind kind, Entity* trigger, uint8_t playerIndex);
// Number of local players (game world byte +0x1D).
int GetPlayerCount();

// ---------------------------------------------------------------------------
// Characters, jobs, world lookups
// ---------------------------------------------------------------------------
// Whether a player character is currently disguised (0x00129894).
bool IsCharacterDisguised(const Entity* character);
// Spline instance by name hash (the instance map of 0x00F8F158; the camera
// triggers and the lasers move along them).
void* FindSplineDef(uint32_t nameHash);
// Job manager (0x00F64C20): the job named `jobNameHash` (0x002E1220), or null.
void* FindJob(uint32_t jobNameHash);

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------
// New reference to the sound `soundHash` of bank `bankHash` (0x00446984).
audio::SoundName* FindSoundName(uint32_t soundHash, uint32_t bankHash);
// Starts a positional sound (0x0044C474) inside a sound volume, with its
// falloff given by 'attenuator'; returns the voice id (0 if none).
uint32_t PlaySound3D(audio::SoundName* sound, const ape::Vec3& position, float volume,
                     audio::AudioBus* soundVolume, Entity* attenuator);
// Moves / re-levels a playing positional voice (0x0044C758).
void SetVoice3D(uint32_t voice, const ape::Vec3& position, float volume, float spread);
// Listener position (game world block +0x128260).
ape::Vec3 GetListenerPosition();
// The local player entity (game world +0x1078).
Entity* GetPlayerEntity();

// Sound zones and mix states (sly/game audio).
using SoundZone = audio::SoundZone;   // sly/game/SoundZones.h
using MixState = audio::MixState;     // sly/game/AudioSystem.h
SoundZone* FindSoundZone(uint32_t nameHash);          // 0x0044C404
MixState* FindMixState(uint32_t nameHash);            // 0x0044C43C
float SoundZoneFadeDistance(const SoundZone* zone);   // zone +0x10
float SoundZoneRadius(const SoundZone* zone);         // zone +0x00
float SoundZoneFadeCurve(const SoundZone* zone);      // zone +0x04
// Head of the zone's list of active triggers (+0x70), as an opaque node pointer.
void* SoundZoneActiveTrigger(const SoundZone* zone);
void SetSoundZoneActiveTrigger(SoundZone* zone, void* trigger);
void SoundZoneActivate(SoundZone* zone);              // 0x00441C68
void SoundZoneDeactivate(SoundZone* zone);            // 0x00441CB8
void SoundZoneSetWeight(SoundZone* zone, float weight); // 0x00441D18
void MixStatePush(MixState* mix, float fadeTime);     // 0x0044D5BC
void MixStatePop(MixState* mix, float fadeTime);      // 0x0044D614

// ---------------------------------------------------------------------------
// Anim scripts run by entities
// ---------------------------------------------------------------------------
// Starts `script` on the entity (0x000DCA20 with (0, 1)) and returns the
// instance; bit 9 of the instance word +0x88 pauses it.
void* EntityStartScript(Entity* entity, void* script);
void ScriptInstanceSetPaused(void* instance, bool paused);
// ApeAnimScriptInstance::SetStateAndUpdate (0x004CF988) on an instance from
// EntityStartScript.
void ScriptInstanceSetStateAndUpdate(void* instance, uint32_t stateHash);
// Hands an emitter instance the particle cull list it is drawn with, or none
// (ApeEmitterInstance::SetCullList 0x005A4890). Weather emitters get the
// level's list (0x01193088: the camera instance list plus its cull boxes).
void EmitterSetCameraList(ape::world::ApeObj* emitter, const ape::world::ApeEmitterCullList* list);
// The level's emitter cull list (0x01193088) and whether it holds any camera
// instance (its 16-bit count at +4).
const ape::world::ApeEmitterCullList* LevelEmitterCullList();
bool LevelHasCameraInstances();

// Script variables of an entity script instance: the object held by an object
// variable (0x004A66D0) and its setter (0x004A65F0, the entity's world object).
Entity* ScriptGetEntityVar(void* instance, uint32_t varName);  // sly::GetScriptEntityVar
void ScriptSetEntityVar(void* instance, uint32_t varName, Entity* entity);
// ApeAnimScriptInstance::SetStateAndUpdate by state name (0x004CF988).
void ScriptSetState(void* instance, uint32_t stateName);
// The trigger variable (type 15, name 0x70D68D3A) that scripts started by a
// trigger use to reach it.
void ScriptSetTriggerVar(void* instance, Entity* trigger);

// Volume shape type (phantom virtual slot 7: 0 AABB, 1-2 shape phantoms) and
// world transform of shape phantoms (+0xA0).
int VolumeShapeType(const TriggerVolume* volume);
ape::Matrix34 VolumeWorldTransform(const TriggerVolume* volume);

// Wind fields owned by wind triggers (sly/game wind module, 0x004ACxxx):
// built from a transform and the trigger's definition (0x004ACD68), moved
// (0x004ACCD0), ticked (0x004AD7C8), entities added (0x004ADD68, returns
// false when refused) and removed (0x004AE160, `immediate`).
WindSystem* WindFieldCreate(const ape::Matrix34& transform, const EntityDef* def);
WindSystem* WindFieldCreate(const ape::Matrix34& transform, uint32_t group, uint32_t type, float strength,
                            float rampUp, float rampDown, float field5C);
void WindFieldDestroy(WindSystem* field);
void WindFieldSetTransform(WindSystem* field, const ape::Matrix34& transform);
void WindFieldUpdate(WindSystem* field, float dt);
bool WindFieldAddEntity(WindSystem* field, Entity* entity);
void WindFieldRemoveEntity(WindSystem* field, Entity* entity, bool immediate);
bool WindFieldHasEntity(const WindSystem* field, const Entity* entity);
void WindFieldSetEnabled(WindSystem* field, bool enabled);
// Parameters of a wind field made from code rather than a trigger (the
// dragon boss's breath wind): name, frame and strength / ramp tuning.
struct WindFieldParams {
    // 0x00767F08: fills every field.
    WindFieldParams(uint32_t nameHash, uint32_t field04, const ape::Matrix34& frame, float strength, float rampUp,
                    float rampDown, float field5C, float airDampeningTime, float airDampeningPercent, bool field68);

    uint32_t name = 0;                // +0x00
    uint32_t field_04 = 0;            // +0x04
    ape::Matrix34 frame{};            // +0x10 (rows copied without their fourth component)
    float strength = 0.0f;            // +0x50
    float rampUp = 0.0f;              // +0x54
    float rampDown = 0.0f;            // +0x58
    float field_5C = 0.0f;            // +0x5C
    float airDampeningTime = 0.0f;    // +0x60
    float airDampeningPercent = 0.0f; // +0x64
    bool field_68 = false;            // +0x68
};
// A wind field (0xB0 bytes) built from such parameters (0x004ACD68 with a
// parameter block).
WindSystem* WindFieldCreate(const WindFieldParams& params);
// Occupant capacity of wind triggers (global 0x00F64A30).
uint16_t WindTriggerCapacity();

// Entity::SetVisibilityDeferred (0x000DD02C): visible/awake state, optionally
// applied later.
void EntitySetVisibilityDeferred(Entity* entity, bool visible, bool deferred);
// Health of killable entities (+0x15C).
float EntityHealth(const Entity* entity);

// Jobs (game state 0x00F64C20): a job's state index (0x002D98A4: 0
// unavailable, 1 available, 2 complete), whether a job is running (+0x28),
// whether the game state blocks new jobs (bit 29 of +0x10), whether the
// entity may start this job (0x002E4ED0), and the start itself (0x002E1E98
// with the start goal).
int JobState(const void* job);
bool GameStateHasActiveJob();
bool GameStateJobsBlocked();
bool GameStateCanStartJob(Entity* entity, void* job);
void GameStateStartJob(Entity* entity, void* job, uint32_t startGoal);
// Ability byte of a character (+0x290 + index): bit 7 = locked, bit 6 = shown anyway.
uint8_t CharacterAbilityState(const Entity* character, int ability);
// Yes/no prompt of the game world (0x00489A60) offering the way back to the
// hideout (SlyGame::ReturnToHideout, 0x0048A2F8) for a missing ability.
void ShowJobPrompt(Entity* entity, const char* text, const char* buttons);

// Whether the game state's text display reports the message as already
// seen (0x002D9994 on game state +0x28 with a text field of that id, kind 13).
bool TextDisplayHasSeen(uint32_t messageId);
// Records the message as seen in the current job's text store (0x002D98DC
// on game state +0x28 with a text field of that id).
void TextDisplayMarkSeen(uint32_t messageId);
// Integer variable of an entity script instance (type 2), when it exists.
void ScriptSetIntVar(void* instance, uint32_t varName, int32_t value);
// Hands the values of the level placement named `nameHash` (map
// 0x01013B1C, when its flag bit 31 is set) to the script (0x0049FCC0).
void ScriptApplyNamedPlacement(void* instance, uint32_t nameHash);

// Second class word of an entity (+0xC8).
uint32_t EntityClass2(const Entity* entity);

// Game camera (game world +0x1281E0): removes a camera mode with a blend
// time (0x000FBB88, negative = default), and deletes a mode (virtual slot 1).
void CameraRemoveMode(void* mode, float blendTime);
void CameraModeDelete(void* mode);
// A "Spline" camera mode moving along `positionSpline` and looking along
// `targetSpline` at `target` (constructor 0x00108AF8 with its per-spline tag
// look-ups, camera module).
camera::CameraMode* NewSplineCameraMode(entity::GameCamera* camera, Entity* target,
                                        ape::world::ApeObj* positionSpline, ape::world::ApeObj* targetSpline);

// Resets a camera mode of type 1 (the mode class is not identified;
// 0x00108480, camera module).
void CameraModeType1Reset(camera::CameraMode* mode);

// Hit record an entity receives through its virtual slot 86 (record vtable
// 0x00B0DADC, the same layout as gameplay::HitInfo).
struct EntityHit {
    Entity* source = nullptr;     // +0x04
    uint32_t reactType = 0;          // +0x08
    uint16_t field_0C = 0;           // +0x0C
    uint8_t kind = 3;                // +0x0E bits 13-15
    bool fromPlayer = false;         // bit 12
    bool flag11 = false;             // bit 11 NOTE: meaning unknown
    bool flag10 = false;             // bit 10 NOTE: meaning unknown
    bool accepted = false;           // bit 8: set by the receiver when the hit landed
    ape::Vec3 direction = {0.0f, 0.0f, 0.0f, 0.0f};  // +0x10
    float amount = 0.0f;             // +0x20
    float knockback = 0.0f;          // +0x24
};
void EntityTakeHit(Entity* target, EntityHit& hit);

// -- death trigger reactions (DeathTrigger::OnEnter 0x0021C8B8) --------------------
// Character listener (+0xF4) slot 30 (+0x78). NOTE: meaning unknown; true
// when the character plays death reactions of its own (slot 41).
bool ListenerHasDeathReactions(entity::EntityListener* listener);
// Character listener slot 41 (+0xA4): plays reaction `reaction` (two zero
// arguments) with `value` (the surface height for falls, else 0).
void ListenerPlayReaction(entity::EntityListener* listener, uint32_t reaction, float value);
// The character's death state block (entity +0x14 with the offset at +6):
// the surface height (+0x48), the trigger's five flags (bits 29, 28, 25,
// 24, 22 of +0x40) and the damage (+0x20 for falls, +0x00 otherwise).
void CharacterSetDeathParams(Entity* character, float surfaceHeight, const bool flags[5], float damage, bool fall);
// Where the segment from `from` to `to` enters the volume's shape (shape
// virtual slot 6 in the phantom's frame); false when it misses.
bool VolumeCastRay(const TriggerVolume* volume, const ape::Vec3& from, const ape::Vec3& to, float* hitFraction);
// Definition word +0xBC bit 8 of an entity. NOTE: meaning unknown; such
// entities are not killed by death triggers.
bool EntityDefFlagBC100(const Entity* entity);
// Word +0x254 of an entity of type bit 13 (set to 4 by death triggers).
// NOTE: class and meaning unknown.
void EntitySetField254(Entity* entity, uint32_t value);

} // namespace objects
} // namespace sly
