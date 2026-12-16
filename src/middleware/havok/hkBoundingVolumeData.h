// hkpCollidable::BoundingVolumeData: a collidable's quantized broad-phase box, plus, for
// shape collections, one quantized box per child shape with the child's key (allocated
// from the heap allocator on demand).
#pragma once
#include <cstdint>

#include "middleware/havok/hkShapeContainer.h"

namespace hk {

// hkAabbUint32: a quantized box (32 bytes).
struct AabbUint32 {
    std::uint32_t min[3];
    std::uint8_t expansionMin[3];
    std::uint8_t expansionShift;
    std::uint32_t max[3];
    std::uint8_t expansionMax[3];
    std::uint8_t shapeKeyByte;
};

struct BoundingVolumeData {
    // An invalid volume (min above max) without child boxes.
    BoundingVolumeData();

    bool hasAllocations() const { return childShapeAabbs != nullptr; }
    // Room for `numChildShapes` child boxes and keys (none for 0); both counts set to it.
    void allocate(int numChildShapes);
    // Frees the child boxes and keys and clears the counts.
    void deallocate();

    std::uint32_t min[3];
    std::uint8_t expansionMin[3];
    std::uint8_t expansionShift;
    std::uint32_t max[3];
    std::uint8_t expansionMax[3];
    std::uint8_t padding;
    std::uint16_t numChildShapeAabbs = 0;       // +0x20
    std::uint16_t capacityChildShapeAabbs = 0;  // +0x22
    AabbUint32* childShapeAabbs = nullptr;      // +0x24
    ShapeKey* childShapeKeys = nullptr;         // +0x28

private:
    // The key array is allocated in groups of four keys.
    static int keyBytes(int count) { return ((count + 3) & ~3) * int(sizeof(ShapeKey)); }
};

} // namespace hk
