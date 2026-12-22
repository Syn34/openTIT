#include "middleware/navpower/NavSweepPrune.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <vector>

#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound8.h"
#include <utility>

namespace navpower::sap {

namespace {

// Removes `box` from `list` (unordered: the last entry takes its place).
void RemoveOverlap(spatial::PodArray<Box*>& list, const Box* box) {
    for (int32_t i = 0; i < list.count; ++i) {
        if (list.data[i] != box) continue;
        list.data[i] = list.data[list.count - 1];
        --list.count;
        return;
    }
}

// Whether two boxes overlap on `axis`, judged by the order of their endpoints in the list.
bool OverlapByOrder(const Box& a, const Box& b, int axis) {
    return a.Max(axis) >= b.Min(axis) && a.Min(axis) <= b.Max(axis);
}

// Whether two boxes overlap on `axis` by endpoint values.
bool OverlapByValue(const Box& a, const Box& b, int axis) {
    return a.Max(axis)->value >= b.Min(axis)->value && a.Min(axis)->value <= b.Max(axis)->value;
}

}  // namespace

// @func 0x0070A2D8 SwapEndpoints
void SwapEndpoints(Endpoint* lower, Endpoint* upper) {
    Box* a = lower->box;
    Box* b = upper->box;
    if (lower->IsMin() != upper->IsMin()) {
        const int axis = lower->Axis();
        const int other1 = axis == 0 ? 1 : 0;
        const int other2 = axis == 2 ? 1 : 2;
        if (OverlapByOrder(*a, *b, other1) && OverlapByOrder(*a, *b, other2)) {
            if (OverlapByValue(*a, *b, axis)) {
                a->overlaps_18.PushBack(b);
                b->overlaps_18.PushBack(a);
            } else {
                RemoveOverlap(a->overlaps_18, b);
                RemoveOverlap(b->overlaps_18, a);
            }
        }
    }
    const Endpoint was = *lower;
    *lower = *upper;
    *upper = was;
    a->ends[was.code] = upper;
    b->ends[lower->code] = lower;
}

// @func 0x0070A7FC UpdateBox
void UpdateBox(Axes& axes, Endpoint* const* ends, const float* bounds) {
    for (int axis = 0; axis < 3; ++axis) {
        spatial::PodArray<Endpoint>& list = axes.axis[axis];
        Endpoint* const first = list.data;
        Endpoint* const last = list.data + list.count - 1;
        Endpoint* minE = ends[axis * 2];
        Endpoint* maxE = ends[axis * 2 + 1];
        const float newMin = bounds[axis];
        const float newMax = bounds[axis + 3];
        const bool minDown = minE > first && newMin < (minE - 1)->value;
        const bool minUp = minE < last && newMin > (minE + 1)->value;
        const bool maxDown = maxE > first && newMax < (maxE - 1)->value;
        const bool maxUp = maxE < last && newMax > (maxE + 1)->value;
        minE->value = newMin;
        maxE->value = newMax;

        if (minDown)
            for (Endpoint* e = minE; e > first && (e - 1)->value > e->value; --e) SwapEndpoints(e - 1, e);
        if (maxUp) {
            Endpoint* const end = list.data + list.count - 1;
            for (Endpoint* e = maxE; e < end && (e + 1)->value < e->value; ++e) SwapEndpoints(e, e + 1);
        }
        if (minUp) {
            Endpoint* const end = list.data + list.count - 1;
            for (Endpoint* e = minE; e < end && (e + 1)->value < e->value; ++e) SwapEndpoints(e, e + 1);
        }
        if (maxDown)
            for (Endpoint* e = maxE; e > list.data && (e - 1)->value > e->value; --e) SwapEndpoints(e - 1, e);
    }
}

void Body::UpdateBroadphase() {
    const small::Vec3& p = position_10;
    const float r = radius_4C;
    const float bounds[6] = {p.x - r, p.y - r, p.z - r, p.x + r, p.y + r, p.z + r};
    UpdateBox(*axes_C, box_54->ends, bounds);
}

// @func 0x006CB930 Body::SetPosition
void Body::SetPosition(const small::Vec3& pos) {
    position_10 = pos;
    UpdateBroadphase();
}

// @func 0x006CD194 Body::Advance
void Body::Advance(const small::Vec3& velocity, float dt) {
    if (move_64) {
        move_64(user_6C, velocity, dt);
        return;
    }
    position_10 = {position_10.x + dt * velocity.x, position_10.y + dt * velocity.y, position_10.z + dt * velocity.z};
    UpdateBroadphase();
}

// @func 0x006CB2E0 SpaceNavigators::SpaceNavigators
SpaceNavigators::SpaceNavigators(Space* space) : space_4(space) {
    navigators_8.category = bodies_18.category = r8::g_quadCategory;
    broadphase_28 = static_cast<CrowdingBalancer*>(r8::Memory().Allocate(sizeof(CrowdingBalancer), r8::g_quadCategory));
    broadphase_28->Init();
    api::System().parts_8->Navigators()->spaces_4.PushBack(this);
}

// @func 0x006CB0C8 SpaceNavigators::~SpaceNavigators
// @func 0x006CAE98 SpaceNavigators::~SpaceNavigators  (deleting destructor)
SpaceNavigators::~SpaceNavigators() {
    auto& spaces = api::System().parts_8->Navigators()->spaces_4;
    for (int32_t i = 0; i < spaces.count; ++i) {
        if (spaces.data[i] != this) continue;
        for (int32_t j = i + 1; j < spaces.count; ++j) spaces.data[j - 1] = spaces.data[j];
        --spaces.count;
        break;
    }
    while (bodies_18.count > 0) {
        Body* body = bodies_18.data[--bodies_18.count];
        delete body;
    }
    if (broadphase_28) {
        broadphase_28->Destroy();
        r8::Memory().Free(broadphase_28);
    }
    broadphase_28 = nullptr;
    bodies_18.Release();
    navigators_8.Release();
}

void SpaceNavigators::operator delete(void* p) { r8::Memory().Free(p); }

// Same bookkeeping as RegistryA::Register / Unregister (0x006CAB48 / 0x006CA350).
void SpaceNavigators::RegisterBody(Body* body) {
    bodies_18.PushBack(body);
    ++small3::g_registeredA;
}
void SpaceNavigators::UnregisterBody(Body* body) {
    int32_t kept = 0;
    for (int32_t i = 0; i < bodies_18.count; ++i)
        if (bodies_18.data[i] != body) bodies_18.data[kept++] = bodies_18.data[i];
    bodies_18.count = kept;
    --small3::g_registeredA;
}

namespace {
SpaceNavigators* NavigatorModuleOf(Space* space) {
    return reinterpret_cast<SpaceNavigators*>(space->modules_BC.data[kNavigatorModule]);
}
}  // namespace

// @func 0x006CA5DC SpaceNavigators::UpdateVelocities
void SpaceNavigators::UpdateVelocities(float dt) {
    // (constraint solver over bodies_18 when dt != 0 and Navigators()->constraintSolver_2C:
    // not ported, see the header)
    for (int32_t i = 0; i < navigators_8.count; ++i) navigators_8.data[i]->UpdateVelocity(dt);
}

// @func 0x006CCB50 SpaceNavigators::DrawBodies
void SpaceNavigators::DrawBodies() const {
    const Axes& axes = *broadphase_28->axes_0;
    const small3::Mat44& frame = space_4->toWorld_3C;
    if (api::System().parts_8->Navigators()->featureFlags_30[3]) {
        small3::Mat44 placement = r23::AxisFrame(small2::GetCurrentContextWord());
        // Each box has one x-min endpoint on axis list 0: visit every body once.
        const spatial::PodArray<Endpoint>& list = axes.axis[0];
        for (int32_t i = 0; i < list.count; ++i) {
            if (!list.data[i].IsMin()) continue;
            const Body& body = *list.data[i].box->owner_28;
            // NOTE: the original skips bodies whose client handle's word +4 is 1; the port's
            // handle is the owning mover, which draws its own radii.
            if (body.handle_58) continue;
            placement.m[3][0] = body.position_10.x;
            placement.m[3][1] = body.position_10.y;
            placement.m[3][2] = body.position_10.z;
            debugdraw::DrawRadiusCircles(frame, placement, body.radius_28, body.outerCushion_2C, body.innerCushion_30);
        }
    }
    if (debugdraw::g_drawBroadphaseBoxes) {
        // NOTE: the original hands the axis-0 endpoint list to DrawBoundBoxes (0x00708ED0),
        // which reads each endpoint as (value, box, code) and draws every box from its min
        // endpoint; drawn directly here.
        small3::Mat44 identity{};
        for (int k = 0; k < 4; ++k) identity.m[k][k] = 1.0f;
        const spatial::PodArray<Endpoint>& list = axes.axis[0];
        for (int32_t i = 0; i < list.count; ++i) {
            if (i > 0 && !list.data[i].IsMin()) continue;
            const Box& box = *list.data[i].box;
            const small3::Segment bounds{{box.ends[0]->value, box.ends[2]->value, box.ends[4]->value},
                                         {box.ends[1]->value, box.ends[3]->value, box.ends[5]->value}};
            debugdraw::DrawBox(frame, identity, bounds, debugdraw::g_radiusColours[1]);
        }
    }
}

// @func 0x006CBC48 Body::Body
// Creates a body at `position` with box half extent `radius`, adds its box to the space's
// broadphase, gives it the next serial number and registers it with the navigator module.
Body::Body(Space* space, const small::Vec3& position, const small::Vec3& velocity, const small::Vec3& extent,
           float radius, uint32_t identityFlags, uint32_t blockageFlags, const void* handle)
    : space_8(space),
      axes_C(nullptr),
      position_10(position),
      velocity_1C(velocity),
      radius_28(extent.x),
      outerCushion_2C(extent.y),
      innerCushion_30(extent.z),
      identityFlags_40(identityFlags),
      blockageFlags_44(blockageFlags),
      radius_48(radius),
      radius_4C(radius),
      handle_58(handle) {
    const float bounds[6] = {position.x - radius, position.y - radius, position.z - radius,
                             position.x + radius, position.y + radius, position.z + radius};
    SpaceNavigators* module = NavigatorModuleOf(space);
    axes_C = module->broadphase_28->axes_0;
    box_54 = AddBox(*axes_C, bounds, this);
    id_74 = api::System().parts_8->Navigators()->field_1C++;
    module->RegisterBody(this);
}

// @func 0x006CBDDC Body::~Body
// @func 0x006CBED0 Body::~Body  (deleting destructor)
// Leaves the broadphase and the navigator module and drops the area reference.
Body::~Body() {
    if (box_54) {
        RemoveBox(*axes_C, box_54);
        box_54 = nullptr;
    }
    NavigatorModuleOf(space_8)->UnregisterBody(this);
    if (area_50) {
        r23::ReleaseWeakProxy(area_50);
        area_50 = nullptr;
    }
}

small::Vec3 Body::Position() const {
    // NOTE: the same query as small3::PositionSource::Position (0x006CB61C).
    small::Vec3 out;
    if (position_68)
        position_68(&out, user_6C);
    else
        out = position_10;
    return out;
}

void Body::QueryState(uint32_t* out) const {
    // NOTE: the same query as small3::QueryHook::Query (0x006CB5B8).
    if (state_60)
        state_60(user_6C, out);
    else
        *out = 0;
}

// @func 0x006CCD8C Body::CollectOverlaps
void Body::CollectOverlaps(spatial::PodArray<Body*>& out, bool blockingOnly) const {
    const spatial::PodArray<Box*>& overlaps = box_54->overlaps_18;
    out.Reserve(overlaps.count);
    for (int32_t i = 0; i < overlaps.count; ++i) {
        Body* other = overlaps.data[i]->owner_28;
        if (blockingOnly && (identityFlags_40 & other->blockageFlags_44) == 0) continue;
        out.PushBack(other);
    }
}

// @func 0x006D3544 Contact::Init
void Contact::Init(Body* a, Body* b) {
    for (auto [side, body] : {std::pair{&a_0, a}, std::pair{&b_28, b}}) {
        side->body_0 = body;
        side->radius_4 = body->radius_28;
        side->state_8 = 2;
        side->position_1C = body->Position();
        body->QueryState(&side->state_8);
        side->weight_18 = 0;
    }
    const bool aPushed = (a->identityFlags_40 & b->blockageFlags_44) != 0;
    const bool bPushed = (b->identityFlags_40 & a->blockageFlags_44) != 0;
    const bool aActive = a_0.state_8 != 0;
    const bool bActive = b_28.state_8 != 0;
    if (!aActive) {
        b_28.weight_18 = bActive && bPushed ? 1.0f : 0.0f;
        return;
    }
    if (!bActive || (aPushed && !bPushed)) {
        a_0.weight_18 = 1.0f;
        b_28.weight_18 = 0;
        return;
    }
    if (!aPushed) {
        if (bPushed) b_28.weight_18 = 1.0f;
        return;
    }
    a_0.weight_18 = b->bulk_34 / (b->bulk_34 + a->bulk_34);
    b_28.weight_18 = 1.0f - a_0.weight_18;
}

// @func 0x006D33E4 ApplyLeash
void ApplyLeash(ContactSide& side, float maxDistance) {
    Body* body = side.body_0;
    if (!body) return;
    const small::Vec3 p = body->Position();
    const small::Vec3 d{side.position_1C.x - p.x, side.position_1C.y - p.y, side.position_1C.z - p.z};
    const float dist2 = d.x * d.x + d.y * d.y + d.z * d.z;
    if (!(maxDistance * maxDistance < dist2)) return;
    const float dist = std::sqrt(dist2);
    const float f = (dist - maxDistance) / dist;
    body->Advance({d.x * f, d.y * f, d.z * f}, 1.0f);
}

}  // namespace navpower::sap

