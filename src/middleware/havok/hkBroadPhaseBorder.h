// hkpBroadPhaseBorder: watches the edges of the broad phase with six AABB phantoms and
// collects entities that leave it. The port's world bounds live in sly::physics; this
// class only models what the Havok object owns so it can be torn down.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkReferencedObject.h"

namespace sly::physics {
class World;
} // namespace sly::physics

namespace hk {

// Listener interface bases (no state).
struct WorldDeletionListener { virtual ~WorldDeletionListener() = default; };
struct PhantomOverlapListener { virtual ~PhantomOverlapListener() = default; };
struct WorldPostSimulationListener { virtual ~WorldPostSimulationListener() = default; };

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

private:
    sly::physics::World* m_world = nullptr;
    const ReferencedObject* m_phantoms[kNumPhantoms] = {};
    std::uint32_t m_type = 0;
    Array<void*> m_entitiesExitingBroadPhase;
};

} // namespace hk
