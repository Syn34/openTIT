// hkpTypedBroadPhaseDispatcher: routes broad-phase overlap changes to a listener chosen by
// the broad-phase types of the two handles (entity / phantom / border ...).
#pragma once

#include <vector>

#include "middleware/havok/hkBroadPhaseListeners.h"

namespace hk {

class CollisionFilter;

// hkpNullBroadPhaseListener: ignores every pair (the default handler of each type pair).
class NullBroadPhaseListener : public BroadPhaseListener {
public:
    void addCollisionPair(const BroadPhaseHandlePair&) override {}
    void removeCollisionPair(const BroadPhaseHandlePair&) override {}
};

class TypedBroadPhaseDispatcher {
public:
    static constexpr int kMaxTypes = 8;

    // Every type pair starts with the null listener.
    TypedBroadPhaseDispatcher();
    ~TypedBroadPhaseDispatcher();
    TypedBroadPhaseDispatcher(const TypedBroadPhaseDispatcher&) = delete;
    TypedBroadPhaseDispatcher& operator=(const TypedBroadPhaseDispatcher&) = delete;

    void setBroadPhaseListener(BroadPhaseListener* listener, int typeA, int typeB)
    {
        m_listeners[typeA][typeB] = listener;
    }
    BroadPhaseListener* listenerFor(const BroadPhaseHandlePair& pair) const
    {
        return m_listeners[pair.a->type][pair.b->type];
    }

    // Each pair whose collidables `filter` lets collide goes to its type pair's listener.
    void addPairs(const BroadPhaseHandlePair* pairs, int numPairs, const CollisionFilter& filter) const;
    void removePairs(const BroadPhaseHandlePair* pairs, int numPairs) const;

    // Drops every pair found in both lists (in either order of its handles) from both.
    static void removeDuplicates(std::vector<BroadPhaseHandlePair>& newPairs,
                                 std::vector<BroadPhaseHandlePair>& delPairs);

private:
    BroadPhaseListener* m_listeners[kMaxTypes][kMaxTypes];
    NullBroadPhaseListener m_nullListener;
};

} // namespace hk