namespace navpower::sap {

// @func 0x00708538 InsertEndpoints
void InsertEndpoints(Axes& axes, int axis, int32_t minPos, int32_t maxPos) {
    spatial::PodArray<Endpoint>& list = axes.axis[axis];
    Endpoint* data = list.data;
    const int32_t n = list.count;
    const Endpoint minEnd = data[n - 2];
    const Endpoint maxEnd = data[n - 1];
    auto place = [data](int32_t index, const Endpoint& e) {
        data[index] = e;
        e.box->ends[e.code] = &data[index];
    };
    // Entries at or after the max's place move up by two, those between the two places by one.
    for (int32_t i = n - 1; i > maxPos; --i) place(i, data[i - 2]);
    for (int32_t i = maxPos - 1; i > minPos; --i) place(i, data[i - 1]);
    place(minPos, minEnd);
    place(maxPos, maxEnd);
}

}  // namespace navpower::sap

namespace navpower::sap {

}  // namespace navpower::sap
namespace navpower::nbody {
extern const uint8_t kTypeIds[3];  // NavStaticTUs.cpp: "NBody", "NBody endpts", "NBody pairs"
}  // namespace navpower::nbody
namespace navpower::sap {
namespace {
uint32_t BoxCategory() { return nbody::kTypeIds[0]; }
uint32_t OverlapCategory() { return nbody::kTypeIds[2]; }
}  // namespace

namespace {

// Index of the last endpoint of `list` at or below `value` (-1 when the first one is
// already at or above it).
int32_t LastAtOrBelow(const spatial::PodArray<Endpoint>& list, float value) {
    if (list.count == 0 || list.data[0].value >= value) return -1;
    const Endpoint* begin = list.data;
    const Endpoint* above =
        std::upper_bound(begin, begin + list.count, value, [](float v, const Endpoint& e) { return v < e.value; });
    return static_cast<int32_t>(above - begin) - 1;
}

}  // namespace

// @func 0x007093DC FindOverlappingBoxes
// Appends every tracked box whose extent overlaps `bounds` (min xyz, max xyz) on all three
// axes. The positions of the query bounds are located on each axis by binary search; the
// candidates are then read off one axis (rotating between calls), scanning from whichever
// end is shorter.
void FindOverlappingBoxes(const Axes& axes, const float* bounds, spatial::PodArray<Box*>& out) {
    int32_t below[3];  // last endpoint before the query min
    int32_t upTo[3];   // last endpoint not past the query max
    for (int a = 0; a < 3; ++a) {
        below[a] = LastAtOrBelow(axes.axis[a], bounds[a]);
        upTo[a] = LastAtOrBelow(axes.axis[a], bounds[a + 3]);
    }
    auto index = [&axes](const Endpoint* e, int a) { return static_cast<int32_t>(e - axes.axis[a].data); };
    auto overlapsOn = [&](const Box& b, int a) {
        return index(b.Min(a), a) <= upTo[a] && index(b.Max(a), a) > below[a];
    };

    const int axis = static_cast<int>((small2::GetCurrentContextWord() % 3 + 1) % 3);
    const spatial::PodArray<Endpoint>& list = axes.axis[axis];
    if (upTo[axis] < 0 || list.count - 1 <= below[axis]) return;
    out.Reserve(40);
    const int other1 = axis == 0 ? 1 : 0;
    const int other2 = axis == 2 ? 1 : 2;
    auto consider = [&](const Box& b) {
        if (overlapsOn(b, other1) && overlapsOn(b, other2)) out.PushBack(const_cast<Box*>(&b));
    };
    if (upTo[axis] + 1 < list.count - 1 - below[axis]) {
        // Boxes starting before the query max whose end lies past the query min.
        for (int32_t i = 0; i <= upTo[axis]; ++i) {
            const Endpoint& e = list.data[i];
            if (e.IsMin() && index(e.box->Max(axis), axis) > below[axis]) consider(*e.box);
        }
    } else {
        // Boxes ending past the query min whose start lies before the query max.
        for (int32_t i = list.count - 1; i > below[axis]; --i) {
            const Endpoint& e = list.data[i];
            if (!e.IsMin() && index(e.box->Min(axis), axis) <= upTo[axis]) consider(*e.box);
        }
    }
}

// @func 0x00709A4C AddBox
// Starts tracking a box for `owner`: its overlaps are found first, then its six endpoints
// are appended to the axis lists (with a sentinel value that sorts last) and moved to their
// sorted places, and the box joins the overlap list of every box it overlaps.
Box* AddBox(Axes& axes, const float* bounds, Body* owner) {
    spatial::PodArray<Box*> overlaps;
    overlaps.category = OverlapCategory();
    FindOverlappingBoxes(axes, bounds, overlaps);

    Box* box = ::new (r8::Memory().Allocate(sizeof(Box), BoxCategory())) Box{};
    box->owner_28 = owner;
    box->overlaps_18.category = OverlapCategory();

    // NOTE: the sentinel is a runtime global in the original; any value above every
    // tracked coordinate works.
    constexpr float kSentinel = std::numeric_limits<float>::max();
    Endpoint* oldData[3];
    for (int a = 0; a < 3; ++a) oldData[a] = axes.axis[a].data;
    for (int32_t code = 0; code < 6; ++code) axes.axis[code / 2].PushBack(Endpoint{kSentinel, box, code});
    // A grown list moved its endpoints: refresh every box's back-pointers into it.
    for (int a = 0; a < 3; ++a) {
        spatial::PodArray<Endpoint>& list = axes.axis[a];
        if (list.data == oldData[a]) continue;
        for (int32_t i = 0; i < list.count; ++i) list.data[i].box->ends[list.data[i].code] = &list.data[i];
    }

    for (int a = 0; a < 3; ++a) {
        spatial::PodArray<Endpoint>& list = axes.axis[a];
        const int32_t minPos = LastAtOrBelow(list, bounds[a]) + 1;
        int32_t maxPos = LastAtOrBelow(list, bounds[a + 3]) + 2;  // the min goes in first
        if (maxPos <= minPos) maxPos = minPos + 1;
        InsertEndpoints(axes, a, minPos, maxPos);
        list.data[minPos].value = bounds[a];
        list.data[maxPos].value = bounds[a + 3];
    }

    std::swap(box->overlaps_18, overlaps);
    for (int32_t i = 0; i < box->overlaps_18.count; ++i) box->overlaps_18.data[i]->overlaps_18.PushBack(box);
    overlaps.Release();
    return box;
}


// @func 0x00708968 RemoveEndpoints
// Removes a box's min (index `minPos`) and max (index `maxPos`) endpoints from axis list
// `axis`, closing the gaps and fixing the back-pointers of every moved endpoint.
void RemoveEndpoints(Axes& axes, int axis, int32_t minPos, int32_t maxPos) {
    spatial::PodArray<Endpoint>& list = axes.axis[axis];
    Endpoint* data = list.data;
    if (list.count > 2) {
        auto place = [data](int32_t index, const Endpoint& e) {
            data[index] = e;
            e.box->ends[e.code] = &data[index];
        };
        for (int32_t i = minPos; i < maxPos - 1; ++i) place(i, data[i + 1]);
        for (int32_t i = maxPos - 1; i < list.count - 2; ++i) place(i, data[i + 2]);
    }
    list.count -= 2;
}

// @func 0x00709108 RemoveBox
// Stops tracking `box`: it leaves the overlap list of every box it overlapped, its
// endpoints leave the axis lists, and it is freed.
void RemoveBox(Axes& axes, Box* box) {
    if (!box) return;
    for (int32_t i = 0; i < box->overlaps_18.count; ++i) RemoveOverlap(box->overlaps_18.data[i]->overlaps_18, box);
    for (int a = 0; a < 3; ++a) {
        const Endpoint* first = axes.axis[a].data;
        RemoveEndpoints(axes, a, static_cast<int32_t>(box->Min(a) - first), static_cast<int32_t>(box->Max(a) - first));
    }
    box->overlaps_18.Release();
    r8::Memory().Free(box);
}
}  // namespace navpower::sap

