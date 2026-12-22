// Convex overlap distance; see hkgpConvexOverlap.h.
#include "middleware/havok/hkgpConvexOverlap.h"

#include <cmath>

namespace hk {

// @func 0x00A367F8 IConvexOverlapImpl::ShapeInterface::getSupportingVertices
void ConvexOverlapPairSupport::getSupportingVertices(const ConvexOverlapShape& shapeA, const Vector4& direction,
                                                     const ConvexOverlapShape& shapeB, const Transform& bToA,
                                                     Vector4& vertexAOut, Vector4& vertexBLocalOut,
                                                     Vector4& vertexBOut) const
{
    shapeA.getSupportingVertex(direction, vertexAOut);
    const Vector4 against{-direction.x, -direction.y, -direction.z, 0.0f};
    shapeB.getSupportingVertex(bToA.rotation.multiplyTransposed(against), vertexBLocalOut);
    vertexBOut = transformedPos(bToA, vertexBLocalOut);
}

namespace {

Vector4 v3(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }

// Reduces the simplex to the smallest sub-simplex holding the point nearest the origin
// and returns that point.
Vector4 closestOnSegment(Vector4* s, int& n)
{
    const Vector4 a = s[0], b = s[1];
    const Vector4 ab = b - a;
    const float len2 = ab.lengthSquared3();
    float t = len2 > 0.0f ? -a.dot3(ab) / len2 : 0.0f;
    if (t <= 0.0f) { n = 1; return a; }
    if (t >= 1.0f) { s[0] = b; n = 1; return b; }
    return a + ab * t;
}

Vector4 closestOnTriangle(Vector4* s, int& n)
{
    const Vector4 a = s[0], b = s[1], c = s[2];
    const Vector4 ab = b - a, ac = c - a;
    const float d1 = -a.dot3(ab), d2 = -a.dot3(ac);
    if (d1 <= 0.0f && d2 <= 0.0f) { n = 1; return a; }
    const Vector4 bp = b * -1.0f;
    const float d3 = bp.dot3(ab), d4 = bp.dot3(ac);
    if (d3 >= 0.0f && d4 <= d3) { s[0] = b; n = 1; return b; }
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        s[1] = b; n = 2; return a + ab * (d1 / (d1 - d3));
    }
    const Vector4 cp = c * -1.0f;
    const float d5 = cp.dot3(ab), d6 = cp.dot3(ac);
    if (d6 >= 0.0f && d5 <= d6) { s[0] = c; n = 1; return c; }
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        s[1] = c; n = 2; return a + ac * (d2 / (d2 - d6));
    }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
        s[0] = b; s[1] = c; n = 2;
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    }
    const float denom = 1.0f / (va + vb + vc);
    return a + ab * (vb * denom) + ac * (vc * denom);
}

// Origin inside the tetrahedron: distance 0. Otherwise the nearest face wins.
Vector4 closestOnTetrahedron(Vector4* s, int& n, bool& inside)
{
    static const int faces[4][4] = {{0, 1, 2, 3}, {0, 2, 3, 1}, {0, 3, 1, 2}, {1, 3, 2, 0}};
    inside = true;
    float best = 0.0f;
    Vector4 bestPoint{};
    Vector4 bestSimplex[3];
    int bestN = 0;
    for (const auto& f : faces) {
        const Vector4 a = s[f[0]], b = s[f[1]], c = s[f[2]], d = s[f[3]];
        const Vector4 normal = (b - a).cross(c - a);
        const float signOrigin = -a.dot3(normal);
        const float signOther = (d - a).dot3(normal);
        if (signOrigin * signOther >= 0.0f)
            continue;   // origin on the same side as the fourth vertex
        inside = false;
        Vector4 tri[3] = {a, b, c};
        int triN = 3;
        const Vector4 p = closestOnTriangle(tri, triN);
        const float dist = p.lengthSquared3();
        if (bestN == 0 || dist < best) {
            best = dist; bestPoint = p; bestN = triN;
            for (int i = 0; i < triN; ++i) bestSimplex[i] = tri[i];
        }
    }
    if (inside)
        return {0.0f, 0.0f, 0.0f, 0.0f};
    for (int i = 0; i < bestN; ++i) s[i] = bestSimplex[i];
    n = bestN;
    return bestPoint;
}

} // namespace

// GJK on the Minkowski difference A - B.
// NOTE: the console version also reports a penetration depth for overlapping sets; the
// only caller in the binary (isOverlapping) needs just "no further apart than", so
// overlapping sets give 0 here.
// @func 0x00A36B78 IConvexOverlapImpl::distance
float ConvexOverlap::distance(const ConvexOverlapShape& a, const ConvexOverlapShape& b, bool earlyOut) const
{
    constexpr int kMaxIterations = 64;
    constexpr float kRelativeTolerance = 1e-6f;

    auto support = [&](const Vector4& d) {
        Vector4 pa, pb;
        a.getSupportingVertex(d, pa);
        b.getSupportingVertex({-d.x, -d.y, -d.z, 0.0f}, pb);
        return v3(pa) - v3(pb);
    };

    Vector4 simplex[4];
    int n = 1;
    simplex[0] = support({1.0f, 0.0f, 0.0f, 0.0f});
    Vector4 closest = simplex[0];

    for (int iter = 0; iter < kMaxIterations; ++iter) {
        const float dist2 = closest.lengthSquared3();
        if (dist2 <= 1e-12f)
            return 0.0f;
        const Vector4 dir{-closest.x, -closest.y, -closest.z, 0.0f};
        const Vector4 w = support(dir);
        // Lower bound of the distance from the support plane along dir.
        const float progress = dist2 + w.dot3(closest);   // = |c|^2 - c.(-w)
        if (progress <= kRelativeTolerance * dist2)
            return std::sqrt(dist2);
        if (earlyOut && w.dot3(dir) < 0.0f)
            return -w.dot3(dir) / std::sqrt(dist2);   // separating plane: a lower bound
        simplex[n++] = w;
        // Keep the newest vertex first, as the closest-point routines expect.
        for (int i = n - 1; i > 0; --i) std::swap(simplex[i], simplex[i - 1]);
        switch (n) {
        case 2: closest = closestOnSegment(simplex, n); break;
        case 3: closest = closestOnTriangle(simplex, n); break;
        default: {
            bool inside = false;
            closest = closestOnTetrahedron(simplex, n, inside);
            if (inside)
                return 0.0f;
            break;
        }
        }
    }
    return std::sqrt(closest.lengthSquared3());
}

// @func 0x00A36780 IConvexOverlapImpl::isOverlapping
bool ConvexOverlap::isOverlapping(const ConvexOverlapShape& a, const ConvexOverlapShape& b, float maxDistance) const
{
    // NOTE: the console asks for the early-out variant; the exact distance is used here
    // so that a positive maxDistance is never decided on a bound.
    return distance(a, b, false) <= maxDistance;
}

} // namespace hk
