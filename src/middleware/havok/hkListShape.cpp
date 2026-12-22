// hkpListShape's box and ray queries; see hkListShape.h.
#include "middleware/havok/hkListShape.h"

#include <algorithm>

#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkPairCollisionFilter.h"

namespace hk {

namespace {

Aabb emptyAabb()
{
    constexpr float kBig = 1.70141e38f;
    return Aabb{{kBig, kBig, kBig, kBig}, {-kBig, -kBig, -kBig, -kBig}};
}

void includeAabb(Aabb& total, const Aabb& box)
{
    total.min = {std::min(total.min.x, box.min.x), std::min(total.min.y, box.min.y),
                 std::min(total.min.z, box.min.z), std::min(total.min.w, box.min.w)};
    total.max = {std::max(total.max.x, box.max.x), std::max(total.max.y, box.max.y),
                 std::max(total.max.z, box.max.z), std::max(total.max.w, box.max.w)};
}

Transform identityTransform()
{
    Transform t;
    t.rotation.col[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    t.rotation.col[1] = {0.0f, 1.0f, 0.0f, 0.0f};
    t.rotation.col[2] = {0.0f, 0.0f, 1.0f, 0.0f};
    t.translation = {0.0f, 0.0f, 0.0f, 0.0f};
    return t;
}

} // namespace

// @func 0x008947A0 hkpListShape::hkpListShape
ListShape::ListShape(const Shape* const* shapes, int numShapes)
    : ShapeCollection(8, CollectionType::List)   // hkcdShapeType LIST
{
    Aabb total = emptyAabb();
    for (int i = 0; i < numShapes; ++i) {
        ChildInfo child;
        child.shape = shapes[i];
        if (child.shape) {
            Aabb box;
            child.shape->getAabb(identityTransform(), 0.0f, box);
            includeAabb(total, box);
        }
        m_childInfo.pushBack(child);
    }
    m_aabbHalfExtents = (total.max - total.min) * 0.5f;
    m_aabbCenter = (total.max + total.min) * 0.5f;
}

bool ListShape::isChildEnabled(int index) const
{
    if (index >= kMaxDisableableChildren)
        return true;
    return (m_enabledChildren[index >> 5] >> (index & 31)) & 1u;
}

ShapeKey ListShape::getFirstKey() const
{
    return getNextKey(ShapeKey(-1));
}

ShapeKey ListShape::getNextKey(ShapeKey key) const
{
    for (int i = int(key) + 1; i < m_childInfo.size(); ++i)
        if (isChildEnabled(i))
            return ShapeKey(i);
    return kInvalidShapeKey;
}

// @func 0x008944C0 hkpListShape::getAabb
void ListShape::getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
{
    const bool cached = m_aabbHalfExtents.x > 0.0f || m_aabbHalfExtents.y > 0.0f || m_aabbHalfExtents.z > 0.0f ||
                        m_aabbHalfExtents.w > 0.0f;
    if (!cached && m_childInfo.size() > 0) {
        Aabb local;
        const Transform identity = identityTransform();
        m_childInfo[0].shape->getAabb(identity, 0.0f, local);
        for (int i = 1; i < m_childInfo.size(); ++i) {
            Aabb child;
            m_childInfo[i].shape->getAabb(identity, 0.0f, child);
            includeAabb(local, child);
        }
        m_aabbCenter = (local.max + local.min) * 0.5f;
        m_aabbHalfExtents = (local.max - local.min) * 0.5f;
    }

    out = emptyAabb();
    for (int i = 0; i < m_childInfo.size(); ++i) {
        Aabb child;
        m_childInfo[i].shape->getAabb(localToWorld, tolerance, child);
        includeAabb(out, child);
    }
}

// @func 0x00893E80 hkpListShape::castRay
bool ListShape::castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
{
    ShapeKey hitKey = kInvalidShapeKey;
    output.changeLevel(+1);
    for (int i = 0; i < m_childInfo.size(); ++i) {
        if (!isChildEnabled(i))
            continue;
        if (input.m_rayShapeCollectionFilter &&
            !input.m_rayShapeCollectionFilter->isCollisionEnabled(input, *this, ShapeKey(i)))
            continue;
        if (m_childInfo[i].shape->castRay(input, output))
            hitKey = ShapeKey(i);
    }
    output.changeLevel(-1);
    if (hitKey != kInvalidShapeKey)
        output.setKey(hitKey);
    return hitKey != kInvalidShapeKey;
}

// @func 0x00893B08 hkpListShape::castRayWithCollector
void ListShape::castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                     RayHitCollector& collector) const
{
    for (int i = 0; i < m_childInfo.size(); ++i) {
        if (!isChildEnabled(i))
            continue;
        if (input.m_rayShapeCollectionFilter &&
            !input.m_rayShapeCollectionFilter->isCollisionEnabled(input, *this, ShapeKey(i)))
            continue;
        const Shape* child = m_childInfo[i].shape;
        const CdBody childBody{child, ShapeKey(i), cdBody.m_motion, &cdBody};
        child->castRayWithCollector(input, childBody, collector);
    }
}

} // namespace hk
