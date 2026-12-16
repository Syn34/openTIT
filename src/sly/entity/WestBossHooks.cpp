// openTIT - TODO stubs for the West boss hooks (see WestBossHooks.h).
#include "sly/entity/WestBossHooks.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/Character.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/physics/PhysicsWorld.h"

namespace sly {
namespace entity {

// TODO(character +0x180 slots 11/4: player control component)
void CharacterSetDefaultControl(Entity* character, bool enabled)
{
    (void)character;
    (void)enabled;
}

namespace {
constexpr uint32_t kProp_OwnerType = 0xA734004Du;     // "OwnerType"
constexpr uint32_t kProp_OwnerPtr = 0x91C7CF5Bu;      // "OwnerPtr"
constexpr uint32_t kOwnerType_Entity = 0x7A30D7E3u;   // "Entity"
constexpr uint32_t kBossBodyLayer = 3;
constexpr uint8_t kBossBodyQuality = 9;
} // namespace

void* WestBossCreateBody(const ape::Vec3& halfExtents, const ape::Matrix34& transform, const char* name,
                         Entity* owner)
{
    physics::BodyInfo info;
    info.shape = physics::Shape::MakeBox(halfExtents);
    info.motionType = physics::MotionType::Keyframed;
    info.qualityType = kBossBodyQuality;
    info.filterInfo = physics::MakeFilterInfo(kBossBodyLayer, 0);
    auto* body = new physics::Body(info);
    body->SetName(name);
    body->SetProperty(kProp_OwnerType, kOwnerType_Entity);
    body->SetProperty(kProp_OwnerPtr, reinterpret_cast<uintptr_t>(owner));
    body->SetTransform(transform);
    physics::EnsureWorld().Add(body);
    return static_cast<physics::WorldObject*>(body);
}

void WestBossDestroyBody(void* object)
{
    auto* body = static_cast<physics::WorldObject*>(object);
    if (!body)
        return;
    if (physics::World* world = body->GetWorld())
        world->Remove(body);
    body->RemoveProperty(kProp_OwnerType);
    body->RemoveProperty(kProp_OwnerPtr);
    body->RemoveReference();
}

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
