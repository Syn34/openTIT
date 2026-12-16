// openTIT - <MagNet> (type 0x2A, vtable 0x00B1CCD8) and <SpeedBoost> (type
// 0x2B, vtable 0x00B1CDB0) components, 0x84 bytes each: radial fields that
// switch on and off periodically and push or pull what is inside. Both embed
// a listener interface (vtables 0x00B1CD24 / 0x00B1CDFC) that ignores its
// messages.
#pragma once

#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"
#include "sly/components/ComponentHooks.h"
#include "sly/components/Components.h"

namespace sly {
namespace components {

class PulseFieldComponent : public EntityComponent {
public:
    explicit PulseFieldComponent(const PulseFieldComponentDesc* desc);
    ~PulseFieldComponent() override;
    // Slot 16 (listener interface slot 2): messages are ignored.
    virtual void OnListenerMessage(const ListenerMessage& msg) { (void)msg; }

    struct Listener {
        PulseFieldComponent* outer = nullptr;
    } listener;                               // 0x18
    float radius = 0.0f;                      // 0x20
    float strength = 0.0f;                    // 0x24
    float damping = 0.0f;                     // 0x28
    float onDuration = 0.0f;                  // 0x2C
    float offDuration = 0.0f;                 // 0x30
    float timeOffset = 0.0f;                  // 0x34
    float timer = 0.0f;                       // 0x38 starts at timeOffset
    float period = 0.0f;                      // 0x3C on + off
    // An entity entered the field (or is in it again): new entities are
    // recorded with their position, state 2 and a random 0-5 s phase;
    // known ones go to state 1 (MagNet 0x002B2CF8, SpeedBoost 0x002B5358).
    void AddEntity(entity::Entity* entity);

    // Entities in the field, one entry per array each.
    // Lets every affected entity go: living physical entities (type bits 1
    // and 13) are woken with no velocity, get the body's gravity factor
    // back and are marked (field_270 bit 19); then the lists are emptied.
    void ReleaseAll();
    // Shared steps of both Update implementations.
    // Advances the on/off cycle: the owner's anim script goes to `onState`
    // when a new period starts and to `offState` the frame the field goes
    // off. Returns false while the field is off (everything is released) or
    // when the field never cycles (period 0).
    bool AdvanceCycle(float dt, uint32_t onState, uint32_t offState);
    // Marks every tracked entity unseen, then re-adds (AddEntity) the living
    // entities (type bit 1, not type bit 6) whose bodies overlap the box
    // around the owner (radius sideways and down, radius + 4 up).
    void CollectEntities(float dt);
    // Drops entities that were not seen this frame, are dead or no longer
    // alive; returns, per kept entity, the velocity change that pulls it back
    // to where it entered (10 * displacement minus its current velocity).
    void DropStaleEntities(ape::ApeTArray<ape::Vec3>& corrections);
    // Drops entities that just entered unless a ray 3 m straight down from
    // them hits the owner (they must be standing on the field's body).
    void DropUnsupportedEntities();
    void RemoveEntityAt(uint32_t index);

    ape::ApeTArray<entity::Entity*> affected;   // 0x40
    ape::ApeTArray<ape::Vec3> impulses;         // 0x54 NOTE: position when the entity entered
    ape::ApeTArray<int32_t> states;             // 0x68 0: not seen this frame, 1: seen again, 2: just entered
    ape::ApeTArray<float> phases;               // 0x7C random 0-5 s
};

class MagNetComponent : public PulseFieldComponent {
public:
    explicit MagNetComponent(const MagNetComponentDesc* desc);
    ~MagNetComponent() override;
    void OnListenerMessage(const ListenerMessage& msg) override;
    // Slot 6: while on, holds the entities standing on the net still and
    // makes them sway around the point where they entered.
    void Update(float dt) override;
};

class SpeedBoostComponent : public PulseFieldComponent {
public:
    explicit SpeedBoostComponent(const SpeedBoostComponentDesc* desc);
    ~SpeedBoostComponent() override;
    void OnListenerMessage(const ListenerMessage& msg) override;
    // Slot 6: while on, pushes the entities standing on the pad back
    // towards the point where they entered.
    void Update(float dt) override;
};

} // namespace components
} // namespace sly
