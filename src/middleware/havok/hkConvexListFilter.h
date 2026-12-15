// hkpDefaultConvexListFilter: decides how a convex list shape collides with another
// body: as one convex hull, or child by child.
#pragma once
#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkCollisionInput.h"

namespace hk {

class DefaultConvexListFilter {
public:
    // hkpConvexListFilter::ConvexListCollisionType
    enum ConvexListCollisionType { TreatAsNormal = 0, TreatAsList = 1, TreatAsConvex = 2 };

    virtual ~DefaultConvexListFilter() = default;
    // Against shapes whose children are reached through a bounding-volume tree (meshes,
    // height fields) the list is taken child by child; otherwise as a normal shape.
    virtual ConvexListCollisionType getConvexListCollisionType(const CdBody& convexListBody,
                                                               const CdBody& otherBody,
                                                               const CollisionInput& input) const;
};

} // namespace hk
