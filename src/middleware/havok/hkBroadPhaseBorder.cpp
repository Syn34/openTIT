// hkpBroadPhaseBorder teardown; see hkBroadPhaseBorder.h.
#include "middleware/havok/hkBroadPhaseBorder.h"

#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkWorldListeners.h"
#include "sly/physics/PhysicsWorld.h"

#include <algorithm>

namespace hk {

// Drops the six border phantoms, then frees the list of exiting entities.
// @func 0x00940D88 hkpBroadPhaseBorder::~hkpBroadPhaseBorder
// @func 0x00940F24 hkpBroadPhaseBorder::~hkpBroadPhaseBorder (base object copy)
BroadPhaseBorder::~BroadPhaseBorder()
{
    for (const ReferencedObject*& phantom : m_phantoms) {
        if (phantom) {
            phantom->removeReference();
            phantom = nullptr;
        }
    }
    m_entitiesExitingBroadPhase.clearAndDeallocate();
}

void BroadPhaseBorder::destroy(BroadPhaseBorder* border) { border->~BroadPhaseBorder(); }

// @func 0x00940B8C hkpBroadPhaseBorder::~hkpBroadPhaseBorder (deleting)
void BroadPhaseBorder::destroyAndFree(BroadPhaseBorder* border)
{
    const int size = border->m_memSizeAndFlags;
    border->~BroadPhaseBorder();
    MemoryRouter::getInstance().heap().blockFree(border, size);
}

// @func 0x00940D80 hkpBroadPhaseBorder::~hkpBroadPhaseBorder (thunk via world deletion listener)
void BroadPhaseBorder::destroyFromBase(WorldDeletionListener* base)
{
    destroy(static_cast<BroadPhaseBorder*>(base));
}

// @func 0x00940D78 hkpBroadPhaseBorder::~hkpBroadPhaseBorder (thunk via phantom overlap listener)
void BroadPhaseBorder::destroyFromBase(PhantomOverlapListener* base)
{
    destroy(static_cast<BroadPhaseBorder*>(base));
}

// @func 0x00940D70 hkpBroadPhaseBorder::~hkpBroadPhaseBorder (thunk via world post-simulation listener)
void BroadPhaseBorder::destroyFromBase(WorldPostSimulationListener* base)
{
    destroy(static_cast<BroadPhaseBorder*>(base));
}

// @func 0x00940B84 hkpBroadPhaseBorder::~hkpBroadPhaseBorder (deleting, thunk via world deletion listener)
void BroadPhaseBorder::destroyAndFreeFromBase(WorldDeletionListener* base)
{
    destroyAndFree(static_cast<BroadPhaseBorder*>(base));
}

// @func 0x00940B7C hkpBroadPhaseBorder::~hkpBroadPhaseBorder (deleting, thunk via phantom overlap listener)
void BroadPhaseBorder::destroyAndFreeFromBase(PhantomOverlapListener* base)
{
    destroyAndFree(static_cast<BroadPhaseBorder*>(base));
}

// @func 0x00940B74 hkpBroadPhaseBorder::~hkpBroadPhaseBorder (deleting, thunk via world post-simulation listener)
void BroadPhaseBorder::destroyAndFreeFromBase(WorldPostSimulationListener* base)
{
    destroyAndFree(static_cast<BroadPhaseBorder*>(base));
}

// The world being deleted is the one the border was created for (the argument is
// not consulted).
// @func 0x009408B4 hkpBroadPhaseBorder::worldDeletedCallback
void BroadPhaseBorder::worldDeletedCallback(sly::physics::World*)
{
    removeWorldDeletionListener(m_world, this);
    removeWorldPostSimulationListener(m_world, this);
    removeReference();
}

// @func 0x009408AC hkpBroadPhaseBorder::worldDeletedCallback (thunk via world deletion listener)
void BroadPhaseBorder::worldDeletedCallbackFromBase(WorldDeletionListener* base, sly::physics::World* world)
{
    static_cast<BroadPhaseBorder*>(base)->worldDeletedCallback(world);
}

// @func 0x009409BC hkpBroadPhaseBorder::collidableAddedCallback
void BroadPhaseBorder::collidableAddedCallback(sly::physics::WorldObject* owner)
{
    sly::physics::Body* body = owner ? owner->AsBody() : nullptr;
    if (!body)
        return;
    if (m_postponeAndSortCallbacks) {
        m_entitiesExitingBroadPhase.pushBack(body);
        body->AddReference();
    } else {
        maxPositionExceededCallback(body);
    }
}

// @func 0x009409B4 hkpBroadPhaseBorder::collidableAddedCallback (thunk via phantom overlap listener)
void BroadPhaseBorder::collidableAddedCallbackFromBase(PhantomOverlapListener* base, sly::physics::WorldObject* owner)
{
    static_cast<BroadPhaseBorder*>(base)->collidableAddedCallback(owner);
}

// The assert behaviour also freezes the entity (release builds keep running).
// @func 0x00940924 hkpBroadPhaseBorder::maxPositionExceededCallback
void BroadPhaseBorder::maxPositionExceededCallback(sly::physics::Body* body)
{
    switch (m_type) {
    case Behaviour::Assert:
    case Behaviour::FixEntity:
        body->SetMotionType(sly::physics::MotionType::Fixed);
        break;
    case Behaviour::RemoveEntity:
        if (body->GetWorld() == m_world)
            m_world->Remove(body);
        break;
    case Behaviour::DoNothing:
        break;
    }
}

namespace {
// @func 0x00940B54 hkpBroadPhaseBorder entity sort predicate (entity uid less)
// @func 0x00949B64 hkpContinuousSimulation entity sort predicate (same comparison, hkBool result)
bool entityUidLess(const sly::physics::Body* a, const sly::physics::Body* b) { return a->uid < b->uid; }

// @func 0x00942020 hkAlgorithm::quickSortRecursive<hkpEntity*> (by entity uid)
void sortByUid(sly::physics::Body** first, sly::physics::Body** last) { std::sort(first, last, entityUidLess); }
} // namespace

// NOTE: the console also removes the phantoms from the world in one batch and
// unregisters itself as their overlap listener; the port's border phantoms are
// opaque references that never enter the sly::physics world.
// @func 0x0094074C hkpBroadPhaseBorder::deactivate
void BroadPhaseBorder::deactivate()
{
    if (!m_world)
        return;
    for (const ReferencedObject*& phantom : m_phantoms) {
        if (phantom) {
            phantom->removeReference();
            phantom = nullptr;
        }
    }
    worldDeletedCallback(m_world);
    m_world = nullptr;
}

// @func 0x00942780 hkpBroadPhaseBorder::postSimulationCallback
void BroadPhaseBorder::postSimulationCallback(sly::physics::World* /*world*/)
{
    if (m_entitiesExitingBroadPhase.size() == 0)
        return;
    sortByUid(m_entitiesExitingBroadPhase.begin(), m_entitiesExitingBroadPhase.end());
    for (sly::physics::Body* body : m_entitiesExitingBroadPhase)
        maxPositionExceededCallback(body);
    for (sly::physics::Body* body : m_entitiesExitingBroadPhase)
        body->RemoveReference();
    m_entitiesExitingBroadPhase.clear();
}

// @func 0x00942778 hkpBroadPhaseBorder::postSimulationCallback (thunk via world post-simulation listener)
void BroadPhaseBorder::postSimulationCallbackFromBase(WorldPostSimulationListener* base, sly::physics::World* world)
{
    static_cast<BroadPhaseBorder*>(base)->postSimulationCallback(world);
}

// @func 0x0092D9B0 hkpWorld::setBroadPhaseBorder
void BroadPhaseBorderSlot::set(BroadPhaseBorder* border)
{
    if (m_border) {
        m_border->deactivate();
        m_border->removeReference();
    }
    m_border = border;
    if (border)
        border->addReference();
}

} // namespace hk
