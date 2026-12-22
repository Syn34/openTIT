// Intrusively counted NavPower handles (RCPtr): a small heap block that holds the
// referenced object and a reference count in units of 0x100 (the low byte holds flags).
#pragma once

#include <cstdint>

namespace navpower::refs {

// Object kept alive by a reference block; destroyed through its virtual destructor.
struct RefTarget {
    virtual ~RefTarget() = default;
};
struct RefBlock;
// Objects that keep a pointer to their (shared) reference block at +4.
struct ObjectWithBlock : RefTarget {
    RefBlock* block_4 = nullptr;  // created on demand by RefPtr::InitFromObject
};

// The word's low byte: bits 2..3 ownership / hold flags, bits 4..7 the lifecycle state.
struct RefBlock {
    ObjectWithBlock* object_0 = nullptr;
    uint32_t refsAndFlags_4 = 0;  // count << 8 | flags

    static constexpr uint32_t kCountUnit = 0x100;
    static constexpr uint32_t kCountMask = 0xFFFFFF00u;
    enum : uint32_t { kStateMask = 0xF0, kHoldMask = 0x0C };
    enum : uint32_t { kIdle = 0x00, kPending = 0x10, kLinked = 0x20, kLinkedPending = 0x30, kDetached = 0x40 };
    uint32_t OwnershipBits() const { return refsAndFlags_4 & kHoldMask; }  // 4 = owns object_0
    uint32_t KindBits() const { return refsAndFlags_4 & kStateMask; }

    void Touch();                       // marks the block pending
    void Link(ObjectWithBlock* object);  // pairs the (unlinked) block with `object`

private:
    void SetState(uint32_t state);
};

// A handle slot holding one counted reference.
struct RefPtr {
    RefBlock* block;

    // Drops the reference (destroying the block when it was the last) and clears the slot.
    void Release();
    // Fills an empty slot with another reference to `other`'s block.
    void InitFrom(const RefPtr& other);
    // Whether there is an object that has not been destroyed.
    bool IsLive() const;
    // Points the slot at `other`'s block, adding a reference; returns this slot.
    RefPtr* Assign(const RefPtr& other);
    // Initialises the slot with a reference to `object`'s block, creating (and linking) the
    // block when the object has none yet. A null object gives an empty slot.
    RefPtr* InitFromObject(ObjectWithBlock* object);
    // Re-points the slot at `object` (nothing happens when it already refers to it). No
    // system lock is taken.
    RefPtr* SetObject(ObjectWithBlock* object);
};

// Drops one reference from a block, destroying it when none remain.
void DropReference(RefBlock* block);
// Same, but only for blocks that do not own their object (ownership bits clear).
void DropUnownedReference(RefBlock* block);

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

// Base of the objects client handles can refer to (vtable 0x00F2C400): when the object goes
// away its block forgets it, so every handle sees it gone.
class DetachingHolder : public ObjectWithBlock {
public:
    ~DetachingHolder() override;
    static void operator delete(void* p);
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
