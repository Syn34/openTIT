// openTIT - <Buoyancy> component (type 0x20, vtable 0x00B1CAB0, 0x160 bytes;
// constructor 0x00256B60, members 0x002AD030-0x002AF0D0): makes the owner's
// rigid body float on water. The owner's body is made keyframed and the
// component drives it around a rest pose (bobbing, tilting, sinking under
// the entities standing on it). A contact listener interface (+0x18,
// vtable 0x00B1CB10) counts the entity bodies touching the owner.
#pragma once

#include "sly/components/ComponentDescs.h"
#include "sly/entity/Entity.h"
#include "sly/entity/EntityInterfaces.h"

#include "ape/math/ApeMath.h"
#include "ape/memory/ApeTArray.h"

namespace ape { class ApeAnimScript; }

namespace sly {
namespace components {

class BuoyancyComponent : public entity::EntityComponent, public entity::EntityInterface17C {
public:
    explicit BuoyancyComponent(const BuoyancyComponentDesc* desc);
    ~BuoyancyComponent() override;

    // Slot 4: forgets the touching bodies and puts the body back at the
    // rest pose, no longer listening to its contacts.
    void ResetState() override;
    // Slot 5: takes over the owner's body (keyframed, listened to), records
    // the rest pose and picks random phases for the motion.
    void OnOwnerSpawned(entity::Entity* owner) override;
    // TODO(0x002AD528 BuoyancyComponent::Update): the floating motion
    // (vector code, body key framing).
    void Update(float dt) override;

    // Slots 16-21: the contact callbacks (forwarded from the interface).
    // NOTE: only slot 17 (a contact went away) and slot 19 (a contact
    // appeared) do anything.
    // @func 0x002AEC90 BuoyancyComponent::ContactSlot16
    // @func 0x002AEC94 BuoyancyComponent::ContactSlot16 (interface slot 5)
    virtual void ContactSlot16() {}
    virtual void OnContactRemoved(const void* event);
    // @func 0x002AEE50 BuoyancyComponent::ContactSlot18
    // @func 0x002AEE54 BuoyancyComponent::ContactSlot18 (interface slot 7)
    virtual void ContactSlot18() {}
    virtual void OnContactAdded(const void* event);
    // @func 0x002AF0C4 BuoyancyComponent::ContactSlot20
    // @func 0x002AF0C8 BuoyancyComponent::ContactSlot20 (interface slot 1)
    virtual void ContactSlot20() {}
    // @func 0x002AF0CC BuoyancyComponent::ContactSlot21
    // @func 0x002AF0D0 BuoyancyComponent::ContactSlot21 (interface slot 2)
    virtual void ContactSlot21() {}

    // Interface (+0x18) slots.
    void OnStep(const void* event) override { OnContactAdded(event); }
    void Interface17CSlot1() override { ContactSlot20(); }
    void Interface17CSlot2() override { ContactSlot21(); }
    void Interface17CSlot5(const void*) override { ContactSlot16(); }
    void Interface17CSlot6(const void* event) override { OnContactRemoved(event); }
    void Interface17CSlot7() override { ContactSlot18(); }

    static constexpr uint32_t kMaxContacts = 16;

    float maxDepth = 0.0f;              // 0x1C
    float floatSpeed = 0.0f;            // 0x20
    float sinkSpeed = 0.0f;             // 0x24
    float periodA = 0.0f;               // 0x28 description value20
    float periodC = 0.0f;               // 0x2C description value24
    float periodB = 0.0f;               // 0x30 description value28
    float field_34 = 0.0f;              // 0x34
    float phaseA = 0.0f;                // 0x38 random, scaled by 1 / periodA
    float phaseB = 0.0f;                // 0x3C random, scaled by 1 / periodB
    float phaseC = 0.0f;                // 0x40 random, scaled by 1 / periodC
    float angle44 = 0.0f;               // 0x44 description value3C, radians
    float value48 = 0.0f;               // 0x48 description value40
    float angle4C = 0.0f;               // 0x4C description value44, radians
    float tiltSpeed = 0.0f;             // 0x50
    float value54 = 0.0f;               // 0x54 description value4C
    ape::Vec3 maxRotation{};            // 0x58 radians
    ape::Vec3 restPosition{};           // 0x70
    ape::Vec4 restRotation{0.0f, 0.0f, 0.0f, 1.0f};   // 0x80 quaternion
    ape::Vec3 field_90{};               // 0x90
    ape::Vec3 field_A0{};               // 0xA0
    ape::Vec3 field_B0{};               // 0xB0
    ape::Vec3 field_C0{};               // 0xC0
    float field_D0 = 0.1f;              // 0xD0
    float field_D4 = 2.0f;              // 0xD4
    ape::Vec3 field_E0{};               // 0xE0
    ape::ApeTArray<void*> contacts{kMaxContacts};      // 0xF0 entity bodies touching the owner
    ape::ApeTArray<void*> previousContacts;            // 0x104
    ape::ApeTArray<int32_t> contactCounts{kMaxContacts};   // 0x118 contact points per body
    bool restPoseFromNode = false;      // 0x12C the rest pose came from the render node
    float field_130 = 15.0f;            // 0x130
    float field_134 = 15.0f;            // 0x134
    bool listening = false;             // 0x138 the listener is on the body
    bool field_140 = false;             // 0x140 bit 7
    ape::ApeAnimScript* contactScript = nullptr;   // 0x144
    float contactInterval = 0.0f;       // 0x148
    float field_14C = 0.0f;             // 0x14C
    bool contactsChanged = false;       // 0x150 bit 7: a new body started touching

private:
    void* OwnerBody() const;
};

} // namespace components
} // namespace sly
