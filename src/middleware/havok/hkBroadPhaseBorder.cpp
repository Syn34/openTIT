// hkpBroadPhaseBorder teardown; see hkBroadPhaseBorder.h.
#include "middleware/havok/hkBroadPhaseBorder.h"

#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkWorldListeners.h"

namespace hk {

// Drops the six border phantoms, then frees the list of exiting entities.
// @func 0x00940D88 hkpBroadPhaseBorder::~hkpBroadPhaseBorder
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

} // namespace hk
