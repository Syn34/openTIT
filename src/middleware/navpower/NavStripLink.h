// Strip links (NavPower "CreateLinkStrip"): a link type between two edges (an entry strip and
// an exit strip). On every plan layer it covers, each strip is split into the pieces lying on
// nav areas and every pair of facing pieces becomes a pair of link halves.
#pragma once

#include <cstdint>
#include <vector>

#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::r23 {

// The piece [from, to] (fractions of a segment) that lies on `area`.
struct SegmentCover {  // 0x10 bytes in the original
    const area::Area* area = nullptr;
    float from = 0.0f;
    float to = 0.0f;
    bool snapped = false;  // found by snapping a gap to a nearby area (not lying on it)
};

// The piece of `segment` inside `area`'s polygon (extruded by `thickness` above and below its
// plane). False when nothing of it is.
bool ClipSegmentToArea(const area::Area& area, const small3::Segment& segment, float thickness,
                       SegmentCover* out);

// The piece of `segment` that `area`'s closest points project onto, when both of those points
// are within `tolerance` of `segment` and nearer to it than to `other` (the opposite strip).
bool SnapSegmentToArea(const area::Area& area, const small3::Segment& segment, const small3::Segment& other,
                       float tolerance, SegmentCover* out);

// Splits `segment` into the pieces covered by the areas of `layer` near it; overlapping pieces
// are trimmed in favour of the nearer area. With aggressive link snapping, a strip mostly not
// on areas also gets the gaps filled from areas close by.
std::vector<SegmentCover> CoverSegmentWithAreas(const small3::Segment& segment, const small3::Segment& other,
                                                spatial::SpaceGraphs& layer, float thickness);

// Link type joining two edges (vtable 0x00F2C048, 0x98 bytes).
struct StripLinkType final : LinkType {
    // @func 0x00A6AD60 StripLinkType::~StripLinkType
    // @func 0x00A6AC74 StripLinkType::~StripLinkType  (deleting destructor)
    ~StripLinkType() override = default;
    void GenerateLinks(spatial::SpaceGraphs& layer, void* pending) override;
    // The point of the opposite strip at the same fraction as `entry` on the nearer strip.
    Vec3 ExitPoint(const Vec3& entry) const override;
    void EntryEdge(Vec3 out[2]) const override;
    void ExitEdge(Vec3 out[2]) const override;

    // Vtable slot 6: debug drawing of the links on the plan layers in `layerMask`: the quad
    // between the two entry edges (usable colour when either half can be taken), arrow heads
    // along a one-way link, boxes on the corners of a link neither way can take; the type's
    // own quad and diagonals when it has no links there; with the planner's debug flags, the
    // strips with crosses on their ends and the type bits as text.
    void DebugDraw(const small3::Mat44& frame, uint32_t layerMask) const override;
    // Vtable slot 7: capsules of the approach range and the jump reach around both strips, in
    // the plane of the areas their link halves lie in (length-weighted average normal; the
    // system up vector without links).
    void DrawRanges(const small3::Mat44& frame, uint32_t layerMask) const override;
    // Tests the sphere around the quad reaching a snap distance past its farthest corner.
    bool IsOutside(const r13::PlaneRegion& view) const override;

    small3::Segment start_64{};
    small3::Segment end_7C{};
    bool field_94 = true;  // NOTE: set on creation, never read by the code ported so far
};

// Creates a strip link type in `planner`; the end strip is flipped if needed so the rungs
// start0-end0 and start1-end1 do not cross. Links are generated on its existing layers.
StripLinkType* CreateStripLinkType(area::PlanLayerTable& planner, const small3::Segment& start,
                                   const small3::Segment& end, const replay::LinkData& data, uint32_t replayId);

}  // namespace navpower::r23

namespace navpower::api {
// Creates a strip link between two world edges in `space` (logged for replay). Null when the
// space is gone.
r23::LinkType* CreateLinkStrip(const small3::SharedRef& space, const small::Vec3 start[2], const small::Vec3 end[2],
                               const replay::LinkData& data);
// A strip link creation deferred while an asynchronous step runs (vtable 0x00F2C018;
// destructors on refs::RefTrackedHandle): ref_8 holds the space, the handle block (+4)
// receives the link once Create runs.
class PendingStripLinkCreation : public refs::RefTrackedHandle {
public:
    using RefTrackedHandle::RefTrackedHandle;
    // Vtable slot 2: creates the link now (under the system lock) and links the handle block.
    virtual void Create();
    void Run() override { Create(); }

    small::Vec3 start_C[2]{};
    small::Vec3 end_24[2]{};
    replay::LinkData data_40{};
};
// CreateLinkStrip, or while an asynchronous step runs a queued creation; returns a counted
// handle whose block receives the link.
refs::RefPtr CreateLinkStripAsync(const small3::SharedRef& space, const small::Vec3 start[2],
                                  const small::Vec3 end[2], const replay::LinkData& data);
// The same in the default space.
refs::RefPtr CreateLinkStripAsync(const small::Vec3 start[2], const small::Vec3 end[2], const replay::LinkData& data);
}  // namespace navpower::api
