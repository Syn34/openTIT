// openTIT - Projectiles (see Projectiles.h).
#include "sly/entity/Projectiles.h"
#include "sly/components/OffscreenMarker.h"
#include "sly/game/SlyGame.h"

#include <algorithm>
#include "sly/entity/EntityHits.h"

#include "ape/sys/ApeGeometry.h"

#include <cmath>

namespace sly {
namespace entity {

// @func 0x000F23A0 ProjectileDef::~ProjectileDef
// @func 0x000F23CC ProjectileDef::~ProjectileDef (deleting)
ProjectileDef::~ProjectileDef() = default;

// @func 0x000F3934 ProjectileBDef::~ProjectileBDef
// @func 0x000F3960 ProjectileBDef::~ProjectileBDef (deleting)
ProjectileBDef::~ProjectileBDef() = default;

// @func 0x000F4900 ProjectileMineDef::~ProjectileMineDef
// @func 0x000F492C ProjectileMineDef::~ProjectileMineDef (deleting)
ProjectileMineDef::~ProjectileMineDef() = default;

// @func 0x000F2B64 Projectile::~Projectile
// @func 0x000F2BA4 Projectile::~Projectile (deleting)
// @func 0x000F2C10 Projectile::~Projectile (deleting thunk, +0x180)
// @func 0x000F2C80 Projectile::~Projectile (deleting thunk, +0x17C)
// @func 0x000F2CF0 Projectile::~Projectile (thunk, +0x180)
// @func 0x000F2D38 Projectile::~Projectile (thunk, +0x17C)
Projectile::~Projectile() = default;

// @func 0x000F3E54 ProjectileB::~ProjectileB
// @func 0x000F3E94 ProjectileB::~ProjectileB (deleting)
// @func 0x000F3F00 ProjectileB::~ProjectileB (deleting thunk, +0x180)
// @func 0x000F3F70 ProjectileB::~ProjectileB (deleting thunk, +0x17C)
// @func 0x000F3FE0 ProjectileB::~ProjectileB (thunk, +0x180)
// @func 0x000F4028 ProjectileB::~ProjectileB (thunk, +0x17C)
ProjectileB::~ProjectileB() = default;

// @func 0x000F4200 ProjectileB::Update
bool ProjectileB::Update(float dt)
{
    if (owner && !owner->IsAlive()) {
        owner->Release(false);
        owner = nullptr;
    }
    if (!ScriptedEntity::Update(dt))
        return false;
    boostTime = std::min(boostTime + dt, boostDuration);
    const float boostLeft = boostDuration != 0.0f ? 1.0f - boostTime / boostDuration : 0.0f;
    field_290 = std::min(field_290 + dt + dt * boostScale * boostLeft, field_2A0);
    return true;
}

// @func 0x000F43DC ProjectileB::PostUpdate
bool ProjectileB::PostUpdate(float dt)
{
    return PhysicalEntity::PostUpdate(dt);
}

// @func 0x000F4070 ProjectileB::Release
bool ProjectileB::Release(bool kill)
{
    return PhysicalEntity::Release(kill);
}

// @func 0x000F4ED0 EntityProjectileMine::~EntityProjectileMine
// @func 0x000F4F40 EntityProjectileMine::~EntityProjectileMine (deleting)
// @func 0x000F4FCC EntityProjectileMine::~EntityProjectileMine (deleting thunk, +0x180)
// @func 0x000F505C EntityProjectileMine::~EntityProjectileMine (deleting thunk, +0x17C)
// @func 0x000F50EC EntityProjectileMine::~EntityProjectileMine (thunk, +0x180)
// @func 0x000F5160 EntityProjectileMine::~EntityProjectileMine (thunk, +0x17C)
EntityProjectileMine::~EntityProjectileMine() = default;

// @func 0x000F51D4 EntityProjectileMine::Release
bool EntityProjectileMine::Release(bool kill)
{
    return PhysicalEntity::Release(kill);
}

// @func 0x000F498C EntityProjectileMine::SetState
void EntityProjectileMine::SetState(int newState)
{
    armed = newState == 1 && Def()->armOnApproach;
    state = newState;
}

// @func 0x000F5200 EntityProjectileMine::AcquireTarget
void EntityProjectileMine::AcquireTarget()
{
    constexpr uint32_t kTimeScale_Chase = 0x03B552DEu;   // NOTE: name of the time scale unknown
    const ProjectileMineDef* mineDef = Def();
    if (!mineDef->field_1B5)
        return;
    // NOTE: the console repeats this test nine times (a loop over the player
    // slots that always reads the first one).
    Entity* player = g_game->Player(0).character;
    if (!player)
        return;
    const ape::Vec3& p = player->transform.translation;
    const ape::Vec3& own = transform.translation;
    const float dx = p.x - own.x, dy = p.y - own.y, dz = p.z - own.z;
    const bool atPlayer = dx == 0.0f && dy == 0.0f && dz == 0.0f;
    const float distance = atPlayer ? mineDef->field_1A0 : std::sqrt(dx * dx + dy * dy + dz * dz);
    if (mineDef->field_1A0 < distance)
        return;

    Entity* newTarget = (player->typeBits[0] & 1) ? player : nullptr;
    if (newTarget != target) {
        if (target)
            target->Release(false);
        target = newTarget;
        if (target)
            target->AddRef();
        if (marker) {
            if (marker->target2)
                marker->target2->Release(false);
            marker->target2 = target;
            if (target && (target->flags & kEnt_Alive))
                target->AddRef();
        }
    }
    SetTimeScale(kTimeScale_Chase, true);
    tween_284.from = 0.0f;
    tween_284.to = field_268;
    tween_284.elapsed = 0.0f;
    tween_284.SetDuration(mineDef->field_1A4);
    tween_2A8.from = mineDef->field_1A8;
    tween_2A8.elapsed = 0.0f;
    tween_2A8.to = mineDef->field_1AC;
    tween_2A8.SetDuration(mineDef->field_1B0);
    const float inv = 1.0f / std::sqrt(dx * dx + dy * dy + dz * dz);
    field_2D0 = {dx * inv, dy * inv, dz * inv, field_2D0.pad};
    SetState(3);
}

// @func 0x000F5E28 EntityProjectileMine::SetTargetPoint
void EntityProjectileMine::SetTargetPoint(const ape::Vec3& point)
{
    targetPoint = { point.x, point.y, point.z, targetPoint.pad };
    SetState(1);
}

// @func 0x000F5E68 EntityProjectileMine::OnHitCategory2
void EntityProjectileMine::OnHitCategory2(EntityHitRecord& hit)
{
    constexpr uint32_t kType_Blast = 0x03C599D8u;
    const float damage = hit.data.blast.damage;
    if (damage <= 0.0f)
        return;
    ScriptedEntity::Damage(damage, hit.source, kType_Blast);
    if (health <= 0.0f)
        SetPhysState(4, 0);
}

// @func 0x000F2FB0 Projectile::OnLaunched
void Projectile::OnLaunched()
{
    const ape::Vec3& aim = carriedTransform.translation;
    const float dx = launchPoint.x - aim.x;
    const float dy = launchPoint.y - aim.y;
    const float dz = launchPoint.z - aim.z;
    const float factor = Def()->arcFactor;
    const float speedSq = launchVelocity.x * launchVelocity.x + launchVelocity.y * launchVelocity.y +
                          launchVelocity.z * launchVelocity.z;
    arc = (factor * 2.0f * speedSq) / std::sqrt(dz * dz + dx * dx + dy * dy);
    launchVelocity.y += factor * std::sqrt(speedSq);
    PhysicalEntity::OnLaunched();
}

// @func 0x000F4094 ProjectileB::AimAt
void ProjectileB::AimAt(Entity* target)
{
    if (field_290 < field_2A0)
        PhysicalEntity::AimAt(target);
}

// @func 0x000F4418 ProjectileB::OnLaunched
void ProjectileB::OnLaunched()
{
    PhysicalEntity::OnLaunched();
}

// @func 0x000F4448 ProjectileB::FlightPoint
ape::Vec3 ProjectileB::FlightPoint(float t) const
{
    const ape::Vec3& start = launchPoint;
    const ape::Vec3& end = carriedTransform.translation;
    if (start.x == end.x && start.y == end.y && start.z == end.z)
        return {start.x, start.y, start.z, 0.0f};
    const float dx = end.x - start.x;
    const float dy = end.y - start.y;
    const float dz = end.z - start.z;
    const float lengthSq = dz * dz + dx * dx + dy * dy;
    const float inv = 1.0f / std::sqrt(lengthSq);
    const float reach = (lengthSq > 0.0f ? std::sqrt(lengthSq) : 1.0f) * forwardScale;
    const ape::Vec3 control = {field_280.x * sideScale + dx * inv * reach + start.x,
                               field_280.y * sideScale + dy * inv * reach + start.y,
                               field_280.z * sideScale + dz * inv * reach + start.z, 0.0f};
    const float u = 1.0f - t;
    return {end.x * t * t + start.x * u * u + control.x * 2.0f * u * t,
            end.y * t * t + start.y * u * u + control.y * 2.0f * u * t,
            end.z * t * t + start.z * u * u + control.z * 2.0f * u * t, 0.0f};
}

// @func 0x000F45E0 ProjectileB::UpdateFromBody
void ProjectileB::UpdateFromBody(float dt)
{
    const float duration = field_2A0;
    float time = field_290 <= duration ? field_290 : duration;
    if (time < 0.0f)
        time = 0.0f;
    const ape::Vec3 previous = FlightPoint((time - dt) / duration);
    const ape::Vec3 current = FlightPoint(time / duration);
    ape::Vec3 next;
    if (field_290 < field_2A0) {
        next = FlightPoint(field_290 / field_2A0);
    } else {
        const ape::Vec3& at = Position();
        next = {at.x + (current.x - previous.x), at.y + (current.y - previous.y), at.z + (current.z - previous.z),
                0.0f};
    }
    ape::Matrix34 frame;
    SweepTo(transform, next, frame, false);
    if (Def()->defFlags & PhysicalEntityDef::kDefFlag_FaceMotion) {
        // Face along the curve, upright.
        ape::Vec3 forward = {current.x - previous.x, current.y - previous.y, current.z - previous.z, 0.0f};
        if (!(forward.x == 0.0f && forward.y == 0.0f && forward.z == 0.0f)) {
            const float inv = 1.0f / std::sqrt(forward.y * forward.y + forward.x * forward.x + forward.z * forward.z);
            forward = {forward.x * inv, forward.y * inv, forward.z * inv, 0.0f};
        }
        const ape::Vec3 up = {0.0f, 1.0f, 0.0f, 0.0f};
        const ape::Vec3 side = {up.y * forward.z - up.z * forward.y, up.z * forward.x - up.x * forward.z,
                                up.x * forward.y - up.y * forward.x, 0.0f};
        const float inv = 1.0f / std::sqrt(side.y * side.y + side.x * side.x + side.z * side.z);
        frame.xAxis = {side.x * inv, side.y * inv, side.z * inv, frame.xAxis.pad};
        frame.yAxis = {up.x, up.y, up.z, frame.yAxis.pad};
        frame.zAxis = {forward.x, forward.y, forward.z, frame.zAxis.pad};
        ape::Matrix34NormalizeAxes(frame);
        // NOTE: the console places the frame at the wanted point, not where
        // the sweep ended.
        frame.translation = {next.x, next.y, next.z, frame.translation.pad};
    }
    SetTransform(frame);
}

// @func 0x000F2D88 Projectile::AimAt
void Projectile::AimAt(Entity* aimTarget)
{
    ape::Matrix34 aim;
    if (!aimTarget) {
        aim.xAxis = {1.0f, 0.0f, 0.0f, 0.0f};
        aim.yAxis = {0.0f, 1.0f, 0.0f, 0.0f};
        aim.zAxis = {0.0f, 0.0f, 1.0f, 0.0f};
        const ape::Vec3& ahead = transform.zAxis;
        const ape::Vec3& from = transform.translation;
        aim.translation = {ahead.x * 150.0f + from.x, ahead.y * 150.0f + from.y, ahead.z * 150.0f + from.z, 0.0f};
    } else {
        aim.xAxis = aimTarget->transform.xAxis;
        aim.yAxis = aimTarget->transform.yAxis;
        aim.zAxis = aimTarget->transform.zAxis;
        aim.translation = aimTarget->GetAimPoint();
    }
    SetCarriedTransform(aim);
}

} // namespace entity
} // namespace sly
