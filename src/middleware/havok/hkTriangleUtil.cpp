// hkcdTriangleUtil; see hkTriangleUtil.h.
#include "middleware/havok/hkTriangleUtil.h"

#include <algorithm>
#include <cmath>

namespace hk::TriangleUtil {

// @func 0x008FE1C4 hkcdTriangleUtil::calcBarycentricCoordinates
Vector4 calcBarycentricCoordinates(const Vector4& p, const Vector4& a, const Vector4& b,
                                   const Vector4& c)
{
    const Vector4 normal = (b - a).cross(c - a);
    const Vector4 pa = a - p;
    const Vector4 pb = b - p;
    const Vector4 pc = c - p;

    // Signed sub-triangle areas opposite each vertex, measured along the face normal.
    const float u = normal.dot3(pb.cross(pc));
    const float v = normal.dot3(pc.cross(pa));
    const float w = normal.dot3(pa.cross(pb));
    const float sum = u + v + w;
    if (sum != 0.0f) {
        const float inv = 1.0f / sum;
        return {u * inv, v * inv, w * inv, 0.0f};
    }

    // Degenerate triangle: project p onto the longest edge.
    struct Edge {
        const Vector4* from;
        const Vector4* to;
        int fromIndex;
        int toIndex;
    };
    const Edge edges[3] = {{&a, &b, 0, 1}, {&c, &a, 2, 0}, {&b, &c, 1, 2}};
    float lengthSq[3];
    for (int i = 0; i < 3; ++i) {
        const Vector4 d = *edges[i].to - *edges[i].from;
        lengthSq[i] = d.dot3(d);
    }
    const int longest = int(std::max_element(lengthSq, lengthSq + 3) - lengthSq);
    if (!(lengthSq[longest] > 0.0f))
        return {0.0f, 0.0f, 0.0f, 0.0f};

    const Edge& e = edges[longest];
    const Vector4 dir = *e.to - *e.from;
    const float t = (p - *e.from).dot3(dir) / lengthSq[longest];
    float weights[3] = {0.0f, 0.0f, 0.0f};
    weights[e.fromIndex] = 1.0f - t;
    weights[e.toIndex] = t;
    return {weights[0], weights[1], weights[2], 0.0f};
}

// @func 0x008F07F0 hkcdTriangleUtil::calcEdgeLengthInfo
void calcEdgeLengthInfo(const Vector4* v, EdgeLengthInfo& out)
{
    const Vector4 edge0 = v[2] - v[1];   // opposite vertex 0
    const Vector4 edge1 = v[0] - v[2];   // opposite vertex 1
    const Vector4 edge2 = v[1] - v[0];   // opposite vertex 2
    const float normalLengthSq = edge0.cross(edge1).lengthSquared3();
    // The console uses the refined vector reciprocal square root on all four at once.
    out.invEdgeLength[0] = 1.0f / std::sqrt(edge0.lengthSquared3());
    out.invEdgeLength[1] = 1.0f / std::sqrt(edge1.lengthSquared3());
    out.invEdgeLength[2] = 1.0f / std::sqrt(edge2.lengthSquared3());
    out.invDoubleArea = 1.0f / std::sqrt(normalLengthSq);
    out.doubleArea = out.invDoubleArea * normalLengthSq;
}

// @func 0x008F0EEC hkpCollideTriangleUtil::setupPointTriangleDistanceCache
void setupPointTriangleCache(const Vector4* vertices, PointTriangleCache& out)
{
    const Vector4 p = vertices[0] - vertices[1];
    const Vector4 q = vertices[2] - vertices[1];
    const float pp = p.lengthSquared3();
    const float qq = q.lengthSquared3();
    const float pq = p.dot3(q);
    const float invDeterminant = 1.0f / (pp * qq - pq * pq);
    out.pp = pp * invDeterminant;
    out.qq = qq * invDeterminant;
    out.pq = pq * invDeterminant;
    out.invTriangleNormal = 1.0f / std::sqrt(p.cross(q).lengthSquared3());
}

Vector4 PointTriangleCache::barycentric(const Vector4& point, const Vector4* vertices) const
{
    const Vector4 r = point - vertices[1];
    const float pr = (vertices[0] - vertices[1]).dot3(r);
    const float qr = (vertices[2] - vertices[1]).dot3(r);
    const float u = qq * pr - pq * qr;
    const float v = pp * qr - pq * pr;
    return {u, 1.0f - u - v, v, 0.0f};
}

} // namespace hk::TriangleUtil
