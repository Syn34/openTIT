// Teardown of the pair / constraint collision filters (see hkPairCollisionFilter.h).
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkMemory.h"

namespace hk {

// Empties the pair table (every slot back to the null key) and frees it unless it
// lives in memory the filter does not own.
void PairCollisionFilter::clearAndDeallocatePairs()
{
    for (int i = 0; i <= m_hashMod; ++i) {
        m_pairs[i].entityA = nullptr;
        m_pairs[i].entityB = nullptr;
    }
    m_numPairsAndFlags &= kDontDeallocateFlag;
    if (m_numPairsAndFlags >= 0 && m_pairs)
        ContainerAllocator<RouterSlot::Heap>::s_alloc.blockFree(m_pairs, int(sizeof(PairSlot)) * (m_hashMod + 1));
    m_pairs = nullptr;
    m_numPairsAndFlags = 0;
    m_hashMod = -1;
}

// @func 0x00908A50 hkpPairCollisionFilter::~hkpPairCollisionFilter
PairCollisionFilter::~PairCollisionFilter()
{
    if (m_childFilter)
        m_childFilter->removeReference();
    clearAndDeallocatePairs();
}

// @func 0x00907FD0 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter
void ConstraintCollisionFilter::destroy(ConstraintCollisionFilter* filter)
{
    filter->~ConstraintCollisionFilter();
}

// @func 0x00908050 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter (deleting)
void ConstraintCollisionFilter::destroyAndFree(ConstraintCollisionFilter* filter)
{
    const int size = filter->m_memSizeAndFlags;
    filter->~ConstraintCollisionFilter();
    MemoryRouter::getInstance().heap().blockFree(filter, size);
}

// The same two destructors entered through each interface base: step back from the
// base subobject to the full filter first.
// @func 0x00907FC8 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter (thunk via collidable/collidable filter)
void ConstraintCollisionFilter::destroyFromBase(CollidableCollidableFilter* base)
{
    destroy(static_cast<ConstraintCollisionFilter*>(base));
}
// @func 0x00907FC0 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter (thunk via shape collection filter)
void ConstraintCollisionFilter::destroyFromBase(ShapeCollectionFilter* base)
{
    destroy(static_cast<ConstraintCollisionFilter*>(base));
}
// @func 0x00907FB8 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter (thunk via ray/shape collection filter)
void ConstraintCollisionFilter::destroyFromBase(RayShapeCollectionFilter* base)
{
    destroy(static_cast<ConstraintCollisionFilter*>(base));
}
// @func 0x00907FB0 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter (thunk via ray/collidable filter)
void ConstraintCollisionFilter::destroyFromBase(RayCollidableFilter* base)
{
    destroy(static_cast<ConstraintCollisionFilter*>(base));
}
// @func 0x00907FA8 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter (thunk via constraint listener)
void ConstraintCollisionFilter::destroyFromBase(ConstraintListener* base)
{
    destroy(static_cast<ConstraintCollisionFilter*>(base));
}

// @func 0x00908048 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter (deleting, thunk via collidable/collidable filter)
void ConstraintCollisionFilter::destroyAndFreeFromBase(CollidableCollidableFilter* base)
{
    destroyAndFree(static_cast<ConstraintCollisionFilter*>(base));
}
// @func 0x00908040 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter (deleting, thunk via shape collection filter)
void ConstraintCollisionFilter::destroyAndFreeFromBase(ShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<ConstraintCollisionFilter*>(base));
}
// @func 0x00908038 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter (deleting, thunk via ray/shape collection filter)
void ConstraintCollisionFilter::destroyAndFreeFromBase(RayShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<ConstraintCollisionFilter*>(base));
}
// @func 0x00908030 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter (deleting, thunk via ray/collidable filter)
void ConstraintCollisionFilter::destroyAndFreeFromBase(RayCollidableFilter* base)
{
    destroyAndFree(static_cast<ConstraintCollisionFilter*>(base));
}
// @func 0x00908028 hkpConstraintCollisionFilter::~hkpConstraintCollisionFilter (deleting, thunk via constraint listener)
void ConstraintCollisionFilter::destroyAndFreeFromBase(ConstraintListener* base)
{
    destroyAndFree(static_cast<ConstraintCollisionFilter*>(base));
}

