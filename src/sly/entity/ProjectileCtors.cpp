// openTIT - Projectile constructors and their definitions' spawns
// (0x000F2488-0x000F4B40; see Projectiles.h).
#include "sly/entity/Projectiles.h"

#include "ape/math/ApeMath.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/objects/EntityPlacements.h"
#include "sly/objects/ObjectsHooks.h"

#include <cmath>

namespace sly {
namespace entity {

namespace {
constexpr float kPi = 3.1415927f;
constexpr float kTwoPi = 6.2831855f;

// Angle wrapped into [-pi, pi) the way the console does it (truncating division).
float WrapAngle(float angle)
{
    const float offset = angle >= 0.0f ? kPi : -kPi;
    const float shifted = angle + offset;
    return (shifted - std::trunc(shifted / kTwoPi) * kTwoPi) - offset;
}

// The spawn every projectile definition shares: the physical description,
// filled by the placement, then the entity.
template <class T>
Entity* SpawnPhysical(PhysicalEntityDef* def, EntityPlacement* placement, uint32_t typeBits)
{
    objects::PhysicalInstanceDesc desc(def->InstanceName(placement), def);
    desc.typeBits[0] |= typeBits;
    placement->FillInstanceDesc(desc);
    T* entity = new T(desc);
    entity->OnSpawn();
    return entity;
}
} // namespace

// @func 0x000F2488 Projectile::Projectile
Projectile::Projectile(const objects::PhysicalInstanceDesc& desc)
    : PhysicalEntity(desc)
{
    const ProjectileDef* projDef = Def();
    if (body && RigidBodyInWorld(body)) {
        launchVelocity = desc.settings.velocity;
        RigidBodySetLinearVelocity(body, launchVelocity);
    }
    launchTransform = desc.transform;
    side = ape::RandomInt(ape::g_gameRandom, 0, 1) == 1 ? 1.0f : -1.0f;
    if (projDef->field_1B4)
        roll = WrapAngle((1.0f - side) * (kPi * 0.5f));
    field_2C4 = ape::RandomRange(projDef->field_194, projDef->field_198, ape::g_gameRandom);
}

// @func 0x000F27D0 ProjectileDef::Spawn
Entity* ProjectileDef::Spawn(EntityPlacement* placement)
{
    return SpawnPhysical<Projectile>(this, placement, 0x6002);
}

SplineProjectile::SplineProjectile(const objects::PhysicalInstanceDesc& desc)
    : PhysicalEntity(desc)
{
    const auto* bDef = static_cast<const SplineProjectileDef*>(def);
    field_280 = ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f};
    sideScale = bDef->field_194;
    forwardScale = bDef->field_198;
    field_2A0 = bDef->field_19C;
    boostDuration = bDef->field_1A0;
    boostScale = bDef->field_1A4;
}

// @func 0x000F39D0 SplineProjectileDef::Spawn
Entity* SplineProjectileDef::Spawn(EntityPlacement* placement)
{
    return SpawnPhysical<SplineProjectile>(this, placement, 0x12002);
}

// @func 0x000F4A08 EntityProjectileMine::EntityProjectileMine
EntityProjectileMine::EntityProjectileMine(const objects::PhysicalInstanceDesc& desc)
    : PhysicalEntity(desc)
{
    const uint32_t pathName = Def()->splinePath;
    if (!pathName)
        return;
    spline = objects::FindSplineDef(pathName);
    if (spline)
        SetState(2);
    // else: "Can't find spline path '%u'for EntityProjectileMine" (stripped)
}

// @func 0x000F4B40 ProjectileMineDef::Spawn
Entity* ProjectileMineDef::Spawn(EntityPlacement* placement)
{
    return SpawnPhysical<EntityProjectileMine>(this, placement, 0x22002);
}

} // namespace entity
} // namespace sly
