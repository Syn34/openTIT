// Teardown of the pair / constraint collision filters (see hkPairCollisionFilter.h).
#include "middleware/havok/hkPairCollisionFilter.h"

#include "middleware/havok/hkConstraintInstance.h"
#include "middleware/havok/hkEntityCallbackUtil.h"
#include "middleware/havok/hkSimpleContactMgr.h"
#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkWorldListeners.h"
#include "sly/physics/PhysicsConstraints.h"
#include "sly/physics/PhysicsWorld.h"

#include <algorithm>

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

std::uint32_t PairCollisionFilter::pairHash(const void* lo, const void* hi)
{
    std::uint64_t key = (std::uint64_t(std::uintptr_t(lo)) << 28) + std::uint64_t(std::uintptr_t(hi));
    return std::uint32_t((key >> 4) * 0x9E3779B1u);
}

int PairCollisionFilter::findPair(const void* lo, const void* hi) const
{
    if (m_hashMod <= 0)
        return -1;
    for (int i = int(pairHash(lo, hi) & std::uint32_t(m_hashMod));; i = (i + 1) & m_hashMod) {
        const PairSlot& slot = m_pairs[i];
        if (!slot.entityA || !slot.entityB)
            return -1;
        if (slot.entityA == lo && slot.entityB == hi)
            return i;
    }
}

// @func 0x00908BC0 hkMap<hkpPairFilterKey, hkUint64>::resizeTable
void PairCollisionFilter::resizePairs(int numSlots)
{
    numSlots = numSlots < 8 ? 8 : numSlots;
    PairSlot* oldPairs = m_pairs;
    const int oldSlots = m_hashMod + 1;
    const bool ownedOld = m_numPairsAndFlags >= 0;
    auto& heap = ContainerAllocator<RouterSlot::Heap>::s_alloc;

    m_pairs = static_cast<PairSlot*>(heap.blockAlloc(int(sizeof(PairSlot)) * numSlots));
    for (int i = 0; i < numSlots; ++i)
        m_pairs[i] = PairSlot{nullptr, nullptr, 0};
    m_hashMod = numSlots - 1;
    m_numPairsAndFlags = 0;
    for (int i = 0; i < oldSlots; ++i)
        if (oldPairs[i].entityA && oldPairs[i].entityB)
            insertPair(oldPairs[i].entityA, oldPairs[i].entityB, oldPairs[i].count);
    if (ownedOld && oldPairs)
        heap.blockFree(oldPairs, int(sizeof(PairSlot)) * oldSlots);
}

void PairCollisionFilter::insertPair(const void* lo, const void* hi, std::uint64_t count)
{
    if (2 * numPairs() > m_hashMod) {
        int slots = (m_hashMod + 1) * 2;
        resizePairs(slots);
    }
    int i = int(pairHash(lo, hi) & std::uint32_t(m_hashMod));
    while (m_pairs[i].entityA && m_pairs[i].entityB && !(m_pairs[i].entityA == lo && m_pairs[i].entityB == hi))
        i = (i + 1) & m_hashMod;
    if (!m_pairs[i].entityA || !m_pairs[i].entityB)
        ++m_numPairsAndFlags;
    m_pairs[i] = PairSlot{lo, hi, count};
}

// Removal keeps every probe chain unbroken: later entries of the cluster that
// hash at or before the hole move back into it.
void PairCollisionFilter::removePairAt(int index)
{
    --m_numPairsAndFlags;
    m_pairs[index] = PairSlot{nullptr, nullptr, 0};
    int hole = index;
    for (int i = (index + 1) & m_hashMod; m_pairs[i].entityA && m_pairs[i].entityB; i = (i + 1) & m_hashMod) {
        int home = int(pairHash(m_pairs[i].entityA, m_pairs[i].entityB) & std::uint32_t(m_hashMod));
        bool movable = (hole <= i) ? (home <= hole || home > i) : (home <= hole && home > i);
        if (movable) {
            m_pairs[hole] = m_pairs[i];
            m_pairs[i] = PairSlot{nullptr, nullptr, 0};
            hole = i;
        }
    }
}

// @func 0x009099E0 hkpPairCollisionFilter::disableCollisionsBetween
int PairCollisionFilter::disableCollisionsBetween(const void* entityA, const void* entityB)
{
    const void* lo = entityA < entityB ? entityA : entityB;
    const void* hi = entityA < entityB ? entityB : entityA;
    int index = findPair(lo, hi);
    std::uint64_t count = index >= 0 ? m_pairs[index].count + 1 : 1;
    insertPair(lo, hi, count);
    return int(count);
}

