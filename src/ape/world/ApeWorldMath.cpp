// openTIT - Small geometric queries used by the world layer: segment/quad
// intersection (portal quads) and the cell range of the 8x8 light grid.
#include "ape/world/ApeWorldMath.h"

#include "ape/sys/ApeGeometry.h"

#include <cmath>

namespace ape::world {

ApeLightGrid g_lightGrid;

// Intersects the segment start->end with a planar convex quad (corners in
// winding order). On a hit the segment parameter goes to outT.
// @func 0x005784E8 SegmentIntersectsQuad
bool SegmentIntersectsQuad(const Vec3 corners[4], const Vec3& start, const Vec3& end, float& outT)
{
    const Vec3& c0 = corners[0];
    const Vec3 e1 = {corners[1].x - c0.x, corners[1].y - c0.y, corners[1].z - c0.z, 0.0f};
    const Vec3 e2 = {corners[2].x - c0.x, corners[2].y - c0.y, corners[2].z - c0.z, 0.0f};
    Vec3 n = {e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x, 0.0f};
    const float inv = 1.0f / std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    n.x *= inv;
    n.y *= inv;
    n.z *= inv;

    const Vec3 dir = {end.x - start.x, end.y - start.y, end.z - start.z, 0.0f};
    const float denom = dir.x * n.x + dir.y * n.y + dir.z * n.z;
    if (std::fabs(denom) < 1e-5f)
        return false;
    const float t = ((c0.x - start.x) * n.x + (c0.y - start.y) * n.y + (c0.z - start.z) * n.z) / denom;
    if (t < 0.0f || t > 1.0f)
        return false;

    const Vec3 hit = {start.x + dir.x * t, start.y + dir.y * t, start.z + dir.z * t, 0.0f};
    for (int i = 0; i < 4; ++i) {
        const Vec3& a = corners[i];
        const Vec3& b = corners[(i + 1) & 3];
        const Vec3 edge = {b.x - a.x, b.y - a.y, b.z - a.z, 0.0f};
        const Vec3 toHit = {hit.x - a.x, hit.y - a.y, hit.z - a.z, 0.0f};
        const float side = (edge.y * toHit.z - edge.z * toHit.y) * n.x +
                           (edge.z * toHit.x - edge.x * toHit.z) * n.y +
                           (edge.x * toHit.y - edge.y * toHit.x) * n.z;
        if (side < 0.0f)
            return false;
    }
    outT = t;
    return true;
}

// Grid cells (x and z, 0..7) covered by a sphere, clamped to the grid.
// @func 0x005820E0 ComputeLightGridCells
void ComputeLightGridCells(const Sphere& sphere, int& outMinX, int& outMaxX, int& outMinZ, int& outMaxZ)
{
    const ApeLightGrid& grid = g_lightGrid;
    const float minX = std::fmax(sphere.x - sphere.w, grid.min.x);
    const float maxX = std::fmin(sphere.x + sphere.w, grid.max.x);
    const float minZ = std::fmax(sphere.z - sphere.w, grid.min.z);
    const float maxZ = std::fmin(sphere.z + sphere.w, grid.max.z);

    auto cell = [](float v) {
        if (!(v >= 0.0f))
            return 0.0f;
        return v <= 7.0f ? v : 7.0f;
    };
    outMinX = int(cell((minX - grid.min.x) * grid.invCellSize.x));
    outMaxX = int(cell((maxX - grid.min.x) * grid.invCellSize.x));
    outMinZ = int(cell((minZ - grid.min.z) * grid.invCellSize.z));
    outMaxZ = int(cell((maxZ - grid.min.z) * grid.invCellSize.z));
}

// @func 0x00577D8C PlaneGroupDistances
void PlaneGroupDistances(const Vec4 groups[8], const Vec3& point, Vec4& outA, Vec4& outB)
{
    const auto evaluate = [&point](const Vec4* rows, Vec4& out) {
        out.x = rows[0].x * point.x + rows[1].x * point.y + rows[2].x * point.z + rows[3].x;
        out.y = rows[0].y * point.x + rows[1].y * point.y + rows[2].y * point.z + rows[3].y;
        out.z = rows[0].z * point.x + rows[1].z * point.y + rows[2].z * point.z + rows[3].z;
        out.w = rows[0].w * point.x + rows[1].w * point.y + rows[2].w * point.z + rows[3].w;
    };
    evaluate(&groups[0], outA);
    evaluate(&groups[4], outB);
}

// @func 0x005786C0 ClipRayToPlanes
bool ClipRayToPlanes(const Vec4 planes[6], const Vec3& origin, const Vec3& direction, float& tNear, float& tFar)
{
    constexpr float kFloatMax = 3.40282347e38f;
    tNear = kFloatMax;
    tFar = kFloatMax;
    for (int i = 0; i < 6; ++i) {
        const Vec4& plane = planes[i];
        const float denom = plane.x * direction.x + plane.y * direction.y + plane.z * direction.z;
        const float along = plane.x * origin.x + plane.y * origin.y + plane.z * origin.z;
        if (denom == 0.0f) {
            // Parallel: outside means a miss.
            if (along > -plane.w)
                return false;
        } else {
            const float t = (-plane.w - along) / denom;
            if (denom < 0.0f) {
                if (t > tNear)
                    tNear = t;
            } else if (t < tFar) {
                tFar = t;
            }
        }
        if (tNear > tFar)
            return false;
    }
    return tNear >= 0.0f || tFar >= 0.0f;
}

namespace {

float PlaneDistance(const Vec4& plane, const Vec3& p)
{
    return plane.x * p.x + plane.y * p.y + plane.z * p.z + plane.w;
}

// Quick classification of a quad against six planes: Inside when one
// corner is on the inner side of every plane, Outside when all four corners
// are behind the same plane, otherwise Unknown.
enum class QuadClass { Inside, Outside, Unknown };

QuadClass ClassifyQuad(const Vec4 planes[6], const Vec3 quad[4])
{
    float distance[4][6];
    for (int c = 0; c < 4; ++c) {
        bool inside = true;
        for (int p = 0; p < 6; ++p) {
            distance[c][p] = PlaneDistance(planes[p], quad[c]);
            if (!(distance[c][p] >= 0.0f))
                inside = false;
        }
        if (inside)
            return QuadClass::Inside;
    }
    for (int p = 0; p < 6; ++p) {
        bool allBehind = true;
        for (int c = 0; c < 4; ++c) {
            if (distance[c][p] >= 0.0f)
                allBehind = false;
        }
        if (allBehind)
            return QuadClass::Outside;
    }
    return QuadClass::Unknown;
}

bool InUnitRange(float t)
{
    return t >= 0.0f && t <= 1.0f;
}

} // namespace

// @func 0x00578F64 BuildClipVolume
void BuildClipVolume(ApeClipVolume& out, const Vec4& p0, const Vec4& p1, const Vec4& p2, const Vec4& p3,
                     const Vec4& p4, const Vec4& p5)
{
    out.planes[0] = p0;
    out.planes[1] = p1;
    out.planes[2] = p2;
    out.planes[3] = p3;
    out.planes[4] = p4;
    out.planes[5] = p5;

    static constexpr int kCornerPlanes[8][3] = {
        {4, 2, 0}, {4, 2, 1}, {4, 3, 1}, {4, 3, 0},
        {5, 2, 0}, {5, 2, 1}, {5, 3, 1}, {5, 3, 0},
    };
    for (int i = 0; i < 8; ++i) {
        // PlaneIntersect3 solves n.p = d; the planes here are n.p + d = 0.
        Vec3 point = {0.0f, 0.0f, 0.0f, 0.0f};
        PlaneIntersect3(point, out.planes[kCornerPlanes[i][0]], out.planes[kCornerPlanes[i][1]],
                        out.planes[kCornerPlanes[i][2]]);
        out.corners[i] = {-point.x, -point.y, -point.z, point.pad};
    }
}

// @func 0x00578868 QuadIntersectsClipVolume
bool QuadIntersectsClipVolume(const ApeClipVolume& volume, const Vec3 quad[4])
{
    switch (ClassifyQuad(volume.planes, quad)) {
    case QuadClass::Inside:
        return true;
    case QuadClass::Outside:
        return false;
    case QuadClass::Unknown:
        break;
    }

    // Quad edges against the volume.
    for (int i = 0; i < 4; ++i) {
        const Vec3& a = quad[i];
        const Vec3& b = quad[(i + 1) & 3];
        const Vec3 direction = {b.x - a.x, b.y - a.y, b.z - a.z, 0.0f};
        float tNear = 0.0f;
        float tFar = 0.0f;
        if (ClipRayToPlanes(volume.planes, a, direction, tNear, tFar) && (InUnitRange(tNear) || InUnitRange(tFar)))
            return true;
    }

    // Volume edges against the quad: the four edges joining the two end
    // faces, then the edges of each face.
    static constexpr int kEdges[12][2] = {
        {0, 4}, {1, 5}, {2, 6}, {3, 7},
        {1, 0}, {5, 4}, {6, 7}, {2, 3},
        {4, 7}, {5, 6}, {1, 2}, {0, 3},
    };
    for (const auto& edge : kEdges) {
        float t = 0.0f;
        if (SegmentIntersectsQuad(quad, volume.corners[edge[0]], volume.corners[edge[1]], t))
            return true;
    }
    return false;
}

// @func 0x00577E40 QuadInView
bool QuadInView(const Vec3 quad[4], const Vec4& nearPlane, const Matrix44& viewProj, const Vec4 frustumPlanes[6])
{
    switch (ClassifyQuad(frustumPlanes, quad)) {
    case QuadClass::Inside:
        return true;
    case QuadClass::Outside:
        return false;
    case QuadClass::Unknown:
        break;
    }

    // Clip the quad to the near plane and project what is left
    // (homogeneous divide; the clipped polygon has at most five corners).
    float nearDistance[4];
    for (int i = 0; i < 4; ++i)
        nearDistance[i] = PlaneDistance(nearPlane, quad[i]);

    Vec3 projected[8];
    int count = 0;
    const auto project = [&](float x, float y, float z) {
        Vec4 p = {x, y, z, 1.0f};
        Vec4MulMatrix44InPlace(p, viewProj);
        const float invW = 1.0f / p.w;
        projected[count++] = {p.x * invW, p.y * invW, p.z * invW, 1.0f};
    };
    for (int i = 0; i < 4; ++i) {
        const int next = (i + 1) & 3;
        const bool inFront = nearDistance[i] >= 0.0f;
        const bool nextInFront = nearDistance[next] >= 0.0f;
        const Vec3& a = quad[i];
        if (inFront)
            project(a.x, a.y, a.z);
        if (inFront == nextInFront)
            continue;
        const Vec3& b = quad[next];
        const Vec3 d = {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f};
        const float denom = nearPlane.x * d.x + nearPlane.y * d.y + nearPlane.z * d.z;
        if (std::fabs(denom) < 1e-5f)
            continue;
        const float t = nearDistance[i] / denom;
        project(a.x - t * d.x, a.y - t * d.y, a.z - t * d.z);
    }
    if (count < 3)
        return false;

    // The clip space box: x and y in [-1, 1], z in [0, 1] (0x01196960 /
    // 0x01196970).
    static const Vec3 kClipCenter = {0.0f, 0.0f, 0.5f, 0.0f};
    static const Vec3 kClipExtents = {1.0f, 1.0f, 0.5f, 0.0f};
    for (int i = 2; i < count; ++i) {
        const Vec3 triangle[3] = {projected[0], projected[i - 1], projected[i]};
        if (TriangleIntersectsBox(kClipCenter, kClipExtents, triangle))
            return true;
    }
    return false;
}

} // namespace ape::world
