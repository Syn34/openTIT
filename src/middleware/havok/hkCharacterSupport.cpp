#include "middleware/havok/hkCharacterSupport.h"

namespace hk {

// Supported on a flat, static surface facing +Z (Havok's default up) until a query
// says otherwise.
// @func 0x00760360 hkpSurfaceInfo::hkpSurfaceInfo
SurfaceInfo::SurfaceInfo()
    : supportedState(Supported)
    , surfaceNormal{0.0f, 0.0f, 1.0f, 0.0f}
    , surfaceVelocity{0.0f, 0.0f, 0.0f, 0.0f}
    , surfaceDistanceExcess(0.0f)
    , surfaceIsDynamic(false)
{
}

// @func 0x007604C8 KeyedEntryTable::find
int KeyedEntryTable::find(uint16_t key) const
{
    int low = 0;
    int high = int(count) - 1;
    while (low <= high) {
        const int mid = (low + high) >> 1;
        const uint16_t entryKey = entries[mid].key();
        if (entryKey > key)
            high = mid - 1;
        else if (entryKey < key)
            low = mid + 1;
        else
            return mid;
    }
    return -1;
}

} // namespace hk
