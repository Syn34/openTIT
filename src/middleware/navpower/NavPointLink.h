// Custom links between two points (NavPower "CreateLink"): the link type remembers its two
// end points and, on every plan layer it covers, connects the areas closest to them with a
// pair of link halves.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavIslands.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavReplaySpecs.h"

namespace navpower::r23 {

// LinkHalf::flags_2C bits.
constexpr uint32_t kLinkHalfEnabled = 0x80000000u;
constexpr uint32_t kLinkHalfOneWayBlocked = 0x40000000u;  // reverse half of a one-way link
constexpr uint32_t kLinkHalfSameArea = 0x20000000u;       // both ends lie in one area
constexpr uint32_t kLinkHalfExit = 0x08000000u;           // the half at the link's exit

// Creates the two halves of a link of `type` from area `from` (entry segment `entry`) to area
// `to` (exit segment `exit`) on plan layer `layer`: chains them into their areas, adds the
// entry half to the type's links and tells the layer's search workspace. When the areas lie in
// different islands both are queued in `pending` for a link refresh.
LinkHalf* CreateLinkHalves(LinkType& type, area::Area& from, area::Area& to, const small3::Segment& entry,
                           const small3::Segment& exit, spatial::SpaceGraphs& layer,
                           islands::IslandRefreshList& pending);

// Link type joining two points (vtable 0x00F2C078).
struct PointLinkType final : LinkType {
    // @func 0x00A6ABA0 PointLinkType::~PointLinkType
    // @func 0x00A6AE34 PointLinkType::~PointLinkType  (deleting destructor)
    ~PointLinkType() override = default;
    // Links the areas closest to start_64 and end_70 when both lie within maxSnapDist_34.
    void GenerateLinks(spatial::SpaceGraphs& layer, void* pending) override;
    // The end point farther from `entry`.
    Vec3 ExitPoint(const Vec3& entry) const override;
    void EntryEdge(Vec3 out[2]) const override;
    void ExitEdge(Vec3 out[2]) const override;

    // Vtable slot 6: debug drawing of the links on the plan layers in `layerMask`: a line
    // between the two ends with a box on each (usable colour when either half can be
    // taken, an arrow head on the end of a one-way link), or the type's own start-end line
    // when it has no links there; with the planner's debug flags, crosses on the end points
    // and the type bits as text.
    void DebugDraw(const small3::Mat44& frame, uint32_t layerMask) const override;
    // Vtable slot 7: circles of the approach range and the jump reach around both ends of
    // each link on the layers in `layerMask`, in the plane of the end's area.
    void DrawRanges(const small3::Mat44& frame, uint32_t layerMask) const override;
    // Tests the sphere around the middle of the link reaching a snap distance past its length.
    bool IsOutside(const r13::PlaneRegion& view) const override;

    Vec3 start_64{};
    Vec3 end_70{};
};

// Copies `data` into a type's settings (fields +0x20..+0x54 of the original).
void StoreLinkData(LinkType& type, const replay::LinkData& data);
// The type's settings as LinkData (the inverse of StoreLinkData).
replay::LinkData LoadLinkData(const LinkType& type);

// Creates a point link type in `planner` (data validated, links generated on its layers).
PointLinkType* CreatePointLinkType(area::PlanLayerTable& planner, const Vec3& start, const Vec3& end,
                                   const replay::LinkData& data, uint32_t replayId);

}  // namespace navpower::r23

namespace navpower::api {
// Creates a link between two world points in `space` (logged for replay). Null when the space
// is gone.
r23::LinkType* CreateLink(const small3::SharedRef& space, const small::Vec3& start, const small::Vec3& end,
                          const replay::LinkData& data);
}  // namespace navpower::api

namespace navpower::api {
// A link creation deferred while an asynchronous step runs (vtable 0x00F2C038): the client's
// handle block (+4) receives the link once Create runs. ref_8 holds the space.
class PendingLinkCreation : public refs::RefTrackedHandle {
public:
    using RefTrackedHandle::RefTrackedHandle;
    // Vtable slot 2: creates the link now (under the system lock) and links the handle block.
    virtual void Create();
    void Run() override { Create(); }

    small::Vec3 start_C{};
    small::Vec3 end_18{};
    replay::LinkData data_28{};
};
// A new, empty reference block (no object, no references yet).
refs::RefBlock* NewEmptyRefBlock();
// Creates a link like CreateLink, or, while an asynchronous step runs, queues its creation
// for after the step; either way returns a counted handle whose block receives the link.
refs::RefPtr CreateLinkAsync(const small3::SharedRef& space, const small::Vec3& start, const small::Vec3& end,
                             const replay::LinkData& data);
// The same in the default space.
refs::RefPtr CreateLinkAsync(const small::Vec3& start, const small::Vec3& end, const replay::LinkData& data);
}  // namespace navpower::api
