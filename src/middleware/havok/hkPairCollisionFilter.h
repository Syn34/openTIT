// hkpPairCollisionFilter and hkpConstraintCollisionFilter: collision filters that
// disable collisions between explicitly listed entity pairs (the constraint filter fills
// the list from the constraints added to the world). The port's collision filtering
// lives in sly::physics; these classes only model what the Havok objects own so they
// can be torn down: the pair table and a counted reference to an optional child filter.
#pragma once
#include <cstdint>

#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkArray.h"

namespace sly { namespace physics { class Body; } }

namespace hk {

// hkpCollisionFilter's interface bases (collidable/collidable, shape collection,
// ray/shape collection and ray/collidable filters) carry no state.
struct CollidableCollidableFilter { virtual ~CollidableCollidableFilter() = default; };
struct ShapeCollectionFilter { virtual ~ShapeCollectionFilter() = default; };
struct RayShapeCollectionFilter { virtual ~RayShapeCollectionFilter() = default; };
struct RayCollidableFilter { virtual ~RayCollidableFilter() = default; };

class CollisionFilter : public ReferencedObject,
                        public CollidableCollidableFilter,
                        public ShapeCollectionFilter,
                        public RayShapeCollectionFilter,
                        public RayCollidableFilter {
public:
    // Deleting destructor (the class is abstract; this runs for objects whose most
    // derived destructor ends in the base one) and its entries through the interfaces.
    static void destroyAndFree(CollisionFilter* filter);
    static void destroyAndFreeFromBase(CollidableCollidableFilter* base);
    static void destroyAndFreeFromBase(ShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayCollidableFilter* base);

protected:
    std::uint8_t m_filterHeader[0x30 - 0x18]; // pad / type / postpone fields (plain data)
};

class PairCollisionFilter : public CollisionFilter {
public:
    ~PairCollisionFilter() override;
    static void destroy(PairCollisionFilter* filter);
    static void destroyAndFree(PairCollisionFilter* filter);
    static void destroyFromBase(CollidableCollidableFilter* base);
    static void destroyFromBase(ShapeCollectionFilter* base);
    static void destroyFromBase(RayShapeCollectionFilter* base);
    static void destroyFromBase(RayCollidableFilter* base);
    static void destroyAndFreeFromBase(CollidableCollidableFilter* base);
    static void destroyAndFreeFromBase(ShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayCollidableFilter* base);

private:
    // hkMap<PairFilterKey, hkUint64>: 16-byte slots keyed by the two entities;
    // an empty slot has a null key.
    struct PairSlot {
        const void* entityA;
        const void* entityB;
        std::uint64_t count;
    };
    static constexpr std::int32_t kDontDeallocateFlag = std::int32_t(0x80000000u);

    void clearAndDeallocatePairs();

    PairSlot* m_pairs = nullptr;
    std::int32_t m_numPairsAndFlags = 0;
    std::int32_t m_hashMod = -1;
    const CollisionFilter* m_childFilter = nullptr;
};

// hkpConstraintListener: interface base, no state.
struct ConstraintListener { virtual ~ConstraintListener() = default; };

class ConstraintCollisionFilter : public PairCollisionFilter, public ConstraintListener {
public:
    ~ConstraintCollisionFilter() override = default;

    // Deleting destructor: tear down and return the object's bytes to the heap.
    static void destroyAndFree(ConstraintCollisionFilter* filter);
    // Complete destructor as a callable entry point.
    static void destroy(ConstraintCollisionFilter* filter);
    // Both destructors entered through an interface base subobject.
    static void destroyFromBase(CollidableCollidableFilter* base);
    static void destroyFromBase(ShapeCollectionFilter* base);
    static void destroyFromBase(RayShapeCollectionFilter* base);
    static void destroyFromBase(RayCollidableFilter* base);
    static void destroyFromBase(ConstraintListener* base);
    static void destroyAndFreeFromBase(CollidableCollidableFilter* base);
    static void destroyAndFreeFromBase(ShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayCollidableFilter* base);
    static void destroyAndFreeFromBase(ConstraintListener* base);
};

// hkpConstrainedSystemFilter: disables collisions between bodies connected by
// constraints and defers every other query to an optional wrapped filter, which it
// holds by counted reference.
class ConstrainedSystemFilter : public CollisionFilter, public ConstraintListener {
public:
    ~ConstrainedSystemFilter() override;

