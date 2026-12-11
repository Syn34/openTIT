// Teardown of the pair / constraint collision filters (see hkPairCollisionFilter.h).
#include "middleware/havok/hkPairCollisionFilter.h"
#include "middleware/havok/hkMemory.h"
#include "sly/physics/PhysicsWorld.h"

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

// TODO(0x00907C84 hkpConstraintCollisionFilter::constraintAddedCallback)
void ConstraintCollisionFilter::constraintAddedCallback(sly::physics::Constraint*) {}

// TODO(0x00907DF0 hkpConstraintCollisionFilter::constraintRemovedCallback)
void ConstraintCollisionFilter::constraintRemovedCallback(sly::physics::Constraint*) {}

// @func 0x009081A8 hkpConstraintCollisionFilter::constraintBreakingCallback
void ConstraintCollisionFilter::constraintBreakingCallback(const ConstraintEvent& event)
{
    sly::physics::Constraint* constraint = event.constraint;
    if (event.world->CriticalOperationsLocked())
        event.world->QueueOperation([this, constraint] { constraintRemovedCallback(constraint); });
    else
        constraintRemovedCallback(constraint);
}

// @func 0x00908108 hkpConstraintCollisionFilter::constraintRepairedCallback
void ConstraintCollisionFilter::constraintRepairedCallback(const ConstraintEvent& event)
{
    sly::physics::Constraint* constraint = event.constraint;
    if (event.world->CriticalOperationsLocked())
        event.world->QueueOperation([this, constraint] { constraintAddedCallback(constraint); });
    else
        constraintAddedCallback(constraint);
}

// @func 0x009081A0 hkpConstraintCollisionFilter::constraintBreakingCallback (thunk via constraint listener)
void ConstraintCollisionFilter::constraintBreakingCallbackFromBase(ConstraintListener* base, const ConstraintEvent& event)
{
    static_cast<ConstraintCollisionFilter*>(base)->constraintBreakingCallback(event);
}

// @func 0x00908100 hkpConstraintCollisionFilter::constraintRepairedCallback (thunk via constraint listener)
void ConstraintCollisionFilter::constraintRepairedCallbackFromBase(ConstraintListener* base, const ConstraintEvent& event)
{
    static_cast<ConstraintCollisionFilter*>(base)->constraintRepairedCallback(event);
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

// @func 0x0088592C hkpGroupFilter::~hkpGroupFilter
void GroupFilter::destroy(GroupFilter* filter)
{
    filter->~GroupFilter();
}

// @func 0x0088580C hkpGroupFilter::~hkpGroupFilter (deleting)
void GroupFilter::destroyAndFree(GroupFilter* filter)
{
    const int size = filter->m_memSizeAndFlags;
    filter->~GroupFilter();
    MemoryRouter::getInstance().heap().blockFree(filter, size);
}

// @func 0x00885924 hkpGroupFilter::~hkpGroupFilter (thunk via collidable/collidable filter)
void GroupFilter::destroyFromBase(CollidableCollidableFilter* base)
{
    destroy(static_cast<GroupFilter*>(base));
}

// @func 0x0088591C hkpGroupFilter::~hkpGroupFilter (thunk via shape collection filter)
void GroupFilter::destroyFromBase(ShapeCollectionFilter* base)
{
    destroy(static_cast<GroupFilter*>(base));
}

// @func 0x00885914 hkpGroupFilter::~hkpGroupFilter (thunk via ray/shape collection filter)
void GroupFilter::destroyFromBase(RayShapeCollectionFilter* base)
{
    destroy(static_cast<GroupFilter*>(base));
}

// @func 0x0088590C hkpGroupFilter::~hkpGroupFilter (thunk via ray/collidable filter)
void GroupFilter::destroyFromBase(RayCollidableFilter* base)
{
    destroy(static_cast<GroupFilter*>(base));
}

// @func 0x00885804 hkpGroupFilter::~hkpGroupFilter (deleting, thunk via collidable/collidable filter)
void GroupFilter::destroyAndFreeFromBase(CollidableCollidableFilter* base)
{
    destroyAndFree(static_cast<GroupFilter*>(base));
}

// @func 0x008857FC hkpGroupFilter::~hkpGroupFilter (deleting, thunk via shape collection filter)
void GroupFilter::destroyAndFreeFromBase(ShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<GroupFilter*>(base));
}

