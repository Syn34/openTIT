// openTIT - <SimplePhysics> component (0x00256FD0, 0x002BBC18-0x002BC1E0).
#include "sly/components/SimplePhysics.h"
#include "ape/core/ApeString.h"

#include "middleware/havok/hkCharacterControllers.h"
#include "sly/physics/PhysicsWorld.h"

namespace sly {
namespace components {

namespace {

constexpr uint32_t kPhantomLayer = 9;                   // character proxy layer
// User properties marking the phantom as an entity's (see objects/ObjectsHooks.h).
constexpr uint32_t kProp_OwnerType = ape::NameHash("OwnerType");
constexpr uint32_t kProp_OwnerPtr = ape::NameHash("OwnerPtr");
constexpr uint32_t kOwnerType_Entity = ape::NameHash("Entity");

// Puts the phantom in its world or takes it out.
void SetPhantomInWorld(physics::World* world, physics::Phantom* phantom, bool inWorld)
{
    if (!world || !phantom)
        return;
    if (inWorld)
        world->Add(phantom);
    else
        world->Remove(phantom);
}

} // namespace

// @func 0x00256FD0 SimplePhysicsComponent::SimplePhysicsComponent
// A vertical capsule (radius, total height) centred on the owner, as a shape phantom
// in its own collision group on layer 9, driven by an hk::CharacterProxy.
SimplePhysicsComponent::SimplePhysicsComponent(const SimplePhysicsComponentDesc* desc)
    : EntityComponent(desc)
{
    flags = desc->startEnabled ? kFlag_Enabled : 0u;
    radius = desc->radius;
    height = desc->height;
    mass = desc->mass;

    const ape::Matrix34& ownerTransform = owner->transform;
    position = ownerTransform.translation;
    position.pad = 0.0f;
    world = &physics::EnsureWorld();

    // Capsule segment from (0, h - r, 0) to (0, r - h, 0).
    const float halfSegment = height - radius;
    const physics::Shape capsule = physics::Shape::MakeCapsule({0.0f, halfSegment, 0.0f, 0.0f},
                                                               {0.0f, -halfSegment, 0.0f, 0.0f}, radius);
    ape::Matrix34 phantomTransform = ownerTransform;
    phantomTransform.xAxis.pad = phantomTransform.yAxis.pad = phantomTransform.zAxis.pad = 0.0f;
    phantomTransform.translation.pad = 0.0f;
    auto* phantom = new physics::Phantom(capsule, phantomTransform);
    phantom->SetFilterInfo(physics::CalcFilterInfo(kPhantomLayer, world->NewCollisionGroup(), 0, 0));

    hk::CharacterProxyCinfo info;
    info.position = position;
    info.velocity = {};
    info.dynamicFriction = 1.0f;
    info.staticFriction = 0.0f;
    info.keepContactTolerance = 0.05f;
    info.up = {0.0f, 1.0f, 0.0f, 0.0f};   // NOTE: the console reads the game's up vector (0x01164B60)
    info.extraUpStaticFriction = 0.0f;
    info.extraDownStaticFriction = 0.0f;
    info.shapePhantom = phantom;
    info.keepDistance = 0.0f;
    info.contactAngleSensitivity = 10.0f;
    info.userPlanes = 4;
    info.maxCharacterSpeedForSolver = 10.0f;
    info.characterStrength = 10.0f;
    info.characterMass = mass;
    info.maxSlope = 0.6981317f;            // 40 degrees
    info.penetrationRecoverySpeed = 1.0f;
    info.maxCastIterations = 10;
    info.refreshManifoldInCheckSupport = true;
    proxy = new hk::CharacterProxy(info);

    phantom->SetName(owner->GetDebugName());
    phantom->SetProperty(kProp_OwnerType, kOwnerType_Entity);
    phantom->SetProperty(kProp_OwnerPtr, reinterpret_cast<uintptr_t>(owner));

    ResetState();
}

// @func 0x002BBC18 SimplePhysicsComponent::~SimplePhysicsComponent
// @func 0x002BBD90 SimplePhysicsComponent::~SimplePhysicsComponent (deleting)
SimplePhysicsComponent::~SimplePhysicsComponent()
{
    if (!proxy)
        return;
    physics::Phantom* phantom = proxy->getShapePhantom();
    if (world) {
        if (phantom->InWorld())
            world->Remove(phantom);
        phantom->RemoveReference();
    }
    proxy->removeReference();
    proxy = nullptr;
}

// @func 0x002BC128 SimplePhysicsComponent::ResetState
void SimplePhysicsComponent::ResetState()
{
    const bool enabled = (flags & kFlag_Enabled) != 0;
    if (((flags & kFlag_InWorld) != 0) == enabled)
        return;
    flags = enabled ? (flags | kFlag_InWorld) : (flags & ~kFlag_InWorld);
    if (proxy)
        SetPhantomInWorld(world, proxy->getShapePhantom(), enabled);
}

// @func 0x002BBE20 SimplePhysicsComponent::Update
void SimplePhysicsComponent::Update(float dt)
{
    if (!(flags & kFlag_InWorld) || dt < 1e-5f || !world)
        return;
    const ape::Matrix34& transform = owner->transform;
    position = transform.translation;
    position.pad = 0.0f;
    proxy->setPosition(position);
    // The phantom takes the owner's rotation and position (w lanes cleared).
    ape::Matrix34 phantomTransform = transform;
    phantomTransform.xAxis.pad = phantomTransform.yAxis.pad = phantomTransform.zAxis.pad = 0.0f;
    phantomTransform.translation.pad = 0.0f;
    proxy->getShapePhantom()->SetTransform(phantomTransform);
}

// @func 0x002BC124 SimplePhysicsComponent::PostUpdate
void SimplePhysicsComponent::PostUpdate(float) {}

// @func 0x002BC1D4 SimplePhysicsComponent::RenderInstance
void SimplePhysicsComponent::RenderInstance() {}

// @func 0x002BC1E0 SimplePhysicsComponent::CenterOffset
ape::Vec3 SimplePhysicsComponent::CenterOffset() const
{
    return {0.0f, height * 0.5f, 0.0f, 0.0f};
}

} // namespace components
} // namespace sly
