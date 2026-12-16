#include "middleware/navpower/NavRound26.h"

#include <cmath>

#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound23.h"

namespace navpower::r26 {

int32_t g_moversAdded = 0;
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
void AppendCorner(const r23::PathMarker& marker, float* distance, const small::Vec3& start,
                  const spatial::PodArray<const area::Area*>& areas, const spatial::PodArray<r23::PathStep>& steps,
                  spatial::PodArray<LocalCorner>& out) {
    LocalCorner corner{};
    corner.position_0 = marker.point_0;
    corner.flag_C = marker.word_1C == r23::kMarkerEnd;
    corner.kind_10 = marker.word_1C == r23::kMarkerLinkEntry ? 1 : (marker.word_1C == r23::kMarkerLinkExit ? 2 : 0);
    const refs::RefBlock* link = steps.data[marker.step_18].link_28;
    corner.link_14 = link ? reinterpret_cast<const CornerLink*>(link->object_0) : nullptr;
    corner.area_18 = reinterpret_cast<spaces::Trackable*>(const_cast<area::Area*>(areas.data[marker.step_18]));
    out.PushBack(corner);
    auto length = [](const small::Vec3& a, const small::Vec3& b) {
        const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    if (out.count == 1) *distance += length(out.data[0].position_0, start);
    else *distance += length(out.data[out.count - 1].position_0, out.data[out.count - 2].position_0);
}

}  // namespace navpower::r26