// @func 0x008857F4 hkpGroupFilter::~hkpGroupFilter (deleting, thunk via ray/shape collection filter)
void GroupFilter::destroyAndFreeFromBase(RayShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<GroupFilter*>(base));
}

// @func 0x008857EC hkpGroupFilter::~hkpGroupFilter (deleting, thunk via ray/collidable filter)
void GroupFilter::destroyAndFreeFromBase(RayCollidableFilter* base)
{
    destroyAndFree(static_cast<GroupFilter*>(base));
}

// @func 0x009DBBB0 hkpGroupCollisionFilter::~hkpGroupCollisionFilter
void GroupCollisionFilter::destroy(GroupCollisionFilter* filter)
{
    filter->~GroupCollisionFilter();
}

// @func 0x009DBC88 hkpGroupCollisionFilter::~hkpGroupCollisionFilter (deleting)
void GroupCollisionFilter::destroyAndFree(GroupCollisionFilter* filter)
{
    const int size = filter->m_memSizeAndFlags;
    filter->~GroupCollisionFilter();
    MemoryRouter::getInstance().heap().blockFree(filter, size);
}

// @func 0x009DBBA8 hkpGroupCollisionFilter::~hkpGroupCollisionFilter (thunk via collidable/collidable filter)
void GroupCollisionFilter::destroyFromBase(CollidableCollidableFilter* base)
{
    destroy(static_cast<GroupCollisionFilter*>(base));
}

// @func 0x009DBBA0 hkpGroupCollisionFilter::~hkpGroupCollisionFilter (thunk via shape collection filter)
void GroupCollisionFilter::destroyFromBase(ShapeCollectionFilter* base)
{
    destroy(static_cast<GroupCollisionFilter*>(base));
}

// @func 0x009DBB98 hkpGroupCollisionFilter::~hkpGroupCollisionFilter (thunk via ray/shape collection filter)
void GroupCollisionFilter::destroyFromBase(RayShapeCollectionFilter* base)
{
    destroy(static_cast<GroupCollisionFilter*>(base));
}

// @func 0x009DBB90 hkpGroupCollisionFilter::~hkpGroupCollisionFilter (thunk via ray/collidable filter)
void GroupCollisionFilter::destroyFromBase(RayCollidableFilter* base)
{
    destroy(static_cast<GroupCollisionFilter*>(base));
}

// @func 0x009DBC80 hkpGroupCollisionFilter::~hkpGroupCollisionFilter (deleting, thunk via collidable/collidable filter)
void GroupCollisionFilter::destroyAndFreeFromBase(CollidableCollidableFilter* base)
{
    destroyAndFree(static_cast<GroupCollisionFilter*>(base));
}

// @func 0x009DBC78 hkpGroupCollisionFilter::~hkpGroupCollisionFilter (deleting, thunk via shape collection filter)
void GroupCollisionFilter::destroyAndFreeFromBase(ShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<GroupCollisionFilter*>(base));
}

// @func 0x009DBC70 hkpGroupCollisionFilter::~hkpGroupCollisionFilter (deleting, thunk via ray/shape collection filter)
void GroupCollisionFilter::destroyAndFreeFromBase(RayShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<GroupCollisionFilter*>(base));
}

// @func 0x009DBC68 hkpGroupCollisionFilter::~hkpGroupCollisionFilter (deleting, thunk via ray/collidable filter)
void GroupCollisionFilter::destroyAndFreeFromBase(RayCollidableFilter* base)
{
    destroyAndFree(static_cast<GroupCollisionFilter*>(base));
}

// @func 0x009DB558 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter
DisableEntityCollisionFilter::~DisableEntityCollisionFilter()
{
    // Stop listening to every body still on the list (removal is a no-op for a body
    // that never registered this listener), then free the list.
    const EntityListener* listenerKey = this;
    for (sly::physics::Body* body : m_disabledEntities)
        body->RemoveEntityListener(listenerKey);
    m_disabledEntities.clearAndDeallocate();
}

void DisableEntityCollisionFilter::destroy(DisableEntityCollisionFilter* filter)
{
    filter->~DisableEntityCollisionFilter();
}

// @func 0x009DB8D8 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter (deleting)
void DisableEntityCollisionFilter::destroyAndFree(DisableEntityCollisionFilter* filter)
{
    const int size = filter->m_memSizeAndFlags;
    filter->~DisableEntityCollisionFilter();
    MemoryRouter::getInstance().heap().blockFree(filter, size);
}

