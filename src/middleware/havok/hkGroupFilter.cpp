// hkpGroupFilter's collision test and its filter entry points; see hkPairCollisionFilter.h.
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkCollisionInput.h"

namespace hk {

// NOTE: the console constructor also stores the filter type (hkpFilterType 2, group) in
// the base; the port's filters carry no type field.
// @func 0x00885060 hkpGroupFilter::hkpGroupFilter
GroupFilter::GroupFilter()
{
    for (std::uint32_t& layers : m_collisionLookupTable)
        layers = ~0u;
    m_nextFreeSystemGroup = 0;
}

} // namespace hk

namespace hk {

namespace {
constexpr std::uint32_t layerOf(std::uint32_t info) { return info & 0x1F; }
constexpr std::uint32_t subSystemIdOf(std::uint32_t info) { return (info >> 5) & 0x1F; }
constexpr std::uint32_t subSystemDontCollideWithOf(std::uint32_t info) { return (info >> 10) & 0x1F; }
constexpr std::uint32_t systemGroupOf(std::uint32_t info) { return info >> 16; }
} // namespace

// @func 0x00884BE8 hkpShapeCollectionFilter::numShapeKeyHitsLimitBreached
int CollisionFilter::numShapeKeyHitsLimitBreached(const CollisionInput&, const CdBody&, const CdBody&, const void*,
                                                  const void*, ShapeKey*, int shapeKeysCapacity) const
{
    return shapeKeysCapacity;
}

// @func 0x00884BE0 hkpShapeCollectionFilter::numShapeKeyHitsLimitBreached (thunk via shape collection filter)
int CollisionFilter::numShapeKeyHitsLimitBreachedFromBase(const ShapeCollectionFilter* base,
                                                          const CollisionInput& input, const CdBody& bodyA,
                                                          const CdBody& bodyB, const void* bvTreeShape,
                                                          const void* aabb, ShapeKey* shapeKeysInOut,
                                                          int shapeKeysCapacity)
{
    return static_cast<const CollisionFilter*>(base)->numShapeKeyHitsLimitBreached(
        input, bodyA, bodyB, bvTreeShape, aabb, shapeKeysInOut, shapeKeysCapacity);
}

// @func 0x00884EC0 hkpGroupFilter::enableCollisionsBetween
void GroupFilter::enableCollisionsBetween(int layerA, int layerB)
{
    m_collisionLookupTable[layerA] |= 1u << layerB;
    m_collisionLookupTable[layerB] |= 1u << layerA;
}

// @func 0x00884F08 hkpGroupFilter::disableCollisionsBetween
void GroupFilter::disableCollisionsBetween(int layerA, int layerB)
{
    m_collisionLookupTable[layerA] &= ~(1u << layerB);
    m_collisionLookupTable[layerB] &= ~(1u << layerA);
}

// @func 0x00884E60 hkpGroupFilter::enableCollisionsUsingBitfield
void GroupFilter::enableCollisionsUsingBitfield(std::uint32_t layerBitsA, std::uint32_t layerBitsB)
{
    for (int layer = 0; layer < 32; ++layer) {
        const std::uint32_t bit = 1u << layer;
        if (layerBitsA & bit)
            m_collisionLookupTable[layer] |= layerBitsB;
        if (layerBitsB & bit)
            m_collisionLookupTable[layer] |= layerBitsA;
    }
}

// @func 0x00884F50 hkpGroupFilter::disableCollisionsUsingBitfield
void GroupFilter::disableCollisionsUsingBitfield(std::uint32_t layerBitsA, std::uint32_t layerBitsB)
{
    for (int layer = 0; layer < 32; ++layer) {
        const std::uint32_t bit = 1u << layer;
        if (layerBitsA & bit)
            m_collisionLookupTable[layer] &= ~layerBitsB;
        if (layerBitsB & bit)
            m_collisionLookupTable[layer] &= ~layerBitsA;
    }
}

// @func 0x00884DC8 hkpGroupFilter::isCollisionEnabled (filter infos)
bool GroupFilter::isCollisionEnabled(std::uint32_t infoA, std::uint32_t infoB) const
{
    if (systemGroupOf(infoA) == systemGroupOf(infoB) && systemGroupOf(infoA) != 0) {
        if (subSystemIdOf(infoA) == subSystemDontCollideWithOf(infoB))
            return false;
        return subSystemIdOf(infoB) != subSystemDontCollideWithOf(infoA);
    }
    return (m_collisionLookupTable[layerOf(infoA)] & (1u << layerOf(infoB))) != 0;
}

// @func 0x00885750 hkpGroupFilter::isCollisionEnabled (collidable, collidable)
bool GroupFilter::isCollisionEnabled(const Collidable& a, const Collidable& b) const
{
    return isCollisionEnabled(a.m_collisionFilterInfo, b.m_collisionFilterInfo);
}

// Body `a` against child `bKey` of a container under body `b`. The filter word of `a`
// is taken from the nearest ancestor container that hands out per-child words (or the
// root collidable's); a child of B without its own word uses B's root word.
// @func 0x008852D8 hkpGroupFilter::isCollisionEnabled (body, shape collection child)
bool GroupFilter::isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,
                                     const ShapeContainer& bContainer, ShapeKey bKey) const
{
    std::uint32_t infoB = bContainer.getCollisionFilterInfo(bKey);
    if (infoB == kInvalidShapeKey)
        infoB = rootCollidable(b).m_collisionFilterInfo;

    const CollisionDispatcher& dispatcher = *input.m_dispatcher;
    std::uint32_t infoA = rootCollidable(a).m_collisionFilterInfo;
    for (const CdBody* child = &a; child->m_parent; child = child->m_parent) {
        const auto* parentShape = static_cast<const Shape*>(child->m_parent->m_shape);
        const std::uint8_t type = parentShape->m_type;
        if (dispatcher.hasAlternate(type, CollisionDispatcher::kAltCollection) ||
            dispatcher.hasAlternate(type, CollisionDispatcher::kAltBvTree)) {
            infoA = parentShape->getContainer()->getCollisionFilterInfo(child->m_shapeKey);
            break;
        }
        if (dispatcher.hasAlternate(type, CollisionDispatcher::kAltUseRootInfo))
            break;
        if (dispatcher.hasAlternate(type, CollisionDispatcher::kAltAlwaysCollide))
            return true;
    }
    return isCollisionEnabled(infoA, infoB);
}

