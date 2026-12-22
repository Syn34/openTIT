// hkpBroadPhaseBorder: watches the edges of the broad phase with six AABB phantoms and
// handles the entities that leave it. The port's broad phase has no limits; the box is the one of the
// world's description.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkListeners.h"
#include "middleware/havok/hkReferencedObject.h"

namespace sly::physics {
class World;
class Body;
class Phantom;
class WorldObject;
} // namespace sly::physics

namespace hk {

class BroadPhaseBorder : public ReferencedObject,
                         public WorldDeletionListener,
                         public PhantomOverlapListener,
                         public WorldPostSimulationListener {
public:
    static constexpr int kNumPhantoms = 6;   // one per face of the broad-phase box

    // What happens to an entity that leaves the broad phase (hkpWorldCinfo::BroadPhaseBorderBehaviour).
    enum class Behaviour : std::uint32_t { Assert = 0, FixEntity = 1, RemoveEntity = 2, DoNothing = 3 };

    // Puts the six phantoms into the world and listens to it. With `postponeCallbacks` the entities are
    // handled at the end of the step, in a fixed order.
    BroadPhaseBorder(sly::physics::World* world, Behaviour type, bool postponeCallbacks);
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
    void worldDeletedCallback(sly::physics::World* world) override;
    static void worldDeletedCallbackFromBase(WorldDeletionListener* base, sly::physics::World* world);

    // hkpPhantomOverlapListener::collidableAddedCallback: an object touched one of the
    // border phantoms. Entities are handled at once, or queued (with a reference) when
    // callbacks are postponed to the end of the step. (The port's phantoms report the
    // owning world object rather than its collidable.)
    void collidableAddedCallback(sly::physics::WorldObject* owner) override;
    static void collidableAddedCallbackFromBase(PhantomOverlapListener* base, sly::physics::WorldObject* owner);
    // Applies the border behaviour: freeze the entity or take it out of the world.
    virtual void maxPositionExceededCallback(sly::physics::Body* body);
    // hkpBroadPhaseBorder::deactivate: takes the six border phantoms out (dropping
    // them) and detaches from the world as if it had been deleted.
    void deactivate();
    // hkpWorldPostSimulationListener::postSimulationCallback: handles the entities
    // queued during the step, in entity-uid order so the outcome does not depend on
    // the order the phantoms reported them, then drops the queue's references.
    void postSimulationCallback(sly::physics::World* world) override;
    static void postSimulationCallbackFromBase(WorldPostSimulationListener* base, sly::physics::World* world);

private:
    sly::physics::World* m_world = nullptr;
    void releasePhantoms();

    sly::physics::Phantom* m_phantoms[kNumPhantoms] = {};   // referenced
    Behaviour m_type = Behaviour::Assert;
    bool m_postponeAndSortCallbacks = false;
    Array<sly::physics::Body*> m_entitiesExitingBroadPhase;
};

// The game's border (GameBroadPhaseBorder, hkGameCollectors.cpp); the caller owns the reference.
BroadPhaseBorder* createGameBroadPhaseBorder(sly::physics::World* world);

// The world's border slot (hkpWorld::m_broadPhaseBorder, +0x1CC on the console). The
// port's sly::physics::World has no Havok-side field for it, so whoever installs a
// border keeps one of these next to the world.
class BroadPhaseBorderSlot {
public:
    BroadPhaseBorderSlot() = default;
    BroadPhaseBorderSlot(const BroadPhaseBorderSlot&) = delete;
    BroadPhaseBorderSlot& operator=(const BroadPhaseBorderSlot&) = delete;
    ~BroadPhaseBorderSlot() { set(nullptr); }
    BroadPhaseBorder* get() const { return m_border; }
    // hkpWorld::setBroadPhaseBorder: the current border is deactivated and released,
    // the new one (may be null) referenced.
    void set(BroadPhaseBorder* border);

private:
    BroadPhaseBorder* m_border = nullptr;
};

} // namespace hk
