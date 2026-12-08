// openTIT - TODO stubs for the West boss hooks (see WestBossHooks.h).
#include "sly/entity/WestBossHooks.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/Character.h"
#include "sly/components/PhysicsComponent.h"

namespace sly {
namespace entity {

// TODO(character +0x180 slots 11/4: player control component)
void CharacterSetDefaultControl(Entity* character, bool enabled)
{
    (void)character;
    (void)enabled;
}

// TODO(0x000B8028 Havok box body: hkpBoxShape 0x00899720, hkpRigidBody 0x0091E100)
void* WestBossCreateBody(const ape::Vec3& halfExtents, const ape::Matrix34& transform, const char* name,
                         Entity* owner)
{
    (void)halfExtents;
    (void)transform;
    (void)name;
    (void)owner;
    return nullptr;
}

// TODO(0x0092FFC8 / 0x0093FED8 / 0x007D4EA8 Havok world removal and release)
void WestBossDestroyBody(void* body) { (void)body; }

// Projectile spawn (SpawnProjectile, 0x000EDE30).
Entity* SpawnBossProjectile(float speed, EntityDef* def, Entity* owner, const ape::Matrix34& frame,
                            const ape::Vec3& direction, Entity* target)
{
    return SpawnProjectile(speed, def, owner, frame, direction, 0, target, nullptr, true);
}

// TODO(projectile entity +0x264)
void ProjectileSetLifetime(Entity* projectile, float seconds)
{
    (void)projectile;
    (void)seconds;
}

void CharacterSwapForBossEnd(Entity* character, EntityDef* def)
{
    auto* player = static_cast<Character*>(character);
    player->SwapCharacter(def, false);
    player->SetState(0, 1);
    if (EntityComponent* body = player->GetComponent00())
        static_cast<components::PhysicsComponent*>(body)->SetMovementMode(components::kPhysMode_Air);
}

// TODO: the push velocity of StepPushPlayer (boss definition +0x2E8..+0x2F8),
// then Character::Launch.
void CharacterKnockAway(Entity* character, const ape::Vec3& from, float angle)
{
    (void)character;
    (void)from;
    (void)angle;
}

} // namespace entity
} // namespace sly
