// Intrusively counted NavPower handles (RCPtr): a small heap block that holds the
// referenced object and a reference count in units of 0x100 (the low byte holds flags).
#pragma once

#include <cstdint>

namespace navpower::refs {

// Object kept alive by a reference block; destroyed through its virtual destructor.
struct RefTarget {
    virtual ~RefTarget() = default;
};

struct RefBlock {
    RefTarget* object_0;
    uint32_t refsAndFlags_4;  // count << 8 | flags

    static constexpr uint32_t kCountUnit = 0x100;
    static constexpr uint32_t kCountMask = 0xFFFFFF00u;
    uint32_t OwnershipBits() const { return refsAndFlags_4 & 0x0C; }  // 4 = owns object_0
    uint32_t KindBits() const { return refsAndFlags_4 & 0xF0; }
};

// A handle slot holding one counted reference.
struct RefPtr {
    RefBlock* block;

    // Drops the reference (destroying the block when it was the last) and clears the slot.
    void Release();
    // Points the slot at `other`'s block, adding a reference; returns this slot.
    RefPtr* Assign(const RefPtr& other);
    // Initialises the slot with a reference to `object`'s block, creating (and linking) the
    // block when the object has none yet. A null object gives an empty slot.
    RefPtr* InitFromObject(struct ObjectWithBlock* object);
    // Re-points the slot at `object` (nothing happens when it already refers to it). No
    // system lock is taken.
    RefPtr* SetObject(struct ObjectWithBlock* object);
};

// Objects that keep their reference block at +4 (linked by async::TrackedState::Link).
struct ObjectWithBlock {
    uint32_t field_0;
    RefBlock* block_4;
};

// Drops one reference from a block, destroying it when none remain.
void DropReference(RefBlock* block);
// Same, but only for blocks that do not own their object (ownership bits clear).
void DropUnownedReference(RefBlock* block);

// NOTE: RefBlock is the same heap word pair that async::TrackedState models.

// Handle that tracks a block without owning its object (vtable 0x00F2C2F0).
class TrackedHandle {
public:
    explicit TrackedHandle(RefBlock* block);
    virtual ~TrackedHandle();
    static void operator delete(void* p);
    // Vtable slot 2: the deferred action, run by the asynchronous simulator's queue.
    virtual void Run() {}

    RefBlock* block_4;
};

// Concrete tracked handles; NOTE: named by vtable. F2C1F8 is the obstacle handle.
class TrackedHandleF2C1F8 : public TrackedHandle {
public:
    using TrackedHandle::TrackedHandle;
    ~TrackedHandleF2C1F8() override;
    // Vtable slot 2: destroys the obstacle when it is still alive; otherwise marks the block
    // (kind 4) so the destruction is not lost.
    void DestroyTarget();
    void Run() override { DestroyTarget(); }
};
class TrackedHandleF2C458 : public TrackedHandle {
public:
    using TrackedHandle::TrackedHandle;
    ~TrackedHandleF2C458() override;
    float value_8 = 0.0f;  // simulation time step
    // Vtable slot 2: runs the core system simulation for value_8 seconds.
    void Simulate();
    void Run() override { Simulate(); }
};
// Obstacle destruction through its reference block: a created obstacle (block kind 2) is
// destroyed, one whose creation is still queued (kind 1) is cancelled and marked kind 4.
void DestroyObstacleRef(RefBlock* block);
// Same through a handle; while an asynchronous step runs the destruction is deferred.
void DestroyObstacleHandle(const RefPtr& handle);
// Link destruction through its reference block (same states as DestroyObstacleRef).
void DestroyLinkRef(RefBlock* block);
// New handle on a fresh, empty reference block, carrying `value`.
TrackedHandleF2C458* NewValueHandle(float value);

// Tracked handle that also holds a counted reference (+0x08).
class RefTrackedHandle : public TrackedHandle {
public:
    using TrackedHandle::TrackedHandle;
    ~RefTrackedHandle() override;
    RefPtr ref_8{nullptr};
};

// Holder that detaches its block's object when it goes away (vtable 0x00F2C400).
class DetachingHolder {
public:
    virtual ~DetachingHolder();
    static void operator delete(void* p);

    RefBlock* block_4 = nullptr;
};
class DetachingHolderF2C0D8 : public DetachingHolder {
public:
    ~DetachingHolderF2C0D8() override;
};
class DetachingHolderF2C3A0 : public DetachingHolder {
public:
    ~DetachingHolderF2C3A0() override;
};
// Holder that also owns a heap array (+0xC) and an optional owned object (+0x60)
// (vtable 0x00F2C0A8).
class DetachingListHolder : public DetachingHolder {
public:
    ~DetachingListHolder() override;

    uint32_t pad_8;
    struct {
        void* data;
        int32_t count;
        int32_t capacity;
        uint32_t category;
    } items_C{};
    uint8_t pad_1C[0x60 - 0x1C];
    RefTarget* owned_60 = nullptr;
};
class DetachingListHolderF2C048 : public DetachingListHolder {
public:
    ~DetachingListHolderF2C048() override;
};
class DetachingListHolderF2C078 : public DetachingListHolder {
public:
    ~DetachingListHolderF2C078() override;
};
// Holder counted by its owner (vtable 0x00F2C110): the owner tracks how many are alive.
struct HolderCountingOwner {
    uint8_t pad_0[0xA8];
    int32_t liveHolders_A8;
};
class CountedDetachingHolder : public DetachingHolder {
public:
    ~CountedDetachingHolder() override;
    HolderCountingOwner* owner_8 = nullptr;
};
class CountedDetachingHolderF2C0E8 : public CountedDetachingHolder {
public:
    ~CountedDetachingHolderF2C0E8() override;
};

}  // namespace navpower::refs

namespace navpower::small { struct Vec3; }
namespace navpower::area { struct Area; }

namespace navpower {

struct Mover;

// Interface object (vtable 0x00F2C6C8) whose four methods forward to the mover it is bound
// to (+0x4C): the surface-slide notifications of SurfacePoint::SlideStep. In the port the
// surface point calls the mover directly; this class documents the original indirection.
class MoverForwarder {
public:
    virtual ~MoverForwarder() = default;
    bool CanEnterArea(const area::Area* area);
    void OnAreaChanged(const small::Vec3& oldPos, const void* oldArea, const small::Vec3& newPos,
                       const area::Area* newArea, const small::Vec3& edgeDir);
    void OnEdgeBlocked(const small::Vec3& outward);
    void OnCornerStop(const small::Vec3& a, const small::Vec3& b);

    Mover* mover_4C = nullptr;
};

}  // namespace navpower
