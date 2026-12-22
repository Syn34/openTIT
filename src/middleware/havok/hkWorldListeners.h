// hkpWorld's listener registries (constraint, world deletion and world post-simulation
// listeners). The port's sly::physics::World does not know about Havok listener
// objects, so the lists are kept here, per world.
//
// Havok never shrinks these lists while it may be iterating them: removing a listener
// only clears its slot, and an added listener goes to the end.
#pragma once
#include <vector>

#include "middleware/havok/hkBroadPhaseBorder.h"
#include "middleware/havok/hkPairCollisionFilter.h"

namespace sly::physics {
class World;
} // namespace sly::physics

namespace hk {

void addConstraintListener(sly::physics::World* world, ConstraintListener* listener);
void removeConstraintListener(sly::physics::World* world, ConstraintListener* listener);
void addWorldDeletionListener(sly::physics::World* world, WorldDeletionListener* listener);
void removeWorldDeletionListener(sly::physics::World* world, WorldDeletionListener* listener);
void addWorldPostSimulationListener(sly::physics::World* world, WorldPostSimulationListener* listener);
void removeWorldPostSimulationListener(sly::physics::World* world, WorldPostSimulationListener* listener);

// Current lists (removed listeners show up as null entries).
const std::vector<ConstraintListener*>& constraintListeners(const sly::physics::World* world);
const std::vector<WorldDeletionListener*>& worldDeletionListeners(const sly::physics::World* world);
const std::vector<WorldPostSimulationListener*>& worldPostSimulationListeners(const sly::physics::World* world);

// Forgets every list of `world` (when the world itself goes away).
void forgetWorldListeners(const sly::physics::World* world);
// Drops the empty slots removed listeners left (not while a list is walked).
void compactWorldListeners(const sly::physics::World* world);

} // namespace hk
