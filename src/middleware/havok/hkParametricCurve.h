// hkpLinearParametricCurve: a polyline through control points, parameterised so that
// t = i is point i; used by the point-to-path constraint. The cumulative distances
// along the polyline are kept alongside the points.
#pragma once

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkMath.h"

namespace hk {

class LinearParametricCurve {
public:
    // An open, empty curve.
    LinearParametricCurve();
    // Appends a control point and its cumulative distance along the polyline.
    void addPoint(const Vector4& point);
    // The position at parameter t: linear between the two points around t, or the
    // point itself at (or past) the last segment start. Before the start t counts
    // from point 0.
    void getPoint(float t, Vector4& pointOut) const;
    // The curve point nearest `point`, looked for from parameter t: walks from segment to
    // segment while the point lies past the current one's ends, so it finds the local
    // nearest point around t. At an outer corner it stops a hundredth of a segment to
    // either side of the corner. Returns the parameter found; past the ends of an open
    // curve the end segments are extended.
    float getNearestPoint(float t, const Vector4& point, Vector4& pointOnCurveOut) const;
    // The distance along the curve at parameter t, interpolated (and extrapolated past
    // the ends) from the per-point distances.
    float getLengthFromStart(float t) const;
    // The unit direction of the curve at t. Within `smoothingFactor` of a corner the
    // direction is blended halfway towards the neighbouring segment's.
    void getTangent(float t, Vector4& tangentOut) const;
    // A unit vector perpendicular to the tangent, built against
    // m_dirNotParallelToTangentAlongWholePath (or any perpendicular when the tangent is
    // close to the up axis).
    void getBinormal(float t, Vector4& binormalOut) const;
    // Copies the control points (for debug display).
    void getPointsToDraw(Array<Vector4>& pointsOut) const;
    // Moves every control point by `transform`.
    void transformPoints(const Transform& transform);
    // A heap copy (the caller owns it; free it with destroyAndFree).
    LinearParametricCurve* clone() const;
    static void destroyAndFree(LinearParametricCurve* curve);

    void setSmoothing(float smoothingFactor, const Vector4& dirNotParallelToTangent)
    {
        m_smoothingFactor = smoothingFactor;
        m_dirNotParallelToTangentAlongWholePath = dirNotParallelToTangent;
    }
    int numPoints() const { return m_points.size(); }
    void setClosedLoop(bool closed) { m_closedLoop = closed; }
    bool isClosedLoop() const { return m_closedLoop; }
    // The parameters of the first and the last point.
    float getStart() const { return 0.0f; }
    float getEnd() const { return float(m_points.size() - 1); }

private:
    float nearestPointFrom(float t, const Vector4& point, Vector4& pointOnCurveOut) const;

    float m_smoothingFactor = 0.01f;   // +0x08
    bool m_closedLoop = false;         // +0x0C
    Vector4 m_dirNotParallelToTangentAlongWholePath{0.0f, 1.0f, 0.0f, 0.0f}; // +0x10
    Array<Vector4> m_points;   // +0x20
    Array<float> m_distance;   // +0x2C
};

} // namespace hk
