// openTIT - Calls out of the actor classes (sly/entity) into modules that are
// not ported yet. Each is a TODO stub in ActorHooks.cpp naming the console
// function.
#pragma once

#include <cstdint>

#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMath.h"

namespace sly::objects { struct TriggerVolume; }
namespace ape { class ApeAnimScriptInstance; }

namespace sly {
namespace entity {
class Entity;
class EntityComponent;

// Interaction component: ends the current use (0x002B7704): the owner is told
// (slot 63), a character user leaves its interaction state and is let go, the
// user is forgotten and nothing is offered any more.
void InteractionStop(EntityComponent* interaction);

// Skin component (type 0x13) of a weapon: the collision group its shots
// ignore (+0x4D8) and the callback told of each shot (+0x500; descriptor
// stored on the console).
void SkinSetOwnerGroup(EntityComponent* skin, uint32_t group);
void SkinSetShotCallback(EntityComponent* skin, void (*callback)(Entity* owner));
// Skin component: the entity its shots aim at (0x00296758; third argument 0).
void SkinSetTarget(EntityComponent* skin, Entity* target);
// Light component (type 0x14, the sentry light's cone): half angle in
// degrees (0x0028BC28) and length (0x0028A590) of the cone, the alert
// colours (0x00289DC4), and whether `entity` is inside the cone (0x0028A300).
void LightSetHalfAngle(EntityComponent* light, float degrees);
void LightSetLength(EntityComponent* light, float length);
void LightSetAlert(EntityComponent* light, bool alert);
bool LightContains(EntityComponent* light, Entity* entity);
// Weapon component: the direction a shot must leave in to reach its target
// (ballistic aim, 0x00296910); false when there is none.
bool SkinLaunchDirection(EntityComponent* skin, ape::Vec3& direction);

// Puts the safe's per-frame callback (descriptor 0x00F33C18, 0x001E9C64)
// on the game world's callback list 3 (0x0046B5F8); GameWorldDequeueSafeCallback
// takes it off again.
void GameWorldQueueSafeCallback(Entity* safe);

// Trigger volumes the sound actors build for their damage/wind triggers,
// both with collision filter 0 and not yet in the world: an axis-aligned
// box phantom (hkpAabbPhantom 0x009256C0, 0xD0 bytes) or a box shape
// (hkpBoxShape 0x00899720 with the default convex radius) in a simple
// shape phantom at `transform` (0x00926564; the shape reference is dropped
// once the phantom holds it). Null when the volume cannot be created.
objects::TriggerVolume* CreateAabbTriggerVolume(const ape::Aabb& box);
objects::TriggerVolume* CreateBoxTriggerVolume(const ape::Vec3& halfExtents, const ape::Matrix34& transform);

// The spline instance held by the script's object variable `name`
// (ApeAnimScriptInstance::FindVar 0x004BB4B4, variable type 5 whose object
// is of world object type 0xD), or null.
void* ScriptVarSplineInstance(ape::ApeAnimScriptInstance* script, uint32_t name);
// The rigid body a character rides (component 0x2D +0x48, layer 0 state 6
// with layer 1 state 1), or null.
void* CharacterRiddenBody(Entity* character);
// The rigid body a character stands on: the support of its slot 16
// component (+0x1A0 bits 28-30 == 1, slot 3 record with bits 30/31 set and a
// body holder at +0x30), or null.
void* CharacterSupportBody(Entity* character);

} // namespace entity
} // namespace sly

namespace sly {
struct AppPlayer;
namespace entity {
// The motion sensor samples of a local player's pad over the last `window`
// seconds (0x0046426C on the player's sample history, app player +0x50,
// after the pad's slot 12 says it has a sensor). Fills up to `maxSamples`
// and returns how many; false without sensor data.
bool AppPlayerMotionSamples(AppPlayer& player, float window, ape::Vec3* out, int maxSamples, int& count);
} // namespace entity
} // namespace sly
