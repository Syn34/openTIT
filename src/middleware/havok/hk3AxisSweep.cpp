// hkp3AxisSweep queries; see hk3AxisSweep.h.
#include "middleware/havok/hk3AxisSweep.h"

namespace hk {

// @func 0x00868268 hkp3AxisSweep::areAabbsOverlapping
bool ThreeAxisSweep::areAabbsOverlapping(const Handle& a, const Handle& b) const
{
    const Node& na = m_nodes[int(a.id)];
    const Node& nb = m_nodes[int(b.id)];
    return na.minX <= nb.maxX && nb.minX <= na.maxX &&
           na.minY <= nb.maxY && nb.minY <= na.maxY &&
           na.minZ <= nb.maxZ && nb.minZ <= na.maxZ;
}

// @func 0x00868228 hkp3AxisSweep::getAabbCacheSize
int ThreeAxisSweep::getAabbCacheSize() const
{
    return (m_nodes.size() - m_numMarkers) * kCacheBytesPerNode + kCacheHeaderSize;
}

} // namespace hk
