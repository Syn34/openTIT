// hkpConstraintOwner / hkpCollisionConstraintOwner as the collision agents see them: the
// object (island or deferred owner) that takes the solver-side changes when a contact
// manager adds or removes contact points. Agents only pass it through to the manager.
// NOTE: no members are modelled; the managers that need the owner's contents cast it to
// their own view.
#pragma once

namespace hk {

struct ConstraintOwner {};

// hkpCollisionConstraintOwner: the owner handed down the collision pipeline.
struct CollisionConstraintOwner : ConstraintOwner {};

} // namespace hk
