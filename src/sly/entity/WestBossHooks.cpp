// openTIT - What the West boss asks of other systems (see WestBossHooks.h).
#include "sly/entity/WestBossHooks.h"
#include "ape/core/ApeString.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/Character.h"
#include "sly/components/PhysicsComponent.h"
#include "sly/physics/PhysicsWorld.h"

#include <cmath>

namespace sly {
namespace entity {

void CharacterSetDefaultControl(Entity* character, bool enabled)
{
    CharacterController* controller = static_cast<Character*>(character)->controller;
    if (!controller)
        return;
    controller->SetOption(enabled);
    controller->ResetState();
}

namespace {
constexpr uint32_t kProp_OwnerType = ape::NameHash("OwnerType");
constexpr uint32_t kProp_OwnerPtr = ape::NameHash("OwnerPtr");
constexpr uint32_t kOwnerType_Entity = ape::NameHash("Entity");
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

void ProjectileSetLifetime(Entity* projectile, float seconds)
{
    static_cast<PhysicalEntity*>(projectile)->lifetime = seconds;
}

void CharacterSwapForBossEnd(Entity* character, EntityDef* def)
{
    auto* player = static_cast<Character*>(character);
    player->SwapCharacter(def, false);
    player->SetState(0, 1);
    if (EntityComponent* body = player->GetComponent00())
        static_cast<components::PhysicsComponent*>(body)->SetMovementMode(components::kPhysMode_Air);
}

void CharacterKnockAway(Entity* character, const ape::Matrix34& from, float angle, const WestBossPush& push)
{
    const float level = std::cos(angle);
    ape::Vec3 direction{from.zAxis.x * level, std::sin(angle), from.zAxis.z * level, 0.0f};
    ape::Vec3Normalize(direction);
    const float height = character->Position().y - from.translation.y;
    const float speed = height >= push.highOffset ? push.highSpeed : push.lowSpeed;
    static_cast<Character*>(character)->Launch(
        ape::Vec3{direction.x * speed, direction.y * speed, direction.z * speed, 0.0f});
}

} // namespace entity
} // namespace sly
