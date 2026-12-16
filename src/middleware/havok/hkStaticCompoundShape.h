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

class StaticCompoundShape : public Shape, public ShapeContainer {
public:
    struct Instance {
        QsTransform transform;                 // +0x00 (flags in the translation's w, +0x0C)
        std::uint32_t flags = 0;               // bit 0: the instance's filter info is used as is
        const Shape* shape = nullptr;          // +0x30
        std::uint32_t filterInfo = 0;          // +0x34
        std::uint32_t childFilterInfoMask = 0; // +0x38: bits of a child's filter info kept
        std::uintptr_t userData = 0;           // +0x3C
    };
    static constexpr std::uint32_t kFlagUseInstanceFilterOnly = 1u;

    const ShapeContainer* getContainer() const override { return this; }

    int getNumChildShapes() const override;
    ShapeKey getFirstKey() const override;
    ShapeKey getNextKey(ShapeKey key) const override;
    std::uint32_t getCollisionFilterInfo(ShapeKey key) const override;
    // NOTE: the console hands out the child wrapped with the instance transform; the
    // port returns the instance's (or its container's) child shape itself.
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;

    std::int8_t m_numBitsForChildShapeKey = 0;   // +0x18
    ShapeKey m_childShapeKeyMask = 0;            // +0x1C
    std::vector<Instance> m_instances;           // +0x20

private:
    int instanceOf(ShapeKey key) const { return int(key >> m_numBitsForChildShapeKey); }
    ShapeKey instanceKey(int index) const { return ShapeKey(index) << m_numBitsForChildShapeKey; }
    // First key of instance `index` and those after it, kInvalidShapeKey past the end.
    ShapeKey firstKeyFrom(int index) const;
};

} // namespace hk