    static void destroy(ConstrainedSystemFilter* filter);
    static void destroyAndFree(ConstrainedSystemFilter* filter);
    // Both destructors entered through an interface base subobject.
    static void destroyFromBase(CollidableCollidableFilter* base);
    static void destroyFromBase(ShapeCollectionFilter* base);
    static void destroyFromBase(RayShapeCollectionFilter* base);
    static void destroyFromBase(RayCollidableFilter* base);
    static void destroyFromBase(ConstraintListener* base);
    static void destroyAndFreeFromBase(CollidableCollidableFilter* base);
    static void destroyAndFreeFromBase(ShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayCollidableFilter* base);
    static void destroyAndFreeFromBase(ConstraintListener* base);

private:
    const CollisionFilter* m_otherFilter = nullptr;
};

// hkpNullCollisionFilter: enables every collision; owns nothing.
class NullCollisionFilter : public CollisionFilter {
public:
    ~NullCollisionFilter() override = default;

    static void destroy(NullCollisionFilter* filter);
    static void destroyAndFree(NullCollisionFilter* filter);
    static void destroyFromBase(CollidableCollidableFilter* base);
    static void destroyFromBase(ShapeCollectionFilter* base);
    static void destroyFromBase(RayShapeCollectionFilter* base);
    static void destroyFromBase(RayCollidableFilter* base);
    static void destroyAndFreeFromBase(CollidableCollidableFilter* base);
    static void destroyAndFreeFromBase(ShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayCollidableFilter* base);
};

// hkpEntityListener: interface base, no state.
struct EntityListener { virtual ~EntityListener() = default; };

// The two group filters only own the plain-data group/layer bit tables, so their
// destructors just unwind to hkpCollisionFilter.
#define HK_TRIVIAL_FILTER_DTORS(Class)                                         \
    static void destroy(Class* filter);                                        \
    static void destroyAndFree(Class* filter);                                 \
    static void destroyFromBase(CollidableCollidableFilter* base);             \
    static void destroyFromBase(ShapeCollectionFilter* base);                  \
    static void destroyFromBase(RayShapeCollectionFilter* base);               \
    static void destroyFromBase(RayCollidableFilter* base);                    \
    static void destroyAndFreeFromBase(CollidableCollidableFilter* base);      \
    static void destroyAndFreeFromBase(ShapeCollectionFilter* base);           \
    static void destroyAndFreeFromBase(RayShapeCollectionFilter* base);        \
    static void destroyAndFreeFromBase(RayCollidableFilter* base);

// hkpGroupFilter: 32 layers with a collision bit mask each, plus system groups.
class GroupFilter : public CollisionFilter {
public:
    ~GroupFilter() override = default;
    HK_TRIVIAL_FILTER_DTORS(GroupFilter)
};

// hkpGroupCollisionFilter: the older 32-group bitmask filter.
class GroupCollisionFilter : public CollisionFilter {
public:
    ~GroupCollisionFilter() override = default;
    HK_TRIVIAL_FILTER_DTORS(GroupCollisionFilter)
};

// hkpDisableEntityCollisionFilter: disables every collision of the listed bodies. It
// listens to each listed body so it can drop the body when it is deleted; the
// destructor unregisters from every body still listed and frees the list.
class DisableEntityCollisionFilter : public CollisionFilter, public EntityListener {
public:
    ~DisableEntityCollisionFilter() override;
    HK_TRIVIAL_FILTER_DTORS(DisableEntityCollisionFilter)
    static void destroyFromBase(EntityListener* base);
    static void destroyAndFreeFromBase(EntityListener* base);

private:
    Array<sly::physics::Body*> m_disabledEntities;
};

// hkpCollisionFilterList: asks each filter of a list in turn; holds a counted reference
// to every listed filter.
class CollisionFilterList : public CollisionFilter {
public:
    ~CollisionFilterList() override;
    HK_TRIVIAL_FILTER_DTORS(CollisionFilterList)

private:
    Array<CollisionFilter*> m_collisionFilters;
};

} // namespace hk
