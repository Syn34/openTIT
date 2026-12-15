// hkpLinearParametricCurve: a polyline through control points, parameterised so that
// t = i is point i; used by the point-to-path constraint. The cumulative distances
// along the polyline are kept alongside the points.
#pragma once

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkMath.h"

namespace hk {

class LinearParametricCurve {
public:
    // The position at parameter t: linear between the two points around t, or the
    // point itself at (or past) the last segment start. Before the start t counts
    // from point 0.
    void getPoint(float t, Vector4& pointOut) const;
    // The distance along the curve at parameter t, interpolated (and extrapolated past
    // the ends) from the per-point distances.
    float getLengthFromStart(float t) const;
    // Copies the control points (for debug display).
    void getPointsToDraw(Array<Vector4>& pointsOut) const;
    // Moves every control point by `transform`.
    void transformPoints(const Transform& transform);

private:
    Array<Vector4> m_points;   // +0x20
    Array<float> m_distance;   // +0x2C
};

} // namespace hk
