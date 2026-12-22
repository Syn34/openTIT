// Debug drawing of the walker behaviour.
#include <cmath>

#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSweepPrune.h"

namespace navpower::r23 {

namespace {

constexpr small3::Mat44 kIdentity{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};

Vec3 Plus(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Times(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 Unit(const Vec3& v) {
    const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return len >= 1.0842022e-19f ? Times(v, 1.0f / len) : Vec3{0, 0, 0};
}
bool IsZero(const Vec3& v) { return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f; }
Vec3 Rotate(const small3::Mat44& m, const Vec3& v) {
    small3::Mat34 rows;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) rows.m[r][c] = m.m[r][c];
    return small3::TransformByRows(rows, v);
}
small3::Mat44 At(const Vec3& position) {
    small3::Mat44 m = kIdentity;
    m.m[3][0] = position.x;
    m.m[3][1] = position.y;
    m.m[3][2] = position.z;
    return m;
}
void DrawLine(const small3::Mat44& frame, const Vec3& from, const Vec3& to, const debugdraw::Colour& colour) {
    const Vec3 line[2] = {from, to};
    debugdraw::DrawLines(frame, line, 2, colour);
}

// The path window as unfolded, with the walker in it: its full extent and its heading.
void DrawWindow(const BehaviourAgent& agent, const FrameHistory* window, const small3::Mat44& frame,
                const small3::Mat44& toWindow) {
    Vec3 position = agent.point_10.position_4;
    if (window) {
        position = small3::TransformPoint(toWindow, position);
        debugdraw::DrawAreas(static_cast<const area::Area* const*>(window->records_BB8.buffer_4.data),
                             static_cast<int32_t>(window->records_BB8.buffer_4.count), frame,
                             g_walkerSettings.cornerColour_64);
    }
    const auto& radii = agent.tune_4->radius_8;
    const float extent = radii.radius + radii.outerCushion + radii.innerCushion;
    debugdraw::DrawCircle(frame, At(position), extent, g_walkerSettings.probeColour_84);
    const Vec3 heading = Unit(Rotate(toWindow, agent.contact_7C.DirectionAtAngle()));
    DrawLine(frame, position, Plus(position, Times(heading, extent)), g_walkerSettings.probeColour_84);
}

// The steering terms as lines from the agent, each a little higher than the one before, and
// the current velocity on top.
void DrawSteering(const WalkerSteeringRecord& terms, const Vec3& velocity, const Vec3& position,
                  const small3::Mat44& frame) {
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    const Vec3 step = Times(up, 0.05f);
    const struct {
        const Vec3& term;
        debugdraw::Colour colour;
    } lines[] = {
        {terms.avoidance, {1, 1, 0, 1}},     {terms.repulsion, {1, 0, 1, 1}},
        {terms.dodge, {0, 1, 0, 1}},         {terms.flocking, {1, 0.5f, 0, 1}},
        {terms.pathFollowing, {0, 0, 1, 1}}, {terms.circling, {0, 1, 1, 1}},
        {terms.arrival, {1, 0, 0, 1}},       {terms.braking, {1, 1, 1, 1}},
        {terms.following, {0.5f, 0.5f, 0.5f, 1}},
        {terms.velocity, {0.9f, 0.5f, 0.2f, 1}},
        {velocity, {0.1f, 0.6f, 0.9f, 1}},
    };
    Vec3 from = position;
    for (const auto& line : lines) {
        DrawLine(frame, from, Plus(from, line.term), line.colour);
        from = Plus(from, step);
    }
}

// The blocked headings as pie slices around the walker and the self-check's sampled headings
// (green when free, red when blocked).
void DrawHeadings(const WalkerBehavior& walker, const small3::Mat44& frame) {
    const SurfaceContact& contact = walker.agent_4->contact_7C;
    const Vec3 up = contact.EffectiveUp();
    const Vec3 forward = contact.DirectionAtAngle();
    const Vec3 centre = Plus(walker.startPos_8, Times(up, 0.75f));
    small3::Mat44 placement;
    small3::BuildAffine(placement, forward, Unit(Cross(up, forward)), up, centre);

    const float radius = small2::GetCurrentContextValue() * 5.0f;
    for (int32_t i = 0; i < walker.blockedHeadings_244.count; ++i) {
        const HeadingArc& arc = walker.blockedHeadings_244.data[i];
        debugdraw::DrawSolidArc(frame, arc.to_0, arc.from_4, radius, placement, {1, 0, 0, 0.5f});
    }
    const small3::QuatWxyz ray{0, forward.x * 3.0f, forward.y * 3.0f, forward.z * 3.0f};
    for (int32_t i = 0; i < walker.headingSamples_254.count; ++i) {
        const HeadingSample& sample = walker.headingSamples_254.data[i];
        const small3::QuatWxyz turn = QuatFromAxisAngle(sample.angle_0, up);
        const small3::QuatWxyz back{turn.w, -turn.x, -turn.y, -turn.z};
        const small3::QuatWxyz turned = small3::QuatMultiply(small3::QuatMultiply(turn, ray), back);
        DrawLine(frame, centre, Plus(centre, {turned.x, turned.y, turned.z}),
                 sample.free_4 ? debugdraw::Colour{0, 1, 0, 1} : debugdraw::Colour{1, 0, 0, 1});
    }
}

// The velocity cones recorded for those overlapping movers that are being debugged themselves,
// then the self-check's probes. The records are in window space; `toWorld` takes them back.
void DrawCones(const WalkerBehavior& walker, const sap::Body& self, const small3::Mat44& toWorld) {
    const BehaviourAgent& agent = *walker.agent_4;
    const spatial::PodArray<sap::Box*>& overlaps = self.box_54->overlaps_18;
    for (int32_t i = 0; i < overlaps.count; ++i) {
        const sap::Body& other = *overlaps.data[i]->owner_28;
        if ((self.identityFlags_40 & other.blockageFlags_44) == 0) continue;
        const auto* mover = static_cast<const navpower::Mover*>(other.handle_58);
        if (!mover || !mover->agentFlag_144) continue;
        for (int32_t k = 0; k < walker.coneRecords_2B4.count; ++k) {
            RvoConeRecord cone = walker.coneRecords_2B4.data[k];
            if (static_cast<uint32_t>(cone.moverId_0) != mover->replayId_140) continue;
            for (Vec3* p : {&cone.tangentA_8, &cone.tangentB_14, &cone.apex_20, &cone.origin_2C, &cone.hitStart_40,
                            &cone.hitEnd_4C, &cone.extra_58, &cone.extra_64})
                *p = small3::TransformPoint(toWorld, *p);
            cone.Draw(agent);
            break;
        }
    }
    for (int32_t i = 0; i < walker.probeRecords_2C4.count; ++i) walker.probeRecords_2C4.data[i].Draw(agent, &toWorld);
}

// The approach orbit: the circle the last circling step implied, the steering target with the
// wanted arrival direction, and the approach circle with its two tangent points.
void DrawOrbit(WalkerBehavior& walker, const small3::Mat44& frame, const small3::Mat44& toWindow) {
    const float unit = small2::GetCurrentContextValue();
    if (const float radius = walker.circleTurnRadius_2A4; radius != 0.0f) {
        const Vec3 centre = Plus(walker.circlePosition_2A8, Times(walker.circleInward_298, radius));
        debugdraw::DrawCircle(frame, At(centre), radius, {0.5f, 0, 1, 1});
    }
    debugdraw::DrawCircle(frame, At(walker.field_30), unit * 0.1f, g_walkerSettings.goalColour_14);
    if (walker.range_9C.checkFacing_A) {
        small3::Mat44 transform;
        walker.GetTransform(&transform);
        const Vec3 up{transform.m[2][0], transform.m[2][1], transform.m[2][2]};
        const Vec3 from = Plus(walker.field_30, Times(up, unit * 0.05f));
        const Vec3 to = Plus(from, Times(Rotate(toWindow, walker.field_88), unit));
        debugdraw::DrawArrow(frame, from, to, g_walkerSettings.cornerColour_64);
    }

    const debugdraw::Colour colour{0, 0.75f, 0, 1};
    for (const Vec3& tangent : {walker.approachTangentA_280, walker.approachTangentB_28C}) {
        if (IsZero(tangent)) continue;
        debugdraw::DrawAxes(frame, tangent);
        DrawLine(frame, walker.Position(), tangent, colour);
    }
    if (!IsZero(walker.field_228)) debugdraw::DrawCircle(frame, At(walker.field_228), walker.field_234, colour);
}

}  // namespace

// @func 0x00692FC0 WalkerBehavior::DebugDraw
void WalkerBehavior::DebugDraw() {
    const BehaviourAgent& agent = *agent_4;
    const small3::Mat44& frame = agent.space_0->toWorld_3C;
    const small3::Mat44& toWorld = frames_58 ? frames_58->frames_BE8[frames_58->current_1368] : kIdentity;
    const small3::Mat44& toWindow = frames_58 ? frames_58->frames_FA8[frames_58->current_1368] : kIdentity;
    const uint32_t flags = navpower::MoverOf(agent).debugFlags_2B4;

    if (g_walkerSettings.drawTargetPos_E8)
        DrawLine(frame, Position(), small3::TransformPoint(toWorld, field_30), g_walkerSettings.cornerColour_64);
    if (flags & kDebugWalkerTurnCircles) DrawTurningCircles();
    if (flags & kDebugWalkerWindow) DrawWindow(agent, frames_58, frame, toWindow);
    if ((flags & kDebugWalkerSteering) && steering_264)
        DrawSteering(*steering_264, velocity_14, agent.point_10.position_4, frame);
    if ((flags & kDebugWalkerHeadings) && blockedHeadings_244.count != 0) DrawHeadings(*this, frame);
    if ((flags & kDebugWalkerCones) && coneRecords_2B4.count != 0) {
        if (!agent.repulsor_60) return;  // NOTE: as in the original, this drops the orbit as well
        DrawCones(*this, *agent.repulsor_60, toWorld);
    }
    if (g_walkerSettings.drawOrbit_158) DrawOrbit(*this, frame, toWindow);
}

}  // namespace navpower::r23
