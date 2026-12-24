// openTIT - RigidProp: a scripted entity with a Havok rigid body built from
// its definition's collision object (vtable 0x00B143A8, 0x00168114-0x0016A358).
// Hits push the body and hurt the prop by the definition's per-category
// scales; destroyed props stay in state 7.
#include "sly/entity/PropEntities.h"
#include "ape/core/ApeString.h"

#include "sly/entity/CharacterHooks.h"
#include "sly/entity/EntityHits.h"
#include "sly/entity/EntityHooks.h"
#include "sly/entity/PhysicsHooks.h"

#include "ape/math/ApeMatrixOps.h"
#include "ape/anim/ApeAnimScript.h"
#include "sly/components/Components.h"
#include "ape/world/ApeBase.h"
#include "ape/world/ApeDef.h"
#include "ape/world/ApeObj.h"
#include <algorithm>
#include <cmath>

namespace sly {
namespace entity {

namespace {

// Messages that pay out the prop's score to whoever destroyed it.
constexpr uint32_t kMsg_Killed = ape::NameHash("EntityDeath");
constexpr uint32_t kMsg_B94AE51B = ape::NameHash("OnPickup");
constexpr uint32_t kComp_Scoring = 0x28;
// Entity type bit 1: entities that record what they attack (+0x174).
constexpr uint32_t kType_Attacker = 0x02;

} // namespace

// @func 0x001683F0 RigidProp::Release
bool RigidProp::Release(bool kill)
{
    if (kill) {
        SetPropState(kProp_Removed, 0);
        ReleaseBody(bodyAction);
    }
    return ScriptedEntity::Release(kill);
}

// @func 0x001684EC RigidProp::SetFlag80
// The flag takes the body out of the physics world; clearing it puts a
// dynamic prop's body back.
void RigidProp::SetFlag80(bool on, int part)
{
    Entity::SetFlag80(on, part);
    if (!rigidBody || RigidBodyInWorld(rigidBody) != on)
        return;
    if (on) {
        RigidBodyRemoveFromWorld(rigidBody);
    } else if (propState == kProp_Dynamic) {
        RigidBodyAddToWorld(rigidBody, ~0u);
        if (bodyAction)
            PhysicsAddAction(bodyAction);
    }
}

// @func 0x0016A358 RigidProp::HandleMessage
// When the entity that destroyed the prop reports the kill, the prop's
// score goes to player 0.
void RigidProp::HandleMessage(const EntityMessage& msg)
{
    Entity* sender = MessageSenderEntity(msg);
    if ((msg.id != kMsg_Killed && msg.id != kMsg_B94AE51B) || !sender || !(sender->typeBits[0] & kType_Attacker))
        return;
    if (AttackTargetOf(sender) != this)
        return;
    if (EntityComponent* scoring = sender->GetComponent(kComp_Scoring)) {
        const int points = int(ScoringValue(scoring));
        ScoringAward(scoring, points, 1);
        AddPlayerScore(0, points);
    }
}

// @func 0x00169D50 RigidProp::UpdateTransform
void RigidProp::UpdateTransform(float dt)
{
    Entity::UpdateTransform(dt);
    constexpr uint32_t kSpinObject = ape::NameHash("STATIC_PS3ControllerObject");
    ape::world::ApeObj* spinner = ape::world::FindInstance(kSpinObject, 0);
    if (!spinner || spinner->m_pivot == &ape::world::kWorldIdentity)
        return;
    ape::Matrix34 rotation;
    ape::Matrix34FromQuat(rotation, spin, ape::world::kWorldZero);
    // The animated pivot is the object's own matrix (only the shared default is constant).
    auto& pivot = const_cast<ape::Matrix34&>(*spinner->m_pivot);
    ape::world::Matrix34Mul(pivot, rotation, pivot);
    spinner->MarkDirty();
    for (ape::world::ApeObj* o = spinner; o; o = o->GetParent())
        o->MarkDirty();
}

// @func 0x00169AB0 RigidProp::SetTransform
void RigidProp::SetTransform(const ape::Matrix34& m)
{
    Entity::SetTransform(m);
    if (rigidBody)
        MoveBody(rigidBody, m);
}

// @func 0x00169280 RigidProp::CanInteractWith
bool RigidProp::CanInteractWith(Entity* other, int kind, float* priority)
{
    if (propState != kProp_Dynamic && propState < kProp_Destroyed)
        return false;
    return CanBePickedUp(other, kind, Def()->damage, interactor, priority);
}

// @func 0x00168620 RigidProp::SetVelocity
void RigidProp::SetVelocity(const ape::Vec3& velocity)
{
    SetBodyVelocity(rigidBody, velocity);
}

// @func 0x00168714 RigidProp::GetVelocity
ape::Vec3 RigidProp::GetVelocity()
{
    return BodyVelocity();
}

// @func 0x001691D4 RigidProp::GetAimPoint
ape::Vec3 RigidProp::GetAimPoint()
{
    return BodyMassCenter();
}

// @func 0x001687B0 RigidProp::CanBeDamaged
bool RigidProp::CanBeDamaged() const
{
    return Def()->damage.CanHurt();
}

// @func 0x00168810 RigidProp::OnHitCategory0
void RigidProp::OnHitCategory0(EntityHitRecord& hit)
{
    HitCollision(Def()->damage, hit);
}

// @func 0x00168950 RigidProp::OnHitCategory1
void RigidProp::OnHitCategory1(EntityHitRecord& hit)
{
    HitImpact(Def()->damage, hit);
}

// @func 0x00168BD0 RigidProp::OnHitCategory2
void RigidProp::OnHitCategory2(EntityHitRecord& hit)
{
    HitBlast(Def()->damage, hit, false);
}

// @func 0x00168E50 RigidProp::OnHitCategory3
void RigidProp::OnHitCategory3(EntityHitRecord& hit)
{
    HitEnvironment(Def()->damage, hit);
}

// @func 0x00169040 RigidProp::OnHitCategory4
// Projectiles hurt with the hit's own reaction as the damage type.
void RigidProp::OnHitCategory4(EntityHitRecord& hit)
{
    HitProjectile(Def()->damage, hit, hit.reaction);
}

// @func 0x001690F8 RigidProp::Damage
bool RigidProp::Damage(float amount, Entity* source, uint32_t type)
{
    if (amount <= 0.0f)
        return true;
    if (health > 0.0f) {
        ScriptedEntity::Damage(amount, source, type);
        if (health == 0.0f)
            SetPropState(kProp_Destroyed, 0);
    }
    return health > 0.0f;
}

// @func 0x001691C8 RigidProp::ProjectileDamageScale
float RigidProp::ProjectileDamageScale() const
{
    return Def()->damage.projectileScale;
}

// @func 0x001693D0 RigidProp::PostUpdate
bool RigidProp::PostUpdate(float dt)
{
    constexpr uint32_t kScript_Bump = ape::NameHash("Impact");  // NOTE: name from use
    constexpr uint32_t kComp_Scoring = 0x28;
    constexpr float kPartnerPushSpeed = 80.0f;

    if (rigidBody && RigidBodyInWorld(rigidBody))
        RigidBodyActivate(rigidBody);

    switch (propState) {
    case kProp_Dynamic: {
        if (rigidBody && !(flags & kEnt_80) && !RigidBodyInWorld(rigidBody)) {
            SetPropState(3, 0);   // the body fell out of the world
            break;
        }
        if (field_1C0) {
            if (animScript)
                animScript->SetState(kScript_Bump);
            if (field_1C1) {
                field_1C1 = 0;
                ++pickups;
                if (partner) {
                    // The prop bounces off the partner horizontally.
                    const float dx = transform.translation.x - partner->transform.translation.x;
                    const float dz = transform.translation.z - partner->transform.translation.z;
                    const float distance = std::sqrt(dx * dx + dz * dz);
                    if (distance > 0.01f) {
                        const ape::Vec3 away{dx / distance, 0.0f, dz / distance, 0.0f};
                        ape::Vec3 v = GetVelocity();
                        const float along = v.x * away.x + v.y * away.y + v.z * away.z;
                        v.x += away.x * (kPartnerPushSpeed - along);
                        v.y += away.y * (kPartnerPushSpeed - along);
                        v.z += away.z * (kPartnerPushSpeed - along);
                        SetVelocity(v);
                    }
                    if (auto* scoring = static_cast<components::ScoringComponent*>(partner->GetComponent(kComp_Scoring, nullptr))) {
                        const int points = int(scoring->score);
                        scoring->ShowScore(points, 1);
                        score += uint32_t(points);
                    }
                    partner = nullptr;
                }
            }
            field_1C0 = 0;
        }
        field_1CC = std::max(0.0f, field_1CC - 2.0f * dt);
        dynamicTime += dt;
        const float lifetime = Def()->field_C0;
        if (lifetime >= 0.0f && dynamicTime >= lifetime) {
            SetPropState(3, 0);
            break;
        }
        if (rigidBody)
            transform = RigidBodyTransform(rigidBody);
        GameWorldQueueCallback(0, &QueuedUpdateTransform, this, this);
        break;
    }
    case 2:
        SetPropState(kProp_Dynamic, 0);
        partner = nullptr;
        field_1CC = 0.0f;
        break;
    case 3:
        SetPropState(2, 0);
        break;
    case 5:
        SetPropState(6, 0);
        break;
    case 6:
        return false;
    case kProp_Destroyed:
        if (health <= 0.0f)
            SetPropState(3, 0);
        break;
    default:
        break;
    }
    stateTime += dt;
    return true;
}

// @func 0x00167570 RigidProp::SetPropState
void RigidProp::SetPropState(int32_t state, uint32_t arg)
{
    (void)arg;
    if (state == propState)
        return;
    switch (state) {
    case kProp_Dynamic:
        if (rigidBody && !RigidBodyInWorld(rigidBody) && !(flags & kEnt_80)) {
            RigidBodyAddToWorld(rigidBody, collisionGroup);
            if (bodyAction)
                PhysicsAddAction(bodyAction);
        }
        stateTime = 0.0f;
        dynamicTime = 0.0f;
        break;
    case 2:
    case 3:
    case kProp_Removed:
        state = kProp_Removed;
        if (rigidBody && RigidBodyInWorld(rigidBody))
            RigidBodyRemoveFromWorld(rigidBody);
        field_1C0 = 0;
        field_1C1 = 0;
        pickups = 0;
        break;
    default:
        break;
    }
    propState = state;
}

} // namespace entity
} // namespace sly
