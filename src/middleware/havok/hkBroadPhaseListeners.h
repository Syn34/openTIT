// The broad-phase listeners that route new and vanished AABB overlaps to phantoms:
// hkpPhantomBroadPhaseListener (overlaps involving phantoms) and
// hkpBroadPhaseBorderListener (overlaps with the world border's phantoms).
#pragma once

#include "middleware/havok/hkCollidable.h"

namespace hk {

// hkpBroadPhaseHandle::Type
enum class BroadPhaseType : std::uint8_t { Invalid = 0, Entity = 1, Phantom = 2, Border = 3 };

// hkpTypedBroadPhaseHandle, as embedded in an hkpCollidable (at +0x10).
struct TypedBroadPhaseHandle {
    std::uint32_t id;
    std::uint8_t type;
    std::int8_t ownerOffset;   // from the handle back to its collidable

    BroadPhaseType kind() const { return static_cast<BroadPhaseType>(type); }
    Collidable* collidable() const
    {
        return reinterpret_cast<Collidable*>(const_cast<std::uint8_t*>(
            reinterpret_cast<const std::uint8_t*>(this) + ownerOffset));
    }
};

// hkpBroadPhaseHandlePair
struct BroadPhaseHandlePair {
    TypedBroadPhaseHandle* a;
    TypedBroadPhaseHandle* b;
};

// hkpMultiThreadedSimulation's pair ordering: pairs sorted by the uids of the objects
// owning their two handles (first, then second), so pairs found by parallel jobs are
// processed in a deterministic order.
bool broadPhasePairOwnerUidLess(const BroadPhaseHandlePair& lhs, const BroadPhaseHandlePair& rhs);

// The part of hkpPhantom the listeners talk to.
class OverlapTracker {
public:
    virtual ~OverlapTracker() = default;
    virtual void addOverlappingCollidable(Collidable* collidable) = 0;
    virtual void removeOverlappingCollidable(Collidable* collidable) = 0;
};

// The object a collidable is embedded in (hkpCollidable::getOwner).
inline OverlapTracker* overlapOwner(const TypedBroadPhaseHandle& handle)
{
    Collidable* collidable = handle.collidable();
    return reinterpret_cast<OverlapTracker*>(reinterpret_cast<std::uint8_t*>(collidable)
                                             + std::int8_t(collidable->m_ownerOffset));
}

class BroadPhaseListener {
public:
    virtual ~BroadPhaseListener() = default;
    virtual void addCollisionPair(const BroadPhaseHandlePair& pair) = 0;
    virtual void removeCollisionPair(const BroadPhaseHandlePair& pair) = 0;
};

class PhantomBroadPhaseListener : public BroadPhaseListener {
public:
    void addCollisionPair(const BroadPhaseHandlePair& pair) override;
    void removeCollisionPair(const BroadPhaseHandlePair& pair) override;
};

class BroadPhaseBorderListener : public BroadPhaseListener {
public:
    void addCollisionPair(const BroadPhaseHandlePair& pair) override;
    void removeCollisionPair(const BroadPhaseHandlePair& pair) override;
};

// hkpMultiThreadedSimulation's own listeners (the same routing, set up per simulation).
class MtPhantomBroadPhaseListener : public PhantomBroadPhaseListener {
public:
    ~MtPhantomBroadPhaseListener() override;
    static void destroyAndFree(MtPhantomBroadPhaseListener* listener);
};

class MtBroadPhaseBorderListener : public BroadPhaseBorderListener {
public:
    ~MtBroadPhaseBorderListener() override;
    static void destroyAndFree(MtBroadPhaseBorderListener* listener);
};

// Entity-entity overlaps create and destroy collision agents in the world. NOTE: the port's
// world (sly::physics) manages body pairs itself, so the pair callbacks are not routed here.
class MtEntityEntityBroadPhaseListener : public BroadPhaseListener {
public:
    ~MtEntityEntityBroadPhaseListener() override;
    static void destroyAndFree(MtEntityEntityBroadPhaseListener* listener);
    void addCollisionPair(const BroadPhaseHandlePair&) override {}
    void removeCollisionPair(const BroadPhaseHandlePair&) override {}
};

} // namespace hk
