// hkpHeightFieldShape: shapes that are an infinite or gridded surface; everything collides
// with them as a set of spheres.
#pragma once
#include "middleware/havok/hkCollidable.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk {

class HeightFieldShape : public Shape {
public:
    struct CollideSpheresInput {
        const Vector4* spheres = nullptr;   // w = radius
        int numSpheres = 0;
        float tolerance = 0.0f;             // +0x08 distances beyond it need not be exact
    };
    // Per sphere: the surface normal and, in w, the distance of the sphere's surface.
    virtual void collideSpheres(const CollideSpheresInput& input, Vector4* outputArray) const = 0;
    // A sphere swept from input.m_from to input.m_to that goes through the surface from
    // above, by at least m_maxExtraPenetration over its whole way, is reported to the
    // collector (normal in the shape's frame).
    virtual void castSphere(const SphereCastInput& input, const CdBody& cdBody, RayHitCollector& collector) const = 0;
};

} // namespace hk
