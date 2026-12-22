// Point-to-point custom links: link half creation, the point link type and its API.
#include "middleware/navpower/NavPointLink.h"

#include <cmath>
#include <new>

#include "middleware/navpower/NavAsync.h"
#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSpaces.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::r23 {

namespace {
float Distance(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

LinkHalf* NewHalf(LinkType& type, area::Area& owner, const small3::Segment& segment,
                        spatial::SpaceGraphs& layer, uint32_t extraFlags) {
    void* memory = r8::Memory().Allocate(sizeof(LinkHalf), r8::g_listCategory);
    auto* half = new (memory) LinkHalf();
    half->entry_8 = segment;
    half->owner_20 = &owner;
    half->partner_24 = nullptr;
    half->next_28 = nullptr;
    half->flags_2C = kLinkHalfEnabled | extraFlags;
    half->type_30 = &type;
    half->layer_34 = &layer;
    half->registered_38 = nullptr;
    return half;
}
}  // namespace

// @func 0x0060ED88 LinkType::~LinkType
// @func 0x0060ECB4 LinkType::~LinkType  (deleting destructor)
LinkType::~LinkType() {
    delete usage_60;
    usage_60 = nullptr;
    links_C.Release();
}

// @func 0x006C0358 LinkType::Usage
LinkUsage& LinkType::Usage() {
    if (!usage_60) usage_60 = new (r8::Memory().Allocate(sizeof(LinkUsage), r8::g_quadCategory)) LinkUsage();
    return *usage_60;
}

// @func 0x006C054C IsLinkFull
bool IsLinkFull(const refs::RefBlock* half) {
    if (!half || !half->object_0) return true;
    auto* type = const_cast<LinkType*>(static_cast<const LinkHalf*>(half->object_0)->type_30);
    if (!type) return true;
    if (type->maxSimultaneous_50 == 0) return false;
    return static_cast<int32_t>(type->maxSimultaneous_50) <= type->Usage().reservations_8;
}

// @func 0x0060EA04 LinkHalf::ExitOnArea
Vec3 LinkHalf::ExitOnArea(const Vec3& entry) const {
    const Vec3 exit = type_30->ExitPoint(entry);
    const area::Area* area = partner_24 ? partner_24->owner_20 : nullptr;
    // NOTE: the original passes a null area straight on; the port keeps the position then.
    return area ? spatial::ClosestPointOnArea(*area, exit, nullptr) : exit;
}

// @func 0x00686D8C LinkHalf::LandingPoint
Vec3 LinkHalf::LandingPoint(const Vec3& from, bool toEndPointOnly) const {
    const Vec3 entry = small3::ClosestPointOnSegment(entry_8, from);
    const Vec3 exit = ExitOnArea(entry);
    if (toEndPointOnly) return exit;
    return {exit.x + (from.x - entry.x), exit.y + (from.y - entry.y), exit.z + (from.z - entry.z)};
}

// @func 0x0060F154 CreateLinkHalves
LinkHalf* CreateLinkHalves(LinkType& type, area::Area& from, area::Area& to, const small3::Segment& entry,
                           const small3::Segment& exit, spatial::SpaceGraphs& layer,
                           islands::IslandRefreshList& pending) {
    LinkHalf* in = NewHalf(type, from, entry, layer, 0);
    LinkHalf* out = NewHalf(type, to, exit, layer, kLinkHalfExit);
    if (!type.bidirectional_28) out->flags_2C |= kLinkHalfOneWayBlocked;
    if (&from == &to) {
        in->flags_2C |= kLinkHalfSameArea;
        out->flags_2C |= kLinkHalfSameArea;
    }
    in->partner_24 = out;
    out->partner_24 = in;
    in->next_28 = from.links_8;
    from.links_8 = in;
    out->next_28 = to.links_8;
    to.links_8 = out;
    if (!type.enabled_58) {
        in->flags_2C &= ~kLinkHalfEnabled;
        out->flags_2C &= ~kLinkHalfEnabled;
    }
    type.links_C.PushBack(in);

    const uint32_t fromIsland = islands::IslandOf(from), toIsland = islands::IslandOf(to);
    if (fromIsland != toIsland) {
        islands::QueueIslandRefresh(pending, fromIsland, &from);
        islands::QueueIslandRefresh(pending, toIsland, &to);
    }
    LinkListener& listener = *layer.searchWorkspace_4020;
    if (api::System().parts_8->Planner()->lazyEdgeCosts_14) {
        listener.OnLinkHalfAdded(in);
        listener.OnLinkHalfAdded(out);
    } else {
        listener.InvalidateCache();
    }
    return in;
}

// @func 0x00610410 PointLinkType::GenerateLinks
void PointLinkType::GenerateLinks(spatial::SpaceGraphs& layer, void* pending) {
    const spatial::AreaFilter anyArea{0, 0, 0xFFFFFFFFu};
    const area::Area* from = spatial::FindClosestArea(layer, start_64, &anyArea, maxSnapDist_34);
    const area::Area* to = spatial::FindClosestArea(layer, end_70, &anyArea, maxSnapDist_34);
    if (!from || !to) return;
    const Vec3 entry = spatial::ClosestPointOnArea(*from, start_64, nullptr);
    const Vec3 exit = spatial::ClosestPointOnArea(*to, end_70, nullptr);
    if (Distance(entry, start_64) >= maxSnapDist_34 || Distance(exit, end_70) >= maxSnapDist_34) return;

    // The halves of a point link enter and leave through single points.
    const small3::Segment entrySegment{entry, entry};
    const small3::Segment exitSegment{exit, exit};
    auto& fromArea = const_cast<area::Area&>(*from);
    auto& toArea = const_cast<area::Area&>(*to);
    if (pending) {
        CreateLinkHalves(*this, fromArea, toArea, entrySegment, exitSegment, layer,
                         *static_cast<islands::IslandRefreshList*>(pending));
        return;
    }
    islands::IslandRefreshList refresh;
    CreateLinkHalves(*this, fromArea, toArea, entrySegment, exitSegment, layer, refresh);
    if (layer.regions_14) islands::RefreshLinkData(*layer.regions_14, refresh);
    // NOTE: the original then calls an empty layer hook (0x006150D0).
}

// @func 0x00610094 PointLinkType::ExitPoint
Vec3 PointLinkType::ExitPoint(const Vec3& entry) const {
    return Distance(start_64, entry) < Distance(end_70, entry) ? end_70 : start_64;
}

// @func 0x00A6A418 PointLinkType::EntryEdge
void PointLinkType::EntryEdge(Vec3 out[2]) const { out[0] = out[1] = start_64; }

// @func 0x00A6A5CC PointLinkType::ExitEdge
void PointLinkType::ExitEdge(Vec3 out[2]) const { out[0] = out[1] = end_70; }

void StoreLinkData(LinkType& type, const replay::LinkData& data) {
    type.layers_20 = data.layerMask;
    type.entryMode_24 = static_cast<int32_t>(data.type);  // NOTE: LinkData::type
    type.bidirectional_28 = data.bidirectional;
    type.typeBits_2C = data.linkUsageFlags;
    type.cost_30 = data.penaltyMult;
    type.maxSnapDist_34 = data.maxSnapDist;
    type.approachRange_38 = data.mayUseDist;
    type.jumpReach_3C = data.mustUseDist;
    type.exactApproach_40 = data.stopToUseLink;
    type.userData_48 = data.userData;
    type.maxSimultaneous_50 = data.flowTune.maxSimultaneous;
}

replay::LinkData LoadLinkData(const LinkType& type) {
    replay::LinkData data{};
    data.layerMask = type.layers_20;
    data.type = static_cast<uint32_t>(type.entryMode_24);
    data.bidirectional = type.bidirectional_28;
    data.linkUsageFlags = type.typeBits_2C;
    data.penaltyMult = type.cost_30;
    data.maxSnapDist = type.maxSnapDist_34;
    data.mayUseDist = type.approachRange_38;
    data.mustUseDist = type.jumpReach_3C;
    data.stopToUseLink = type.exactApproach_40;
    data.userData = type.userData_48;
    data.flowTune.maxSimultaneous = type.maxSimultaneous_50;
    return data;
}

// @func 0x0061233C CreatePointLinkType
PointLinkType* CreatePointLinkType(area::PlanLayerTable& planner, const Vec3& start, const Vec3& end,
                                   const replay::LinkData& data, uint32_t replayId) {
    replay::LinkData validated = data;
    api::ValidateLinkData(&validated);
    void* memory = r8::Memory().Allocate(sizeof(PointLinkType), r8::g_listCategory);
    auto* type = new (memory) PointLinkType();
    type->planner_8 = &planner;
    type->start_64 = start;
    type->end_70 = end;
    StoreLinkData(*type, validated);
    type->replayId_5C = replayId;
    type->enabled_58 = true;
    planner.linkTypes_88.PushBack(type);
    // Links on every plan layer the type covers that exists already.
    for (int bit = 0; bit < 32; ++bit)
        if ((type->layers_20 & (1u << bit)) && planner.layers_8[bit]) type->GenerateLinks(*planner.layers_8[bit], nullptr);
    return type;
}

}  // namespace navpower::r23