// @func 0x008852CC hkpGroupFilter::isCollisionEnabled (body, shape collection child; thunk via shape collection filter)
bool GroupFilter::isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,
                                             const CdBody& a, const CdBody& b, const ShapeContainer& bContainer,
                                             ShapeKey bKey)
{
    return static_cast<const GroupFilter*>(base)->isCollisionEnabled(input, a, b, bContainer, bKey);
}

// A child without a filter word of its own (the container answers kInvalidShapeKey)
// uses the word of the root collidable it belongs to.
// @func 0x00885560 hkpGroupFilter::isCollisionEnabled (shape collection)
bool GroupFilter::isCollisionEnabled(const CollisionInput&, const CdBody& a, const CdBody& b,
                                     const ShapeContainer& containerA, const ShapeContainer& containerB,
                                     ShapeKey keyA, ShapeKey keyB) const
{
    std::uint32_t infoA = containerA.getCollisionFilterInfo(keyA);
    if (infoA == kInvalidShapeKey)
        infoA = rootCollidable(a).m_collisionFilterInfo;
    std::uint32_t infoB = containerB.getCollisionFilterInfo(keyB);
    if (infoB == kInvalidShapeKey)
        infoB = rootCollidable(b).m_collisionFilterInfo;
    return isCollisionEnabled(infoA, infoB);
}

// @func 0x008851B4 hkpGroupFilter::isCollisionEnabled (shape ray cast, shape container)
bool GroupFilter::isCollisionEnabled(const ShapeRayCastInput& input, const ShapeContainer& container,
                                     ShapeKey key) const
{
    return isCollisionEnabled(input.m_filterInfo, container.getCollisionFilterInfo(key));
}

