// hkpTreeBroadPhase: Havok's AABB-tree broad phase. In the console build it keeps a
// child broad phase (the 3-axis sweep) and hands the AABB cache queries to it.
#pragma once
#include "middleware/havok/hkBroadPhaseBase.h"
#include "middleware/havok/hkBroadPhaseQueries.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "middleware/havok/hkMath.h"

namespace hk {

struct Aabb;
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

// The whole broad-phase interface.
class BroadPhase : public BroadPhaseAabbCacheQueries, public BroadPhaseObjects, public BroadPhaseQueries {};

// hkpTreeBroadPhase: keeps every object's box in one of a few dynamic AABB trees. It
// can work alone, or next to another broad phase (its "child"): the child then finds the
// overlapping pairs and the trees only answer casts and box queries quickly.
class TreeBroadPhase : public BroadPhaseBase, public BroadPhase {
public:
    // hkpBroadPhase part as the console's constructor (0x00988C40) sets it up:
    // type 2 (tree), 0xE0-byte handles' owner size, capabilities 7.
    explicit TreeBroadPhase(std::shared_ptr<BroadPhase> child = nullptr);
    ~TreeBroadPhase() override;

    // --- objects (BroadPhaseObjects) ---
    void addObject(TypedBroadPhaseHandle* object, const Aabb& aabb, Pairs& newPairs);
    // The box in the broad phase's 32-bit integer space.
    void addObject(TypedBroadPhaseHandle* object, const AabbUint32& aabb, Pairs& newPairs);
    void addObjects(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects,
                    Pairs& newPairs) override;
    void removeObject(TypedBroadPhaseHandle* object, Pairs& delPairs);
    void removeObjects(TypedBroadPhaseHandle* const* objects, int numObjects, Pairs& delPairs) override;
    void updateAabbs(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects, Pairs& newPairs,
                     Pairs& delPairs) override;
    void updateAabbs(TypedBroadPhaseHandle* const* objects, const AabbUint32* aabbs, int numObjects,
                     Pairs& newPairs, Pairs& delPairs);
    void reQuerySingleObject(const TypedBroadPhaseHandle& object, Pairs& pairs) const override;
    // PC: moves objects without working out what that changes (for a tree without a child).
    void setAabbs(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects);
    // PC: the object's pairs as an update would report them: wanted ones, not with itself.
    void findPairs(TypedBroadPhaseHandle& object, Pairs& pairs) const;
    // Pairs every object the box touches with a null first handle.
    void querySingleAabb(const Aabb& aabb, Pairs& pairs) const;
    void getAllAabbs(std::vector<Aabb>& out) const override;
    bool areAabbsOverlapping(const TypedBroadPhaseHandle& a, const TypedBroadPhaseHandle& b) const override;
    void shiftAllObjects(const Vector4& shiftDistance, Vector4& effectiveShiftDistanceOut,
                         Pairs& newPairs) override;
    // Drops unused object table entries and gives back spare memory.
    void defragment() override;
    // Once per step: improves the trees a little (the first time they are built anew) and
    // sets how far ahead the boxes of moving fixed bodies look.
    void optimizeTrees(float deltaTime);

    // --- queries (BroadPhaseQueries) ---
    void castRay(const BroadPhaseCastRayInput& input, BroadPhaseHandleCollector& collector) const override;
    void castAabb(const BroadPhaseCastAabbInput& input, BroadPhaseHandleCollector& collector) const override;
    void querySingleAabb(const Aabb& aabb, BroadPhaseHandleCollector& collector) const override;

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
    enum TreeIndex { UnusedTree = 0, PhantomTree = 1, DynamicTree = 2, FixedTree = 3, UserTree = 4 };
    struct Node {
        Vector4 min;
        Vector4 max;
        // On the console these sit in the w components of the box.
        std::uint16_t parent = 0;
        std::uint16_t children[2] = {0, 0};   // a leaf has no second child ...
        std::uint32_t leaf = 0;               // ... but the id of its object

        bool isLeaf() const { return children[1] == 0; }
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

        // Adds a leaf next to the node its box fits best; returns its node.
        std::uint16_t insert(std::uint32_t leafId, const Aabb& aabb);
        void remove(std::uint16_t node);
        // Moves a leaf to where its new box fits; the node index stays.
        void reinsert(std::uint16_t node, const Aabb& aabb);

