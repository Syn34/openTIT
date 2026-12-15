// hkpTreeBroadPhase AABB-cache forwarding; see hkTreeBroadPhase.h.
#include "middleware/havok/hkTreeBroadPhase.h"

#include <cstdio>

#include "middleware/havok/hkMath.h"

namespace hk {

// @func 0x00987990 hkpTreeBroadPhase::getCapabilityDelegate
const BroadPhaseAabbCacheQueries* TreeBroadPhase::getCapabilityDelegate(std::uint32_t capability) const
{
    if (m_capabilities & capability)
        return this;
    return m_childBroadPhase ? m_childBroadPhase->getCapabilityDelegate(capability) : nullptr;
}

// @func 0x00987BE4 hkpTreeBroadPhase::getExtents
void TreeBroadPhase::getExtents(Vector4& worldMinOut, Vector4& worldMaxOut) const
{
    if (m_childBroadPhase) {
        m_childBroadPhase->getExtents(worldMinOut, worldMaxOut);
        return;
    }
    worldMinOut = m_extentsMin;
    worldMaxOut = m_extentsMax;
}

// @func 0x00987A98 hkpTreeBroadPhase::getAabbCacheSize
int TreeBroadPhase::getAabbCacheSize() const
{
    return m_childBroadPhase ? m_childBroadPhase->getAabbCacheSize() : 0;
}

// @func 0x00987AF4 hkpTreeBroadPhase::calcAabbCache
void TreeBroadPhase::calcAabbCache(const Aabb& aabb, BroadPhaseAabbCache* cacheOut) const
{
    if (m_childBroadPhase)
        m_childBroadPhase->calcAabbCache(aabb, cacheOut);
}

// @func 0x00987B4C hkpTreeBroadPhase::calcAabbCache
void TreeBroadPhase::calcAabbCache(const Array<Collidable*>& overlapping, BroadPhaseAabbCache* cacheOut) const
{
    if (m_childBroadPhase)
        m_childBroadPhase->calcAabbCache(overlapping, cacheOut);
}

// @func 0x009882E0 hkpTreeBroadPhase::shiftBroadPhase
void TreeBroadPhase::shiftBroadPhase(const Vector4&, Vector4& effectiveShiftDistanceOut, Array<Collidable*>&)
{
    // Warning 0xA2B0295F (BroadPhase/TreeBroadPhase/hkpTreeBroadPhase.cpp line 930).
    std::fprintf(stderr, "BroadPhase/TreeBroadPhase/hkpTreeBroadPhase.cpp(930): [0xA2B0295F] "
                         "shiftBroadPhase is not supported by the tree broadphase\n");
    effectiveShiftDistanceOut = Vector4{};
}

} // namespace hk