namespace navpower::api {

// @func 0x006CB548 NavigatorSettings::AttachToSpace
void NavigatorSettings::AttachToSpace(navpower::Space* space) {
    void* mem = r8::Memory().Allocate(sizeof(sap::SpaceNavigators), r8::g_quadCategory);
    auto* navigators = ::new (mem) sap::SpaceNavigators(space);
    // NOTE: the slot array holds the module through its common virtual-destructor base;
    // SpaceNavigators is not modelled as a SpaceModule subclass.
    space->modules_BC.data[kNavigatorModule] = reinterpret_cast<navpower::SpaceModule*>(navigators);
}

}  // namespace navpower::api

namespace navpower::sap {
// @func 0x006CD274 RelieveCrowding
void RelieveCrowding(int32_t maxCount, Body* body) {
    spatial::PodArray<Body*> cluster;
    cluster.category = 2;  // NOTE: allocation category 2, as in the original
    body->CollectOverlaps(cluster, true);
    cluster.PushBack(body);
    if (cluster.count > maxCount) {
        auto extent = [](const Body* b) { return b->radius_28 + b->outerCushion_2C + b->innerCushion_30; };
        Body* loosest = nullptr;
        float slack = 0.0f;
        for (int32_t i = 0; i < cluster.count; ++i) {
            const float s = cluster.data[i]->radius_4C - extent(cluster.data[i]);
            if (s > slack) {
                slack = s;
                loosest = cluster.data[i];
            }
        }
        if (loosest) loosest->radius_4C = std::max(extent(loosest), loosest->radius_4C - loosest->radius_48 / 10.0f);
    }
    cluster.Release();
}
namespace {
// The boxes of an axis list (each once, through its min endpoint) passing `keep`.
// NOTE: as in the original the list's first endpoint is taken whatever its kind.
template <typename Keep>
std::vector<Box*> SelectBoxes(const spatial::PodArray<Endpoint>& axis, Keep keep) {
    std::vector<Box*> boxes;
    for (int32_t i = 0; i < axis.count; ++i) {
        if (i > 0 && !axis.data[i].IsMin()) continue;
        if (keep(*axis.data[i].box)) boxes.push_back(axis.data[i].box);
    }
    return boxes;
}
}  // namespace

// @func 0x006CC828 RegrowUncrowdedBodies
void RegrowUncrowdedBodies(int32_t maxOverlaps, const spatial::PodArray<Endpoint>& axis) {
    for (Box* box : SelectBoxes(axis, [&](const Box& b) { return b.overlaps_18.count <= maxOverlaps; })) {
        Body& body = *box->owner_28;
        body.radius_4C = std::min(body.radius_48, body.radius_4C + body.radius_48 / 10.0f);
    }
}

// @func 0x006CD530 RelieveCrowdedBodies
void RelieveCrowdedBodies(int32_t maxOverlaps, const spatial::PodArray<Endpoint>& axis) {
    for (Box* box : SelectBoxes(axis, [&](const Box& b) { return b.overlaps_18.count > maxOverlaps; }))
        if (box->overlaps_18.count > maxOverlaps) RelieveCrowding(maxOverlaps, box->owner_28);
}

// @func 0x006CBB6C CrowdingBalancer::Init
void CrowdingBalancer::Init() {
    elapsed_4 = 0.0f;
    // NOTE: the axis lists get the allocation category of 0x011D8BDC (see TriQuad::Init).
    axes_0 = new (r8::Memory().Allocate(sizeof(Axes), r8::g_quadCategory)) Axes();
}

// @func 0x006CBBDC CrowdingBalancer::Destroy
void CrowdingBalancer::Destroy() {
    if (axes_0) {
        axes_0->Release();
        r8::Memory().Free(axes_0);
    }
    axes_0 = nullptr;
}

// @func 0x0070902C Axes::Release
void Axes::Release() {
    axis[2].Release();
    axis[1].Release();
    axis[0].Release();
}

// @func 0x006CD850 CrowdingBalancer::Update
void CrowdingBalancer::Update(float dt) {
    constexpr int32_t kMaxOverlaps = 20;
    elapsed_4 += dt;
    if (elapsed_4 <= 0.25f) return;
    RegrowUncrowdedBodies(kMaxOverlaps, axes_0->axis[0]);
    RelieveCrowdedBodies(kMaxOverlaps, axes_0->axis[0]);
    elapsed_4 = 0.0f;
}

// @func 0x006CD9A4 CircleTangentPoints
int32_t CircleTangentPoints(const small::Vec3& from, const small::Vec3& centre, float radius,
                            const small::Vec3& normal, small::Vec3* a, small::Vec3* b) {
    using small::Vec3;
    auto dot = [](const Vec3& u, const Vec3& v) { return u.x * v.x + u.y * v.y + u.z * v.z; };
    const float h = dot({centre.x - from.x, centre.y - from.y, centre.z - from.z}, normal);
    const Vec3 c{centre.x - normal.x * h, centre.y - normal.y * h, centre.z - normal.z * h};
    const Vec3 fc{from.x - c.x, from.y - c.y, from.z - c.z};
    const float d2 = dot(fc, fc);
    const float r2 = radius * radius;
    if (d2 < r2) return 0;
    if (d2 - r2 <= 9.536743e-7f) {
        *a = from;
        return 1;
    }
    const float d = std::sqrt(d2);
    const Vec3 u{(c.x - from.x) / d, (c.y - from.y) / d, (c.z - from.z) / d};
    const float tangent = std::sqrt(d2 - r2);
    const float halfChord = radius / d * tangent;
    const Vec3 side{u.y * normal.z - u.z * normal.y, u.z * normal.x - u.x * normal.z, u.x * normal.y - u.y * normal.x};
    const float back = r2 / d;
    const Vec3 foot{c.x - u.x * back, c.y - u.y * back, c.z - u.z * back};
    *a = {foot.x - side.x * halfChord, foot.y - side.y * halfChord, foot.z - side.z * halfChord};
    *b = {foot.x + side.x * halfChord, foot.y + side.y * halfChord, foot.z + side.z * halfChord};
    return 2;
}
}  // namespace navpower::sap
