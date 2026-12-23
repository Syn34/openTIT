// hkpTreeBroadPhase AABB-cache forwarding; see hkTreeBroadPhase.h.
#include "middleware/havok/hkTreeBroadPhase.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <unordered_set>
#include <utility>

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

// --- the dynamic tree ---------------------------------------------------------------------

namespace {

bool overlaps(const Vector4& minA, const Vector4& maxA, const Vector4& minB, const Vector4& maxB)
{
    return maxA.x >= minB.x && maxA.y >= minB.y && maxA.z >= minB.z && maxB.x >= minA.x && maxB.y >= minA.y
        && maxB.z >= minA.z;
}
bool contains(const Vector4& outerMin, const Vector4& outerMax, const Vector4& innerMin, const Vector4& innerMax)
{
    return innerMin.x >= outerMin.x && innerMin.y >= outerMin.y && innerMin.z >= outerMin.z
        && innerMax.x <= outerMax.x && innerMax.y <= outerMax.y && innerMax.z <= outerMax.z;
}
Vector4 minOf(const Vector4& a, const Vector4& b)
{
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z), 0.0f};
}
Vector4 maxOf(const Vector4& a, const Vector4& b)
{
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z), 0.0f};
}

// How badly a box fits into `node`: far apart centres and large boxes cost more.
float insertionCost(const TreeBroadPhase::Node& node, const TreeBroadPhase::Node& leaf)
{
    const Vector4 centers = (node.min + node.max) - (leaf.min + leaf.max);
    const Vector4 sizes = (node.max - node.min) + (leaf.max - leaf.min);
    return centers.lengthSquared3() * (sizes.x + sizes.y + sizes.z);
}

// Goes down `tree`: enter(node) says whether a node is of interest, leaf(node) gets the
// leaves that are. The first child is searched first.
template <class Enter, class Visit>
void walkTree(const TreeBroadPhase::Tree& tree, Enter&& enter, Visit&& leaf)
{
    if (tree.root == 0)
        return;
    std::vector<std::uint16_t> stack{tree.root};
    while (!stack.empty()) {
        const TreeBroadPhase::Node& node = tree.nodes[stack.back()];
        stack.pop_back();
        if (!enter(node))
            continue;
        if (node.isLeaf()) {
            leaf(node);
            continue;
        }
        stack.push_back(node.children[1]);
        stack.push_back(node.children[0]);
    }
}

} // namespace

std::uint16_t TreeBroadPhase::Tree::allocateNode()
{
    if (firstFree == 0)
        growNodePool(1);
    const std::uint16_t node = firstFree;
    firstFree = freeNext[node];
    nodes[node] = Node{};
    return node;
}

void TreeBroadPhase::Tree::freeNode(std::uint16_t node)
{
    freeNext[node] = firstFree;
    firstFree = node;
}

void TreeBroadPhase::Tree::link(std::uint16_t leaf, std::uint16_t start)
{
    if (root == 0) {
        root = leaf;
        nodes[leaf].parent = 0;
        return;
    }
    const std::uint16_t parent = allocateNode();
    // Follow the cheaper child down to a leaf, growing the boxes on the way.
    std::uint16_t sibling = start;
    while (!nodes[sibling].isLeaf()) {
        Node& node = nodes[sibling];
        node.min = minOf(node.min, nodes[leaf].min);
        node.max = maxOf(node.max, nodes[leaf].max);
        const float cost0 = insertionCost(nodes[node.children[0]], nodes[leaf]);
        const float cost1 = insertionCost(nodes[node.children[1]], nodes[leaf]);
        sibling = node.children[cost1 > cost0 ? 0 : 1];
    }
    // The leaf found and the new one share a new parent in the found one's place.
    const std::uint16_t grandParent = nodes[sibling].parent;
    if (grandParent == 0)
        root = parent;
    else
        nodes[grandParent].children[nodes[grandParent].children[0] == sibling ? 0 : 1] = parent;
    Node& node = nodes[parent];
    node.parent = grandParent;
    node.children[0] = leaf;
    node.children[1] = sibling;
    node.min = minOf(nodes[sibling].min, nodes[leaf].min);
    node.max = maxOf(nodes[sibling].max, nodes[leaf].max);
    nodes[sibling].parent = parent;
    nodes[leaf].parent = parent;
}

