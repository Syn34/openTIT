// hkpDefaultConvexListFilter (see hkConvexListFilter.h).
#include "middleware/havok/hkConvexListFilter.h"

#include "middleware/havok/hkShapeContainer.h"

namespace hk {

// @func 0x00884D14 hkpDefaultConvexListFilter::getConvexListCollisionType
DefaultConvexListFilter::ConvexListCollisionType
DefaultConvexListFilter::getConvexListCollisionType(const CdBody& convexListBody, const CdBody& otherBody,
                                                    const CollisionInput& input) const
{
    (void)convexListBody;
    const std::uint8_t otherType = static_cast<const Shape*>(otherBody.m_shape)->m_type;
    return input.m_dispatcher->hasAlternate(otherType, CollisionDispatcher::kAltBvTree) ? TreatAsList : TreatAsNormal;
}

} // namespace hk
