// openTIT - Calls from the West boss (WestBoss.h) into other systems; each
// names the console function or field.
#pragma once

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace sly {
namespace entity {

class Entity;
class EntityDef;

// The player character's default control (character +0x180, slots 11 and
// 4): the West boss hands it back when it stops an attack.
void CharacterSetDefaultControl(Entity* character, bool enabled);
// The boss's keyframed box body (inline in 0x000B8028): an hkpBoxShape of
// `halfExtents` in an hkpRigidBody (0x0091E100; motion type 4, quality 9,
// collision layer 3) named `name` (0x007CE950), with the owner properties
// (OwnerType "Entity", OwnerPtr `owner`, 0x0093FE00), placed at `transform`
// (0x0091EAB8) and added to the world (0x0092F2A8).
void* WestBossCreateBody(const ape::Vec3& halfExtents, const ape::Matrix34& transform, const char* name,
                         Entity* owner);
// Takes the body out of the world (0x0092FFC8), drops the owner properties
// (0x0093FED8) and the reference (0x007D4EA8).
void WestBossDestroyBody(void* body);
// Fires a projectile of `def` (0x000EDE30): from `frame`, along `direction`
// at `speed`, homing on `target` when given. Null when nothing spawned.
Entity* SpawnBossProjectile(float speed, EntityDef* def, Entity* owner, const ape::Matrix34& frame,
                            const ape::Vec3& direction, Entity* target);
// Projectile word +0x264: seconds before the projectile gives up.
void ProjectileSetLifetime(Entity* projectile, float seconds);
// Swaps the player character to definition `def` (0x00124D58) and puts it
// in state 1 of layer 0 with its body (slot 16) in mode 2 (0x00261328).
void CharacterSwapForBossEnd(Entity* character, EntityDef* def);
// Launch speeds of the furnace push (boss definition +0x2F0..+0x2F8): a
// character standing `highOffset` or more above the furnace gets the second.
struct WestBossPush {
    float lowSpeed = 0.0f;
    float highOffset = 0.0f;
    float highSpeed = 0.0f;
};
// Throws the character along the forward axis of `from` (0x0012BCA8) at
// `angle` radians above the ground.
void CharacterKnockAway(Entity* character, const ape::Matrix34& from, float angle, const WestBossPush& push);

} // namespace entity
} // namespace sly
