// openTIT - <Physics> component (see PhysicsComponent.h).
#include "sly/components/PhysicsComponent.h"

#include "sly/components/ComponentTuning.h"
#include "sly/components/WallClimb.h"
#include "sly/physics/PhysicsWorld.h"

#include <cfloat>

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
