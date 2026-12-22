// Feature-pair contact cache; see hkFeaturePairCache.h.
#include "middleware/havok/hkFeaturePairCache.h"

namespace hk {

// @func 0x00A85830 contact feature-pair cache addPoint (manifold update helper)
int FeaturePairCache::addPoint(const Point& point)
{
    if (m_numPoints > kMaxPoints)
        return -1;
    for (int i = m_numPoints - 1; i >= 0; --i) {
        if (m_points[i].featureA == point.featureA && m_points[i].featureB == point.featureB)
            return -1;
    }
    if (m_numPoints >= kMaxPoints)
        return -1;
    const int index = m_numPoints++;
    m_points[index] = point;
    return index;
}

// @func 0x00A858F0 contact feature-pair cache removePoint (manifold update helper)
void FeaturePairCache::removePoint(int index)
{
    --m_numPoints;
    m_pointsValid = 0;
    m_points[index] = m_points[m_numPoints];
}

} // namespace hk