std::uint16_t TreeBroadPhase::Tree::unlink(std::uint16_t leaf)
{
    if (root == leaf) {
        root = 0;
        return 0;
    }
    const std::uint16_t parent = nodes[leaf].parent;
    const std::uint16_t sibling = nodes[parent].children[nodes[parent].children[0] == leaf ? 1 : 0];
    const std::uint16_t grandParent = nodes[parent].parent;
    nodes[sibling].parent = grandParent;
    freeNode(parent);
    if (grandParent == 0) {
        root = sibling;
        return root;
    }
    nodes[grandParent].children[nodes[grandParent].children[0] == parent ? 0 : 1] = sibling;
    // Shrink the boxes above, as long as the leaf had anything to do with their size.
    for (std::uint16_t index = grandParent; index != 0; index = nodes[index].parent) {
        Node& node = nodes[index];
        const Node& a = nodes[node.children[0]];
        const Node& b = nodes[node.children[1]];
        node.min = minOf(a.min, b.min);
        node.max = maxOf(a.max, b.max);
        if (contains(node.min, node.max, nodes[leaf].min, nodes[leaf].max))
            return index;
    }
    return root;
}

std::uint16_t TreeBroadPhase::Tree::insert(std::uint32_t leafId, const Aabb& aabb)
{
    const std::uint16_t leaf = allocateNode();
    nodes[leaf].leaf = leafId;
    nodes[leaf].min = minOf(aabb.min, aabb.min);
    nodes[leaf].max = maxOf(aabb.max, aabb.max);
    link(leaf, root);
    ++numLeaves;
    return leaf;
}

void TreeBroadPhase::Tree::remove(std::uint16_t node)
{
    unlink(node);
    freeNode(node);
    --numLeaves;
}

void TreeBroadPhase::Tree::reinsert(std::uint16_t node, const Aabb& aabb)
{
    unlink(node);
    nodes[node].min = minOf(aabb.min, aabb.min);
    nodes[node].max = maxOf(aabb.max, aabb.max);
    link(node, root);
}

void TreeBroadPhase::Tree::optimize(int count)
{
    for (int i = 0; i < count && root != 0 && !nodes[root].isLeaf(); ++i) {
        // The path's bits pick the children; counting up visits all leaves in turn.
        std::uint32_t path = m_optimizePath++;
        std::uint16_t leaf = root;
        while (!nodes[leaf].isLeaf()) {
            leaf = nodes[leaf].children[1 - (path & 1)];
            path = path >> 1 | path << 31;
        }
        // One level further up than needed, so that it can change sides.
        std::uint16_t start = unlink(leaf);
        if (nodes[start].parent != 0)
            start = nodes[start].parent;
        link(leaf, start);
    }
}

void TreeBroadPhase::Tree::swapNodes(std::uint16_t a, std::uint16_t b)
{
    const auto moved = [a, b](std::uint16_t node) { return node == a ? b : node == b ? a : node; };
    std::swap(nodes[a], nodes[b]);
    root = moved(root);
    // Every link to the two: their own, and those of the nodes around them.
    for (std::uint16_t node : {a, b}) {
        nodes[node].parent = moved(nodes[node].parent);
        if (!nodes[node].isLeaf()) {
            for (std::uint16_t& child : nodes[node].children)
                child = moved(child);
        }
    }
    const Node copies[2] = {nodes[a], nodes[b]};
    const std::uint16_t indices[2] = {a, b};
    for (int i = 0; i < 2; ++i) {
        const std::uint16_t parent = copies[i].parent, old = moved(indices[i]);
        if (parent != 0 && parent != a && parent != b) {
            // Both may hang below the same parent: each child link is changed once.
            const bool shared = copies[1 - i].parent == parent;
            if (!shared)
                nodes[parent].children[nodes[parent].children[0] == old ? 0 : 1] = indices[i];
            else if (i == 0)
                std::swap(nodes[parent].children[0], nodes[parent].children[1]);
        }
        if (!copies[i].isLeaf()) {
            for (std::uint16_t child : copies[i].children)
                nodes[child].parent = indices[i];
        }
    }
}

