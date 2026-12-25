// openTIT - PhysicsHooks.h on the PC physics world (sly/physics/PhysicsWorld.h).
//
// The `void*` bodies handed around by the entity code are physics::WorldObject
// pointers (rigid bodies; the trigger volumes of sly/objects are phantoms of
// the same world).
#include "sly/entity/PhysicsHooks.h"
#include "ape/core/ApeString.h"

#include "ape/math/ApeMatrixOps.h"
#include "sly/entity/ActorEntities.h"
#include "sly/entity/EntityInterfaces.h"
#include "sly/levels/nav/NavGraph.h"
#include "sly/physics/PhysicsConstraints.h"
#include "sly/physics/PhysicsQuery.h"
#include "sly/physics/PhysicsResources.h"
#include "sly/physics/PhysicsWorld.h"
#include "middleware/havok/hkReferencedObject.h"

#include <cmath>
#include <memory>

namespace sly {
namespace entity {

namespace {

physics::Body* ToBody(void* object)
{
    return object ? static_cast<physics::WorldObject*>(object)->AsBody() : nullptr;
}

const physics::Shape* ToShape(const void* shape) { return static_cast<const physics::Shape*>(shape); }

ape::Vec3 Zero() { return { 0.0f, 0.0f, 0.0f, 0.0f }; }

bool IsZero(const ape::Vec3& v) { return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f; }

// Shape of physical bodies whose level physics data is missing on the PC.
// NOTE: a stand-in; the console's bodies come from the level's Havok packfile.
constexpr float kFallbackRadius = 0.5f;

// The entity interfaces at +0x17C / +0x180 receive the world's callbacks:
// contacts go to slot 0 of the +0x17C interface (the slot layout is that of
// hkpContactListener, whose slot 0 is contactPointCallback).
class EntityContactAdapter : public physics::ContactListener {
public:
    explicit EntityContactAdapter(EntityInterface17C* target) : m_target(target) {}
    void ContactPointAdded(physics::ContactPointEvent& event) override
    {
        // A new contact first goes to slot 5 (contactPointAddedCallback).
        if (event.isOffered) {
            m_target->Interface17CSlot5(&event);
            event.isRefused = event.isRefused || event.disabled;
        }
        // Both bodies hear of a contact the other one has switched off already;
        // which of them comes first depends on the order they were made in.
        m_target->OnStep(&event);
    }
    // hkpContactListener::contactPointRemovedCallback.
    void ContactPointRemoved(physics::ContactPointEvent& event) override { m_target->Interface17CSlot6(&event); }

private:
    EntityInterface17C* m_target;
};

class EntityDeletionAdapter : public physics::EntityListener {
public:
    explicit EntityDeletionAdapter(EntityInterface180* target) : m_target(target) {}
    void BodyDeleted(physics::Body& body) override { m_target->Interface180Slot6(&body); }

private:
    EntityInterface180* m_target;
};

// A body made from another one's construction info (hkpRigidBody::getCinfo).
physics::Body* CloneNamed(const physics::Body& source, const char* name)
{
    auto* body = new physics::Body(source.Info());
    body->TakeMassProperties(source);
    body->SetName(name);
    return body;
}

// Properties of a template body that the bodies made from it get too (0x00AC6838).
constexpr uint32_t kTemplateProperties[10] = { ape::NameHash("SurfaceType"), ape::NameHash("EdgeGrab"), ape::NameHash("NoEdgeGrab"), 0xC2928F03u, ape::NameHash("Climbable"),
                                               ape::NameHash("ClimbableAttach"), 0xCEFFA2BEu, 0x67E6342Bu, ape::NameHash("NoRespawn"), 0x31893CA2u };

void CopyTemplateProperties(physics::Body& to, const physics::Body& from)
{
    for (uint32_t key : kTemplateProperties)
        if (from.HasProperty(key))
            to.SetProperty(key, from.GetProperty(key));
}

// The level's own copy of a body that a definition asks for by name: it only
// serves to make the entities' bodies from, so it leaves the world (they all
// lie in a heap around the world's origin).
physics::Body* TakeTemplateBody(const physics::World& world, const char* name)
{
    physics::Body* body = world.FindNamedBody(name);
    if (body && body->GetWorld())
        body->GetWorld()->Remove(body);
    return body;
}

// Navigation modes of actor definitions that make their bodies static
// obstacles (see ActorPartCreateBody).
constexpr uint32_t kNavMode_Static1 = ape::NameHash("blocker");
constexpr uint32_t kNavMode_Static2 = ape::NameHash("obstacle");
constexpr uint32_t kProp_StaticNav = 0x67E6342Bu;
constexpr uint32_t kProp_CollisionLayer = ape::NameHash("rbColFlags");  // the template chose its own layer
constexpr uint32_t kPartFlag_Bit29 = 0x20000000u;        // NOTE: meaning unknown; puts the body on layer 5

constexpr uint32_t kPartFlag_Bit30 = 0x40000000u;        // NOTE: name unknown; a keyframed part's quality

// Collision layer of a part's body (inline in 0x000C79C0): the template's
// own layer property, else the part's layer name, else a layer by kind:
// keyframed parts 3, bit 29 parts 5, massless bodies 2; bodies with mass
// go by the part's mass setting (positive: 26 for bone-constrained parts,
// otherwise 4; zero: 2; negative: 3).
uint32_t PartCollisionLayer(const ActorPartDesc& part, const physics::Body* source)
{
    if (source && source->HasProperty(kProp_CollisionLayer))
        return uint32_t(source->GetProperty(kProp_CollisionLayer, 0));
    if (part.field_78)
        return physics::CollisionLayerFromName(part.field_78);
    if (part.partFlags & ActorDef::kPartFlag_Keyframed)
        return 3;
    if (part.partFlags & kPartFlag_Bit29)
        return 5;
    if (source && !(source->Mass() > 0.0f))
        return 2;
    const float mass = part.field_60[4];
    if (mass > 0.0f)
        return (part.partFlags & ActorDef::kPartFlag_BoneConstraint) ? 26 : 4;
    return mass == 0.0f ? 2 : 3;
}

// How a part moves: keyframed parts and those with a negative mass setting
// follow the animation, bit 29 parts, massless ones and those with a mass
// setting of 0 stay put, the others are simulated with the part's own mass
// and, where set, its speed limits, damping and gravity.
void ApplyPartMotion(physics::Body& body, const ActorPartDesc& part)
{
    constexpr uint8_t kQuality_Fixed = 0, kQuality_Keyframed = 1, kQuality_Moving = 4, kQuality_KeyframedReporting = 9;
    const auto keyframe = [&]() {
        body.SetMotionType(physics::MotionType::Keyframed);
        body.SetQualityType((part.partFlags & kPartFlag_Bit30) ? kQuality_KeyframedReporting : kQuality_Keyframed);
    };
    const auto fix = [&]() {
        body.SetMotionType(physics::MotionType::Fixed);
        body.SetQualityType(kQuality_Fixed);
    };
    if (part.partFlags & ActorDef::kPartFlag_Keyframed)
        return keyframe();
    if ((part.partFlags & kPartFlag_Bit29) || !(body.Mass() > 0.0f))
        return fix();

    const float maxSpeed = part.field_60[0], linearDamping = part.field_60[1], maxTurn = part.field_60[2];
    const float angularDamping = part.field_60[3], mass = part.field_60[4], gravity = part.field_60[5];
    if (maxSpeed >= 0.0f)
        body.SetMaxLinearVelocity(maxSpeed);
    if (linearDamping >= 0.0f)
        body.SetLinearDamping(linearDamping);
    if (maxTurn >= 0.0f)
        body.SetMaxAngularVelocity(maxTurn);
    if (angularDamping >= 0.0f)
        body.SetAngularDamping(angularDamping);
    if (gravity >= 0.0f)
        body.SetGravityFactor(gravity);
    if (mass == 0.0f)
        return fix();
    if (mass < 0.0f)
        return keyframe();
    body.SetMotionType(physics::MotionType::Dynamic);
    body.SetQualityType(kQuality_Moving);
    body.SetMass(mass);
}

} // namespace

// (part of 0x000C79C0) The body a definition keeps for one part: made from
// the level's template body of that name or, without a name, a box of the
// part's half extents standing on its origin.
void* ActorPartCreateBody(const ActorPartDesc& part, uint32_t navMode)
{
    physics::Body* source = nullptr;
    physics::Body* body = nullptr;
    if (part.bodyName && part.bodyName[0]) {
        physics::World* world = physics::CurrentWorld();
        source = world ? TakeTemplateBody(*world, part.bodyName) : nullptr;
        if (!source)
            return nullptr;
        body = CloneNamed(*source, part.bodyName);
    } else {
        const ape::Vec3& half = part.offset;
        if (half.x == 0.0f && half.y == 0.0f && half.z == 0.0f)
            return nullptr;
        physics::BodyInfo info;
        ape::Matrix34 raised = physics::IdentityFrame();
        raised.translation = {0.0f, half.y, 0.0f, 0.0f};
        info.shape = physics::Shape::MakeBox({half.x, half.y, half.z, 0.0f}).PlacedBy(raised);
        body = new physics::Body(info);
    }
    const uint32_t layer = PartCollisionLayer(part, source);
    ApplyPartMotion(*body, part);
    if (source)
        CopyTemplateProperties(*body, *source);
    if (navMode == kNavMode_Static1 || navMode == kNavMode_Static2)
        body->SetProperty(kProp_StaticNav, 1);
    body->SetFilterInfo(physics::MakeFilterInfo(layer, 0));
    return body;
}

const char* HavokBodyName(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? b->Name() : nullptr;
}

void* ActorPartCloneBody(void* templateBody, const char* name, void* owner)
{
    physics::Body* source = ToBody(templateBody);
    if (!source)
        return nullptr;
    physics::Body* body = CloneNamed(*source, name);
    body->SetProperty(physics::kProp_OwnerType, physics::kOwner_Entity);
    body->SetProperty(physics::kProp_OwnerPtr, (uint64_t)(uintptr_t)owner);
    return body;
}

void RigidBodyAddEntityListener(void* body, void* listener)
{
    if (physics::Body* b = ToBody(body)) {
        auto* target = static_cast<EntityInterface180*>(listener);
        b->AddEntityListener(listener, std::make_unique<EntityDeletionAdapter>(target));
    }
}

RigidBodyMaterial RigidBodyGetMaterial(void* body)
{
    RigidBodyMaterial material;
    if (physics::Body* b = ToBody(body)) {
        material.mass = b->Mass();
        material.friction = b->Friction();
        material.restitution = b->Restitution();
        material.linearDamping = b->LinearDamping();
        material.angularDamping = b->AngularDamping();
        material.gravityFactor = b->GravityFactor();
    }
    return material;
}

void RigidBodySetCollisionLayer(void* body, uint32_t layer)
{
    if (physics::Body* b = ToBody(body))
        RigidBodySetFilterInfo(b, physics::MakeFilterInfo(layer, 0));
}

void* PhysicalDefCreateBody(const char* bodyName, const ape::Vec3& offset, float mass, float friction,
                            float restitution, float linearDamping, float angularDamping, bool highQuality)
{
    physics::World& world = physics::EnsureWorld();
    physics::BodyInfo info;
    if (bodyName && bodyName[0]) {
        if (physics::Body* source = TakeTemplateBody(world, bodyName))
            info = source->Info();
        else
            info.shape = physics::Shape::MakeSphere(kFallbackRadius);
    } else if (!IsZero(offset)) {
        // NOTE: the console builds a body of its own from the offset (code the
        // reference cannot decode); a box of that half size stands in.
        info.shape = physics::Shape::MakeBox(
            { std::fabs(offset.x), std::fabs(offset.y), std::fabs(offset.z), 0.0f });
    } else {
        return nullptr;
    }
    if (info.motionType == physics::MotionType::Fixed || info.motionType == physics::MotionType::Keyframed) {
        info.motionType = physics::MotionType::Dynamic;
        info.mass = mass > 0.0f ? mass : 1.0f;
    } else if (mass > 0.0f) {
        info.mass = mass;
    }
    if (friction >= 0.0f)
        info.friction = friction;
    if (restitution >= 0.0f)
        info.restitution = restitution;
    if (linearDamping >= 0.0f)
        info.linearDamping = linearDamping;
    if (angularDamping >= 0.0f)
        info.angularDamping = angularDamping;
    info.filterInfo = physics::MakeFilterInfo(6, 0);
    if (highQuality)
        info.qualityType = 6;
    auto* body = new physics::Body(info);
    body->SetName(bodyName);
    return body;
}

bool RigidBodyInWorld(void* body)
{
    physics::Body* b = ToBody(body);
    return b && b->InWorld();
}

void RigidBodyRemoveFromWorld(void* body)
{
    if (physics::Body* b = ToBody(body))
        if (physics::World* world = b->GetWorld())
            world->Remove(b);
}

void RigidBodyAddToWorld(void* body, uint32_t collisionGroup)
{
    physics::Body* b = ToBody(body);
    if (!b)
        return;
    if (collisionGroup != ~0u)
        b->SetFilterInfo(physics::MakeFilterInfo(physics::FilterLayer(b->FilterInfo()), collisionGroup));
    physics::EnsureWorld().Add(b);
}

void RigidBodySetFilterGroup(void* body, uint32_t collisionGroup)
{
    if (physics::Body* b = ToBody(body))
        RigidBodySetFilterInfo(b, physics::MakeFilterInfo(physics::FilterLayer(b->FilterInfo()), collisionGroup));
}

uint32_t RigidBodyCollisionGroup(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? physics::FilterGroup(b->FilterInfo()) : 0;
}

// @func 0x0074CE18 RigidBodyFilterInfo
uint32_t RigidBodyFilterInfo(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? b->FilterInfo() : 0;
}

void RigidBodySetFilterInfo(void* body, uint32_t info)
{
    // Overlaps are recomputed every step, so no re-filtering pass is needed.
    if (physics::Body* b = ToBody(body))
        b->SetFilterInfo(info);
}

// @func 0x007616EC RigidBodyStoreFilterInfo
void RigidBodyStoreFilterInfo(void* body, uint32_t info)
{
    // The PC world filters pairs every step: storing the word is enough.
    if (physics::Body* b = ToBody(body))
        b->SetFilterInfo(info);
}

void RigidBodySetWorldGravity(void* body, float gravity)
{
    if (body) {
        if (physics::World* world = static_cast<physics::WorldObject*>(body)->GetWorld())
            world->SetGravity(gravity);
    }
}
void RigidBodySetWorldGravity(void* body, const ape::Vec3& gravity)
{
    if (body) {
        if (physics::World* world = static_cast<physics::WorldObject*>(body)->GetWorld())
            world->SetGravity(gravity);
    }
}

float PhysicsWorldGravity()
{
    physics::World* world = physics::CurrentWorld();
    return world ? world->Gravity() : 0.0f;
}

bool RigidBodySweep(void* body, const ape::Matrix34& from, const ape::Vec3& to, ape::Matrix34& reached)
{
    reached = from;
    physics::Body* b = ToBody(body);
    physics::World* world = physics::CurrentWorld();
    float fraction = (b && world) ? world->LinearCast(*b, from, to) : 1.0f;
    reached.translation.x = from.translation.x + (to.x - from.translation.x) * fraction;
    reached.translation.y = from.translation.y + (to.y - from.translation.y) * fraction;
    reached.translation.z = from.translation.z + (to.z - from.translation.z) * fraction;
    return fraction < 1.0f;
}


// hkpRigidBody::getMotionType (the motion type byte of the motion, +0xE0 +0x08).
// @func 0x0077CF60 RigidBodyMotionType
uint8_t RigidBodyMotionType(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? (uint8_t)b->GetMotionType() : 0;
}

void RigidBodyActivate(void* body)
{
    if (physics::Body* b = ToBody(body))
        b->Activate();
}

void RigidBodyAddContactListener(void* body, void* listener)
{
    if (physics::Body* b = ToBody(body)) {
        auto* target = static_cast<EntityInterface17C*>(listener);
        b->AddContactListener(listener, std::make_unique<EntityContactAdapter>(target));
    }
}

void RigidBodyRemoveContactListener(void* body, void* listener)
{
    if (physics::Body* b = ToBody(body))
        b->RemoveContactListener(listener);
}

void RigidBodyRemoveEntityListener(void* body, void* listener)
{
    if (physics::Body* b = ToBody(body))
        b->RemoveEntityListener(listener);
}

void RigidBodyApplyHardKeyFrame(void* body, const ape::Vec3& position, const ape::Vec4& rotation, float invDt)
{
    if (physics::Body* b = ToBody(body))
        b->ApplyHardKeyFrame(position, rotation, invDt);
}

void RigidBodySetMotionType(void* body, uint32_t type)
{
    physics::Body* b = ToBody(body);
    if (!b)
        return;
    if (type == kMotionType_Keyframed)
        b->SetMotionType(physics::MotionType::Keyframed);
    else if (type == kMotionType_Fixed)
        b->SetMotionType(physics::MotionType::Fixed);
    else
        b->SetMotionType(physics::MotionType::Dynamic);
}

// @func 0x0075804C RigidBodyApplyImpulse
void RigidBodyApplyImpulse(void* body, const ape::Vec3& impulse)
{
    if (physics::Body* b = ToBody(body))
        b->ApplyLinearImpulse(impulse);
}

// @func 0x00757C24 RigidBodyApplyForce
void RigidBodyApplyForce(void* body, float dt, const ape::Vec3& force)
{
    if (physics::Body* b = ToBody(body))
        b->ApplyLinearImpulse({force.x * dt, force.y * dt, force.z * dt, 0.0f});
}

void RigidBodyApplyPointImpulse(void* body, const ape::Vec3& impulse, const ape::Vec3& point)
{
    if (physics::Body* b = ToBody(body))
        b->ApplyPointImpulse(impulse, point);
}

// @func 0x007580B4 RigidBodyApplyAngularImpulse
void RigidBodyApplyAngularImpulse(void* body, const ape::Vec3& impulse)
{
    if (physics::Body* b = ToBody(body))
        b->ApplyAngularImpulse(impulse);
}

void RigidBodySetLinearVelocity(void* body, const ape::Vec3& velocity)
{
    if (physics::Body* b = ToBody(body))
        b->SetLinearVelocity(velocity);
}

// hkpRigidBody::getLinearVelocity (the motion at +0xE0, +0xD0).
// @func 0x00757E2C RigidBodyLinearVelocity
ape::Vec3 RigidBodyLinearVelocity(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? b->LinearVelocity() : Zero();
}

// hkpRigidBody::getCenterOfMassInWorld (the motion at +0xE0, +0x40).
// @func 0x00748C2C RigidBodyCenterOfMass
ape::Vec3 RigidBodyCenterOfMass(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? b->CenterOfMass() : Zero();
}

void RigidBodySetTransform(void* body, const ape::Matrix34& transform)
{
    if (physics::Body* b = ToBody(body)) {
        ape::Matrix34 frame = transform;
        frame.xAxis.pad = frame.yAxis.pad = frame.zAxis.pad = frame.translation.pad = 0.0f;
        b->SetTransform(frame);
    }
}

// Without constraints only the body itself is woken.
void RigidBodyWakeConnected(void* body)
{
    if (physics::Body* b = ToBody(body))
        physics::ActivateConstrainedBodies(b);
}

void RigidBodyClearHalfA6(void* body)
{
    if (physics::Body* b = ToBody(body))
        b->field_A6 = 0;
}

// The console passes the bounds along but does not use them (0x00011410).
void* NavAddBodyObstacle(void* body, const ape::Aabb& bounds, const char* name, uint32_t mask)
{
    (void)bounds;
    levels::NavManager* nav = levels::GetNavManager();
    if (!nav || !body)
        return nullptr;
    return levels::AddBodyNavObstacle(*nav, body, name, mask);
}

// hkpRigidBody::getTransform (the motion state transform at +0xF0).
// @func 0x0074D258 RigidBodyTransform
physics::Body* RigidBodyAsBody(void* body)
{
    return ToBody(body);
}

ape::Matrix34 RigidBodyTransform(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? b->Transform() : physics::IdentityFrame();
}

const void* RigidBodyShape(void* body)
{
    physics::Body* b = ToBody(body);
    return b && b->GetShape().kind != physics::ShapeKind::None ? &b->GetShape() : nullptr;
}

// Havok shape type numbers: 0 sphere, 3 box; shapes with an offset report
// themselves as transform shapes.
uint8_t HavokShapeType(const void* shape)
{
    const physics::Shape* s = ToShape(shape);
    if (!s)
        return 0;
    if (s->hasOffset)
        return kHavokShape_Transform;
    return s->kind == physics::ShapeKind::Box ? 3 : 0;
}

ape::Vec3 HavokShapeTranslation(const void* shape)
{
    const physics::Shape* s = ToShape(shape);
    return s && s->hasOffset ? s->offset.translation : Zero();
}

ape::Matrix34 HavokShapeTransform(const void* shape)
{
    const physics::Shape* s = ToShape(shape);
    return s && s->hasOffset ? s->offset : physics::IdentityFrame();
}

void HavokShapeAabb(const void* shape, const ape::Matrix34& transform, ape::Aabb& out)
{
    if (const physics::Shape* s = ToShape(shape)) {
        out = s->WorldBounds(transform);
        return;
    }
    out.min = transform.translation;
    out.max = transform.translation;
}

ape::Vec3 RigidBodyPosition(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? b->Position() : Zero();
}

void RigidBodyClearUserProperties(void* body)
{
    if (physics::Body* b = ToBody(body)) {
        b->RemoveProperty(physics::kProp_OwnerType);
        b->RemoveProperty(physics::kProp_OwnerPtr);
    }
}

void HavokShapeLocalAabb(const void* shape, ape::Aabb& out)
{
    if (const physics::Shape* s = ToShape(shape)) {
        out = s->LocalBounds();
        return;
    }
    out.min = Zero();
    out.max = Zero();
}

// Collidables are the world objects themselves.
void* CollidableOwnerBody(const void* collidable)
{
    auto* object = const_cast<physics::WorldObject*>(static_cast<const physics::WorldObject*>(collidable));
    return object && object->Type() == physics::ObjectType::Body ? object : nullptr;
}

void* ContactEventBody(const void* event, int index)
{
    const auto* e = static_cast<const physics::ContactPointEvent*>(event);
    return e && (index == 0 || index == 1) ? e->bodies[index] : nullptr;
}

// The contact normal points from body 1 to body 0, as Havok's does (its
// separating velocity is normal . (velocity 0 - velocity 1), 0x009155FC).
ape::Vec3 ContactEventNormal(const void* event)
{
    const auto* e = static_cast<const physics::ContactPointEvent*>(event);
    if (!e)
        return { 0.0f, 1.0f, 0.0f, 0.0f };
    return { e->normal.x, e->normal.y, e->normal.z, 0.0f };
}

float ContactEventProjectedVelocity(const void* event)
{
    const auto* e = static_cast<const physics::ContactPointEvent*>(event);
    return e ? e->separatingVelocity : 0.0f;
}

ape::Vec3 ContactEventPosition(const void* event)
{
    const auto* e = static_cast<const physics::ContactPointEvent*>(event);
    return e ? e->position : Zero();
}

void ContactEventDisable(const void* event)
{
    if (event)
        const_cast<physics::ContactPointEvent*>(static_cast<const physics::ContactPointEvent*>(event))->disabled = true;
}

void ContactEventEnable(const void* event)
{
    if (event)
        const_cast<physics::ContactPointEvent*>(static_cast<const physics::ContactPointEvent*>(event))->disabled = false;
}

// Signed surface distance of the contact (negative while penetrating).
float ContactEventDistance(const void* event)
{
    const auto* e = static_cast<const physics::ContactPointEvent*>(event);
    return e ? e->distance : 0.0f;
}

// Per-contact material overrides, read by the solver for this contact only.
void ContactEventSetFriction(const void* event, float friction)
{
    if (event)
        const_cast<physics::ContactPointEvent*>(static_cast<const physics::ContactPointEvent*>(event))->friction = friction;
}

// The game passes restitution as an hkUFloat8 index.
void ContactEventSetRestitution(const void* event, uint8_t restitution)
{
    if (event)
        const_cast<physics::ContactPointEvent*>(static_cast<const physics::ContactPointEvent*>(event))->restitution =
            physics::FromUFloat8(restitution);
}

bool ContactEventIsDisabled(const void* event)
{
    return event && static_cast<const physics::ContactPointEvent*>(event)->disabled;
}

uint32_t RigidBodyOwnerType(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? (uint32_t)b->GetProperty(physics::kProp_OwnerType, 0) : 0;
}

void* RigidBodyOwner(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? reinterpret_cast<void*>((uintptr_t)b->GetProperty(physics::kProp_OwnerPtr, 0)) : nullptr;
}

void HavokRelease(void* object)
{
    if (object)
        static_cast<physics::WorldObject*>(object)->RemoveReference();
}

uint32_t PhysicsWorldNewCollisionGroup()
{
    return physics::EnsureWorld().NewCollisionGroup();
}

void* PhysicalEntityCreateBody(void* templateBody, const char* name)
{
    physics::Body* source = ToBody(templateBody);
    if (!source)
        return nullptr;
    physics::Body* body = CloneNamed(*source, name);
    if (!body->IsDynamic()) {
        body->SetMotionType(physics::MotionType::Dynamic);
        body->SetMass(1.0f);
    }
    return body;
}

void* PhysicalEntityCreateTriggerBody(void* templateBody, float radius, const char* name)
{
    physics::Body* source = ToBody(templateBody);
    if (!source)
        return nullptr;
    physics::BodyInfo info = source->Info();
    info.shape = physics::Shape::MakeSphere(radius);
    info.filterInfo = physics::MakeFilterInfo(7, 0);
    auto* body = new physics::Body(info);
    body->SetName(name);
    return body;
}

void* RigidBodyClone(void* templateBody, const char* name)
{
    physics::Body* source = ToBody(templateBody);
    return source ? CloneNamed(*source, name) : nullptr;
}

void* RigidPropDefCreateBody(const char* bodyName, float mass, float friction, float restitution)
{
    physics::World& world = physics::EnsureWorld();
    physics::Body* body = TakeTemplateBody(world, bodyName);
    if (body) {
        body->AddReference();
    } else {
        // NOTE: no level physics data on the PC; a stand-in shape.
        physics::BodyInfo info;
        info.shape = physics::Shape::MakeSphere(kFallbackRadius);
        body = new physics::Body(info);
        body->SetName(bodyName);
    }
    if (mass >= 0.0f && body->IsDynamic()) {
        if (mass == 0.0f)
            body->SetMotionType(physics::MotionType::Fixed);
        else
            body->SetMass(mass);
    }
    if (friction >= 0.0f)
        body->SetFriction(friction);
    if (restitution >= 0.0f)
        body->SetRestitution(restitution);
    uint32_t layer = 4;
    if (body->IsStatic())
        layer = 2;
    else if (body->IsKeyframed())
        layer = 3;
    body->SetMaxAngularVelocity(5.0f);
    body->SetMaxLinearVelocity(100.0f);
    body->SetFilterInfo(layer);
    return body;
}

void* AlterEgoDefCreateBody(const char* bodyName, float mass)
{
    physics::World& world = physics::EnsureWorld();
    physics::Body* source = TakeTemplateBody(world, bodyName);
    physics::Body* body = nullptr;
    if (source) {
        body = CloneNamed(*source, source->Name());
        constexpr uint32_t kProp_2CC3F147 = ape::NameHash("SurfaceType");  // NOTE: property name unknown
        if (source->HasProperty(kProp_2CC3F147))
            body->SetProperty(kProp_2CC3F147, source->GetProperty(kProp_2CC3F147));
    } else if (bodyName && bodyName[0]) {
        // NOTE: no level physics data on the PC; a stand-in shape.
        physics::BodyInfo info;
        info.shape = physics::Shape::MakeSphere(kFallbackRadius);
        body = new physics::Body(info);
        body->SetName(bodyName);
    } else {
        return nullptr;
    }
    if (body->IsDynamic()) {
        if (mass > 0.0f) {
            body->SetMass(mass);
        } else {
            body->SetMotionType(physics::MotionType::Fixed);
            body->SetQualityType(0);
        }
    }
    body->SetFilterInfo(9);
    return body;
}

void* TargetableDefCreateBody(const char* bodyName, float mass, float friction, float restitution)
{
    physics::World& world = physics::EnsureWorld();
    physics::Body* source = TakeTemplateBody(world, bodyName);
    if (!source)
        return nullptr;
    physics::Body* body = CloneNamed(*source, source->Name());
    if (mass >= 0.0f && body->IsDynamic()) {
        if (mass == 0.0f)
            body->SetMotionType(physics::MotionType::Fixed);
        else
            body->SetMass(mass);
    }
    if (friction >= 0.0f)
        body->SetFriction(friction);
    if (restitution >= 0.0f)
        body->SetRestitution(restitution);
    uint32_t layer = 4;
    if (body->IsStatic())
        layer = 2;
    else if (body->IsKeyframed())
        layer = 3;
    body->SetFilterInfo(layer);
    return body;
}

void* PushBlockDefCreateBody(const char* bodyName)
{
    constexpr uint8_t kPushBlockQuality = 9;   // keyframed, but reports what it runs into
    constexpr uint32_t kPushBlockFilterInfo = 0x1C;
    constexpr float kSpeedLimit = 255.0f;
    physics::World& world = physics::EnsureWorld();
    physics::Body* source = TakeTemplateBody(world, bodyName);
    if (!source)
        return nullptr;
    physics::Body* body = CloneNamed(*source, source->Name());
    body->SetMotionType(physics::MotionType::Keyframed);
    body->SetQualityType(kPushBlockQuality);
    body->SetMaxLinearVelocity(kSpeedLimit);
    body->SetMaxAngularVelocity(kSpeedLimit);
    body->SetFilterInfo(kPushBlockFilterInfo);
    return body;
}

void* ItemDefCreateBody(const TargetableBodySettings& settings)
{
    constexpr uint32_t kProp_CollisionLayer = ape::NameHash("rbColFlags");
    physics::World& world = physics::EnsureWorld();
    physics::Body* source = nullptr;
    physics::Body* body = nullptr;
    if (settings.bodyName && settings.bodyName[0]) {
        source = TakeTemplateBody(world, settings.bodyName);
        if (!source)
            return nullptr;
        body = CloneNamed(*source, source->Name());
        CopyTemplateProperties(*body, *source);
    } else {
        const ape::Vec3& o = settings.offset;
        if (o.x == 0.0f && o.y == 0.0f && o.z == 0.0f)
            return nullptr;
        // NOTE: the console wraps a box shape in a translate shape here; the
        // stand-in is a box with the offset as its half extents.
        physics::BodyInfo info;
        info.shape = physics::Shape::MakeBox({ std::fabs(o.x), std::fabs(o.y), std::fabs(o.z), 0.0f });
        body = new physics::Body(info);
    }
    if (settings.friction >= 0.0f)
        body->SetFriction(settings.friction);
    if (settings.restitution >= 0.0f)
        body->SetRestitution(settings.restitution);
    if (settings.linearDamping >= 0.0f)
        body->SetLinearDamping(settings.linearDamping);
    if (settings.angularDamping >= 0.0f)
        body->SetAngularDamping(settings.angularDamping);
    if (settings.navType == kNavMode_Static1 || settings.navType == kNavMode_Static2)
        body->SetProperty(kProp_StaticNav, 1);
    body->SetGravityFactor(settings.gravityFactor);
    // The definition alone decides whether the item can move, not the level's
    // body it is copied from.
    if (settings.mass > 0.0f) {
        body->SetMotionType(physics::MotionType::Dynamic);
        body->SetQualityType(4);
        body->SetMass(settings.mass);
    } else {
        body->SetMotionType(physics::MotionType::Fixed);
        body->SetQualityType(0);
    }
    uint32_t layer = 4;
    if (source && source->HasProperty(kProp_CollisionLayer))
        layer = (uint32_t)source->GetProperty(kProp_CollisionLayer);
    else if (settings.hitFlags & 0x80000000u)
        layer = 5;
    else if (body->IsStatic())
        layer = 2;
    else if (body->IsKeyframed())
        layer = 3;
    body->SetFilterInfo(layer);
    return body;
}

void* PropObjectDefCreateBody(const char* bodyName, uint32_t shapeKind, const ape::Vec3& offset, float mass,
                              float friction, float gravityFactor, float maxAngularSpeed, bool contactCallback,
                              uint32_t navMode)
{
    (void)contactCallback;   // NOTE: the PC world reports contacts for every body
    physics::World& world = physics::EnsureWorld();
    physics::Body* body = nullptr;
    bool ownLayer = false;       // the level body names its own collision layer
    uint32_t ownLayerFlags = 0;
    bool fixedInLevel = false;   // fixed or keyframed in the level's physics data
    if (bodyName && bodyName[0]) {
        physics::Body* source = TakeTemplateBody(world, bodyName);
        if (!source)
            return nullptr;
        body = CloneNamed(*source, source->Name());
        CopyTemplateProperties(*body, *source);
        ownLayer = source->HasProperty(kProp_CollisionLayer);
        ownLayerFlags = static_cast<uint32_t>(source->GetProperty(kProp_CollisionLayer));
        fixedInLevel = source->IsStatic() || source->IsKeyframed();
    } else {
        if (offset.x == 0.0f && offset.y == 0.0f && offset.z == 0.0f)
            return nullptr;
        // NOTE: stand-in shapes: the console builds a box or capsule from
        // the offset and wraps it in a translate shape.
        physics::BodyInfo info;
        constexpr uint32_t kShape_Capsule = ape::NameHash("CAPSULE");
        if (shapeKind == kShape_Capsule)
            info.shape = physics::Shape::MakeSphere(std::fabs(offset.x));
        else
            info.shape = physics::Shape::MakeBox({ std::fabs(offset.x), std::fabs(offset.y), std::fabs(offset.z), 0.0f });
        body = new physics::Body(info);
    }
    if (ownLayer) {
        // The level body chose its layer: its motion and mass stay as made.
        body->SetFilterInfo(ownLayerFlags);
    } else if (fixedInLevel || mass <= 0.0f) {
        // What stands fixed in the level stays so, whatever the mass says
        // (lamps, windows, flower boxes) (0x000C6D24).
        body->SetMotionType(physics::MotionType::Fixed);
        body->SetQualityType(0);
        body->SetFilterInfo(2);
    } else {
        body->SetMotionType(physics::MotionType::Dynamic);
        body->SetMass(mass);
        body->SetQualityType(2);
        body->SetFilterInfo(4);
        body->SetGravityFactor(gravityFactor);
        if (maxAngularSpeed >= 0.0f)
            body->SetMaxAngularVelocity(maxAngularSpeed);
    }
    if (friction >= 0.0f)
        body->SetFriction(friction);
    if (navMode == kNavMode_Static1 || navMode == kNavMode_Static2)
        body->SetProperty(kProp_StaticNav, 1);
    return body;
}

void* BentleyDefCreateBody(const char* bodyName, float friction, float restitution)
{
    constexpr float kBentleyMass = 100.0f;
    constexpr uint8_t kBentleyQuality = 8;   // NOTE: Havok quality type, meaning not checked
    constexpr uint32_t kBentleyFilterInfo = 8;
    physics::World& world = physics::EnsureWorld();
    physics::Body* source = TakeTemplateBody(world, bodyName);
    if (!source)
        return nullptr;
    physics::Body* body = CloneNamed(*source, source->Name());
    body->SetMass(kBentleyMass);
    body->SetQualityType(kBentleyQuality);
    body->SetMotionType(physics::MotionType::Dynamic);
    body->SetGravityFactor(0.0f);
    body->SetMaxAngularVelocity(0.0f);
    if (friction >= 0.0f)
        body->SetFriction(friction);
    if (restitution >= 0.0f)
        body->SetRestitution(restitution);
    body->SetFilterInfo(kBentleyFilterInfo);
    return body;
}

void* BentleyRemoteDefCreateBody(float radius, float mass, float restitution, float friction, float gravityFactor,
                                 float linearDamping, float angularDamping)
{
    constexpr uint32_t kRemoteFilterInfo = 6;
    constexpr uint8_t kRemoteQuality = 6;   // NOTE: Havok quality type, meaning not checked
    physics::BodyInfo info;
    info.shape = physics::Shape::MakeSphere(radius);
    info.motionType = physics::MotionType::Dynamic;
    info.mass = mass;
    info.restitution = restitution;
    info.friction = friction;
    info.gravityFactor = gravityFactor;
    info.linearDamping = linearDamping;
    info.angularDamping = angularDamping;
    info.filterInfo = kRemoteFilterInfo;
    info.qualityType = kRemoteQuality;
    return new physics::Body(info);
}

void* CompoundShipCreateBody(uint32_t filterInfo, const char* name)
{
    constexpr uint8_t kShipQuality = 5;   // NOTE: Havok quality type, meaning not checked
    physics::BodyInfo info;
    info.shape = physics::Shape::MakeSphere(1.0f);
    info.motionType = physics::MotionType::Dynamic;
    info.mass = 1.0f;
    info.restitution = 0.0f;
    info.linearDamping = 0.0f;
    info.angularDamping = 0.0f;
    info.gravityFactor = 0.0f;
    info.filterInfo = filterInfo;
    info.qualityType = kShipQuality;
    auto* body = new physics::Body(info);
    body->SetName(name);
    return body;
}

namespace {

// hkReferencedObject::operator new as SystemCrackerShip::OnTargetStateChanged instantiates
// it twice inline (once for the figure's shape, 0x40 bytes, once for its rigid body,
// 0x220 bytes): a block from the thread's Havok heap whose m_memSizeAndFlags records
// the size so the deleting destructor can hand the same amount back.
struct CountedHavokAllocation : hk::ReferencedObject {
    static void* New(std::size_t size)
    {
        auto* block = static_cast<CountedHavokAllocation*>(allocate(size));
        block->m_memSizeAndFlags = static_cast<std::uint16_t>(size);
        return block;
    }
};

} // namespace

// @func 0x0074E354 hkReferencedObject::operator new (figure shape copy)
// @func 0x0074E400 hkReferencedObject::operator new (figure rigid body copy)
// Reserves the Havok-heap storage the console builds the figure's shape and body in.
// NOTE: the port builds the figure as a physics::Body (below), so nothing calls this
// yet; a block from it is released with hk::ReferencedObject::deleteWithTrivialDestructor.
void* AllocateFigureHavokBlock(std::size_t size)
{
    return CountedHavokAllocation::New(size);
}

void* SystemCrackerShipFigureCreateBody(uint32_t filterInfo, float gravityFactor, const char* name)
{
    constexpr float kRadius = 1.5f;
    constexpr uint8_t kFigureQuality = 8;   // NOTE: Havok quality type, meaning not checked
    physics::BodyInfo info;
    info.shape = physics::Shape::MakeCapsule({0.0f, 0.5f, 0.0f, 0.0f}, {0.0f, 4.0f, 0.0f, 0.0f}, kRadius);
    info.motionType = physics::MotionType::Dynamic;
    info.mass = 1.0f;
    info.linearDamping = 0.0f;
    info.angularDamping = 0.0f;
    info.gravityFactor = gravityFactor;
    info.friction = 0.1f;
    info.restitution = 0.4f;
    info.filterInfo = filterInfo;
    info.qualityType = kFigureQuality;
    info.maxAngularVelocity = 0.0f;   // stands upright on its rounded end
    auto* body = new physics::Body(info);
    body->SetLocalCenterOfMass({0.0f, 0.0f, 0.0f, 0.0f});
    body->SetAllowedPenetrationDepth(0.01f);
    body->SetName(name);
    return body;
}

void* SystemCrackerDroneCreateBody(uint32_t filterInfo, float radius, float bottom, float gravityFactor, bool keyframed,
                            const char* name)
{
    constexpr uint8_t kTargetQuality = 8;   // NOTE: Havok quality type, meaning not checked
    physics::BodyInfo info;
    info.shape = physics::Shape::MakeCapsule({0.0f, bottom, 0.0f, 0.0f}, {0.0f, 4.0f, 0.0f, 0.0f}, radius);
    info.motionType = keyframed ? physics::MotionType::Keyframed : physics::MotionType::Dynamic;
    info.mass = 1.0f;
    info.linearDamping = 0.1f;
    info.angularDamping = 0.0f;
    info.gravityFactor = gravityFactor;
    info.restitution = keyframed ? 1.0f : 0.2f;
    info.filterInfo = filterInfo;
    info.qualityType = kTargetQuality;
    info.maxAngularVelocity = 0.0f;   // turned by the target's own heading only
    auto* body = new physics::Body(info);
    body->SetLocalCenterOfMass({0.0f, 0.0f, 0.0f, 0.0f});
    body->SetAllowedPenetrationDepth(0.05f);
    body->SetName(name);
    return body;
}

void* CreateSpherePhantom(float radius, uint32_t filterInfo)
{
    auto* phantom = new physics::Phantom(physics::Shape::MakeSphere(radius), physics::IdentityFrame());
    phantom->SetFilterInfo(filterInfo);
    return phantom;
}

void* CreateBoxPhantom(const ape::Aabb& box, uint32_t filterInfo)
{
    auto* phantom = new physics::Phantom(box);
    phantom->SetFilterInfo(filterInfo);
    return phantom;
}

void PhantomAddToWorld(void* phantom)
{
    if (phantom)
        physics::EnsureWorld().Add(static_cast<physics::WorldObject*>(phantom));
}

void PhantomRemoveFromWorld(void* phantom)
{
    auto* object = static_cast<physics::WorldObject*>(phantom);
    if (object && object->GetWorld())
        object->GetWorld()->Remove(object);
}

bool PhantomInWorld(void* phantom)
{
    return phantom && static_cast<physics::WorldObject*>(phantom)->InWorld();
}

float RigidBodySphereRadius(void* body)
{
    const physics::Body* b = ToBody(body);
    return b && b->GetShape().kind == physics::ShapeKind::Sphere ? b->GetShape().radius : 0.0f;
}

void RigidBodySetMass(void* body, float mass)
{
    if (physics::Body* b = ToBody(body))
        b->SetMass(mass);
}

uint8_t RigidBodyQualityType(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? b->QualityType() : 0;
}

bool RigidBodyHasProperty(void* body, uint32_t key)
{
    physics::Body* b = ToBody(body);
    return b && b->HasProperty(key);
}

void RigidBodySetQualityType(void* body, uint8_t quality)
{
    if (physics::Body* b = ToBody(body))
        b->SetQualityType(quality);
}

void RigidBodySetAngularVelocity(void* body, const ape::Vec3& velocity)
{
    if (physics::Body* b = ToBody(body))
        b->SetAngularVelocity(velocity);
}

// @func 0x00758040 RigidBodyAngularVelocity
ape::Vec3 RigidBodyAngularVelocity(void* body)
{
    physics::Body* b = ToBody(body);
    return b ? b->AngularVelocity() : ape::Vec3{0.0f, 0.0f, 0.0f, 0.0f};
}

void RigidBodySetHalf19A(void* body, float value)
{
    if (physics::Body* b = ToBody(body))
        b->SetMaxLinearVelocity(value);
}

void RigidBodySetProperty(void* body, uint32_t key, uintptr_t value)
{
    if (body)
        static_cast<physics::WorldObject*>(body)->SetProperty(key, value);
}

namespace {

// What a body force action and the world's step object share: the step
// object may be deleted by the world (level teardown) before the game
// releases the action.
struct BodyForceState {
    void* body = nullptr;
    std::function<ape::Vec3()> force;
    physics::World* world = nullptr;      // world the step object is in
    physics::Action* step = nullptr;      // that step object
};

class BodyForceStep : public physics::Action {
public:
    explicit BodyForceStep(std::shared_ptr<BodyForceState> state) : m_state(std::move(state)) {}
    // The console's two action classes (gravity, vtable 0x00B13888; steering,
    // vtable 0x00B138B4) had trivial destructors over hkpUnaryAction's.
    // @func 0x00746B2C PhysicalEntityGravityAction::~PhysicalEntityGravityAction
    // @func 0x007487D8 PhysicalEntityGravityAction::~PhysicalEntityGravityAction (deleting)
    // @func 0x00746B5C PhysicalEntitySteeringAction::~PhysicalEntitySteeringAction
    // @func 0x00748978 PhysicalEntitySteeringAction::~PhysicalEntitySteeringAction (deleting)
    ~BodyForceStep() override
    {
        m_state->world = nullptr;
        m_state->step = nullptr;
    }
    void Apply(physics::World& world, float dt) override
    {
        physics::Body* body = ToBody(m_state->body);
        if (!body || body->GetWorld() != &world || !m_state->force)
            return;
        RigidBodyActivate(m_state->body);
        RigidBodyApplyForce(m_state->body, dt, m_state->force());
    }

