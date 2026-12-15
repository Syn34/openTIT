// NavPower functions ported in round 26.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavSpatial.h"
#include "middleware/navpower/NavSmall.h"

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
// Per-mover path/route state of the agent (0x118 bytes, built by the agent constructor).
// NOTE: purpose of most fields unknown; stamps start at the "stale" value so the first
// update refreshes them, vectors at the default vector.
struct RouteStateSpec {  // 8 words copied to +0x14
    uint32_t words[8];
};
struct RouteState {
    uint32_t stamp_0;
    void* space_4;
    const void* graphs_8;  // space->+0xBC->+4 (plan-layer table)
    int32_t field_C;
    uint32_t stamp_10;
    RouteStateSpec spec_14;
    uint32_t stamp_34;
    uint8_t flags_38[3];
    uint8_t pad_3B;
    uint32_t stamp_3C;
    small::Vec3 vector_40;
    uint32_t field_4C;
    uint32_t stamp_50;
    small::Vec3 vector_54;
    uint32_t field_60;
    uint32_t stamp_64;
    small::Vec3 vector_68;
    uint32_t field_74;
    uint32_t stamp_78, stamp_7C, stamp_80;
    small::Vec3 vector_84;
    uint32_t field_90;
    uint32_t stamp_94;
    spatial::PodArray<uint32_t> list_98, list_A8, list_B8, list_C8;
    uint32_t stamp_D8;
    spatial::PodArray<uint32_t> list_DC;
    uint32_t field_EC;
    spatial::PodArray<uint32_t> list_F0;
    uint32_t field_100;
    int32_t mode_104;
    float value_108;
    uint8_t flag_10C, flag_10D;

    RouteState(void* space, const void* graphs, int32_t field, const RouteStateSpec& spec, const uint8_t flags[3]);
};
extern float g_routeStateDefault;  // NOTE: 0x011AD338 (word after g_staleTargetStamp)

// Movers created so far (NOTE: system->+8->+0x10->+0x24).
extern int32_t g_moversAdded;

}  // namespace navpower::r26
