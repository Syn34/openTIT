// hkpBroadPhaseBorder: watches the edges of the broad phase with six AABB phantoms and
// collects entities that leave it. The port's world bounds live in sly::physics; this
// class only models what the Havok object owns so it can be torn down.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkReferencedObject.h"

namespace sly::physics {
class World;
class Body;
class WorldObject;
} // namespace sly::physics

namespace hk {

// Listener interface bases (no state).
struct WorldDeletionListener {
    virtual ~WorldDeletionListener() = default;
    // hkpWorldDeletionListener::worldRemoveAllCallback: every object is about to be
    // taken out of the world (default: nothing to do).
    virtual void worldRemoveAllCallback(sly::physics::World* world) { (void)world; }
};
struct PhantomOverlapListener { virtual ~PhantomOverlapListener() = default; };
struct WorldPostSimulationListener {
    virtual ~WorldPostSimulationListener() = default;
    // hkpWorldPostSimulationListener::inactiveEntityMovedCallback: an entity of a
    // deactivated island was moved by the user (default: nothing to do).
    virtual void inactiveEntityMovedCallback(sly::physics::Body* entity) { (void)entity; }
};

class BroadPhaseBorder : public ReferencedObject,
                         public WorldDeletionListener,
                         public PhantomOverlapListener,
                         public WorldPostSimulationListener {
public:
    static constexpr int kNumPhantoms = 6;   // one per face of the broad-phase box

    ~BroadPhaseBorder() override;

    static void destroy(BroadPhaseBorder* border);
    static void destroyAndFree(BroadPhaseBorder* border);
    static void destroyFromBase(WorldDeletionListener* base);
    static void destroyFromBase(PhantomOverlapListener* base);
    static void destroyFromBase(WorldPostSimulationListener* base);
    static void destroyAndFreeFromBase(WorldDeletionListener* base);
    static void destroyAndFreeFromBase(PhantomOverlapListener* base);
    static void destroyAndFreeFromBase(WorldPostSimulationListener* base);

    // hkpWorldDeletionListener::worldDeletedCallback: the border stops listening to
    // the world and drops the reference the world held.
    void worldDeletedCallback(sly::physics::World* world);
    static void worldDeletedCallbackFromBase(WorldDeletionListener* base, sly::physics::World* world);

    // What happens to an entity that leaves the broad phase (hkpWorldCinfo::BroadPhaseBorderBehaviour).
    enum class Behaviour : std::uint32_t { Assert = 0, FixEntity = 1, RemoveEntity = 2, DoNothing = 3 };

    // hkpPhantomOverlapListener::collidableAddedCallback: an object touched one of the
    // border phantoms. Entities are handled at once, or queued (with a reference) when
    // callbacks are postponed to the end of the step. (The port's phantoms report the
    // owning world object rather than its collidable.)
    void collidableAddedCallback(sly::physics::WorldObject* owner);
    static void collidableAddedCallbackFromBase(PhantomOverlapListener* base, sly::physics::WorldObject* owner);
    // Applies the border behaviour: freeze the entity or take it out of the world.
    virtual void maxPositionExceededCallback(sly::physics::Body* body);
    // hkpBroadPhaseBorder::deactivate: takes the six border phantoms out (dropping
    // them) and detaches from the world as if it had been deleted.
    void deactivate();
    // hkpWorldPostSimulationListener::postSimulationCallback: handles the entities
    // queued during the step, in entity-uid order so the outcome does not depend on
    // the order the phantoms reported them, then drops the queue's references.
    void postSimulationCallback(sly::physics::World* world);
    static void postSimulationCallbackFromBase(WorldPostSimulationListener* base, sly::physics::World* world);

private:
    sly::physics::World* m_world = nullptr;
    const ReferencedObject* m_phantoms[kNumPhantoms] = {};
    Behaviour m_type = Behaviour::Assert;
    bool m_postponeAndSortCallbacks = false;
    Array<sly::physics::Body*> m_entitiesExitingBroadPhase;
};

// The world's border slot (hkpWorld::m_broadPhaseBorder, +0x1CC on the console). The
// port's sly::physics::World has no Havok-side field for it, so whoever installs a
// border keeps one of these next to the world.
class BroadPhaseBorderSlot {
public:
    BroadPhaseBorder* get() const { return m_border; }
    // hkpWorld::setBroadPhaseBorder: the current border is deactivated and released,
    // the new one (may be null) referenced.
    void set(BroadPhaseBorder* border);

private:
    BroadPhaseBorder* m_border = nullptr;
};

} // namespace hk
