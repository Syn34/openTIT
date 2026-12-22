// hkpEntityAabbUtil; see hkEntityAabb.h.
#include "middleware/havok/hkEntityAabb.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>

#include "middleware/havok/hkAlgorithm.h"
#include "middleware/havok/hkBroadPhaseBase.h"
#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkCollisionInput.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkMotion.h"
#include "middleware/havok/hkShapeContainer.h"
#include "middleware/havok/hkSweptTransformUtil.h"

namespace hk::EntityAabbUtil {

namespace {

// hkcdShapeType values that matter here.
constexpr std::uint8_t kExtendedMesh = 0x0D;
constexpr std::uint8_t kCompressedMesh = 0x0F;
constexpr std::uint8_t kStaticCompound = 0x10;
constexpr std::uint8_t kBvCompressedMesh = 0x11;

Vector4 minOf(const Vector4& a, const Vector4& b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z), 0.0f}; }
Vector4 maxOf(const Vector4& a, const Vector4& b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z), 0.0f}; }
Vector4 splat(float x) { return {x, x, x, 0.0f}; }

void include(Aabb& box, const Aabb& other)
{
    box.min = minOf(box.min, other.min);
    box.max = maxOf(box.max, other.max);
}

Aabb emptyBox() { return {splat(FLT_MAX), splat(-FLT_MAX)}; }

// `current` in integers, with expansions that take it to `swept` (which contains it) as closely
// as one shift for all of them allows.
AabbUint32 quantizeSwept(const Aabb& current, const Aabb& swept, const BroadPhaseQuantization& frame)
{
    AabbUint32 out, whole;
    setBoundingVolumeFromAabb(&current.min.x, &current.max.x, frame, out);
    setBoundingVolumeFromAabb(&swept.min.x, &swept.max.x, frame, whole);
    std::uint32_t used = 0;
    for (int axis = 0; axis < 3; ++axis)
        used |= (out.min[axis] - whole.min[axis]) | (whole.max[axis] - out.max[axis]);
    int shift = 0;
    while ((used >> shift) > 0xFF)
        ++shift;
    for (int axis = 0; axis < 3; ++axis) {
        out.expansionMin[axis] = std::uint8_t((out.min[axis] - whole.min[axis]) >> shift);
        out.expansionMax[axis] = std::uint8_t((whole.max[axis] - out.max[axis]) >> shift);
    }
    out.expansionShift = std::uint8_t(shift);
    return out;
}

// The box of a shape without children over the step: grown for the turn of its farthest point,
// but not beyond the sphere around the centre of mass, and moved back to where the step began.
Aabb sweptBox(const Aabb& current, const MotionState& motion, float tolerance)
{
    const float turned = motion.deltaAngle.w * motion.objectRadius;
    const Vector4 from = motion.sweptTransform.centerOfMass0;
    const Vector4 to = motion.sweptTransform.centerOfMass1;
    const float reach = motion.objectRadius + tolerance;
    Aabb box;
    box.min = minOf(maxOf(current.min - splat(turned), to - splat(reach)), current.min) + minOf(from - to, splat(0.0f));
    box.max = maxOf(minOf(current.max + splat(turned), to + splat(reach)), current.max) + maxOf(from - to, splat(0.0f));
    return box;
}

// The box of a child shape over the step, from its box at the end: the path of its centre, with
// room for its corners to turn about it.
Aabb sweptChildBox(const Aabb& current, const SweptTransformSamples& samples)
{
    const Vector4 center = (current.min + current.max) * 0.5f;
    const Vector4 halfExtents = (current.max - current.min) * 0.5f;
    const Vector4 inBody = transformedPos(samples.inverseTransform, center);
    const Vector4 atStart = transformedPos(samples.startTransform, inBody);
    Aabb path{minOf(center, atStart), maxOf(center, atStart)};
    const Vector4 pivot = samples.motionState->sweptTransform.centerOfMassLocal;
    for (int i = 0; i < samples.numSamples; ++i) {
        const auto& sample = samples.samples[i];
        const Vector4 onArc = transformedPos(sample.transform, pivot + (inBody - pivot) * sample.radiusScale);
        path.min = minOf(path.min, onArc);
        path.max = maxOf(path.max, onArc);
    }
    // NOTE: the second bound of the angle is the console's; it depends on the size of the child.
    constexpr float kMostGrowth = 0.7320508f;   // sqrt(3) - 1
    const float radius = std::sqrt(halfExtents.lengthSquared3());
    const float growth = radius * std::min(samples.motionState->deltaAngle.w, kMostGrowth * radius);
    const Vector4 extents = minOf(splat(radius), halfExtents + splat(growth));
    return {minOf(current.min, path.min - extents), maxOf(current.max, path.max + extents)};
}

