// hkpEndOfStepCallbackUtil: contact callbacks after the step instead of in its middle.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkWorldCallbackUtil.h"

namespace hk {

// hkpEndOfStepCallbackUtil: contact listeners that ask for it get the points of a collision
// again once the step is over.
class SimpleConstraintContactMgr;
class ContactListener;
class EndOfStepCallbackUtil : public WorldPostSimulationListener {
public:
    // Starts with nothing registered. With `deterministicOrder` the callbacks come in the order
    // of the bodies' uids (then as registered), otherwise as registered.
    // @func 0x0097BBC8 hkpEndOfStepCallbackUtil::hkpEndOfStepCallbackUtil
    explicit EndOfStepCallbackUtil(bool deterministicOrder = true) : m_deterministicOrder(deterministicOrder) {}

    // hkpEndOfStepCallbackUtil::registerCollision / unregisterCollision: `source` is the
    // callback source the listener sees (0 / 1: a body's, 2: the world's). Both take effect at
    // the end of the step.
    void registerCollision(SimpleConstraintContactMgr* mgr, ContactListener* listener, int source);
    void unregisterCollision(SimpleConstraintContactMgr* mgr, ContactListener* listener, int source);

    // Calls the listeners of every registered collision for its points.
    void postSimulationCallback(sly::physics::World* world) override;

private:
    struct Collision {
        SimpleConstraintContactMgr* mgr;
        ContactListener* listener;
        int source;
        bool operator==(const Collision& o) const
        {
            return mgr == o.mgr && listener == o.listener && source == o.source;
        }
    };
    struct NewCollision : Collision {
        int sequence;
    };
    // By the uids of the pair's bodies.
    static std::uint64_t sortKey(const Collision& collision);
    // Takes the collisions that were unregistered out of `collisions`.
    template <class T>
    void dropRemoved(std::vector<T>& collisions);

    int m_sequence = 0;                          // +0x0C counts the registrations of a step
    bool m_deterministicOrder;                   // +0x10
    std::vector<Collision> m_collisions;         // +0x14 sorted
    std::vector<NewCollision> m_newCollisions;   // +0x20
    std::vector<Collision> m_removedCollisions;  // +0x2C
};

} // namespace hk
