// Ray casts against the navigation mesh: static area trees, dynamic (carved) areas, the
// graph BVH of a plan layer, and across several spaces (CollideLineSegmentAndNavGraph).
#pragma once

#include <cstdint>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::raycast {

using small::Vec3;

// Front-to-back walk of a BVH's leaves whose boxes the segment from->to overlaps. The
// segment end may be pulled in between steps (SetEnd) as hits are found.
struct SegmentCursor {
    Vec3 from;
    Vec3 to;
    const spatial::BvhNode* stack[256];
    int32_t depth = 0;
    bool done = true;
    const spatial::BvhNode* leaf = nullptr;  // leaf being reported

    void Begin(const Vec3& start, const Vec3& end, const spatial::Bvh* tree);
    void Advance();
    const area::Graph* Current() const { return static_cast<const area::Graph*>(leaf->first_4); }
};

// The nearest hit of origin + dir * t, t in [0, *maxT], against the static areas of the
// graph's area tree (sub-areas where an area has been carved). On a hit *maxT shrinks to it
// and *hitArea is set; true when anything was hit.
bool RaycastAreaTree(const area::Graph& graph, const Vec3& origin, const Vec3& dir, float* maxT,
                     const area::Area** hitArea);
// Same against every area of the graph: the tree, then the dynamic areas.
bool RaycastGraph(const area::Graph& graph, const Vec3& origin, const Vec3& dir, float* maxT,
                  const area::Area** hitArea);
// Same against every graph of a plan layer (space-local coordinates).
bool RaycastLayer(spatial::SpaceGraphs& layer, const Vec3& origin, const Vec3& dir, float* maxT,
                  const area::Area** hitArea);
// Layer `layer` of the table; false when it does not exist.
bool RaycastPlanLayer(const area::PlanLayerTable& table, const Vec3& origin, const Vec3& dir, uint32_t layer,
                      float* maxT, const area::Area** hitArea);

// Result of a segment collision with the navigation mesh.
struct SegmentHit {
    Vec3 position;          // first hit (world), the segment end when nothing was hit
    spaces::AreaRef area;   // area hit
    bool hit = false;
};
// First hit of the world segment startPos->endPos on plan layer `layer` of the given spaces.
bool CollideSegmentWithSpaces(const Vec3& startPos, const Vec3& endPos, uint32_t layer,
                              const area::PlanLayerTable* const* tables, int32_t count, SegmentHit& result);

}  // namespace navpower::raycast

namespace navpower::api {
// Public API: collides the segment with the navigation mesh of one space.
bool CollideLineSegmentAndNavGraph(const small3::SharedRef& space, const small::Vec3* startPos,
                                   const small::Vec3* endPos, uint32_t layer, raycast::SegmentHit* result);
// Same across every live space.
bool CollideLineSegmentAndNavGraphInAllSpaces(const small::Vec3* startPos, const small::Vec3* endPos,
                                              uint32_t layer, raycast::SegmentHit* result);
}  // namespace navpower::api
