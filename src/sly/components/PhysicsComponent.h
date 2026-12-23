// openTIT - <Physics> component (type 0, vtable 0x00B1BF48 with a Havok
// listener base at +0x18 whose table starts at 0x00B1BF94): the character
// controller of player characters and AI actors.
//
// On the console the component drives an hkpCharacterRigidBody (+0x20)
// with a ground phantom (+0x30): each frame it picks the movement mode
// (ground, air, climbing, crawling, ...), sizes the collision capsule for
// it, keeps the body on its support and reports touched bodies to the
// owner. On the PC the bodies are keyframed capsules created in the
// constructor and moved by physics::CharacterBody (move and slide with
// step and slope handling); the slot 7 step (PostUpdate) takes the moved
// body back and works out the ground state and the ground/air mode.
#pragma once

#include "sly/entity/Entity.h"

#include "sly/physics/CharacterBody.h"

#include "ape/math/ApeMath.h"

#include <cstdint>

namespace sly::physics { class Body; class Phantom; struct ContactPointEvent; }
namespace hk { class CharacterRigidBody; }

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

    // Slot 4: back to standing on the ground (the falling mode without a
    // body, which takes the standing body): the frame and its copies follow
    // the position and rotation, the velocities and the ground state are
    // cleared, and the body (stopped) and the ground phantom move to the
    // frame.
    void ResetState() override;

    // Slot 6: the per-frame drive of the character body. Works out the
    // velocity for the movement mode (ground: the ground's gravity share,
    // static/dynamic friction against the last ground velocity and a pull
    // down onto the ground; air: gravity and air drag; climbing: straight to
    // the climb frame), adds pending impulses and turns the body towards
    // the target orientation (+0x50). With input flag bit 25 the velocity
    // is used as is.
    void Update(float dt) override;

    // Slot 7: after the world step. Takes the body's new position and
    // rotation back (feet one standing height below the body centre) and
    // its velocity (divided by the time scale), then, outside the climbing
    // modes, looks for support under the character and, without it, for
    // ground further below; standing characters that lost their ground
    // start falling and falling ones that land stand. With input flag
    // bit 25 only the position and velocity are taken.
    void PostUpdate(float dt) override;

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

    // Steering/launch vector (+0x2A0): `replace` sets it and raises the
    // pending flag (bit 23), otherwise `delta` is added to the current one.
    // @func 0x0074B5F8 PhysicsComponent::SetSteering
    void SetSteering(const ape::Vec3& delta, bool replace)
    {
        if (replace) {
            field_2A0.x = delta.x; field_2A0.y = delta.y; field_2A0.z = delta.z;
            flags |= 0x00800000u;
        } else {
            field_2A0.x += delta.x; field_2A0.y += delta.y; field_2A0.z += delta.z;
        }
    }

    // Size and offset of the collision capsule for the current movement
    // mode.
    ape::Vec3 CollisionSize() const;
    ape::Vec3 CollisionOffset() const;
    // World position of the body: the position raised by the support
    // offset (scaled by the collision height) once the body exists.
    ape::Vec3 BodyCenter() const;
    // The velocity copy at +0x250 (x, y, z).
    // @func 0x0074C5E4 PhysicsComponent::LastVelocity
    ape::Vec3 LastVelocity() const { return {field_250.x, field_250.y, field_250.z, 0.0f}; }
    // The velocity copy at +0x260 (x, y, z).
    // @func 0x0074BBD0 PhysicsComponent::FrameVelocity
    ape::Vec3 FrameVelocity() const { return {field_260.x, field_260.y, field_260.z, 0.0f}; }
    // Normal of the ground under the character (world up without ground).
    ape::Vec3 GroundNormal() const;
    // Normal of the ground around the character from four short rays cast
    // down (along the frame's -Y, NormalRayRange long, starting half that
    // above the feet) at `radius` around it, every quarter turn. Hits on
    // slopes steeper than GroundSlopeMax are ignored. Three hits give the
    // plane through their points, four the plane of the two diagonals, two
    // the average of their normals; with fewer (or with the probe disabled
    // by NormalRayEnable) `outNormal` keeps GroundNormal(). Returns the
    // mask of rays that hit (bit i for the ray at i quarter turns).
    uint32_t ProbeGroundNormal(ape::Vec3& outNormal, float radius) const;
    // Height above the ground: 0 in the ground modes, +FLT_MAX while
    // rising without ground below, -1 while falling without one.
    float HeightAboveGround() const;
    // Takes a new frame for the character: position, normalized rotation
    // and the frame axes; the orientation copy (+0x50) follows unless input
    // flag bit 24 is set. With `placeBody` the body moves to the frame
    // raised by the standing height and the ground phantom's box is
    // re-centred on the position.
    void SetFrame(const ape::Matrix34& frame, bool placeBody);
    // SetFrame with the body placed.
    void PlaceAt(const ape::Matrix34& frame);
    // The character's frame built from its rotation and position.
    ape::Matrix34 CurrentFrame() const;
    // Stops the character: clears the velocity and its two copies.
    void StopMotion();
    // Replaces the velocity (both copies) and drives the body at it over
    // `dt` once it is in the world (hkpCharacterRigidBody::setLinearVelocity).
    void SetVelocity(const ape::Vec3& newVelocity, float dt);
    // Hits every entity taking impacts (type bit 1) whose body the
    // character body touches with a category 1 impact of `damage` at the
    // contact (normal towards the character, the character's velocity as
    // second direction). True when at least one of them died of it.
    // `dt` is the step the console's contact collector runs with; the PC
    // query needs none.
    bool HitTouchingEntities(float dt, float damage);
    // Gravity acting on the body: the world's gravity scaled by the global
    // EntityComp.Physics.GravityScalar tuning and the body's own factor.
    ape::Vec3 ScaledGravity() const;

    // Slot 16 (and the listener base's slot 26): a contact point between
    // the character body and another body. Character-to-character contacts
    // are disabled unless the tuning allows them, and so is any contact
    // with an entity body (one with a listener) while playing dead. Entities
    // taking impacts exchange category 0 collision hits with the owner,
    // the owner's share of the impact speed weighted by the other's mass;
    // a fast enough hit from a moving body hurts the owner. Fatal hits
    // disable the contact. The owner's listener hears every contact, and
    // keyframed or fixed bodies are reported to the owner with the normal.
    virtual void OnContactPoint(physics::ContactPointEvent& event);
    // Slot 17 (and the listener base's slot 27): the body touched another
    // rigid body; keyframed and fixed bodies are reported to the owner.
    virtual void OnBodyContact(const physics::ContactPointEvent& event);
    // Slot 18 (and the listener base's slot 28): nothing.
    virtual void Slot18();

    enum Flags : uint32_t {
        kFlag_BodyEnabled = 0x80000000u,
        kFlag_ModeMask    = 0x70000000u,
        kFlag_Sliding     = 0x04000000u,   // dynamic friction and full gravity in Update
    };

    void* listenerBase = nullptr;          // 0x18 Havok listener vtable (not modelled)
    void* physicsWorldOwner = nullptr;     // 0x1C NOTE: object whose +0x04 is the Havok world
    physics::Body* body = nullptr;         // 0x20 the character rigid body's body
    // 0x24: the standing, crawling and playing-dead character rigid bodies
    // (hkpCharacterRigidBody); `body` is the rigid body of the current one.
    // PC: their rigid bodies are kept here, the characters below.
    physics::Body* extraBodies[3] = {};
    hk::CharacterRigidBody* characters[3] = {};
    physics::Phantom* groundPhantom = nullptr;   // 0x30
    ape::Vec3 velocity = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x40
    ape::Vec4 field_50 = {0.0f, 0.0f, 0.0f, 1.0f};   // 0x50 NOTE: an orientation (identity quaternion)
    ape::Matrix34 field_60 = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f},
                              {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f}};   // 0x60 identity
    ape::Vec3 field_A0 = {0.0f, 0.0f, 0.0f, 0.0f};   // 0xA0
    ape::Vec4 field_B0 = {0.0f, 0.0f, 0.0f, 1.0f};   // 0xB0 identity quaternion
    float gravityFactor = 1.0f;            // 0xC0 scales the gravity acting on this body
    float timeScale = 1.0f;                // 0xC4 the owner's time scale at the last Update
    float lastStep = 0.0f;                 // 0xC8 length of the last Update step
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
    // 0x110 bit 30: the support query found support (supported or sliding).
    bool supportContact = false;
    // 0x110 bit 28 (0x10000000): CheckSupport found a ledge to grab at the
    // ground contacts: field_160 the point, ledgeAlong the edge direction,
    // field_180 pointing away from the ledge's face, ledgeBody its body.
    bool atLedge = false;
    // 0x110 bit 27 (0x08000000): the character hangs over that ledge (nothing
    // to stand on right below) and should catch it; what the edge grab asks.
    bool catchLedge = false;
    // 0x110 bit 29: sliding (supported on a surface steeper than
    // GroundSlopeMax, or with zero ground friction); the air state cancels
    // the combat's attack while it is set.
    bool groundBit29 = false;
    ape::Vec3 groundPoint = {0.0f, 0.0f, 0.0f, 0.0f};    // 0x120
    ape::Vec3 groundNormal = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x130
    physics::Body* groundBody = nullptr;   // 0x140 the body the character stands on
    ape::Vec3 field_150 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x150
    ape::Vec3 field_160 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x160 the ledge point (edge grab)
    ape::Vec3 ledgeAlong = {0.0f, 0.0f, 0.0f, 0.0f};     // 0x170 direction along the ledge (edge grab)
    ape::Vec3 field_180 = {1.0f, 0.0f, 0.0f, 0.0f};      // 0x180 NOTE: a direction (x axis after a reset)
    void* ledgeBody = nullptr;             // 0x190 rigid body the ledge belongs to (edge grab)
    float heightAboveGround = 0.0f;        // 0x194 gap between the feet and the ground found below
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
    // 0x200..0x24C: the frame last taken by SetFrame (axes, translation,
    // rotation). The Y axis doubles as the support direction: the body
    // centre is the position plus it times the collision height.
    ape::Vec3 frameXAxis = {1.0f, 0.0f, 0.0f, 0.0f};     // 0x200
    ape::Vec3 supportOffset = {0.0f, 0.0f, 0.0f, 0.0f};  // 0x210 frame Y axis
    ape::Vec3 frameZAxis = {0.0f, 0.0f, 1.0f, 0.0f};     // 0x220
    ape::Vec3 frameTranslation = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x230
    ape::Vec4 frameRotation = {0.0f, 0.0f, 0.0f, 1.0f};  // 0x240
    ape::Vec3 field_250 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x250 NOTE: a velocity copy
    ape::Vec3 field_260 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x260 NOTE: a velocity copy
    // 0x198 surface kind of the ground stood on (the ground state reads 15 as
    // a special surface).
    uint32_t groundMaterial = 0;
    ape::Vec3 field_270 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x270 NOTE: a velocity copy
    float speed = 0.0f;                    // 0x280 length of field_250
    ape::Vec3 gravity = {0.0f, -9.81f, 0.0f, 0.0f};      // 0x290 the physics world's gravity
    ape::Vec3 field_2A0 = {0.0f, 0.0f, 0.0f, 0.0f};      // 0x2A0
    ape::Vec3 requestedVelocity = {0.0f, 0.0f, 0.0f, 0.0f};   // 0x2B0 last velocity set through SetVelocity
    ape::Vec3 angularVelocity = {0.0f, 0.0f, 0.0f, 0.0f};     // 0x2C0 turn towards the target orientation
    // 0x14C: the most the ground pull may lower the velocity in one step
    // (times 1/dt). NOTE: set by the Havok construction; value assumed.
    float groundStickDistance = 0.05f;

    // PC: the character body model moving `body` (replaces the console's
    // hkpCharacterRigidBody solver), and the PC-only creation of the
    // component's capsule bodies.
    physics::CharacterBody character;

