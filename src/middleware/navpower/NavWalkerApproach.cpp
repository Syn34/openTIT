// Walker behaviour (r23::WalkerBehavior): picking the next point to steer for, including the
// circular approach to the goal.
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavSmall3.h"

#include <algorithm>
#include <cmath>

namespace navpower::r23 {

namespace {

constexpr float kTiny = 1.0842022e-19f;  // 2^-63
const edgewalk::WalkMode kSurfaceWalk{0};  // NOTE: a zero-initialised global in the original (0x011AD1D0)

Vec3 Plus(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Minus(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Times(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross3(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float Length(const Vec3& v) { return std::sqrt(Dot3(v, v)); }
Vec3 Unit(const Vec3& v) {
    const float len = Length(v);
    return len - kTiny >= 0.0f ? Times(v, 1.0f / len) : Vec3{0, 0, 0};
}
bool IsZero(const Vec3& v) { return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f; }
Vec3 Row(const small3::Mat44& m, int r) { return {m.m[r][0], m.m[r][1], m.m[r][2]}; }
Vec3 Rotate(const small3::Mat44& m, const Vec3& v) {
    small3::Mat34 rows;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) rows.m[r][c] = m.m[r][c];
    return small3::TransformByRows(rows, v);
}

const area::Area* LastWindowArea(const FrameHistory& window) {
    const int32_t last = static_cast<int32_t>(window.records_BB8.buffer_4.count) - 1;
    return static_cast<const area::Area* const*>(window.records_BB8.buffer_4.data)[last];
}

}  // namespace

// @func 0x00696550 FreeTurnRadius
// NOTE: without a wall in reach the original offsets the circle by the unnormalised direction.
float FreeTurnRadius(const Vec3& point, const Vec3& direction, const area::Area* area, float radius) {
    const Vec3 dir = Unit(direction);
    edgewalk::PlaneWalk walk{};
    walk.edge_14 = -1;
    edgewalk::Walk(area, point, dir, 0, r22::g_snapFilter, kSurfaceWalk, walk, nullptr, radius + radius);
    float result = radius;
    Vec3 centre;
    if (walk.done_10) {
        result = walk.travelled_18 * 0.5f;
        centre = Plus(point, Times(dir, result));
    } else {
        centre = Plus(point, Times(direction, radius));
    }
    Vec3 wall;
    if (!edgewalk::FindNearestWall(area, centre, r22::g_snapFilter, wall, result)) result = Length(Minus(wall, centre));
    return result;
}

// @func 0x0069748C WalkerBehavior::TurnCircles
void WalkerBehavior::TurnCircles(const Vec3& goal, TurnCircle& left, TurnCircle& right) const {
    small3::Mat44 frame;
    TargetFrame(frame);
    const Vec3 side = Row(frame, 1), normal = Row(frame, 2);
    const area::Area* area = LastWindowArea(*frames_58);
    const float preferred = agent_4->tune_4->preferredTurningRadius_B8;

    left.radius_C = FreeTurnRadius(goal, side, area, preferred);
    left.centre_0 = Plus(goal, Times(side, left.radius_C));
    left.normal_10 = normal;
    right.radius_C = FreeTurnRadius(goal, Times(side, -1.0f), area, preferred);
    right.centre_0 = Minus(goal, Times(side, right.radius_C));
    right.normal_10 = normal;
}

// @func 0x0069764C WalkerBehavior::ApproachPoint
Vec3 WalkerBehavior::ApproachPoint(const Vec3& goal) {
    BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    const bool circular = tune.useCircularApproach_B4 && !range_9C.enabled_8 && range_9C.checkFacing_A && !flag_240;

    if (!circular) {
        // Back off from the goal against the arrival direction by the stopping distance
        // (between one and six radii), as far as the mesh allows.
        const float radius = tune.radius_8.radius;
        const float braking = tune.speed_0 * tune.speed_0 / (tune.pathAcc_2C * 3.0f);
        const float backOff = std::min(std::max(braking, radius), radius * 6.0f);
        const FrameHistory& window = *frames_58;
        const int32_t last = static_cast<int32_t>(window.records_BB8.buffer_4.count) - 1;
        const Vec3 arrival = Rotate(window.frames_FA8[last], Unit(field_88));
        edgewalk::PlaneWalk walk{};
        walk.edge_14 = -1;
        edgewalk::Walk(LastWindowArea(window), goal, Times(arrival, -1.0f), 0, r22::g_snapFilter, kSurfaceWalk, walk,
                       nullptr, backOff);
        return Minus(goal, Times(arrival, walk.travelled_18));
    }

    small3::Mat44 target;
    TargetFrame(target);
    const Vec3 forward = Row(target, 0), normal = Row(target, 2);
    const Vec3 here = frames_58 ? small3::TransformPoint(frames_58->frames_FA8[frames_58->current_1368],
                                                         agent.point_10.position_4)
                                : agent.point_10.position_4;

    TurnCircle left{}, right{};
    TurnCircles(goal, left, right);
    // Keep the circle already chosen while approaching; otherwise take the one on the side
    // the agent comes from.
    bool useLeft;
    if (field_21C != 0.0f)
        useLeft = field_238 > 0.0f;
    else
        useLeft = Dot3(Cross3(forward, Minus(here, goal)), normal) > 0.0f;
    const TurnCircle& circle = useLeft ? left : right;
    const Vec3 centre = circle.centre_0;
    const float radius = circle.radius_C;

    // NOTE: the original also builds the contact frame at the agent in window space here and
    // never reads it.
    const Vec3 toCentre = Minus(centre, here);
    const float angle = std::acos(std::min(std::max(radius / Length(toCentre), -1.0f), 1.0f));
    const Vec3 down = Times(normal, -1.0f);
    small3::Mat44 turnA, turnB;
    small3::BuildTransform(turnA, QuatFromAxisAngle(angle, down), {0, 0, 0});
    small3::BuildTransform(turnB, QuatFromAxisAngle(-angle, down), {0, 0, 0});
    Vec3 spoke = Times(toCentre, -1.0f);
    spoke = Times(Unit(Minus(spoke, Times(normal, Dot3(spoke, normal)))), radius);
    const Vec3 tangentA = Plus(centre, Rotate(turnA, spoke));
    const Vec3 tangentB = Plus(centre, Rotate(turnB, spoke));

    field_228 = centre;
    approachTangentA_280 = tangentA;
    approachTangentB_28C = tangentB;
    field_234 = radius;

    // Prefer the tangent behind the goal (against its forward axis) when the other is ahead;
    // otherwise the nearer one when A is behind, the farther one when it is not.
    const float alongA = Dot3(forward, Unit(Minus(tangentA, goal)));
    const float alongB = Dot3(forward, Unit(Minus(tangentB, goal)));
    const bool aBehind = alongA < 0.0f;
    if (aBehind && alongB > 0.0f) return tangentA;
    if (alongB < 0.0f && alongA > 0.0f) return tangentB;
    const Vec3 da = Minus(tangentA, goal), db = Minus(tangentB, goal);
    const float distA = Dot3(da, da), distB = Dot3(db, db);
    if (aBehind) return distA <= distB ? tangentA : tangentB;
    return distA > distB ? tangentA : tangentB;
}

// @func 0x00697F0C WalkerBehavior::NextWaypoint
// NOTE: the original refreshes the corners with no window as well (it then relies on them
// not being dirty).
bool WalkerBehavior::NextWaypoint(Vec3& out, Vec3* corner, bool* cornerIsGoal, float clearance) {
    BehaviourAgent& agent = *agent_4;
    const Vec3 here = frames_58 ? small3::TransformPoint(frames_58->frames_FA8[frames_58->current_1368],
                                                         agent.point_10.position_4)
                                : agent.point_10.position_4;
    if (frames_58) UpdateCorners(2, *frames_58, small3::Segment{field_6C, field_78}, here, clearance);

    const Vec3 first = slotA_B8.vector_0;
    out = first;
    if (corner) *corner = first;
    if (cornerIsGoal) *cornerIsGoal = slotA_B8.flag_14 != 0;

    if (slotA_B8.flag_14) {
        if (!flag_152) return false;
        out = ApproachPoint(first);
        return true;
    }
    if (!flag_152 || !agent.tune_4->useCircularApproach_B4 || range_9C.enabled_8 || !range_9C.checkFacing_A ||
        flag_240 || field_108 != 2 || !slotB_E0.flag_14)
        return false;

    // The corner before the goal: cut it when it lies inside the goal's turning circle and
    // the circle's tangent point is on the other side of the line to the corner.
    const Vec3 goal = slotB_E0.vector_0;
    small3::Mat44 target;
    TargetFrame(target);
    const float side = Dot3(Cross3(Row(target, 0), Minus(here, goal)), Row(target, 2));
    TurnCircle left{}, right{};
    TurnCircles(goal, left, right);
    const TurnCircle& circle = side > 0.0f ? left : right;
    const Vec3 offset = Minus(first, circle.centre_0);
    if (Dot3(offset, offset) >= circle.radius_C * circle.radius_C) return false;

    const Vec3 tangent = ApproachPoint(goal);
    const Vec3 toCorner = Minus(first, here);
    const Vec3 goalSide = Cross3(toCorner, Minus(goal, here));
    if (IsZero(goalSide)) return false;
    const Vec3 tangentSide = Cross3(toCorner, Minus(tangent, here));
    if (IsZero(tangentSide)) return false;
    if (Dot3(goalSide, tangentSide) >= 0.0f) return false;
    out = tangent;
    return true;
}

}  // namespace navpower::r23

#include <cfloat>

#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavRound26.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSpace.h"

namespace navpower::r23 {

WalkerSettings g_walkerSettings;

// @func 0x00690528 WalkerBehavior::DrawTurningCircles
void WalkerBehavior::DrawTurningCircles() {
    const float speed = std::sqrt(velocity_14.x * velocity_14.x + velocity_14.y * velocity_14.y +
                                  velocity_14.z * velocity_14.z);
    const float radius = speed * speed / (agent_4->tune_4->pathAcc_2C * 3.0f);
    small3::Mat44 left, right;
    GetTransform(&left);
    right = left;
    small3::TranslateLocal(left, Vec3{0, radius, 0});
    small3::TranslateLocal(right, Vec3{0, -radius, 0});
    const small3::Mat44& frame = agent_4->space_0->toWorld_3C;
    debugdraw::DrawCircle(frame, left, radius, g_walkerSettings.turnCircleColour_94);
    debugdraw::DrawCircle(frame, right, radius, g_walkerSettings.turnCircleColour_94);
}

// @func 0x0068FCBC RvoConeRecord::Draw
void RvoConeRecord::Draw(const BehaviourAgent& agent) const {
    const small3::Rgba rgba = small3::DebugColorFromFlags(static_cast<uint32_t>(moverId_0));
    debugdraw::Colour colour{rgba.r, rgba.g, rgba.b, rgba.a};
    if (colour == g_walkerSettings.coneColourToReplace_74) colour = g_walkerSettings.coneColourReplacement_B4;
    const small3::Mat44& frame = agent.space_0->toWorld_3C;
    debugdraw::DrawText(frame, origin_2C, "yourID=%d #wedges=%d", moverId_0, windowCount_3C);
    if (touched_4) return;
    debugdraw::DrawCircleAt(frame, origin_2C, agent.contact_7C.EffectiveUp(), speed_38, colour);
    auto line = [&](const Vec3& a, const Vec3& b) {
        const Vec3 points[2] = {a, b};
        debugdraw::DrawLines(frame, points, 2, colour);
    };
    line(tangentA_8, apex_20);
    line(tangentB_14, apex_20);
    const Vec3* flagged[4] = {&hitStart_40, &hitEnd_4C, &extra_58, &extra_64};
    for (int i = 0; i < 4; ++i)
        if (flags_70[i]) line(origin_2C, *flagged[i]);
}

// @func 0x00690068 RvoProbeRecord::Draw
void RvoProbeRecord::Draw(const BehaviourAgent& agent, const small3::Mat44* frame) const {
    Vec3 obstacle = obstacle_8, origin = origin_20, direction = direction_14;
    if (frame) {
        obstacle = small3::TransformPoint(*frame, obstacle);
        origin = small3::TransformPoint(*frame, origin);
        const auto& m = frame->m;
        const Vec3 d = direction;
        direction = {d.x * m[0][0] + d.y * m[1][0] + d.z * m[2][0], d.x * m[0][1] + d.y * m[1][1] + d.z * m[2][1],
                     d.x * m[0][2] + d.y * m[1][2] + d.z * m[2][2]};
    }
    const float length = small2::GetCurrentContextValue() * 5.0f;
    direction = {direction.x * length, direction.y * length, direction.z * length};
    const small3::Mat44& world = agent.space_0->toWorld_3C;
    const debugdraw::Colour& colour = g_walkerSettings.probeColour_84;
    debugdraw::DrawCircleAt(world, origin, agent.contact_7C.EffectiveUp(), reach_2C, colour);
    if (blocked_4) {
        const Vec3 points[2] = {obstacle, {obstacle.x + direction.x, obstacle.y + direction.y, obstacle.z + direction.z}};
        debugdraw::DrawLines(world, points, 2, colour);
    }
    debugdraw::DrawAxes(world, obstacle);
}

// @func 0x006961B8 WalkerBehavior::ShouldDropApproach
bool WalkerBehavior::ShouldDropApproach(const Vec3& corner, const Vec3& waypoint, bool lenient) const {
    const BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    const Vec3 here = frames_58 ? small3::TransformPoint(frames_58->frames_FA8[frames_58->current_1368],
                                                         agent.point_10.position_4)
                                : agent.point_10.position_4;
    const Vec3 toCorner = Minus(corner, here), toWaypoint = Minus(waypoint, here);
    const float agentRadius = tune.radius_8.radius;

    if (lenient) {
        if (tune.preferredTurningRadius_B8 >= agentRadius && field_234 < agentRadius * 0.5f) return true;
        const Vec3 fromCentre = Minus(here, field_228);
        const float inner = field_234 * 0.9f;
        if (Dot3(fromCentre, fromCentre) < inner * inner) return true;
    }
    const float kCos70 = std::cos(1.2217305f);
    if (Dot3(Unit(toCorner), Unit(toWaypoint)) < kCos70 && (!lenient || field_21C != 0.0f)) return true;

    const Vec3 apart = Minus(corner, waypoint);
    const float distance = Length(apart);
    if (!lenient) {
        // Sideways offset (in the XY plane) of the waypoint direction from the corner line.
        const Vec3 across = Unit(Vec3{-apart.y, apart.x, 0.0f});
        if (std::fabs(Dot3(across, toWaypoint)) < distance * 0.25f) return true;
    }
    return distance < agentRadius * 0.1f;
}

// @func 0x006983BC WalkerBehavior::RefreshSteeringTarget
void WalkerBehavior::RefreshSteeringTarget(float clearance) {
    BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    auto circular = [&] { return tune.useCircularApproach_B4 && !range_9C.enabled_8 && range_9C.checkFacing_A; };

    Vec3 waypoint, corner;
    bool cornerIsGoal = false;
    const bool approach = NextWaypoint(waypoint, &corner, &cornerIsGoal, clearance);
    bool useWaypoint = true;
    if (approach && ShouldDropApproach(corner, waypoint, circular() && !flag_240)) {
        useWaypoint = false;
        if (circular() && !flag_240) {
            // Retry with the plain stand-off point instead of the turning circle.
            flag_240 = 1;
            NextWaypoint(waypoint, &corner, &cornerIsGoal, clearance);
            useWaypoint = !ShouldDropApproach(corner, waypoint, false);
        }
        if (!useWaypoint) flag_152 = 0;
    }
    if (useWaypoint && flag_152) {
        flag_2C = 0;
        field_30 = waypoint;
    } else {
        flag_2C = cornerIsGoal ? 1 : 0;
        field_30 = corner;
    }

    const CornerRequest request{1, g_walkerSettings.cornerDistance_4, 0, 0};
    const spatial::PodArray<r26::LocalCorner>* corners = agent.targets_64->NextCorners(request);
    if (corners && corners->count) {
        field_4C = corners->data[0].position_0;
        flag_48 = corners->data[0].flag_C;
    }
    field_3C = corner;

    if (!g_walkerSettings.drawTargets_120) return;
    small3::Mat44 identity{};  // NOTE: an identity matrix global (0x011ADAC8) in the original
    for (int i = 0; i < 4; ++i) identity.m[i][i] = 1.0f;
    auto drawMarker = [&](const Vec3& p, const debugdraw::Colour& colour) {
        const float h = small2::GetCurrentContextValue() * 0.05f;
        const small3::Segment box{{p.x - h, p.y - h, p.z - h}, {p.x + h, p.y + h, p.z + h}};
        debugdraw::DrawBox(agent.space_0->toWorld_3C, identity, box, colour);
    };
    drawMarker(corner, g_walkerSettings.cornerColour_64);
    if (approach && flag_152) drawMarker(waypoint, g_walkerSettings.goalColour_14);
}

}  // namespace navpower::r23

#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavMoverTypes.h"
#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::r23 {

// @func 0x006987B8 WalkerBehavior::SetWalkGoal
// NOTE: RefreshSteeringTarget gets the caller's floating-point argument register as its
// corner clearance in the original (whatever was left there); the port passes 0 (no inset).
void WalkerBehavior::SetWalkGoal(const navpower::WalkGoal& goal, const r8::RangeSettings& range) {
    BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    constexpr float kDegToRad = 0.017453292f;

    cornerRefresh_218 = 0.5f;
    agent.targets_64->NextCorners(CornerRequest{1, g_walkerSettings.cornerDistance_4, 0, 0});
    int32_t areaCount = 0;
    const spatial::PodArray<const area::Area*>* areas = agent.targets_64->UpdatedAreaPath(&areaCount);
    const area::Area* lastArea = areas->data[areaCount - 1];

    // The goal segment (kept on the path's last area), final facing and arrival settings.
    flag_84 = goal.face_18;
    field_88 = goal.faceDir_1C;
    maxTurnDegrees_94 = goal.faceToleranceDegrees_28;
    flag_98 = goal.atLinkAlready_2C;
    field_6C = spatial::ClosestPointOnArea(*lastArea, goal.from_0, nullptr);
    field_78 = spatial::ClosestPointOnArea(*lastArea, goal.to_C, nullptr);
    range_9C = range;
    flag_10C = 1;

    delete frames_58;
    frames_58 = nullptr;
    list_5C.Release();
    Position();  // NOTE: evaluated and discarded by the original
    RefreshFrames(true);
    flag_152 = goal.face_18 && !range.enabled_8;
    RefreshSteeringTarget(0.0f);

    // How far the agent has to turn to head for the new target.
    const Vec3 target = frames_58 ? small3::TransformPoint(frames_58->frames_BE8[frames_58->current_1368], field_30)
                                  : field_30;
    const r18::HeadingRequest request{static_cast<uint32_t>(agent.facing_6C), agent.facingPoint_70};
    const float turnAngle = agent.contact_7C.HeadingAngleFrom(r18::RequestedHeading(request, Position(), target));

    // A fast mover with nobody close ahead in the direction of the target restarts from rest.
    spatial::PodArray<SteeringObstacle> obstacles;
    GatherObstacles(obstacles);
    navpower::Mover& mover = MoverOf(agent);
    if (mover.stayTime_2D8 > 2.0f) {
        const Vec3 here = frames_58 ? small3::TransformPoint(frames_58->frames_FA8[frames_58->current_1368], Position())
                                    : Position();
        const float dx = field_30.x - here.x, dy = field_30.y - here.y;
        const replay::RadiusData& own = tune.radius_8;
        const float reach = own.radius + own.outerCushion + own.innerCushion;
        bool crowded = false;
        for (int32_t i = 0; i < obstacles.count && !crowded; ++i) {
            const SteeringObstacle& o = obstacles.data[i];
            const float ox = o.position_0.x - here.x, oy = o.position_0.y - here.y;
            if (dx * ox + dy * oy <= 0.0f) continue;  // behind
            const float other = o.radii_18[0] + o.radii_18[1] + o.radii_18[2];
            crowded = reach + other + reach * 0.5f > std::sqrt(ox * ox + oy * oy);
        }
        if (!crowded) mover.stayTime_2D8 = 0.0f;
    }

    // Pick the walker state.
    const refs::RefBlock* leader = mover.leader_2A0;
    const Vec3& offset = mover.followOffset_2A8;
    const bool following = leader && leader->object_0 && Dot3(offset, offset) > 0.0009765625f;
    if (following && mover.followFrame_288[1] > 0.0f) {
        if (state_120 != 2) SetState(2);
    } else if (goal.atLinkAlready_2C) {
        SetState(2);
        agent.contact_7C.FaceFixedDirection(range.checkFacing_A ? range.vector_C : agent.contact_7C.DirectionAtAngle());
    } else {
        const bool uTurnAllowed = !flag_164 && tune.enableUTurn_D8 && agent.facing_6C <= 1;
        if (state_120 <= 1 || state_120 == 4) {
            if (!uTurnAllowed && std::fabs(turnAngle) > tune.whenStoppedAngle_C8 * kDegToRad)
                SetState(1);  // turn on the spot first
            else
                SetState(2);
        } else if (state_120 == 2 || state_120 == 3) {
            if (!uTurnAllowed && std::fabs(turnAngle) > tune.whenMovingAngle_C4 * kDegToRad) {
                flags_128[0] = 1;  // arrive, then turn
                SetState(3);
            } else {
                SetState(2);
            }
        }
    }

    field_21C = field_220 = 0.0f;
    field_224 = -1.0f;
    field_228 = {0, 0, 0};
    flag_124 = 0;
    flag_240 = 0;
    field_238 = 0.0f;
    field_23C = -1.0f;
    field_234 = 0.0f;
    obstacles.Release();
}

}  // namespace navpower::r23

namespace navpower::r23 {

// @func 0x00694A0C WalkerBehavior::CannotStopBeforeObstacle
bool WalkerBehavior::CannotStopBeforeObstacle(bool check, const SteeringObstacleList& obstacles) const {
    if (!check || range_9C.flag_9) return false;
    const BehaviourAgent& agent = *agent_4;
    const small3::Mat44* toLocal = frames_58 ? &frames_58->frames_FA8[frames_58->current_1368] : nullptr;
    const Vec3 here = toLocal ? small3::TransformPoint(*toLocal, agent.point_10.position_4) : agent.point_10.position_4;
    if (!(range_9C.range_0 > Length(Minus(field_30, here)))) return false;

    const Vec3 velocity = toLocal ? Rotate(*toLocal, velocity_14) : velocity_14;
    const replay::MoverTune& tune = *agent.tune_4;
    const float stopping = Dot3(velocity, velocity) / (tune.startStopAcc_1C + tune.startStopAcc_1C);
    const float reach = tune.radius_8.radius + tune.radius_8.outerCushion + tune.radius_8.innerCushion;
    return stopping > FirstObstacleAlongRay(here, velocity, reach, obstacles);
}

}  // namespace navpower::r23
