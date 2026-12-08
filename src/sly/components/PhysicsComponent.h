// openTIT - <Physics> component (type 0, vtable 0x00B1BF48 with a Havok
// listener base at +0x18 whose table starts at 0x00B1BF94): the character
// controller of player characters and AI actors.
//
// On the console the component drives an hkpCharacterRigidBody (+0x20)
// with a ground phantom (+0x30): each frame it picks the movement mode
// (ground, air, climbing, crawling, ...), sizes the collision capsule for
// it, keeps the body on its support and reports touched bodies to the
// owner. The Havok part of the construction (capsule shapes per movement
// mode, the character rigid body, the ground phantom), the per-frame step
// (slots 6/7, 0x00269860 / 0x0026C920 with its core 0x0026B670), slot 4
// (0x00261878, places the body) and the contact callbacks (0x0026E6C0,
// 0x0026E2F8) are built on Havok internals and are not ported; the class
// carries the state the rest of the game reads.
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

struct PhysicsComponentDesc;

class PhysicsComponent : public entity::EntityComponent {
public:
    // Takes the collision settings, mass and placement from the <PHYSICS>
    // description and the owner's collision group (a new one when the owner
    // has none yet).
    explicit PhysicsComponent(const PhysicsComponentDesc* desc);
    // Takes the body out of the world and drops the bodies and the phantom.
    ~PhysicsComponent() override;

    // Slots 2/3: the blocks other systems read directly: the motion state
    // (velocity onwards, +0x40) and the ground state (+0x110).
    // @func 0x00762E4C PhysicsComponent::DataBlockA
    void* DataBlockA() override { return &velocity; }
    // @func 0x00762E58 PhysicsComponent::DataBlockB
    void* DataBlockB() override { return &hasGround; }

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
    // Switches the movement mode: crawling and playing dead swap in bodies
    // of their own, returning to the ground or the air brings the standing
    // body back; mode 0 takes the body out of the world, any other puts it
    // in. Resets the vertical speed and the mode's transient flags.
    void SetMovementMode(uint32_t mode);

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
    // Gravity acting on the body: the world's gravity scaled by the global
    // EntityComp.Physics.GravityScalar tuning and the body's own factor.
    ape::Vec3 ScaledGravity() const;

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
    // 0x24: further bodies of the component (released with it).
    // NOTE: their role is not known; the Havok construction fills them.
    physics::Body* extraBodies[3] = {};
    physics::Phantom* groundPhantom = nullptr;   // 0x30
    ape::Vec3 velocity = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x40
    ape::Vec4 field_50 = {0.0f, 0.0f, 0.0f, 1.0f};   // 0x50 NOTE: an orientation (identity quaternion)
    ape::Matrix34 field_60 = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f},
                              {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};   // 0x60 identity
    ape::Vec3 field_A0 = {0.0f, 0.0f, 0.0f, 0.0f};   // 0xA0
    ape::Vec4 field_B0 = {0.0f, 0.0f, 0.0f, 1.0f};   // 0xB0 identity quaternion
    float gravityFactor = 1.0f;            // 0xC0 scales the gravity acting on this body
    float field_C4 = 1.0f;                 // 0xC4
    uint32_t field_C8 = 0;                 // 0xC8
    // 0xCC: this component's copy of the EntityComp.Physics.Input tuning,
    // taken at construction.
    struct Input {
        float groundGravityEffect = 0.0f;  // 0xCC
        float groundFrictionStatic = 0.0f; // 0xD0
        float groundFrictionDyn = 0.0f;    // 0xD4
        float field_D8 = 1.0f;             // 0xD8
        float field_DC = 1.0f;             // 0xDC
        float airFrictionXZ = 0.0f;        // 0xE0
        float airFrictionY = 0.0f;         // 0xE4
        uint32_t flags = 0x08800000u;      // 0xE8 NOTE: meaning of the bits unknown
        float airRayRange = 0.0f;          // 0xEC
        float groundSlopeMax = 0.0f;       // 0xF0 degrees
        float wallSlopeMin = 0.0f;         // 0xF4 degrees
        float impactDamageScalarObj = 0.0f;    // 0xF8
        float impactDamageScalarChar = 0.0f;   // 0xFC
        float impactDamageSpeedMin = 0.0f;     // 0x100
        float impactDamageVelRatioMin = 0.0f;  // 0x104
    } input;
    bool hasGround = false;                // 0x110 bit 31: the ground fields below are valid
    ape::Vec3 groundPoint = {0.0f, 0.0f, 0.0f, 0.0f};    // 0x120
    ape::Vec3 groundNormal = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x130
    float field_148 = 0.5f;                // 0x148
    int32_t field_144 = -1;                // 0x144
    uint32_t flags = 0;                    // 0x1A0 Flags + movement mode; bits 24-25 the desc's collision type
    float verticalSpeed = 0.0f;            // 0x1A4 NOTE: positive while rising
    float mass = 100.0f;                   // 0x1A8
    uint32_t filterInfo = 0;               // 0x1AC collision filter word
    ape::Vec3 colSize = {0.0f, 0.0f, 0.0f, 0.0f};        // 0x1B0 standing capsule size
    ape::Vec3 colOffset = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x1C0
    float standHeight = 0.0f;              // 0x1D0 height of the standing capsule (colSize.y)
    ape::Vec3 position = {0.0f, 0.0f, 0.0f, 0.0f};       // 0x1E0
    ape::Vec4 rotation = {0.0f, 0.0f, 0.0f, 1.0f};       // 0x1F0 quaternion
    ape::Vec3 supportOffset = {0.0f, 0.0f, 0.0f, 0.0f};  // 0x210 in units of the collision height
    ape::Vec3 field_250 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x250 NOTE: a velocity copy
    ape::Vec3 field_260 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x260 NOTE: a velocity copy
    ape::Vec3 gravity = {0.0f, -9.81f, 0.0f, 0.0f};      // 0x290 the physics world's gravity
    ape::Vec3 field_2A0 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x2A0
};

// Reports a keyframed or fixed body the character touched to its owner
// (the owner's virtual slot 96, +0x180). NOTE: implemented by the entity
// classes (not declared in Entity.h); see PhysicsComponent.cpp.
void NotifyOwnerTouchedStaticBody(entity::Entity* owner, physics::Body* body);

} // namespace components
} // namespace sly