    // hkpAction::getPhantoms: these actions touch no phantoms.
    // @func 0x00746CE8 PhysicalEntityAction::getPhantoms
    void GetPhantoms() const {}
    // hkpAction::clone: the actions are tied to their entity and not cloned.
    // @func 0x007487D0 PhysicalEntityGravityAction::clone
    // @func 0x00748970 PhysicalEntitySteeringAction::clone
    BodyForceStep* Clone() const { return nullptr; }

private:
    std::shared_ptr<BodyForceState> m_state;
};

struct BodyForceAction {
    std::shared_ptr<BodyForceState> state;
};

} // namespace

void* CreateBodyForceAction(void* body, std::function<ape::Vec3()> force)
{
    auto* action = new BodyForceAction;
    action->state = std::make_shared<BodyForceState>();
    action->state->body = body;
    action->state->force = std::move(force);
    return action;
}

void PhysicsReleaseAction(void* action)
{
    auto* owned = static_cast<BodyForceAction*>(action);
    if (!owned)
        return;
    if (owned->state->world)
        owned->state->world->RemoveAction(owned->state->step);   // deletes the step object
    delete owned;
}

void PhysicsAddAction(void* action)
{
    auto* owned = static_cast<BodyForceAction*>(action);
    if (!owned || owned->state->world)
        return;
    physics::World& world = physics::EnsureWorld();
    auto* step = new BodyForceStep(owned->state);
    owned->state->world = &world;
    owned->state->step = step;
    world.AddAction(step);
}

void* LaserFieldCreateBody(const ape::Vec3& halfExtents, const ape::Vec3& rotation, const ape::Vec3& offset)
{
    physics::EnsureWorld();
    physics::BodyInfo info;
    info.shape = physics::Shape::MakeBox(halfExtents);
    if (!IsZero(rotation) || !IsZero(offset)) {
        // NOTE: the rotation is taken as Euler angles in radians applied in
        // x, y, z order; the console's conversion is in code the reference
        // cannot decode.
        ape::Matrix34 rx, ry, rz, xy;
        ape::Matrix34RotationX(rotation.x, rx);
        ape::Matrix34RotationY(rotation.y, ry);
        ape::Matrix34RotationZ(rotation.z, rz);
        xy = physics::Concatenate(rx, ry);
        info.shape.offset = physics::Concatenate(xy, rz);
        info.shape.offset.translation = { offset.x, offset.y, offset.z, 0.0f };
        info.shape.hasOffset = true;
    }
    info.motionType = physics::MotionType::Fixed;
    info.filterInfo = physics::MakeFilterInfo(9, 0);
    return new physics::Body(info);
}

// NOTE: the PC world is made on demand, so it always exists.
bool PhysicsWorldExists()
{
    physics::EnsureWorld();
    return true;
}

} // namespace entity
} // namespace sly
