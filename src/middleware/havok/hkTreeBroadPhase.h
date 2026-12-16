// hkpTreeBroadPhase: Havok's AABB-tree broad phase. In the console build it keeps a
// child broad phase (the 3-axis sweep) and hands the AABB cache queries to it.
#pragma once
#include "middleware/havok/hkBroadPhaseBase.h"
#include <cstdint>
#include <vector>

#include "middleware/havok/hkMath.h"

namespace hk {

struct Aabb;
struct BroadPhaseAabbCache;
template <typename T> class Array;
struct Collidable;
struct TypedBroadPhaseHandle;

// The hkpBroadPhase interface parts the tree broad phase forwards: capability lookup
// (slot 5), world extents (slot 25) and the AABB cache (slots 27-29).
class BroadPhaseAabbCacheQueries {
public:
    virtual ~BroadPhaseAabbCacheQueries() = default;
    // The broad phase that implements `capability` (this one, a child, or null).
    virtual const BroadPhaseAabbCacheQueries* getCapabilityDelegate(std::uint32_t capability) const = 0;
    virtual void getExtents(Vector4& worldMinOut, Vector4& worldMaxOut) const = 0;
    // Bytes needed for an AABB cache (0 when the broad phase keeps none).
    virtual int getAabbCacheSize() const = 0;
    // Fill a cache with everything overlapping `aabb`.
    virtual void calcAabbCache(const Aabb& aabb, BroadPhaseAabbCache* cacheOut) const = 0;
    // Fill a cache from an already known list of overlapping collidables.
    virtual void calcAabbCache(const Array<Collidable*>& overlapping, BroadPhaseAabbCache* cacheOut) const = 0;
    // Objects held (slot 11) and the AABB of one of them (slot 17).
    // NOTE: defaults for broad phases that keep no objects of their own.
    virtual int getNumObjects() const { return 0; }
    virtual void getAabb(const TypedBroadPhaseHandle& object, Aabb& aabbOut) const;
    // The box around everything the broad phase holds (inverted / empty box when it
    // holds nothing). NOTE: Havok name inferred.
    virtual void getContentAabb(Vector4& minOut, Vector4& maxOut) const;
    // Sets the 32-bit quantisation frame: the world extents and the scale.
    virtual void set32BitOffsetAndScale(const Vector4& offsetLow, const Vector4& offsetHigh, const Vector4& scale) {}
};

class TreeBroadPhase : public BroadPhaseBase, public BroadPhaseAabbCacheQueries {
public:
    // hkpBroadPhase part as the console's constructor (0x00988C40) sets it up:
    // type 2 (tree), 0xE0-byte handles' owner size, capabilities 7.
    TreeBroadPhase() : BroadPhaseBase(2, 0xE0, 7) {}

    const BroadPhaseAabbCacheQueries* getCapabilityDelegate(std::uint32_t capability) const override;
    // The child's extents when there is one, else the tree's own.
    void getExtents(Vector4& worldMinOut, Vector4& worldMaxOut) const override;
    int getAabbCacheSize() const override;
    void calcAabbCache(const Aabb& aabb, BroadPhaseAabbCache* cacheOut) const override;
    void calcAabbCache(const Array<Collidable*>& overlapping, BroadPhaseAabbCache* cacheOut) const override;
    // Not supported by the tree: warns and reports no shift.
    void shiftBroadPhase(const Vector4& shiftDistance, Vector4& effectiveShiftDistanceOut,
                         Array<Collidable*>& newCollidablesOutsideTheBroadPhase);

    int getNumObjects() const override;
    // Without a child every object lives in the tree; with one, only negative ids do.
    void getAabb(const TypedBroadPhaseHandle& object, Aabb& aabbOut) const override;
    // The child's when there is one, else the union of the trees' root boxes.
    void getContentAabb(Vector4& minOut, Vector4& maxOut) const override;
    // Passed on to the child; the tree keeps the extents (offsets) and the inverse scale.
    void set32BitOffsetAndScale(const Vector4& offsetLow, const Vector4& offsetHigh, const Vector4& scale) override;

    // One AABB tree per object kind (entities, phantoms, borders, ...).
    static constexpr int kNumTrees = 5;
    struct Node {
        Vector4 min;
        Vector4 max;
    };
    struct Tree {
        std::vector<Node> nodes;
        int numLeaves = 0;
        std::uint16_t root = 0;   // +0x18; 0: the tree is empty
        // Node pool free list (+0x0C): index of the first unused node, 0 when none.
        // freeNext[i] links unused node i to the next one (the console keeps the
        // link in the node's first halfword).
        std::uint16_t firstFree = 0;
        std::vector<std::uint16_t> freeNext;
        // Makes room for at least `count` more nodes: the pool grows (at least
        // doubling, node 0 stays the null node) and every new slot joins the
        // free list. Always succeeds on PC (the console reports a failed
        // allocation).
        bool growNodePool(int count);
    };
    // Where an object of the tree sits: the tree (4 bits at bit 7) and node (16 bits
    // at bit 11) packed into one word.
    struct Leaf {
        std::uint32_t handle;
        std::uint32_t nodeRef;
        int tree() const { return int((nodeRef >> 7) & 0xF); }
        int node() const { return int((nodeRef >> 11) & 0xFFFF); }
    };

private:
    Tree m_trees[kNumTrees];                                   // +0x20, 0x20 each
    std::vector<Leaf> m_leaves;                                // +0xC0 (ids 0, 1, ...)
    std::vector<Leaf> m_negativeLeaves;                        // +0xCC (ids -1, -2, ... counted back from the end)
    std::uint32_t m_capabilities = 0;                          // +0x0C
    Vector4 m_extentsMin;                                      // +0x100
    Vector4 m_extentsMax;                                      // +0x110
    Vector4 m_negOffsetLow;                                    // +0xF0 (w kept)
    Vector4 m_invScale;                                        // +0x120 (w = 1)
    BroadPhaseAabbCacheQueries* m_childBroadPhase = nullptr;   // +0x130
};

} // namespace hk
