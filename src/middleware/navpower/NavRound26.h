// NavPower functions ported in round 26.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavSpace.h"

namespace navpower { struct Mover; }

namespace navpower::r26 {

// Movers registered with a mover group: every member, plus two buckets that the members
// are spread over (a new member joins the smaller one).
// NOTE: reached from the Mover constructor as agent->+0xBC->+0x10.
struct MoverBucket {
    spatial::PodArray<Mover*> movers;
    uint32_t field_10;
};
struct MoverBuckets {
    uint32_t field_0;
    MoverBucket buckets[2];  // +0x04, +0x18
};
struct MoverGroup {
    uint32_t field_0, field_4;
    spatial::PodArray<Mover*> members_8;
    uint8_t pad_18[0x20 - 0x18];
    MoverBuckets* buckets_20;
    void AddMover(Mover* mover);
};
// Movers created so far (NOTE: system->+8->+0x10->+0x24).
extern int32_t g_moversAdded;

// Path corners as the planner reports them (space local) and as the client gets them
// (world space, with counted references to the link and the area).
struct CornerLink {  // custom link crossed at a corner
    uint8_t pad_0[0x2C];
    uint32_t flags_2C;              // bits 27..28: link direction mode (1 = one way)
    refs::ObjectWithBlock* object_30;
};
struct LocalCorner {
    small::Vec3 position_0;
    uint8_t flag_C;
    int32_t kind_10;                // 1 and 2 are link corners
    const CornerLink* link_14;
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
// A point of a planned path (planner output) and the per-step link record it indexes.
struct PathPoint {
    small::Vec3 position_0;
    uint8_t pad_C[0x18 - 0xC];
    int32_t step_18;     // index into the step arrays
    int32_t type_1C;     // 2 / 3: link entry / exit, 4: flagged corner
};
struct PathStepLink {    // 0x48 bytes
    uint8_t pad_0[0x28];
    const CornerLink* const* link_28;  // weak reference to the link crossed (or null)
    uint8_t pad_2C[0x48 - 0x2C];
};
// Appends `point` as a corner (area and link from its step) and adds the length of the new
// leg (from `start` for the first corner) to *distance.
void AppendCorner(const PathPoint& point, float* distance, const small::Vec3& start,
                  const spatial::PodArray<spaces::Trackable*>& stepAreas,
                  const spatial::PodArray<PathStepLink>& stepLinks, spatial::PodArray<LocalCorner>& out);

// Converts a corner of `space` to world space for the client.
void CornerToWorld(WorldCorner* out, const LocalCorner& in, const navpower::Space& space);

}  // namespace navpower::r26
