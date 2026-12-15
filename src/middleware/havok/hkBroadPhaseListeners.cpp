// Broad-phase listeners; see hkBroadPhaseListeners.h.
#include "middleware/havok/hkBroadPhaseListeners.h"

namespace hk {

// Each phantom side of the pair learns about the other side.
// @func 0x009861F8 hkpPhantomBroadPhaseListener::addCollisionPair
// @func 0x009861F0 hkpPhantomBroadPhaseListener::addCollisionPair (thunk)
// @func 0x009558C4 hkpMultiThreadedSimulation::MtPhantomBroadPhaseListener::addCollisionPair
void PhantomBroadPhaseListener::addCollisionPair(const BroadPhaseHandlePair& pair)
{
    if (pair.a->kind() == BroadPhaseType::Phantom)
        overlapOwner(*pair.a)->addOverlappingCollidable(pair.b->collidable());
    if (pair.b->kind() == BroadPhaseType::Phantom)
        overlapOwner(*pair.b)->addOverlappingCollidable(pair.a->collidable());
}

// @func 0x00986320 hkpPhantomBroadPhaseListener::removeCollisionPair
// @func 0x00986318 hkpPhantomBroadPhaseListener::removeCollisionPair (thunk)
// @func 0x00955C68 hkpMultiThreadedSimulation::MtPhantomBroadPhaseListener::removeCollisionPair
void PhantomBroadPhaseListener::removeCollisionPair(const BroadPhaseHandlePair& pair)
{
    if (pair.a->kind() == BroadPhaseType::Phantom)
        overlapOwner(*pair.a)->removeOverlappingCollidable(pair.b->collidable());
    if (pair.b->kind() == BroadPhaseType::Phantom)
        overlapOwner(*pair.b)->removeOverlappingCollidable(pair.a->collidable());
}

// Only border-versus-object overlaps matter (two border phantoms never interact).
// @func 0x00978F98 hkpBroadPhaseBorderListener::addCollisionPair
// @func 0x00978F90 hkpBroadPhaseBorderListener::addCollisionPair (thunk)
// @func 0x00955B28 hkpMultiThreadedSimulation::MtBroadPhaseBorderListener::addCollisionPair
void BroadPhaseBorderListener::addCollisionPair(const BroadPhaseHandlePair& pair)
{
    const bool aIsBorder = pair.a->kind() == BroadPhaseType::Border;
    const bool bIsBorder = pair.b->kind() == BroadPhaseType::Border;
    if (aIsBorder && !bIsBorder)
        overlapOwner(*pair.a)->addOverlappingCollidable(pair.b->collidable());
    else if (bIsBorder && !aIsBorder)
        overlapOwner(*pair.b)->addOverlappingCollidable(pair.a->collidable());
}

// @func 0x00978E50 hkpBroadPhaseBorderListener::removeCollisionPair
// @func 0x00978E48 hkpBroadPhaseBorderListener::removeCollisionPair (thunk)
// @func 0x009559E8 hkpMultiThreadedSimulation::MtBroadPhaseBorderListener::removeCollisionPair
void BroadPhaseBorderListener::removeCollisionPair(const BroadPhaseHandlePair& pair)
{
    const bool aIsBorder = pair.a->kind() == BroadPhaseType::Border;
    const bool bIsBorder = pair.b->kind() == BroadPhaseType::Border;
    if (aIsBorder && !bIsBorder)
        overlapOwner(*pair.a)->removeOverlappingCollidable(pair.b->collidable());
    else if (bIsBorder && !aIsBorder)
        overlapOwner(*pair.b)->removeOverlappingCollidable(pair.a->collidable());
}

// The multithreaded simulation's listeners are plain interface objects: destruction
// releases nothing.
// @func 0x00955688 hkpMultiThreadedSimulation::MtPhantomBroadPhaseListener::~MtPhantomBroadPhaseListener
MtPhantomBroadPhaseListener::~MtPhantomBroadPhaseListener() = default;
// @func 0x0095628C hkpMultiThreadedSimulation::MtBroadPhaseBorderListener::~MtBroadPhaseBorderListener
MtBroadPhaseBorderListener::~MtBroadPhaseBorderListener() = default;
// @func 0x00956220 hkpMultiThreadedSimulation::MtEntityEntityBroadPhaseListener::~MtEntityEntityBroadPhaseListener
MtEntityEntityBroadPhaseListener::~MtEntityEntityBroadPhaseListener() = default;

// @func 0x00956298 hkpMultiThreadedSimulation::MtPhantomBroadPhaseListener::~MtPhantomBroadPhaseListener (deleting)
void MtPhantomBroadPhaseListener::destroyAndFree(MtPhantomBroadPhaseListener* listener) { delete listener; }
// @func 0x0095622C hkpMultiThreadedSimulation::MtBroadPhaseBorderListener::~MtBroadPhaseBorderListener (deleting)
void MtBroadPhaseBorderListener::destroyAndFree(MtBroadPhaseBorderListener* listener) { delete listener; }
// @func 0x009562F8 hkpMultiThreadedSimulation::MtEntityEntityBroadPhaseListener::~MtEntityEntityBroadPhaseListener (deleting)
void MtEntityEntityBroadPhaseListener::destroyAndFree(MtEntityEntityBroadPhaseListener* listener) { delete listener; }

} // namespace hk
