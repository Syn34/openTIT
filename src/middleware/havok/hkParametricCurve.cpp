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
