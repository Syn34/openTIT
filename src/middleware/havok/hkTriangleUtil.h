// hkcdTriangleUtil helpers used by the convex-polytope / contact welding code.
#pragma once

#include "middleware/havok/hkMath.h"

namespace hk::TriangleUtil {

// Barycentric weights (x, y, z) of point p with respect to triangle (a, b, c); w is 0.
// A degenerate (zero-area) triangle is treated as its longest edge: p is projected onto
// that edge's line and the weights are split between its two end points. A triangle that
// collapsed to a single point yields all-zero weights.
Vector4 calcBarycentricCoordinates(const Vector4& p, const Vector4& a, const Vector4& b,
                                   const Vector4& c);

// Per-triangle constants for the triangle-based agents: the inverse lengths of the edges
// opposite each vertex, the inverse and the value of |(c - b) x (a - c)| (twice the area).
// NOTE: name assumed (no strings); vertices are the three Vector4s at `vertices`.
struct EdgeLengthInfo {
    float invEdgeLength[3];   // [i]: 1 / |edge opposite vertex i|
    float invDoubleArea;
    float doubleArea;
};
void calcEdgeLengthInfo(const Vector4* vertices, EdgeLengthInfo& out);

// What a point's barycentric coordinates in one triangle need, worked out ahead for the
// sphere-triangle agents: the products of the edges P = v0 - v1 and Q = v2 - v1 over the
// determinant |P|^2 |Q|^2 - (P.Q)^2, and the inverse of twice the area.
// NOTE: the layout is hkpCollideTriangleUtil::PointTriangleDistanceCache's; names assumed.
struct PointTriangleCache {
    float pp = 0.0f;
    float qq = 0.0f;
    float pq = 0.0f;
    float invTriangleNormal = 0.0f;

    // The weights (of v0, v1, v2) of the point of the triangle's plane closest to `p`.
    Vector4 barycentric(const Vector4& p, const Vector4* vertices) const;
};
void setupPointTriangleCache(const Vector4* vertices, PointTriangleCache& out);

} // namespace hk::TriangleUtil