void TreeBroadPhase::Tree::sortNodes(int count, const std::function<void(std::uint32_t, std::uint16_t)>& leafMoved)
{
    for (int i = 0; i < count && root != 0; ++i) {
        std::uint32_t path = m_sortPath++;
        std::uint16_t node = root;
        while (!nodes[node].isLeaf()) {
            std::uint16_t(&children)[2] = nodes[node].children;
            if (children[0] > children[1])
                std::swap(children[0], children[1]);
            const std::uint16_t first = children[0];
            if (first < node) {
                swapNodes(node, first);
                if (nodes[node].isLeaf())
                    leafMoved(nodes[node].leaf, node);
                node = first;
                continue;   // its children may be out of order again
            }
            node = children[path & 1];
            path >>= 1;
        }
    }
}

namespace {

struct BuildLeaf {
    Vector4 min, max;
    std::uint32_t id;
};

// Half the surface area.
float areaOf(const Vector4& min, const Vector4& max)
{
    const Vector4 size = max - min;
    return size.x * size.y + size.y * size.z + size.z * size.x;
}
float axisOf(const Vector4& v, int axis) { return (&v.x)[axis]; }

// Divides leaves [first, last) where the two halves' areas, weighted by their numbers of
// leaves, are smallest. The candidates are the borders between 32 equal slices per axis.
BuildLeaf* splitLeaves(BuildLeaf* first, BuildLeaf* last)
{
    constexpr int kNumBins = 32;
    constexpr float kHuge = 3.40282e38f;
    Vector4 low{kHuge, kHuge, kHuge, 0.0f}, high{-kHuge, -kHuge, -kHuge, 0.0f};   // twice the centres
    for (const BuildLeaf* leaf = first; leaf != last; ++leaf) {
        low = minOf(low, leaf->min + leaf->max);
        high = maxOf(high, leaf->min + leaf->max);
    }
    const auto binOf = [&](const BuildLeaf& leaf, int axis) {
        const float extent = axisOf(high, axis) - axisOf(low, axis);
        const float at = axisOf(leaf.min, axis) + axisOf(leaf.max, axis) - axisOf(low, axis);
        return std::min(int(at / extent * kNumBins), kNumBins - 1);
    };

    float bestCost = kHuge;
    int bestAxis = -1, bestBin = 0;
    for (int axis = 0; axis < 3; ++axis) {
        if (!(axisOf(high, axis) > axisOf(low, axis)))
            continue;
        struct Bin {
            Vector4 min{kHuge, kHuge, kHuge, 0.0f}, max{-kHuge, -kHuge, -kHuge, 0.0f};
            int count = 0;
            void add(const Vector4& otherMin, const Vector4& otherMax, int otherCount)
            {
                min = minOf(min, otherMin);
                max = maxOf(max, otherMax);
                count += otherCount;
            }
        };
        Bin bins[kNumBins];
        for (const BuildLeaf* leaf = first; leaf != last; ++leaf)
            bins[binOf(*leaf, axis)].add(leaf->min, leaf->max, 1);
        float costAbove[kNumBins] = {};   // of bins i, i + 1, ...
        Bin above, below;
        for (int i = kNumBins - 1; i > 0; --i) {
            above.add(bins[i].min, bins[i].max, bins[i].count);
            costAbove[i] = above.count ? areaOf(above.min, above.max) * float(above.count) : kHuge;
        }
        for (int i = 1; i < kNumBins; ++i) {
            below.add(bins[i - 1].min, bins[i - 1].max, bins[i - 1].count);
            if (below.count == 0 || costAbove[i] == kHuge)
                continue;
            const float cost = areaOf(below.min, below.max) * float(below.count) + costAbove[i];
            if (cost < bestCost) {
                bestCost = cost;
                bestAxis = axis;
                bestBin = i;
            }
        }
    }
    if (bestAxis < 0)   // all in one place
        return first + (last - first) / 2;
    return std::partition(first, last, [&](const BuildLeaf& leaf) { return binOf(leaf, bestAxis) < bestBin; });
}

} // namespace

