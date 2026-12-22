// hkpLinearParametricCurve; see hkParametricCurve.h.
#include "middleware/havok/hkParametricCurve.h"

#include <cmath>
#include <new>

#include "middleware/havok/hkMemory.h"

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

float LinearParametricCurve::nearestPointFrom(float t, const Vector4& point, Vector4& pointOnCurveOut) const
{
    constexpr float kBesideCorner = 0.01f;
    const int n = m_points.size();
    int a = segmentOf(t);
    if (a + 1 >= n)
        a = n - 2;
    float u;
    for (;;) {
        const Vector4& start = m_points[a];
        const Vector4& end = m_points[a + 1];
        const Vector4 dir = end - start;
        u = dir.dot3(point - start) / dir.lengthSquared3();
        if (u < 0.0f) {
            if (a == 0)
                break;
            --a;
            continue;
        }
        const Vector4 pastEnd = point - end;
        if (dir.dot3(pastEnd) <= 0.0f || a + 2 >= n)
            break;
        const Vector4 nextDir = m_points[a + 2] - end;
        if (nextDir.dot3(pastEnd) > 0.0f) {
            ++a;
            continue;
        }
        // Beyond this segment and before the next: the corner itself is nearest.
        if (-normalized3(nextDir).dot3(pastEnd) > normalized3(dir).dot3(pastEnd)) {
            u = 1.0f - kBesideCorner;
        } else {
            ++a;
            u = kBesideCorner;
        }
        break;
    }
    pointOnCurveOut = m_points[a] + (m_points[a + 1] - m_points[a]) * u;
    return float(a) + u;
}

// On a closed loop a result within a quarter segment of the seam is looked for again from
// the other side of it.
// NOTE: the console calls itself for that and always takes the second answer; a point
// near the seam then sends it back and forth without end. The port looks once and keeps
// the nearer of the two.
// @func 0x0090D950 hkpLinearParametricCurve::getNearestPoint
float LinearParametricCurve::getNearestPoint(float t, const Vector4& point, Vector4& pointOnCurveOut) const
{
    constexpr float kSeamMargin = 0.25f;
    const float found = nearestPointFrom(t, point, pointOnCurveOut);
    if (!m_closedLoop)
        return found;
    const float end = float(m_points.size() - 1);
    float other;
    if (found < kSeamMargin)
        other = end - (1.0f - found);
    else if (found > end - kSeamMargin)
        other = 1.0f - (end - found);
    else
        return found;
    Vector4 otherPoint;
    const float otherFound = nearestPointFrom(other, point, otherPoint);
    if ((otherPoint - point).lengthSquared3() >= (pointOnCurveOut - point).lengthSquared3())
        return found;
    pointOnCurveOut = otherPoint;
    return otherFound;
}

// @func 0x0090E538 hkpLinearParametricCurve::clone
LinearParametricCurve* LinearParametricCurve::clone() const
{
    void* memory = MemoryRouter::getInstance().heap().blockAlloc(int(sizeof(LinearParametricCurve)));
    auto* copy = new (memory) LinearParametricCurve();
    for (int i = 0; i < m_points.size(); ++i) {
        copy->m_points.pushBack(m_points[i]);
        copy->m_distance.pushBack(m_distance[i]);
    }
    copy->m_closedLoop = m_closedLoop;
    copy->m_dirNotParallelToTangentAlongWholePath = m_dirNotParallelToTangentAlongWholePath;
    copy->m_smoothingFactor = m_smoothingFactor;
    return copy;
}

void LinearParametricCurve::destroyAndFree(LinearParametricCurve* curve)
{
    curve->~LinearParametricCurve();
    MemoryRouter::getInstance().heap().blockFree(curve, int(sizeof(LinearParametricCurve)));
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
