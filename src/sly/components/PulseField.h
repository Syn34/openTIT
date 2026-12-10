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
    ape::ApeTArray<entity::Entity*> affected;   // 0x40
    ape::ApeTArray<ape::Vec3> impulses;         // 0x54 NOTE: position when the entity entered
    ape::ApeTArray<int32_t> states;             // 0x68 2: just entered, 1: seen again. NOTE: names assumed
    ape::ApeTArray<float> phases;               // 0x7C random 0-5 s
};

class MagNetComponent : public PulseFieldComponent {
public:
    explicit MagNetComponent(const MagNetComponentDesc* desc);
    ~MagNetComponent() override;
    void OnListenerMessage(const ListenerMessage& msg) override;
    // TODO(0x002B31F8 MagNetComponent::Update): pulls bodies in range.
};

class SpeedBoostComponent : public PulseFieldComponent {
public:
    explicit SpeedBoostComponent(const SpeedBoostComponentDesc* desc);
    ~SpeedBoostComponent() override;
    void OnListenerMessage(const ListenerMessage& msg) override;
    // TODO(0x002B5848 SpeedBoostComponent::Update): boosts characters in range.
};

} // namespace components
} // namespace sly
