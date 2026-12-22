// openTIT - hkpWorld entry points as thin adapters onto sly::physics::World.
//
// On the console the game adds and removes Havok entities, phantoms, actions and
// constraints through hkpWorld, which defers the operation while the world is locked
// (critical-operation queue) and keeps the simulation islands and broadphase in step.
// Each call maps onto the corresponding World operation.
#pragma once

#include "sly/physics/PhysicsResources.h"
#include "sly/physics/PhysicsWorld.h"

namespace hk {
class JobQueue;
} // namespace hk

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

// --- several objects at once ---------------------------------------------------------
// Unlike the calls above these wait, like the console's, while the world is locked: every
// object is then queued (and kept alive) for the next time the queue runs. Added entities
// and removed ones are reported to their Havok-side listeners.

// hkpWorld::addEntityBatch / removeEntityBatch, addPhantomBatch / removePhantomBatch.
void WorldAddEntityBatch(World& world, Body* const* bodies, int numBodies, EntityActivation activation);
void WorldRemoveEntityBatch(World& world, Body* const* bodies, int numBodies);
void WorldAddPhantomBatch(World& world, Phantom* const* phantoms, int numPhantoms);
void WorldRemovePhantomBatch(World& world, Phantom* const* phantoms, int numPhantoms);
// hkpWorld::addPhysicsSystem: all of the system's bodies.
// NOTE: the systems of the game's level data hold no phantoms, constraints or actions.
void WorldAddPhysicsSystem(World& world, const PhysicsSystem& system);
// hkpWorld::addConstraint: returns the constraint.
Constraint* WorldAddConstraint(World& world, Constraint* constraint);

// hkpWorld::updateCollisionFilterOnEntity / ...OnWorld: the filter's answer for the body /
// for anything has changed. Overlaps of phantoms follow at once; bodies are paired anew
// at every step.
void WorldUpdateCollisionFilterOnEntity(World& world, Body* body);
void WorldUpdateCollisionFilterOnWorld(World& world);
// hkpWorld::setCollisionFilter: another pair filter, applied to what overlaps now unless
// `runUpdateFilterOnWorld` is false.
void WorldSetCollisionFilter(World& world, World::PairFilter filter, bool runUpdateFilterOnWorld);

// The world's kinds of jobs become known to the level's Havok job queue.
void WorldRegisterWithJobQueue(World& world, hk::JobQueue& queue);

} // namespace havok
} // namespace physics
} // namespace sly
