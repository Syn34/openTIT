// Carving a dynamic obstacle into (or out of) a plan layer's navigation mesh: finding the
// areas under the obstacle, the link types and neighbours they affect, and keeping the
// carved faces' obstacle lists and islands up to date.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavObstacles.h"
#include "middleware/navpower/NavRound30.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::r23 { struct LinkType; }

namespace navpower::obstacles {

using AreaList = spatial::PodArray<area::Area*>;

// The types of the custom links lying in any of `areas`, each once, appended to `types`.
void CollectLinkTypes(const AreaList& areas, spatial::PodArray<r23::LinkType*>& types);
// The areas bordering `areas` (across an edge) that are not in `areas` themselves, each once,
// appended to `out`.
void CollectNeighbourAreas(const AreaList& areas, AreaList& out);

// The obstacle's carving region for agents of radius `radius`: its planes pushed out by the
// radius plus a small epsilon (appended to `planes`) and a bounding sphere of the result.
void ObstacleRegion(const Obstacle& obstacle, float radius, spatial::PodArray<r30::ClipPlane>& planes,
                    r30::BoundingSphere& bounds);
// The static areas (via the graph's area tree) and dynamic areas of `graph` that reach into
// the region (`planes`, with bounding sphere `bounds`), appended to `out`. Sub-areas are not
// visited: an area's owner stands for them.
void CollectGraphAreasInRegion(const spatial::Graph& graph, const spatial::PodArray<r30::ClipPlane>& planes,
                               const r30::BoundingSphere& bounds, AreaList& out);
// Every area of the plan layer's graphs (other than `skip`) the obstacle reaches into, for the
// layer's agent radius.
void CollectAreasUnderObstacle(const Obstacle& obstacle, spatial::SpaceGraphs& layer, const spatial::Graph* skip,
                               AreaList& out);

// Brings the obstacle lists of the mesh's faces up to date: a face still pointing at the list
// of the area it came from (OwnedRecord::sourceObstacles_20) takes a copy of it; then
// `obstacle` is added to every face lying inside it (`adding`), or removed from every face.
void UpdateFaceObstacles(spatial::HalfEdgeMesh& mesh, Obstacle* obstacle, bool adding);
// Gives islands to the sub-areas built from the mesh's faces.
void AssignFaceIslands(const spatial::HalfEdgeMesh& mesh, spatial::SpaceGraphs& layer);

// Set when the path searches use integer edge costs: sub-area edges then get their cost too.
// NOTE: a NavPower system setting in the original; off in the port.
extern bool g_integerEdgeCosts;

// Splits every face of more than 127 half-edges (the most an area record can hold) in two
// across its middle, repeatedly, until all faces fit.
void SplitLargeFaces(spatial::HalfEdgeMesh& mesh);
// After the sub-areas were rebuilt from the mesh: links every sub-area edge to the sub-area
// (or outside area) across it, both ways, with integer edge costs when those are in use.
void LinkSubAreaEdges(spatial::TrackingRecord* edges);
// Rebuilds the sub-areas of every listed area from the mesh faces cut from it, then links them.
void RebuildCarvedSubAreas(spatial::HalfEdgeMesh& mesh, const AreaList& areas);

// Adds one half-edge per edge of `area` to the mesh (appended to `meshEdges`, the area edges to
// `areaEdges`, each area edge remembering its half-edge's index in its flag word's upper 16
// bits), chained into a face cycle and paired with the half-edges of neighbours already
// imported (those carrying the visit `stamp`); the area then carries the stamp. The half-edges
// remember `owner` (the area, or the parent of a sub-area), the plane `normal` and the
// obstacles that carved the area (null: none).
void ImportAreaEdges(spatial::HalfEdgeMesh& mesh, area::Area& area, area::Area* owner, const small::Vec3& normal,
                     const area::SubAreaPrefix* obstacles, uint16_t stamp,
                     spatial::PodArray<spatial::TrackingRecord*>& meshEdges,
                     spatial::PodArray<area::Area::Edge*>& areaEdges);
// Gives every unpaired half-edge of the mesh a twin: each open boundary chain gets a reversed
// chain of new half-edges (no face, appended to `newEdges`) that remember the area outside
// and its matching edge.
void StitchOpenBoundaries(spatial::HalfEdgeMesh& mesh, spatial::PodArray<spatial::TrackingRecord*>& newEdges);
// Builds the half-edge mesh of `areas` (and of their sub-areas, which replace them): edges,
// twins, open-boundary twins and one vertex per corner.
void ImportAreasIntoMesh(spatial::HalfEdgeMesh& mesh, const AreaList& areas);
// When the only sub-area left in `area` is a plain one (traversal class 1, no exclusion bits)
// with the same outline, folds it back into the area: the area takes its centre, edges
// (links, corners, kinds; with `copyCosts` also the edge costs), region and normal vertex, and
// the sub-area list is freed. An outline that only differs by a split boundary (one kind-1
// edge in the area against an unlinked run of them in the sub-area) also qualifies.
void CollapseLoneSubArea(area::Area& area, bool copyCosts);

// Carves `obstacle` into (or, with `removing`, back out of) the areas of `layer` under it
// (graph `skip` excluded): the areas are rebuilt as a mesh, cut, and their sub-areas, islands,
// custom links and obstacle lists are brought up to date; the obstacle's carved-layer bit
// follows. Returns 0 when the areas were re-carved, 1 when the carve left them as they were,
// 2 when it failed.
// Carves the obstacle back out of every plan layer it is carved into, then (when all of them
// succeeded) unlinks it from the space's obstacle table and deletes it. An obstacle with an
// id outside 1..0xFFF is reported and left alone.
void DestroyObstacle(area::PlanLayerTable& planner, Obstacle* obstacle);
// API entry: records the call for replay and destroys the obstacle (null: no-op).
// NOTE: with profiling enabled the original also times the call into a profiler slot.
void DestroyObstacleApi(Obstacle* obstacle);
int32_t CarveObstacleIntoLayer(area::PlanLayerTable& planner, Obstacle& obstacle, spatial::SpaceGraphs& layer,
                               bool removing, const spatial::Graph* skip);

}  // namespace navpower::obstacles
