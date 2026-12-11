// openTIT - hkpWorld entry points as thin adapters onto sly::physics::World.
//
// On the console the game adds and removes Havok entities, phantoms, actions and
// constraints through hkpWorld, which defers the operation while the world is locked
// (critical-operation queue) and keeps the simulation islands and broadphase in step.
// The PC world has no deferred queue and no islands: each call maps onto the
// corresponding World operation directly.
#pragma once

#include "sly/physics/PhysicsWorld.h"

namespace sly {
namespace physics {
namespace havok {

// hkpEntityActivation
enum class EntityActivation { DoNotActivate, Activate };

// hkpWorld::addEntity: the world takes a reference; returns the entity.
Body* WorldAddEntity(World& world, Body* body, EntityActivation activation);
// hkpWorld::removeEntity: false when the body was not in this world.
bool WorldRemoveEntity(World& world, Body* body);
// hkpWorld::addPhantom / removePhantom.
Phantom* WorldAddPhantom(World& world, Phantom* phantom);
void WorldRemovePhantom(World& world, Phantom* phantom);
// hkpWorld::updateCollisionFilterOnPhantom: re-evaluates the phantom's overlaps
// against the world after its filter word changed.
void WorldUpdateCollisionFilterOnPhantom(World& world, Phantom* phantom);
// hkpWorld::addAction (the world owns the action from then on) / removeAction.
Action* WorldAddAction(World& world, Action* action);
void WorldRemoveAction(World& world, Action* action);
// hkpWorld::removeConstraint: false when the constraint was not in this world.
bool WorldRemoveConstraint(World& world, Constraint* constraint);
// hkpWorld::castRay with a closest-hit output.
bool WorldCastRay(const World& world, const ape::Vec3& from, const ape::Vec3& to, uint32_t filterInfo,
                  RayResult& out);

} // namespace havok
} // namespace physics
} // namespace sly
