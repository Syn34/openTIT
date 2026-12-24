// openTIT - SystemCrackerShip trails: the paths a minigame figure draws
// (0x0017FCE8-0x00182B68; see PropEntities.h).
#include "sly/entity/ScriptedEntity.h"
#include "ape/core/ApeString.h"
#include "sly/game/SpawnManager.h"
#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/PropEntities.h"

#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsWorld.h"
#include "sly/game/AppRuntime.h"
#include "sly/game/SlyGame.h"
#include "sly/game/GameMessages.h"
#include "sly/game/hud/HudMeter.h"
#include "sly/game/GameMath.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/gameplay/MinigameClasses.h"
#include "sly/levels/script/ScriptVars.h"
#include "sly/game/AudioSystem.h"
#include "sly/game/ObjectHelpers.h"
#include "sly/objects/CharacterMoveTuning.h"
#include "sly/entity/GameCamera.h"
#include "crt/libc/Libc.h"
#include "ape/anim/ApeAnimScriptVars.h"

#include <memory>
#include <vector>

#include <algorithm>
#include <cmath>

namespace sly {
namespace entity {

namespace {

float Distance(const ape::Vec3& a, const ape::Vec3& b)
{
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// @func 0x001829B0 SegmentsCrossXZ
// Where the segments a-b and c-d cross in the horizontal (x/z) plane, with
// a small tolerance at the ends; the point takes a's height (0x001829B0).
bool SegmentsCrossXZ(const ape::Vec3& a, const ape::Vec3& b, const ape::Vec3& c, const ape::Vec3& d,
                     ape::Vec3& out)
{
    constexpr float kEps = 0.001f;
    const float abX = a.x - b.x, abZ = a.z - b.z;
    const float cdX = c.x - d.x, cdZ = c.z - d.z;
    const float denom = abX * cdZ - abZ * cdX;
    if (denom == 0.0f)
        return false;
    const float abCross = a.x * b.z - b.x * a.z;
    const float cdCross = c.x * d.z - d.x * c.z;
    const float x = (abCross * cdX - abX * cdCross) / denom;
    const float z = (abCross * cdZ - abZ * cdCross) / denom;
    auto within = [kEps](float v, float p, float q) {
        return v >= std::min(p, q) - kEps && v <= std::max(p, q) + kEps;
    };
    if (!within(x, a.x, b.x) || !within(x, c.x, d.x) || !within(z, a.z, b.z) || !within(z, c.z, d.z))
        return false;
    out.x = x;
    out.y = a.y;
    out.z = z;
    return true;
}

} // namespace

// @func 0x0017FCE8 SystemCrackerShip::Trail::AddPoint
void SystemCrackerShip::Trail::AddPoint(const ape::Vec3& position)
{
    field_30 = 0.0f;
    points[points.Count() - 1] = ape::Vec3{position.x, position.y, position.z, 0.0f};
    const uint32_t count = points.Count();
    if (Distance(points[count - 1], points[count - 2]) > 1.0f)
        points.PushBack(ape::Vec3{position.x, position.y, position.z, 0.0f});
    if (points.Count() <= 2)
        return;
    for (size_t i = 1; i + 1 < points.Count();) {
        if (Distance(points[i], points[i - 1]) <= 0.01f)
            points.RemoveAt(i);
        else
            ++i;
    }
}

// @func 0x0017FF98 SystemCrackerShip::Trail::Update
void SystemCrackerShip::Trail::Update(float dt)
{
    switch (state) {
    case kTrail_Growing:
        elapsed += dt;
        [[fallthrough]];
    case kTrail_Stepping:
    case kTrail_Stepping4:
        field_30 = 0.0f;
        if (stepsLeft != 0)
            --stepsLeft;
        ++step;
        field_2C = 0.0f;
        if (stepsLeft == 0 && step >= points.Count())
            state = kTrail_Done;
        break;
    case kTrail_Holding:
        holdTime -= dt;
        blink = !blink;
        if (holdTime <= 0.0f)
            state = kTrail_Done;
        break;
    default:
        break;
    }

    // Pulse 0, 1, 2, 3, 2, 1 in steps of 0.2 s.
    pulseTime += dt;
    pulseFrame = 0;
    if (pulseTime > 0.2f) pulseFrame = 1;
    if (pulseTime > 0.4f) pulseFrame = 2;
    if (pulseTime > 0.6f) pulseFrame = 3;
    if (pulseTime > 0.8f) pulseFrame = 2;
    if (pulseTime > 1.0f) pulseFrame = 1;
    if (pulseTime > 1.2f) {
        pulseFrame = 0;
        pulseTime -= 1.2f;
    }
}

// @func 0x00182B68 SystemCrackerShip::Trail::FindCrossing
bool SystemCrackerShip::Trail::FindCrossing()
{
    if (points.Count() <= 2)
        return false;
    for (uint32_t i = 0; i + 3 < points.Count(); ++i) {
        for (uint32_t j = i + 2; j + 1 < points.Count(); ++j) {
            if (Distance(points[j + 1], points[j]) <= 0.01f)
                continue;
            ape::Vec3 crossing;
            if (SegmentsCrossXZ(points[i], points[i + 1], points[j], points[j + 1], crossing)) {
                stepsLeft = i;
                step = i;
                return true;
            }
        }
    }
    return false;
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

// @func 0x001825B8 SystemCrackerShip::Trail::CastAlong
bool SystemCrackerShip::Trail::CastAlong(SystemCrackerShip* owner)
{
    constexpr uint32_t kTypeBit_Scripted = 1;
    constexpr uint32_t kTypeBit_StackBlock = 9;   // SystemCrackerDrone
    constexpr uint32_t kScript_TrailHit = ape::NameHash("OnLasso");
    constexpr float kSegmentMin = 0.01f;

    if (points.Count() < 2)
        return false;
    for (uint32_t i = 0; i + 1 < points.Count(); ++i) {
        const ape::Vec3 a = points[i];
        const ape::Vec3& b = points[i + 1];
        ape::Vec3 dir = {b.x - a.x, b.y - a.y, b.z - a.z, 0.0f};
        const float length = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
        if (length < kSegmentMin)
            continue;
        dir = {dir.x / length, dir.y / length, dir.z / length, 0.0f};
        ape::Vec3 hitPoint{};
        ape::Vec3 hitNormal{};
        float distance = 1000.0f;
        Entity* hit = nullptr;
        if (!owner->CastRay(a, dir, hitPoint, hitNormal, &distance, true, length, &hit))
            continue;

        if (hit && hit != owner && hit->HasTypeBit(kTypeBit_Scripted)) {
            auto* scripted = static_cast<ScriptedEntity*>(hit);
            bool scriptReacts = false;
            if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(hit->GetAnimScript())) {
                script->SetState(kScript_TrailHit);
                const ape::ApeAnimScriptState* state = script->GetState();
                scriptReacts = state && state->GetNameHash() != 0;
            }
            if (!scriptReacts) {
                const bool killable = !hit->HasTypeBit(kTypeBit_StackBlock) || static_cast<SystemCrackerDrone*>(hit)->field_218;
                if (killable)
                    scripted->Damage(scripted->maxHealth, owner, 0);
            }
        }

        stepsLeft = i;
        step = i;
        elapsed = 0.0f;
        const float along = std::sqrt((hitPoint.x - a.x) * (hitPoint.x - a.x) + (hitPoint.y - a.y) * (hitPoint.y - a.y) +
                                      (hitPoint.z - a.z) * (hitPoint.z - a.z));
        hitFraction = along / length;
        field_30 = hitFraction;
        field_2C = 1.0f - hitFraction;
        return true;
    }
    return false;
}

// @func 0x0017F8E8 SystemCrackerShip::FollowPoint::Step
void SystemCrackerShip::FollowPoint::Step(const SystemCrackerShip& owner, const ape::Matrix34& frame, float dt)
{
    constexpr float kLeashLength = 3.0f;
    constexpr float kSpeedMax = 20.0f;
    constexpr float kGroundNormalYMin = 0.6f;
    static const ape::Vec3 kDown = {0.0f, -1.0f, 0.0f, 0.0f};   // 0x01164B90

    ape::Matrix34TransformPoint(anchor, offset, frame);

    // Keep the point on its leash.
    const ape::Vec3 away = {position.x - anchor.x, position.y - anchor.y, position.z - anchor.z, 0.0f};
    const float distance = std::sqrt(away.x * away.x + away.y * away.y + away.z * away.z);
    if (distance > kLeashLength) {
        const float k = kLeashLength / distance;
        position = {anchor.x + away.x * k, anchor.y + away.y * k, anchor.z + away.z * k, 0.0f};
    }

    // Damped spring towards the anchor.
    rest = position;
    if (flat) {
        rest.x = anchor.x;
        rest.z = anchor.z;
    }
    force = {(anchor.x - rest.x) * stiffness - velocity.x * damping, (anchor.y - rest.y) * stiffness - velocity.y * damping,
             (anchor.z - rest.z) * stiffness - velocity.z * damping, 0.0f};
    position = {position.x + velocity.x * dt, position.y + velocity.y * dt, position.z + velocity.z * dt, 0.0f};
    const float invMass = 1.0f / mass;
    velocity = {velocity.x + force.x * invMass * dt, velocity.y + force.y * invMass * dt,
                velocity.z + force.z * invMass * dt, 0.0f};
    if (flat) {
        position.x = anchor.x;
        position.z = anchor.z;
        velocity.x = 0.0f;
        velocity.z = 0.0f;
    }
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
    if (speed > kSpeedMax) {
        const float k = kSpeedMax / speed;
        velocity = {velocity.x * k, velocity.y * k, velocity.z * k, 0.0f};
    }

    // Snap the anchor onto walkable ground.
    const ape::Vec3 from = {anchor.x, anchor.y + 1.0f, anchor.z, 0.0f};
    ape::Vec3 hit = anchor;
    float hitDistance = 1000.0f;
    grounded = owner.CastRay(from, kDown, hit, groundNormal, &hitDistance, false, 2.0f);
    if (!grounded)
        return;
    if (groundNormal.y < kGroundNormalYMin)
        grounded = false;
    else
        anchor = hit;
}

// @func 0x0017F430 SystemCrackerShip::CastRay
bool SystemCrackerShip::CastRay(const ape::Vec3& from, const ape::Vec3& direction, ape::Vec3& hitPoint,
                          ape::Vec3& hitNormal, float* distance, bool includeEntities, float length,
                          Entity** hitEntity) const
{
    if (hitEntity)
        *hitEntity = nullptr;
    *distance = 10000.0f;

    const ape::Vec3 to = { from.x + direction.x * length, from.y + direction.y * length,
                           from.z + direction.z * length, 0.0f };
    physics::RayHit hits[4];
    const int count = physics::CastRayAll(from, to, hits, 4);

    bool found = false;
    for (int i = 0; i < count; ++i) {
        const physics::RayHit& hit = hits[i];
        if (hit.collisionLayer == 5 || hit.collisionLayer == 6 || hit.collisionLayer == 16)
            continue;
        const auto* object = static_cast<const physics::WorldObject*>(hit.body);
        if (!object || object->Type() != physics::ObjectType::Body || hit.body == rigidBody)
            continue;
        if (hit.entity) {
            // NOTE: the console stores every entity it meets here, accepted
            // or not; the port reports it the same way.
            if (hitEntity)
                *hitEntity = hit.entity;
            if (!includeEntities)
                continue;
        }
        const float hitDistance = hit.fraction * length;
        if (hitDistance >= *distance)
            continue;
        hitPoint = { from.x + direction.x * hitDistance, from.y + direction.y * hitDistance,
                     from.z + direction.z * hitDistance, 0.0f };
        hitNormal = hit.normal;
        *distance = hitDistance;
        found = true;
    }
    return found;
}

// @func 0x00187178 SystemCrackerShip::UpdateAim
void SystemCrackerShip::UpdateAim()
{
    if (!model)
        return;
    EntityComponent* weapon = EntitySkin(this);
    if (health <= 0.0f) {
        if (weapon)
            SkinSetFlag30(weapon, false);
        return;
    }

    if (aiming) {
        object->m_root->UpdateWorld(false, true);
        const float c = ape::FastCos(aimAngle);
        const float s = ape::FastSin(aimAngle);
        const ape::Vec3& base = std::fabs(aimFrame.zAxis.y) > 0.9f ? aimFrame.yAxis : aimFrame.zAxis;
        ape::Vec3 forward = { base.x * c + aimFrame.xAxis.x * s, 0.0f, base.z * c + aimFrame.xAxis.z * s, 0.0f };
        ape::Vec3Normalize(forward);

        ape::Matrix34 heading;
        heading.xAxis = { forward.z, 0.0f, -forward.x, 0.0f };
        heading.yAxis = { 0.0f, 1.0f, 0.0f, 0.0f };
        heading.zAxis = forward;
        heading.translation = { 0.0f, 0.0f, 0.0f, 0.0f };

        // The heading relative to the model's parent.
        ape::Quat wanted, parent, parentInverse, local;
        ape::QuatFromMatrix34(wanted, heading);
        ape::QuatFromMatrix34(parent, model->GetParent()->GetWorld());
        ape::QuatInverse(parentInverse, parent);
        ape::QuatMul(local, wanted, parentInverse);
        ape::QuatNormalizeInPlace(local);
        ape::Matrix34 turned;
        ape::Matrix34FromQuat(turned, local, model->GetLocal().translation);
        model->SetLocal(turned);
        model->MarkDirty();
        object->m_root->MarkDirty();
    }

    if (weapon)
        SkinSetFlag30(weapon, fireWhileAiming);
}

namespace {

// Rotation taking the unit direction of `from` onto that of `to` (about
// their cross product); for opposite directions a half turn about an axis
// in the plane of `from`'s larger components.
ape::Quat ShortestArc(const ape::Vec3& from, const ape::Vec3& to)
{
    auto unit = [](const ape::Vec3& v) {
        const float k = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        return ape::Vec3{v.x * k, v.y * k, v.z * k, 0.0f};
    };
    const ape::Vec3 a = unit(from);
    const ape::Vec3 b = unit(to);
    const float w = (a.x + b.x) * a.x + (a.y + b.y) * a.y + (a.z + b.z) * a.z;   // 1 + a.b
    if (std::fabs(w) > 0.001f) {
        ape::Quat q{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, w};
        const float k = 1.0f / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        return ape::Quat{q.x * k, q.y * k, q.z * k, q.w * k};
    }
    if (a.x > a.y) {
        const float len = std::sqrt(a.x * a.x + a.z * a.z);
        if (len < 0.0001f)
            return ape::Quat{0.0f, 0.0f, 0.0f, 1.0f};
        return ape::Quat{-a.z / len, 0.0f, a.x / len, 0.0f};
    }
    const float len = std::sqrt(a.y * a.y + a.z * a.z);
    if (len < 0.0001f)
        return ape::Quat{0.0f, 0.0f, 0.0f, 1.0f};
    return ape::Quat{0.0f, a.z / len, -a.y / len, 0.0f};
}

} // namespace

// @func 0x001867D8 SystemCrackerShip::UpdateBeam
void SystemCrackerShip::UpdateBeam(float dt)
{
    constexpr float kRaise = 1.0f;
    constexpr float kGrazing = 0.01f;
    constexpr float kWalkableY = 0.8f;
    constexpr float kLift = 0.1f;
    constexpr int kBendsMax = 10;
    constexpr float kGroundProbe = 4.0f;
    constexpr float kEase = 0.2f;
    constexpr float kShowAfterFiring = 1.0f;
    static const ape::Vec3 kUp = {0.0f, 1.0f, 0.0f, 0.0f};      // 0x01164B60
    static const ape::Vec3 kDown = {0.0f, -1.0f, 0.0f, 0.0f};   // 0x01164B90
    // NOTE: the direction without aiming is a runtime global (0x01164BF0);
    // taken as the z axis.
    ape::Vec3 dir{0.0f, 0.0f, 1.0f, 0.0f};

    if (aiming) {
        object->m_root->UpdateWorld(false, true);
        const float c = ape::FastCos(aimAngle);
        const float s = ape::FastSin(aimAngle);
        const ape::Vec3& base = std::fabs(aimFrame.zAxis.y) > 0.9f ? aimFrame.yAxis : aimFrame.zAxis;
        dir = {base.x * c + aimFrame.xAxis.x * s, 0.0f, base.z * c + aimFrame.xAxis.z * s, 0.0f};
        const float k = 1.0f / std::sqrt(dir.x * dir.x + dir.z * dir.z);
        dir = {dir.x * k, 0.0f, dir.z * k, 0.0f};
    }

    // Cast the beam, bending it along walkable slopes.
    ape::Vec3 from{transform.translation.x, transform.translation.y + kRaise, transform.translation.z, 0.0f};
    float length = beamLength;
    ape::Vec3 end{from.x + dir.x * length, from.y + dir.y * length, from.z + dir.z * length, 0.0f};
    ape::Vec3 normal{};
    bool blocked = false;
    for (int bend = 0;; ++bend) {
        float distance = 0.0f;
        if (!CastRay(from, dir, end, normal, &distance, true, length))
            break;
        const float along = dir.x * normal.x + dir.y * normal.y + dir.z * normal.z;
        if (std::fabs(along) < kGrazing || normal.y <= kWalkableY || beamOnGround) {
            blocked = true;
            break;
        }
        dir = {dir.x - normal.x * along, dir.y - normal.y * along, dir.z - normal.z * along, 0.0f};
        const float k = 1.0f / std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
        dir = {dir.x * k, dir.y * k, dir.z * k, 0.0f};
        length -= distance;
        from = {end.x, end.y + kLift, end.z, 0.0f};
        if (length < kLift || bend >= kBendsMax) {
            blocked = true;
            break;
        }
    }

    ape::Quat turn;
    if (beamOnGround) {
        // The end drops onto the ground below and tilts with it.
        if (!blocked) {
            float distance = 0.0f;
            if (!CastRay(end, kDown, end, normal, &distance, true, kGroundProbe)) {
                end.y -= 1.0f;
                normal = kDown;
            }
        }
        beamPosition = {beamPosition.x + (end.x - beamPosition.x) * kEase, beamPosition.y + (end.y - beamPosition.y) * kEase,
                        beamPosition.z + (end.z - beamPosition.z) * kEase, 0.0f};
        turn = ShortestArc(kUp, normal);
    } else {
        beamPosition = {beamPosition.x + (end.x - beamPosition.x) * kEase, beamPosition.y + (end.y - beamPosition.y) * kEase,
                        beamPosition.z + (end.z - beamPosition.z) * kEase, 0.0f};
        turn = ShortestArc(kUp, aimFrame.zAxis);
    }
    ape::Matrix34 local;
    ape::Matrix34FromQuat(local, turn, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
    local.translation = beamPosition;
    object_530->SetLocal(local);
    object_530->MarkDirty();

    // Shown while firing and for a second after.
    if (fireWhileAiming) {
        beamShowTime = kShowAfterFiring;
        object_530->SetVisible(true, true);
        return;
    }
    beamShowTime = std::max(beamShowTime - dt, 0.0f);
    object_530->SetVisible(beamShowTime != 0.0f, true);
}

// @func 0x00187690 SystemCrackerShip::PostUpdate
bool SystemCrackerShip::PostUpdate(float dt)
{
    constexpr uint32_t kScript_Play = ape::NameHash("Impact");
    if (!ScriptedEntity::PostUpdate(dt))
        return false;

    if (void* body = GetRigidBody()) {
        if (RigidBodyInWorld(body))
            RigidBodyActivate(body);
    }

    switch (GetTargetState()) {
    case 200:
        if (rigidBody)
            SetVisible(false, true, false, true);
        break;
    case 10:
        return false;
    case 9:
        SetTargetState(10);
        break;
    case 5:
        SetTargetState(4);
        break;
    case 4:
        SetTargetState(3);
        break;
    case 3: {
        if (rigidBody && !(flags & kEnt_80) && !RigidBodyInWorld(rigidBody)) {
            SetTargetState(5);   // fell out of the world
            break;
        }
        if (playStartPending) {
            if (animScript)
                animScript->SetState(kScript_Play);
            playStartPending = false;
        }
        playTime += dt;
        const float limit = Def()->field_C0;
        if (limit >= 0.0f && playTime >= limit) {
            SetTargetState(5);
            break;
        }
        if (!rigidBody)
            break;
        UpdateFollowFrame();
        UpdateAim();
        UpdateBeam(dt);
        if (held)
            PlaceHeld();
        break;
    }
    case 2:
        if (rigidBody)
            UpdateFollowFrame();
        break;
    default:
        break;
    }
    aliveTime += dt;
    return true;
}

// The held target follows the figure: it sits on the model part (moved
// back to the plane of the tail's follow point along the model's facing
// when it is ahead of it, at the figure's height plus the target's
// field_208 - field_20C), else on the model, or on its stack object.
void SystemCrackerShip::PlaceHeld()
{
    object->UpdateWorld(false, true);
    ape::Matrix34 place;
    if (ape::world::ApeObj* part = FindModelPart()) {
        place = part->GetWorld();
        const ape::Vec3& facing = model->GetWorld().zAxis;
        const ape::Vec3& tail = followTail.position;
        const float ahead = (tail.x - place.translation.x) * facing.x + (tail.y - place.translation.y) * facing.y +
                            (tail.z - place.translation.z) * facing.z;
        if (ahead > 0.0f) {
            place.translation.x = tail.x - facing.x * ahead;
            place.translation.z = tail.z - facing.z * ahead;
        }
        place.translation.y = transform.translation.y + (held->field_208 - held->field_20C);
    } else {
        place = held->stackObject ? held->stackObject->GetWorld() : model->GetWorld();
    }
    place.xAxis.pad = place.yAxis.pad = place.zAxis.pad = place.translation.pad = 0.0f;

    if (void* body = held->GetRigidBody()) {
        RigidBodySetTransform(body, place);
        RigidBodyActivate(body);
        RigidBodySetLinearVelocity(body, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
    }
    held->SetTransform(place);
    held->SetLocalTransform(place);
    held->object->UpdateWorld(false, false);
    held->placedByHolder = true;
}

// @func 0x00183F58 SystemCrackerShip::Trail::CutAtStep
void SystemCrackerShip::Trail::CutAtStep(SystemCrackerShip* owner)
{
    ape::ApeTArray<ape::Vec3> loop(16);
    const uint32_t count = points.Count();
    for (uint32_t i = 0; i < count; ++i) {
        if (i == step) {
            if (i + 1 < count) {
                const ape::Vec3& from = points[i + 1];
                const ape::Vec3& to = points[i];
                loop.PushBack({from.x + (to.x - from.x) * field_2C, from.y + (to.y - from.y) * field_2C,
                               from.z + (to.z - from.z) * field_2C, 0.0f});
            }
        } else if (i > step) {
            loop.PushBack(points[i]);
        }
    }
    points.Clear();
    for (uint32_t i = 0; i < loop.Count(); ++i)
        points.PushBack(loop[i]);
    CaptureInside(owner);
}

// @func 0x00182D70 SystemCrackerShip::Trail::CaptureInside
void SystemCrackerShip::Trail::CaptureInside(SystemCrackerShip* owner)
{
    constexpr uint32_t kTypeBit_Scripted = 1;
    constexpr uint32_t kTypeBit_StackBlock = 9;   // SystemCrackerDrone
    constexpr uint32_t kScript_TrailHit = ape::NameHash("OnLasso");
    constexpr uint32_t kScript_Captured = ape::NameHash("OnLassoClosed");
    constexpr uint32_t kVar_CaptureTarget = ape::NameHash("triggerTarget");  // hash var: name of the entity told about the capture
    constexpr uint32_t kVar_CaptureCount = ape::NameHash("Counter");  // int var on that entity, counts captures
    constexpr float kMeshRadius = 0.05f;
    constexpr float kSamePoint = 0.01f;

    // Close the loop and hold it for a second.
    points[points.Count() - 1] = points[0];
    state = kTrail_Holding;
    holdTime = 1.0f;
    if (points.Count() < 5) {
        state = kTrail_Growing;
        return;
    }
    if (points.Count() > 2) {
        for (uint32_t i = 1; i < points.Count();) {
            if (Distance(points[i], points[i - 1]) <= kSamePoint)
                points.RemoveAt(i);
            else
                ++i;
        }
    }

    // Fill the loop with triangles in the ground plane.
    TriangulatePolygonXZ(points, field_14);
    const uint32_t vertexCount = field_14.Count();
    if (vertexCount == 0) {
        state = kTrail_Growing;
        return;
    }
    ape::Vec3 centre{0.0f, 0.0f, 0.0f, 0.0f};
    for (uint32_t i = 0; i < vertexCount; ++i) {
        centre.x += field_14[i].x;
        centre.y += field_14[i].y;
        centre.z += field_14[i].z;
    }
    const float inv = 1.0f / static_cast<float>(vertexCount);
    centre = {centre.x * inv, centre.y * inv, centre.z * inv, 0.0f};

    // A thin mesh shape (radius 0.05) of the triangles around their centre.
    auto mesh = std::make_shared<physics::TriangleMesh>();
    for (uint32_t i = 0; i < vertexCount; ++i)
        mesh->vertices.push_back({field_14[i].x - centre.x, field_14[i].y - centre.y, field_14[i].z - centre.z, 0.0f});
    for (uint32_t t = 0; t + 2 < vertexCount; t += 3) {
        physics::TriangleMesh::Triangle tri;
        tri.v[0] = t;
        tri.v[1] = t + 1;
        tri.v[2] = t + 2;
        tri.key = t / 3;
        mesh->triangles.push_back(tri);
    }
    mesh->Finish();
    physics::Shape shape = physics::Shape::MakeMesh(mesh);
    shape.radius = kMeshRadius;
    ape::Matrix34 frame{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, centre};

    // The entities whose bodies the loop touches (each once, the owner
    // excluded). NOTE: the console asks hkpWorld::getPenetrations; the port
    // tests the bodies inside the loop's bounds against the shape.
    std::vector<Entity*> caught;
    if (physics::World* world = physics::CurrentWorld()) {
        ape::Aabb box = shape.WorldBounds(frame);
        box.min = {box.min.x - kMeshRadius, box.min.y - kMeshRadius, box.min.z - kMeshRadius, 0.0f};
        box.max = {box.max.x + kMeshRadius, box.max.y + kMeshRadius, box.max.z + kMeshRadius, 0.0f};
        std::vector<physics::WorldObject*> objects;
        world->QueryAabb(box, false, objects);
        for (physics::WorldObject* object : objects) {
            physics::Body* body = object->AsBody();
            if (!body)
                continue;
            Entity* entity = physics::OwnerEntity(object);
            if (!entity || entity == owner || std::find(caught.begin(), caught.end(), entity) != caught.end())
                continue;
            if (!physics::ShapesOverlap(shape, frame, body->GetShape(), body->Transform()))
                continue;
            caught.push_back(entity);
        }
    }

    // A stacked block comes before the block it sits on.
    for (size_t i = 0; i + 1 < caught.size(); ++i) {
        for (size_t j = i + 1; j < caught.size(); ++j) {
            Entity* a = caught[i];
            Entity* b = caught[j];
            if (!a->HasTypeBit(kTypeBit_StackBlock) || !b->HasTypeBit(kTypeBit_StackBlock))
                continue;
            if (static_cast<SystemCrackerDrone*>(a)->parent && a->attachParent == b) {
                caught[i] = b;
                caught[j] = a;
            }
        }
    }

    // Scripted entities react through their script (state 0xDC7411DB) and
    // may name an entity to tell; the others are killed (a stack block only
    // when it is not stacking and no block on it shields it).
    std::vector<Entity*> told;
    for (Entity* entity : caught) {
        if (!entity->HasTypeBit(kTypeBit_Scripted))
            continue;
        auto* scripted = static_cast<ScriptedEntity*>(entity);
        auto* script = static_cast<ape::ApeAnimScriptInstance*>(entity->GetAnimScript());
        bool scriptReacts = false;
        if (script) {
            script->SetState(kScript_TrailHit);
            const ape::ApeAnimScriptState* reaction = script->GetState();
            scriptReacts = reaction && reaction->GetNameHash() != 0;
        }
        if (scriptReacts) {
            script->SetStateAndUpdate(kScript_TrailHit);
            ape::ApeAnimScriptVar* targetVar = script->FindVar(kVar_CaptureTarget);
            if (!targetVar || targetVar->GetType() != ape::AnimScriptVarType::Hash)
                continue;
            Entity* target = FindEntity(targetVar->GetHash());
            if (!target)
                continue;
            auto* targetScript = static_cast<ape::ApeAnimScriptInstance*>(target->GetAnimScript());
            ape::ApeAnimScriptVar* count = targetScript ? targetScript->FindVar(kVar_CaptureCount) : nullptr;
            if (count && count->GetType() == ape::AnimScriptVarType::Int)
                static_cast<ape::ApeAnimScriptIntVar*>(count)->SetInt(count->GetInt() + 1);
            if (std::find(told.begin(), told.end(), target) == told.end())
                told.push_back(target);
            continue;
        }

        if (entity->HasTypeBit(kTypeBit_StackBlock)) {
            auto* block = static_cast<SystemCrackerDrone*>(entity);
            if (block->stacking)
                continue;
            bool shielded = false;
            for (uint32_t c = 0; c < block->children.Count(); ++c) {
                if (block->children[c]->stackInfo->shieldsParent)
                    shielded = true;
            }
            if (shielded)
                continue;
        }
        scripted->Damage(scripted->maxHealth, owner, 0);
    }

    for (Entity* target : told) {
        if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(target->GetAnimScript()))
            script->SetStateAndUpdate(kScript_Captured);
    }
}

// @func 0x0018A570 SystemCrackerShip::UpdateDrawing
void SystemCrackerShip::UpdateDrawing(float dt)
{
    constexpr uint32_t kScript_Draw = ape::NameHash("LaserLoop");
    constexpr uint32_t kState_DrawStart = ape::NameHash("BeamOn");
    constexpr uint32_t kState_DrawEnd = ape::NameHash("BeamReleased");
    constexpr uint32_t kState_BeamBroken = ape::NameHash("BeamBroken");
    constexpr uint32_t kState_DrawLoop = ape::NameHash("BeamClosed");
    constexpr uint32_t kPad_DrawButtons = 0x0200u | 0x0800u;   // R1, R2
    constexpr float kPowerPerFrame = 0.2f;
    constexpr float kLoopCloseDistance = 1.5f;

    auto* script = static_cast<ape::ApeAnimScriptInstance*>(animScript524);
    if (!script) {
        script = StartScript(kScript_Draw, 0, true);
        animScript524 = script;
        script->SetRemoveWhenFinished(false);
    }

    if (drawMode) {
        SlyGame& game = *g_game;
        int playerIndex = 0;
        for (int i = 0; i < game.localPlayerCount; ++i) {
            if (game.Player(i).character == this)
                playerIndex = i;
        }
        GamePlayer& player = game.Player(playerIndex);
        const AppPlayer& pad = player.Pad();
        const bool held = (pad.inputFlags & kPad_DrawButtons) != 0;
        const bool changed = (pad.inputMask & kPad_DrawButtons) != 0;

        // The path being drawn ends, stepping back from its last point.
        auto endTrail = [&](Trail* trail) {
            trail->field_2C = 0.0f;
            trail->state = Trail::kTrail_Stepping;
            trail->field_30 = 1.0f;
            trail->stepsLeft = trail->step = trail->points.Count() - 1;
            drawing = false;
        };

        if (held && changed && !drawing) {
            auto* trail = new Trail();
            const ape::Vec3& at = transform.translation;
            trail->points.PushBack({at.x, at.y, at.z, 0.0f});
            trail->points.PushBack({at.x, at.y, at.z, 0.0f});
            trail->state = 0;
            trails.PushBack(trail);
            drawing = true;
            script->SetStateAndUpdate(kState_DrawStart);
        } else if (!held && drawing) {
            script->SetStateAndUpdate(kState_DrawEnd);
            endTrail(trails[trails.Count() - 1]);
        } else if (held && drawing) {
            // Drawing costs power; both meters show what is left.
            const float power = std::max(game.Player(0).meter - kPowerPerFrame, 0.0f);
            const float fraction = power / player.meterMax;
            for (int i = 0; i < 2; ++i) {
                GamePlayer& shown = game.Player(i);
                shown.HoldMeter(power);
                shown.meterMax = player.meterMax;
                shown.meterRate = player.meterRate;
            }
            // NOTE: the console sets the meter of both HUD players; the port has one.
            hud::SetMeterBSecondFill(fraction);

            Trail* trail = trails[trails.Count() - 1];
            if (power <= 0.0f) {
                endTrail(trail);
                script->SetStateAndUpdate(kState_DrawEnd);
            } else if (trail->CastAlong(this)) {
                trail->state = Trail::kTrail_Growing;
                drawing = false;
                script->SetStateAndUpdate(kState_BeamBroken);
            } else {
                const uint32_t count = trail->points.Count();
                bool closed = false;
                if (count > 3) {
                    const ape::Vec3& first = trail->points[0];
                    const ape::Vec3& last = trail->points[count - 1];
                    const float dx = last.x - first.x, dy = last.y - first.y, dz = last.z - first.z;
                    if (std::sqrt(dx * dx + dy * dy + dz * dz) < kLoopCloseDistance) {
                        drawing = false;
                        trail->CaptureInside(this);
                        script->SetStateAndUpdate(kState_DrawLoop);
                        closed = true;
                    }
                }
                if (!closed) {
                    if (trail->FindCrossing()) {
                        drawing = false;
                        trail->CutAtStep(this);
                        script->SetStateAndUpdate(kState_DrawLoop);
                    } else {
                        trail->AddPoint(transform.translation);
                    }
                }
            }
        }

        // Step the paths; finished ones are dropped (NOTE: the console does
        // not free them either).
        for (uint32_t i = 0; i < trails.Count();) {
            if (trails[i]->state == Trail::kTrail_Done) {
                trails.RemoveAtSwap(i);
                continue;
            }
            trails[i]->Update(dt);
            ++i;
        }
        if (trails.Count() == 0)
            s_trailClock = 0.0f;
    }
}

} // namespace entity
} // namespace sly

namespace sly {
namespace entity {

namespace {

constexpr float kTwoPi = 6.283f;
constexpr float kPi = 3.1415f;
const ape::Vec3 kWorldUp = {0.0f, 1.0f, 0.0f, 0.0f};     // 0x01164B60
const ape::Vec3 kWorldDown = {0.0f, -1.0f, 0.0f, 0.0f};  // 0x01164B90

// The local pad of the player controlling `figure` (player 0 when none does).
const AppPlayer& ControllingPad(const Entity* figure)
{
    SlyGame& game = *g_game;
    int playerIndex = 0;
    for (int i = 0; i < game.localPlayerCount; ++i) {
        if (game.Player(i).character == figure)
            playerIndex = i;
    }
    return game.Player(playerIndex).Pad();
}

} // namespace

void SystemCrackerShip::AdvanceFacing(float dt)
{
    facingAngle += turnRate * dt;
    while (facingAngle > kTwoPi)
        facingAngle -= kTwoPi;
    while (facingAngle < 0.0f)
        facingAngle += kTwoPi;
}

void SystemCrackerShip::SteerFacing(float strength, float dirX, float dirZ, float speed, float dt)
{
    constexpr float kActive = 0.1f;
    float diff = (wantedAngle < 0.0f ? wantedAngle + kTwoPi : wantedAngle) - facingAngle;
    if (diff < 0.0f) {
        if (diff < -kPi)
            diff += kTwoPi;
    } else if (diff > kPi) {
        diff -= kTwoPi;
    }

    // The spring loosens while the eased move direction lags the input.
    float slack = 0.0f;
    if (strength > kActive) {
        const float len = std::sqrt(smoothedMove.x * smoothedMove.x + smoothedMove.y * smoothedMove.y +
                                    smoothedMove.z * smoothedMove.z);
        if (len > 0.01f)
            slack = (1.0f - (smoothedMove.x * dirX + smoothedMove.z * dirZ) / len) * 0.5f * strength;
    }
    if (strength <= kActive) {
        turnRate = 0.0f;
        wantedAngle = facingAngle;
    }
    const float accel = diff * turnStiffness - turnRate * turnDamping * (1.0f - slack);
    const float speedK = std::min(speed / 10.0f, 1.0f);

    float rate = turnRate;
    float scale = 0.0f, base = 0.0f;
    if (strength > kActive && speed > 7.0f) {
        rate += accel * dt;
        scale = 0.2f;
        base = 0.8f;
    } else if (strength > kActive || speed > 3.0f) {
        rate += accel * dt;
        scale = 0.4f;
        base = 0.6f;
    } else {
        scale = 0.8f;
        base = 0.2f;
    }
    turnRate = std::clamp((speedK * scale + base) * rate, -kTwoPi, kTwoPi);
}

// @func 0x00189B20 SystemCrackerShip::Push
void SystemCrackerShip::Push(float dt)
{
    if (dt < 0.0f)
        return;
    float dirX = teleportTarget.x, dirZ = teleportTarget.z;
    const float len = std::sqrt(dirX * dirX + dirZ * dirZ);
    const float strength = std::min(len, 1.0f);
    if (strength >= 0.1f) {
        dirX = -dirX / len;
        dirZ = -dirZ / len;
    }
    const float force = moveForce * 0.001f;

    if (rigidBody) {
        ape::Vec3 velocity{};
        if (RigidBodyInWorld(rigidBody))
            velocity = RigidBodyLinearVelocity(rigidBody);
        if (aiming) {
            const float damp = moveDamping * 3.0f;
            ape::Vec3 push;
            if (strength >= 0.1f) {
                push = {(dirX * force * strength - velocity.x * damp) * 0.01f, 0.0f,
                        (dirZ * force * strength - velocity.z * damp) * 0.01f, 0.0f};
            } else {
                push = {-velocity.x * damp * 2.0f, 0.0f, -velocity.z * damp * 2.0f, 0.0f};
                dirX = dirZ = 0.0f;
            }
            RigidBodyActivate(rigidBody);
            RigidBodyApplyForce(rigidBody, dt, push);
        }
    }
    smoothedMove = {smoothedMove.x * 0.6f + dirX * 0.4f, smoothedMove.y * 0.6f, smoothedMove.z * 0.6f + dirZ * 0.4f, 0.0f};
}

// @func 0x00189F48 SystemCrackerShip::MoveTo
void SystemCrackerShip::MoveTo(float dt)
{
    if (dt < 0.0f)
        return;
    float dirX = transform.translation.x - teleportTarget.x;
    float dirZ = transform.translation.z - teleportTarget.z;
    const float distance = std::sqrt(dirX * dirX + dirZ * dirZ);
    const float strength = std::min(distance, 1.0f);
    AdvanceFacing(dt);
    if (strength >= 0.1f) {
        dirX = -dirX / distance;
        dirZ = -dirZ / distance;
        wantedAngle = crt::ATan2F(dirX, dirZ);
    }

    ape::Vec3 velocity{};
    if (rigidBody) {
        if (RigidBodyInWorld(rigidBody))
            velocity = RigidBodyLinearVelocity(rigidBody);
        if (aiming) {
            const float damp = moveDamping * 3.0f;
            ape::Vec3 push;
            if (strength >= 0.1f) {
                push = {(dirX * moveForce * strength - velocity.x * damp) * 2.0f, 0.0f,
                        (dirZ * moveForce * strength - velocity.z * damp) * 2.0f, 0.0f};
            } else {
                push = {-velocity.x * damp * 2.0f, 0.0f, -velocity.z * damp * 2.0f, 0.0f};
            }
            RigidBodyActivate(rigidBody);
            RigidBodyApplyForce(rigidBody, dt, push);
        }
    }
    smoothedMove = {smoothedMove.x * 0.6f + dirX * 0.4f, smoothedMove.y * 0.6f, smoothedMove.z * 0.6f + dirZ * 0.4f, 0.0f};
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
    SteerFacing(strength, dirX, dirZ, speed, dt);
}

// @func 0x0018ADA0 SystemCrackerShip::UpdateControl
void SystemCrackerShip::UpdateControl(float dt)
{
    constexpr uint32_t kScript_EngineStart = ape::NameHash("ShipMoving");
    constexpr uint32_t kScript_EngineStop = ape::NameHash("ShipStopped");
    constexpr uint32_t kVar_EngineSound = ape::NameHash("snd_Engine");
    constexpr float kEdgeLow = 0.1f, kEdgeHigh = 0.9f;
    constexpr float kOffScreenDamping = 20.0f;

    if (dt < 0.0f)
        return;
    const ape::Vec3 screen = WorldToScreenPoint(transform.translation);
    const AppPlayer& pad = ControllingPad(this);
    float moveX = pad.GetAnalog(0);
    float moveY = pad.GetAnalog(1);
    // The stick cannot push the figure off the screen.
    if ((screen.y < kEdgeLow && moveY < 0.0f) || (screen.y > kEdgeHigh && moveY > 0.0f))
        moveY = 0.0f;
    if ((screen.x < kEdgeLow && moveX < 0.0f) || (screen.x > kEdgeHigh && moveX > 0.0f))
        moveX = 0.0f;
    const float stick = std::sqrt(moveX * moveX + moveY * moveY);
    float strength = std::min(stick, 1.0f);
    AdvanceFacing(dt);
    if (strength >= 0.1f) {
        moveX = -moveX / stick;
        moveY = -moveY / stick;
        wantedAngle = crt::ATan2F(moveX, moveY);
    }
    const float forceSide = moveX * moveForce * strength;
    const float forceAhead = moveY * moveForce * strength;

    // Engine sound: starts and stops with the stick; its rate follows the
    // eased stick strength.
    if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(GetAnimScript())) {
        if (strength != 0.0f) {
            if (strength > 0.0f && engineLevel == 0.0f)
                script->SetStateAndUpdate(kScript_EngineStart);
        } else if (engineLevel > 0.0f) {
            script->SetStateAndUpdate(kScript_EngineStop);
        }
        ape::ApeAnimScriptVar* sound = script->FindVar(kVar_EngineSound);
        if (sound && sound->GetType() == static_cast<ape::AnimScriptVarType>(levels::kVarType_Sound)) {
            if (strength > 0.0f)
                strength = std::clamp(strength * 0.1f + engineLevel * 0.9f, 0.0f, 1.0f);
            audio::SetVoiceRate(static_cast<levels::ScriptSoundVar*>(sound)->GetVoice(), strength);
        }
    }
    engineLevel = strength;

