#include "middleware/navpower/NavRound26.h"

#include <cmath>

#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound23.h"

namespace navpower::r26 {

int32_t g_moversAdded = 0;
float g_routeStateDefault = 0.0f;

// @func 0x00644878 RouteState::RouteState
RouteState::RouteState(void* space, const void* graphs, int32_t field, const RouteStateSpec& spec, const uint8_t flags[3]) {
    const uint32_t stale = r23::g_staleTargetStamp;
    const small::Vec3 def = small::g_defaultVector;
    stamp_0 = stamp_10 = stamp_34 = stamp_3C = stamp_50 = stamp_64 = stale;
    stamp_78 = stamp_7C = stamp_80 = stamp_94 = stamp_D8 = stale;
    space_4 = space;
    graphs_8 = graphs;
    field_C = field;
    spec_14 = spec;
    for (int i = 0; i < 3; ++i) flags_38[i] = flags[i];
    pad_3B = 0;
    vector_40 = vector_54 = vector_68 = vector_84 = def;
    field_4C = field_60 = field_74 = field_90 = 0;
    for (auto* list : {&list_98, &list_A8, &list_B8, &list_C8, &list_DC, &list_F0}) {
        *list = {};
        list->category = r13::g_wordArrayCategory;
    }
    field_EC = field_100 = 0;
    mode_104 = 2;
    value_108 = g_routeStateDefault;
    flag_10C = flag_10D = 0;
}

// @func 0x00685C08 MoverGroup::AddMover
void MoverGroup::AddMover(Mover* mover) {
    members_8.PushBack(mover);
    MoverBucket& a = buckets_20->buckets[0];
    MoverBucket& b = buckets_20->buckets[1];
    (a.movers.count > b.movers.count ? b : a).movers.PushBack(mover);
    ++g_moversAdded;
}

// @func 0x006C066C CornerToWorld
void CornerToWorld(WorldCorner* out, const LocalCorner& in, const navpower::Space& space) {
    out->position_0 = small3::TransformPoint(space.toWorld_3C, in.position_0);
    out->flag_C = in.flag_C;
    out->kind_10 = (in.kind_10 == 1 || in.kind_10 == 2) ? in.kind_10 : 0;
    refs::ObjectWithBlock* link = in.link_14 ? in.link_14->object_30 : nullptr;
    out->link_14.SetObject(link);
    if (link) out->oneWayLink_20 = ((in.link_14->flags_2C >> 27) & 3) == 1;
    out->area_18.Set(&space, in.area_18);
}

// @func 0x00644BB8 AppendCorner
void AppendCorner(const PathPoint& point, float* distance, const small::Vec3& start,
                  const spatial::PodArray<spaces::Trackable*>& stepAreas,
                  const spatial::PodArray<PathStepLink>& stepLinks, spatial::PodArray<LocalCorner>& out) {
    LocalCorner corner{};
    corner.position_0 = point.position_0;
    corner.flag_C = point.type_1C == 4;
    corner.kind_10 = point.type_1C == 2 ? 1 : (point.type_1C == 3 ? 2 : 0);
    const CornerLink* const* link = stepLinks.data[point.step_18].link_28;
    corner.link_14 = link ? *link : nullptr;
    corner.area_18 = stepAreas.data[point.step_18];
    out.PushBack(corner);
    auto length = [](const small::Vec3& a, const small::Vec3& b) {
        const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    if (out.count == 1) *distance += length(out.data[0].position_0, start);
    else *distance += length(out.data[out.count - 1].position_0, out.data[out.count - 2].position_0);
}

}  // namespace navpower::r26
