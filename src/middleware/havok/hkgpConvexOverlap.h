// hkgpMesh's convex overlap test (IConvexOverlapImpl): the distance between two convex
// point sets given only by their support mappings, and the shape interface that places
// a second shape in the first one's frame.
#pragma once
#include "middleware/havok/hkInterfaceDtors.h"
#include "middleware/havok/hkMath.h"

namespace hk {

// A convex set known by its support mapping (hkgpMesh::IConvexOverlap::IConvexShape).
class ConvexOverlapShape {
public:
    virtual ~ConvexOverlapShape() = default;
    // The point of the set furthest along `direction`.
    virtual void getSupportingVertex(const Vector4& direction, Vector4& vertexOut) const = 0;
};

// IConvexOverlapImpl::ShapeInterface: the support point pair of A and of B placed in A's
// frame by `bToA`, for one search direction (A along it, B against it).
class ConvexOverlapPairSupport : public ConvexOverlapShapeInterface {
public:
    void getSupportingVertices(const ConvexOverlapShape& shapeA, const Vector4& direction,
                               const ConvexOverlapShape& shapeB, const Transform& bToA,
                               Vector4& vertexAOut, Vector4& vertexBLocalOut, Vector4& vertexBOut) const;
};

// The algorithm itself (no state).
class ConvexOverlap : public ConvexOverlapImpl {
public:
    // Distance between the two sets (both in the same frame); 0 when they overlap.
    // With earlyOut the search stops as soon as a separating direction is proven,
    // returning a lower bound of the distance (still > 0).
    float distance(const ConvexOverlapShape& a, const ConvexOverlapShape& b, bool earlyOut) const;
    // True when the sets are no further apart than maxDistance.
    bool isOverlapping(const ConvexOverlapShape& a, const ConvexOverlapShape& b, float maxDistance) const;
};

} // namespace hk