// @func 0x009DB354 hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter
ConstrainedSystemFilter::~ConstrainedSystemFilter()
{
    if (m_otherFilter)
        m_otherFilter->removeReference();
}

void ConstrainedSystemFilter::destroy(ConstrainedSystemFilter* filter)
{
    filter->~ConstrainedSystemFilter();
}

// @func 0x009DB210 hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter (deleting)
void ConstrainedSystemFilter::destroyAndFree(ConstrainedSystemFilter* filter)
{
    const int size = filter->m_memSizeAndFlags;
    filter->~ConstrainedSystemFilter();
    MemoryRouter::getInstance().heap().blockFree(filter, size);
}

// @func 0x009DB34C hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter (thunk via collidable/collidable filter)
void ConstrainedSystemFilter::destroyFromBase(CollidableCollidableFilter* base)
{
    destroy(static_cast<ConstrainedSystemFilter*>(base));
}
// @func 0x009DB344 hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter (thunk via shape collection filter)
void ConstrainedSystemFilter::destroyFromBase(ShapeCollectionFilter* base)
{
    destroy(static_cast<ConstrainedSystemFilter*>(base));
}
// @func 0x009DB33C hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter (thunk via ray/shape collection filter)
void ConstrainedSystemFilter::destroyFromBase(RayShapeCollectionFilter* base)
{
    destroy(static_cast<ConstrainedSystemFilter*>(base));
}
// @func 0x009DB334 hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter (thunk via ray/collidable filter)
void ConstrainedSystemFilter::destroyFromBase(RayCollidableFilter* base)
{
    destroy(static_cast<ConstrainedSystemFilter*>(base));
}
// @func 0x009DB32C hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter (thunk via constraint listener)
void ConstrainedSystemFilter::destroyFromBase(ConstraintListener* base)
{
    destroy(static_cast<ConstrainedSystemFilter*>(base));
}

// @func 0x009DB208 hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter (deleting, thunk via collidable/collidable filter)
void ConstrainedSystemFilter::destroyAndFreeFromBase(CollidableCollidableFilter* base)
{
    destroyAndFree(static_cast<ConstrainedSystemFilter*>(base));
}
// @func 0x009DB200 hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter (deleting, thunk via shape collection filter)
void ConstrainedSystemFilter::destroyAndFreeFromBase(ShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<ConstrainedSystemFilter*>(base));
}
// @func 0x009DB1F8 hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter (deleting, thunk via ray/shape collection filter)
void ConstrainedSystemFilter::destroyAndFreeFromBase(RayShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<ConstrainedSystemFilter*>(base));
}
// @func 0x009DB1F0 hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter (deleting, thunk via ray/collidable filter)
void ConstrainedSystemFilter::destroyAndFreeFromBase(RayCollidableFilter* base)
{
    destroyAndFree(static_cast<ConstrainedSystemFilter*>(base));
}
// @func 0x009DB1E8 hkpConstrainedSystemFilter::~hkpConstrainedSystemFilter (deleting, thunk via constraint listener)
void ConstrainedSystemFilter::destroyAndFreeFromBase(ConstraintListener* base)
{
    destroyAndFree(static_cast<ConstrainedSystemFilter*>(base));
}

// @func 0x00884C6C hkpCollisionFilter::~hkpCollisionFilter (deleting)
void CollisionFilter::destroyAndFree(CollisionFilter* filter)
{
    const int size = filter->m_memSizeAndFlags;
    filter->CollisionFilter::~CollisionFilter();
    MemoryRouter::getInstance().heap().blockFree(filter, size);
}

