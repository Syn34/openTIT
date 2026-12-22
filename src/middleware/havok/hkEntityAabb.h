// hkpEntityAabbUtil: the quantized boxes a collidable carries (hkBoundingVolumeData.h). They
// tell the collision detection which children of a shape collection can be touched during a step
// without asking the shape.
#pragma once
#include <cstdint>

#include "middleware/havok/hkBoundingVolumeData.h"

namespace hk {

struct BroadPhaseQuantization;
struct Collidable;
struct CollisionDispatcher;
struct MotionState;

// What these functions need to know about an entity.
struct EntityBounds {
    Collidable* collidable = nullptr;
    BoundingVolumeData* volume = nullptr;   // hkpCollidable +0x20
    const MotionState* motion = nullptr;    // hkpMotion +0x10
    std::uint8_t motionType = 0;            // hkpMotion::MotionType
};

namespace EntityAabbUtil {

// The boxes of the entities, now and over their last step, in the integer space of `frame`:
// each entity's own and, where there is room for them, those of its shape's children (sorted by
// their lower x).
void recalcAabbs(const BroadPhaseQuantization& frame, float collisionTolerance,
                 const EntityBounds* entities, int numEntities);
// Marks the entities' boxes as not worked out.
void invalidateAabbs(const EntityBounds* entities, int numEntities);

// Gives the entity's volume room for the boxes of its shape's children where the collision
// detection can use them, when the entity gets a shape (and is in a world, whose `dispatcher`
// this is) or its motion changes; a fixed entity's boxes are worked out for good. Also marks
// collidables whose shape the SPU programs (a compound one with `useCompoundSpuElf`) lack code
// for.
void setupBoundingVolume(const EntityBounds& entity, const CollisionDispatcher& dispatcher,
                         const BroadPhaseQuantization& frame, float collisionTolerance, bool useCompoundSpuElf);

} // namespace EntityAabbUtil

} // namespace hk