private:
    // PC: builds the standing, crawling and playing-dead capsules
    // (extraBodies[0..2]) the console creates through Havok.
    void CreateBodies();
    // PC: drives `body` at `bodyVelocity` through the character model and
    // takes the support it finds as the ground state.
    void MoveCharacter(const ape::Vec3& bodyVelocity, float dt);
    // Support right under the character (the contact points of the body
    // with walkable surfaces): fills the ground state. True when supported.
    bool CheckSupport(float dt);
    // Input back to its defaults after a step; every request lasts one frame.
    void ResetFrameInput();
    // Feet beyond an edge: starts sliding and applies the corner push.
    void SlideOffEdge();
    // Ground below the character within the air ray range (only while in
    // the air; other modes answer true): fills the ground state with the
    // closest walkable hit and the height above it. True with ground found.
    bool ProbeGround(float dt);

    // PC: the outcome of the last MoveCharacter (support at the target).
    physics::CharacterMoveResult lastMove;
};

// Reports a keyframed or fixed body the character touched to its owner
// (the owner's virtual slot 96, +0x180). NOTE: implemented by the entity
// classes (not declared in Entity.h); see PhysicsComponent.cpp.
void NotifyOwnerTouchedStaticBody(entity::Entity* owner, physics::Body* body);
// The owner's virtual slot 95 (+0x17C): a contact point with a keyframed
// or fixed body, with the contact normal (towards the other body).
// NOTE: implemented by the entity classes; see PhysicsComponent.cpp.
void NotifyOwnerContactWithStaticBody(entity::Entity* owner, physics::Body* body, const ape::Vec3& normal);
// The owner's listener (+0xF4) virtual slot 52 (+0xD0): hears every
// contact point of the character body. NOTE: entity side; see .cpp.
void NotifyListenerOfContact(entity::EntityListener* listener, physics::ContactPointEvent& event);
// Halfword +0x1B0 bits 8-9 of entities of type bit 5: non-zero shields the
// entity from collision hits. NOTE: owning class not identified; see .cpp.
bool EntityShieldedFromCollisions(const entity::Entity* target);

} // namespace components
} // namespace sly
