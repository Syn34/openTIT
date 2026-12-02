// openTIT - TODO stubs for the West boss hooks (see WestBossHooks.h).
#include "sly/entity/WestBossHooks.h"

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

// TODO(0x000EDE30 projectile spawn)
Entity* SpawnBossProjectile(float speed, EntityDef* def, Entity* owner, const ape::Matrix34& frame,
                            const ape::Vec3& direction, Entity* target)
{
    (void)speed;
    (void)def;
    (void)owner;
    (void)frame;
    (void)direction;
    (void)target;
    return nullptr;
}

// TODO(projectile entity +0x264)
void ProjectileSetLifetime(Entity* projectile, float seconds)
{
    (void)projectile;
    (void)seconds;
}

// TODO(0x00124D58 character definition swap, 0x00261328 body mode)
void CharacterSwapForBossEnd(Entity* character, EntityDef* def)
{
    (void)character;
    (void)def;
}

// TODO(0x0012BCA8 character launch)
void CharacterKnockAway(Entity* character, const ape::Vec3& from, float angle)
{
    (void)character;
    (void)from;
    (void)angle;
}

} // namespace entity
} // namespace sly