// NOTE: the console joins groups of up to 16 leaves pairwise from the bottom instead of
// splitting them further; that gives small subtrees of about the same quality.
void TreeBroadPhase::Tree::rebuild(const std::function<void(std::uint32_t, std::uint16_t)>& leafMoved)
{
    std::vector<BuildLeaf> leaves;
    walkTree(*this, [](const Node&) { return true; },
             [&](const Node& node) { leaves.push_back({node.min, node.max, node.leaf}); });
    if (leaves.empty())
        return;
    nodes.assign(1, Node{});
    nodes.reserve(leaves.size() * 2);

    struct Task {
        BuildLeaf* first;
        BuildLeaf* last;
        std::uint16_t parent;
        int side;
    };
    std::vector<Task> tasks{{leaves.data(), leaves.data() + leaves.size(), 0, 0}};
    while (!tasks.empty()) {
        const Task task = tasks.back();
        tasks.pop_back();
        const auto index = std::uint16_t(nodes.size());
        Node& node = nodes.emplace_back();
        node.parent = task.parent;
        node.min = task.first->min;
        node.max = task.first->max;
        for (const BuildLeaf* leaf = task.first + 1; leaf != task.last; ++leaf) {
            node.min = minOf(node.min, leaf->min);
            node.max = maxOf(node.max, leaf->max);
        }
        if (task.parent != 0)
            nodes[task.parent].children[task.side] = index;
        if (task.last - task.first == 1) {
            node.leaf = task.first->id;
            leafMoved(node.leaf, index);
            continue;
        }
        BuildLeaf* const middle = splitLeaves(task.first, task.last);
        tasks.push_back({middle, task.last, index, 1});
        tasks.push_back({task.first, middle, index, 0});   // next: nodes are in depth-first order
    }
    root = 1;
    firstFree = 0;
    freeNext.assign(nodes.size(), 0);
}

// --- objects ----------------------------------------------------------------------------------

// The object table starts with an unused entry, so ids start at 1.
// @func 0x00988C40 hkpTreeBroadPhase::hkpTreeBroadPhase (create function)
TreeBroadPhase::TreeBroadPhase(std::shared_ptr<BroadPhase> child)
    : BroadPhaseBase(2, 0xE0, 7), m_leaves(1), m_capabilities(7), m_childBroadPhase(std::move(child))
{
}

// @func 0x009886C0 hkpTreeBroadPhase::~hkpTreeBroadPhase
// @func 0x009883B8 hkpTreeBroadPhase::~hkpTreeBroadPhase (deleting)
TreeBroadPhase::~TreeBroadPhase() = default;

// Phantoms and borders have a tree of their own; entities go by how they move.
TreeBroadPhase::TreeIndex TreeBroadPhase::treeFor(const TypedBroadPhaseHandle& object) const
{
    switch (object.kind()) {
    case BroadPhaseType::Phantom:
    case BroadPhaseType::Border:
        return PhantomTree;
    default:
        return DynamicTree;
    }
}

Vector4 TreeBroadPhase::linearVelocityOf(const TypedBroadPhaseHandle&) const { return {}; }

Aabb TreeBroadPhase::fromInteger(const AabbUint32& box) const
{
    const auto toWorld = [this](const std::uint32_t (&v)[3]) {
        return Vector4{float(std::int32_t(v[0])) * m_invScale.x + m_negOffsetLow.x,
                       float(std::int32_t(v[1])) * m_invScale.y + m_negOffsetLow.y,
                       float(std::int32_t(v[2])) * m_invScale.z + m_negOffsetLow.z, 0.0f};
    };
    return {toWorld(box.min), toWorld(box.max)};
}

Aabb TreeBroadPhase::storedAabb(const Leaf& leaf) const
{
    const Node& node = m_trees[leaf.tree()].nodes[std::size_t(leaf.node())];
    return {node.min, node.max};
}

// Puts an object (whose id is set) into its tree and the table.
void TreeBroadPhase::store(TypedBroadPhaseHandle* object, const Aabb& aabb)
{
    if (m_leaves.size() <= object->id)
        m_leaves.resize(std::size_t(object->id) + 1);
    Leaf& leaf = m_leaves[object->id];
    const TreeIndex tree = treeFor(*object);
    leaf.handle = object;
    leaf.set(tree, m_trees[tree].insert(object->id, aabb), int(object->id));
}

template <class Visit>
void TreeBroadPhase::visitOverlaps(const Aabb& aabb, bool withUserObjects, Visit&& visit) const
{
    const int lastTree = withUserObjects ? UserTree : FixedTree;
    for (int tree = PhantomTree; tree <= lastTree; ++tree) {
        const std::vector<Leaf>& table = tree == UserTree ? m_negativeLeaves : m_leaves;
        walkTree(m_trees[tree],
                 [&](const Node& node) { return overlaps(node.min, node.max, aabb.min, aabb.max); },
                 [&](const Node& node) { visit(table[node.leaf].handle); });
    }
}

