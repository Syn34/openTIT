// hkpListShape: a collection of arbitrary child shapes, each with its own collision
// filter word. The first 256 children can be disabled one by one (one bit each);
// the shape key of a child is its index.
#pragma once
#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkConvexShape.h"

namespace hk {

class ListShape : public ShapeCollection {
public:
    struct ChildInfo {
        const Shape* shape = nullptr;
        std::uint32_t collisionFilterInfo = 0;
    };
    static constexpr int kMaxDisableableChildren = 256;

    ListShape() = default;
    // A list of `numShapes` shapes, all of them enabled and with filter info 0.
    // NOTE: the port's shapes are not reference counted: the caller keeps the children alive.
    ListShape(const Shape* const* shapes, int numShapes);

    // Union of the children's boxes. As a side effect the first call caches the
    // children's box in the shape's own frame (m_aabbHalfExtents / m_aabbCenter).
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    // Closest hit over the enabled children the input's ray filter lets through; the
    // hit child's index goes into the output's key path.
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    // Every hit of every enabled, filtered child; each child is cast with a body that
    // carries its index as shape key.
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;

    // hkpShapeContainer
    int getNumChildShapes() const override { return m_childInfo.size(); }
    ShapeKey getFirstKey() const override;
    ShapeKey getNextKey(ShapeKey key) const override;
    std::uint32_t getCollisionFilterInfo(ShapeKey key) const override { return m_childInfo[int(key)].collisionFilterInfo; }
    const Shape* getChildShape(ShapeKey key, ShapeBuffer&) const override { return m_childInfo[int(key)].shape; }

    bool isChildEnabled(int index) const;

    Array<ChildInfo> m_childInfo;                           // +0x18
    mutable Vector4 m_aabbHalfExtents{0.0f, 0.0f, 0.0f, 0.0f};   // +0x30 (all <= 0: not yet cached)
    mutable Vector4 m_aabbCenter{0.0f, 0.0f, 0.0f, 0.0f};        // +0x40
    std::uint32_t m_enabledChildren[kMaxDisableableChildren / 32] = {
        ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u};                // +0x50
};

} // namespace hk