// @func 0x00909378 hkpPairCollisionFilter::enableCollisionsBetween
int PairCollisionFilter::enableCollisionsBetween(const void* entityA, const void* entityB)
{
    const void* lo = entityA < entityB ? entityA : entityB;
    const void* hi = entityA < entityB ? entityB : entityA;
    int index = findPair(lo, hi);
    if (index < 0 || m_pairs[index].count == 0)
        return 0;
    std::uint64_t count = m_pairs[index].count - 1;
    if (count == 0)
        removePairAt(index);
    else
        m_pairs[index].count = count;
    return int(count);
}

// The console skips contact-point constraints (type 11); the port's world has
// no constraint objects for contacts, so every constraint counts. The first
// constraint between two bodies in a world stops their collisions; with no
// collision agents on the PC the world only needs its critical operations
// bracketed (queued changes run when the bracket closes).
// @func 0x00907BDC hkpConstraintCollisionFilter::init
void ConstraintCollisionFilter::init(sly::physics::World* world)
{
    ConstraintListener* self = this;
    const auto& listeners = constraintListeners(world);
    if (std::find(listeners.begin(), listeners.end(), self) == listeners.end())
        addConstraintListener(world, self);
}

// @func 0x00907C84 hkpConstraintCollisionFilter::constraintAddedCallback
// @func 0x00907C7C hkpConstraintCollisionFilter::constraintAddedCallback (thunk via constraint listener)
void ConstraintCollisionFilter::constraintAddedCallback(sly::physics::Constraint* constraint)
{
    if (constraint)
        joined(constraint->BodyA(), constraint->BodyB());
}

void ConstraintCollisionFilter::joined(sly::physics::Body* a, sly::physics::Body* b)
{
    if (!a || !b || a->GetShape().kind == sly::physics::ShapeKind::None ||
        b->GetShape().kind == sly::physics::ShapeKind::None)
        return;
    if (disableCollisionsBetween(a, b) != 1)
        return;
    if (sly::physics::World* world = a->GetWorld()) {
        world->LockCriticalOperations();
        world->DropCollisionBetween(a, b);
        world->UnlockCriticalOperations();
    }
}

// The last constraint between the bodies gone, they collide again unless the
// child filter keeps them apart.
// @func 0x00907DF0 hkpConstraintCollisionFilter::constraintRemovedCallback
// @func 0x00907DE8 hkpConstraintCollisionFilter::constraintRemovedCallback (thunk via constraint listener)
void ConstraintCollisionFilter::constraintRemovedCallback(sly::physics::Constraint* constraint)
{
    if (constraint)
        separated(constraint->BodyA(), constraint->BodyB());
}

void ConstraintCollisionFilter::separated(sly::physics::Body* a, sly::physics::Body* b)
{
    if (!a || !b || a->GetShape().kind == sly::physics::ShapeKind::None ||
        b->GetShape().kind == sly::physics::ShapeKind::None)
        return;
    if (enableCollisionsBetween(a, b) > 0)
        return;
    sly::physics::World* world = a->GetWorld();
    if (!world)
        return;
    if (childFilter() && !world->FilterAccepts(a->FilterInfo(), b->FilterInfo()))
        return;
    world->ReenableCollisionBetween(a, b);
}

namespace {
// The body an instance's entity stands for, or null.
sly::physics::Body* bodyOf(const ConstrainedEntity* entity) { return entity ? entity->body : nullptr; }

bool isContactConstraint(const ConstraintInstanceImpl& constraint)
{
    return dynamic_cast<const SimpleContactConstraintData*>(constraint.getData()) != nullptr;
}

// What the world's operation queue does for a constraint that broke or was repaired.
// @func 0x00907B48 hkpConstraintCollisionFilter, a queued change (NOTE: name not recovered)
template <class AnyConstraint>
void applyQueuedChange(ConstraintCollisionFilter& filter, AnyConstraint* constraint, bool isRepaired)
{
    if (isRepaired)
        filter.constraintAddedCallback(constraint);
    else
        filter.constraintRemovedCallback(constraint);
}

// Runs `change` now, or when the world's critical section ends.
template <class F>
void runWhenUnlocked(const ConstraintInstanceImpl& constraint, F change)
{
    const sly::physics::Body* a = bodyOf(constraint.entityA());
    sly::physics::World* world = a ? a->GetWorld() : nullptr;
    if (world && world->CriticalOperationsLocked())
        world->QueueOperation(change);
    else
        change();
}
} // namespace

