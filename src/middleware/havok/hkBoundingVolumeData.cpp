// hkpCollidable::BoundingVolumeData; see hkBoundingVolumeData.h.
#include "middleware/havok/hkBoundingVolumeData.h"

#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkMemory.h"

namespace hk {

// @func 0x0085F388 hkpCollidable::BoundingVolumeData::BoundingVolumeData
BoundingVolumeData::BoundingVolumeData() : AabbUint32{}
{
    min[0] = 1;
    max[0] = 0;
}

// @func 0x0085F138 hkpCollidable::BoundingVolumeData::allocate
void BoundingVolumeData::allocate(int numChildShapes)
{
    numChildShapeAabbs = std::uint16_t(numChildShapes);
    capacityChildShapeAabbs = std::uint16_t(numChildShapes);
    if (numChildShapes == 0)
        return;
    MemoryAllocator& heap = MemoryRouter::getInstance().heap();
    childShapeAabbs = static_cast<AabbUint32*>(heap.blockAlloc(numChildShapes * int(sizeof(AabbUint32))));
    childShapeKeys = static_cast<ShapeKey*>(heap.blockAlloc(keyBytes(numChildShapes)));
}

// @func 0x0085F078 hkpCollidable::BoundingVolumeData::deallocate
void BoundingVolumeData::deallocate()
{
    MemoryAllocator& heap = MemoryRouter::getInstance().heap();
    heap.blockFree(childShapeAabbs, capacityChildShapeAabbs * int(sizeof(AabbUint32)));
    heap.blockFree(childShapeKeys, keyBytes(capacityChildShapeAabbs));
    capacityChildShapeAabbs = 0;
    numChildShapeAabbs = 0;
    childShapeAabbs = nullptr;
    childShapeKeys = nullptr;
}

// @func 0x0085F1F0 hkpCollidable::setShapeSizeForSpu
void updateShapeSizeForSpu(Collidable& collidable, const CalcSizeForSpuInput& owner)
{
    constexpr int kSpuShapeBuffer = 0x100;
    const auto* shape = static_cast<const Shape*>(collidable.m_shape);
    if (!shape)
        return;
    collidable.m_forceCollideOntoPpu &= std::uint8_t(~Collidable::kForcePpuShapeUnchecked);
    const int size = shape->calcSizeForSpu(owner, kSpuShapeBuffer);
    // The meshes: their vertices stay in main memory. (hkcdShapeType values.)
    constexpr std::uint8_t kExtendedMesh = 0x0D, kCompressedMesh = 0x0F, kTriangleCollection = 0x1B;
    const bool ppuKind = shape->m_type == kExtendedMesh || shape->m_type == kCompressedMesh ||
                         shape->m_type == kTriangleCollection;
    if (ppuKind || size < 0 || size > kSpuShapeBuffer) {
        collidable.m_forceCollideOntoPpu |= Collidable::kForcePpuShapeRequest;
        return;
    }
    collidable.m_shapeSizeOnSpu = std::uint16_t((size + 15) & ~15);
    collidable.m_forceCollideOntoPpu &= std::uint8_t(~Collidable::kForcePpuShapeRequest);
}

} // namespace hk
