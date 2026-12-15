// openTIT - TargetableA trails: the paths a minigame figure draws
// (0x0017FCE8-0x00182B68; see PropEntities.h).
#include "sly/entity/ScriptedEntity.h"
#include "ape/anim/ApeAnimScript.h"
#include "sly/entity/PropEntities.h"

#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsWorld.h"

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

// @func 0x0017FCE8 TargetableA::Trail::AddPoint
void TargetableA::Trail::AddPoint(const ape::Vec3& position)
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

// @func 0x0017FF98 TargetableA::Trail::Update
void TargetableA::Trail::Update(float dt)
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

// @func 0x00182B68 TargetableA::Trail::FindCrossing
bool TargetableA::Trail::FindCrossing()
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

// @func 0x001825B8 TargetableA::Trail::CastAlong
bool TargetableA::Trail::CastAlong(TargetableA* owner)
{
    constexpr uint32_t kTypeBit_Scripted = 1;
    constexpr uint32_t kTypeBit_StackBlock = 9;   // TargetableB
    constexpr uint32_t kScript_TrailHit = 0xDC7411DBu;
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
                const bool killable = !hit->HasTypeBit(kTypeBit_StackBlock) || static_cast<TargetableB*>(hit)->field_218;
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

// @func 0x0017F8E8 TargetableA::FollowPoint::Step
void TargetableA::FollowPoint::Step(const TargetableA& owner, const ape::Matrix34& frame, float dt)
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

// @func 0x0017F430 TargetableA::CastRay
bool TargetableA::CastRay(const ape::Vec3& from, const ape::Vec3& direction, ape::Vec3& hitPoint,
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

// @func 0x00187178 TargetableA::UpdateAim
void TargetableA::UpdateAim()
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

} // namespace entity
} // namespace sly
