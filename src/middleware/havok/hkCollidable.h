// The collision-detection body records the collision filters are handed: hkpCdBody (a
// shape in a hierarchy of shapes), hkpCollidable (the root body of a world object, which
// carries the collision filter word) and the ray cast inputs.
#pragma once
#include <cstdint>

namespace hk {

struct CdBody {
    const void* m_shape;
    std::uint32_t m_shapeKey;
    const void* m_motion;
    const CdBody* m_parent;   // null at the root collidable

    const CdBody& root() const
    {
        const CdBody* body = this;
        while (body->m_parent)
            body = body->m_parent;
        return *body;
    }
};

struct Collidable : CdBody {
    // hkpCollidable::ForceCollideOntoPpuReasons: why the body's collisions must not go to an
    // SPU (any bit set).
    enum : std::uint8_t {
        kForcePpuUserRequest = 1,
        kForcePpuShapeRequest = 2,       // the shape cannot go there
        kForcePpuModifierRequest = 4,
        kForcePpuShapeUnchecked = 8,     // not looked at yet (updateShapeSizeForSpu)
    };
    std::uint8_t m_ownerOffset;
    std::uint8_t m_forceCollideOntoPpu;
    std::uint16_t m_shapeSizeOnSpu;
    // hkpTypedBroadPhaseHandle
    std::uint32_t m_broadPhaseId;
    std::uint8_t m_broadPhaseType;
    std::uint8_t m_broadPhaseOwnerOffset;
    std::uint8_t m_objectQualityType;
    std::uint8_t m_pad1B;
    std::uint32_t m_collisionFilterInfo;   // +0x1C
    // +0x4C (the bounding-volume data in between is not modelled): how deep the body may
    // sink into others before the predictive agents step in.
    float m_allowedPenetrationDepth;
};

// hkpCollidable::getOwner for entities: the collidable is embedded in its hkpEntity at the
// signed byte offset it stores; the broad-phase type says whether the owner is an entity.
// The game inlines this as its own hkpGetRigidBody copy.
// @func 0x0074C7CC hkpGetRigidBody
inline const void* ownerEntity(const Collidable& collidable)
{
    constexpr std::uint8_t kBroadPhaseEntity = 1;
    if (collidable.m_broadPhaseType != kBroadPhaseEntity)
        return nullptr;
    return reinterpret_cast<const std::uint8_t*>(&collidable) + std::int8_t(collidable.m_ownerOffset);
}

// The root collidable of any body in a hierarchy.
inline const Collidable& rootCollidable(const CdBody& body)
{
    return static_cast<const Collidable&>(body.root());
}

struct RayVector {
    alignas(16) float v[4];
};

// hkpShapeRayCastInput
class CollisionFilter;

struct ShapeRayCastInput {
    RayVector m_from;
    RayVector m_to;
    std::uint32_t m_filterInfo;   // +0x20
    std::uintptr_t m_userData = 0;   // +0x24
    // Asked per child by collections (hkpRayShapeCollectionFilter); null = all children.
    const CollisionFilter* m_rayShapeCollectionFilter = nullptr;   // +0x28
};

// hkpHeightFieldShape::hkpSphereCastInput: a ray swept with a sphere.
struct SphereCastInput : ShapeRayCastInput {
    float m_radius = 0.0f;                // +0x2C
    float m_maxExtraPenetration = 0.0f;   // +0x30 shallower crossings are ignored
};

// hkpWorldRayCastInput
struct WorldRayCastInput {
    RayVector m_from;
    RayVector m_to;
    bool m_enableShapeCollectionFilter;   // +0x20
    std::uint32_t m_filterInfo;           // +0x24
    std::uintptr_t m_userData;            // +0x28

    // The inline constructor (an out-of-line copy sits in the game's code):
    // no collection filter, filter word 0, no user data; the ray is left unset.
    // @func 0x0074C6C4 hkpWorldRayCastInput::hkpWorldRayCastInput
    WorldRayCastInput() : m_enableShapeCollectionFilter(false), m_filterInfo(0), m_userData(0) {}
};

} // namespace hk
