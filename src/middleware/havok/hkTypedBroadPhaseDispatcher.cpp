#include "middleware/havok/hkTypedBroadPhaseDispatcher.h"

#include <algorithm>
#include <map>
#include <utility>

#include "middleware/havok/hkPairCollisionFilter.h"

namespace hk {

// @func 0x00A85B68 hkpTypedBroadPhaseDispatcher::hkpTypedBroadPhaseDispatcher
TypedBroadPhaseDispatcher::TypedBroadPhaseDispatcher()
{
    for (auto& row : m_listeners)
        for (BroadPhaseListener*& listener : row)
            listener = &m_nullListener;
}

// @func 0x00A861F0 hkpTypedBroadPhaseDispatcher::~hkpTypedBroadPhaseDispatcher
TypedBroadPhaseDispatcher::~TypedBroadPhaseDispatcher() = default;

// @func 0x00A85A08 hkpTypedBroadPhaseDispatcher::addPairs
void TypedBroadPhaseDispatcher::addPairs(const BroadPhaseHandlePair* pairs, int numPairs,
                                         const CollisionFilter& filter) const
{
    for (int i = 0; i < numPairs; ++i) {
        const BroadPhaseHandlePair& pair = pairs[i];
        if (filter.isCollisionEnabled(*pair.a->collidable(), *pair.b->collidable()))
            listenerFor(pair)->addCollisionPair(pair);
    }
}

// @func 0x00A85948 hkpTypedBroadPhaseDispatcher::removePairs
void TypedBroadPhaseDispatcher::removePairs(const BroadPhaseHandlePair* pairs, int numPairs) const
{
    for (int i = 0; i < numPairs; ++i)
        listenerFor(pairs[i])->removeCollisionPair(pairs[i]);
}

// @func 0x00A85BD8 hkpTypedBroadPhaseDispatcher::removeDuplicates
// NOTE: the console searches linearly below 32 pairs and through a pointer map above;
// both remove the same pairs.
void TypedBroadPhaseDispatcher::removeDuplicates(std::vector<BroadPhaseHandlePair>& newPairs,
                                                 std::vector<BroadPhaseHandlePair>& delPairs)
{
    using Key = std::pair<const void*, const void*>;
    auto keyOf = [](const BroadPhaseHandlePair& pair) {
        return pair.a < pair.b ? Key{pair.a, pair.b} : Key{pair.b, pair.a};
    };
    // How many of each pair the new list holds.
    std::map<Key, int> pending;
    for (const BroadPhaseHandlePair& pair : newPairs)
        ++pending[keyOf(pair)];
    // Deleted pairs that were also added cancel out, one for one.
    std::map<Key, int> cancelled;
    auto kept = std::remove_if(delPairs.begin(), delPairs.end(), [&](const BroadPhaseHandlePair& pair) {
        auto it = pending.find(keyOf(pair));
        if (it == pending.end() || it->second == 0)
            return false;
        --it->second;
        ++cancelled[it->first];
        return true;
    });
    delPairs.erase(kept, delPairs.end());
    auto keptNew = std::remove_if(newPairs.begin(), newPairs.end(), [&](const BroadPhaseHandlePair& pair) {
        auto it = cancelled.find(keyOf(pair));
        if (it == cancelled.end() || it->second == 0)
            return false;
        --it->second;
        return true;
    });
    newPairs.erase(keptNew, newPairs.end());
}

} // namespace hk