namespace {
struct PairHash {
    std::size_t operator()(const std::pair<const void*, const void*>& p) const
    {
        return std::hash<const void*>()(p.first) * 31 + std::hash<const void*>()(p.second);
    }
};
using PairSet = std::unordered_set<std::pair<const void*, const void*>, PairHash>;
std::pair<const void*, const void*> pairKey(const BroadPhaseHandlePair& pair)
{
    return std::less<const void*>()(pair.a, pair.b) ? std::pair<const void*, const void*>(pair.a, pair.b)
                                                    : std::pair<const void*, const void*>(pair.b, pair.a);
}
} // namespace

// Every overlap of the given objects, a pair of two of them only once. The console walks
// a small temporary tree of the objects against itself and against each object tree.
// @func 0x009890A0 hkcdDynamicTree pair walk (tree against itself)
// @func 0x0098DAD0 hkcdDynamicTree pair walk (tree against tree)
void TreeBroadPhase::collectPairs(TypedBroadPhaseHandle* const* objects, int numObjects, Pairs& pairs) const
{
    PairSet seen;
    for (int i = 0; i < numObjects; ++i) {
        visitOverlaps(storedAabb(m_leaves[objects[i]->id]), false, [&](TypedBroadPhaseHandle* other) {
            const BroadPhaseHandlePair pair{objects[i], other};
            if (other != objects[i] && isPairWanted(*objects[i], *other) && (numObjects == 1 || seen.insert(pairKey(pair)).second))
                pairs.push_back(pair);
        });
    }
}

// @func 0x009907E8 hkpTreeBroadPhase::addObject
void TreeBroadPhase::addObject(TypedBroadPhaseHandle* object, const Aabb& aabb, Pairs& newPairs)
{
    addObjects(&object, &aabb, 1, newPairs);
}

// @func 0x0098E510 hkpTreeBroadPhase::addObject (integer box)
void TreeBroadPhase::addObject(TypedBroadPhaseHandle* object, const AabbUint32& aabb, Pairs& newPairs)
{
    addObject(object, fromInteger(aabb), newPairs);
}

// @func 0x0098F598 hkpTreeBroadPhase::addObjects
void TreeBroadPhase::addObjects(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects,
                                Pairs& newPairs)
{
    if (m_childBroadPhase)   // it numbers the objects and finds the pairs
        m_childBroadPhase->addObjects(objects, aabbs, numObjects, newPairs);
    for (int i = 0; i < numObjects; ++i) {
        if (!m_childBroadPhase)
            objects[i]->id = std::uint32_t(m_leaves.size());
        store(objects[i], aabbs[i]);
    }
    if (!m_childBroadPhase)
        collectPairs(objects, numObjects, newPairs);
}

// @func 0x0099A298 hkpTreeBroadPhase::removeObject
void TreeBroadPhase::removeObject(TypedBroadPhaseHandle* object, Pairs& delPairs)
{
    removeObjects(&object, 1, delPairs);
}

void TreeBroadPhase::renumber(std::uint32_t id)
{
    const Leaf& leaf = m_leaves[id];
    m_trees[leaf.tree()].nodes[std::size_t(leaf.node())].leaf = id;
}

// The table stays free of holes: the last objects take over the ids of the removed ones.
// @func 0x00999910 hkpTreeBroadPhase::removeObjects
void TreeBroadPhase::removeObjects(TypedBroadPhaseHandle* const* objects, int numObjects, Pairs& delPairs)
{
    if (!m_childBroadPhase)
        collectPairs(objects, numObjects, delPairs);
    for (int i = 0; i < numObjects; ++i) {
        Leaf& leaf = leafOf(*objects[i]);
        m_trees[leaf.tree()].remove(std::uint16_t(leaf.node()));
        leaf = Leaf{};
        if (m_childBroadPhase)
            continue;
        const std::uint32_t id = objects[i]->id;
        objects[i]->id = 0;
        if (id + 1 != m_leaves.size()) {
            m_leaves[id] = m_leaves.back();
            m_leaves[id].handle->id = id;
            renumber(id);
        }
        m_leaves.pop_back();
    }
    if (!m_childBroadPhase)
        return;
    // The child renumbers its objects the same way; follow it.
    m_childBroadPhase->removeObjects(objects, numObjects, delPairs);
    const std::size_t newSize = m_leaves.size() - std::size_t(numObjects);
    for (std::size_t i = newSize; i < m_leaves.size(); ++i) {
        if (!m_leaves[i].handle)
            continue;
        const std::uint32_t id = m_leaves[i].handle->id;
        m_leaves[id] = m_leaves[i];
        renumber(id);
    }
    m_leaves.resize(newSize);
}

