// NavPower functions ported in round 26.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavSpace.h"

namespace navpower { struct Mover; }
namespace navpower::r23 { struct PathMarker; struct PathStep; }

namespace navpower::r26 {

// Movers registered with a mover group: every member, plus two buckets that the members
// are spread over (a new member joins the smaller one).
// NOTE: reached from the Mover constructor as agent->+0xBC->+0x10.

struct LocalCorner {
    small::Vec3 position_0;
    uint8_t flag_C;
    int32_t kind_10;                // 1 and 2 are link corners
    const r23::LinkHalf* link_14;
    spaces::Trackable* area_18;
};
struct WorldCorner {
    small::Vec3 position_0;
    uint8_t flag_C;
    int32_t kind_10;
    refs::RefPtr link_14{nullptr};
    spaces::AreaRef area_18;
    bool oneWayLink_20 = false;
};
// Appends path marker `marker` as a corner (its area from the path's area chain, its link
// from the marker's step) and adds the length of the new leg (from `start` for the first
// corner) to *distance.
void AppendCorner(const r23::PathMarker& marker, float* distance, const small::Vec3& start,
                  const spatial::PodArray<const area::Area*>& areas, const spatial::PodArray<r23::PathStep>& steps,
                  spatial::PodArray<LocalCorner>& out);

// Converts a corner of `space` to world space for the client.
void CornerToWorld(WorldCorner* out, const LocalCorner& in, const navpower::Space& space);

}  // namespace navpower::r26
