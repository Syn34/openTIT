// hkpPairCollisionFilter and hkpConstraintCollisionFilter: collision filters that
// disable collisions between explicitly listed entity pairs (the constraint filter fills
// the list from the constraints added to the world). The port's collision filtering
// lives in sly::physics; these classes only model what the Havok objects own so they
// can be torn down: the pair table and a counted reference to an optional child filter.
#pragma once
#include <cstdint>

#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkListeners.h"
#include "middleware/havok/hkShapeContainer.h"

namespace sly { namespace physics { class Body; class World; class Constraint; } }

namespace hk {

// hkpCollisionInput (the agent input the shape collection filter is given; not read).
struct CollisionInput;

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
    CollisionFilter();
    // Deleting destructor (the class is abstract; this runs for objects whose most
    // derived destructor ends in the base one) and its entries through the interfaces.
    static void destroyAndFree(CollisionFilter* filter);
    static void destroyAndFreeFromBase(CollidableCollidableFilter* base);
    static void destroyAndFreeFromBase(ShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayShapeCollectionFilter* base);
    static void destroyAndFreeFromBase(RayCollidableFilter* base);

    // The filter queries, in vtable order. The interface bases enter them through
    // the per-class thunks.
    // hkpCollidableCollidableFilter: may two root collidables collide?
    virtual bool isCollisionEnabled(const Collidable& a, const Collidable& b) const = 0;
    // hkpShapeCollectionFilter: may body `a` collide with child `bKey` of `bContainer`
    // (a child of body `b`)?
    virtual bool isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,
                                    const ShapeContainer& bContainer, ShapeKey bKey) const = 0;
    // ... and may two children of two containers collide?
    virtual bool isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,
                                    const ShapeContainer& containerA, const ShapeContainer& containerB,
                                    ShapeKey keyA, ShapeKey keyB) const = 0;
    // hkpShapeCollectionFilter::numShapeKeyHitsLimitBreached: called when a bounding
    // volume tree query found more child keys than fit; the default keeps them all.
    virtual int numShapeKeyHitsLimitBreached(const CollisionInput& input, const CdBody& bodyA, const CdBody& bodyB,
                                     const void* bvTreeShape, const void* aabb, ShapeKey* shapeKeysInOut,
                                     int shapeKeysCapacity) const;
    static int numShapeKeyHitsLimitBreachedFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,
                                                    const CdBody& bodyA, const CdBody& bodyB,
                                                    const void* bvTreeShape, const void* aabb,
                                                    ShapeKey* shapeKeysInOut, int shapeKeysCapacity);
    // hkpRayShapeCollectionFilter: may a shape ray hit child `key` of `container`?
    virtual bool isCollisionEnabled(const ShapeRayCastInput& input, const ShapeContainer& container,
                                    ShapeKey key) const = 0;
    // hkpRayCollidableFilter: may a world ray hit `collidable`?
    virtual bool isCollisionEnabled(const WorldRayCastInput& input, const Collidable& collidable) const = 0;

protected:
    std::uint8_t m_filterHeader[0x30 - 0x18]; // pad / type / postpone fields (plain data)
};

// The four filter queries that only defer to a wrapped filter, as overrides with their
// entries through the interface bases.
#define HK_FORWARDING_FILTER_QUERIES(Class)                                                          \
    bool isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,           \
                            const ShapeContainer& bContainer, ShapeKey bKey) const override;         \
    bool isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,           \
                            const ShapeContainer& containerA, const ShapeContainer& containerB,      \
                            ShapeKey keyA, ShapeKey keyB) const override;                            \
    bool isCollisionEnabled(const ShapeRayCastInput& input, const ShapeContainer& container,         \
                            ShapeKey key) const override;                                            \
    bool isCollisionEnabled(const WorldRayCastInput& input, const Collidable& collidable) const override; \
    static bool isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input, \
                                           const CdBody& a, const CdBody& b, const ShapeContainer& bContainer, \
                                           ShapeKey bKey);                                           \
    static bool isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input, \
                                           const CdBody& a, const CdBody& b, const ShapeContainer& containerA, \
                                           const ShapeContainer& containerB, ShapeKey keyA, ShapeKey keyB); \
    static bool isCollisionEnabledFromBase(const RayShapeCollectionFilter* base, const ShapeRayCastInput& input, \
                                           const ShapeContainer& container, ShapeKey key);           \
    static bool isCollisionEnabledFromBase(const RayCollidableFilter* base, const WorldRayCastInput& input, \
                                           const Collidable& collidable);

class PairCollisionFilter : public CollisionFilter {
public:
    // No pairs listed, no child filter.
    // @func 0x00904628 hkpPairCollisionFilter::hkpPairCollisionFilter
    PairCollisionFilter() = default;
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

    // Counted pair switches: each disable adds one to the pair's count, each
    // enable takes one off; the pair collides again once its count is zero.
    // Return the pair's count afterwards.
    int disableCollisionsBetween(const void* entityA, const void* entityB);
    int enableCollisionsBetween(const void* entityA, const void* entityB);

