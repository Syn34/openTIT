// NavPower functions ported in round 30: geometry helpers and assorted module glue.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavArea.h"

namespace navpower::r30 {

using small::Vec3;

// Clips the segment from->to against the plane that contains the line p0-p1 and faces
// the segment's direction (normal = (d x e) x e with d = to-from, e = p1-p0). Gives the
// crossing point when it lies within the segment, else `to`.
Vec3 ClipSegmentAtLinePlane(const Vec3& from, const Vec3& to, const Vec3& p0, const Vec3& p1);

// Separating-axis test of the segment a-b against the box.
bool SegmentOverlapsBox(const Vec3& a, const Vec3& b, const small3::Aabb& box);

// A clipping plane: the kept side is where dot(normal, p) >= offset.
struct ClipPlane {
    Vec3 normal;
    float offset;
};
// Clips the closed polygon `in` against `plane` (Sutherland-Hodgman), appending the kept
// part's corners to `out`.
void ClipPolygonToPlane(const ClipPlane& plane, const spatial::PodArray<Vec3>& in, spatial::PodArray<Vec3>& out);
// Clips `polygon` in place against each of `planes` in turn; stops once nothing is left.
void ClipPolygonToPlanes(const spatial::PodArray<ClipPlane>& planes, spatial::PodArray<Vec3>& polygon);
// Whether the closed polygon (`count` corners) reaches into the convex region kept by all
// `planes` (true for no planes): false when every corner is behind one plane; true when an
// edge passes through the region (Liang-Barsky); otherwise whether clipping leaves anything.
bool PolygonTouchesRegion(const Vec3* points, int32_t count, const spatial::PodArray<ClipPlane>& planes);
// A bounding sphere of a region.
struct BoundingSphere {
    Vec3 centre;
    float radius;
};
// Whether the area's polygon reaches into the convex region (`planes`) whose bounding
// sphere is `bounds` (the bounding spheres must touch first).
bool AreaTouchesRegion(const area::Area& area, const spatial::PodArray<ClipPlane>& planes,
                       const BoundingSphere& bounds);

}  // namespace navpower::r30
