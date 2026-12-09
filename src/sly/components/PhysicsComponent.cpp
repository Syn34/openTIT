// openTIT - <Physics> component (see PhysicsComponent.h).
#include "sly/components/PhysicsComponent.h"

#include "sly/components/ComponentDescs.h"
#include "sly/components/ComponentTuning.h"
#include "sly/entity/PhysicsHooks.h"
#include "sly/components/WallClimb.h"
#include "sly/physics/PhysicsWorld.h"

#include "ape/math/ApeMatrixOps.h"

#include <cfloat>
#include <iterator>

namespace sly {
namespace components {

namespace {

constexpr ape::Vec3 kWorldUp = {0.0f, 1.0f, 0.0f, 0.0f};   // 0x01164B60

ape::Vec3 ToVec3(const float* v)
{
    return {v[0], v[1], v[2], 0.0f};
}

// The owner's wall climb component (mode 6 takes its collision from it).
const WallClimbComponent* WallClimbOf(const entity::Entity* owner)
{
    if (!owner)
        return nullptr;
    return static_cast<const WallClimbComponent*>(owner->GetComponent(0x2C));
}

} // namespace

namespace {

// Collision layer of each <PHYSICS> collision type (0x00F64A48).
constexpr uint32_t kCollisionTypeLayers[] = {8, 9, 0, 0, 0, 0, 0};

} // namespace

// @func 0x00261FE0 PhysicsComponent::PhysicsComponent
// NOTE: the Havok part (one capsule shape per movement mode sized from the
// collision tuning, the hkpCharacterRigidBody, the ground phantom, the
// contact listener and the initial placement through slot 4) is not
// ported: the component starts without a body.
PhysicsComponent::PhysicsComponent(const PhysicsComponentDesc* desc)
    : EntityComponent(desc)
{
    physicsWorldOwner = desc->world;

    input.groundGravityEffect = g_physicsInputGroundGravityEffect;
    input.groundFrictionStatic = g_physicsInputGroundFrictionStatic;
    input.groundFrictionDyn = g_physicsInputGroundFrictionDyn;
    input.airFrictionXZ = g_physicsInputAirFrictionXZ;
    input.airFrictionY = g_physicsInputAirFrictionY;
    input.airRayRange = g_physicsInputAirRayRange;
    input.groundSlopeMax = g_physicsInputGroundSlopeMax;
    input.wallSlopeMin = g_physicsInputWallSlopeMin;
    input.impactDamageScalarObj = g_physicsInputImpactDamageScalarObj;
    input.impactDamageScalarChar = g_physicsInputImpactDamageScalarChar;
    input.impactDamageSpeedMin = g_physicsInputImpactDamageSpeedMin;
    input.impactDamageVelRatioMin = g_physicsInputImpactDamageVelRatioMin;

    // Body off, mode 0, the description's collision type in bits 24-25.
    flags = (desc->field60 & 3u) << 24;
    mass = desc->mass;
    colSize = desc->size;
    colOffset = desc->offset;
    standHeight = desc->size.y;
    position = desc->transform.translation;
    ape::QuatFromMatrix34(rotation, desc->transform);
    if (const physics::World* world = physics::CurrentWorld())
        gravity = {0.0f, world->Gravity(), 0.0f, 0.0f};

    // The owner's collision group keeps its parts from colliding with each
    // other; an owner without one gets a fresh group.
    uint32_t group = owner ? owner->GetRenderId() : 0;
    if (int32_t(group) <= 0) {
        group = entity::PhysicsWorldNewCollisionGroup();
        if (owner)
            owner->SetRenderId(group);
    }
    const uint32_t type = desc->field60 < std::size(kCollisionTypeLayers) ? desc->field60 : 0;
    filterInfo = physics::MakeFilterInfo(kCollisionTypeLayers[type], group);
}

// @func 0x00269348 PhysicsComponent::~PhysicsComponent
// @func 0x002695D8 PhysicsComponent::~PhysicsComponent (deleting)
// @func 0x00269620 PhysicsComponent::~PhysicsComponent (deleting, listener thunk -0x18)
// @func 0x0026966C PhysicsComponent::~PhysicsComponent (listener thunk -0x18)
PhysicsComponent::~PhysicsComponent()
{
    if (body && IsBodyEnabled()) {
        if (physics::World* world = physics::CurrentWorld()) {
            if (body->InWorld())
                world->Remove(body);
            if (groundPhantom && groundPhantom->InWorld())
                world->Remove(groundPhantom);
        }
    }
    flags &= ~kFlag_BodyEnabled;
    // NOTE: the console also takes these bodies off the game world's body
    // list (0x00346698), which is not ported.
    for (physics::Body*& extra : extraBodies) {
        if (!extra)
            continue;
        extra->RemoveContactListener(this);
        extra->RemoveReference();
        extra = nullptr;
    }
    if (groundPhantom) {
        groundPhantom->RemoveReference();
        groundPhantom = nullptr;
    }
}

// @func 0x0026D7B0 PhysicsComponent::SetOption
void PhysicsComponent::SetOption(bool value)
{
    enabled = value;
    if (value)
        return;
    const uint32_t mode = flags & kFlag_ModeMask;
    ResetState();
    flags = (flags & ~kFlag_ModeMask) | mode;
}

// @func 0x00260C14 PhysicsComponent::SetBodyEnabled
void PhysicsComponent::SetBodyEnabled(bool enable)
{
    if (body && enable != IsBodyEnabled()) {
        // NOTE: the console takes the world from the object at +0x1C.
        if (physics::World* world = physics::CurrentWorld()) {
            if (enable) {
                if (groundPhantom)
                    world->Add(groundPhantom);
                world->Add(body);
            } else {
                if (body->InWorld())
                    world->Remove(body);
                if (groundPhantom && groundPhantom->InWorld())
                    world->Remove(groundPhantom);
            }
        }
    }
    flags = enable ? (flags | kFlag_BodyEnabled) : (flags & ~kFlag_BodyEnabled);
}

// @func 0x00261328 PhysicsComponent::SetMovementMode
// Crawling and playing dead use bodies of their own (the component's extra
// bodies 2 and 1): the body leaves the world, is swapped, takes the
// standing height of the mode's capsule and goes back in; returning to the
// ground or the air from them brings the standing body back. Entering the
// air also sets input flag bit 29. The vertical speed, flag bits 26-27 and
// input flag bit 30 are reset. Without a body only the mode bits change.
// NOTE: after a swap the console re-places the new body at the character's
// frame (0x00260D70, Havok character body setup), not ported; the PC's
// extra bodies are never created.
void PhysicsComponent::SetMovementMode(uint32_t mode)
{
    if (body) {
        const auto swapBody = [this](physics::Body* newBody, float height) {
            SetBodyEnabled(false);
            body = newBody;
            standHeight = height;
            SetBodyEnabled(true);
        };
        switch (mode) {
        case kPhysMode_PlayDead:
            // NOTE: the console reads the second component of the tuning
            // here and the first for crawling.
            swapBody(extraBodies[2], g_characterMoveGroundPlayDeadColSize.Get()[1]);
            break;
        case kPhysMode_Crawl:
            swapBody(extraBodies[1], g_characterMoveGroundCrawlColSize.Get()[0]);
            break;
        case kPhysMode_Air:
        case kPhysMode_Ground: {
            if (mode == kPhysMode_Air)
                input.flags |= 0x20000000u;
            const uint32_t current = MovementMode();
            if (current == kPhysMode_Crawl || current == kPhysMode_PlayDead)
                swapBody(extraBodies[0], colSize.y);
            break;
        }
        default:
            break;
        }
        SetBodyEnabled(mode != kPhysMode_None);
    }
    flags = (flags & ~(kFlag_ModeMask | 0x0C000000u)) | ((mode & 7u) << 28);
    verticalSpeed = 0.0f;
    input.flags &= ~0x40000000u;
}

// @func 0x0026A42C PhysicsComponent::CollisionSize
ape::Vec3 PhysicsComponent::CollisionSize() const
{
    switch (MovementMode()) {
    case kPhysMode_Crawl:
        return ToVec3(g_characterMoveGroundCrawlColSize.Get());
    case kPhysMode_PlayDead:
        return ToVec3(g_characterMoveGroundPlayDeadColSize.Get());
    case kPhysMode_WallClimb:
        if (const WallClimbComponent* climb = WallClimbOf(owner))
            return climb->offset30;
        return colSize;
    default:
        return colSize;
    }
}

// @func 0x0026D8F4 PhysicsComponent::CollisionOffset
ape::Vec3 PhysicsComponent::CollisionOffset() const
{
    switch (MovementMode()) {
    case kPhysMode_Crawl:
        return ToVec3(g_characterMoveGroundCrawlColOffset.Get());
    case kPhysMode_WallClimb:
        if (const WallClimbComponent* climb = WallClimbOf(owner))
            return climb->offset40;
        return colOffset;
    default:
        return colOffset;
    }
}

// @func 0x0026A540 PhysicsComponent::BodyCenter
ape::Vec3 PhysicsComponent::BodyCenter() const
{
    ape::Vec3 center = position;
    if (body) {
        const float height = CollisionSize().y;
        center.x += supportOffset.x * height;
        center.y += supportOffset.y * height;
        center.z += supportOffset.z * height;
    }
    return center;
}

// @func 0x0026D824 PhysicsComponent::GroundNormal
ape::Vec3 PhysicsComponent::GroundNormal() const
{
    if (hasGround)
        return {groundNormal.x, groundNormal.y, groundNormal.z, 0.0f};
    return kWorldUp;
}

// @func 0x0026D880 PhysicsComponent::HeightAboveGround
float PhysicsComponent::HeightAboveGround() const
{
    switch (MovementMode()) {
    case kPhysMode_Ground:
    case kPhysMode_Crawl:
    case kPhysMode_PlayDead:
        return 0.0f;
    default:
        break;
    }
    if (hasGround)
        return position.y - groundPoint.y;
    return verticalSpeed > 0.0f ? FLT_MAX : -1.0f;
}

// @func 0x0026D9D4 PhysicsComponent::StopMotion
void PhysicsComponent::StopMotion()
{
    velocity = {0.0f, 0.0f, 0.0f, 0.0f};
    field_260 = velocity;
    field_250 = field_260;
}

// @func 0x0074C394 PhysicsComponent::ScaledGravity
ape::Vec3 PhysicsComponent::ScaledGravity() const
{
    const float scalar = g_physicsGravityScalar;
    return {gravity.x * scalar * gravityFactor, gravity.y * scalar * gravityFactor,
            gravity.z * scalar * gravityFactor, 0.0f};
}

// @func 0x0026EEB4 PhysicsComponent::OnBodyContact
// @func 0x0026EFA4 PhysicsComponent::OnBodyContact (listener thunk, -0x18)
void PhysicsComponent::OnBodyContact(const physics::ContactPointEvent& event)
{
    physics::Body* other = event.bodies[0] == body ? event.bodies[1] : event.bodies[0];
    if (other && (other->IsKeyframed() || other->IsStatic()))
        NotifyOwnerTouchedStaticBody(owner, other);
}

// @func 0x0026EFCC PhysicsComponent::Slot18
// @func 0x0026EFD0 PhysicsComponent::Slot18 (listener base slot 28)
void PhysicsComponent::Slot18() {}

// NOTE: the owner's slot 96 belongs to the entity classes; until it is
// declared there the report goes nowhere.
void NotifyOwnerTouchedStaticBody(entity::Entity* owner, physics::Body* other)
{
    (void)owner;
    (void)other;
}

} // namespace components
} // namespace sly