    // Two entities collide unless the child filter says no or the pair is listed.
    using CollisionFilter::isCollisionEnabled;
    bool isCollisionEnabled(const Collidable& a, const Collidable& b) const override;
    static bool isCollisionEnabledFromBase(const CollidableCollidableFilter* base, const Collidable& a,
                                           const Collidable& b);
    HK_FORWARDING_FILTER_QUERIES(PairCollisionFilter)

protected:
    const CollisionFilter* childFilter() const { return m_childFilter; }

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
    // Open addressing with linear probing; keys are stored smaller pointer first.
    static std::uint32_t pairHash(const void* lo, const void* hi);
    int findPair(const void* lo, const void* hi) const;
    void insertPair(const void* lo, const void* hi, std::uint64_t count);
    void removePairAt(int index);
    void resizePairs(int numSlots);
    int numPairs() const { return m_numPairsAndFlags & ~kDontDeallocateFlag; }

    PairSlot* m_pairs = nullptr;
    std::int32_t m_numPairsAndFlags = 0;
    std::int32_t m_hashMod = -1;
    const CollisionFilter* m_childFilter = nullptr;
};

// hkpConstraintBrokenEvent / hkpConstraintRepairedEvent: the world and the constraint.
struct ConstraintEvent {
    sly::physics::World* world;
    sly::physics::Constraint* constraint;
};

class ConstraintCollisionFilter : public PairCollisionFilter, public ConstraintListener {
public:
    ~ConstraintCollisionFilter() override = default;

    // Starts listening to the world's constraints (once).
    void init(sly::physics::World* world);

    // hkpConstraintListener, for constraints made as Havok instances: the same as below for
    // the bodies of the instance's entities.
    void constraintAddedCallback(ConstraintInstanceImpl* constraint) override;
    void constraintRemovedCallback(ConstraintInstanceImpl* constraint) override;
    void constraintBreakingCallback(const ConstraintBrokenEvent& event) override;
    void constraintRepairedCallback(const ConstraintRepairedEvent& event) override;

    // A constraint between two bodies disables their collisions while it exists.
    virtual void constraintAddedCallback(sly::physics::Constraint* constraint);
    virtual void constraintRemovedCallback(sly::physics::Constraint* constraint);
    // A broken constraint stops holding its bodies apart (treated as removed); a repaired
    // one is treated as added. While the world's critical operations are locked the change
    // waits in the world's operation queue.
    virtual void constraintBreakingCallback(const ConstraintEvent& event);
    virtual void constraintRepairedCallback(const ConstraintEvent& event);
    static void constraintBreakingCallbackFromBase(ConstraintListener* base, const ConstraintEvent& event);
    static void constraintRepairedCallbackFromBase(ConstraintListener* base, const ConstraintEvent& event);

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

private:
    void joined(sly::physics::Body* a, sly::physics::Body* b);
    void separated(sly::physics::Body* a, sly::physics::Body* b);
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

    using CollisionFilter::isCollisionEnabled;
    HK_FORWARDING_FILTER_QUERIES(ConstrainedSystemFilter)
    // Two bodies may collide if the wrapped filter allows it and no constraint joins them.
    bool isCollisionEnabled(const Collidable& a, const Collidable& b) const override;
    static bool isCollisionEnabledFromBase(const CollidableCollidableFilter* base, const Collidable& a,
                                           const Collidable& b);

    // A new non-contact constraint drops the contact agent already running between
    // its bodies.
    using ConstraintListener::constraintAddedCallback;
    virtual void constraintAddedCallback(sly::physics::Constraint* constraint);
    static void constraintAddedCallbackFromBase(ConstraintListener* base, sly::physics::Constraint* constraint);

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
//
// A filter word holds the layer in bits 0-4, the subsystem id in bits 5-9, the subsystem
// it does not collide with in bits 10-14 and the system group in bits 16-31. Two words
// of the same non-zero system group collide unless one names the other's subsystem;
// otherwise the layer table decides.
class GroupFilter : public CollisionFilter {
public:
    // Every layer collides with every layer; no system groups handed out yet.
    GroupFilter();
    ~GroupFilter() override = default;
    HK_TRIVIAL_FILTER_DTORS(GroupFilter)

    bool isCollisionEnabled(std::uint32_t infoA, std::uint32_t infoB) const;

    // Layer table edits, always symmetric: one layer pair, or every layer of the
    // first bit set against every layer of the second.
    void enableCollisionsBetween(int layerA, int layerB);
    void disableCollisionsBetween(int layerA, int layerB);
    void enableCollisionsUsingBitfield(std::uint32_t layerBitsA, std::uint32_t layerBitsB);
    void disableCollisionsUsingBitfield(std::uint32_t layerBitsA, std::uint32_t layerBitsB);