// @func 0x00884C64 hkpCollisionFilter::~hkpCollisionFilter (deleting, thunk via collidable/collidable filter)
void CollisionFilter::destroyAndFreeFromBase(CollidableCollidableFilter* base)
{
    destroyAndFree(static_cast<CollisionFilter*>(base));
}
// @func 0x00884C5C hkpCollisionFilter::~hkpCollisionFilter (deleting, thunk via shape collection filter)
void CollisionFilter::destroyAndFreeFromBase(ShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<CollisionFilter*>(base));
}
// @func 0x00884C54 hkpCollisionFilter::~hkpCollisionFilter (deleting, thunk via ray/shape collection filter)
void CollisionFilter::destroyAndFreeFromBase(RayShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<CollisionFilter*>(base));
}
// @func 0x00884C4C hkpCollisionFilter::~hkpCollisionFilter (deleting, thunk via ray/collidable filter)
void CollisionFilter::destroyAndFreeFromBase(RayCollidableFilter* base)
{
    destroyAndFree(static_cast<CollisionFilter*>(base));
}

// @func 0x00886534 hkpNullCollisionFilter::~hkpNullCollisionFilter
void NullCollisionFilter::destroy(NullCollisionFilter* filter)
{
    filter->~NullCollisionFilter();
}

// @func 0x00886414 hkpNullCollisionFilter::~hkpNullCollisionFilter (deleting)
void NullCollisionFilter::destroyAndFree(NullCollisionFilter* filter)
{
    const int size = filter->m_memSizeAndFlags;
    filter->~NullCollisionFilter();
    MemoryRouter::getInstance().heap().blockFree(filter, size);
}

// @func 0x0088652C hkpNullCollisionFilter::~hkpNullCollisionFilter (thunk via collidable/collidable filter)
void NullCollisionFilter::destroyFromBase(CollidableCollidableFilter* base)
{
    destroy(static_cast<NullCollisionFilter*>(base));
}
// @func 0x00886524 hkpNullCollisionFilter::~hkpNullCollisionFilter (thunk via shape collection filter)
void NullCollisionFilter::destroyFromBase(ShapeCollectionFilter* base)
{
    destroy(static_cast<NullCollisionFilter*>(base));
}
// @func 0x0088651C hkpNullCollisionFilter::~hkpNullCollisionFilter (thunk via ray/shape collection filter)
void NullCollisionFilter::destroyFromBase(RayShapeCollectionFilter* base)
{
    destroy(static_cast<NullCollisionFilter*>(base));
}
// @func 0x00886514 hkpNullCollisionFilter::~hkpNullCollisionFilter (thunk via ray/collidable filter)
void NullCollisionFilter::destroyFromBase(RayCollidableFilter* base)
{
    destroy(static_cast<NullCollisionFilter*>(base));
}
// @func 0x0088640C hkpNullCollisionFilter::~hkpNullCollisionFilter (deleting, thunk via collidable/collidable filter)
void NullCollisionFilter::destroyAndFreeFromBase(CollidableCollidableFilter* base)
{
    destroyAndFree(static_cast<NullCollisionFilter*>(base));
}
// @func 0x00886404 hkpNullCollisionFilter::~hkpNullCollisionFilter (deleting, thunk via shape collection filter)
void NullCollisionFilter::destroyAndFreeFromBase(ShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<NullCollisionFilter*>(base));
}
// @func 0x008863FC hkpNullCollisionFilter::~hkpNullCollisionFilter (deleting, thunk via ray/shape collection filter)
void NullCollisionFilter::destroyAndFreeFromBase(RayShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<NullCollisionFilter*>(base));
}
// @func 0x008863F4 hkpNullCollisionFilter::~hkpNullCollisionFilter (deleting, thunk via ray/collidable filter)
void NullCollisionFilter::destroyAndFreeFromBase(RayCollidableFilter* base)
{
    destroyAndFree(static_cast<NullCollisionFilter*>(base));
}

} // namespace hk
