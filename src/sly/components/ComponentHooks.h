// openTIT - Calls out of the component code into systems that are not
// ported yet. Each is a TODO stub until its owner exists.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstddef>
#include <cstdint>

namespace ape { namespace xml { class XmlElement; } }
namespace sly { namespace entity { struct ComponentDesc; class Entity; class EntityComponent; class EntityDef; class EntityListener; } }
namespace ape::world { class ApeObj; }
namespace ape::anim { class AnimClipManager; }
namespace agl { class AglMaterial; }
namespace sly::camera { class BinocucomCameraMode; struct ShoulderSettings; }
namespace agl { class AglTexture; }
namespace sly { namespace anim { class AnimController; } }
namespace sly { class GameEventListener; }
namespace ape { class ApeAnimScript; class ApeAnimScriptInstance; class ApeRefCounted; class ApeGuiObject; }

namespace sly {
namespace components {

// -- radar paths ------------------------------------------------------------------------
// Length of a NavPower agent's current path: from its next point through up
// to 100 path points (0x006C0340 / 0x006C1FC0).
float NavAgentPathLength(void* agent);
// The radar guide entity's anchor frame (+0x160, 0x00760DBC) and its alpha
// (virtual slot 71 of the guide's class). NOTE: the guide class is not ported.
void RadarGuideSetAnchor(entity::Entity* guide, const ape::Matrix34& frame);
void RadarGuideSetAlpha(entity::Entity* guide, uint8_t alpha);

// Physics world of the running level (game world 0x00F65CA0 +0x1281D4).
void* LevelPhysicsWorld();

// AI brain of a ControlAI component fills the control input (0x000250A0).
void AIBrainFillInput(void* brain, void* input);
// Anim trees and blend maps by name (0x003482B0 / 0x00348650).
void* FindAnimTree(uint32_t nameHash);
void* FindAnimBlendMap(uint32_t nameHash);
// Anim set slots of the game (the AnimClipManager reached through
// 0x00F557F8). NOTE: the port hands out ape::anim::g_animClipManager.
ape::anim::AnimClipManager* GameAnimClipManager();
// 0x00351A40: creates a controller's layers from an anim tree.
void AnimControllerBuildLayers(anim::AnimController* controller, void* tree);
// 0x004A59B4: material named `name` of a geometry instance (null if none).
agl::AglMaterial* GeomFindMaterial(ape::world::ApeObj* geom, uint32_t name);
// 0x0046B5F8 on the game world: `callback(owner, context)` runs on world
// callback list `list` later this frame.
void QueueWorldCallback(int list, void* callback, void* context, entity::Entity* owner);
// 0x0046B7A4 on the game world: takes `callback(owner, context)` off list `list`.
void DequeueWorldCallback(int list, void* callback, void* context, entity::Entity* owner);
// IK component update (0x002934E0) and vortex pull (0x002B0B10) are not ported.

// -- HUD markers ---------------------------------------------------------------------
// 0x00367900: instance of the HUD template `templateName` registered as
// `name`; null when the template is missing.
void* HudCloneObject(uint32_t templateName, uint32_t name);
// HudObject state (+0xA0 >> 1): 0 while idle.
uint32_t HudObjectAnimState(void* hudObject);
// 0x00362BEC: hides the element at once; 0x0036325C: hide/show request;
// slot 5: (de)activates it.
void HudObjectHideNow(void* hudObject);
void HudObjectShow(void* hudObject, bool a, bool intro, bool b);
void HudObjectSetActive(void* hudObject, bool active);
// Colour override of a marker (0x00257910): with `enable` the element's
// highlight material is copied into the record (made on first use) and the
// record is linked to the element; without, the original is restored.
struct MarkerColorOverride {
    void* hudObject = nullptr;   // +0x00 element whose material is overridden (null: none)
    void* material = nullptr;    // +0x04 private copy of the material
};
void MarkerSetColorOverride(void* hudObject, MarkerColorOverride& record, bool enable);
// 0x0046B7A4 on the game world (list 6, callback 0x00F357E0): forgets a
// colour override record; the copied material is released by slot 2.
void GameWorldForgetColorOverride(MarkerColorOverride& record);
// 0x002BB768: queues draw requests (world call buffer, 0x18-byte request
// 0x005A1584) for the geometry of `object` and its geometry children whose
// mesh material is flagged, every mesh drawn with `material` and its colour.
void QueueMaterialOverrideDraw(ape::world::ApeObj* object, agl::AglMaterial* material);
void MaterialRelease(void* material);

// -- entities ------------------------------------------------------------------------
// 0x000DCA20: runs `script` as a child of the entity's own anim script.
ape::ApeAnimScriptInstance* EntityStartScript(entity::Entity* entity, ape::ApeAnimScript* script);
// The entity's world object (+0xA0) as an anim script object reference.
ape::ApeRefCounted* EntityScriptObject(entity::Entity* entity);
// Entity virtual slot 24 (+0x60): NOTE: busy / engaged flag (base 0x007377D8).
void EntitySetBusy(entity::Entity* entity, bool busy);
// Gadget component (type 0x1A) word +0xF4 bits 20-27: the gadget mode.
uint32_t GadgetMode(entity::EntityComponent* gadget);

// -- event listener groups -------------------------------------------------------------
// Game-side listener object embedded in components (base 0x0048F27C,
// destructor 0x0048F6B0): members of a listener group receive the messages
// posted to it (0x00470660). 0x0048FA54 joins a group, 0x0048F298 leaves all.
void ListenerJoinGroup(GameEventListener* listener, uint32_t group);
// What a listener receives (sender entity, group key, message, argument).
struct ListenerMessage {
    entity::Entity* sender = nullptr;   // +0x00
    uint32_t key = 0;                   // +0x04
    uint32_t message = 0;               // +0x08
    uint32_t argument = 0;              // +0x0C
};
void ListenerLeaveGroups(GameEventListener* listener);
// Entity world object (slot 36) word +0x2C: render layer.
void EntitySetRenderLayer(entity::Entity* entity, uint32_t layer);

// -- marker geometry ---------------------------------------------------------------
// The geometry a contextual marker shows: the placed instance of that name
// (made visible and asked for its type-7 object, virtual slot 14), else a new
// instance of the geometry definition (0x005A05E8); null when neither exists.
ape::world::ApeObj* MarkerGeometry(uint32_t geomName);
// Locator of the owner's world object definition (+0xD0 +0x6C) by name
// (ApeLocatorSet::Find), or null.
void* EntityFindLocator(entity::Entity* entity, uint32_t name);

// -- projectiles -----------------------------------------------------------------------
// Muzzle transform of the owner's active weapon (skin component, weapon slot
// `slot`; WeaponComponent::MuzzleFrame).
void SkinWeaponMuzzle(entity::EntityComponent* skin, ape::Matrix34& muzzle, uint32_t slot);
// World frame of an attach point an entity handed out (entity slot 70; a
// physics body whose transform sits at +0xF0).
ape::Matrix34 AttachPointTransform(const void* attachPoint);
// Skin component +0x4F0: index of the active weapon slot.
uint32_t SkinActiveWeaponSlot(entity::EntityComponent* skin);
// 0x000EDE30: spawns a projectile of `def` (a projectile definition, def
// flags 0x2000) fired by `owner` at `transform` with `velocity` towards
// `target` ("EntityCompWeapon_Proj_%i"); null if nothing was spawned.
entity::Entity* SpawnWeaponProjectile(float speed, entity::EntityDef* def, entity::Entity* owner,
                                      const ape::Matrix34& transform, const ape::Vec3& velocity,
                                      const ape::Matrix34& target);
// The frame a weapon point aims a shot at its target with (0x00250AF0 on
// the weapon component), and the launches of the aimed (1, 0x000EEE80) and
// direct (2, 0x000EE710) launch types from the weapon's point `point`.
ape::Matrix34 WeaponAimFrame(entity::EntityComponent* weapon, uint32_t point);
// `muzzle` is the frame the shot leaves from (the weapon's muzzle frame);
// `muzzleSpeed` is the speed of a direct launch.
entity::Entity* SpawnLaunchedProjectile(int launchType, entity::EntityComponent* weapon, uint32_t point,
                                        entity::Entity* target, const ape::Matrix34& muzzle,
                                        float muzzleSpeed = 0.0f);
// A homing shot (0x000EDE30 with a target entity): towards `target`.
entity::Entity* SpawnHomingProjectile(float speed, entity::EntityDef* def, entity::Entity* owner,
                                      const ape::Matrix34& transform, const ape::Vec3& velocity, uint32_t group,
                                      entity::Entity* target, const ape::Matrix34* aim);
// Projectile word +0x25C (the weapon's tag, weapon component +0x4F8).
void ProjectileSetTag(entity::Entity* projectile, uint32_t tag);
// Point instance of the loaded level by name (instance list 0x00F8F154);
// null if there is none. Its world transform is at +0x50.
void* FindPointInstance(uint32_t name);
const ape::Matrix34& PointInstanceTransform(void* point);
// Turret-like owners (type bit 57) aim at a point before firing: 0x001CF620
// sets the wanted direction, 0x001CF690 tells whether the aim has reached it.
void TurretAimAt(entity::Entity* turret, const ape::Vec3& point);
bool TurretIsAimed(entity::Entity* turret);

// <BossGrizz> component parser (forwards to levels::ai::ParseBossGrizzComponentDesc).
entity::ComponentDesc* ParseBossGrizzComponentDescHook(ape::xml::XmlElement* root, ape::xml::XmlElement* elem,
                                                       uint8_t scope);

// -- interaction bodies -------------------------------------------------------------
// The interaction component's proximity body (0x002587C0): a fixed rigid body
// with a sphere shape of radius 0.5 (hkpSphereShape 0x0089FE70, collision
// layer 0x19) at `position`, named `name` (0x007CE950), marked as belonging to
// `owner` (the "OwnerType" 0xA734004D / "OwnerPtr" 0x91C7CF5B properties,
// 0x0093FE00) and added to the level's physics world (0x0092F2A8).
void* CreateInteractionBody(const char* name, const ape::Vec3& position, entity::Entity* owner);
// Takes it out of the world (0x0092FFC8), clears the two properties
// (0x0093FED8) and drops the reference (0x007D4EA8).
void ReleaseInteractionBody(void* body);
// Object variable of an anim script holding a world object (the contextual
// marker). NOTE: the port's object variables hold ApeRefCounted references
// while world objects are ApeBase; until the two meet, these keep the
// object beside the variable. Get returns the object the variable holds
// (null when none), Set replaces it (adding a reference to the new object;
// the old one is not released, the caller does that).

// -- buoyancy ------------------------------------------------------------------------
// The two bodies of the event the buoyancy component's listener gets when a
// contact goes away (+0x08 / +0x0C, each resolved to the body owning its
// collidable; null for other collidable kinds).
void* ContactRemovedEventBody(const void* event, int index);
// hkpRigidBody::setPositionAndRotation (0x0091ECA8).
void RigidBodySetPositionAndRotation(void* body, const ape::Vec3& position, const ape::Vec4& rotation);
// 0x0057C408: advances the procedural animation of a render node by dt and
// returns its transform (identity without one).
void RenderNodeAnimate(float dt, void* renderNode, ape::Matrix34& out);
// The hkHalf +0x19B of a rigid body (0x007EE08C; NOTE: see
// entity::RigidBodySetHalf19A for its neighbour).
void RigidBodySetHalf19B(void* body, float value);
// Mass of a rigid body entity (type bit 5; 0x001FB178 / 0x001FB1C8).
float RigidEntityMass(entity::Entity* entity);
void RigidEntitySetMass(entity::Entity* entity, float mass);
// Gravity of the level's physics world.
ape::Vec3 PhysicsWorldGravity();
// Clears the halfword +0x1FE of a rigid body (Havok field not identified).
void RigidBodyClearHalf1FE(void* body);
// Marks the culling bounds of the object's render node (byte +0x1C bit 5 of
// its ApeRenderNodeBounds entry). NOTE: meaning unknown, renderer owned.
void RenderNodeBoundsSetFlag20(ape::world::ApeObj* object);

// Entities of type bit 2 (class not identified) get bit 31 of their word
// +0x18C set when a buoyancy component takes them over.
void EntityTypeBit2MarkFloating(entity::Entity* entity);

// -- character physics component (type 0, vtable 0x00B1BF48, not ported) ---------------
// The character's rigid body (hkpCharacterRigidBody::getRigidBody 0x009D19C8
// on +0x20), null without one.
void* PhysicsComponentBody(entity::EntityComponent* physics);
// Collision filter word of the character's body (+0x1AC).
uint32_t PhysicsComponentFilterInfo(entity::EntityComponent* physics);
// Position of the character's body (+0x1E0).
ape::Vec3 PhysicsComponentPosition(entity::EntityComponent* physics);
// The character stands on something (+0x20 names the support).
bool PhysicsComponentHasSupport(entity::EntityComponent* physics);
// Offset of the body from its support point (+0x210).
ape::Vec3 PhysicsComponentSupportOffset(entity::EntityComponent* physics);
// The component's up direction for its current mode (0x0026A42C: mode
// constants for modes 4 and 5, the wall climb component's normal in mode
// 6, else the vector +0x1B0).
ape::Vec3 PhysicsComponentUp(entity::EntityComponent* physics);

// State of layer 0 of the state machine at +0x18 of the player's component
// 0x25 (its slot 8); -1 without the component.
int PlayerComponent25State(entity::Entity* player);
// Owners with entity type bit 45 keep the number of steps of their damage
// sequence (+0x1D4).
void OwnerSetStepCount(entity::Entity* owner, int32_t count);
// A projectile entity is done (state word +0x190 == 2).
bool ProjectileFinished(const entity::Entity* projectile);
// -- binocucom -------------------------------------------------------------------------
// The binocucom's target list (object 0x00F64C20 +0x48, its slot 15 fills
// an array of 0x80-byte records: entity +0x08, "fully in view" +0x74) has
// `entity` fully in view.
bool BinocucomHasInFullView(const entity::Entity* entity);
// A new binocucom view for the game camera (camera::BinocucomCameraMode,
// constructor 0x0010BD88, 0x2B0 bytes) looking for `player`, starting at
// `viewPoint` when given; null when it cannot be built.
camera::BinocucomCameraMode* CreateBinocucomCameraMode(entity::Entity* camera, entity::Entity* player,
                                                       ape::world::ApeObj* viewPoint);
// Asks the application to copy the next presented frame into `target`
// (0x004645A0 on the app record 0x010B19E0: request byte +0x5E3C, image
// +0x5E38 = the texture's image at +0x38). The binocucom takes its photos
// this way. NOTE: the port's frame loop has no capture yet.
void RequestFrameCapture(agl::AglTexture* target);
// The game camera entity (game world +0x1281E0), may be null.
entity::Entity* GameCameraEntity();
// Radar component (type 0x18): lets its paths show again
// (RadarComponent::pathsVisible, byte +0x922 bit 6).
void RadarRequestRefresh(entity::EntityComponent* radar);
// The guide entity of a radar path is reset when the radar hides (its
// virtual slots 71 with (0, 0) and 32 with (0x8B3BD7A1, true)). NOTE: the
// guide's class is not identified.
void RadarGuideHide(entity::Entity* guide);
// Byte 0x0106C3B4 of the HUD module: the radar leaves the coin counter
// alone while it is set. NOTE: meaning unknown.
bool HudCoinCounterLocked();
// The AI controller listening to an entity ignores hits until its state
// changes (AIController::kF1_HitLocked, +0x131 bit 4).
bool ListenerHitLocked(const entity::EntityListener* listener);
// The radar button of the owner's controller (the input source depends on
// the owner's entity type: entity +0x17C, +0x3B8, +0x190 or +0x264, flag
// bits of its state). False when the owner has no such source.
bool RadarButtonHeld(entity::Entity* owner, bool* held);
// Radar activations counted for the "Compass" trophy (the profile record's
// PlayerProgress::radarActivations, -1 once awarded), or null.
int16_t* ProfileRadarActivations(uint8_t profile);
// Display time of the treasure status text ("Goal.Ticker.DisplayTime").
float HudTreasureTextTime();
// The safe entity of the job manager's safe source (its +0x08).
void* SafeSourceEntity(const void* source);
// Sets flag 8 of every material of every LOD mesh of a geometry clone's
// definition (byte +0x64 of the material). NOTE: renderer flag, meaning
// unknown; the radar sets it on its tinted path pieces.
void GeomMarkMaterialsTinted(ape::world::ApeObj* geometry);
// The HUD colour registered under `name` (a character name or "Safehouse",
// 0x004883C0: one tuning colour per known name), else `fallback`.
void NamedHudColor(uint32_t name, const uint8_t fallback[4], uint8_t out[4]);
// Marker definition of the safe marker ("Entity.Marker.SafeDef").
uint32_t RadarSafeMarkerDef();
// The binocucom's subtitle text object (GUI type 100): counted hold of its
// reveal (+0x10C).
void SubtitleTextHold(ape::ApeGuiObject* text, bool hold);
// A world object as the reference anim scripts bind their object variables
// to (null until the two object models meet).
ape::ApeRefCounted* WorldObjectScriptRef(ape::world::ApeObj* object);
// Queues a draw of `object` on the game world's render call buffer
// (0x00564FF8 on game world +0x1285E8 +8, draw function 0x005A1524).
void QueueObjectDraw(ape::world::ApeObj* object);

// -- shooting component ------------------------------------------------------------
// Over-the-shoulder camera settings of a character's definition (the block
// at CharacterDef +0x510, settings at +0x520), null when unknown.
const camera::ShoulderSettings* CharacterShoulderSettings(const entity::Entity* character);
// Collision group the shots of `shooter` ignore (the console reads +0x2C >> 16
// of the object entity slot 36 returns).
uint32_t ShooterCollisionGroup(entity::Entity* shooter);
// A super shot kill of `target` counts for the crack-shot award (slot 30 of
// the AI object at entity +0xF4).
bool CountsAsCrackShotKill(entity::Entity* target);
// Entities of type bit 5 with bit 7 of their half-word +0x1B0 set are not
// offered to the shooting lock-on.
bool EntityShootingIgnored(const entity::Entity* entity);

// -- projector pool ------------------------------------------------------------------
// Record of the world renderer's projector pool (0x40 records of 0x80 bytes,
// array at 0x011950A0 +0x0C, enabled by the byte 0x0119509C), filled each
// frame by the projector components.
struct RenderProjector {
    enum Flags : uint8_t {
        kFlag_Shown   = 0x01,
        kFlag_Option  = 0x02,   // render option 0xB1DE6A64. NOTE: meaning unknown
        kFlag_InUse   = 0x04,
    };
    uint8_t flags = 0;                   // +0x00
    int32_t projection = 0;              // +0x04 ProjectionKind
    ape::Vec3 eye{};                     // +0x10 projection frame (look-at form)
    ape::Vec3 target{};                  // +0x20
    ape::Vec3 up{};                      // +0x30
    ape::Vec3 lightDirection{};          // +0x40
    float nearZ = 0.0f;                  // +0x50
    float farZ = 0.0f;                   // +0x54
    float width = 0.0f;                  // +0x58
    float height = 0.0f;                 // +0x5C
    agl::AglTexture* texture = nullptr;  // +0x60
    uint8_t color[4] = {};               // +0x64 RGBA
    float cullDist = 0.0f;               // +0x68
    float cullRange = 0.0f;              // +0x6C
    float field_70 = 0.0f;               // +0x70 NOTE: meaning unknown
    float field_74 = 0.0f;               // +0x74 NOTE: meaning unknown
};
// 0x005ACF90: takes a cleared record of the pool for a projection kind;
// -1 when the pool is off or full.
int RenderProjectorAlloc(int32_t projection);
// 0x005AD0A0: gives the record back (texture dropped) and sets the handle to -1.
void RenderProjectorRelease(int32_t& handle);
// The record behind a handle, null for -1.
RenderProjector* RenderProjectorGet(int32_t handle);
// Light volume renderer's call buffer (0x00F64A54): `fn` runs on a copy of
// `data` once the renderer is done with the frame.
void QueueLightVolumeCall(void (*fn)(void* data), const void* data, size_t size);

} // namespace components
} // namespace sly