    // The filter entry points (hkpCollidableCollidableFilter, hkpShapeCollectionFilter,
    // hkpRayShapeCollectionFilter and hkpRayCollidableFilter), with their entries
    // through the interface bases.
    using CollisionFilter::isCollisionEnabled;
    bool isCollisionEnabled(const Collidable& a, const Collidable& b) const override;
    bool isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,
                            const ShapeContainer& bContainer, ShapeKey bKey) const override;
    bool isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,
                            const ShapeContainer& containerA, const ShapeContainer& containerB,
                            ShapeKey keyA, ShapeKey keyB) const override;
    bool isCollisionEnabled(const ShapeRayCastInput& input, const ShapeContainer& container,
                            ShapeKey key) const override;
    bool isCollisionEnabled(const WorldRayCastInput& input, const Collidable& collidable) const override;
    static bool isCollisionEnabledFromBase(const CollidableCollidableFilter* base, const Collidable& a,
                                           const Collidable& b);
    static bool isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,
                                           const CdBody& a, const CdBody& b, const ShapeContainer& bContainer,
                                           ShapeKey bKey);
    static bool isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,
                                           const CdBody& a, const CdBody& b, const ShapeContainer& containerA,
                                           const ShapeContainer& containerB, ShapeKey keyA, ShapeKey keyB);
    static bool isCollisionEnabledFromBase(const RayShapeCollectionFilter* base, const ShapeRayCastInput& input,
                                           const ShapeContainer& container, ShapeKey key);
    static bool isCollisionEnabledFromBase(const RayCollidableFilter* base, const WorldRayCastInput& input,
                                           const Collidable& collidable);

private:
    std::int32_t m_nextFreeSystemGroup = 0;        // +0x30
    std::uint32_t m_collisionLookupTable[32] = {}; // +0x34: per layer, the layers it collides with
};

// hkpGroupCollisionFilter: the older 32-group bitmask filter.
// hkpGroupCollisionFilter (the older group filter): a filter word is a bit set of up to
// 32 groups; each group has the bit set of groups it collides with. Words without any
// group collide as m_noGroupCollisionEnabled says.
class GroupCollisionFilter : public CollisionFilter {
public:
    ~GroupCollisionFilter() override = default;
    HK_TRIVIAL_FILTER_DTORS(GroupCollisionFilter)

    bool isCollisionEnabled(std::uint32_t groupsA, std::uint32_t groupsB) const;

    using CollisionFilter::isCollisionEnabled;
    bool isCollisionEnabled(const Collidable& a, const Collidable& b) const override;
    static bool isCollisionEnabledFromBase(const CollidableCollidableFilter* base, const Collidable& a,
                                           const Collidable& b);
    HK_FORWARDING_FILTER_QUERIES(GroupCollisionFilter)

private:
    bool m_noGroupCollisionEnabled = true;
    std::uint32_t m_collisionGroups[32] = {};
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

    // hkpEntityListener: a listed body leaving the world drops off the list and
    // stops being listened to.
    void entityRemovedCallback(EntityCallbackTarget* entity) override;
    void entityRemovedCallback(sly::physics::Body* entity);
    static void entityRemovedCallbackFromBase(EntityListener* base, sly::physics::Body* entity);

    // Two collidables may collide unless either belongs to a disabled entity.
    bool isCollidableCollisionEnabled(const Collidable& a, const Collidable& b) const;
    static bool isCollidableCollisionEnabledFromBase(const CollidableCollidableFilter* base, const Collidable& a,
                                                     const Collidable& b);

private:
    Array<sly::physics::Body*> m_disabledEntities;
};

// hkpCollisionFilterList: asks each filter of a list in turn; holds a counted reference
// to every listed filter.
class CollisionFilterList : public CollisionFilter {
public:
    ~CollisionFilterList() override;
    HK_TRIVIAL_FILTER_DTORS(CollisionFilterList)

    // Each query is allowed only if every listed filter allows it (asked from the
    // last filter to the first).
    bool isCollisionEnabled(const Collidable& a, const Collidable& b) const override;
    bool isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,
                            const ShapeContainer& bContainer, ShapeKey bKey) const override;
    bool isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,
                            const ShapeContainer& containerA, const ShapeContainer& containerB,
                            ShapeKey keyA, ShapeKey keyB) const override;
    bool isCollisionEnabled(const ShapeRayCastInput& input, const ShapeContainer& container,
                            ShapeKey key) const override;
    bool isCollisionEnabled(const WorldRayCastInput& input, const Collidable& collidable) const override;
    static bool isCollisionEnabledFromBase(const CollidableCollidableFilter* base, const Collidable& a,
                                           const Collidable& b);
    static bool isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,
                                           const CdBody& a, const CdBody& b, const ShapeContainer& bContainer,
                                           ShapeKey bKey);
    static bool isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,
                                           const CdBody& a, const CdBody& b, const ShapeContainer& containerA,
                                           const ShapeContainer& containerB, ShapeKey keyA, ShapeKey keyB);
    static bool isCollisionEnabledFromBase(const RayShapeCollectionFilter* base, const ShapeRayCastInput& input,
                                           const ShapeContainer& container, ShapeKey key);
    static bool isCollisionEnabledFromBase(const RayCollidableFilter* base, const WorldRayCastInput& input,
                                           const Collidable& collidable);

private:
    Array<CollisionFilter*> m_collisionFilters;
};

} // namespace hk
