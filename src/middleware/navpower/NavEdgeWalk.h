// NavPower area walks: visit stamps and stepping a walk across area edges.
//
// Area searches mark the areas they have seen with a 16-bit "visit stamp" kept in the low
// half of Area::ids_30. Each search takes a fresh stamp; when the counter would overflow,
// every stamp in every space is cleared and the counter restarts at 1.
// NOTE: original names are not in the binary; names describe the role.
#pragma once

#include <cstdint>
#include <cstdio>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavArray.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::edgewalk {

using area::Area;
using small::Vec3;

// Registry of every space's layer table, with the stamp counter.
// NOTE: reached as system(0x011AD9B8)->+8->+4.
struct StampRegistry {
    uint32_t pad_0;
    const area::PlanLayerTable** tables_4;
    int32_t tableCount_8;
    uint8_t pad_C[0x14 - 0xC];
    uint8_t customPlanner_14;  // PlanAreaPath asks the link listener first
    uint8_t pad_15[3];
    uint32_t stamp_18;
    uint8_t stampTaken_1C;
    uint8_t pad_1D[0x3C - 0x1D];
    std::FILE* pathLog_3C;  // optional path-planner trace log (null: off)
};
StampRegistry* CurrentStampRegistry();

// Clears the visit stamp of every area (static, dynamic and their sub-areas) of every
// graph of one plan layer.
void ClearVisitStamps(const area::PlanLayer& layer);
// Hands out a fresh visit stamp (registry->stamp_18) and marks it taken; *out receives the
// registry so the caller can read the stamp.
void AcquireVisitStamp(StampRegistry** out);
// Same counter step on a registry the caller already holds (no "taken" mark).
void AdvanceVisitStamp(StampRegistry* const* holder);
// Collects the search path from `start` back to `goal` through the searchParent_C links
// (start first). Every area on the way must carry `stamp`, and the walk gives up after
// 10000 areas; on failure `out` is emptied and its storage released.
void TraceSearchPath(const Area* goal, const Area* start, uint16_t stamp, HeapArray<const Area*>* out);

inline uint16_t VisitStamp(const Area& a) { return static_cast<uint16_t>(a.ids_30); }
inline void SetVisitStamp(Area& a, uint16_t s) { a.ids_30 = (a.ids_30 & 0xFFFF0000u) | s; }

// True when a walk may leave an area for `next` under `filter`: restricted areas
// (inclusion bits not matching, or excluded dynamic areas) are only entered when the walk
// is already inside such an area.
bool CanEnter(const Area& from, const Area& next, const spatial::AreaFilter& filter);

// State of a walk along a plane cut through the area mesh.
struct PlaneWalk {
    Vec3 position_0;     // last point reached
    const Area* area_C;  // area holding position_0
    uint8_t done_10;
    uint8_t pad_11[3];
    int32_t edge_14;     // edge crossed last (-1 when the length ran out)
    float travelled_18;
};
struct Plane {
    Vec3 normal;
    float offset;
};

// One step: leaves `area` through the edge the plane crosses going from its positive to
// its negative side, moving into the neighbour unless it is a wall, already stamped with
// `stamp`, or not enterable. Stops (returns true, walk.done_10 set) on a wall, when no
// edge crosses, or when the travelled length would exceed `maxLength` (the end point is
// then clamped to that length). *nextArea receives the area to continue from.
bool StepAcrossPlane(const Area* area, const Plane& plane, uint16_t stamp,
                     const spatial::AreaFilter& filter, PlaneWalk& walk, const Area** nextArea,
                     float maxLength);

// One leg of a recorded walk (0x24 bytes).
struct WalkRecord {
    uint32_t field_0;  // always 0 here
    Vec3 from_4;
    Vec3 to_10;
    const Area* area_1C;  // area the leg ran through
    uint32_t field_20;    // always 0 here
};

// Walks from `start` (projected onto `area`) along the surface in direction `direction`,
// keeping to the vertical plane through the start that contains the direction, until a
// wall, a dead end or `maxLength`. When `records` is given every leg is appended to it.
// `walk` receives the end state. Uses a fresh visit stamp so no area is entered twice.
void WalkStraight(const Area* area, const Vec3& start, const Vec3& direction,
                  const spatial::AreaFilter& filter, PlaneWalk& walk,
                  spatial::PodArray<WalkRecord>* records, float maxLength);
// Walk that follows the surface (direction re-projected onto each area).
void WalkAlongSurface(const Area* area, const Vec3& start, const Vec3& direction,
                      const spatial::AreaFilter& filter, PlaneWalk& walk,
                      spatial::PodArray<WalkRecord>* records, float maxLength);

