// hkpStaticCompoundShape: a static shape made of instances of other shapes, each placed
// by its own transform. A shape key holds the instance index in its top bits (above
// numBitsForChildShapeKey) and, for instances of container shapes, the child's key
// in the low bits.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk {

class AabbCastCollector;

class StaticCompoundShape : public Shape, public ShapeContainer {
public:
    struct Instance {
        QsTransform transform;                 // +0x00 (flags in the translation's w, +0x0C)
        std::uint32_t flags = 0;               // bit 0: the instance's filter info is used as is
        const Shape* shape = nullptr;          // +0x30
        std::uint32_t filterInfo = 0;          // +0x34
        std::uint32_t childFilterInfoMask = 0; // +0x38: bits of a child's filter info kept
        std::uintptr_t userData = 0;           // +0x3C
        std::uint64_t disabledSmallKeys = 0;   // bit k: child key k off (+0x0C/+0x2C)
    };
    static constexpr std::uint32_t kFlagUseInstanceFilterOnly = 1u;
    // Enable/disable state kept in the instance flags (setInstanceEnabled /
    // setShapeKeyEnabled): the whole instance off, some child keys up to
    // kMaxSmallDisabledKey off (Instance::disabledSmallKeys), some larger child keys
    // off (StaticCompoundShape::m_disabledLargeShapeKeys).
    static constexpr std::uint32_t kFlagInstanceDisabled = 0x10u;
    static constexpr std::uint32_t kFlagHasDisabledSmallKeys = 0x20u;
    static constexpr std::uint32_t kFlagHasDisabledLargeKeys = 0x40u;
    static constexpr ShapeKey kMaxSmallDisabledKey = 0x24;

    // hkpShapeKeyTable: the disabled large keys (whole compound keys), sorted.
    class ShapeKeySet {
    public:
        bool contains(ShapeKey key) const;
        void insert(ShapeKey key);
        void erase(ShapeKey key);

    private:
        std::vector<ShapeKey> m_keys;
    };

    ~StaticCompoundShape() override;
    // The deleting destructor.
    static void destroyAndFree(StaticCompoundShape* shape);

    const ShapeContainer* getContainer() const override { return this; }

    int getNumChildShapes() const override;
    ShapeKey getFirstKey() const override;
    ShapeKey getNextKey(ShapeKey key) const override;
    std::uint32_t getCollisionFilterInfo(ShapeKey key) const override;
    // The child, wrapped with the instance transform when the instance is moved.
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;

    // The box around every instance, placed by `localToWorld` and grown by `tolerance`.
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    // Ray against every instance (in the instance's frame); the closest hit's key is
    // the instance index combined with the child's key.
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    // Every hit of every instance, with its compound key and the normal in the world. Child keys that are
    // switched off or refused by the input's filter are left out.
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;
    // Keys of the leaves in the instances whose boxes meet `aabb`: a child tree is asked for the ones near
    // the box, every other container gives all its children.
    void queryAabb(const Aabb& aabb, std::vector<ShapeKey>& hits) const;
    // Writes at most `maxNumKeys` of them and returns how many were written.
    int queryAabb(const Aabb& aabb, ShapeKey* hits, int maxNumKeys) const;
    // Sweeps `from` so that its centre moves to `to` and reports every leaf key (an
    // instance, or a child of a container instance) whose bounding box it touches.
    void castAabb(const Aabb& from, const Vector4& to, AabbCastCollector& collector) const;
    // Largest dot(point, direction) over every instance.
    float getMaximumProjection(const Vector4& direction) const override;
    // The same for one placed (rotated, scaled, moved) child shape.
    static float getInstanceMaximumProjection(const Shape* shape, const QsTransform& transform,
                                              const Vector4& direction);

    // False when `key`'s instance, or the child key inside it, was switched off.
    bool isShapeKeyEnabled(int instanceIndex, ShapeKey childKey) const;

    std::int8_t m_numBitsForChildShapeKey = 0;   // +0x18
    ShapeKey m_childShapeKeyMask = 0;            // +0x1C
    std::vector<Instance> m_instances;           // +0x20
    ShapeKeySet m_disabledLargeShapeKeys;        // +0x38

private:
    // Calls `visit(key)` for the leaves queryAabb reports until it returns false.
    template <class Visit>
    void visitLeaves(const Aabb& aabb, Visit visit) const;
    bool castRayAgainstInstances(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const;
    void castAabbAgainstInstance(int index, const Vector4& center, const Vector4& halfExtents,
                                 const Vector4& path, AabbCastCollector& collector) const;
    int instanceOf(ShapeKey key) const { return int(key >> m_numBitsForChildShapeKey); }
    ShapeKey instanceKey(int index) const { return ShapeKey(index) << m_numBitsForChildShapeKey; }
    // First key of instance `index` and those after it, kInvalidShapeKey past the end.
    ShapeKey firstKeyFrom(int index) const;
};

} // namespace hk