// @func 0x009DB550 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter (thunk via collidable/collidable filter)
void DisableEntityCollisionFilter::destroyFromBase(CollidableCollidableFilter* base)
{
    destroy(static_cast<DisableEntityCollisionFilter*>(base));
}

// @func 0x009DB548 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter (thunk via shape collection filter)
void DisableEntityCollisionFilter::destroyFromBase(ShapeCollectionFilter* base)
{
    destroy(static_cast<DisableEntityCollisionFilter*>(base));
}

// @func 0x009DB540 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter (thunk via ray/shape collection filter)
void DisableEntityCollisionFilter::destroyFromBase(RayShapeCollectionFilter* base)
{
    destroy(static_cast<DisableEntityCollisionFilter*>(base));
}

// @func 0x009DB538 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter (thunk via ray/collidable filter)
void DisableEntityCollisionFilter::destroyFromBase(RayCollidableFilter* base)
{
    destroy(static_cast<DisableEntityCollisionFilter*>(base));
}

// @func 0x009DB530 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter (thunk via entity listener)
void DisableEntityCollisionFilter::destroyFromBase(EntityListener* base)
{
    destroy(static_cast<DisableEntityCollisionFilter*>(base));
}

// @func 0x009DB8D0 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter (deleting, thunk via collidable/collidable filter)
void DisableEntityCollisionFilter::destroyAndFreeFromBase(CollidableCollidableFilter* base)
{
    destroyAndFree(static_cast<DisableEntityCollisionFilter*>(base));
}

// @func 0x009DB8C8 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter (deleting, thunk via shape collection filter)
void DisableEntityCollisionFilter::destroyAndFreeFromBase(ShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<DisableEntityCollisionFilter*>(base));
}

// @func 0x009DB8C0 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter (deleting, thunk via ray/shape collection filter)
void DisableEntityCollisionFilter::destroyAndFreeFromBase(RayShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<DisableEntityCollisionFilter*>(base));
}

// @func 0x009DB8B8 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter (deleting, thunk via ray/collidable filter)
void DisableEntityCollisionFilter::destroyAndFreeFromBase(RayCollidableFilter* base)
{
    destroyAndFree(static_cast<DisableEntityCollisionFilter*>(base));
}

// @func 0x009DB8B0 hkpDisableEntityCollisionFilter::~hkpDisableEntityCollisionFilter (deleting, thunk via entity listener)
void DisableEntityCollisionFilter::destroyAndFreeFromBase(EntityListener* base)
{
    destroyAndFree(static_cast<DisableEntityCollisionFilter*>(base));
}


// Second copy of the complete destructor body.
// @func 0x009088E0 hkpPairCollisionFilter::~hkpPairCollisionFilter (second copy)
void PairCollisionFilter::destroy(PairCollisionFilter* filter)
{
    filter->~PairCollisionFilter();
}

// @func 0x009084C8 hkpPairCollisionFilter::~hkpPairCollisionFilter (deleting)
void PairCollisionFilter::destroyAndFree(PairCollisionFilter* filter)
{
    const int size = filter->m_memSizeAndFlags;
    filter->~PairCollisionFilter();
    MemoryRouter::getInstance().heap().blockFree(filter, size);
}

// @func 0x009088D4 hkpPairCollisionFilter::~hkpPairCollisionFilter (thunk via collidable/collidable filter)
void PairCollisionFilter::destroyFromBase(CollidableCollidableFilter* base)
{
    destroy(static_cast<PairCollisionFilter*>(base));
}

// @func 0x009088CC hkpPairCollisionFilter::~hkpPairCollisionFilter (thunk via shape collection filter)
void PairCollisionFilter::destroyFromBase(ShapeCollectionFilter* base)
{
    destroy(static_cast<PairCollisionFilter*>(base));
}

// @func 0x009088C4 hkpPairCollisionFilter::~hkpPairCollisionFilter (thunk via ray/shape collection filter)
void PairCollisionFilter::destroyFromBase(RayShapeCollectionFilter* base)
{
    destroy(static_cast<PairCollisionFilter*>(base));
}

// @func 0x009088BC hkpPairCollisionFilter::~hkpPairCollisionFilter (thunk via ray/collidable filter)
void PairCollisionFilter::destroyFromBase(RayCollidableFilter* base)
{
    destroy(static_cast<PairCollisionFilter*>(base));
}