        // Takes `count` leaves, a different one each time, out and puts them back in near
        // where they were: over many calls the tree recovers from moved boxes.
        void optimize(int count);
        // Goes down `count` paths and swaps nodes until parents come before their children
        // in memory. leafMoved(id, node) is told where leaves go.
        void sortNodes(int count, const std::function<void(std::uint32_t, std::uint16_t)>& leafMoved);
        // Builds the tree anew from its leaves (surface area heuristic), its nodes in
        // depth-first order and without unused ones in between.
        void rebuild(const std::function<void(std::uint32_t, std::uint16_t)>& leafMoved);

    private:
        std::uint32_t m_optimizePath = 0;   // +0x14 the next leaf optimize() goes to
        std::uint32_t m_sortPath = 0;       // +0x1C and path sortNodes() takes: a bit per level
        std::uint16_t allocateNode();
        void freeNode(std::uint16_t node);
        // Hangs an initialised leaf in somewhere below `start`.
        void link(std::uint16_t leaf, std::uint16_t start);
        // Takes it (and its parent node) out; returns the lowest node that still spans it
        // (or the root).
        std::uint16_t unlink(std::uint16_t leaf);
        void swapNodes(std::uint16_t a, std::uint16_t b);
    };
    // Where an object of the tree sits: the tree (4 bits at bit 7) and node (16 bits
    // at bit 11) packed into one word.
    struct Leaf {
        TypedBroadPhaseHandle* handle = nullptr;
        std::uint32_t nodeRef = 0;
        // Updates since the box was last stored tightly (7 bits, fixed objects only).
        int age() const { return int(nodeRef & 0x7F); }
        int tree() const { return int((nodeRef >> 7) & 0xF); }
        int node() const { return int((nodeRef >> 11) & 0xFFFF); }
        void set(int treeIndex, int nodeIndex, int age)
        {
            nodeRef = std::uint32_t(nodeIndex) << 11 | std::uint32_t(treeIndex) << 7 | std::uint32_t(age & 0x7F);
        }
    };

protected:
    // How an object behaves, as far as the trees care: which tree it lives in, and for
    // fixed / keyframed bodies (which rarely move) how fast they are going. The console
    // reads the motion of the entity behind the handle; collidables of the port do not
    // lead to one, so owners that know better override these.
    virtual TreeIndex treeFor(const TypedBroadPhaseHandle& object) const;
    virtual Vector4 linearVelocityOf(const TypedBroadPhaseHandle& object) const;

protected:
    // PC: whether the user of the tree wants to hear of this pair at all; asked for every overlap found.
    virtual bool isPairWanted(const TypedBroadPhaseHandle& /*a*/, const TypedBroadPhaseHandle& /*b*/) const { return true; }

private:
    Leaf& leafOf(const TypedBroadPhaseHandle& object) { return m_leaves[object.id]; }
    void store(TypedBroadPhaseHandle* object, const Aabb& aabb);
    void updateStoredAabb(TypedBroadPhaseHandle* object, const Aabb& aabb);
    // The leaf's node has moved to table entry `id`.
    void renumber(std::uint32_t id);
    Aabb storedAabb(const Leaf& leaf) const;
    Aabb fromInteger(const AabbUint32& aabb) const;
    // Calls visit(handle) for every object under `aabb` in the trees that take part in
    // pair finding (user objects only when asked for).
    template <class Visit>
    void visitOverlaps(const Aabb& aabb, bool withUserObjects, Visit&& visit) const;
    void collectPairs(TypedBroadPhaseHandle* const* objects, int numObjects, Pairs& pairs) const;

    Tree m_trees[kNumTrees];                                   // +0x20, 0x20 each
    std::vector<Leaf> m_leaves;                                // +0xC0 (ids 0, 1, ...)
    std::vector<Leaf> m_negativeLeaves;                        // +0xCC (ids -1, -2, ... counted back from the end)
    std::uint32_t m_capabilities = 0;                          // +0x0C
    Vector4 m_extentsMin;                                      // +0x100
    Vector4 m_extentsMax;                                      // +0x110
    Vector4 m_negOffsetLow;                                    // +0xF0 (w kept)
    Vector4 m_invScale;                                        // +0x120 (w = 1)
    float m_aabbMargin = 0.01f;                                // +0xE0 how much stored boxes are grown
    float m_predictionTime = 0.5f;                             // +0xFC boxes of moving fixed bodies cover this
    float m_optimizedPerStep = 1.0f / 60.0f;                   // +0xE4 the part of each tree's leaves
    float m_numStepsPredicted = 2.0f;                          // +0xE8
    int m_nodesSortedPerStep = 0;                              // +0xEC paths per tree
    std::shared_ptr<BroadPhase> m_childBroadPhase;             // +0x130
    bool m_isBuilt = false;                                    // +0x134 the first full build is done
};

} // namespace hk