// @func 0x00885110 hkpGroupFilter::isCollisionEnabled (world ray cast, collidable)
bool GroupFilter::isCollisionEnabled(const WorldRayCastInput& input, const Collidable& collidable) const
{
    return isCollisionEnabled(input.m_filterInfo, collidable.m_collisionFilterInfo);
}

// @func 0x00885748 hkpGroupFilter::isCollisionEnabled (collidable, collidable; thunk via collidable/collidable filter)
bool GroupFilter::isCollisionEnabledFromBase(const CollidableCollidableFilter* base, const Collidable& a,
                                             const Collidable& b)
{
    return static_cast<const GroupFilter*>(base)->isCollisionEnabled(a, b);
}

// @func 0x00885558 hkpGroupFilter::isCollisionEnabled (shape collection; thunk via shape collection filter)
bool GroupFilter::isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,
                                             const CdBody& a, const CdBody& b, const ShapeContainer& containerA,
                                             const ShapeContainer& containerB, ShapeKey keyA, ShapeKey keyB)
{
    return static_cast<const GroupFilter*>(base)->isCollisionEnabled(input, a, b, containerA, containerB, keyA,
                                                                       keyB);
}

// @func 0x008851AC hkpGroupFilter::isCollisionEnabled (shape ray cast; thunk via ray/shape collection filter)
bool GroupFilter::isCollisionEnabledFromBase(const RayShapeCollectionFilter* base, const ShapeRayCastInput& input,
                                             const ShapeContainer& container, ShapeKey key)
{
    return static_cast<const GroupFilter*>(base)->isCollisionEnabled(input, container, key);
}

// @func 0x00885108 hkpGroupFilter::isCollisionEnabled (world ray cast; thunk via ray/collidable filter)
bool GroupFilter::isCollisionEnabledFromBase(const RayCollidableFilter* base, const WorldRayCastInput& input,
                                             const Collidable& collidable)
{
    return static_cast<const GroupFilter*>(base)->isCollisionEnabled(input, collidable);
}

// --- hkpCollisionFilterList ------------------------------------------------------------

namespace {
template <typename Query>
bool allFiltersAllow(const Array<CollisionFilter*>& filters, Query query)
{
    for (int i = filters.size() - 1; i >= 0; --i) {
        if (!query(*filters[i]))
            return false;
    }
    return true;
}
} // namespace

// @func 0x008859DC hkpCollisionFilterList::isCollisionEnabled (collidable, collidable)
bool CollisionFilterList::isCollisionEnabled(const Collidable& a, const Collidable& b) const
{
    return allFiltersAllow(m_collisionFilters, [&](const CollisionFilter& f) { return f.isCollisionEnabled(a, b); });
}

// @func 0x00885F0C hkpCollisionFilterList::isCollisionEnabled (body, shape container child)
bool CollisionFilterList::isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,
                                             const ShapeContainer& bContainer, ShapeKey bKey) const
{
    return allFiltersAllow(m_collisionFilters, [&](const CollisionFilter& f) {
        return f.isCollisionEnabled(input, a, b, bContainer, bKey);
    });
}

// @func 0x00885C4C hkpCollisionFilterList::isCollisionEnabled (shape collection)
bool CollisionFilterList::isCollisionEnabled(const CollisionInput& input, const CdBody& a, const CdBody& b,
                                             const ShapeContainer& containerA, const ShapeContainer& containerB,
                                             ShapeKey keyA, ShapeKey keyB) const
{
    return allFiltersAllow(m_collisionFilters, [&](const CollisionFilter& f) {
        return f.isCollisionEnabled(input, a, b, containerA, containerB, keyA, keyB);
    });
}

// @func 0x00885DAC hkpCollisionFilterList::isCollisionEnabled (shape ray cast, shape container)
bool CollisionFilterList::isCollisionEnabled(const ShapeRayCastInput& input, const ShapeContainer& container,
                                             ShapeKey key) const
{
    return allFiltersAllow(m_collisionFilters,
                           [&](const CollisionFilter& f) { return f.isCollisionEnabled(input, container, key); });
}

