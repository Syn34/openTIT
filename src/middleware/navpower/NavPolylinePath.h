// NavPower polyline paths: a client-owned copy of a planned path as a list of legs (walk
// across an area / take a custom link), in world space, holding weak references to the
// areas and counted references to the links it uses.
// NOTE: original names come from the replay log ("CreatePolylinePath", "DestroyPolylinePath",
// "pathID"); the leg names describe the role.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower { struct Space; }

namespace navpower::paths {

using small::Vec3;

enum LegKind : uint32_t { kLegArea = 0, kLegLink = 1 };

// One leg as the planner produces it (space local, 0x24 bytes).
struct PathLegSpec {
    uint32_t kind_0;             // LegKind
    Vec3 start_4;
    Vec3 end_10;
    const area::Area* area_1C;   // area walked across (kLegArea)
    r23::LinkType* link_20;      // custom link taken (kLegLink)
};

// One leg of a polyline path (world space, 0x40 bytes).
struct PathLeg {
    Space* space_0;
    uint32_t kind_4;             // LegKind
    Vec3 start_8;
    Vec3 end_14;
    Vec3 up_20;                  // the area's normal (the system reference vector without an area)
    uint32_t pad_2C;
    uint64_t userData_30;        // the area's include bits / the link's user data
    r23::WeakProxy* area_38;     // weak, path-held (HoldPathArea)
    refs::RefBlock* link_3C;     // counted
};

// Leg lists keep their references: copies hold the area and the link again.
void ReservePathLegs(spatial::PodArray<PathLeg>& list, int32_t capacity);
void PushPathLeg(spatial::PodArray<PathLeg>& list, const PathLeg& leg);

// The polyline path object (vtable 0x00F2C160, 0x20 bytes). Client handles reach it through
// its reference block (DetachingHolder base, +4); it counts itself in its space's planner
// module (PlanLayerTable::livePaths_A4).
class PolylinePath : public refs::DetachingHolder {
public:
    PolylinePath(Space* space, uint32_t replayId, const spatial::PodArray<PathLegSpec>& legs);
    ~PolylinePath() override;

    Space* space_8;
    spatial::PodArray<PathLeg> legs_C;
    uint32_t replayId_1C;
};

// Turns the corners of a path through `areas` into legs: corner i -> i+1 is a link leg when
// corner i is a link corner, otherwise an area leg (the area of corner i+1). Unless
// `options[2]` is set, the path starts at `from`: with a separate first leg on the first area
// when `from` is off the first corner, otherwise by moving the first leg's start there.
void BuildPathLegs(const Vec3& from, const Vec3& to, spatial::PodArray<const area::Area*>& areas,
                   const replay::PathSpec& spec, const uint8_t options[3], int32_t maxCount,
                   spatial::PodArray<PathLegSpec>& out);

}  // namespace navpower::paths

namespace navpower::refs {
// A new reference block that owns `object` (deleted with the last reference); the slot
// holds the only reference.
RefPtr NewOwningRef(ObjectWithBlock* object);
}  // namespace navpower::refs

namespace navpower::spaces { struct AreaRef; }
namespace navpower::replay { struct PathCreationOptions; }

namespace navpower::paths {

// Plans the area chain from `startArea` to `goalArea` in plan layer `layer` (positions
// space local, clamped onto their areas) and turns it into legs; `out` stays empty when no
// chain is found.
void PlanLegsBetweenAreas(spatial::SpaceGraphs& layer, const area::Area* startArea, const Vec3& startPos,
                          const area::Area* goalArea, const Vec3& goalPos, const replay::PathSpec& spec,
                          const uint8_t options[3], spatial::PodArray<PathLegSpec>& out);

// Creates a polyline path between two areas of one space (world positions); null (with an
// error report) for an invalid start or goal area or an unreachable goal.
PolylinePath* CreatePolylinePathBetweenAreas(const spaces::AreaRef& startArea, const Vec3* startPos,
                                             const spaces::AreaRef& goalArea, const Vec3* goalPos,
                                             const replay::PathSpec* spec,
                                             const replay::PathCreationOptions* options);

// Creates a polyline path from the area closest to `startPos` (on `startArea` / in plan layer
// `layer` of `space`) to the area closest to `goalPos` reachable from there.
PolylinePath* CreatePolylinePathFromArea(const spaces::AreaRef& startArea, const Vec3* startPos, const Vec3* goalPos,
                                         const replay::PathSpec* spec, const replay::PathCreationOptions* options);
PolylinePath* CreatePolylinePath(const small3::SharedRef& space, const Vec3* startPos, const Vec3* goalPos,
                                 uint32_t layer, const replay::PathSpec* spec,
                                 const replay::PathCreationOptions* options);

}  // namespace navpower::paths

namespace navpower::api {
refs::RefPtr CreatePolylinePathFromArea(const spaces::AreaRef& startArea, const small::Vec3* startPos,
                                        const small::Vec3* goalPos, const replay::PathSpec* spec,
                                        const replay::PathCreationOptions* options);
refs::RefPtr CreatePolylinePath(const small3::SharedRef& space, const small::Vec3* startPos,
                                const small::Vec3* goalPos, uint32_t layer, const replay::PathSpec* spec,
                                const replay::PathCreationOptions* options);
// Client API: the same, returned as an owning handle (the path dies with the last handle).
refs::RefPtr CreatePolylinePathBetweenAreas(const spaces::AreaRef& startArea, const small::Vec3* startPos,
                                            const spaces::AreaRef& goalArea, const small::Vec3* goalPos,
                                            const replay::PathSpec* spec,
                                            const replay::PathCreationOptions* options);
}  // namespace navpower::api
