// hkp3AxisSweep: Havok's sort-and-sweep broad phase. Every object has a start and an end
// point in one sorted list per axis (16-bit quantised coordinates). Two boxes overlap
// when their points interleave on all three axes, so when objects move it is enough to
// re-sort the lists and look at which points pass each other.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkBroadPhaseBase.h"
#include "middleware/havok/hkTreeBroadPhase.h"

namespace hk {

class ThreeAxisSweep : public BroadPhaseBase, public BroadPhase {
public:
    // hkpBroadPhase part: type 0 (sweep and prune), 0xE0, capabilities 0x101B. Objects
    // outside the world box are treated as lying on its edge.
    // NOTE: the console can also place "markers" along the x axis, each remembering the
    // boxes it lies in, so that single queries need not start at the front of the list.
    // That is purely a shortcut; the port has none.
    ThreeAxisSweep(const Vector4& worldMin, const Vector4& worldMax);
    ~ThreeAxisSweep() override;

    // --- objects (BroadPhaseObjects) ---
    void addObject(TypedBroadPhaseHandle* object, const Aabb& aabb, Pairs& newPairs);
    void addObject(TypedBroadPhaseHandle* object, const BoundingVolumeData& aabb, Pairs& newPairs);
    void addObjects(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects,
                    Pairs& newPairs) override;
    void removeObject(TypedBroadPhaseHandle* object, Pairs& delPairs);
    void removeObjects(TypedBroadPhaseHandle* const* objects, int numObjects, Pairs& delPairs) override;
    void updateAabbs(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects, Pairs& newPairs,
                     Pairs& delPairs) override;
    void updateAabbs(TypedBroadPhaseHandle* const* objects, const BoundingVolumeData* aabbs, int numObjects,
                     Pairs& newPairs, Pairs& delPairs);
    void reQuerySingleObject(const TypedBroadPhaseHandle& object, Pairs& pairs) const override;
    // Pairs every object the box touches with a null first handle.
    void querySingleAabb(const Aabb& aabb, Pairs& pairs) const;
    void getAllAabbs(std::vector<Aabb>& out) const override;
    // Whether the quantised boxes of two objects overlap (touching counts).
    bool areAabbsOverlapping(const TypedBroadPhaseHandle& a, const TypedBroadPhaseHandle& b) const override;
    void shiftAllObjects(const Vector4& shiftDistance, Vector4& effectiveShiftDistanceOut,
                         Pairs& newPairs) override;
    // Moves the covered world instead: its position changes, the objects stay.
    void shiftBroadPhase(const Vector4& shiftDistance, Vector4& effectiveShiftDistanceOut, Pairs& newPairs);
    // Renumbers the objects along the x axis, so that neighbours are close in memory.
    void defragment() override;

    // --- queries (BroadPhaseQueries) ---
    // Objects come up in the order the ray / the moving box reaches them.
    void castRay(const BroadPhaseCastRayInput& input, BroadPhaseHandleCollector& collector) const override;
    void castAabb(const BroadPhaseCastAabbInput& input, BroadPhaseHandleCollector& collector) const override;
    void querySingleAabb(const Aabb& aabb, BroadPhaseHandleCollector& collector) const override;

    // --- BroadPhaseAabbCacheQueries ---
    const BroadPhaseAabbCacheQueries* getCapabilityDelegate(std::uint32_t capability) const override;
    void getExtents(Vector4& worldMinOut, Vector4& worldMaxOut) const override;
    // Bytes needed by an AABB cache over all live nodes.
    int getAabbCacheSize() const override;
    void calcAabbCache(const Aabb& aabb, BroadPhaseAabbCache* cacheOut) const override;
    void calcAabbCache(const Array<Collidable*>& overlapping, BroadPhaseAabbCache* cacheOut) const override;
    int getNumObjects() const override { return int(m_nodes.size()) - 1; }
    void getAabb(const TypedBroadPhaseHandle& object, Aabb& aabbOut) const override;
    // The box all coordinates are kept in.
    void getContentAabb(Vector4& minOut, Vector4& maxOut) const override;
    void set32BitOffsetAndScale(const Vector4& offsetLow, const Vector4& offsetHigh, const Vector4& scale) override;

private:
    // hkpBpEndPoint: start points have even coordinates, end points odd ones.
    struct EndPoint {
        std::uint16_t value;
        std::uint16_t node;

        bool isMax() const { return value & 1; }
        friend bool operator<(const EndPoint& a, const EndPoint& b)
        {
            return a.value != b.value ? a.value < b.value : a.node < b.node;
        }
    };
    // hkpBpNode: where the object's points are in the lists. Node 0 stands for the world.
    struct Node {
        std::uint16_t min[3] = {0, 0, 0};
        std::uint16_t max[3] = {0, 0, 0};
        TypedBroadPhaseHandle* handle = nullptr;
    };
    // A box in list coordinates.
    struct QuantizedBox {
        std::uint16_t min[3];
        std::uint16_t max[3];
    };
    using Axis = std::vector<EndPoint>;   // hkpBpAxis
    class PairChanges;

    static constexpr int kCacheHeaderSize = 0x24;
    static constexpr int kCacheBytesPerNode = 0x18;

    QuantizedBox quantize(const Aabb& aabb) const;
    static QuantizedBox quantize(const BoundingVolumeData& aabb);
    BoundingVolumeData toInteger(const Aabb& aabb) const;
    Aabb boxOf(const Node& node) const;
    static bool overlap(const Node& a, const Node& b);
    std::uint16_t& pointIndex(const EndPoint& point, int axis)
    {
        Node& node = m_nodes[point.node];
        return point.isMax() ? node.max[axis] : node.min[axis];
    }
    // Rewrites the nodes' list positions from `first` on.
    void renumberPoints(int axis, std::size_t first = 0);
    void insert(TypedBroadPhaseHandle* object, const QuantizedBox& box);
    void addQuantized(TypedBroadPhaseHandle* const* objects, const QuantizedBox* boxes, int numObjects,
                      Pairs& newPairs);
    void updateQuantized(TypedBroadPhaseHandle* const* objects, const QuantizedBox* boxes, int numObjects,
                         Pairs& newPairs, Pairs& delPairs);
    // Gives one point a new coordinate and lets it change places with its neighbours
    // until the list is sorted again.
    void movePoint(int axis, std::uint16_t index, std::uint16_t newValue, PairChanges& changes);
    // Calls visit(node) for each object whose box touches `box`.
    template <class Visit>
    void visitOverlaps(const QuantizedBox& box, Visit&& visit) const;
    void sweep(const Vector4& from, const Vector4& to, const Vector4& halfExtents, int castIndex,
               const BroadPhaseAabbCache* cache, BroadPhaseHandleCollector& collector) const;

    Vector4 m_worldMin;              // +0x20
    Vector4 m_worldMax;              // +0x30
    Vector4 m_offsetLow16;           // +0x40 added before scaling
    Vector4 m_offsetHigh16;          // +0x50 the same for end points, rounding them up
    Vector4 m_scale16;               // +0x60
    Vector4 m_offsetLow32;           // +0x70 the 32-bit frame collidables keep their boxes in
    Vector4 m_offsetHigh32;          // +0x80
    Vector4 m_scale32;               // +0x90
    std::vector<Node> m_nodes;       // +0xA0
    Axis m_axes[3];                  // +0xAC
};

} // namespace hk
