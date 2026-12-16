// hkcdTriangleUtil; see hkTriangleUtil.h.
#include "middleware/havok/hkTriangleUtil.h"

#include <algorithm>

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

} // namespace hk::TriangleUtil
