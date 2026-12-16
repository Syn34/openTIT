// hkpTreeBroadPhase AABB-cache forwarding; see hkTreeBroadPhase.h.
#include "middleware/havok/hkTreeBroadPhase.h"

#include <algorithm>
#include <cstdio>

#include "middleware/havok/hkBroadPhaseListeners.h"
#include "middleware/havok/hkConvexShape.h"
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

void BroadPhaseAabbCacheQueries::getAabb(const TypedBroadPhaseHandle&, Aabb& aabbOut) const
{
    aabbOut = Aabb{};
}

// @func 0x00987A08 hkpTreeBroadPhase::getNumObjects
int TreeBroadPhase::getNumObjects() const
{
    if (m_childBroadPhase)
        return m_childBroadPhase->getNumObjects();
    int count = 0;
    for (const Tree& tree : m_trees)
        count += tree.numLeaves;
    return count;
}

// @func 0x00987FE8 hkpTreeBroadPhase::getAabb
void TreeBroadPhase::getAabb(const TypedBroadPhaseHandle& object, Aabb& aabbOut) const
{
    const std::int32_t id = std::int32_t(object.id);
    if (m_childBroadPhase && id >= 0) {
        m_childBroadPhase->getAabb(object, aabbOut);
        return;
    }
    const std::vector<Leaf>& table = id >= 0 ? m_leaves : m_negativeLeaves;
    const std::int64_t index = id >= 0 ? id : std::int64_t(table.size()) + id;
    if (index < 0 || index >= std::int64_t(table.size())) {
        aabbOut = Aabb{};
        return;
    }
    const Leaf& leaf = table[std::size_t(index)];
    const Node& node = m_trees[leaf.tree()].nodes[std::size_t(leaf.node())];
    aabbOut.min = node.min;
    aabbOut.max = node.max;
    aabbOut.max.w = 0.0f;   // the node keeps child links in w
}

void BroadPhaseAabbCacheQueries::getContentAabb(Vector4& minOut, Vector4& maxOut) const
{
    constexpr float kMax = 3.40282e38f;
    minOut = {kMax, kMax, kMax, kMax};
    maxOut = {-kMax, -kMax, -kMax, -kMax};
}

// @func 0x00987C70 hkpTreeBroadPhase::getContentAabb
void TreeBroadPhase::getContentAabb(Vector4& minOut, Vector4& maxOut) const
{
    if (m_childBroadPhase) {
        m_childBroadPhase->getContentAabb(minOut, maxOut);
        return;
    }
    BroadPhaseAabbCacheQueries::getContentAabb(minOut, maxOut);
    for (const Tree& tree : m_trees) {
        if (tree.root == 0 || tree.root >= tree.nodes.size())
            continue;
        const Node& root = tree.nodes[tree.root];
        minOut = {std::min(minOut.x, root.min.x), std::min(minOut.y, root.min.y), std::min(minOut.z, root.min.z),
                  std::min(minOut.w, root.min.w)};
        // The node keeps child links in max.w: it does not count.
        maxOut = {std::max(maxOut.x, root.max.x), std::max(maxOut.y, root.max.y), std::max(maxOut.z, root.max.z),
                  std::max(maxOut.w, 0.0f)};
    }
}

// @func 0x00987EA4 hkpTreeBroadPhase::set32BitOffsetAndScale
void TreeBroadPhase::set32BitOffsetAndScale(const Vector4& offsetLow, const Vector4& offsetHigh, const Vector4& scale)
{
    if (m_childBroadPhase)
        m_childBroadPhase->set32BitOffsetAndScale(offsetLow, offsetHigh, scale);
    m_negOffsetLow = {-offsetLow.x, -offsetLow.y, -offsetLow.z, m_negOffsetLow.w};
    m_invScale = {1.0f / scale.x, 1.0f / scale.y, 1.0f / scale.z, 1.0f};
    m_extentsMin = offsetLow;
    m_extentsMax = offsetHigh;
}

// @func 0x009882E0 hkpTreeBroadPhase::shiftBroadPhase
void TreeBroadPhase::shiftBroadPhase(const Vector4&, Vector4& effectiveShiftDistanceOut, Array<Collidable*>&)
{
    // Warning 0xA2B0295F (BroadPhase/TreeBroadPhase/hkpTreeBroadPhase.cpp line 930).
    std::fprintf(stderr, "BroadPhase/TreeBroadPhase/hkpTreeBroadPhase.cpp(930): [0xA2B0295F] "
                         "shiftBroadPhase is not supported by the tree broadphase\n");
    effectiveShiftDistanceOut = Vector4{};
}

// @func 0x00988130 hkcdDynamicTree::DynamicStorage::reserveNodes
bool TreeBroadPhase::Tree::growNodePool(int count)
{
    if (count == 0)
        return true;
    const std::size_t first = nodes.empty() ? 1 : nodes.size();
    std::size_t capacity = std::max<std::size_t>(nodes.capacity(), 1);
    const std::size_t needed = first + 1 + std::size_t(count);
    if (needed > capacity)
        capacity = std::max(needed, capacity * 2);
    nodes.resize(capacity);
    freeNext.resize(capacity, 0);
    // Chain the new slots in order; the last one continues the old free list.
    for (std::size_t i = first; i < capacity; ++i)
        freeNext[i] = (i + 1 < capacity) ? std::uint16_t(i + 1) : firstFree;
    firstFree = std::uint16_t(first);
    return true;
}

} // namespace hk
