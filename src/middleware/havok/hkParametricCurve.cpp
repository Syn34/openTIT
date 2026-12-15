// hkpLinearParametricCurve; see hkParametricCurve.h.
#include "middleware/havok/hkParametricCurve.h"

#include <cmath>

namespace hk {

namespace {
// The segment index of t: floor(t), but never below 0.
int segmentOf(float t)
{
    return t < 0.0f ? 0 : int(std::floor(t));
}

Vector4 normalized3(const Vector4& v)
{
    const float lenSq = v.lengthSquared3();
    return lenSq > 0.0f ? v * (1.0f / std::sqrt(lenSq)) : Vector4{};
}
} // namespace

// @func 0x0090D190 hkpLinearParametricCurve::hkpLinearParametricCurve
LinearParametricCurve::LinearParametricCurve() = default;

// @func 0x0090D55C hkpLinearParametricCurve::addPoint
void LinearParametricCurve::addPoint(const Vector4& point)
{
    m_points.pushBack(point);
    const int n = m_points.size();
    if (n == 1) {
        m_distance.pushBack(0.0f);
        return;
    }
    const Vector4 step = point - m_points[n - 2];
    m_distance.pushBack(m_distance[m_distance.size() - 1] + std::sqrt(step.lengthSquared3()));
}

// @func 0x0090DEF0 hkpLinearParametricCurve::getPoint
void LinearParametricCurve::getPoint(float t, Vector4& pointOut) const
{
    const int i = segmentOf(t);
    if (m_points.size() <= i + 1) {
        pointOut = m_points[i];
        return;
    }
    const Vector4& a = m_points[i];
    const Vector4& b = m_points[i + 1];
    pointOut = a + (b - a) * (t - float(i));
}

// @func 0x0090E02C hkpLinearParametricCurve::getLengthFromStart
float LinearParametricCurve::getLengthFromStart(float t) const
{
    const int lastSegment = m_points.size() - 2;
    int i = int(std::floor(t));
    if (i > lastSegment)
        i = lastSegment;
    else if (i < 0)
        i = 0;
    return m_distance[i] + (m_distance[i + 1] - m_distance[i]) * (t - float(i));
}

// @func 0x0090E188 hkpLinearParametricCurve::getTangent
void LinearParametricCurve::getTangent(float t, Vector4& tangentOut) const
{
    const int n = m_points.size();
    int a = int(t);   // truncates towards zero
    int b = a + 1;
    float start;
    if (b >= n) {
        b = n - 1;
        a = n - 2;
        start = float(a);
    } else if (a < 0) {
        a = 0;
        b = 1;
        start = 0.0f;
    } else {
        start = float(a);
    }
    const float local = t - start;
    const float s = m_smoothingFactor;
    tangentOut = normalized3(m_points[b] - m_points[a]);

    if (local < s && a > 0) {
        --a;
        --b;
        const Vector4 previous = normalized3(m_points[b] - m_points[a]);
        const float w = (s - local) * 0.5f / s;
        tangentOut = normalized3(tangentOut + (previous - tangentOut) * w);
    }
    // NOTE: after the start blend a/b point one segment back, as on the console.
    const float toEnd = float(b) - t;
    if (toEnd < s && b < n - 1) {
        const Vector4 next = normalized3(m_points[b + 1] - m_points[a + 1]);
        const float w = (s - toEnd) * 0.5f / s;
        tangentOut = normalized3(tangentOut + (next - tangentOut) * w);
    }
}

// @func 0x0090D77C hkpLinearParametricCurve::getBinormal
void LinearParametricCurve::getBinormal(float t, Vector4& binormalOut) const
{
    Vector4 tangent;
    getTangent(t, tangent);
    if (tangent.dot3({0.0f, 1.0f, 0.0f, 0.0f}) < 0.98f) {
        binormalOut = normalized3(tangent.cross(m_dirNotParallelToTangentAlongWholePath));
        return;
    }
    const Vector4 c0 = tangent.cross({1.0f, 0.0f, 0.0f, 0.0f});
    const Vector4 c1 = tangent.cross({1.0f, 1.0f, 1.0f, 1.0f});
    binormalOut = normalized3(c0.lengthSquared3() > c1.lengthSquared3() ? c0 : c1);
}

// @func 0x0090D278 hkpLinearParametricCurve::getPointsToDraw
void LinearParametricCurve::getPointsToDraw(Array<Vector4>& pointsOut) const
{
    pointsOut.clearAndDeallocate();
    for (int i = 0; i < m_points.size(); ++i)
        pointsOut.pushBack(m_points[i]);
}

// @func 0x0090D3C0 hkpLinearParametricCurve::transformPoints
void LinearParametricCurve::transformPoints(const Transform& transform)
{
    for (int i = 0; i < m_points.size(); ++i)
        m_points[i] = transformedPos(transform, m_points[i]);
}

} // namespace hk
