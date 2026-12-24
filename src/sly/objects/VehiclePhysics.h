// openTIT - The physics body abstraction the vehicle entities are written
// against.
//
// On the console every vehicle owns one or more Havok rigid bodies
// (hkpRigidBody) cloned from bodies of the level's physics world, plus Havok
// vehicle/constraint objects for the wheeled kinds. The vehicle code only
// needs a small set of operations on them; those are declared here on an
// opaque `PhysicsBody` so that the gameplay code never touches Havok
// internals. VehiclePhysics.cpp implements them on the PC physics world
// (sly/physics); each declaration names the Havok call or member it
// stands for.
#pragma once

#include <vector>

#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMath.h"

#include <cstdint>

namespace sly {
namespace entity { class Entity; }
namespace objects {

// A rigid body of the physics world (hkpRigidBody on the console).
struct PhysicsBody;
// A raycast vehicle of the vehicle kit (hkpVehicleInstance, 0xD8 bytes, on
// the console): the chassis body plus wheel, suspension, engine and
// transmission components.
struct RaycastVehicle;

// How a body moves (hkpMotion::MotionType values the game tells apart).
enum class BodyMotion : uint8_t {
    Dynamic   = 0,   // any simulated motion type
    Keyframed = 4,
    Fixed     = 5,
};

// -- lookup and lifetime ----------------------------------------------------------
// Body of the level's physics world with that name (0x0034654C on the game
// physics world, game world +0x1281D4); null when there is none.
PhysicsBody* FindWorldBody(const char* name);
// A new body built from the construction info of `source` (hkpRigidBody::
// getCinfo 0x0091D208 + constructor 0x0091E100), named `name` (0x007CE950).
// The new body is not in a world.
PhysicsBody* CloneBody(const PhysicsBody* source, const char* name);
// The game has a physics world (game world +0x1281D4 -> +0x04).
bool GamePhysicsWorldExists();
// Gravity of the game physics world (hkpWorld::m_gravity).
ape::Vec3 WorldGravityVector();
// A fresh collision system group of the game physics world (the group
// filter's counter, physics world +0x74 -> +0x30, incremented first).
uint32_t NewCollisionGroup();
// Construction values of a wheeled vehicle's chassis body.
struct ChassisBodyInfo {
    uint32_t filterInfo = 0;   // filter word of the chassis shape (layer 12 in its group)
    float mass = 750.0f;
    float friction = 0.4f;     // NOTE: the two cinfo floats after the mass (Havok field order assumed)
    float restitution = 0.4f;
    ape::Vec3 centerOfMass{};  // in the body's frame
};
// A new body (not in a world) from the construction info of `source` with
// `info`, named like the source. On the console its shape is a list shape
// of the source's shape (filter word `info.filterInfo`) and an empty,
// disabled box (layer 26), with box inertia (hkpListShape 0x008947A0,
// hkpBoxShape 0x00899720, child filter words 0x00893AF0, 0x008938D8).
PhysicsBody* CreateChassisBody(const PhysicsBody* source, const ChassisBodyInfo& info);
// The body of a hovering vehicle (not in a world), shaped and named like `source`: simulated with
// unit inertia, but without gravity, friction or bounce.
PhysicsBody* CreateHoverBody(const PhysicsBody* source, uint32_t filterInfo, float mass, float angularDamping);
// A new body (not in a world) from the construction info of `source` with
// the filter word `filterInfo`, a dynamic motion and the source's name.
PhysicsBody* CloneBodyFiltered(const PhysicsBody* source, uint32_t filterInfo);
// A new body (not in a world) from the construction info of `source` with a
// sphere of `radius` as its shape (hkpSphereShape 0x0089FE70), named `name`.
PhysicsBody* CloneBodyAsSphere(const PhysicsBody* source, float radius, const char* name);
// Construction values of a free-standing body built from a primitive shape.
struct PrimitiveBodyInfo {
    ape::Matrix34 transform{};          // world frame of the new body
    float mass = 1.0f;
    uint32_t filterInfo = 0;            // collision filter word
    BodyMotion motion = BodyMotion::Dynamic;
    const char* name = nullptr;         // optional (0x007CE950)
};
// A new body (not in a world) with a box of `halfExtents` as its shape
// (hkpBoxShape 0x00899720 + hkpRigidBodyCinfo + hkpRigidBody 0x0091E100).
PhysicsBody* CreateBoxBody(const ape::Vec3& halfExtents, const PrimitiveBodyInfo& info);
// Same with a sphere of `radius` (hkpSphereShape 0x0089FE70), the shape the
// Wheelchair constructor 0x00254CA0 actually builds.
PhysicsBody* CreateSphereBody(float radius, const PrimitiveBodyInfo& info);
// Construction values of the simple wheeled vehicle's character body. On
// the console this is an hkpCharacterRigidBody (cinfo vtable 0x00B13CCC,
// constructor 0x009D32E0, getRigidBody 0x009D19C8) whose shape is a list
// shape (0x008947A0) of a sphere (0x0089FE70) and a box with a 0.05 convex
// radius (0x00899720), each lifted by a convex translate shape
// (0x00898B30).
struct VehicleCharacterBodyInfo {
    float sphereRadius = 0.5f;          // the rounded bottom
    float sphereLift = 0.0f;            // its centre above the body origin
    ape::Vec3 boxHalfExtents{};         // the chassis box
    float boxLift = 0.0f;               // its centre above the body origin
    float convexRadius = 0.05f;
    uint32_t filterInfo = 0;            // (collision group << 16) | layer
    float maxSlope = 0.5236f;           // steepest slope it stands on (radians)
    ape::Matrix34 transform{};          // world frame of the new body
    const char* name = nullptr;
};
// Builds the character body from the construction info of `source` (its
// mass, damping and motion; a fixed or keyframed source makes a body of
// mass 1). Returns the rigid body (not in a world) and stores the
// character controller object in `controller` (released with
// PhysicsRemoveReference). PC: the controller is the body itself with an
// extra reference and the shape is one box enclosing the sphere and box.
PhysicsBody* CreateVehicleCharacterBody(const PhysicsBody* source, const VehicleCharacterBodyInfo& info,
                                        void** controller);
// Box of the body's shape in its own frame (the shape's getAabb, virtual
// slot 5 of the shape at +0x10, with an identity transform and no
// tolerance).
ape::Aabb BodyShapeLocalBounds(const PhysicsBody* body);
// Takes a body out of its world when it is in one (hkpWorld::removeEntity
// 0x0092FFC8) and drops the reference (0x007D4EA8).
void ReleaseBody(PhysicsBody* body);
// Drops a reference to a body without touching its world (0x007D4EA8).
void BodyRemoveReference(PhysicsBody* body);
// Drops a reference to any other physics object (shapes, phantoms).
void PhysicsRemoveReference(void* object);
// Takes a body out of its world (if it is in one) and keeps it.
void RemoveBodyFromWorld(PhysicsBody* body);
// The body is in a physics world (hkpWorldObject::m_world, +0x08).
bool BodyInWorld(const PhysicsBody* body);
// Name of a body (hkpWorldObject::m_name, +0x78).
const char* BodyName(const PhysicsBody* body);
// Motion type (+0xE8).
BodyMotion BodyMotionType(const PhysicsBody* body);
// The body moves under simulation (neither keyframed nor fixed).
inline bool BodyIsDynamic(const PhysicsBody* body)
{
    const BodyMotion m = BodyMotionType(body);
    return m != BodyMotion::Keyframed && m != BodyMotion::Fixed;
}

// -- state -----------------------------------------------------------------------
// World transform of the body (motion state transform, +0xF0).
ape::Matrix34 BodyTransform(const PhysicsBody* body);
// Centre of mass in world space (+0x140).
ape::Vec3 BodyCenterOfMass(const PhysicsBody* body);
// Linear (+0x1B0) and angular (+0x1C0) velocity of the motion.
ape::Vec3 BodyLinearVelocity(const PhysicsBody* body);
ape::Vec3 BodyAngularVelocity(const PhysicsBody* body);
// Gravity of the body's physics world along its up axis (hkpWorld::
// m_gravity, world +0x10; the console takes the vector's length); 0 out of a
// world.
float BodyWorldGravity(const PhysicsBody* body);
// Mass of the body (hkpMotion::getMass 0x00922918: 1 / inverse mass, 0 for
// infinite mass).
float BodyMass(const PhysicsBody* body);

// -- control ---------------------------------------------------------------------
// Each of these wakes the body first (hkpEntity::activate 0x0091A4C8) and
// then calls the motion's virtual: setLinearVelocity (slot 17),
// setAngularVelocity (slot 18), applyPointImpulse (slot 22).
void BodySetLinearVelocity(PhysicsBody* body, const ape::Vec3& velocity);
void BodySetAngularVelocity(PhysicsBody* body, const ape::Vec3& velocity);
void BodyApplyPointImpulse(PhysicsBody* body, const ape::Vec3& impulse, const ape::Vec3& point);
// Moves the body (hkpRigidBody::setTransform 0x0091EAB8).
void BodySetTransform(PhysicsBody* body, const ape::Matrix34& transform);

// Wakes the body (hkpEntity::activate 0x0091A4C8).
void BodyActivate(PhysicsBody* body);

// -- actions ---------------------------------------------------------------------
// The two Havok actions a wheeled vehicle keeps beside its vehicle instance
// (+0x26C / +0x270: hkpUnaryAction subclasses that pull the airborne chassis
// level, with their strength in the float at +0x40). They are opaque here.
// The action is in the game physics world (hkpAction::m_world, +0x08).
bool PhysicsActionInWorld(const void* action);
// hkpWorld::addAction (0x0092E9D8) / removeAction (0x00933120) on the game
// physics world.
void AddPhysicsAction(void* action);
void RemovePhysicsAction(void* action);
// The strength the action pulls with (+0x40).
void PhysicsActionSetStrength(void* action, float strength);
// A levelling action on `body` (hkpReorientAction 0x009CE8A0, 0x50 bytes):
// it turns the body about its local `rotationAxis` so that its local
// `upAxis` points up, with `strength` and `damping`. Not in a world yet.
void* CreateReorientAction(PhysicsBody* body, const ape::Vec3& rotationAxis, const ape::Vec3& upAxis,
                           float strength, float damping);
// Takes an action out of the world and drops it (the vehicle's release).
void ReleasePhysicsAction(void* action);

// -- ownership and listeners -----------------------------------------------------
// Marks the body as belonging to an entity (the "OwnerType" = "Entity" and
// "OwnerPtr" user properties, 0x0093FE00).
void BodySetOwner(PhysicsBody* body, void* owner);
// hkpEntity::addContactListener (0x0091A82C) / removeContactListener
// (0x0091A228) / addEntityListener (0x0091A5F8); the listeners are the
// entity's +0x17C-style / +0x180-style interfaces.
void BodyAddContactListener(PhysicsBody* body, void* listener);
void BodyRemoveContactListener(PhysicsBody* body, void* listener);
void BodyAddEntityListener(PhysicsBody* body, void* listener);
// Puts the body into the game physics world, active (hkpWorld::addEntity
// 0x0092F2A8). NOTE: the console also clears the body's halfword +0xA6 and
// sets bit 0 of byte +0xCE first (Havok fields not identified).
void AddBodyToWorld(PhysicsBody* body);

// Collision group of a body (filter info +0x2C, bits 16-31).
uint32_t BodyCollisionGroup(const PhysicsBody* body);

// -- phantoms --------------------------------------------------------------------
// A sphere phantom (hkpSphereShape 0x0089FE70 inside an
// hkpSimpleShapePhantom 0x0092A718) with the collision filter word
// `filterInfo`, added to the game physics world (0x00931D10).
void* CreateSpherePhantom(float radius, uint32_t filterInfo);
// Takes a phantom out of its world (0x00931F00) and drops it.
void ReleasePhantom(void* phantom);

// -- contacts --------------------------------------------------------------------
// The contact point event handed to a contact listener (hkpContactPointEvent):
// the two bodies in contact (+0x04/+0x08) and the collision layer of a body
// (filter info +0x2C, bits 0-4).
PhysicsBody* ContactBody(const void* event, int index);
uint32_t BodyCollisionLayer(const PhysicsBody* body);
// Normal of the contact point, pointing away from `from` (the event's
// contact point +0x14, normal +0x10; negated when `from` is the event's
// second body). False when the event carries no contact point (+0x1C).
bool ContactNormal(const void* event, const PhysicsBody* from, ape::Vec3& normal);
// Turns the contact off (flag 8 in byte +0x0F of the contact properties).
void ContactDisable(const void* event);
// Scales how strongly the contact pushes `body` (hkpResponseModifier::
// setInvMassScalingForContact 0x00907A18): xyz scale the inverse inertia,
// w the inverse mass.
void ContactScaleResponse(const void* event, PhysicsBody* body, const ape::Vec4& factor);

// -- contact points added / removed ------------------------------------------------
// The contact listener's "point added" event (hkpContactPointAddedEvent):
// the rigid body owning the root collidable of side `index` (0/1; null when
// it is not a rigid body), that collidable's collision layer (filter info
// bits 0-4), the contact point (position, normal from side 0 to side 1),
// the projected velocity along the normal (negative while approaching), the
// word +0x08 of the event (NOTE: meaning unknown; only such points are
// counted) and rejecting the point (status +0x20 = reject).
PhysicsBody* AddedContactBody(const void* event, int index);
uint32_t AddedContactLayer(const void* event, int index);
ape::Vec3 AddedContactPosition(const void* event);
ape::Vec3 AddedContactNormal(const void* event);
float AddedContactProjectedVelocity(const void* event);
void AddedContactReject(const void* event);
// The point has been rejected (status +0x20 = reject).
bool AddedContactRejected(const void* event);
// The "point removed" event: the normal of the point that went away,
// pointing away from `from`; false for a point the event does not name
// (contact id -1) or that the contact manager no longer knows.
bool ContactRemovedNormal(const void* event, const PhysicsBody* from, ape::Vec3& normal);
// The entity a body belongs to ("OwnerType" = "Entity" with "OwnerPtr");
// null for level geometry.
entity::Entity* BodyOwnerEntity(const PhysicsBody* body);
// Freezes a body (hkpRigidBody::setMotionType fixed, 0x0091D470).
void BodySetFixed(PhysicsBody* body);

// -- constraints ---------------------------------------------------------------------
// Takes a constraint out of the world when both its bodies are in one
// (hkpWorld::removeConstraint 0x009334A0) and drops the reference.
void ReleaseConstraint(void* constraint);

// -- raycast vehicles ----------------------------------------------------------------
// The chassis body (hkpUnaryAction::m_entity, +0x18).
PhysicsBody* VehicleChassis(const RaycastVehicle* vehicle);
// Zero steering and throttle, handbrake and reverse released (the analog
// driver input status, vehicle +0x9C).
void VehicleClearDriverInput(RaycastVehicle* vehicle);
// The driver wants to reverse (byte +0xB0 of the vehicle instance,
// m_tryingToReverse); contacts are only dropped while it is clear unless the
// definition says always.
bool VehicleFlagB0(const RaycastVehicle* vehicle);
// Wheels of the vehicle (its data +0x1C, byte +0x20); -1 when the vehicle
// has no data yet.
int VehicleWheelCount(const RaycastVehicle* vehicle);
// Wheel `index` touches something (its wheel info +0x48 + index * 0xE0
// names a contact body at +0x24).
bool VehicleWheelInContact(const RaycastVehicle* vehicle, int index);
// The way wheel `index` pushes into the ground: its suspension's direction in
// the world (wheel info +0x80).
ape::Vec3 VehicleWheelContactNormal(const RaycastVehicle* vehicle, int index);
// How fast wheel `index` slides sideways (its wheel info +0xD8, signed).
float VehicleWheelSkidEnergy(const RaycastVehicle* vehicle, int index);
// World transform of wheel `index` (hkpVehicleInstance virtual slot 12,
// the wheel's rotation and position, converted from an hkTransform).
ape::Matrix34 VehicleWheelTransform(const RaycastVehicle* vehicle, int index);
// Spin velocity of wheel `index` (its wheel info +0xC0, radians per second).
float VehicleWheelSpinVelocity(const RaycastVehicle* vehicle, int index);
// Speed of the vehicle in mph, whichever way it goes (hkpVehicleInstance::
// calcMPH, virtual slot 15).
float VehicleSpeedMph(const RaycastVehicle* vehicle);
// The steering component's current wheel angle in radians (steering +0x1C,
// signed). NOTE: name from use (it is compared with maxSteeringAngle).
float VehicleSteeringAngle(const RaycastVehicle* vehicle);
// Advances the tyre mark strips by `dt` (hkpTyremarksInfo virtual slot 4,
// updateTyremarksInfo).
void VehicleUpdateTyremarks(RaycastVehicle* vehicle, float dt);
// Takes the vehicle out of the world (its virtual slot 11) and drops the
// reference (the port deletes the instance and its components, and the
// chassis leaves the world with the instance's reference).
void ReleaseVehicle(RaycastVehicle* vehicle);

// -- simple bodies of components ------------------------------------------------------
// Construction values of a sphere body built from scratch (default
// hkpRigidBodyCinfo 0x0091FB50 with an identity inertia tensor, a
// hkpSphereShape 0x0089FE70 and a new hkpRigidBody 0x0091E100).
struct SphereBodyInfo {
    float radius = 0.5f;
    float mass = 1.0f;
    float gravityFactor = 1.0f;
    float friction = 0.5f;
    float restitution = 0.4f;
    float maxAngularSpeed = 200.0f;   // radians per second
};
// A new body (not in a world) named `name` (0x007CE950); null without a
// physics layer.
PhysicsBody* CreateSphereBody(const char* name, const SphereBodyInfo& info);
// Replaces the collision filter word of a body (+0x2C).
void BodySetCollisionFilterInfo(PhysicsBody* body, uint32_t filterInfo);
// Wakes the body and applies a torque for `dt` seconds (motion slot 26,
// hkpMotion::applyTorque).
void BodyApplyTorque(PhysicsBody* body, float dt, const ape::Vec3& torque);
// Angular damping of the motion (hkHalf +0x196).
void BodySetAngularDamping(PhysicsBody* body, float damping);
// Speed limit of the motion (hkHalf +0x19A, 0x007EE08C).
void BodySetMaxLinearSpeed(PhysicsBody* body, float speed);
// The speed limit set with BodySetMaxLinearSpeed (decoded from +0x19A).
float BodyMaxLinearSpeed(const PhysicsBody* body);
// Drops the references a body hands out by index (0x0091A2CC count,
// 0x0091A7D8 element, each released with 0x007D4EA8): the constraints of
// the entity.
void BodyReleaseAttached(PhysicsBody* body);
// The surface material user property of a body (0x2CC3F147); 0 without one.
uint8_t BodySurfaceMaterial(const PhysicsBody* body);

// -- ground support (hkpCharacterRigidBody) ------------------------------------
// The simple wheeled vehicle drives its body as a character rigid body: each
// step it asks which contacts support the body and blends them into one
// ground surface.
enum class SupportState : int32_t {
    Unsupported = 0,   // nothing below the body
    Sliding = 1,       // on a slope too steep to stand on
    Supported = 2,
};
// One supporting contact (hkpCharacterRigidBody::SupportInfo, 0x40 bytes).
struct SupportPoint {
    ape::Vec3 position{};   // contact point
    ape::Vec3 normal{};     // separating normal, pointing away from the ground
    float distance = 0.0f;  // separation along the normal
};
// The blended ground (hkpSurfaceInfo).
struct GroundInfo {
    SupportState state = SupportState::Unsupported;
    ape::Vec3 normal{0.0f, 1.0f, 0.0f, 0.0f};
    float distanceExcess = 0.0f;   // how far the body floats above the surface
};
// The contacts supporting the body over a step of `dt` seconds and how they
// support it (getSupportInfo, vtable slot 5). `points` is replaced.
SupportState BodySupportPoints(PhysicsBody* body, float dt, std::vector<SupportPoint>& points);
// The ground blended from `points` (getGround, slot 6, using the velocities
// of dynamic supporting bodies).
GroundInfo BodyGround(PhysicsBody* body, const std::vector<SupportPoint>& points, SupportState state);

} // namespace objects
} // namespace sly
