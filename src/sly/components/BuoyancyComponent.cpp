// openTIT - <Buoyancy> component (see BuoyancyComponent.h).
#include "sly/components/BuoyancyComponent.h"

#include "sly/components/ComponentHooks.h"
#include "sly/entity/PhysicsHooks.h"

#include "ape/anim/ApeAnimScript.h"
#include "ape/math/ApeMatrixOps.h"
#include "ape/world/ApeObj.h"

namespace sly {
namespace components {

namespace {

// The description's angles are degrees, converted with the console's pi.
constexpr float kDegToRadCoarse = 3.1415f / 180.0f;

constexpr uint32_t kEntityTypeBit2 = 0x4u;

} // namespace

// @func 0x00256B60 BuoyancyComponent::BuoyancyComponent
BuoyancyComponent::BuoyancyComponent(const BuoyancyComponentDesc* desc)
    : EntityComponent(desc),
      maxDepth(desc->maxDepth),
      floatSpeed(desc->floatSpeed),
      sinkSpeed(desc->sinkSpeed),
      periodA(desc->value20),
      periodC(desc->value24),
      periodB(desc->value28),
      angle44(desc->value3C * kDegToRadCoarse),
      value48(desc->value40),
      angle4C(desc->value44 * kDegToRadCoarse),
      tiltSpeed(desc->tiltSpeed),
      value54(desc->value4C),
      maxRotation{desc->maxRotationX * kDegToRadCoarse, desc->maxRotationY * kDegToRadCoarse,
                  desc->maxRotationZ * kDegToRadCoarse, 0.0f},
      contactInterval(desc->contactInterval)
{
    if (ape::ApeAnimScriptLibrary* library = ape::ApeAnimScriptLibrary::Get(0))
        contactScript = library->FindScript(desc->contactScript);
}

// @func 0x002AD2A4 BuoyancyComponent::~BuoyancyComponent
// @func 0x002AD438 BuoyancyComponent::~BuoyancyComponent (deleting)
// @func 0x002AD4CC BuoyancyComponent::~BuoyancyComponent (thunk, +0x18)
// @func 0x002AD480 BuoyancyComponent::~BuoyancyComponent (deleting thunk, +0x18)
BuoyancyComponent::~BuoyancyComponent()
{
    BuoyancyComponent::ResetState();
}

void* BuoyancyComponent::OwnerBody() const
{
    return owner ? static_cast<void*>(owner->GetRenderObject()) : nullptr;
}

// @func 0x002AD030 BuoyancyComponent::ResetState
void BuoyancyComponent::ResetState()
{
    contacts.Clear();
    contactCounts.Clear();
    previousContacts.Clear();
    restPoseFromNode = false;
    void* body = OwnerBody();
    if (!body || !entity::RigidBodyInWorld(body))
        return;
    field_E0 = {};
    field_C0 = {};
    field_B0 = {};
    field_A0 = {};
    field_90 = {};
    if (listening) {
        entity::RigidBodyRemoveContactListener(body, static_cast<entity::EntityInterface17C*>(this));
        listening = false;
    }
    RigidBodySetPositionAndRotation(body, restPosition, restRotation);
}

// @func 0x002AE7F8 BuoyancyComponent::OnOwnerSpawned
void BuoyancyComponent::OnOwnerSpawned(entity::Entity* newOwner)
{
    if (newOwner && (newOwner->typeBits[0] & kEntityTypeBit2))
        EntityTypeBit2MarkFloating(newOwner);
    contacts.Clear();
    contactCounts.Clear();
    previousContacts.Clear();

    if (void* ownBody = newOwner ? static_cast<void*>(newOwner->GetRenderObject()) : nullptr) {
        (void)ownBody;
        void* body = OwnerBody();
        entity::RigidBodyAddContactListener(body, static_cast<entity::EntityInterface17C*>(this));
        listening = true;
        RigidBodyClearHalf1FE(body);
        entity::RigidBodySetMotionType(body, entity::kMotionType_Keyframed);
        entity::RigidBodyClearHalfA6(body);
        // NOTE: the console also reads the body's construction info into a
        // local and does not use it.
        if (ape::world::ApeObj* object = newOwner->object) {
            const ape::Matrix34& world = object->GetWorld();
            restPosition = {world.translation.x, world.translation.y, world.translation.z, 0.0f};
            ape::QuatFromMatrix34(restRotation, world);
        }
        // Random phases for the three motion periods.
        if (periodA != 0.0f)
            phaseA = (1.0f / periodA) * ape::RandomUnit(ape::g_gameRandom);
        if (periodB != 0.0f)
            phaseB = (1.0f / periodB) * ape::RandomUnit(ape::g_gameRandom);
        if (periodC != 0.0f)
            phaseC = (1.0f / periodC) * ape::RandomUnit(ape::g_gameRandom);
    }

    // The first time the object has a render node, its pose there is the
    // rest pose. NOTE: the console reads the render node's matrix; the port
    // reads the object's world matrix right after updating it, which is the
    // matrix the node is fed with.
    ape::world::ApeObj* object = owner ? owner->object : nullptr;
    if (!restPoseFromNode && object) {
        object->UpdateWorld(false, false);
        if (object->GetRenderNode()) {
            restPoseFromNode = true;
            const ape::Matrix34& world = object->GetWorld();
            restPosition = {world.translation.x, world.translation.y, world.translation.z, 0.0f};
            ape::QuatFromMatrix34(restRotation, world);
            RenderNodeBoundsSetFlag20(object);
            field_140 = true;
        }
    }
}

// TODO(0x002AD528 BuoyancyComponent::Update)
void BuoyancyComponent::Update(float dt) { (void)dt; }

// @func 0x002AEE58 BuoyancyComponent::OnContactAdded
// @func 0x002AF09C BuoyancyComponent::OnContactAdded (thunk, +0x18)
void BuoyancyComponent::OnContactAdded(const void* event)
{
    if (contacts.Count() > kMaxContacts)
        return;
    void* ownBody = OwnerBody();
    void* other = entity::ContactEventBody(event, 0);
    if (other == ownBody)
        other = entity::ContactEventBody(event, 1);
    if (!other || !entity::RigidBodyOwner(other))
        return;
    for (uint32_t i = 0; i < contacts.Count(); ++i) {
        if (contacts[i] == other) {
            ++contactCounts[i];
            return;
        }
    }
    contacts.PushBack(other);
    contactCounts.PushBack(1);
    for (void* body : previousContacts) {
        if (body == other)
            return;
    }
    contactsChanged = true;
}

// @func 0x002AEC9C BuoyancyComponent::OnContactRemoved
// @func 0x002AEE28 BuoyancyComponent::OnContactRemoved (thunk, +0x18)
void BuoyancyComponent::OnContactRemoved(const void* event)
{
    void* ownBody = OwnerBody();
    void* other = ContactRemovedEventBody(event, 0);
    if (other == ownBody)
        other = ContactRemovedEventBody(event, 1);
    if (!other)
        return;
    for (uint32_t i = 0; i < contacts.Count(); ++i) {
        if (contacts[i] != other)
            continue;
        if (--contactCounts[i] != 0)
            return;
        contacts.RemoveAtSwap(i);
        contactCounts.RemoveAtSwap(i);
        return;
    }
}

} // namespace components
} // namespace sly