namespace navpower::api {

// NOTE: no lock is taken here in the original; with profiling enabled it also times the call.
// @func 0x0062C33C CreateLink
r23::LinkType* CreateLink(const small3::SharedRef& space, const small::Vec3& start, const small::Vec3& end,
                          const replay::LinkData& data) {
    PlannerSettings& settings = *System().parts_8->Planner();
    const uint32_t replayId = ++settings.nextLinkId_30;
    replay::LogCreateLink(reinterpret_cast<replay::SpaceHandle>(&space), replayId, &start, &end, &data);
    const area::Space* spaceObj = spaces::SpaceOf(space);
    if (!spaceObj) return nullptr;
    const small::Vec3 localStart = small3::TransformPoint(spaceObj->transform_7C, start);
    const small::Vec3 localEnd = small3::TransformPoint(spaceObj->transform_7C, end);
    auto* planner = const_cast<area::PlanLayerTable*>(spaceObj->PlanLayers());
    return r23::CreatePointLinkType(*planner, localStart, localEnd, data, replayId);
}

}  // namespace navpower::api

namespace navpower::api {

// @func 0x0060E588 PendingLinkCreation::Create
void PendingLinkCreation::Create() {
    NavLock lock;
    const small3::SharedRef& space = ref_8;
    r23::LinkType* link = CreateLink(space, start_C, end_18, data_28);
    block_4->Link(link);
}

}  // namespace navpower::api