// @func 0x00885B14 hkpCollisionFilterList::isCollisionEnabled (world ray cast, collidable)
bool CollisionFilterList::isCollisionEnabled(const WorldRayCastInput& input, const Collidable& collidable) const
{
    return allFiltersAllow(m_collisionFilters,
                           [&](const CollisionFilter& f) { return f.isCollisionEnabled(input, collidable); });
}

// @func 0x008859D4 hkpCollisionFilterList::isCollisionEnabled (collidable, collidable; thunk via collidable/collidable filter)
bool CollisionFilterList::isCollisionEnabledFromBase(const CollidableCollidableFilter* base, const Collidable& a,
                                                     const Collidable& b)
{
    return static_cast<const CollisionFilterList*>(base)->isCollisionEnabled(a, b);
}

// @func 0x00885F04 hkpCollisionFilterList::isCollisionEnabled (body, shape container child; thunk via shape collection filter)
bool CollisionFilterList::isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,
                                                     const CdBody& a, const CdBody& b,
                                                     const ShapeContainer& bContainer, ShapeKey bKey)
{
    return static_cast<const CollisionFilterList*>(base)->isCollisionEnabled(input, a, b, bContainer, bKey);
}

// @func 0x00885C44 hkpCollisionFilterList::isCollisionEnabled (shape collection; thunk via shape collection filter)
bool CollisionFilterList::isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,
                                                     const CdBody& a, const CdBody& b,
                                                     const ShapeContainer& containerA,
                                                     const ShapeContainer& containerB, ShapeKey keyA, ShapeKey keyB)
{
    return static_cast<const CollisionFilterList*>(base)->isCollisionEnabled(input, a, b, containerA, containerB,
                                                                               keyA, keyB);
}

// @func 0x00885DA4 hkpCollisionFilterList::isCollisionEnabled (shape ray cast; thunk via ray/shape collection filter)
bool CollisionFilterList::isCollisionEnabledFromBase(const RayShapeCollectionFilter* base,
                                                     const ShapeRayCastInput& input, const ShapeContainer& container,
                                                     ShapeKey key)
{
    return static_cast<const CollisionFilterList*>(base)->isCollisionEnabled(input, container, key);
}

// @func 0x00885B0C hkpCollisionFilterList::isCollisionEnabled (world ray cast; thunk via ray/collidable filter)
bool CollisionFilterList::isCollisionEnabledFromBase(const RayCollidableFilter* base, const WorldRayCastInput& input,
                                                     const Collidable& collidable)
{
    return static_cast<const CollisionFilterList*>(base)->isCollisionEnabled(input, collidable);
}

} // namespace hk

// --- hkpGroupCollisionFilter -----------------------------------------------------------

