// hkpEndOfStepCallbackUtil; see hkEndOfStepCallbackUtil.h.
#include "middleware/havok/hkEndOfStepCallbackUtil.h"

#include <algorithm>
#include <iterator>

#include "middleware/havok/hkSimpleContactMgr.h"

namespace hk {

void EndOfStepCallbackUtil::registerCollision(SimpleConstraintContactMgr* mgr, ContactListener* listener, int source)
{
    NewCollision collision;
    collision.mgr = mgr;
    collision.listener = listener;
    collision.source = source;
    collision.sequence = m_sequence++;
    m_newCollisions.push_back(collision);
}

void EndOfStepCallbackUtil::unregisterCollision(SimpleConstraintContactMgr* mgr, ContactListener* listener, int source)
{
    m_removedCollisions.push_back({mgr, listener, source});
}

std::uint64_t EndOfStepCallbackUtil::sortKey(const Collision& collision)
{
    const ConstraintInstanceImpl& constraint = collision.mgr->contactConstraint();
    return std::uint64_t(constraint.entityA()->uid()) << 32 | constraint.entityB()->uid();
}

template <class T>
void EndOfStepCallbackUtil::dropRemoved(std::vector<T>& collisions)
{
    const auto isRemoved = [this](const Collision& collision) {
        const auto it = std::find(m_removedCollisions.begin(), m_removedCollisions.end(), collision);
        if (it == m_removedCollisions.end())
            return false;
        m_removedCollisions.erase(it);   // it stands for one registration
        return true;
    };
    std::vector<T> kept;
    for (const T& collision : collisions)
        if (!isRemoved(collision))
            kept.push_back(collision);
    collisions.swap(kept);
}

// NOTE: the console wraps this in a "TtEndOfStepCbs" monitor timer. It knows sleeping islands by
// a flag of theirs; the port asks the pair's bodies.
// @func 0x0097C6D0 hkpEndOfStepCallbackUtil::postSimulationCallback
// @func 0x0097C6C4 hkpEndOfStepCallbackUtil::postSimulationCallback (thunk via listener interface)
// @func 0x0097BE18 hkAlgorithm::quickSortRecursive<hkpEndOfStepCallbackUtil::NewCollision>
void EndOfStepCallbackUtil::postSimulationCallback(sly::physics::World* /*world*/)
{
    dropRemoved(m_newCollisions);
    dropRemoved(m_collisions);

    if (m_deterministicOrder) {
        std::sort(m_newCollisions.begin(), m_newCollisions.end(), [](const NewCollision& a, const NewCollision& b) {
            const std::uint64_t keyA = sortKey(a), keyB = sortKey(b);
            return keyA != keyB ? keyA < keyB : a.sequence < b.sequence;
        });
        std::vector<Collision> merged;
        std::merge(m_collisions.begin(), m_collisions.end(), m_newCollisions.begin(), m_newCollisions.end(),
                   std::back_inserter(merged),
                   [](const Collision& a, const Collision& b) { return sortKey(a) < sortKey(b); });
        m_collisions.swap(merged);
    } else {
        m_collisions.insert(m_collisions.end(), m_newCollisions.begin(), m_newCollisions.end());
    }
    m_newCollisions.clear();
    m_sequence = 0;

    const std::vector<Collision> collisions = m_collisions;   // callbacks may change the list
    for (const Collision& collision : collisions)
        collision.mgr->fireEndOfStepCallbacks(*collision.listener, collision.source);
}

} // namespace hk