// An edge of an area (edge i runs from corner i to corner i + 1).
struct EdgeRef {
    const Area* area;
    int32_t edge;
};
// True when `edge` is less aligned with `direction` than `bestAlignment` (outward normal
// cross(up, edge) dotted with the direction) and passes within `maxDistance` of `point`.
bool IsBetterExitEdge(const Vec3& point, const Vec3& direction, const Vec3& up,
                      const EdgeRef& edge, float bestAlignment, float maxDistance);
// When `edge` faces along `direction`, switches to the next or previous edge if that one is
// less aligned and at most as far from `point` as `exitPoint`.
void PreferNeighbouringExitEdge(const Vec3& point, const Vec3& direction, const Vec3& up,
                                const Vec3& exitPoint, EdgeRef& edge);
// Moves `position` by `displacement` (both projected onto the area plane with `normal`).
// Returns true when the move leaves the area: `exit` names the edge and `endPoint` the
// crossing. Otherwise `endPoint` is where the move ends inside the area.
bool FindExitEdge(const Vec3& position, const Vec3& displacement, const Area* area,
                  const Vec3& normal, Vec3& endPoint, EdgeRef& exit);

// Breadth-first corridor search (16-entry ring queue, as in the original; it silently
// overwrites when more than 16 areas are pending).
struct AreaQueue {
    static constexpr int kSize = 16;
    const Area* entries[kSize];
    int read = 0;
    int write = 0;
    bool Empty() const { return read == write; }
    void Push(const Area* a) {
        entries[write] = a;
        write = (write + 1) % kSize;
    }
    const Area* Pop() {
        const Area* a = entries[read];
        read = (read + 1) % kSize;
        return a;
    }
};
// Queues every unvisited, enterable neighbour of `area` whose shared edge overlaps the slab
// |plane distance| < halfWidth, recording `area` as its search parent and stamping it.
// Stops early once an edge spans the slab completely.
void QueueCorridorNeighbours(const Area* area, const Plane& plane, uint16_t stamp,
                             const spatial::AreaFilter& filter, float halfWidth, AreaQueue& queue);
// Searches for a chain of areas from `startArea` to `goalArea` that stays within the thin
// vertical slab containing the segment from -> to. On success `path` (optional) receives the
// areas from start to goal.
bool FindCorridorPath(const Vec3& from, const Area* startArea, const Vec3& to,
                      const Area* goalArea, const spatial::AreaFilter& filter,
                      spatial::PodArray<const Area*>* path);
}  // namespace navpower::edgewalk
namespace navpower::r13 { struct CopiedWordArray; }
namespace navpower::edgewalk {
// FindCorridorPath into a scratch list (room for 20 areas); on success the area chain is
// returned as a new word array (allocated under r23::g_corridorRecordCategory), else null.
r13::CopiedWordArray* FindCorridorPathCopy(const Vec3& from, const Area* startArea, const Vec3& to,
                                           const Area* goalArea, const spatial::AreaFilter& filter);

// Walk mode selector: mode 1 = straight cut, anything else follows the surface.
struct WalkMode {
    int32_t mode_0;
};
void Walk(const Area* area, const Vec3& start, const Vec3& direction, uint32_t unused,
          const spatial::AreaFilter& filter, const WalkMode& mode, PlaneWalk& walk,
          spatial::PodArray<WalkRecord>* records, float maxLength);

// Flood fill from `area` (which must itself pass `filter`) through enterable neighbours,
// looking for the nearest wall within `maxDistance` of `point`: an edge without a
// neighbour, or into an area the filter rejects. Returns true when there is none; otherwise
// `wallPoint` receives the nearest point on such an edge. False as well when `area` is
// null or rejected.
bool FindNearestWall(const Area* area, const Vec3& point, const spatial::AreaFilter& filter, Vec3& wallPoint,
                     float maxDistance);

// Walks from `start` (clamped onto `area`) in the vertical plane through `direction` (the
// plane holds the system up vector), area by area, until a wall, an area visited already, an
// area the filter blocks (only when leaving an unblocked one) or `maxLength` of horizontal
// distance. `records` (optional) is reset and receives every leg.
void WalkWithinVerticalPlane(const Area* area, const Vec3& start, const Vec3& direction,
                             const spatial::AreaFilter& filter, PlaneWalk& walk,
                             spatial::PodArray<WalkRecord>* records, float maxLength);

// Drops from `areas` (keeping the order) every area carrying visit stamp `stamp`.
void RemoveVisitedAreas(uint16_t stamp, HeapArray<const Area*>& areas);

}  // namespace navpower::edgewalk
