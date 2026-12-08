// openTIT - Small geometric queries used by the world layer.
#pragma once

#include "ape/math/ApeBounds.h"
#include "ape/math/ApeMath.h"
#include "ape/math/ApeMatrixOps.h"

namespace ape::world {

bool SegmentIntersectsQuad(const Vec3 corners[4], const Vec3& start, const Vec3& end, float& outT);

// 8x8 grid over the level's x/z extent used to bucket lights
// (0x011944F0 min, 0x01194500 max, 0x01194510 cell size, 0x01194520
// inverse cell size). Built by ComputeLightGrid (ApeSceneSetup.h).
struct ApeLightGrid {
    static constexpr int kCells = 8;
    Vec3 min = {0.0f, 0.0f, 0.0f, 0.0f};
    Vec3 max = {0.0f, 0.0f, 0.0f, 0.0f};
    Vec3 cellSize = {0.0f, 0.0f, 0.0f, 0.0f};
    Vec3 invCellSize = {0.0f, 0.0f, 0.0f, 0.0f};
};
extern ApeLightGrid g_lightGrid;

// Signed distances of 'point' to eight planes stored in two groups of
// four, each group transposed (rows: x, y, z and d of the four planes, as
// in AglFrustum::soa): planes 0-3 go to 'outA', 4-7 to 'outB'.
void PlaneGroupDistances(const Vec4 groups[8], const Vec3& point, Vec4& outA, Vec4& outB);
// Clips the ray origin + t * direction against six planes (inside where
// n.p + d <= 0): the entry and exit parameters go to 'tNear' / 'tFar'.
// False when the ray misses the volume or lies wholly behind the origin.
// NOTE: both parameters start at FLT_MAX on the console, so an entering
// plane never moves tNear and any exit plane rejects the ray; kept as is.
bool ClipRayToPlanes(const Vec4 planes[6], const Vec3& origin, const Vec3& direction, float& tNear, float& tFar);

// A convex volume of six planes (inside where n.p + d >= 0) with its eight
// corners, used to reject occluder quads (0x160 bytes on the console, which
// also keeps the planes regrouped four at a time for its vector tests).
struct ApeClipVolume {
    Vec4 planes[6];
    // Corner i is where planes (4 or 5), (2 or 3) and (0 or 1) meet:
    // 0..3 lie on plane 4, 4..7 on plane 5.
    Vec3 corners[8];
};
// Builds the volume bounded by the six planes (0x00578F64).
void BuildClipVolume(ApeClipVolume& out, const Vec4& p0, const Vec4& p1, const Vec4& p2, const Vec4& p3,
                     const Vec4& p4, const Vec4& p5);
// True when a quad (corners in winding order) touches the volume: a corner
// inside it, a quad edge crossing it or a volume edge piercing the quad
// (0x00578868).
bool QuadIntersectsClipVolume(const ApeClipVolume& volume, const Vec3 quad[4]);
// True when some part of a quad in front of 'nearPlane' lands on screen:
// quick accept/reject against the six frustum planes, then the quad is
// clipped to the near plane, projected with 'viewProj' and tested against
// the clip space box (0x00577E40).
bool QuadInView(const Vec3 quad[4], const Vec4& nearPlane, const Matrix44& viewProj, const Vec4 frustumPlanes[6]);

void ComputeLightGridCells(const Sphere& sphere, int& outMinX, int& outMaxX, int& outMinZ, int& outMaxZ);

} // namespace ape::world
