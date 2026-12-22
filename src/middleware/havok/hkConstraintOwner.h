// hkpConstraintOwner / hkpCollisionConstraintOwner: the object (island or deferred owner)
// that takes the solver-side changes when a contact manager adds or removes contact points.
// The collision agents only pass it through to the manager.
#pragma once
#include "middleware/havok/hkConstraintAtoms.h"

namespace hk {

class ConstraintInstanceImpl;

struct ConstraintOwner {
    virtual ~ConstraintOwner() = default;
    // Called while the owner's island is locked for the collision step.
    virtual void addConstraintToCriticalLockedIsland(ConstraintInstanceImpl* /*constraint*/) {}
    virtual void removeConstraintFromCriticalLockedIsland(ConstraintInstanceImpl* /*constraint*/) {}
    // Asks for solver callbacks (a bit set) the next time the constraint is built.
    virtual void addCallbackRequest(ConstraintInstanceImpl* /*constraint*/, int /*request*/) {}

    // What the solver has to provide for all constraints of the owner.
    atoms::ConstraintInfo m_constraintInfo;   // +0x08
};

// hkpCollisionConstraintOwner: the owner handed down the collision pipeline.
struct CollisionConstraintOwner : ConstraintOwner {};

} // namespace hk
