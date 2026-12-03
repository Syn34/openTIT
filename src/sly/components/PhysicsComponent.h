// openTIT - <Physics> component (type 0, vtable 0x00B1BF48 with a Havok
// listener base at +0x18 whose table starts at 0x00B1BF94): the character
// controller of player characters and AI actors.
//
// On the console the component drives an hkpCharacterRigidBody (+0x20)
// with a ground phantom (+0x30): each frame it picks the movement mode
// (ground, air, climbing, crawling, ...), sizes the collision capsule for
// it, keeps the body on its support and reports touched bodies to the
// owner. The construction, the per-frame step (slots 6/7, 0x00269860 /
// 0x0026C920 with its core 0x0026B670) and the contact callbacks
// (0x0026E6C0, 0x0026E2F8) are built on Havok internals and are not ported;
// the class carries the state the rest of the game reads.
#pragma once

#include "sly/entity/Entity.h"

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace sly::physics { class Body; class Phantom; struct ContactPointEvent; }

namespace sly {
namespace components {

// Movement modes of the physics component (flags bits 28-30).
// NOTE: names from the users (shooting stances, collision sizes).
enum PhysicsMovementMode : uint32_t {
    kPhysMode_None      = 0,
    kPhysMode_Ground    = 1,
    kPhysMode_Air       = 2,
    kPhysMode_Climb     = 3,
    kPhysMode_Crawl     = 4,   // Entity.Character.Move.Ground.Crawl.Col*
    kPhysMode_PlayDead  = 5,   // Entity.Character.Move.Ground.PlayDead.ColSize
    kPhysMode_WallClimb = 6,   // collision from the <WallClimb> component (type 0x2C)
    kPhysMode_7         = 7,
};

class PhysicsComponent : public entity::EntityComponent {
public:
    explicit PhysicsComponent(const entity::ComponentDesc* desc) : EntityComponent(desc) {}

    // Slot 11: switching the component off resets it but keeps its
    // movement mode.
    void SetOption(bool value) override;

    // The body takes part in the simulation (flags bit 31).
    // @func 0x002697F8 PhysicsComponent::IsBodyEnabled
    bool IsBodyEnabled() const { return (flags & kFlag_BodyEnabled) != 0; }
    // Puts the body (and the ground phantom) into the physics world or
    // takes them out; the flag follows even without a body.
    void SetBodyEnabled(bool enabled);

    PhysicsMovementMode MovementMode() const { return PhysicsMovementMode((flags >> 28) & 7u); }

    // Size and offset of the collision capsule for the current movement
    // mode.
    ape::Vec3 CollisionSize() const;
    ape::Vec3 CollisionOffset() const;
    // World position of the body: the position raised by the support
    // offset (scaled by the collision height) once the body exists.
    ape::Vec3 BodyCenter() const;
    // Normal of the ground under the character (world up without ground).
    ape::Vec3 GroundNormal() const;
    // Height above the ground: 0 in the ground modes, +FLT_MAX while
    // rising without ground below, -1 while falling without one.
    float HeightAboveGround() const;
    // Stops the character: clears the velocity and its two copies.
    void StopMotion();

    // Slot 17 (and the listener base's slot 27): the body touched another
    // rigid body; keyframed and fixed bodies are reported to the owner.
    virtual void OnBodyContact(const physics::ContactPointEvent& event);
    // Slot 18 (and the listener base's slot 28): nothing.
    virtual void Slot18();

    enum Flags : uint32_t {
        kFlag_BodyEnabled = 0x80000000u,
        kFlag_ModeMask    = 0x70000000u,
    };

    void* listenerBase = nullptr;          // 0x18 Havok listener vtable (not modelled)
    void* physicsWorldOwner = nullptr;     // 0x1C NOTE: object whose +0x04 is the Havok world
    physics::Body* body = nullptr;         // 0x20 the character rigid body's body
    physics::Phantom* groundPhantom = nullptr;   // 0x30
    ape::Vec3 velocity = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x40
    bool hasGround = false;                // 0x110 bit 31: the ground fields below are valid
    ape::Vec3 groundPoint = {0.0f, 0.0f, 0.0f, 0.0f};    // 0x120
    ape::Vec3 groundNormal = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x130
    uint32_t flags = 0;                    // 0x1A0 Flags + movement mode
    float verticalSpeed = 0.0f;            // 0x1A4 NOTE: positive while rising
    uint32_t filterInfo = 0;               // 0x1AC collision filter word
    ape::Vec3 colSize = {0.0f, 0.0f, 0.0f, 0.0f};        // 0x1B0 standing capsule size
    ape::Vec3 colOffset = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x1C0
    ape::Vec3 position = {0.0f, 0.0f, 0.0f, 0.0f};       // 0x1E0
    ape::Vec4 rotation = {0.0f, 0.0f, 0.0f, 1.0f};       // 0x1F0 quaternion
    ape::Vec3 supportOffset = {0.0f, 0.0f, 0.0f, 0.0f};  // 0x210 in units of the collision height
    ape::Vec3 field_250 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x250 NOTE: a velocity copy
    ape::Vec3 field_260 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x260 NOTE: a velocity copy
};

// Reports a keyframed or fixed body the character touched to its owner
// (the owner's virtual slot 96, +0x180). NOTE: implemented by the entity
// classes (not declared in Entity.h); see PhysicsComponent.cpp.
void NotifyOwnerTouchedStaticBody(entity::Entity* owner, physics::Body* body);

} // namespace components
} // namespace sly
