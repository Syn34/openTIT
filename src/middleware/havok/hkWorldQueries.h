// hkpWorld queries (castRay, linearCast) on the port's sly::physics::World, and the
// mapping between Havok collidables and the port's world objects that they need.
//
// On the console every hkpEntity / hkpPhantom embeds its hkpCollidable, and query
// results name the hit by its root collidable. The port's bodies and phantoms have no
// collidable of their own, so each one that a query reports gets a stand-in collidable
// (entity or phantom broad-phase type, its current filter word) that maps back to it.
#pragma once
#include "middleware/havok/hkBroadPhaseQueries.h"
#include "middleware/havok/hkCollectors.h"
#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkForwarders.h"

namespace sly::physics {
class World;
class WorldObject;
} // namespace sly::physics

namespace hk {

// The collidable standing for `object` (created on first use; its filter word is
// refreshed on every call). Null for a null object.
const Collidable* collidableOf(const sly::physics::WorldObject* object);
// The world object a collidable stands for, or null for a collidable that is not one
// of the port's stand-ins.
sly::physics::WorldObject* worldObjectOf(const Collidable* collidable);
// Drops the stand-in of an object that is going away.
void forgetCollidable(const sly::physics::WorldObject* object);

// hkpLinearCastInput
struct LinearCastInput {
    Vector4 m_to;
    float m_maxExtraPenetration = 1.1920929e-7f;
    float m_startPointTolerance = 1.1920929e-7f;
};

// hkpWorldRayCaster / hkpWorldLinearCaster: the broad-phase walk behind the world
// queries. The port's world does the walk itself; these turn its answers into collector
// calls.
namespace WorldRayCaster {
void castRay(const sly::physics::World& world, const WorldRayCastInput& input, WorldRayCastOutput& output);
void castRay(const sly::physics::World& world, const WorldRayCastInput& input, RayHitCollector& collector);
} // namespace WorldRayCaster
namespace WorldLinearCaster {
void linearCast(const sly::physics::World& world, const Collidable& collA, const LinearCastInput& input,
                CdPointCollector& castCollector, CdPointCollector* startCollector);
} // namespace WorldLinearCaster

// hkpWorld::castRay (closest hit), castRay (every hit to a collector) and linearCast.
void worldCastRay(const sly::physics::World& world, const WorldRayCastInput& input, WorldRayCastOutput& output);
void worldCastRay(const sly::physics::World& world, const WorldRayCastInput& input, RayHitCollector& collector);
void worldLinearCast(const sly::physics::World& world, const Collidable& collA, const LinearCastInput& input,
                     CdPointCollector& castCollector, CdPointCollector* startCollector = nullptr);

// hkpBroadPhaseCastCollector: receives the broad-phase handles a linear cast's swept box
// overlaps and runs the narrow-phase cast against each one the filter allows.
struct TypedBroadPhaseHandle;
struct LinearCastCollisionInput;
class BroadPhaseCastCollector : public BroadPhaseHandleCollector {
public:
    // One overlapped handle: casts the cast body against its collidable (unless it is the
    // cast body itself, has no shape, or the filter rejects the pair) with the static
    // cast function for the two shape types. Returns the collector's early-out distance,
    // which lets the broad phase shorten the remaining sweep.
    float addBroadPhaseHandle(const TypedBroadPhaseHandle* handle, int castIndex) override;

    const CollisionFilter* m_filter = nullptr;      // +0x08
    CdPointCollector* m_castCollector = nullptr;    // +0x0C
    CdPointCollector* m_startCollector = nullptr;   // +0x10
    const Collidable* m_castCollidable = nullptr;   // +0x14
    std::uint8_t m_castShapeType = 0;               // +0x18
    const LinearCastCollisionInput* m_input = nullptr;   // +0x20 (embedded on the console)
};

// The collectors behind hkpWorldRayCaster: they cast world rays (cast `castIndex` of the broad
// phase is m_inputs[castIndex]) against the shapes of the collidables the broad phase finds.
// NOTE: the port's world queries walk its bodies themselves (WorldRayCaster above); these serve
// casts straight into a Havok-style broad phase.
class WorldRayCastBroadPhaseCollector : public BroadPhaseHandleCollector {
public:
    WorldRayCastBroadPhaseCollector(const WorldRayCastInput* inputs, const CollisionFilter* filter,
                                    WorldRayCastOutput* outputs)
        : m_inputs(inputs), m_filter(filter), m_outputs(outputs) {}
    // Keeps the nearest hit of every ray; returns its fraction.
    float addBroadPhaseHandle(const TypedBroadPhaseHandle* handle, int castIndex) override;

private:
    const WorldRayCastInput* m_inputs;   // +0x04
    const CollisionFilter* m_filter;     // +0x08
    WorldRayCastOutput* m_outputs;       // +0x0C
};
class WorldRayCastCollectorBroadPhaseCollector : public BroadPhaseHandleCollector {
public:
    WorldRayCastCollectorBroadPhaseCollector(const WorldRayCastInput* inputs, const CollisionFilter* filter,
                                             RayHitCollector* const* collectors)
        : m_inputs(inputs), m_filter(filter), m_collectors(collectors) {}
    // Hands every hit to the ray's collector; returns how much of the ray that still wants.
    float addBroadPhaseHandle(const TypedBroadPhaseHandle* handle, int castIndex) override;

private:
    const WorldRayCastInput* m_inputs;   // +0x04
    const CollisionFilter* m_filter;     // +0x08
    // NOTE: the console has the collectors in an array of any stride (+0x0C, +0x10).
    RayHitCollector* const* m_collectors;
};

} // namespace hk
