// The parts of hkpBroadPhase's interface that move objects and answer box / ray / cast
// queries, with the inputs and collectors they use.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkBroadPhaseListeners.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkMath.h"

namespace hk {

// hkpBroadPhaseCastCollector's interface: receives the objects a query touches.
class BroadPhaseHandleCollector {
public:
    virtual ~BroadPhaseHandleCollector() = default;
    // One touched handle. For casts, the returned fraction says how much of cast
    // `castIndex` still matters.
    virtual float addBroadPhaseHandle(const TypedBroadPhaseHandle* handle, int castIndex) = 0;
};

// The objects near a box, remembered by hkpBroadPhase::calcAabbCache: casts that stay
// inside the box can be answered from it. The caller provides getAabbCacheSize() bytes.
// NOTE: the console stores cut-down copies of the sorted endpoint lists; the port only
// needs to know which objects are in there.
struct BroadPhaseAabbCache {
    std::int32_t numObjects;
    std::uint32_t objectIds[1];   // numObjects of them
};

// hkpBroadPhase::hkpCastRayInput: one start point, any number of end points.
struct BroadPhaseCastRayInput {
    Vector4 from;
    int numCasts = 1;             // +0x10
    const Vector4* to = nullptr;  // +0x14
    const BroadPhaseAabbCache* aabbCache = nullptr;   // +0x1C, optional
};
// hkpBroadPhase::hkpCastAabbInput
struct BroadPhaseCastAabbInput {
    Vector4 from;          // the box's centre
    Vector4 to;
    Vector4 halfExtents;
    const BroadPhaseAabbCache* aabbCache = nullptr;   // +0x30, optional
};

// Box / ray / cast queries.
class BroadPhaseQueries {
public:
    virtual ~BroadPhaseQueries() = default;
    // Calls the collector for each object the rays / the moving box / the box touch.
    // The collector's return value shortens the cast it was given for.
    virtual void castRay(const BroadPhaseCastRayInput& input, BroadPhaseHandleCollector& collector) const = 0;
    virtual void castAabb(const BroadPhaseCastAabbInput& input, BroadPhaseHandleCollector& collector) const = 0;
    virtual void querySingleAabb(const Aabb& aabb, BroadPhaseHandleCollector& collector) const = 0;
};

// Object management. Overlap changes come back as handle pairs, each pair once.
class BroadPhaseObjects {
public:
    using Pairs = std::vector<BroadPhaseHandlePair>;

    virtual ~BroadPhaseObjects() = default;
    virtual void addObjects(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects,
                            Pairs& newPairs) = 0;
    virtual void removeObjects(TypedBroadPhaseHandle* const* objects, int numObjects, Pairs& delPairs) = 0;
    virtual void updateAabbs(TypedBroadPhaseHandle* const* objects, const Aabb* aabbs, int numObjects,
                             Pairs& newPairs, Pairs& delPairs) = 0;
    // Pairs `object` with everything its box touches.
    virtual void reQuerySingleObject(const TypedBroadPhaseHandle& object, Pairs& pairs) const = 0;
    virtual void getAllAabbs(std::vector<Aabb>& out) const = 0;
    virtual bool areAabbsOverlapping(const TypedBroadPhaseHandle& a, const TypedBroadPhaseHandle& b) const = 0;
    // Moves every box; objects squashed together at the edge of the world become new pairs.
    virtual void shiftAllObjects(const Vector4& shiftDistance, Vector4& effectiveShiftDistanceOut,
                                 Pairs& newPairs) = 0;
    virtual void defragment() {}
};

} // namespace hk