// Fixed and keyframed objects rarely leave their box: it is stored large enough for some
// time of movement at their current speed, and only replaced once the object is outside.
// Every 128th update stores the exact box again, so that boxes shrink back. Other objects
// get their new box each time (with a small margin when the trees also find the pairs).
void TreeBroadPhase::updateStoredAabb(TypedBroadPhaseHandle* object, const Aabb& aabb)
{
    Leaf& leaf = leafOf(*object);
    leaf.set(leaf.tree(), leaf.node(), leaf.age() + 1);
    Aabb stored = aabb;
    const Vector4 margin{m_aabbMargin, m_aabbMargin, m_aabbMargin, 0.0f};
    if (leaf.tree() == FixedTree && leaf.age() != 0) {
        const Aabb old = storedAabb(leaf);
        if (contains(old.min, old.max, aabb.min, aabb.max))
            return;
        const Vector4 travel = linearVelocityOf(*object) * m_predictionTime;
        stored.min = minOf(aabb.min, aabb.min + travel) - margin;
        stored.max = maxOf(aabb.max, aabb.max + travel) + margin;
    } else if (!m_childBroadPhase) {
        stored.min = aabb.min - margin;
        stored.max = aabb.max + margin;
    }
    m_trees[leaf.tree()].reinsert(std::uint16_t(leaf.node()), stored);
}

void TreeBroadPhase::findPairs(TypedBroadPhaseHandle& object, Pairs& pairs) const
{
    TypedBroadPhaseHandle* const objects[1] = {&object};
    collectPairs(objects, 1, pairs);
}

void TreeBroadPhase::setAabbs(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects)
{
    for (int i = 0; i < numObjects; ++i)
        updateStoredAabb(objects[i], aabbs[i]);
}

// Without a child, the overlap changes are the difference between what the objects'
// stored boxes touched before and after. The console visits each tree with the old and
// the new box at once.
// @func 0x00997BC8 hkpTreeBroadPhase::updateAabbs
// @func 0x00992E40 hkcdDynamicTree walk (old and new box)
// @func 0x0098CDC0 hkcdDynamicTree walk (old and new box inside their union)
void TreeBroadPhase::updateAabbs(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects,
                                 Pairs& newPairs, Pairs& delPairs)
{
    Pairs before, after;
    if (m_childBroadPhase)
        m_childBroadPhase->updateAabbs(objects, aabbs, numObjects, newPairs, delPairs);
    else
        collectPairs(objects, numObjects, before);
    for (int i = 0; i < numObjects; ++i)
        updateStoredAabb(objects[i], aabbs[i]);
    if (m_childBroadPhase)
        return;
    collectPairs(objects, numObjects, after);

    PairSet had, has;
    for (const BroadPhaseHandlePair& pair : before)
        had.insert(pairKey(pair));
    for (const BroadPhaseHandlePair& pair : after) {
        has.insert(pairKey(pair));
        if (!had.count(pairKey(pair)))
            newPairs.push_back(pair);
    }
    for (const BroadPhaseHandlePair& pair : before) {
        if (!has.count(pairKey(pair)))
            delPairs.push_back(pair);
    }
}

// @func 0x0099AAB8 hkpTreeBroadPhase::updateAabbsUint32
void TreeBroadPhase::updateAabbs(TypedBroadPhaseHandle* const* objects, const AabbUint32* aabbs,
                                 int numObjects, Pairs& newPairs, Pairs& delPairs)
{
    std::vector<Aabb> world(static_cast<std::size_t>(numObjects));
    std::transform(aabbs, aabbs + numObjects, world.begin(),
                   [this](const AabbUint32& box) { return fromInteger(box); });
    updateAabbs(objects, world.data(), numObjects, newPairs, delPairs);
}

// @func 0x00992450 hkpTreeBroadPhase::reQuerySingleObject
void TreeBroadPhase::reQuerySingleObject(const TypedBroadPhaseHandle& object, Pairs& pairs) const
{
    if (m_childBroadPhase) {
        m_childBroadPhase->reQuerySingleObject(object, pairs);
        return;
    }
    Aabb box;
    getAabb(object, box);
    visitOverlaps(box, true, [&](TypedBroadPhaseHandle* other) {
        pairs.push_back({const_cast<TypedBroadPhaseHandle*>(&object), other});
    });
}

