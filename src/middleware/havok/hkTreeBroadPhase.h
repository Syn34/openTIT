// hkpTreeBroadPhase: Havok's AABB-tree broad phase. In the console build it keeps a
// child broad phase (the 3-axis sweep) and hands the AABB cache queries to it.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace hk {

struct Aabb;
struct BroadPhaseAabbCache;
template <typename T> class Array;
struct Collidable;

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
};

class TreeBroadPhase : public BroadPhaseAabbCacheQueries {
public:
    const BroadPhaseAabbCacheQueries* getCapabilityDelegate(std::uint32_t capability) const override;
    // The child's extents when there is one, else the tree's own.
    void getExtents(Vector4& worldMinOut, Vector4& worldMaxOut) const override;
    int getAabbCacheSize() const override;
    void calcAabbCache(const Aabb& aabb, BroadPhaseAabbCache* cacheOut) const override;
    void calcAabbCache(const Array<Collidable*>& overlapping, BroadPhaseAabbCache* cacheOut) const override;
    // Not supported by the tree: warns and reports no shift.
    void shiftBroadPhase(const Vector4& shiftDistance, Vector4& effectiveShiftDistanceOut,
                         Array<Collidable*>& newCollidablesOutsideTheBroadPhase);

private:
    std::uint32_t m_capabilities = 0;                          // +0x0C
    Vector4 m_extentsMin;                                      // +0x100
    Vector4 m_extentsMax;                                      // +0x110
    BroadPhaseAabbCacheQueries* m_childBroadPhase = nullptr;   // +0x130
};

} // namespace hk