namespace hk {

bool GroupCollisionFilter::isCollisionEnabled(std::uint32_t groupsA, std::uint32_t groupsB) const
{
    if (groupsA == 0 || groupsB == 0)
        return m_noGroupCollisionEnabled;
    std::uint32_t collidesWith = 0;
    for (int group = 0; group < 32; ++group) {
        if (groupsA & (1u << group))
            collidesWith |= m_collisionGroups[group];
    }
    return (collidesWith & groupsB) != 0;
}

// @func 0x009DCD58 hkpGroupCollisionFilter::isCollisionEnabled (collidable, collidable)
bool GroupCollisionFilter::isCollisionEnabled(const Collidable& a, const Collidable& b) const
{
    return isCollisionEnabled(a.m_collisionFilterInfo, b.m_collisionFilterInfo);
}

// Body `a` (its root word) against child `bKey` of a container.
// @func 0x009DC950 hkpGroupCollisionFilter::isCollisionEnabled (body, shape collection child)
bool GroupCollisionFilter::isCollisionEnabled(const CollisionInput&, const CdBody& a, const CdBody&,
                                              const ShapeContainer& bContainer, ShapeKey bKey) const
{
    const std::uint32_t infoB = bContainer.getCollisionFilterInfo(bKey);
    return isCollisionEnabled(rootCollidable(a).m_collisionFilterInfo, infoB);
}

// @func 0x009DC520 hkpGroupCollisionFilter::isCollisionEnabled (shape collection)
bool GroupCollisionFilter::isCollisionEnabled(const CollisionInput&, const CdBody&, const CdBody&,
                                              const ShapeContainer& containerA, const ShapeContainer& containerB,
                                              ShapeKey keyA, ShapeKey keyB) const
{
    const std::uint32_t infoA = containerA.getCollisionFilterInfo(keyA);
    const std::uint32_t infoB = containerB.getCollisionFilterInfo(keyB);
    return isCollisionEnabled(infoA, infoB);
}

// @func 0x009DC12C hkpGroupCollisionFilter::isCollisionEnabled (shape ray cast, shape container)
bool GroupCollisionFilter::isCollisionEnabled(const ShapeRayCastInput& input, const ShapeContainer& container,
                                              ShapeKey key) const
{
    const std::uint32_t infoB = container.getCollisionFilterInfo(key);
    return isCollisionEnabled(input.m_filterInfo, infoB);
}

// @func 0x009DBD90 hkpGroupCollisionFilter::isCollisionEnabled (world ray cast, collidable)
bool GroupCollisionFilter::isCollisionEnabled(const WorldRayCastInput& input, const Collidable& collidable) const
{
    return isCollisionEnabled(input.m_filterInfo, collidable.m_collisionFilterInfo);
}

// @func 0x009DCD50 hkpGroupCollisionFilter::isCollisionEnabled (collidable, collidable; thunk via collidable/collidable filter)
bool GroupCollisionFilter::isCollisionEnabledFromBase(const CollidableCollidableFilter* base, const Collidable& a,
                                                      const Collidable& b)
{
    return static_cast<const GroupCollisionFilter*>(base)->isCollisionEnabled(a, b);
}

// @func 0x009DC948 hkpGroupCollisionFilter::isCollisionEnabled (body, shape collection child; thunk via shape collection filter)
bool GroupCollisionFilter::isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,
                                                      const CdBody& a, const CdBody& b,
                                                      const ShapeContainer& bContainer, ShapeKey bKey)
{
    return static_cast<const GroupCollisionFilter*>(base)->isCollisionEnabled(input, a, b, bContainer, bKey);
}

// @func 0x009DC518 hkpGroupCollisionFilter::isCollisionEnabled (shape collection; thunk via shape collection filter)
bool GroupCollisionFilter::isCollisionEnabledFromBase(const ShapeCollectionFilter* base, const CollisionInput& input,
                                                      const CdBody& a, const CdBody& b,
                                                      const ShapeContainer& containerA,
                                                      const ShapeContainer& containerB, ShapeKey keyA, ShapeKey keyB)
{
    return static_cast<const GroupCollisionFilter*>(base)->isCollisionEnabled(input, a, b, containerA, containerB,
                                                                                keyA, keyB);
}

// @func 0x009DC124 hkpGroupCollisionFilter::isCollisionEnabled (shape ray cast; thunk via ray/shape collection filter)
bool GroupCollisionFilter::isCollisionEnabledFromBase(const RayShapeCollectionFilter* base,
                                                      const ShapeRayCastInput& input, const ShapeContainer& container,
                                                      ShapeKey key)
{
    return static_cast<const GroupCollisionFilter*>(base)->isCollisionEnabled(input, container, key);
}

// @func 0x009DBD88 hkpGroupCollisionFilter::isCollisionEnabled (world ray cast; thunk via ray/collidable filter)
bool GroupCollisionFilter::isCollisionEnabledFromBase(const RayCollidableFilter* base, const WorldRayCastInput& input,
                                                      const Collidable& collidable)
{
    return static_cast<const GroupCollisionFilter*>(base)->isCollisionEnabled(input, collidable);
}

} // namespace hk