namespace navpower::api {

refs::RefBlock* NewEmptyRefBlock() {
    auto* block = static_cast<refs::RefBlock*>(r8::Memory().Allocate(sizeof(refs::RefBlock), small2::g_defaultTag));
    block->object_0 = nullptr;
    block->refsAndFlags_4 = 0;  // NOTE: the original keeps two stale low bits of the new block
    return block;
}

// @func 0x0060F61C CreateLinkAsync
refs::RefPtr CreateLinkAsync(const small3::SharedRef& space, const small::Vec3& start, const small::Vec3& end,
                             const replay::LinkData& data) {
    NavLock lock;
    AsyncSimulator* async = System().asyncSim_40;
    refs::RefBlock* block = NewEmptyRefBlock();
    if (async && async->IsSimulating()) {
        auto* pending = new (r8::Memory().Allocate(sizeof(PendingLinkCreation), small2::g_defaultTag))
            PendingLinkCreation(block);
        pending->ref_8.InitFrom(space);
        pending->start_C = start;
        pending->end_18 = end;
        pending->data_28 = data;
        // NOTE: the simulator runs the handle (slot 2, Create) once the step has finished.
        async->DeferDestroy(pending);
    } else {
        block->Link(CreateLink(space, start, end, data));
    }
    block->refsAndFlags_4 += refs::RefBlock::kCountUnit;
    return refs::RefPtr{block};
}

// @func 0x0060F9E0 CreateLinkAsync
refs::RefPtr CreateLinkAsync(const small::Vec3& start, const small::Vec3& end, const replay::LinkData& data) {
    return CreateLinkAsync(spaces::DefaultSpaceFor("CreateLinkAsync"), start, end, data);
}

}  // namespace navpower::api