// @func 0x00991FD0 hkpTreeBroadPhase::querySingleAabb
// @func 0x009917E8 hkcdDynamicTree walk (box query)
// @func 0x00992670 hkcdDynamicTree walk (box query for a removed object)
void TreeBroadPhase::querySingleAabb(const Aabb& aabb, Pairs& pairs) const
{
    visitOverlaps(aabb, true, [&](TypedBroadPhaseHandle* other) { pairs.push_back({nullptr, other}); });
}

// @func 0x00992170 hkpTreeBroadPhase::querySingleAabb (collector)
void TreeBroadPhase::querySingleAabb(const Aabb& aabb, BroadPhaseHandleCollector& collector) const
{
    if (m_childBroadPhase) {
        m_childBroadPhase->querySingleAabb(aabb, collector);
        return;
    }
    // Collected first: the collector may change the broad phase.
    Pairs found;
    querySingleAabb(aabb, found);
    for (const BroadPhaseHandlePair& pair : found)
        collector.addBroadPhaseHandle(pair.b, 0);
}

// @func 0x0098D7C8 hkpTreeBroadPhase::getAllAabbs
void TreeBroadPhase::getAllAabbs(std::vector<Aabb>& out) const
{
    if (m_childBroadPhase) {
        m_childBroadPhase->getAllAabbs(out);
        return;
    }
    out.clear();
    for (const Tree& tree : m_trees)
        walkTree(tree, [](const Node&) { return true; }, [&](const Node& node) { out.push_back({node.min, node.max}); });
}

// @func 0x00988F00 hkpTreeBroadPhase::areAabbsOverlapping
bool TreeBroadPhase::areAabbsOverlapping(const TypedBroadPhaseHandle& a, const TypedBroadPhaseHandle& b) const
{
    // User objects (negative ids) are unknown to the child.
    if (m_childBroadPhase && std::int32_t(a.id) >= 0 && std::int32_t(b.id) >= 0)
        return m_childBroadPhase->areAabbsOverlapping(a, b);
    Aabb boxA, boxB;
    getAabb(a, boxA);
    getAabb(b, boxB);
    return overlaps(boxA.min, boxA.max, boxB.min, boxB.max);
}

// The child decides how far things really move (it works on a grid).
// @func 0x00997460 hkpTreeBroadPhase::shiftAllObjects
void TreeBroadPhase::shiftAllObjects(const Vector4& shiftDistance, Vector4& effectiveShiftDistanceOut,
                                     Pairs& newPairs)
{
    if (!m_childBroadPhase)
        return;
    m_childBroadPhase->shiftAllObjects(shiftDistance, effectiveShiftDistanceOut, newPairs);
    for (const Leaf& leaf : m_leaves) {
        if (leaf.node() == 0)
            continue;
        Aabb box = storedAabb(leaf);
        box.min = box.min + effectiveShiftDistanceOut;
        box.max = box.max + effectiveShiftDistanceOut;
        m_trees[leaf.tree()].reinsert(std::uint16_t(leaf.node()), box);
    }
}

// @func 0x00988980 hkpTreeBroadPhase::defragment
void TreeBroadPhase::defragment()
{
    if (!m_childBroadPhase)
        return;
    m_childBroadPhase->defragment();   // may renumber the objects
    std::vector<Leaf> packed(m_leaves.size());
    for (const Leaf& leaf : m_leaves) {
        if (leaf.handle)
            packed[leaf.handle->id] = leaf;
    }
    while (packed.size() > 1 && !packed.back().handle)
        packed.pop_back();
    m_leaves = std::move(packed);
    for (std::uint32_t id = 0; id < m_leaves.size(); ++id) {
        if (m_leaves[id].handle)
            renumber(id);
    }
    m_leaves.shrink_to_fit();
    m_negativeLeaves.shrink_to_fit();
}