    ape::Vec3 velocity{};
    float scaledX = 0.0f, scaledZ = 0.0f;
    if (rigidBody) {
        if (RigidBodyInWorld(rigidBody))
            velocity = RigidBodyLinearVelocity(rigidBody);
        // Moving off the screen is damped twenty times harder.
        const float alongZ = velocity.x * aimFrame.zAxis.x + velocity.z * aimFrame.zAxis.z;
        const float alongY = velocity.x * aimFrame.yAxis.x + velocity.z * aimFrame.yAxis.z;
        float scaleX = 1.0f, scaleZ = 1.0f;
        if ((screen.y < kEdgeLow && alongY < 0.0f) || (screen.y > kEdgeHigh && alongY > 0.0f))
            scaleZ = kOffScreenDamping;
        if ((screen.x < kEdgeLow && alongZ < 0.0f) || (screen.x > kEdgeHigh && alongZ > 0.0f))
            scaleX = kOffScreenDamping;
        scaledX = velocity.x * scaleX;
        scaledZ = velocity.z * scaleZ;

        // Stand 1 above the ground below.
        const ape::Vec3 from = {transform.translation.x, transform.translation.y + 0.1f, transform.translation.z, 0.0f};
        ape::Vec3 hit{}, normal{};
        float distance = 0.0f;
        if (CastRay(from, kWorldDown, hit, normal, &distance, false, 5.0f)) {
            hit.y += 1.0f;
            ape::Matrix34 placed;
            ape::Matrix34FromRotationTranslation(placed, transform, hit);
            SetTransform(placed);
            groundPoint = hit;
            onGround = true;
        } else {
            onGround = false;
        }
        velocity.y = std::max(velocity.y, 0.0f);

        if (aiming) {
            ape::Vec3 push;
            if (strength >= 0.1f) {
                // The stick in the aim frame's ground plane.
                const ape::Vec3& axis = std::fabs(aimFrame.zAxis.y) > 0.9f ? aimFrame.yAxis : aimFrame.zAxis;
                const float k = 1.0f / std::sqrt(axis.x * axis.x + axis.z * axis.z);
                const float ax = axis.x * k, az = axis.z * k;
                ape::Vec3 force = {forceSide * az + forceAhead * ax, 0.0f, -forceSide * ax + forceAhead * az, 0.0f};
                const float forceLen = std::sqrt(force.x * force.x + force.z * force.z);
                const ape::Vec3 dir = {force.x / forceLen, 0.0f, force.z / forceLen, 0.0f};
                // Slide along a wall ahead.
                ape::Vec3 wallHit{}, wallNormal{};
                float wallDistance = 0.0f;
                if (CastRay(transform.translation, dir, wallHit, wallNormal, &wallDistance, true, 2.0f)) {
                    ape::Vec3Normalize(wallNormal);
                    const float into = dir.x * wallNormal.x + dir.y * wallNormal.y + dir.z * wallNormal.z;
                    if (into < -0.01f) {
                        force = {(dir.x - wallNormal.x * into) * forceLen, (dir.y - wallNormal.y * into) * forceLen,
                                 (dir.z - wallNormal.z * into) * forceLen, 0.0f};
                    }
                }
                push = {(force.x - scaledX * moveDamping) * 2.0f - velocity.x * 0.2f,
                        force.y * 2.0f - velocity.y * 0.2f,
                        (force.z - scaledZ * moveDamping) * 2.0f - velocity.z * 0.2f, 0.0f};
            } else {
                push = {-scaledX * brakeDamping * 2.0f - velocity.x * 0.2f, -velocity.y * 0.2f,
                        -scaledZ * brakeDamping * 2.0f - velocity.z * 0.2f, 0.0f};
                moveX = moveY = 0.0f;
            }
            RigidBodyActivate(rigidBody);
            RigidBodyApplyForce(rigidBody, dt, push);
        }
    }

