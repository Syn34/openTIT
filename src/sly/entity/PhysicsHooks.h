// openTIT - Havok rigid body operations used by the physical entities of
// 0x000F0000-0x00200000 (props, projectiles, alter egos). They run on
// the PC physics world (sly/physics/PhysicsWorld.h); each hook names the
// Havok call or member it stands for.
#pragma once

#include "ape/core/ApeString.h"
#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMath.h"

#include <cstdint>
#include <functional>

namespace sly {
namespace physics {
class Body;
}
namespace entity {

// The port's body behind a rigid body handle (null for none or a phantom).
physics::Body* RigidBodyAsBody(void* body);

struct ActorPartDesc;
// A fresh collision group of the level physics world: the group filter's
// counter (game world +0x1281D4, world +0x04, filter +0x74, counter +0x30)
// is advanced and returned.
uint32_t PhysicsWorldNewCollisionGroup();
// Template body of a laser field definition (inline in 0x000C0B80): a box
// shape of `halfExtents` (hkpBoxShape 0x00899720), wrapped in a transform
// shape (0x30 bytes) when `rotation` or `offset` is not zero, in a body on
// collision layer 9 (0x0091E100). Null without a physics world.
void* LaserFieldCreateBody(const ape::Vec3& halfExtents, const ape::Vec3& rotation, const ape::Vec3& offset);
// The level physics world exists (game world +0x1281D4).
bool PhysicsWorldExists();
// Physical entity bodies (inline in 0x000E9DD8): a new rigid body from the
// construction info of `templateBody` (hkpRigidBodyCinfo 0x0091FB50 /
// 0x0091D208; fixed and keyframed templates are made dynamic with mass 1),
// allocated from the Havok heap (0x220 bytes, hkpRigidBody 0x0091E100) and
// carrying `name` (0x007CE950).
void* PhysicalEntityCreateBody(void* templateBody, const char* name);
// The trigger body: the template's construction info with a sphere shape of
// `radius` (0x0089FE70) on collision layer 7, named `name`.
void* PhysicalEntityCreateTriggerBody(void* templateBody, float radius, const char* name);
// hkpRigidBody::setAngularVelocity (motion slot 0x48 after activation 0x0091A4C8).
void RigidBodySetAngularVelocity(void* body, const ape::Vec3& velocity);
// hkpRigidBody::getAngularVelocity (zero without a body).
ape::Vec3 RigidBodyAngularVelocity(void* body);
// The hkUFloat8 at +0x19A of a rigid body (0x007EE08C): its maximum linear
// velocity (+0x19B is the maximum angular velocity); physical definitions
// with a non-negative field_E0 set it.
void RigidBodySetHalf19A(void* body, float value);
// A new body with the construction info of `templateBody` (hkpRigidBody::
// getCinfo 0x0091D208, hkpRigidBody 0x0091E100 on the Havok heap) named
// `name` (0x007CE950); not in a world.
void* RigidBodyClone(void* templateBody, const char* name);
// The template body of a rigid prop definition (inline in 0x001664C8): the
// named body of the level's physics data (0x0034654C), taken out of the
// world; a non-negative mass is applied to dynamic bodies (0 makes them
// fixed, 0x0091D470 / 0x0091D618), non-negative friction (+0x8C) and
// restitution (+0x90) replace the body's; collision layer 2 for fixed, 3
// for keyframed, 4 for other bodies; speed limits 100 (linear) and 5
// (angular).
void* RigidPropDefCreateBody(const char* bodyName, float mass, float friction, float restitution);
// The template body of an alter ego definition (inline in 0x00175DB0): a
// clone of the named body of the level's physics data carrying its name and
// its property 0x2CC3F147; a positive mass is applied to dynamic bodies,
// otherwise they are made fixed (collidable quality byte +0x2A cleared);
// collision filter word 9. Null when the level has no such body.
void* AlterEgoDefCreateBody(const char* bodyName, float mass);
// The template body of a push block definition (inline in 0x001B37E8): a
// clone of the named body of the level's physics data, keyframed, quality
// type 9, linear and angular speed limits 255, collision filter word 0x1C.
// Null when the level has no such body.
void* PushBlockDefCreateBody(const char* bodyName);
// The values TargetableDefCCreateBody builds the template body from.
struct TargetableBodySettings {
    const char* bodyName = "";
    ape::Vec3 offset{};            // the definition's +0xC0
    float mass = -1.0f;            // negative or 0: fixed
    float friction = -1.0f;        // negative values keep the template's
    float restitution = -1.0f;
    float linearDamping = -1.0f;
    float angularDamping = -1.0f;
    float field_B8 = 1.0f;         // NOTE: written into the construction info (+0x11C), meaning unknown
    uint32_t navType = 0;          // 0x29846DDA / 0x4438A28F mark the body a static nav obstacle
    uint32_t hitFlags = 0;         // the definition's +0x12C (bit 31: layer 5; bits 24-29: contact callbacks)
};
// The template body of a TargetableDefC (inline in 0x001F85F0): a copy of
// the named body of the level's physics data built from its construction
// info (material and damping replaced where not negative, unit inertia),
// carrying its name and ten of its properties; without a name a box shape
// around the offset is built instead (none for a zero offset). A positive
// mass makes dynamic bodies dynamic with that mass (quality 4), anything
// else fixed (quality 0). Collision layer: the template's property
// 0x81D42737, else 5 with hit flag 31, 2 fixed, 3 keyframed, 4 otherwise.
void* TargetableDefCCreateBody(const TargetableBodySettings& settings);
// The template body of a prop object definition (inline in 0x000C6648):
// the named level body built from its construction info (with its own layer
// property its motion stays; fixed or keyframed in the level, or mass 0 or
// less: fixed on layer 2; else dynamic on layer 4; friction replaced when not negative; `contactCallback`
// asks for contact point callbacks), carrying its name and ten of its
// properties; without a name a shape of kind `shapeKind` ("Box" 0x000101AB
// from the half extents `offset`, 0x4BBADE0D a capsule) placed by a
// translate shape, none for a zero offset. Static nav modes mark it as a
// nav obstacle.
void* PropObjectDefCreateBody(const char* bodyName, uint32_t shapeKind, const ape::Vec3& offset, float mass,
                              float friction, float gravityFactor, float maxAngularSpeed, bool contactCallback,
                              uint32_t navMode);
// The template body of the minigame target definitions (inline in
// 0x0017C918): a clone of the named body of the level's physics data
// (template slot 8); mass, friction, restitution and the collision layer as
// in RigidPropDefCreateBody, without the speed limits. Null when the level
// has no such body.
void* TargetableDefCreateBody(const char* bodyName, float mass, float friction, float restitution);
// Template body of the Bentley alter ego definition (inline in its
// constructor 0x0016A448): a copy of the level body `bodyName` (with the
// low bit of its name pointer cleared), mass 100, box-inertia dynamic motion
// (Havok motion type 3), quality type 8, filter info 8; friction and
// restitution replace the template's when not negative. Null when the level
// has no such body.
void* BentleyDefCreateBody(const char* bodyName, float friction, float restitution);
// The template body of a Bentley remote definition (inline in 0x00203380):
// a dynamic sphere of `radius` (hkpSphereShape 0x0089FE70) with sphere
// inertia for `mass`, filter word 6 and quality type 6.
void* BentleyRemoteDefCreateBody(float radius, float mass, float restitution, float friction, float gravityFactor,
                                 float linearDamping, float angularDamping);
// The Bentley ship's own body (inline in CompoundEntity::PostUpdate
// 0x00170E90, hkpRigidBody 0x0091E100 from a filled hkpRigidBodyCinfo): a
// unit sphere (hkpSphereShape 0x0089FE70) of mass 1 with sphere inertia
// (0x00A03958), no damping, no gravity, restitution 0, quality type 5,
// filter word `filterInfo`, named `name`.
// NOTE: the cinfo fields (+0x9C gravity factor, +0xA8 restitution) are
// mapped from the Havok 2011 layout as best understood.
void* CompoundShipCreateBody(uint32_t filterInfo, const char* name);
// Body of the System Cracker figure (TargetableA state 1, 0x00188388): an
// upright capsule of radius 1.5 from 0.5 to 4 units above the origin
// (hkpCapsuleShape 0x00899B24), mass 1 with the inertia of a unit sphere
// (0x00A03958), no damping, friction 0.1, restitution 0.4, the given gravity
// factor and filter word. NOTE: quality type 8 and the cinfo byte 2 at +0xB4
// are taken over as read; the PC body has no use for them.
void* AllocateFigureHavokBlock(std::size_t size);
void* TargetableAFigureCreateBody(uint32_t filterInfo, float gravityFactor, const char* name);
// Body of a stackable minigame target (TargetableB state 1, 0x001947B0): an
// upright capsule of `radius` from `bottom` to 4 units above the origin
// (hkpCapsuleShape 0x00899B24), mass 1 with the inertia of a unit sphere,
// no damping, friction 0.1, the given gravity factor and filter word. A
// `keyframed` body (motion type 4) bounces fully (restitution 1), a dynamic
// one (sphere inertia, motion type 2) has restitution 0.2. NOTE: quality
// type 8 and the cinfo floats 1.0 at +0x90 and 0.05 at +0xB8 are not used by
// the PC body.
void* TargetableBCreateBody(uint32_t filterInfo, float radius, float bottom, float gravityFactor, bool keyframed,
                            const char* name);
// Radius of a body's sphere shape (0 for other shapes).
float RigidBodySphereRadius(void* body);
// Phantoms (hkpSimpleShapePhantom 0x0092A718 with a sphere shape at the
// identity transform; hkpAabbPhantom 0x009256C0) with a filter word, their
// physics world membership (hkpWorld::addPhantom 0x00931D10 /
// removePhantom 0x00931F00) and whether they are in a world.
void* CreateSpherePhantom(float radius, uint32_t filterInfo);
void* CreateBoxPhantom(const ape::Aabb& box, uint32_t filterInfo);
void PhantomAddToWorld(void* phantom);
void PhantomRemoveFromWorld(void* phantom);
bool PhantomInWorld(void* phantom);
// hkpRigidBody::setMass (0x0091D618).
void RigidBodySetMass(void* body, float mass);
// Quality type byte of the body's collidable (+0x24 +0x06).
void RigidBodySetQualityType(void* body, uint8_t quality);
// hkpWorldObject::setProperty (0x0093FE00).
void RigidBodySetProperty(void* body, uint32_t key, uintptr_t value);
// One of the two body actions of physical entities (0x1C bytes, 0x008FFEA0
// with the body and the owner): kind 0 vtable 0x00B1388C (the definition's
// gravity scale), kind 1 vtable 0x00B138B8 (steering). Defined in
// PhysicalEntity.cpp; release with PhysicsReleaseAction.
void* PhysicalEntityCreateAction(void* body, void* owner, int kind);
// A per-step force on a body (an hkpUnaryAction whose applyAction applies
// `force()` for the step). The action does nothing while its body is out of
// the world. PhysicsAddAction puts it in the physics world (once; adding it
// again is harmless); PhysicsReleaseAction takes it out and frees it.
void* CreateBodyForceAction(void* body, std::function<ape::Vec3()> force);
void PhysicsReleaseAction(void* action);
// The Havok rigid body of an actor definition's part (inline in the actor
// definition constructor 0x000C79C0): construction info from the part's named
// body in the level's physics data (0x0034654C on the game world's physics
// resource, hkpRigidBodyCinfo 0x0091FB50 / 0x0091D208), a new hkpRigidBody
// (0x0091E100) carrying the body's name (0x007CE950) and the ten collision
// properties of the template (0x0093FE00); static nav modes 0x29846DDA and
// 0x4438A28F add property 0x67E6342B. Null when the part names no body or
// the body is not found.
void* ActorPartCreateBody(const ActorPartDesc& part, uint32_t navMode);
// Material of a rigid body: mass (hkpRigidBody::getMass 0x00922918), friction
// (+0x8C), restitution (+0x90) and the damping halves (+0x194/+0x196).
struct RigidBodyMaterial {
    float mass = -1.0f, friction = -1.0f, restitution = -1.0f, linearDamping = -1.0f, angularDamping = -1.0f;
    float gravityFactor = -1.0f;
};
RigidBodyMaterial RigidBodyGetMaterial(void* body);
// Replaces a body's collision filter word (+0x2C) with layer `layer`.
void RigidBodySetCollisionLayer(void* body, uint32_t layer);
// The template body of a physical definition (inline in 0x000C30E8): the
// named body of the level's physics data (0x0034654C on the game world's
// physics resource +0x1281D4), copied (hkpRigidBodyCinfo 0x0091FB50 /
// 0x0091D208, hkpRigidBody 0x0091E100) with its name; fixed/keyframed motion
// types get mass properties from `mass` (1 when not positive); non-negative
// material values replace the template's; collision filter layer 6;
// `highQuality` sets quality type 6. Without a name a non-zero `offset`
// builds a body of its own (NOTE: that path is undecodable data in the
// reference). Null when nothing is built.
void* PhysicalDefCreateBody(const char* bodyName, const ape::Vec3& offset, float mass, float friction,
                            float restitution, float linearDamping, float angularDamping, bool highQuality);
// Name of a Havok rigid body (hkpWorldObject name, +0x78 without its low bit).
const char* HavokBodyName(void* body);

// The body is in a physics world (hkpWorldObject::m_world, +0x08).
bool RigidBodyInWorld(void* body);
// Moves a body from `from` towards `to` through the world (0x004A41C0):
// `reached` gets the frame it ends up at (`from` moved to `to` when free).
// True when something blocked the way.
bool RigidBodySweep(void* body, const ape::Matrix34& from, const ape::Vec3& to, ape::Matrix34& reached);
// Takes the body out of its world (hkpWorld::removeEntity 0x0092FFC8).
void RigidBodyRemoveFromWorld(void* body);
// Puts the body into the game physics world (hkpWorld::addEntity 0x0092F2A8)
// with the collision group in the top half of its filter word (+0x2C);
// ~0u leaves the filter word alone.
void RigidBodyAddToWorld(void* body, uint32_t collisionGroup);
// Collision group of a body that stays where it is (filter word +0x2C bits 16-31).
void RigidBodySetFilterGroup(void* body, uint32_t collisionGroup);
// Whole collision filter word of a body (+0x2C: collision layer in bits
// 0-4, group in bits 16-31). Setting it re-filters a body that is in a
// world (0x00930B70).
uint32_t RigidBodyFilterInfo(void* body);
void RigidBodySetFilterInfo(void* body, uint32_t info);
// Stores the filter word on the body's collidable (+0x24, word +0x08)
// without re-filtering; used on bodies about to enter a world.
void RigidBodyStoreFilterInfo(void* body, uint32_t info);
// Gravity of the game physics world (game world +0x1281D4, float +0x54).
float PhysicsWorldGravity();
// Gravity of the physics world a body is in (hkpWorld::setGravity 0x0092D2A8
// with (0, g, 0)); nothing for a body outside a world.
void RigidBodySetWorldGravity(void* body, float gravity);
void RigidBodySetWorldGravity(void* body, const ape::Vec3& gravity);
// Collision group of a body (filter word +0x2C bits 16-31).
uint32_t RigidBodyCollisionGroup(void* body);
// Adds an action to the game physics world (hkpWorld::addAction 0x0092E9D8).
// Adds an action made by CreateBodyForceAction to the physics world.
void PhysicsAddAction(void* action);
// Motion type byte (+0xE8): 4 = keyframed, 5 = fixed.
constexpr uint32_t kMotionType_Keyframed = 4;
constexpr uint32_t kMotionType_Fixed = 5;
// hkpRigidBody::setMotionType (0x0091D470, activation on, queued).
void RigidBodySetMotionType(void* body, uint32_t type);
uint8_t RigidBodyMotionType(void* body);
// Collidable quality type (byte +0x2A) and whether the body carries a user
// property.
uint8_t RigidBodyQualityType(void* body);
bool RigidBodyHasProperty(void* body, uint32_t key);
// hkpKeyFrameUtility::applyHardKeyFrame (0x009DD41C): velocities that take
// the body to `position`/`rotation` in 1/invDt seconds.
void RigidBodyApplyHardKeyFrame(void* body, const ape::Vec3& position, const ape::Vec4& rotation, float invDt);
// A new body cloned from an actor definition part's template body (the
// template's slot 8, hkpWorldObject naming 0x007CE950 with `name`, and
// properties 0xA734004D = 0x7A30D7E3 and 0x91C7CF5B = the owning actor,
// 0x0093FE00) (inline in the actor constructor 0x000E38F0).
void* ActorPartCloneBody(void* templateBody, const char* name, void* owner);
// hkpEntity::addEntityListener (0x0091A5F8).
void RigidBodyAddEntityListener(void* body, void* listener);
// hkpEntity::addContactListener (0x0091A82C).
void RigidBodyAddContactListener(void* body, void* listener);
// hkpEntity::removeContactListener (0x0091A228).
void RigidBodyRemoveContactListener(void* body, void* listener);
// hkpEntity::removeEntityListener (0x0091AE28).
void RigidBodyRemoveEntityListener(void* body, void* listener);
// Wakes the body (hkpEntity::activate 0x0091A4C8).
void RigidBodyActivate(void* body);
// Wakes the body (0x0091A4C8) and applies a linear impulse (motion slot 21).
void RigidBodyApplyImpulse(void* body, const ape::Vec3& impulse);
// Wakes the body and applies `force` over `dt` seconds (hkpMotion::applyForce,
// motion slot 24).
void RigidBodyApplyForce(void* body, float dt, const ape::Vec3& force);
// Wakes the body and applies `impulse` at the world point `point`
// (hkpMotion::applyPointImpulse, motion slot 22).
void RigidBodyApplyPointImpulse(void* body, const ape::Vec3& impulse, const ape::Vec3& point);
// Wakes the body and applies an angular impulse (hkpMotion::applyAngularImpulse,
// motion slot 23).
void RigidBodyApplyAngularImpulse(void* body, const ape::Vec3& impulse);
// Wakes the body and sets its linear velocity (motion slot 17).
void RigidBodySetLinearVelocity(void* body, const ape::Vec3& velocity);
// Linear velocity (+0x1B0) and centre of mass (+0x140) of the body's motion.
ape::Vec3 RigidBodyLinearVelocity(void* body);
ape::Vec3 RigidBodyCenterOfMass(void* body);
// Moves a body (hkpRigidBody::setTransform 0x0091EAB8; the rotation rows
// are converted with their w cleared).
void RigidBodySetTransform(void* body, const ape::Matrix34& transform);
// Wakes the body and, through its constraints, every body linked to it (0x003556AC).
void RigidBodyWakeConnected(void* body);
// Clears the halfword +0xA6 of a body when it enters the world.
// NOTE: the Havok field is not identified.
void RigidBodyClearHalfA6(void* body);
// Position of the body (its motion state's transform, +0x120).
ape::Vec3 RigidBodyPosition(void* body);
// Drops the game's two user properties of a body (0x0093FED8, keys
// 0xA734004D and 0x91C7CF5B) before it is released.
void RigidBodyClearUserProperties(void* body);
// Navigation obstacle shaped like a body's box or transformed shape, with
// the given bounds, debug name and filter mask (0x00011410); null when the
// shape does not qualify or the level has no navigation.
void* NavAddBodyObstacle(void* body, const ape::Aabb& bounds, const char* name, uint32_t mask);
// Local bounds of a collision shape (shape virtual getAabb at the identity
// transform, tolerance 0).
void HavokShapeLocalAabb(const void* shape, ape::Aabb& out);
// World transform of a body (its motion state's transform, +0xF0).
ape::Matrix34 RigidBodyTransform(void* body);
// Collision shape of a body (its collidable's shape, +0x10).
const void* RigidBodyShape(void* body);
// Shape type byte (+0x08) values the game tells apart.
// NOTE: names from the fields read for each type (+0x20 translation,
// +0x30 transform).
enum HavokShapeKind : uint8_t {
    kHavokShape_ConvexTranslate = 10,
    kHavokShape_ConvexTransform = 11,
    kHavokShape_Transform       = 14,
};
uint8_t HavokShapeType(const void* shape);
// Translation of a convex translate shape (+0x20) / transform of a
// transform shape (+0x30, through 0x007CF51C / 0x007CF188).
ape::Vec3 HavokShapeTranslation(const void* shape);
ape::Matrix34 HavokShapeTransform(const void* shape);
// Bounds of a shape placed at `transform` (shape virtual getAabb, tolerance 0).
void HavokShapeAabb(const void* shape, const ape::Matrix34& transform, ape::Aabb& out);
// Body that owns a collidable: for collidables of type 1 (byte +0x18) the
// owner sits at the signed offset in byte +0x10; null otherwise.
void* CollidableOwnerBody(const void* collidable);
// Contact point event of the contact listener (hkpContactPointEvent):
// its two bodies (+0x04/+0x08; the properties are completed first by
// 0x009155FC when +0x20 is not set) and disabling the contact (flag 8 in
// byte +0x0F of the contact properties at +0x18).
void* ContactEventBody(const void* event, int index);
// Contact normal (pointing from body 0 to body 1; hkContactPoint normal at
// +0x10 of the point) and the bodies' relative velocity along it (negative
// while they approach; hkpContactPointAddedEvent +0x1C).
ape::Vec3 ContactEventNormal(const void* event);
float ContactEventProjectedVelocity(const void* event);
// World position of the contact point (hkContactPoint position, +0x00 of
// the point).
ape::Vec3 ContactEventPosition(const void* event);
void ContactEventDisable(const void* event);
// Lets the contact act again (clears flag 8 of the contact properties).
void ContactEventEnable(const void* event);
// Penetration distance of the contact point (hkContactPoint +0x1C,
// negative while the bodies overlap).
float ContactEventDistance(const void* event);
// A listener disabled the contact (hkpContactPointEvent +0x20).
bool ContactEventIsDisabled(const void* event);
// Material of the contact (hkpContactPointProperties): friction (hkUFloat8
// +0x0C) and the restitution byte (+0x0D).
void ContactEventSetFriction(const void* event, float friction);
void ContactEventSetRestitution(const void* event, uint8_t restitution);
// Game user properties of a body (hkpProperty list +0x7C/+0x80): the owner
// type ("OwnerType", 0xA734004D; "Entity" = 0x7A30D7E3) and the owner
// ("OwnerPtr", 0x91C7CF5B); 0 when absent.
uint32_t RigidBodyOwnerType(void* body);
void* RigidBodyOwner(void* body);
constexpr uint32_t kBodyOwner_Entity = ape::NameHash("Entity");
constexpr uint32_t kBodyOwnerTypeKey = ape::NameHash("OwnerType");
constexpr uint32_t kBodyOwnerPtrKey = ape::NameHash("OwnerPtr");
// hkReferencedObject::removeReference (0x007D4EA8).
void HavokRelease(void* object);

} // namespace entity
} // namespace sly