void ConstraintCollisionFilter::constraintAddedCallback(ConstraintInstanceImpl* constraint)
{
    if (constraint && !isContactConstraint(*constraint))
        joined(bodyOf(constraint->entityA()), bodyOf(constraint->entityB()));
}

void ConstraintCollisionFilter::constraintRemovedCallback(ConstraintInstanceImpl* constraint)
{
    if (constraint && !isContactConstraint(*constraint))
        separated(bodyOf(constraint->entityA()), bodyOf(constraint->entityB()));
}

void ConstraintCollisionFilter::constraintBreakingCallback(const ConstraintBrokenEvent& event)
{
    ConstraintInstanceImpl* constraint = event.constraintInstance;
    runWhenUnlocked(*constraint, [this, constraint] { applyQueuedChange(*this, constraint, false); });
}

void ConstraintCollisionFilter::constraintRepairedCallback(const ConstraintRepairedEvent& event)
{
    ConstraintInstanceImpl* constraint = event.constraintInstance;
    runWhenUnlocked(*constraint, [this, constraint] { applyQueuedChange(*this, constraint, true); });
}

// @func 0x009081A8 hkpConstraintCollisionFilter::constraintBreakingCallback
void ConstraintCollisionFilter::constraintBreakingCallback(const ConstraintEvent& event)
{
    sly::physics::Constraint* constraint = event.constraint;
    if (event.world->CriticalOperationsLocked())
        event.world->QueueOperation([this, constraint] { applyQueuedChange(*this, constraint, false); });
    else
        constraintRemovedCallback(constraint);
}

// @func 0x00908108 hkpConstraintCollisionFilter::constraintRepairedCallback
void ConstraintCollisionFilter::constraintRepairedCallback(const ConstraintEvent& event)
{
    sly::physics::Constraint* constraint = event.constraint;
    if (event.world->CriticalOperationsLocked())
        event.world->QueueOperation([this, constraint] { applyQueuedChange(*this, constraint, true); });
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

// The filter header (type, postpone flags) starts out zeroed: HK_FILTER_UNKNOWN.
// @func 0x00884BF0 hkpCollisionFilter::hkpCollisionFilter
CollisionFilter::CollisionFilter() : m_filterHeader{} {}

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
// @func 0x00884FB8 hkpGroupFilter::~hkpGroupFilter (identical copy, called by the game's filter teardown)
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

void DisableEntityCollisionFilter::entityRemovedCallback(EntityCallbackTarget* entity)
{
    if (entity->m_body)
        entityRemovedCallback(entity->m_body);
}

// @func 0x009DB7D8 hkpDisableEntityCollisionFilter::entityRemovedCallback
void DisableEntityCollisionFilter::entityRemovedCallback(sly::physics::Body* entity)
{
    if (!entity)
        return;
    for (int i = 0; i < m_disabledEntities.size(); ++i) {
        if (m_disabledEntities[i] == entity) {
            // Unordered removal: the last entry takes the freed slot.
            m_disabledEntities[i] = m_disabledEntities[m_disabledEntities.size() - 1];
            m_disabledEntities.removeAtAndCopy(m_disabledEntities.size() - 1, int(sizeof(sly::physics::Body*)));
            break;
        }
    }
    const EntityListener* listenerKey = this;
    entity->RemoveEntityListener(listenerKey);
}

// @func 0x009DB4A8 hkpDisableEntityCollisionFilter::isCollisionEnabled
bool DisableEntityCollisionFilter::isCollidableCollisionEnabled(const Collidable& a, const Collidable& b) const
{
    // Each listed entity embeds its root collidable; a pair is rejected as soon as
    // either side is the collidable of a listed entity.
    for (int i = 0; i < m_disabledEntities.size(); ++i) {
        const void* owner = m_disabledEntities[i];
        if (ownerEntity(a) == owner || ownerEntity(b) == owner)
            return false;
    }
    return true;
}

// @func 0x009DB4A0 hkpDisableEntityCollisionFilter::isCollisionEnabled (thunk via collidable/collidable filter)
bool DisableEntityCollisionFilter::isCollidableCollisionEnabledFromBase(const CollidableCollidableFilter* base,
                                                                        const Collidable& a, const Collidable& b)
{
    return static_cast<const DisableEntityCollisionFilter*>(base)->isCollidableCollisionEnabled(a, b);
}

// @func 0x009DB7D0 hkpDisableEntityCollisionFilter::entityRemovedCallback (thunk via entity listener)
void DisableEntityCollisionFilter::entityRemovedCallbackFromBase(EntityListener* base, sly::physics::Body* entity)
{
    static_cast<DisableEntityCollisionFilter*>(base)->entityRemovedCallback(entity);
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