    smoothedMove = {smoothedMove.x * 0.6f + moveX * 0.4f, smoothedMove.y * 0.6f, smoothedMove.z * 0.6f + moveY * 0.4f, 0.0f};
    wallPush = {0.0f, 0.0f, 0.0f, 0.0f};
    SteerFacing(strength, moveX, moveY, std::sqrt(scaledX * scaledX + scaledZ * scaledZ), dt);

    // Right stick: aim (squared off into a circle) and fire.
    const float aimX = pad.GetAnalog(2);
    const float aimY = pad.GetAnalog(3);
    const float a = crt::ATan2F(aimY, aimX);
    const float k = std::max(std::fabs(ape::FastCos(a)), std::fabs(ape::FastSin(a)));
    const float sx = aimX * k, sy = aimY * k;
    const float len = std::sqrt(sx * sx + sy * sy);
    if (std::min(len, 1.0f) >= 0.1f && !drawing) {
        aimAngle = crt::ATan2F(-sx / len, -sy / len);
        fireWhileAiming = true;
    } else {
        fireWhileAiming = false;
    }
}

namespace {
// The entity's spawner leads its spawns along a path (racers).
bool SpawnerControls(const Entity* entity)
{
    const auto* spawner = static_cast<const Spawner*>(entity->field_DC);
    return spawner && spawner->path;
}

constexpr uint32_t kType_Bit1 = 0x002u;        // typeBits[0] bit 1: may be touched while alive-flagged
constexpr uint32_t kType_Stackable = 0x200u;   // typeBits[0] bit 9: SystemCrackerDrone
}

// @func 0x001893C0 SystemCrackerDrone::Knock
void SystemCrackerDrone::Knock(const ape::Vec3& direction)
{
    constexpr float kKnockSpeed = 20.0f;
    if (stacking || field_29E || parent || SpawnerControls(this))
        return;
    void* body = GetRigidBody();
    if (!body)
        return;
    RigidBodyActivate(body);
    RigidBodySetLinearVelocity(body, ape::Vec3{direction.x * kKnockSpeed, 0.0f, direction.z * kKnockSpeed, 0.0f});
}

// @func 0x00189590 SystemCrackerShip::ProcessTouched
void SystemCrackerShip::ProcessTouched(float /*dt*/)
{
    constexpr uint32_t kScript_PickedUp = ape::NameHash("OnPickup");
    constexpr uint32_t kMsgKey_PickUp = ape::NameHash("SystemCracker");
    constexpr uint32_t kMsg_PickUp = ape::NameHash("OnKey");

    for (int i = 0; i < field_68C.size; ++i) {
        auto* target = static_cast<SystemCrackerDrone*>(field_68C.data[i]);
        if (!target)
            continue;
        const bool alive = target->flags & kEnt_Alive;
        if ((target->typeBits[0] & kType_Bit1) && (target->IsDead() || !alive))
            continue;
        if (!(target->typeBits[0] & kType_Stackable) || target->IsDead())
            continue;

        if (target->stacking && !target->parent && !target->holder) {
            // A free stack base: picked up onto the model part (one at a time).
            if (held)
                continue;
            ape::world::ApeObj* part = FindModelPart();
            if (!part)
                continue;
            target->stackObject = part;
            held = target;
            target->holder = this;
            if (auto* script = static_cast<ape::ApeAnimScriptInstance*>(held->GetAnimScript()))
                script->SetStateAndUpdate(kScript_PickedUp);
            if (ape::ApeAnimScriptInstance* script = StartScript(target->nameHash, 0, true))
                script->Update(1.0f / 60.0f);
            PostToListeners(this, kMsgKey_PickUp, kMsg_PickUp, 0);
            continue;
        }

        // Anything else hurts the figure (while it plays) and is hurt or knocked away.
        EntityHitRecord hit;
        hit.source = target;
        hit.reaction = 0;
        hit.damageBits = 0;
        hit.flags = uint16_t((1u << 13) | ((target->classBits & 1) ? EntityHitRecord::kHit_FromPlayer : 0));
        hit.vec10 = target->transform.translation;
        hit.data.impact.direction = {0.0f, 1.0f, 0.0f, 0.0f};    // console global 0x01164B60
        hit.data.impact.direction2 = {0.0f, 0.0f, 0.0f, 0.0f};   // console global 0x01164B40 (assumed zero)
        hit.data.impact.damage = target->field_214;
        hit.data.impact.push = 0.0f;
        hit.data.impact.flags_48 = 0;
        hit.data.impact.linked = nullptr;
        if (GetTargetState() == 3)
            OnHitCategory1(hit);

        if (target->field_29E) {
            target->Damage(target->maxHealth, this, 0);
        } else if (target->GetRigidBody() && target->GetSpeed() > 0.0f) {
            ape::Vec3 away = {target->transform.translation.x - transform.translation.x,
                              target->transform.translation.y - transform.translation.y,
                              target->transform.translation.z - transform.translation.z, 0.0f};
            const float len = std::sqrt(away.x * away.x + away.y * away.y + away.z * away.z);
            if (len > 0.0f) {
                away = {away.x / len, away.y / len, away.z / len, 0.0f};
                target->Knock(away);
            }
        }
    }
    field_68C.size = 0;
}

void SystemCrackerShip::SpinModel(float dt)
{
    ape::Quat spin, current, turned;
    ape::QuatFromAxisAngle(spin, kWorldUp, dt * 0.5f * kPi * 2.0f);
    ape::QuatFromMatrix34(current, model->GetLocal());
    ape::QuatMul(turned, spin, current);
    ape::QuatNormalizeInPlace(turned);
    ape::Matrix34 local = model->GetLocal();
    ape::Matrix34 rotation;
    ape::Matrix34FromQuat(rotation, turned, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
    ape::Matrix34CopyRotation(local, rotation);
    model->SetLocalTransform(local);
    if (EntityComponent* skin = EntitySkin(this))
        SkinSetFlag30(skin, true);
}

// The figure flies from introStart to a point in front of the camera
// (Mechanic.SystemCracker.* tunings) over a second, turning to face
// RotFactor half turns past the camera; then the model spins.
void SystemCrackerShip::UpdateIntro(float dt)
{
    using namespace objects;
    introTime += dt * 2.0f;
    const float progress = std::min(introTime * 0.5f, 1.0f);
    // NOTE: the console's tilt term (TiltFactor) only applies past a
    // progress of 1, which the clamp rules out.
    const float tilt = 0.0f;
    float wanted = g_mechanicSystemCrackerRotFactor * kPi + kPi;
    const ape::Matrix34& cam = g_game->camera->transform;
    const float dist = g_mechanicSystemCrackerDistanceFactor;
    ape::Vec3 pos = {introStart.x + ((cam.translation.x - introStart.x) * dist - cam.xAxis.x) * progress,
                     introStart.y + ((cam.translation.y - introStart.y) * dist - cam.xAxis.y) * progress,
                     introStart.z + ((cam.translation.z - introStart.z) * dist - cam.xAxis.z) * progress, 0.0f};
    const float lift = progress * g_mechanicSystemCrackerLiftFactor * kPi * 2.0f;
    const float up = g_mechanicSystemCrackerUpFactor, side = g_mechanicSystemCrackerSideFactor;
    pos = {pos.x + cam.yAxis.x * up + cam.xAxis.x * side, pos.y + cam.yAxis.y * up + cam.xAxis.y * side,
           pos.z + cam.yAxis.z * up + cam.xAxis.z * side, 0.0f};

    // Ease the facing towards the wanted angle.
    if (wanted < 0.0f)
        wanted += kTwoPi;
    float diff = wanted - facingAngle;
    if (diff < 0.0f) {
        if (diff < -kPi)
            diff += kTwoPi;
    } else if (diff > kPi) {
        diff -= kTwoPi;
    }
    facingAngle += diff * 0.1f;

    const float c = ape::FastCos(facingAngle), s = ape::FastSin(facingAngle);
    const ape::Vec3& base = std::fabs(cam.zAxis.y) > 0.9f ? cam.yAxis : cam.zAxis;
    ape::Vec3 forward = {base.x * c + cam.xAxis.x * s, 0.0f, base.z * c + cam.xAxis.z * s, 0.0f};
    ape::Vec3Normalize(forward);
    ape::Matrix34 rotation;
    ape::Matrix34FromAxes(rotation, ape::Vec3{forward.z, 0.0f, -forward.x, 0.0f}, kWorldUp, forward,
                          ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
    ape::Matrix34 placed;
    ape::Matrix34FromRotationTranslation(placed, rotation, pos);

    ape::Quat liftTurn, tiltTurn;
    ape::QuatFromAxisAngle(liftTurn, cam.xAxis, lift);
    ape::QuatFromAxisAngle(tiltTurn, cam.zAxis, tilt);
    ape::Matrix34 m;
    ape::Matrix34FromQuat(m, liftTurn, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
    ape::Matrix34PostMultiply(m, placed);
    ape::Matrix34 result;
    ape::Matrix34FromQuat(result, tiltTurn, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
    ape::Matrix34PostMultiply(result, m);
    SetTransform(result);

    if (model && progress == 1.0f)
        SpinModel(dt);
}

// @func 0x0018BC90 SystemCrackerShip::Update
bool SystemCrackerShip::Update(float dt)
{
    if (health <= 0.0f) {
        if (EntityComponent* skin = EntitySkin(this))
            SkinSetFlag30(skin, false);
    }

    switch (GetTargetState()) {
    case 0:
        SetTargetState(1);
        break;
    case 1:
        SetTargetState(4);
        break;
    case 2:
        if (rigidBody)
            MoveTo(dt);
        break;
    case 3: {
        // NOTE: the console reads the flag of whatever minigame runs; the
        // figures only exist in the System Cracker game.
        auto* game = static_cast<gameplay::SystemCrackerGame*>(g_game->minigame);
        if (!game || !game->playing)
            break;
        SetVisible(true, true, true, true);
        if (health > 0.0f && flashing)
            flashTime += dt;
        UpdateControl(dt);
        UpdateDrawing(dt);
        if (environmentCooldown > 0.0f)
            environmentCooldown -= dt;
        if (impactCooldown > 0.0f)
            impactCooldown -= dt;
        ProcessTouched(dt);
        AddToInstanceRenderList(this);
        break;
    }
    case 4:
        SetTargetState(3);
        break;
    case 7:
        if (rigidBody)
            UpdateIntro(dt);
        break;
    case 8:
        if (model)
            SpinModel(dt);
        break;
    case 200:
        appearTime -= dt;
        if (appearTime > 0.0f) {
            Push(dt);
            ProcessTouched(dt);
        } else {
            SetVisible(true, true, true, true);
            SetTargetState(3);
        }
        break;
    default:
        break;
    }
    return ScriptedEntity::Update(dt);
}

} // namespace entity
} // namespace sly
