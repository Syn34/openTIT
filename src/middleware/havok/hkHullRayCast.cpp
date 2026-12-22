// Ray casts against rounded hulls; see hkHullRayCast.h.
#include "middleware/havok/hkHullRayCast.h"

#include <cmath>

namespace hk::gsk {

namespace {

// Double precision keeps the search for the closest feature clear of rounding trouble.
struct Point {
    double x = 0.0, y = 0.0, z = 0.0;
    Point operator+(const Point& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Point operator-(const Point& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Point operator*(double s) const { return {x * s, y * s, z * s}; }
    double dot(const Point& o) const { return x * o.x + y * o.y + z * o.z; }
    Point cross(const Point& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
};
Point toPoint(const Vector4& v) { return {v.x, v.y, v.z}; }

// Up to four corners of the hull, as seen from the point the distance is measured from.
struct Simplex {
    Point corners[4];
    int count = 0;
};

// The hull's corner furthest along `direction`.
// @func 0x008F29C8 hkcdGskBase::RayCastShapeInterface::getSupportingVertex
Point supportingCorner(const ConvexShape& hull, const Point& direction)
{
    Vector4 corner;
    hull.getSupportingVertex({float(direction.x), float(direction.y), float(direction.z), 0.0f}, corner);
    return toPoint(corner);
}

// The point of the simplex nearest to the origin; corners that do not bear on it are dropped.
// Every subset is tried: with four corners that is cheap and has no special cases.
Point nearestToOrigin(Simplex& simplex)
{
    Point best;
    double bestSquared = -1.0;
    Simplex bestSimplex;
    for (int subset = 1; subset < 1 << simplex.count; ++subset) {
        Simplex part;
        for (int i = 0; i < simplex.count; ++i)
            if (subset & (1 << i))
                part.corners[part.count++] = simplex.corners[i];
        const Point& a = part.corners[0];
        Point candidate = a;
        if (part.count == 2) {
            const Point edge = part.corners[1] - a;
            const double length = edge.dot(edge);
            const double t = length > 0.0 ? -a.dot(edge) / length : -1.0;
            if (t < 0.0 || t > 1.0)
                continue;
            candidate = a + edge * t;
        } else if (part.count == 3) {
            const Point e1 = part.corners[1] - a, e2 = part.corners[2] - a;
            const Point normal = e1.cross(e2);
            const double size = normal.dot(normal);
            if (size <= 0.0)
                continue;
            const double u = (a * -1.0).cross(e2).dot(normal) / size;
            const double v = e1.cross(a * -1.0).dot(normal) / size;
            if (u < 0.0 || v < 0.0 || u + v > 1.0)
                continue;
            candidate = normal * (a.dot(normal) / size);
        } else if (part.count == 4) {
            const Point e1 = part.corners[1] - a, e2 = part.corners[2] - a, e3 = part.corners[3] - a;
            const double volume = e1.dot(e2.cross(e3));
            if (volume == 0.0)
                continue;
            const Point o = a * -1.0;
            const double u = o.dot(e2.cross(e3)) / volume, v = e1.dot(o.cross(e3)) / volume,
                         w = e1.dot(e2.cross(o)) / volume;
            if (u < 0.0 || v < 0.0 || w < 0.0 || u + v + w > 1.0)
                continue;
            candidate = {};
        }
        const double squared = candidate.dot(candidate);
        if (bestSquared < 0.0 || squared < bestSquared) {
            best = candidate;
            bestSquared = squared;
            bestSimplex = part;
        }
    }
    simplex = bestSimplex;
    return best;
}

} // namespace

// Moves along the ray from one separating plane of the hull (moved out by the radius) to the next until the
// surface is reached. The planes never cut into the hull, so nothing is jumped over. The simplex holds hull
// corners and is kept from step to step, so the last plane crossed is the one of the feature that is hit.
// @func 0x008F4F18 hkcdGskBase::rayCast (NOTE: name a guess)
bool castRayAtHull(const ConvexShape& hull, const Vector4& from, const Vector4& to, ShapeRayCastOutput& output)
{
    constexpr int kMaxSteps = 64;
    constexpr double kOnSurface = 1e-3;
    const Point start = toPoint(from), path = toPoint(to) - start;
    const double radius = hull.m_radius;
    double fraction = 0.0;
    Point position = start, normal;
    Simplex corners;    // in the hull's space

    Vector4 firstCorner;
    hull.getFirstVertex(firstCorner);
    Point apart = start - toPoint(firstCorner);
    for (int step = 0; step < kMaxSteps; ++step) {
        const double distance = std::sqrt(apart.dot(apart));
        if (distance <= 0.0)
            return false;
        const Point direction = apart * (1.0 / distance);
        const Point corner = supportingCorner(hull, direction);
        const double gap = direction.dot(position - corner) - radius;
        if (gap > 0.0) {
            const double approach = -direction.dot(path);
            if (approach <= 0.0)
                return false;
            fraction += gap / approach;
            if (fraction >= double(output.hitFraction))
                return false;
            position = start + path * fraction;
            normal = direction;
        }

        bool known = corners.count == 4;
        for (int i = 0; i < corners.count; ++i) {
            const Point difference = corners.corners[i] - corner;
            known = known || difference.dot(difference) == 0.0;
        }
        if (!known)
            corners.corners[corners.count++] = corner;

        // Keep only the corners that bear on the nearest point as seen from the new position.
        Simplex seen = corners;
        for (int i = 0; i < seen.count; ++i)
            seen.corners[i] = seen.corners[i] - position;
        const Point nearest = nearestToOrigin(seen);
        for (int i = 0; i < seen.count; ++i)
            seen.corners[i] = seen.corners[i] + position;
        corners = seen;
        apart = nearest * -1.0;
        if (corners.count == 4 || std::sqrt(apart.dot(apart)) <= radius + kOnSurface)
            break;
        if (known && gap <= 0.0)
            break;      // nothing new: the plane touches the surface already
    }
    if (fraction <= 0.0)
        return false;   // starts inside
    output.normal = {float(normal.x), float(normal.y), float(normal.z), 0.0f};
    output.hitFraction = float(fraction);
    output.setKey(kInvalidShapeKey);
    return true;
}

namespace {

// Loose points as a shape: just what the search above asks of one.
class PointCloud final : public ConvexShape {
public:
    PointCloud(const Vector4* points, int count, float radius) : m_points(points), m_count(count) { m_radius = radius; }
    void getSupportingVertex(const Vector4& direction, Vector4& out) const override
    {
        int best = 0;
        for (int i = 1; i < m_count; ++i)
            if (m_points[i].dot3(direction) > m_points[best].dot3(direction))
                best = i;
        out = m_points[best];
    }
    void getFirstVertex(Vector4& out) const override { out = m_points[0]; }
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* out) const override
    {
        for (int i = 0; i < numIds; ++i)
            out[i] = m_points[ids[i]];
    }
    int getNumCollisionSpheres() const override { return m_count; }
    const Vector4* getCollisionSpheres(Vector4* buffer) const override
    {
        for (int i = 0; i < m_count; ++i)
            buffer[i] = {m_points[i].x, m_points[i].y, m_points[i].z, m_radius};
        return buffer;
    }
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override
    {
        for (int i = 0; i < m_count; ++i) {
            const Vector4 p = transformedPos(localToWorld, m_points[i]);
            const float r = m_radius + tolerance;
            const Vector4 low{p.x - r, p.y - r, p.z - r, 0.0f}, high{p.x + r, p.y + r, p.z + r, 0.0f};
            if (i == 0) {
                out = {low, high};
                continue;
            }
            out.min = {std::fmin(out.min.x, low.x), std::fmin(out.min.y, low.y), std::fmin(out.min.z, low.z), 0.0f};
            out.max = {std::fmax(out.max.x, high.x), std::fmax(out.max.y, high.y), std::fmax(out.max.z, high.z), 0.0f};
        }
    }
    int calcSizeForSpu(const CalcSizeForSpuInput&, int) const override { return -1; }

private:
    const Vector4* m_points;
    int m_count;
};

} // namespace

// @func 0x008F2C08 hkcdGsk::rayCast (hull of points)
bool castRayAtPoints(const Vector4* points, int count, float radius, const Vector4& from, const Vector4& to,
                     ShapeRayCastOutput& output)
{
    return count > 0 && castRayAtHull(PointCloud(points, count, radius), from, to, output);
}

} // namespace hk::gsk