// @func 0x009084C0 hkpPairCollisionFilter::~hkpPairCollisionFilter (deleting, thunk via collidable/collidable filter)
void PairCollisionFilter::destroyAndFreeFromBase(CollidableCollidableFilter* base)
{
    destroyAndFree(static_cast<PairCollisionFilter*>(base));
}

// @func 0x009084B8 hkpPairCollisionFilter::~hkpPairCollisionFilter (deleting, thunk via shape collection filter)
void PairCollisionFilter::destroyAndFreeFromBase(ShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<PairCollisionFilter*>(base));
}

// @func 0x009084B0 hkpPairCollisionFilter::~hkpPairCollisionFilter (deleting, thunk via ray/shape collection filter)
void PairCollisionFilter::destroyAndFreeFromBase(RayShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<PairCollisionFilter*>(base));
}

// @func 0x009084A8 hkpPairCollisionFilter::~hkpPairCollisionFilter (deleting, thunk via ray/collidable filter)
void PairCollisionFilter::destroyAndFreeFromBase(RayCollidableFilter* base)
{
    destroyAndFree(static_cast<PairCollisionFilter*>(base));
}

// Releases every listed filter, then frees the list.
// @func 0x00886220 hkpCollisionFilterList::~hkpCollisionFilterList
CollisionFilterList::~CollisionFilterList()
{
    for (CollisionFilter* filter : m_collisionFilters)
        filter->removeReference();
    m_collisionFilters.clearAndDeallocate();
}

void CollisionFilterList::destroy(CollisionFilterList* filter)
{
    filter->~CollisionFilterList();
}

// @func 0x00886080 hkpCollisionFilterList::~hkpCollisionFilterList (deleting)
void CollisionFilterList::destroyAndFree(CollisionFilterList* filter)
{
    const int size = filter->m_memSizeAndFlags;
    filter->~CollisionFilterList();
    MemoryRouter::getInstance().heap().blockFree(filter, size);
}

// @func 0x00886218 hkpCollisionFilterList::~hkpCollisionFilterList (thunk via collidable/collidable filter)
void CollisionFilterList::destroyFromBase(CollidableCollidableFilter* base)
{
    destroy(static_cast<CollisionFilterList*>(base));
}

// @func 0x00886210 hkpCollisionFilterList::~hkpCollisionFilterList (thunk via shape collection filter)
void CollisionFilterList::destroyFromBase(ShapeCollectionFilter* base)
{
    destroy(static_cast<CollisionFilterList*>(base));
}

// @func 0x00886208 hkpCollisionFilterList::~hkpCollisionFilterList (thunk via ray/shape collection filter)
void CollisionFilterList::destroyFromBase(RayShapeCollectionFilter* base)
{
    destroy(static_cast<CollisionFilterList*>(base));
}

// @func 0x00886200 hkpCollisionFilterList::~hkpCollisionFilterList (thunk via ray/collidable filter)
void CollisionFilterList::destroyFromBase(RayCollidableFilter* base)
{
    destroy(static_cast<CollisionFilterList*>(base));
}

// @func 0x00886078 hkpCollisionFilterList::~hkpCollisionFilterList (deleting, thunk via collidable/collidable filter)
void CollisionFilterList::destroyAndFreeFromBase(CollidableCollidableFilter* base)
{
    destroyAndFree(static_cast<CollisionFilterList*>(base));
}

// @func 0x00886070 hkpCollisionFilterList::~hkpCollisionFilterList (deleting, thunk via shape collection filter)
void CollisionFilterList::destroyAndFreeFromBase(ShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<CollisionFilterList*>(base));
}

// @func 0x00886068 hkpCollisionFilterList::~hkpCollisionFilterList (deleting, thunk via ray/shape collection filter)
void CollisionFilterList::destroyAndFreeFromBase(RayShapeCollectionFilter* base)
{
    destroyAndFree(static_cast<CollisionFilterList*>(base));
}

// @func 0x00886060 hkpCollisionFilterList::~hkpCollisionFilterList (deleting, thunk via ray/collidable filter)
void CollisionFilterList::destroyAndFreeFromBase(RayCollidableFilter* base)
{
    destroyAndFree(static_cast<CollisionFilterList*>(base));
}

} // namespace hk
