// openTIT - Combat hit volumes (0x00277C90, 0x002D41F0); the combat
// component's add/update live in CombatComponent.cpp.
#include "sly/components/CombatHitVolume.h"
#include "sly/components/CombatComponent.h"
#include "sly/components/ComponentTuning.h"

#include "ape/math/ApeMatrixOps.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/physics/PhysicsQuery.h"

#include <algorithm>
#include <cmath>

namespace sly {
namespace components {

namespace {
constexpr uint32_t kTypeBit_Scripted = 1;      // scripted entities (health, hit slots)
constexpr uint32_t kTypeMask_Character = 0x8;  // Entity::typeBits[0] bit 3
constexpr uint32_t kLayer_SeeThrough = 0x17;   // collision layer that never blocks a hit
constexpr int32_t kCombatMode_HitNonCharactersThroughWalls = 0x8;   // EntityComp.Combat.Mode bit 3
constexpr uint8_t kAttackType_9 = 9;           // NOTE: attack type that cannot hit characters
constexpr uint64_t kClass_Player = 1;
constexpr float kDegToRad = 0.0174533f;
} // namespace

// @func 0x00277C90 MakeHitVolumeShape
physics::Shape MakeHitVolumeShape(const CombatAttack::VolumeShape& shape)
{
    switch (shape.shape) {
    case CombatAttack::kShape_Sphere:
        return physics::Shape::MakeSphere(shape.extent[0]);
    case CombatAttack::kShape_Capsule: {
        const float half = std::max((shape.extent[1] - shape.extent[0]) * 0.5f, 0.001f);
        return physics::Shape::MakeCapsule({0.0f, half, 0.0f, 0.0f}, {0.0f, -half, 0.0f, 0.0f}, shape.extent[0]);
    }
    case CombatAttack::kShape_Box:
        // NOTE: the console box keeps a convex radius of 0.05 around these
        // half extents; the PC box has none.
        return physics::Shape::MakeBox({shape.extent[0], shape.extent[1], shape.extent[2], 0.0f});
    default:
        return physics::Shape{};
    }
}

HitVolume::HitVolume(CombatComponent* combatComponent, const CombatAttack::VolumeShape& shape, const ape::Matrix34& frame)
    : physics::Phantom(MakeHitVolumeShape(shape), frame)
    , combat(combatComponent)
    , volumeShape(shape)
    , localOffset(physics::IdentityFrame())
{
}

// @func 0x00761A68 HitVolume::~HitVolume
// @func 0x00765BEC HitVolume::~HitVolume (deleting)
HitVolume::~HitVolume() = default;

// @func 0x002D41F0 HitVolumeContacts::AddContact
void HitVolumeContacts::AddContact(const physics::ShapeCastResult& contact)
{
    entity::Entity* attacker = volume->combat->owner;
    if (volume->filter && !volume->filter(attacker, contact, volume->filterData))
        return;
    physics::WorldObject* body = contact.object;
    if (std::find(volume->touched.begin(), volume->touched.end(), body) != volume->touched.end())
        return;

    // A sphere volume may be cut down to a sector in front of it: up to
    // extent[2] above its centre and within extent[1] radians of its
    // forward (z) axis, measured in the horizontal plane.
    const CombatAttack::VolumeShape& shape = volume->volumeShape;
    if (shape.shape == CombatAttack::kShape_Sphere && (shape.extent[1] > 0.0f || shape.extent[2] > 0.0f)) {
        ape::Vec3 local = contact.position;
        ape::Matrix34InvTransformPointInPlace(local, to);
        if (shape.extent[2] > 0.0f && local.y > shape.extent[2])
            return;
        float angle = 0.0f;
        const float length = std::sqrt(local.x * local.x + local.y * local.y + local.z * local.z);
        if (length >= 1e-5f) {
            // Up (0, 1, 0) crossed with the contact's direction: its length
            // is the horizontal part, its x the forward part.
            const float x = local.z / length, z = -local.x / length;
            const float side = std::sqrt(x * x + z * z);
            if (side >= 1e-5f)
                angle = std::acos(std::clamp(x / side, -1.0f, 1.0f));
        }
        if (angle > shape.extent[1])
            return;
    }

    entity::Entity* target = physics::OwnerEntity(body);
    if (target && target->HasTypeBit(kTypeBit_Scripted)) {
        if (volume->attackType == kAttackType_9 && (target->typeBits[0] & kTypeMask_Character))
            return;
        if (volume->needsLineOfSight) {
            physics::RayHit blocker;
            if (physics::CastRayClosest(attackerCentre, contact.position, filterInfo, blocker)) {
                const auto* hitObject = static_cast<const physics::WorldObject*>(blocker.body);
                if (hitObject && hitObject->Type() == physics::ObjectType::Body && hitObject != body &&
                    blocker.collisionLayer != kLayer_SeeThrough) {
                    if (!(g_combatMode.Get() & kCombatMode_HitNonCharactersThroughWalls))
                        return;
                    if (target->typeBits[0] & kTypeMask_Character)
                        return;
                }
            }
        }

        // Speed of the contact point with the volume's move this frame.
        ape::Vec3 local, before;
        ape::Matrix34InvTransformPoint(local, contact.position, to);
        ape::Matrix34TransformPoint(before, local, from);
        const float invDt = dt > 0.0f ? 1.0f / dt : 0.0f;

        const HitVolumeDamage& damage = volume->damage;
        entity::EntityHitRecord hit;
        hit.source = attacker;
        hit.reaction = damage.reaction;
        hit.damageBits = uint16_t(damage.damageTypes);
        hit.flags = uint16_t(1u << 13) | entity::EntityHitRecord::kHit_Deferrable;
        if (attacker && (attacker->classBits & kClass_Player))
            hit.flags |= entity::EntityHitRecord::kHit_FromPlayer;
        hit.vec10 = contact.position;
        hit.data.impact.direction = {contact.normal.x, contact.normal.y, contact.normal.z, 0.0f};
        hit.data.impact.direction2 = {(contact.position.x - before.x) * invDt, (contact.position.y - before.y) * invDt,
                                      (contact.position.z - before.z) * invDt, 0.0f};
        hit.data.impact.damage = damage.damage;
        hit.data.impact.push = damage.impulse;
        hit.data.impact.flags_48 = (damage.sideA ? 0x80000000u : 0u) | (damage.sideB ? 0x40000000u : 0u);
        // Receivers read the attack's hit direction and type.
        hit.data.impact.linked = damage.attack;
        static_cast<entity::ScriptedEntity*>(target)->OnHitCategory1(hit);

        // Each entity is hit once per attack.
        auto& hitEntities = volume->combat->hitEntities;
        if (hitEntities.FindLast(target) < 0)
            hitEntities.PushBack(target);
        hitEntity = true;
        if (damage.hitScript)
            target->StartScript(damage.hitScript, 0, true);
    } else if (body && body->Type() == physics::ObjectType::Body) {
        // Other bodies only count as walls.
        if (std::fabs(contact.normal.y) > ape::FastCos(g_combatWallAngleMin * kDegToRad))
            return;
    } else {
        return;
    }

    if (!volume->repeatHits)
        volume->touched.push_back(body);
    hits.push_back(contact);
}

// @func 0x00760760 HitVolumeContacts::~HitVolumeContacts
// @func 0x00765CD4 HitVolumeContacts::~HitVolumeContacts (deleting)
HitVolumeContacts::~HitVolumeContacts() = default;

} // namespace components
} // namespace sly
