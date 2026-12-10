// openTIT - <MagNet> / <SpeedBoost> components (0x00255F18, 0x002560F0,
// 0x002B2A70-0x002B6728).
#include "sly/components/PulseField.h"

#include "ape/math/ApeMath.h"
#include "sly/entity/CharacterHooks.h"
#include "sly/entity/PhysicalEntity.h"
#include "sly/entity/PhysicsHooks.h"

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
