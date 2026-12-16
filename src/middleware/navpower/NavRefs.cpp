// Intrusively counted NavPower handles.
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavMover.h"

#include <new>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavObstacleCarve.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall2.h"

namespace navpower::refs {

void DropReference(RefBlock* block) {
    block->refsAndFlags_4 -= RefBlock::kCountUnit;
    if (block->refsAndFlags_4 & RefBlock::kCountMask) return;

    if (block->OwnershipBits() == 4) {
        // Blocks of kind 0x10 / 0x30 are also registered with a system service.
        if (block->KindBits() == 0x10 || block->KindBits() == 0x30) small2::CallSystemServiceSlot9(block);
        delete block->object_0;
    }
    r8::Memory().Free(block);
}

// @func 0x0062FE3C RefPtr::Release
// @func 0x006302A8 RefPtr::Release
// @func 0x00632414 RefPtr::Release
// @func 0x00638498 RefPtr::Release
// @func 0x006773F8 RefPtr::Release
// @func 0x00679348 RefPtr::Release
// @func 0x00679DC0 RefPtr::Release
void RefPtr::Release() {
    // NOTE: the original does nothing once the NavPower system is gone.
    if (!block) return;
    api::NavLock lock;
    if (!block) return;
    DropReference(block);
    block = nullptr;
}

// @func 0x00637D14 RefPtr::Assign
// @func 0x0062FCC8 RefPtr::Assign
// @func 0x0062FF90 RefPtr::Assign
// @func 0x00679720 RefPtr::Assign
RefPtr* RefPtr::Assign(const RefPtr& other) {
    api::NavLock lock;
    if (this != &other) {
        if (block) DropReference(block);
        block = other.block;
        if (block) block->refsAndFlags_4 += RefBlock::kCountUnit;
    }
    return this;
}

namespace {
// The object's reference block, created and linked to the object when it has none.
RefBlock* BlockOf(ObjectWithBlock* object) {
    if (object->block_4) return object->block_4;
    // NOTE: the original keeps the two low flag bits of the recycled memory; a fresh
    // block starts with them clear here.
    void* mem = r8::Memory().Allocate(sizeof(async::TrackedState), small2::g_defaultTag);
    auto* state = new (mem) async::TrackedState{};
    state->Link(reinterpret_cast<async::LinkPartner*>(object));
    return reinterpret_cast<RefBlock*>(state);
}
}  // namespace

// @func 0x00630104 RefPtr::SetObject
RefPtr* RefPtr::SetObject(ObjectWithBlock* object) {
    if (block) {
        if (block->object_0 == reinterpret_cast<RefTarget*>(object)) return this;
        DropReference(block);
    }
    block = object ? BlockOf(object) : nullptr;
    if (block) block->refsAndFlags_4 += RefBlock::kCountUnit;
    return this;
}

// @func 0x00679488 RefPtr::InitFromObject
RefPtr* RefPtr::InitFromObject(ObjectWithBlock* object) {
    RefBlock* target = object ? BlockOf(object) : nullptr;
    api::NavLock lock;
    block = target;
    if (block) block->refsAndFlags_4 += RefBlock::kCountUnit;
    return this;
}

// @func 0x0067B070 DropUnownedReference
void DropUnownedReference(RefBlock* block) {
    if (block->OwnershipBits() != 0) return;
    DropReference(block);
}

// ---- tracked handles ------------------------------------------------------------------------
// @func 0x0066FE0C TrackedHandle::TrackedHandle
TrackedHandle::TrackedHandle(RefBlock* block) : block_4(block) {
    reinterpret_cast<async::TrackedState*>(block)->Touch();
}

// @func 0x0066FDA4 TrackedHandle::~TrackedHandle
// @func 0x0066FDD8 TrackedHandle::~TrackedHandle
// NOTE: deleting-destructor variant that frees through the global operator delete.
// @func 0x0066FD5C TrackedHandle::~TrackedHandle
TrackedHandle::~TrackedHandle() { DropUnownedReference(block_4); }

void TrackedHandle::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x00A6FEAC TrackedHandleF2C1F8::~TrackedHandleF2C1F8
// @func 0x00A6FDF4 TrackedHandleF2C1F8::~TrackedHandleF2C1F8  (deleting destructor)
TrackedHandleF2C1F8::~TrackedHandleF2C1F8() = default;

// @func 0x00637A64 TrackedHandleF2C1F8::DestroyTarget
void TrackedHandleF2C1F8::DestroyTarget() {
    api::NavLock lock;
    if (block_4->object_0) {
        // NOTE: the block's object is the obstacle (same object, separate type models).
        obstacles::DestroyObstacleApi(static_cast<obstacles::Obstacle*>(static_cast<void*>(block_4->object_0)));
    } else {
        block_4->refsAndFlags_4 = (block_4->refsAndFlags_4 & ~0xF0u) | 0x40u;
    }
}

namespace {
constexpr uint32_t kKindQueued = 0x10, kKindCreated = 0x20, kKindCancelled = 0x40;
void CancelQueuedCreation(RefBlock* block) {
    api::System().asyncSim_40->CancelPendingCreation(block);
    block->refsAndFlags_4 = (block->refsAndFlags_4 & ~0xF0u) | kKindCancelled;
}
obstacles::Obstacle* ObstacleOf(const RefBlock* block) {
    // NOTE: the block's object is the obstacle (same object, separate type models).
    return static_cast<obstacles::Obstacle*>(static_cast<void*>(block->object_0));
}
}  // namespace

// @func 0x00637798 DestroyObstacleRef
void DestroyObstacleRef(RefBlock* block) {
    api::NavLock lock;
    if (!block->object_0) return;
    if (block->KindBits() == kKindCreated)
        obstacles::DestroyObstacleApi(ObstacleOf(block));
    else if (block->KindBits() == kKindQueued)
        CancelQueuedCreation(block);
}

// @func 0x0060EABC DestroyLinkRef
void DestroyLinkRef(RefBlock* block) {
    api::NavLock lock;
    if (!block->object_0) return;
    if (block->KindBits() == kKindCreated)
        api::DestroyLink(static_cast<r23::LinkType*>(static_cast<void*>(block->object_0)));  // NOTE: same object
    else if (block->KindBits() == kKindQueued)
        CancelQueuedCreation(block);
}

// @func 0x00637894 DestroyObstacleHandle
void DestroyObstacleHandle(const RefPtr& handle) {
    api::NavLock lock;
    RefBlock* block = handle.block;
    if (!block) return;
    if (block->KindBits() == kKindCreated) {
        api::AsyncSimulator* async = api::System().asyncSim_40;
        if (!async->IsSimulating()) {
            obstacles::DestroyObstacleApi(ObstacleOf(block));
        } else {
            void* storage = r8::Memory().Allocate(sizeof(TrackedHandleF2C1F8), r8::g_rangeCategory);
            async->DeferDestroy(new (storage) TrackedHandleF2C1F8(block));
        }
    } else if (block->KindBits() == kKindQueued) {
        CancelQueuedCreation(block);
    }
}

// @func 0x00A76C88 TrackedHandleF2C458::~TrackedHandleF2C458
// @func 0x00A76C10 TrackedHandleF2C458::~TrackedHandleF2C458  (deleting destructor)
TrackedHandleF2C458::~TrackedHandleF2C458() = default;

// @func 0x0067B584 NewValueHandle
TrackedHandleF2C458* NewValueHandle(float value) {
    auto* block = static_cast<RefBlock*>(r8::Memory().Allocate(sizeof(RefBlock), r8::g_rangeCategory));
    block->object_0 = nullptr;
    block->refsAndFlags_4 = 0;  // NOTE: the original keeps two stale low bits of the new block
    auto* handle = new (r8::Memory().Allocate(sizeof(TrackedHandleF2C458), r8::g_rangeCategory))
        TrackedHandleF2C458(block);
    handle->value_8 = value;
    return handle;
}

// NOTE: the same code serves the classes with vtables 0x00F2C018, 0x00F2C030 and 0x00F2C210.
// @func 0x00A6A608 RefTrackedHandle::~RefTrackedHandle
// @func 0x00A6A658 RefTrackedHandle::~RefTrackedHandle
// @func 0x00A6A534 RefTrackedHandle::~RefTrackedHandle  (deleting destructor)
// @func 0x00A6A4CC RefTrackedHandle::~RefTrackedHandle  (deleting destructor)
// @func 0x00A6FE44 RefTrackedHandle::~RefTrackedHandle  (deleting destructor)
// @func 0x00A6FEDC RefTrackedHandle::~RefTrackedHandle
RefTrackedHandle::~RefTrackedHandle() { ref_8.Release(); }

// ---- detaching holders ----------------------------------------------------------------------
// @func 0x0067AF68 DetachingHolder::~DetachingHolder
// NOTE: 0x0067B260 is a second copy with the reference drop inlined.
// @func 0x0067B260 DetachingHolder::~DetachingHolder
// @func 0x0067B144 DetachingHolder::~DetachingHolder  (deleting destructor; frees through
//                  the global operator delete in the original)
DetachingHolder::~DetachingHolder() {
    RefBlock* block = block_4;
    if (!block || !block->object_0) return;
    block->object_0 = nullptr;
    // Mark the block detached (kind 0x40) and drop the holder's reference if unowned.
    block->refsAndFlags_4 = (block->refsAndFlags_4 & ~0xF0u) | 0x40u;
    if (block->OwnershipBits() == 0) DropReference(block);
}

void DetachingHolder::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x00624734 CountedDetachingHolder::~CountedDetachingHolder
// NOTE: the original deleting destructor frees through the global operator delete.
// @func 0x006246D8 CountedDetachingHolder::~CountedDetachingHolder  (deleting destructor)
CountedDetachingHolder::~CountedDetachingHolder() { --owner_8->liveHolders_A8; }

// @func 0x006261EC CountedDetachingHolderF2C0E8::~CountedDetachingHolderF2C0E8
// @func 0x00626174 CountedDetachingHolderF2C0E8::~CountedDetachingHolderF2C0E8  (deleting destructor)
CountedDetachingHolderF2C0E8::~CountedDetachingHolderF2C0E8() = default;

// @func 0x00A6A59C DetachingHolderF2C0D8::~DetachingHolderF2C0D8
// @func 0x00A6A6A8 DetachingHolderF2C0D8::~DetachingHolderF2C0D8  (deleting destructor)
DetachingHolderF2C0D8::~DetachingHolderF2C0D8() = default;

// @func 0x0060ED88 DetachingListHolder::~DetachingListHolder
// NOTE: the original deleting destructor frees through the global operator delete.
// @func 0x0060ECB4 DetachingListHolder::~DetachingListHolder  (deleting destructor)
DetachingListHolder::~DetachingListHolder() {
    delete owned_60;  // virtual deleting destructor of the owned object
    owned_60 = nullptr;
    items_C.count = 0;
    if (items_C.data) {
        r8::Memory().Free(items_C.data);
        items_C.data = nullptr;
    }
    items_C.capacity = 0;
}

// @func 0x00A6AD60 DetachingListHolderF2C048::~DetachingListHolderF2C048
// @func 0x00A6AC74 DetachingListHolderF2C048::~DetachingListHolderF2C048  (deleting destructor)
DetachingListHolderF2C048::~DetachingListHolderF2C048() = default;

// @func 0x00A6ABA0 DetachingListHolderF2C078::~DetachingListHolderF2C078
// @func 0x00A6AE34 DetachingListHolderF2C078::~DetachingListHolderF2C078  (deleting destructor)
DetachingListHolderF2C078::~DetachingListHolderF2C078() = default;

// @func 0x00A76A40 DetachingHolderF2C3A0::~DetachingHolderF2C3A0
// @func 0x00A76A70 DetachingHolderF2C3A0::~DetachingHolderF2C3A0  (deleting destructor)
DetachingHolderF2C3A0::~DetachingHolderF2C3A0() = default;

}  // namespace navpower::refs

namespace navpower {

// @func 0x006A1DE4 MoverForwarder::CanEnterArea
bool MoverForwarder::CanEnterArea(const area::Area* area) { return mover_4C->CanEnterArea(area); }
// @func 0x006A1DBC MoverForwarder::OnAreaChanged
void MoverForwarder::OnAreaChanged(const small::Vec3& oldPos, const void* oldArea, const small::Vec3& newPos,
                                   const area::Area* newArea, const small::Vec3& edgeDir) {
    mover_4C->OnAreaChanged(oldPos, oldArea, newPos, newArea, edgeDir);
}
// @func 0x006A1D94 MoverForwarder::OnEdgeBlocked
void MoverForwarder::OnEdgeBlocked(const small::Vec3& outward) { mover_4C->OnEdgeBlocked(outward); }
// @func 0x006A1D6C MoverForwarder::OnCornerStop
void MoverForwarder::OnCornerStop(const small::Vec3& a, const small::Vec3& b) { mover_4C->OnCornerStop(a, b); }

}  // namespace navpower
