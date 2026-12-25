// openTIT - Projectiles (see Projectiles.h).
#include "sly/entity/Projectiles.h"
#include "ape/sys/ApeFrameClock.h"
#include "ape/core/ApeString.h"
#include "sly/components/OffscreenMarker.h"
#include "sly/game/SlyGame.h"

#include <algorithm>
#include "sly/entity/EntityHits.h"

#include "ape/sys/ApeGeometry.h"
#include "sly/entity/PhysicsHooks.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeInstances.h"

#include <cmath>

namespace sly {
namespace entity {

// @func 0x000F23A0 ProjectileDef::~ProjectileDef
// @func 0x000F23CC ProjectileDef::~ProjectileDef (deleting)
ProjectileDef::~ProjectileDef() = default;

// @func 0x000F3934 SplineProjectileDef::~SplineProjectileDef
// @func 0x000F3960 SplineProjectileDef::~SplineProjectileDef (deleting)
SplineProjectileDef::~SplineProjectileDef() = default;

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

// @func 0x000F3E54 SplineProjectile::~SplineProjectile
// @func 0x000F3E94 SplineProjectile::~SplineProjectile (deleting)
// @func 0x000F3F00 SplineProjectile::~SplineProjectile (deleting thunk, +0x180)
// @func 0x000F3F70 SplineProjectile::~SplineProjectile (deleting thunk, +0x17C)
// @func 0x000F3FE0 SplineProjectile::~SplineProjectile (thunk, +0x180)
// @func 0x000F4028 SplineProjectile::~SplineProjectile (thunk, +0x17C)
SplineProjectile::~SplineProjectile() = default;

// @func 0x000F4200 SplineProjectile::Update
bool SplineProjectile::Update(float dt)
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

// @func 0x000F43DC SplineProjectile::PostUpdate
bool SplineProjectile::PostUpdate(float dt)
{
    return PhysicalEntity::PostUpdate(dt);
}

// @func 0x000F4070 SplineProjectile::Release
bool SplineProjectile::Release(bool kill)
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

// @func 0x000F5518 EntityProjectileMine::Update
bool EntityProjectileMine::Update(float dt)
{
    if (!ScriptedEntity::Update(dt))
        return false;
    const ProjectileMineDef* mineDef = Def();
    const ape::Vec3 position = transform.translation;
    ape::Matrix34 moved = transform;

    switch (state) {
    case 0:
        age = 0.0f;
        break;

    case 1: {
        // Straight at the target point, at the description's speed.
        age = 0.0f;
        const float step = dt * flightSpeed;
        const ape::Vec3 toTarget{targetPoint.x - position.x, targetPoint.y - position.y,
                                 targetPoint.z - position.z, 0.0f};
        const float distance = std::sqrt(toTarget.x * toTarget.x + toTarget.y * toTarget.y +
                                         toTarget.z * toTarget.z);
        ape::Vec3 to = targetPoint;
        if (distance > step) {
            const float s = step / distance;
            to = {position.x + toTarget.x * s, position.y + toTarget.y * s, position.z + toTarget.z * s, 0.0f};
        }
        if (mineDef->armOnApproach)
            SweepTo(transform, to, moved, true);
        else
            moved.translation = to;
        SetTransform(moved);
        constexpr float kArrived = 1e-05f;
        if (std::fabs(targetPoint.x - transform.translation.x) < kArrived &&
            std::fabs(targetPoint.y - transform.translation.y) < kArrived &&
            std::fabs(targetPoint.z - transform.translation.z) < kArrived)
            SetState(0);
        break;
    }

    case 2: {
        // Along the spline (splineSpeed seconds for the whole way); at the ends the mine
        // turns back (definition field_19C) or starts over.
        age = 0.0f;
        const float length = mineDef->splineSpeed;
        float travelled = splineDistance + (forward ? dt : -dt);
        if (travelled >= length) {
            travelled -= length;
            if (mineDef->field_19C) {
                travelled = length - travelled;
                forward = !forward;
            }
        } else if (travelled <= 0.0f && mineDef->field_19C) {
            travelled = -travelled;
            forward = !forward;
        }
        splineDistance = travelled;
        ape::Vec3 to{0.0f, 0.0f, 0.0f, 0.0f};
        if (spline)
            static_cast<ape::world::ApeSplineInstance*>(spline)->EvaluatePosition(travelled / length, to, false);
        SweepTo(transform, to, moved, true);
        SetTransform(moved);
        break;
    }

    case 3: {
        if (!target) {
            SetState(0);
            return true;
        }
        // Speed and turn rate ease in with the two tweens.
        tween_284.Update(dt);
        const float speed = mineDef->field_1A4 > 0.0f ? tween_284.value : flightSpeed;
        tween_2A8.Update(dt);
        const float turnRate = tween_2A8.value * ape::FrameShare();   // degrees per update

        const auto normalized = [](const ape::Vec3& v) {
            const float inv = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
            return ape::Vec3{v.x * inv, v.y * inv, v.z * inv, 0.0f};
        };
        const ape::Vec3 heading = normalized(field_2D0);
        const ape::Vec3& goal = target->transform.translation;
        const ape::Vec3 toTarget = normalized({goal.x - position.x, goal.y - position.y, goal.z - position.z, 0.0f});
        const float cosAngle = heading.x * toTarget.x + heading.y * toTarget.y + heading.z * toTarget.z;
        const float angle = std::acos(std::clamp(cosAngle, -1.0f, 1.0f)) * 57.29578f;
        float turn = 0.0f;
        if (turnRate > 0.0f)
            turn = angle <= turnRate ? 1.0f : turnRate / angle;
        const ape::Vec3 direction{heading.x * (1.0f - turn) + toTarget.x * turn,
                                  heading.y * (1.0f - turn) + toTarget.y * turn,
                                  heading.z * (1.0f - turn) + toTarget.z * turn, 0.0f};
        const float step = speed * dt;
        const ape::Vec3 to{position.x + direction.x * step, position.y + direction.y * step,
                           position.z + direction.z * step, 0.0f};
        SweepTo(transform, to, moved, true);
        SetTransform(moved);
        field_2D0 = {direction.x, direction.y, direction.z, field_2D0.pad};
        return true;
    }

    default:
        return true;
    }
    AcquireTarget();
    return true;
}

// @func 0x000F5200 EntityProjectileMine::AcquireTarget
void EntityProjectileMine::AcquireTarget()
{
    constexpr uint32_t kTimeScale_Chase = ape::NameHash("Aggro");  // NOTE: name of the time scale unknown
    const ProjectileMineDef* mineDef = Def();
    if (!mineDef->aggroEnabled)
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
    const float distance = atPlayer ? mineDef->aggroRadius : std::sqrt(dx * dx + dy * dy + dz * dz);
    if (mineDef->aggroRadius < distance)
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
    tween_284.to = flightSpeed;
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
    constexpr uint32_t kType_Blast = ape::NameHash("Blast");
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

// @func 0x000F4094 SplineProjectile::AimAt
void SplineProjectile::AimAt(Entity* target)
{
    if (field_290 < field_2A0)
        PhysicalEntity::AimAt(target);
}

// @func 0x000F4418 SplineProjectile::OnLaunched
void SplineProjectile::OnLaunched()
{
    PhysicalEntity::OnLaunched();
}

// @func 0x000F4448 SplineProjectile::FlightPoint
ape::Vec3 SplineProjectile::FlightPoint(float t) const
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

// @func 0x000F45E0 SplineProjectile::UpdateFromBody
void SplineProjectile::UpdateFromBody(float dt)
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

// @func 0x000F30B8 Projectile::UpdateFromBody
void Projectile::UpdateFromBody(float dt)
{
    if (!body)
        return;
    const ProjectileDef* projDef = Def();

    // The flight line: the launch frame moves with the launch velocity,
    // which the arc bends down.
    launchVelocity.y -= arc * dt;
    ape::Vec3& along = launchTransform.translation;
    along = {along.x + launchVelocity.x * dt, along.y + launchVelocity.y * dt, along.z + launchVelocity.z * dt,
             along.pad};
    const ape::Vec3& aim = carriedTransform.translation;
    const auto distance = [](const ape::Vec3& a, const ape::Vec3& b) {
        const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    const float remaining = distance(along, aim);
    const float total = distance(launchPoint, aim);

    // Spin, wrapped into [-pi, pi) the way the console does it.
    constexpr float kPi = 3.1415927f;
    constexpr float kTwoPi = 6.2831855f;
    const float spun = roll + side * projDef->field_1A0 * dt;
    const float offset = spun >= 0.0f ? kPi : -kPi;
    roll = (spun + offset - std::trunc((spun + offset) / kTwoPi) * kTwoPi) - offset;

    float angle = 0.0f;
    if (projDef->field_1A8 == 0) {
        angle = roll;
    } else if (projDef->field_1A8 == 1) {
        const float mid = (projDef->field_1B0 + projDef->field_1AC) * 0.5f;
        const float half = (projDef->field_1B0 - projDef->field_1AC) * 0.5f;
        angle = mid + half * ape::FastSin(roll);
    }

    // The distance off the line eases towards field_2C4 and shrinks as the
    // projectile closes in.
    const float rate = projDef->field_19C > 0.0f ? projDef->field_19C : projDef->field_1A0;
    field_2C8 += (field_2C4 - field_2C8) * (rate * dt);
    ape::Matrix34 turn;
    ape::Matrix34RotationZ(angle, turn);
    const float reach = remaining / total * field_2C8;
    ape::Matrix34 shift = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
                           {turn.xAxis.x * reach, turn.xAxis.y * reach, turn.xAxis.z * reach, 0.0f}};
    ape::Matrix34PostMultiply(shift, launchTransform);
    ape::Matrix34NormalizeAxes(shift);

    if (RigidBodyInWorld(body)) {
        RigidBodySetTransform(body, shift);
        RigidBodyActivate(body);
        RigidBodySetLinearVelocity(body, {0.0f, 0.0f, 0.0f, 0.0f});
    }
    const ape::Matrix34 bodyFrame = RigidBodyTransform(body);
    transform.xAxis = {bodyFrame.xAxis.x, bodyFrame.xAxis.y, bodyFrame.xAxis.z, transform.xAxis.pad};
    transform.yAxis = {bodyFrame.yAxis.x, bodyFrame.yAxis.y, bodyFrame.yAxis.z, transform.yAxis.pad};
    transform.zAxis = {bodyFrame.zAxis.x, bodyFrame.zAxis.y, bodyFrame.zAxis.z, transform.zAxis.pad};
    transform.translation = {bodyFrame.translation.x, bodyFrame.translation.y, bodyFrame.translation.z,
                             transform.translation.pad};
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