namespace navpower::r23 {

LinkDebugColours g_linkColours;

namespace {
bool OnLayers(const LinkHalf& half, uint32_t layerMask) { return (layerMask >> half.layer_34->field_4) & 1u; }
small3::Segment BoxAround(const Vec3& c, float half) {
    return {{c.x - half, c.y - half, c.z - half}, {c.x + half, c.y + half, c.z + half}};
}
const small3::Mat44 kIdentity{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
}  // namespace

// @func 0x00611B78 PointLinkType::DebugDraw
void PointLinkType::DebugDraw(const small3::Mat44& frame, uint32_t layerMask) const {
    if (!(layers_20 & layerMask)) return;
    const api::PlannerSettings& planner = *api::System().parts_8->Planner();
    bool drewLink = false;
    for (int32_t i = 0; i < links_C.count; ++i) {
        const LinkHalf& half = *links_C.data[i];
        if (!OnLayers(half, layerMask)) continue;
        const LinkHalf& partner = *half.partner_24;
        const Vec3 a = half.entry_8.p0;
        const Vec3 b = partner.entry_8.p0;
        const bool aUsable = half.Usable(), bUsable = partner.Usable();
        const debugdraw::Colour& colour = (aUsable || bUsable) ? g_linkColours.usable : g_linkColours.unusable;
        const Vec3 line[2] = {a, b};
        debugdraw::DrawLines(frame, line, 2, colour);
        const float size = small2::GetCurrentContextValue() * 0.08f;
        debugdraw::DrawBox(frame, kIdentity, BoxAround(a, size), colour);
        debugdraw::DrawBox(frame, kIdentity, BoxAround(b, size), colour);
        // One-way links get an arrow head pointing the way they can be taken.
        if (aUsable && !bUsable)
            debugdraw::DrawArrowHead(frame, a, b, colour);
        else if (bUsable && !aUsable)
            debugdraw::DrawArrowHead(frame, b, a, colour);
        drewLink = true;
    }

    const float size = small2::GetCurrentContextValue() * 0.15f;
    if (!drewLink && !planner.field_3B) {
        const Vec3 line[2] = {start_64, end_70};
        debugdraw::DrawLines(frame, line, 2, g_linkColours.unusable);
        debugdraw::DrawBox(frame, kIdentity, BoxAround(start_64, size), g_linkColours.unusable);
        debugdraw::DrawBox(frame, kIdentity, BoxAround(end_70, size), g_linkColours.unusable);
    }
    if (planner.flags_24.flags[11]) {
        debugdraw::DrawCross(frame, start_64, size, g_linkColours.endMarker);
        debugdraw::DrawCross(frame, end_70, size, g_linkColours.endMarker);
    }
    if (planner.flags_24.flags[10]) {
        const Vec3 middle{(start_64.x + end_70.x) * 0.5f, (start_64.y + end_70.y) * 0.5f, (start_64.z + end_70.z) * 0.5f};
        debugdraw::DrawText(frame, middle, "%08x", typeBits_2C);
    }
}

// @func 0x00614AAC PointLinkType::DrawRanges
void PointLinkType::DrawRanges(const small3::Mat44& frame, uint32_t layerMask) const {
    if (!(layers_20 & layerMask)) return;
    for (int32_t i = 0; i < links_C.count; ++i) {
        const LinkHalf& half = *links_C.data[i];
        if (!OnLayers(half, layerMask)) continue;
        const LinkHalf& partner = *half.partner_24;
        if (approachRange_38 > 0.0f) {
            debugdraw::DrawCircleAt(frame, half.entry_8.p0, spatial::AreaNormal(*half.owner_20), approachRange_38,
                                    g_linkColours.approachRange);
            debugdraw::DrawCircleAt(frame, partner.entry_8.p0, spatial::AreaNormal(*partner.owner_20), approachRange_38,
                                    g_linkColours.approachRange);
        }
        if (jumpReach_3C > 0.0f) {
            debugdraw::DrawCircleAt(frame, half.entry_8.p0, spatial::AreaNormal(*half.owner_20), jumpReach_3C,
                                    g_linkColours.jumpReach);
            debugdraw::DrawCircleAt(frame, partner.entry_8.p0, spatial::AreaNormal(*partner.owner_20), jumpReach_3C,
                                    g_linkColours.jumpReach);
        }
    }
}

// @func 0x00610B38 PointLinkType::IsOutside
bool PointLinkType::IsOutside(const r13::PlaneRegion& view) const {
    if (!view.enabled_0) return false;
    const Vec3 middle{(start_64.x + end_70.x) * 0.5f, (start_64.y + end_70.y) * 0.5f, (start_64.z + end_70.z) * 0.5f};
    return view.Excludes(middle, Distance(start_64, end_70) + maxSnapDist_34);
}

}  // namespace navpower::r23