// NOTE: the name is the port's; the console calls it through a function pointer.
// @func 0x009939D8 hkpTreeBroadPhase incremental optimisation step
void TreeBroadPhase::optimizeTrees(float deltaTime)
{
    m_predictionTime = deltaTime * m_numStepsPredicted;
    const auto forEachObjectTree = [&](auto&& fn) {
        for (int tree = PhantomTree; tree < kNumTrees; ++tree) {
            std::vector<Leaf>& table = tree == UserTree ? m_negativeLeaves : m_leaves;
            fn(m_trees[tree], [&table](std::uint32_t id, std::uint16_t node) {
                Leaf& leaf = table[id];
                leaf.set(leaf.tree(), node, leaf.age());
            });
        }
    };
    if (m_optimizedPerStep > 0.0f) {
        for (int tree = PhantomTree; tree < kNumTrees; ++tree)
            m_trees[tree].optimize(int(m_optimizedPerStep * float(m_trees[tree].numLeaves) + 0.5f));
    }
    if (m_nodesSortedPerStep > 0)
        forEachObjectTree([&](Tree& tree, auto&& leafMoved) { tree.sortNodes(m_nodesSortedPerStep, leafMoved); });
    if (!m_isBuilt) {
        forEachObjectTree([](Tree& tree, auto&& leafMoved) { tree.rebuild(leafMoved); });
        m_isBuilt = true;
    }
}

// --- casts --------------------------------------------------------------------------------------

namespace {

// A segment against boxes, as far as `fraction` of its length.
class SegmentTest {
public:
    SegmentTest(const Vector4& from, const Vector4& to, const Vector4& halfExtents)
        : m_from{from.x, from.y, from.z}, m_path{to.x - from.x, to.y - from.y, to.z - from.z},
          m_half{halfExtents.x, halfExtents.y, halfExtents.z} {}

    bool touches(const TreeBroadPhase::Node& node) const
    {
        const float lo[3] = {node.min.x, node.min.y, node.min.z};
        const float hi[3] = {node.max.x, node.max.y, node.max.z};
        float enter = 0.0f, leave = fraction;
        for (int i = 0; i < 3; ++i) {
            const float slabLo = lo[i] - m_half[i] - m_from[i];
            const float slabHi = hi[i] + m_half[i] - m_from[i];
            if (m_path[i] == 0.0f) {
                if (slabLo > 0.0f || slabHi < 0.0f)
                    return false;
                continue;
            }
            const float a = slabLo / m_path[i], b = slabHi / m_path[i];
            enter = std::max(enter, std::min(a, b));
            leave = std::min(leave, std::max(a, b));
        }
        return enter <= leave;
    }

    float fraction = 1.0f;

private:
    float m_from[3];
    float m_path[3];
    float m_half[3];
};

} // namespace

// The console walks up to four rays through the trees together; the result per ray is
// the same. NOTE: its callers may also pass one collector per ray (a stride); here the
// cast index tells the rays apart.
// @func 0x0098B770 hkpTreeBroadPhase::castRay
// @func 0x00989900 hkcdDynamicTree walk (one ray)
// @func 0x0098A2F8 hkcdDynamicTree walk (four rays)
void TreeBroadPhase::castRay(const BroadPhaseCastRayInput& input, BroadPhaseHandleCollector& collector) const
{
    for (int cast = 0; cast < input.numCasts; ++cast) {
        SegmentTest ray(input.from, input.to[cast], Vector4{});
        for (int tree = PhantomTree; tree <= UserTree; ++tree) {
            const std::vector<Leaf>& table = tree == UserTree ? m_negativeLeaves : m_leaves;
            walkTree(m_trees[tree], [&](const Node& node) { return ray.touches(node); },
                     [&](const Node& node) {
                         const float reach = collector.addBroadPhaseHandle(table[node.leaf].handle, cast);
                         ray.fraction = std::min(ray.fraction, reach);
                     });
        }
    }
}

// @func 0x0098CA48 hkpTreeBroadPhase::castAabb
// @func 0x0098C008 hkcdDynamicTree walk (moving box)
void TreeBroadPhase::castAabb(const BroadPhaseCastAabbInput& input, BroadPhaseHandleCollector& collector) const
{
    SegmentTest box(input.from, input.to, input.halfExtents);
    for (int tree = PhantomTree; tree <= UserTree; ++tree) {
        const std::vector<Leaf>& table = tree == UserTree ? m_negativeLeaves : m_leaves;
        walkTree(m_trees[tree], [&](const Node& node) { return box.touches(node); },
                 [&](const Node& node) {
                     const float reach = collector.addBroadPhaseHandle(table[node.leaf].handle, 0);
                     box.fraction = std::min(box.fraction, reach);
                 });
    }
}

} // namespace hk
