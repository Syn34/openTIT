// Teardown of hkpTriggerVolume, hkpCharacterProxy and hkpCharacterRigidBody; see
// hkCharacterControllers.h.
#include "middleware/havok/hkCharacterControllers.h"

#include "middleware/havok/hkMemory.h"
#include "sly/physics/PhysicsWorld.h"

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
