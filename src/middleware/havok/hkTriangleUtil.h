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

} // namespace hk::TriangleUtil
