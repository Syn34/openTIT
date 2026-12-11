// Teardown of hkpTriggerVolume, hkpCharacterProxy and hkpCharacterRigidBody; see
// hkCharacterControllers.h.
#include "middleware/havok/hkCharacterControllers.h"
#include "middleware/havok/hkWorldListeners.h"
#include "middleware/havok/hkWorldExtension.h"

#include "middleware/havok/hkMemory.h"
#include "sly/physics/PhysicsWorld.h"

#include <unordered_map>

namespace hk {

// --- hkpTriggerVolume ------------------------------------------------------------------

// Unmarks and stops listening to the trigger body, then drops the references held by
// the overlap list and the pending event queue.
// @func 0x009D9520 hkpTriggerVolume::~hkpTriggerVolume
TriggerVolume::~TriggerVolume()
{
    if (m_triggerBody) {
        m_triggerBody->RemoveProperty(kPropertyCharacterRigidBody);
        m_triggerBody->RemoveProperty(kPropertyTriggerVolume);
        m_triggerBody->RemoveEntityListener(static_cast<const EntityListener*>(this));
        m_triggerBody->RemoveContactListener(static_cast<const ContactListener*>(this));
    }
    for (sly::physics::Body* body : m_overlappingBodies)
        body->RemoveReference();
    for (EventInfo& event : m_eventQueue)
        event.body->RemoveReference();
    m_eventQueue.clearAndDeallocate();
    m_overlappingBodies.clearAndDeallocate();
}

void TriggerVolume::destroy(TriggerVolume* volume) { volume->~TriggerVolume(); }

namespace {
// hkpEntity::m_uid stand-in: a stable number per body, given on first use.
std::uint32_t bodyUid(const sly::physics::Body* body)
{
    static std::unordered_map<const sly::physics::Body*, std::uint32_t> uids;
    const auto it = uids.find(body);
    if (it != uids.end())
        return it->second;
    const std::uint32_t uid = std::uint32_t(uids.size()) + 1;
    uids.emplace(body, uid);
    return uid;
}
} // namespace

void TriggerVolume::queueEvent(sly::physics::Body* body, Operation operation)
{
    EventInfo info;
    info.sortValue = (std::uint64_t(bodyUid(body)) << 32) | m_sequenceNumber++;
    info.body = body;
    info.operation = operation;
    m_eventQueue.pushBack(info);
    body->AddReference();
}

// The new contact's constraint is switched off, then the other body's arrival is queued.
// @func 0x009D8EF4 hkpTriggerVolume::collisionAddedCallback
void TriggerVolume::collisionAddedCallback(const CollisionEvent& event)
{
    ConstraintInstance* instance = event.m_contactMgr->getConstraintInstance();
    ResponseModifier::disableConstraint(instance->owner, *instance);
    queueEvent(event.otherBody(), AddedOp);
}

// @func 0x009D8EEC hkpTriggerVolume::collisionAddedCallback (thunk via contact listener)
void TriggerVolume::collisionAddedCallbackFromBase(ContactListener* base, const CollisionEvent& event)
{
    static_cast<TriggerVolume*>(base)->collisionAddedCallback(event);
}

// @func 0x009D8E10 hkpTriggerVolume::collisionRemovedCallback
void TriggerVolume::collisionRemovedCallback(const CollisionEvent& event)
{
    queueEvent(event.otherBody(), RemovedOp);
}

// The contact is switched off; a TOI becomes a TOI event, a new manifold point a
// contact event.
// @func 0x009D9010 hkpTriggerVolume::contactPointCallback
void TriggerVolume::contactPointCallback(const ContactPointEvent& event)
{
    event.m_contactPointProperties->m_flags |= ContactPointProperties::kContactIsDisabled;
    if (event.m_type == ContactPointEvent::TypeToi)
        queueEvent(event.otherBody(), ToiOp);
    else if (event.m_type == ContactPointEvent::TypeExpandManifold)
        queueEvent(event.otherBody(), ContactOp);
}

// @func 0x009D8E08 hkpTriggerVolume::collisionRemovedCallback (thunk via contact listener)
void TriggerVolume::collisionRemovedCallbackFromBase(ContactListener* base, const CollisionEvent& event)
{
    static_cast<TriggerVolume*>(base)->collisionRemovedCallback(event);
}

// @func 0x009D9008 hkpTriggerVolume::contactPointCallback (thunk via contact listener)
void TriggerVolume::contactPointCallbackFromBase(ContactListener* base, const ContactPointEvent& event)
{
    static_cast<TriggerVolume*>(base)->contactPointCallback(event);
}

// @func 0x009D9174 hkpTriggerVolume::entityAddedCallback
void TriggerVolume::entityAddedCallback(sly::physics::Body* entity)
{
    sly::physics::World* world = entity->GetWorld();
    addWorldPostSimulationListener(world, this);
    CollisionCallbackUtil::require(world);
}

void TriggerVolume::detachFromWorld(sly::physics::World* world)
{
    removeWorldPostSimulationListener(world, this);
    CollisionCallbackUtil::release(world);

    for (sly::physics::Body* body : m_overlappingBodies) {
        triggerEventCallback(body, TriggerBodyLeftEvent);
        body->RemoveReference();
    }
    for (EventInfo& event : m_eventQueue)
        event.body->RemoveReference();
    m_eventQueue.clearAndDeallocate();
    m_overlappingBodies.clearAndDeallocate();
}

// @func 0x009DA730 hkpTriggerVolume::entityRemovedCallback
void TriggerVolume::entityRemovedCallback(sly::physics::Body*)
{
    detachFromWorld(m_triggerBody->GetWorld());
}

// @func 0x009DA550 hkpTriggerVolume::entityDeletedCallback
void TriggerVolume::entityDeletedCallback(sly::physics::Body* entity)
{
    if (sly::physics::World* world = m_triggerBody->GetWorld())
        detachFromWorld(world);
    entity->RemoveEntityListener(static_cast<const EntityListener*>(this));
    entity->RemoveContactListener(static_cast<const ContactListener*>(this));
    m_triggerBody = nullptr;
    removeReference();
}

// @func 0x009D916C hkpTriggerVolume::entityAddedCallback (thunk via entity listener)
void TriggerVolume::entityAddedCallbackFromBase(EntityListener* base, sly::physics::Body* entity)
{
    static_cast<TriggerVolume*>(base)->entityAddedCallback(entity);
}

// @func 0x009DA728 hkpTriggerVolume::entityRemovedCallback (thunk via entity listener)
void TriggerVolume::entityRemovedCallbackFromBase(EntityListener* base, sly::physics::Body* entity)
{
    static_cast<TriggerVolume*>(base)->entityRemovedCallback(entity);
}

// @func 0x009DA548 hkpTriggerVolume::entityDeletedCallback (thunk via entity listener)
void TriggerVolume::entityDeletedCallbackFromBase(EntityListener* base, sly::physics::Body* entity)
{
    static_cast<TriggerVolume*>(base)->entityDeletedCallback(entity);
}

// @func 0x009D92D8 hkpTriggerVolume::~hkpTriggerVolume (deleting)
void TriggerVolume::destroyAndFree(TriggerVolume* volume)
{
    const int size = volume->m_memSizeAndFlags;
    volume->~TriggerVolume();
    MemoryRouter::getInstance().heap().blockFree(volume, size);
}

// @func 0x009D9518 hkpTriggerVolume::~hkpTriggerVolume (thunk via contact listener)
void TriggerVolume::destroyFromBase(ContactListener* base) { destroy(static_cast<TriggerVolume*>(base)); }
// @func 0x009D9510 hkpTriggerVolume::~hkpTriggerVolume (thunk via world post-simulation listener)
void TriggerVolume::destroyFromBase(WorldPostSimulationListener* base) { destroy(static_cast<TriggerVolume*>(base)); }
// @func 0x009D9508 hkpTriggerVolume::~hkpTriggerVolume (thunk via entity listener)
void TriggerVolume::destroyFromBase(EntityListener* base) { destroy(static_cast<TriggerVolume*>(base)); }
// @func 0x009D92D0 hkpTriggerVolume::~hkpTriggerVolume (deleting, thunk via contact listener)
void TriggerVolume::destroyAndFreeFromBase(ContactListener* base) { destroyAndFree(static_cast<TriggerVolume*>(base)); }
// @func 0x009D92C8 hkpTriggerVolume::~hkpTriggerVolume (deleting, thunk via world post-simulation listener)
void TriggerVolume::destroyAndFreeFromBase(WorldPostSimulationListener* base) { destroyAndFree(static_cast<TriggerVolume*>(base)); }
// @func 0x009D92C0 hkpTriggerVolume::~hkpTriggerVolume (deleting, thunk via entity listener)
void TriggerVolume::destroyAndFreeFromBase(EntityListener* base) { destroyAndFree(static_cast<TriggerVolume*>(base)); }

// --- hkpCharacterProxy -----------------------------------------------------------------

// Stops listening to every body, phantom and trigger body it registered with, unmarks
// and releases its shape phantom, then frees its lists.
// @func 0x009CF078 hkpCharacterProxy::~hkpCharacterProxy
CharacterProxy::~CharacterProxy()
{
    const EntityListener* entityKey = this;
    const PhantomListener* phantomKey = this;

    for (sly::physics::Body* body : m_bodies)
        body->RemoveEntityListener(entityKey);
    for (sly::physics::Phantom* phantom : m_phantoms)
        phantom->RemoveListener(phantomKey);
    for (TriggerVolume* volume : m_overlappingTriggerVolumes)
        volume->triggerBody()->RemoveEntityListener(entityKey);

    m_shapePhantom->RemoveProperty(kPropertyCharacterProxy);
    m_shapePhantom->RemoveReference();

    m_listeners.clearAndDeallocate();
    m_overlappingTriggerVolumes.clearAndDeallocate();
    m_phantoms.clearAndDeallocate();
    m_bodies.clearAndDeallocate();
    m_manifold.clearAndDeallocate();
}

void CharacterProxy::destroy(CharacterProxy* proxy) { proxy->~CharacterProxy(); }

// @func 0x009CF620 hkpCharacterProxy::~hkpCharacterProxy (deleting)
void CharacterProxy::destroyAndFree(CharacterProxy* proxy)
{
    const int size = proxy->m_memSizeAndFlags;
    proxy->~CharacterProxy();
    MemoryRouter::getInstance().heap().blockFree(proxy, size);
}

// @func 0x009CF070 hkpCharacterProxy::~hkpCharacterProxy (thunk via entity listener)
void CharacterProxy::destroyFromBase(EntityListener* base) { destroy(static_cast<CharacterProxy*>(base)); }
// @func 0x009CF068 hkpCharacterProxy::~hkpCharacterProxy (thunk via phantom listener)
void CharacterProxy::destroyFromBase(PhantomListener* base) { destroy(static_cast<CharacterProxy*>(base)); }
// @func 0x009CF618 hkpCharacterProxy::~hkpCharacterProxy (deleting, thunk via entity listener)
void CharacterProxy::destroyAndFreeFromBase(EntityListener* base) { destroyAndFree(static_cast<CharacterProxy*>(base)); }
// @func 0x009CF610 hkpCharacterProxy::~hkpCharacterProxy (deleting, thunk via phantom listener)
void CharacterProxy::destroyAndFreeFromBase(PhantomListener* base) { destroyAndFree(static_cast<CharacterProxy*>(base)); }

// --- hkpCharacterRigidBody -------------------------------------------------------------

// @func 0x009D1A48 hkpCharacterRigidBody::entityAddedCallback
void CharacterRigidBody::entityAddedCallback(sly::physics::Body* entity)
{
    addReference();
    if (m_listener)
        addWorldPostSimulationListener(entity->GetWorld(), this);
}

// @func 0x009D19E8 hkpCharacterRigidBody::entityRemovedCallback
void CharacterRigidBody::entityRemovedCallback(sly::physics::Body* entity)
{
    if (m_listener)
        removeWorldPostSimulationListener(entity->GetWorld(), this);
    removeReference();
}

// @func 0x009D1A40 hkpCharacterRigidBody::entityAddedCallback (thunk via entity listener)
void CharacterRigidBody::entityAddedCallbackFromBase(EntityListener* base, sly::physics::Body* entity)
{
    static_cast<CharacterRigidBody*>(base)->entityAddedCallback(entity);
}

// @func 0x009D19E0 hkpCharacterRigidBody::entityRemovedCallback (thunk via entity listener)
void CharacterRigidBody::entityRemovedCallbackFromBase(EntityListener* base, sly::physics::Body* entity)
{
    static_cast<CharacterRigidBody*>(base)->entityRemovedCallback(entity);
}

// Releases the user listener, detaches from and unmarks the character's body, drops the
// body reference and frees the support contact list.
// @func 0x009D20D8 hkpCharacterRigidBody::~hkpCharacterRigidBody
CharacterRigidBody::~CharacterRigidBody()
{
    if (m_listener)
        m_listener->removeReference();
    m_character->RemoveEntityListener(static_cast<const EntityListener*>(this));
    m_character->RemoveProperty(kPropertyCharacterRigidBody);
    m_character->RemoveReference();
    m_verticalContactPoints.clearAndDeallocate();
}

void CharacterRigidBody::destroy(CharacterRigidBody* character) { character->~CharacterRigidBody(); }

// @func 0x009D220C hkpCharacterRigidBody::~hkpCharacterRigidBody (deleting)
void CharacterRigidBody::destroyAndFree(CharacterRigidBody* character)
{
    const int size = character->m_memSizeAndFlags;
    character->~CharacterRigidBody();
    MemoryRouter::getInstance().heap().blockFree(character, size);
}

// @func 0x009D20D0 hkpCharacterRigidBody::~hkpCharacterRigidBody (thunk via entity listener)
void CharacterRigidBody::destroyFromBase(EntityListener* base) { destroy(static_cast<CharacterRigidBody*>(base)); }
// @func 0x009D20C8 hkpCharacterRigidBody::~hkpCharacterRigidBody (thunk via world post-simulation listener)
void CharacterRigidBody::destroyFromBase(WorldPostSimulationListener* base) { destroy(static_cast<CharacterRigidBody*>(base)); }
// @func 0x009D2204 hkpCharacterRigidBody::~hkpCharacterRigidBody (deleting, thunk via entity listener)
void CharacterRigidBody::destroyAndFreeFromBase(EntityListener* base) { destroyAndFree(static_cast<CharacterRigidBody*>(base)); }
// @func 0x009D21FC hkpCharacterRigidBody::~hkpCharacterRigidBody (deleting, thunk via world post-simulation listener)
void CharacterRigidBody::destroyAndFreeFromBase(WorldPostSimulationListener* base) { destroyAndFree(static_cast<CharacterRigidBody*>(base)); }

// @func 0x009D19D0 hkpCharacterRigidBody::getPosition
const ape::Vec3& CharacterRigidBody::getPosition() const { return m_character->Position(); }

// @func 0x009D1AB0 hkpCharacterRigidBody::getLinearVelocity
const ape::Vec3& CharacterRigidBody::getLinearVelocity() const { return m_character->LinearVelocity(); }

// @func 0x009D1AC0 hkpCharacterRigidBody::getAngularVelocity
const ape::Vec3& CharacterRigidBody::getAngularVelocity() const { return m_character->AngularVelocity(); }

// @func 0x009D1980 hkpCharacterRigidBody::postSimulationCallback
void CharacterRigidBody::postSimulationCallback(void* world) { m_listener->characterCallback(world, this); }

// @func 0x009D1978 hkpCharacterRigidBody::postSimulationCallback (thunk via world post-simulation listener)
void CharacterRigidBody::postSimulationCallbackFromBase(WorldPostSimulationListener* base, void* world)
{
    static_cast<CharacterRigidBody*>(base)->postSimulationCallback(world);
}

} // namespace hk
