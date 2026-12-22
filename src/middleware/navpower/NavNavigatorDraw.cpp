// Debug drawing of navigators and of a space's navigator module.
#include <cmath>

#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound26.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSweepPrune.h"
#include "middleware/navpower/NavTune.h"

namespace navpower::r23 {

NavigatorDebugSettings g_navigatorDebug;
debugdraw::Colour g_navigatorCornerColour{0, 1, 1, 1};
debugdraw::Colour g_navigatorTrailColour{1, 1, 1, 1};

namespace {
constexpr float kDegreesToRadians = 0.0174532924f;

small3::Segment BoxAround(const Vec3& c, float half) {
    return {{c.x - half, c.y - half, c.z - half}, {c.x + half, c.y + half, c.z + half}};
}
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
// `pos` raised along the system reference (up) vector by `units` context units.
Vec3 Raised(const Vec3& pos, float units) {
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    const float scale = small2::GetCurrentContextValue() * units;
    return {pos.x + up.x * scale, pos.y + up.y * scale, pos.z + up.z * scale};
}
}  // namespace

// @func 0x006C4A30 NavigatorGoal::DebugDraw
void NavigatorGoal::DebugDraw() const {
    const api::NavigatorSettings* settings = api::System().parts_8->Navigators();
    if (!settings) return;
    const small3::Mat44& frame = space_8->toWorld_3C;
    const small3::Mat44 identity{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    const area::Area* area =
        targets_B0.resolvedArea_74 ? reinterpret_cast<const area::Area*>(targets_B0.resolvedArea_74->target_0) : nullptr;

    // Agent cone: the tune radius at the base, the plan layer's agent height tall.
    if (settings->featureFlags_30[0] && area) {
        const uint32_t layer = tune_5C.planLayer;
        const spatial::SpaceGraphs* graphs = layer <= 31 ? space_8->PlanLayers()->layers_8[layer] : nullptr;
        const float radius = tune_5C.radius;
        const float height = graphs ? graphs->height_10 : radius * 3.0f;
        small3::Mat44 transform;
        r18::BuildFrameFromForward(transform, SteeringUp(area), position_14);
        debugdraw::DrawCone(frame, transform, height, radius, 6, g_navigatorDebug.coneColour_88);
    }
    // Goal: boxes on the resolved and the requested target, a line to the resolved one.
    if (settings->featureFlags_30[1]) {
        const float unit = small2::GetCurrentContextValue();
        debugdraw::DrawBox(frame, identity, BoxAround(resolvedTarget_2C, unit * 0.25f),
                           g_navigatorDebug.targetColour_98);
        debugdraw::DrawBox(frame, identity, BoxAround(requestedTarget_38, unit * 0.2f), g_navigatorDebug.goalColour_18);
        const Vec3 line[2] = {position_14, resolvedTarget_2C};
        debugdraw::DrawLines(frame, line, 2, g_navigatorDebug.goalColour_18);
    }
    if (settings->featureFlags_30[2])
        debugdraw::DrawText(frame, Raised(position_14, 0.85f), "\n%s", debugName_10 ? debugName_10 : "");

    // The next corners of the path, joined by lines from the navigator and labelled.
    if (g_navigatorDebug.drawCorners_FC) {
        const CornerRequest request{100, navpower::tune::g_limits.maxDistance, 0, 0};
        if (const auto* corners = const_cast<TargetPair&>(targets_B0).NextCorners(request)) {
            Vec3 from = position_14;
            for (int32_t i = 0; i < corners->count; ++i) {
                const r26::LocalCorner& corner = corners->data[i];
                const Vec3 line[2] = {from, corner.position_0};
                debugdraw::DrawLines(frame, line, 2, g_navigatorCornerColour);
                const char* label = nullptr;
                if (corner.flag_C)
                    label = "Goal";
                else if (corner.kind_10 == 0)
                    label = "Corner";
                else if (corner.kind_10 == 1)
                    label = "LinkStart";
                else if (corner.kind_10 == 2)
                    label = "LinkEnd";
                if (label) debugdraw::DrawText(frame, corner.position_0, "%s", label);
                from = corner.position_0;
            }
        }
    }
    if (g_navigatorDebug.drawId_118)
        debugdraw::DrawText(frame, Raised(position_14, 0.5f), "\nid %d", static_cast<int>(replayId_C));

    // The last collision-free wedges as translucent pie slices around the navigator, angles
    // measured from zeroAngleDir_1D8 in the steering plane.
    if (g_navigatorDebug.drawWedges_E0 && wedges_1C8.count != 0 && area) {
        const Vec3 up = SteeringUp(area);
        Vec3 side = Cross(up, zeroAngleDir_1D8);
        const float length = std::sqrt(side.x * side.x + side.y * side.y + side.z * side.z);
        if (length >= 1.0842022e-19f) side = {side.x / length, side.y / length, side.z / length};
        small3::Mat44 transform;
        small3::BuildAffine(transform, zeroAngleDir_1D8, side, up, position_14);
        const debugdraw::Colour colour{1, 1, 0, 0.5f};
        const float radius = small2::GetCurrentContextValue() * 5.0f;
        for (int32_t i = 0; i < wedges_1C8.count; ++i) {
            const FreeWedge& wedge = wedges_1C8.data[i];
            debugdraw::DrawSolidArc(frame, wedge.fromDegrees * kDegreesToRadians, wedge.toDegrees * kDegreesToRadians,
                                    radius, transform, colour);
        }
    }

    if (trail_1E4) trail_1E4->Draw(frame, g_navigatorTrailColour);
}

}  // namespace navpower::r23

namespace navpower::sap {

// @func 0x006CA554 SpaceNavigators::DebugDraw
void SpaceNavigators::DebugDraw(const r13::PlaneRegion&) {
    DrawBodies();
    for (int32_t i = 0; i < navigators_8.count; ++i) navigators_8.data[i]->DebugDraw();
}

}  // namespace navpower::sap
