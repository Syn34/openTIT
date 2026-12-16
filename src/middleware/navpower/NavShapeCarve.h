// Carving a convex obstacle shape (a set of planes) into the half-edge mesh
// (implemented in NavMeshCarve.cpp).
#pragma once

#include <cstdint>

#include "middleware/navpower/NavSpatial.h"

namespace navpower::r23 { struct ShapeSnapshot; }
namespace navpower::obstacles { struct Obstacle; }

namespace navpower::spatial {

// Where one cutting plane crosses one edge of a face cycle (0x18-byte pool element).
struct PlaneCrossing {
    TrackingRecord* edge_0;  // leaving: last edge in front; entering: last edge behind
    int32_t entering_4;      // 0 = the cycle leaves the front side here, 1 = it comes back
    Vec3 point_8;
    bool split_14;           // edge already split at point_8 (ConnectPoints)
};
// One stretch of a face cycle behind the plane: where it leaves the front side and where
// it comes back.
struct CrossingSpan {
    PlaneCrossing* leave;
    PlaneCrossing* enter;
};

// Cuts the mesh along the planes of the shape snapshot (each plane offset inwards by the
// snapshot's value), removes what lies inside the shape and rebuilds convex faces. Returns 1
// on failure (a cut would leave a sliver shorter than the snapshot's tolerance, a vertex
// lies on a plane ambiguously, or a face cannot be made convex), 0 on success.
int32_t CarveConvexShape(HalfEdgeMesh& mesh, const r23::ShapeSnapshot& shape);

// Captures `source` (with `value` as the plane offset) and carves it: on an SPU when one is
// available, otherwise with CarveConvexShape. Returns the SPU task's exit code or the
// CarveConvexShape result.
int32_t CarveShapeAnywhere(HalfEdgeMesh& mesh, const obstacles::Obstacle& source, float value);

// Builds the sub-area list of `parent` from the faces of a carved mesh: one sub-area per
// face (its polygon, bounding sphere, the parent's base traversal class, a penalty class from
// the obstacles covering the face, their blockage bits as exclusion bits), each face's
// obstacle array moved in front of its sub-area. Every face and half-edge remembers the
// sub-area / sub-area edge made from it.
area::AreaList* BuildSubAreas(const PodArray<OwnedRecord*>& faces, const area::Area& parent);
// Replaces `area`'s sub-areas with ones built from `faces` (BuildSubAreas).
void ReplaceSubAreas(area::AreaList** slot, const area::Area& parent, const PodArray<OwnedRecord*>& faces);
// Drops the area's weak proxy, its sub-areas and its edge links, then rebuilds the
// sub-areas from `faces`.
void RebuildSubAreas(area::Area& area, const PodArray<OwnedRecord*>& faces);

}  // namespace navpower::spatial