void recalcChildren(const BroadPhaseQuantization& frame, float tolerance, const EntityBounds& entity, const Shape& shape)
{
    const ShapeContainer& container = *shape.getContainer();
    BoundingVolumeData& volume = *entity.volume;
    SweptTransformSamples samples;
    samples.compute(*entity.motion);

    struct Child {
        AabbUint32 box;
        ShapeKey key;
    };
    std::vector<Child> children;
    Aabb current = emptyBox();
    Aabb swept = emptyBox();
    ShapeBuffer buffer;
    for (ShapeKey key = container.getFirstKey(); key != kInvalidShapeKey; key = container.getNextKey(key)) {
        Aabb now;
        container.getChildShape(key, buffer)->getAabb(entity.motion->transform, tolerance, now);
        const Aabb whole = sweptChildBox(now, samples);
        include(current, now);
        include(swept, whole);
        AabbUint32 box = quantizeSwept(now, whole, frame);
        box.shapeKeyByte = std::uint8_t(key);
        children.push_back({box, key});
    }

    if (children.empty()) {   // a point
        const Vector4 com = entity.motion->sweptTransform.centerOfMass1;
        current = swept = {com, com};
    }
    static_cast<AabbUint32&>(volume) = quantizeSwept(current, swept, frame);

    // Boxes there is no room for (the shape got more children since) are left out.
    std::vector<SortKeyIndex> order(children.size());
    for (std::size_t i = 0; i < children.size(); ++i)
        order[i] = {children[i].box.min[0], std::uint32_t(i)};
    quickSort(order.data(), 0, int(order.size()) - 1);
    volume.numChildShapeAabbs = std::uint16_t(std::min<std::size_t>(children.size(), volume.capacityChildShapeAabbs));
    for (int i = 0; i < volume.numChildShapeAabbs; ++i) {
        const Child& child = children[order[std::size_t(i)].index];
        volume.childShapeAabbs[i] = child.box;
        volume.childShapeKeys[i] = child.key;
    }
}

} // namespace

// @func 0x00920490 hkpEntityAabbUtil::entityBatchRecalcAabb
void recalcAabbs(const BroadPhaseQuantization& frame, float collisionTolerance,
                 const EntityBounds* entities, int numEntities)
{
    const float tolerance = 0.5f * collisionTolerance;
    for (int i = 0; i < numEntities; ++i) {
        const EntityBounds& entity = entities[i];
        const auto& shape = *static_cast<const Shape*>(entity.collidable->m_shape);
        if (shape.m_type != kStaticCompound && entity.volume->hasAllocations()) {
            recalcChildren(frame, tolerance, entity, shape);
            continue;
        }
        Aabb current;
        shape.getAabb(entity.motion->transform, tolerance, current);
        static_cast<AabbUint32&>(*entity.volume) =
            quantizeSwept(current, sweptBox(current, *entity.motion, tolerance), frame);
    }
}

// @func 0x0091AF50 hkpEntity::updateBoundingVolumeData
void setupBoundingVolume(const EntityBounds& entity, const CollisionDispatcher& dispatcher,
                         const BroadPhaseQuantization& frame, float collisionTolerance, bool useCompoundSpuElf)
{
    BoundingVolumeData& volume = *entity.volume;
    Collidable& collidable = *entity.collidable;
    if (volume.hasAllocations())
        volume.deallocate();
    const auto* shape = static_cast<const Shape*>(collidable.m_shape);
    if (!shape)
        return;

    // These two have bounding volumes of their own.
    const bool isStaticTree = shape->m_type == kStaticCompound || shape->m_type == kBvCompressedMesh;
    const bool isCollection = dispatcher.hasAlternate(shape->m_type, CollisionDispatcher::kAltCollection);
    const bool isBvTree = dispatcher.hasAlternate(shape->m_type, CollisionDispatcher::kAltBvTree);
    const bool isFixed = entity.motionType == Motion::MotionFixed;
    const bool isMovedByForces = !isFixed && entity.motionType != Motion::MotionKeyframed;
    if (!isStaticTree && (isCollection || (isBvTree && isMovedByForces))) {
        constexpr int kMostChildrenOnSpu = 0xFB;
        const int numChildren = shape->getContainer()->getNumChildShapes();
        if (numChildren > kMostChildrenOnSpu)
            collidable.m_forceCollideOntoPpu |= Collidable::kForcePpuShapeRequest;
        volume.allocate(numChildren);
        invalidateAabbs(&entity, 1);
        if (isFixed)
            recalcAabbs(frame, collisionTolerance, &entity, 1);
    }

    const bool noSpuCode = useCompoundSpuElf ? shape->m_type == kExtendedMesh || shape->m_type == kCompressedMesh
                                             : isStaticTree;
    if (noSpuCode)
        collidable.m_forceCollideOntoPpu |= Collidable::kForcePpuShapeRequest;
}

// @func 0x0091FC48 hkpEntityAabbUtil::entityBatchInvalidateAabb
void invalidateAabbs(const EntityBounds* entities, int numEntities)
{
    for (int i = 0; i < numEntities; ++i) {
        const EntityBounds& entity = entities[i];
        entity.volume->min[0] = 1;
        entity.volume->max[0] = 0;
    }
}

} // namespace hk::EntityAabbUtil
