// openTIT - <MagNet> / <SpeedBoost> components (0x00255F18, 0x002560F0,
// 0x002B2A70-0x002B6728).
#include "sly/components/PulseField.h"

#include "ape/math/ApeMath.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/entity/ScriptedEntity.h"
#include "sly/physics/PhysicsQuery.h"

namespace sly {
namespace components {

// Inline part of both console constructors (the two copies are tagged on
// the derived constructors).
PulseFieldComponent::PulseFieldComponent(const PulseFieldComponentDesc* desc)
    : EntityComponent(desc)
    , radius(desc->radius)
    , strength(desc->strength)
    , damping(desc->damping)
    , onDuration(desc->onDuration)
    , offDuration(desc->offDuration)
    , timeOffset(desc->timeOffset)
{
    listener.outer = this;
    timer = timeOffset;
    period = onDuration + offDuration;
}

PulseFieldComponent::~PulseFieldComponent() = default;

// @func 0x002B2CF8 MagNetComponent::AddEntity
// @func 0x002B5358 SpeedBoostComponent::AddEntity
void PulseFieldComponent::AddEntity(entity::Entity* entity)
{
    for (uint32_t i = 0; i < affected.Count(); ++i) {
        if (affected[i] == entity) {
            states[i] = 1;
            return;
        }
    }
    affected.PushBack(entity);
    impulses.PushBack(entity->Position());
    states.PushBack(2);
    phases.PushBack(ape::RandomUnit(ape::g_gameRandom) * 5.0f);
}

// @func 0x002B2FC0 MagNetComponent::ReleaseAll
// @func 0x002B5620 SpeedBoostComponent::ReleaseAll
void PulseFieldComponent::ReleaseAll()
{
    // NOTE: the console stores the hkHalf 0x411C (9.75) as the gravity factor.
    constexpr float kRestoredGravityFactor = 9.75f;
    constexpr uint32_t kPhys_ReleasedByPulseField = 0x00080000u;
    for (uint32_t i = 0; i < affected.Count(); ++i) {
        entity::Entity* e = affected[i];
        if (!e)
            continue;
        if (e->HasTypeBit(1) && static_cast<entity::ScriptedEntity*>(e)->IsDead())
            continue;
        if (!e->HasTypeBit(13))
            continue;
        auto* physical = static_cast<entity::PhysicalEntity*>(e);
        void* body = physical->GetRenderObject();
        entity::RigidBodySetGravityFactor(body, kRestoredGravityFactor);
        entity::RigidBodyActivate(body);
        entity::RigidBodySetLinearVelocity(body, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
        physical->field_270 |= kPhys_ReleasedByPulseField;
    }
    affected.Clear();
    impulses.Clear();
    states.Clear();
    phases.Clear();
}

void PulseFieldComponent::RemoveEntityAt(uint32_t index)
{
    affected.RemoveAtSwap(index);
    impulses.RemoveAtSwap(index);
    states.RemoveAtSwap(index);
    phases.RemoveAtSwap(index);
}

// Inline part of 0x002B31F8 / 0x002B5848.
bool PulseFieldComponent::AdvanceCycle(float dt, uint32_t onState, uint32_t offState)
{
    if (period == 0.0f)
        return false;
    timer += dt;
    if (timer > period) {
        timer -= period;
        owner->SetScriptState(onState);
    }
    if (timer > onDuration) {
        ReleaseAll();
        if (timer - dt <= onDuration)
            owner->SetScriptState(offState);
        return false;
    }
    return radius > 0.0f;
}

void PulseFieldComponent::CollectEntities(float dt)
{
    for (uint32_t i = 0; i < states.Count(); ++i) {
        states[i] = 0;
        phases[i] += dt;
    }
    const ape::Vec3& center = owner->Position();
    const ape::Vec3 boxMin = {center.x - radius, center.y - radius, center.z - radius, 0.0f};
    const ape::Vec3 boxMax = {center.x + radius, center.y + 4.0f, center.z + radius, 0.0f};
    constexpr int kMaxFound = 64;
    entity::Entity* found[kMaxFound];
    const int count = physics::QueryAabbEntities(boxMin, boxMax, found, kMaxFound, false);
    for (int i = 0; i < count; ++i) {
        entity::Entity* e = found[i];
        if (e == owner || e->HasTypeBit(6) || !e->HasTypeBit(1))
            continue;
        AddEntity(e);
    }
}

void PulseFieldComponent::DropStaleEntities(ape::ApeTArray<ape::Vec3>& corrections)
{
    constexpr float kReturnGain = 10.0f;
    uint32_t i = 0;
    while (i < affected.Count()) {
        auto* e = static_cast<entity::ScriptedEntity*>(affected[i]);
        if (states[i] == 0 || e->IsDead() || !(e->flags & entity::kEnt_Alive)) {
            RemoveEntityAt(i);
            continue;
        }
        ape::Vec3 correction = {0.0f, 0.0f, 0.0f, 0.0f};
        if (void* body = e->GetRenderObject()) {
            const ape::Vec3 velocity = entity::RigidBodyLinearVelocity(body);
            const ape::Vec3& pos = e->Position();
            const ape::Vec3& start = impulses[i];
            correction = {(start.x - pos.x) * kReturnGain - velocity.x, (start.y - pos.y) * kReturnGain - velocity.y,
                          (start.z - pos.z) * kReturnGain - velocity.z, 0.0f};
        }
        corrections.PushBack(correction);
        ++i;
    }
}

void PulseFieldComponent::DropUnsupportedEntities()
{
    constexpr float kProbeDepth = 3.0f;
    constexpr int kMaxHits = 16;
    uint32_t i = 0;
    while (i < affected.Count()) {
        if (states[i] != 2) {
            ++i;
            continue;
        }
        const ape::Vec3& from = affected[i]->Position();
        const ape::Vec3 to = {from.x, from.y - kProbeDepth, from.z, 0.0f};
        physics::RayHit hits[kMaxHits];
        const int count = physics::CastRayAll(from, to, hits, kMaxHits);
        bool onOwner = false;
        for (int h = 0; h < count; ++h) {
            // Only solid layers (1-4 and 28) count, as on the console.
            const uint32_t layer = hits[h].collisionLayer;
            if ((layer >= 1 && layer <= 4) || layer == 28) {
                // NOTE: the console compares the hit rigid body with the
                // owner's body (slot 36); the owning entity is equivalent.
                if (hits[h].entity == owner)
                    onOwner = true;
            }
        }
        if (onOwner)
            ++i;
        else
            RemoveEntityAt(i);
    }
}

// @func 0x002B31F8 MagNetComponent::Update
void MagNetComponent::Update(float dt)
{
    constexpr uint32_t kState_On = 0x2AC36AC9u;
    constexpr uint32_t kState_Off = 0x2DA9EDA5u;
    constexpr float kPi = 3.1415f;
    constexpr float kBobAmplitude = 0.25f;
    constexpr float kSwayAmplitude = 0.4f;
    // NOTE: shared console axes 0x01164B70 (assumed +Z) and 0x01164B50 (assumed +X).
    const ape::Vec3 bobAxis = {0.0f, 0.0f, 1.0f, 0.0f};
    const ape::Vec3 swayAxis = {1.0f, 0.0f, 0.0f, 0.0f};

    if (!AdvanceCycle(dt, kState_On, kState_Off))
        return;
    CollectEntities(dt);
    // NOTE: the corrections are computed but the net does not use them.
    ape::ApeTArray<ape::Vec3> corrections;
    DropStaleEntities(corrections);
    DropUnsupportedEntities();

    const float t = timer / onDuration;
    for (uint32_t i = 0; i < affected.Count(); ++i) {
        void* body = affected[i]->GetRenderObject();
        if (!body)
            continue;
        entity::RigidBodyActivate(body);
        entity::RigidBodySetLinearVelocity(body, ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f});
        const float bob = ape::FastCos(t * kPi * 4.0f + phases[i]) * kBobAmplitude;
        const float sway = ape::FastCos(t * kPi * 2.0f + phases[i]) * kSwayAmplitude;
        const ape::Vec3& start = impulses[i];
        ape::Matrix34 transform = entity::RigidBodyTransform(body);
        transform.translation = {start.x + bob * bobAxis.x + sway * swayAxis.x,
                                 start.y + bob * bobAxis.y + sway * swayAxis.y,
                                 start.z + bob * bobAxis.z + sway * swayAxis.z, 0.0f};
        entity::RigidBodySetTransform(body, transform);
    }
}

// @func 0x002B5848 SpeedBoostComponent::Update
void SpeedBoostComponent::Update(float dt)
{
    constexpr uint32_t kState_On = 0x9AC82E9Bu;
    constexpr uint32_t kState_Off = 0xBE3DA413u;
    if (!AdvanceCycle(dt, kState_On, kState_Off))
        return;
    CollectEntities(dt);
    ape::ApeTArray<ape::Vec3> corrections;
    DropStaleEntities(corrections);
    DropUnsupportedEntities();
    // NOTE: like the console, corrections are indexed by the surviving
    // entities even when DropUnsupportedEntities removed some.
    for (uint32_t i = 0; i < affected.Count() && i < corrections.Count(); ++i) {
        if (void* body = affected[i]->GetRenderObject())
            entity::RigidBodyApplyForce(body, dt, corrections[i]);
    }
}

// @func 0x002560F0 MagNetComponent::MagNetComponent
MagNetComponent::MagNetComponent(const MagNetComponentDesc* desc) : PulseFieldComponent(desc) {}

// @func 0x002B2A70 MagNetComponent::~MagNetComponent
// @func 0x002B2C30 MagNetComponent::~MagNetComponent (deleting)
// @func 0x002B2CC4 MagNetComponent::Listener::~Listener (thunk)
// @func 0x002B2C78 MagNetComponent::Listener::~Listener (deleting thunk)
MagNetComponent::~MagNetComponent() = default;

// @func 0x002B425C MagNetComponent::OnListenerMessage
// @func 0x002B4260 MagNetComponent::Listener::OnMessage (thunk)
void MagNetComponent::OnListenerMessage(const ListenerMessage& msg)
{
    (void)msg;
}

// @func 0x00255F18 SpeedBoostComponent::SpeedBoostComponent
SpeedBoostComponent::SpeedBoostComponent(const SpeedBoostComponentDesc* desc) : PulseFieldComponent(desc) {}

// @func 0x002B50D4 SpeedBoostComponent::~SpeedBoostComponent
// @func 0x002B5294 SpeedBoostComponent::~SpeedBoostComponent (deleting)
// @func 0x002B5328 SpeedBoostComponent::Listener::~Listener (thunk)
// @func 0x002B52DC SpeedBoostComponent::Listener::~Listener (deleting thunk)
SpeedBoostComponent::~SpeedBoostComponent() = default;

// @func 0x002B6724 SpeedBoostComponent::OnListenerMessage
// @func 0x002B6728 SpeedBoostComponent::Listener::OnMessage (thunk)
void SpeedBoostComponent::OnListenerMessage(const ListenerMessage& msg)
{
    (void)msg;
}

} // namespace components
} // namespace sly
