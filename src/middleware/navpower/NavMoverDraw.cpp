// Debug drawing of the movers.
#include <algorithm>
#include <cmath>
#include <limits>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound22.h"
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound26.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavStatics.h"
#include "middleware/navpower/NavSweepPrune.h"

namespace navpower {

namespace {

using debugdraw::Colour;
using small::Vec3;
using small3::Mat44;

constexpr Mat44 kIdentity{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
constexpr Colour kRed{1, 0, 0, 1}, kBlue{0, 0, 1, 1}, kCyan{0, 1, 1, 1}, kYellow{1, 1, 0, 1};
constexpr Colour kWhite{1, 1, 1, 1}, kOrange{1, 0.5f, 0, 1}, kViolet{0.5f, 0, 1, 1}, kGrey{0.5f, 0.5f, 0.5f, 1};
constexpr float kFullTurn = 6.2831855f;

Vec3 Plus(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Minus(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Times(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 Unit(const Vec3& v) {
    const float len = std::sqrt(Dot(v, v));
    return len >= 1.0842022e-19f ? Times(v, 1.0f / len) : Vec3{0, 0, 0};
}
Vec3 Row(const Mat44& m, int r) { return {m.m[r][0], m.m[r][1], m.m[r][2]}; }
Mat44 MovedAlongUp(Mat44 m, float height) {
    small3::TranslateLocal(m, {0, 0, height});
    return m;
}
// A frame at `position` whose z axis is `up`.
Mat44 Upright(const Vec3& position, const Vec3& up) {
    const Vec3 side = Unit(Cross(up, std::fabs(up.x) > std::fabs(up.y) ? Vec3{0, 1, 0} : Vec3{1, 0, 0}));
    Mat44 m;
    small3::BuildAffine(m, side, Cross(up, side), up, position);
    return m;
}
small3::Segment BoxAround(const Vec3& c, float half) {
    return {{c.x - half, c.y - half, c.z - half}, {c.x + half, c.y + half, c.z + half}};
}
// `position` raised by `units` context units along the system up vector (label positions).
Vec3 Raised(const Vec3& position, float units) {
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    return Plus(position, Times(up, small2::GetCurrentContextValue() * units));
}

// Draws one mover, everything placed by its space.
class MoverPainter {
public:
    explicit MoverPainter(Mover& mover)
        : mover_(mover), tune_(*mover.activeTune_2F0), frame_(mover.space_10->toWorld_3C),
          position_(mover.behaviours_2F4.active_18->Position()) {
        const float* c = mover.overrideColor_44C;
        colour_ = c[0] != 0.0f || c[1] != 0.0f || c[2] != 0.0f ? Colour{c[0], c[1], c[2], c[3]} : kWhite;
    }

    const Vec3& Position() const { return position_; }

    void Body();
    void Radii();
    void Label(float raise, const char* format, uint32_t value) const {
        debugdraw::DrawText(frame_, Raised(position_, raise), format, value);
    }
    void Name() const {
        const char* name = mover_.debugName_310 ? mover_.debugName_310 : "";
        debugdraw::DrawText(frame_, Raised(position_, 0.85f), "\n%s", name);
    }
    void State() const;
    void Goal() const;
    void Followers() const;
    void Speeds() const;
    void Arrivals() const;
    void ClientMotion() const;
    void Corners(bool labels, const Colour& colour) const;

private:
    void Line(const Vec3& from, const Vec3& to, const Colour& colour) const {
        const Vec3 line[2] = {from, to};
        debugdraw::DrawLines(frame_, line, 2, colour);
    }
    void Box(const Vec3& centre, float half, const Colour& colour) const {
        debugdraw::DrawBox(frame_, kIdentity, BoxAround(centre, half), colour);
    }
    void Shape(const Mat44& at, float height) const;
    void Facing(const Mat44& at, float height) const;

    Mover& mover_;
    const replay::MoverTune& tune_;
    const Mat44& frame_;
    Vec3 position_;
    Colour colour_;
};

// The body cylinder, drawn by what the mover is doing: solid red off the graph, a solid lower
// half when frozen, a solid middle ring when only its translation is, solid as a puppet,
// striped when blocked, ribbed when the client moves it, plain otherwise.
void MoverPainter::Shape(const Mat44& at, float height) const {
    const float radius = tune_.radius_8.radius;
    constexpr uint32_t kAllParts = debugdraw::kCylinderTop | debugdraw::kCylinderSides | debugdraw::kCylinderBottom;
    const bool puppet = mover_.behaviours_2F4.mode_0 == kMoverModePuppet;
    if (mover_.createdOffGraph_14) {
        const float* q = mover_.rotation_45C;
        Mat44 created;
        small3::BuildTransform(created, {q[0], q[1], q[2], q[3]}, position_);
        debugdraw::DrawSolidCylinderSegment(frame_, created, height, radius, kRed, 0, kFullTurn, 16, kAllParts);
    } else if (mover_.flags_388 & Mover::kFlagFrozen) {
        const float half = height * 0.5f;
        debugdraw::DrawSolidCylinderSegment(frame_, at, half, radius, colour_, 0, kFullTurn, 16, kAllParts);
        debugdraw::DrawCylinder(frame_, MovedAlongUp(at, half), half, radius, colour_, 16);
    } else if (mover_.flags_388 & Mover::kFlagTranslationFrozen) {
        debugdraw::DrawCylinder(frame_, at, height, radius, colour_, 16);
        debugdraw::DrawSolidCylinderSegment(frame_, MovedAlongUp(at, height * 0.5f), height * 0.25f, radius, colour_, 0,
                                            kFullTurn, 16, debugdraw::kCylinderSides);
    } else if (puppet) {
        debugdraw::DrawSolidCylinderSegment(frame_, at, height, radius, colour_, 0, kFullTurn, 16, kAllParts);
    } else if (mover_.IsBlocked()) {
        debugdraw::DrawStripedCylinder(frame_, at, height, radius, colour_);
    } else if (tune_.clientMotion_FC) {
        debugdraw::DrawCylinder(frame_, at, height, radius, colour_, 8);
        debugdraw::DrawCylinderRibs(frame_, at, height, radius, colour_, 8);
    } else {
        debugdraw::DrawCylinder(frame_, at, height, radius, colour_, 16);
    }
}

// How the mover chooses its facing: a narrow front wedge when it looks where it goes, an open
// lid (missing the front) when it looks at a point or a direction, plus an arrow for a
// direction, a hovering ring for forced client motion and a front panel while it moves in a
// direction.
void MoverPainter::Facing(const Mat44& at, float height) const {
    const float radius = tune_.radius_8.radius;
    const r23::BehaviourAgent& agent = mover_.agent_138;
    if (agent.facing_6C == kFaceDirectionOfTravel || agent.facing_6C == kFaceStrictlyDirectionOfTravel) {
        debugdraw::DrawSolidCylinderSegment(frame_, at, height, radius, colour_, -0.2f, 0.2f, 1,
                                            debugdraw::kCylinderTop | debugdraw::kCylinderSides);
    } else {
        debugdraw::DrawSolidCylinderSegment(frame_, at, height, radius, colour_, 0.2f, kFullTurn - 0.2f, 16,
                                            debugdraw::kCylinderTop);
        if (agent.facing_6C == kFaceDirection) {
            const Vec3 from = Row(MovedAlongUp(at, height + radius * 0.15f), 3);
            const Vec3 to = Plus(from, Times(Unit(agent.facingPoint_70), small2::GetCurrentContextValue()));
            debugdraw::DrawArrowHead(frame_, from, to, colour_);
        }
    }
    if (mover_.forceClientMotion_2E8) {
        const Mat44 above = MovedAlongUp(at, height + radius * 0.25f);
        debugdraw::DrawCircleAt(frame_, Row(above, 3), Row(above, 2), radius, colour_);
    }
    if (mover_.behaviours_2F4.mode_0 == r23::BehaviourSlots::kMoveInDirection) {
        const float x = radius * std::cos(0.4f), y = radius * std::sin(0.4f);
        const Vec3 topLeft = small3::TransformPoint(at, {x, y, height});
        const Vec3 topRight = small3::TransformPoint(at, {x, -y, height});
        const Vec3 bottomLeft = small3::TransformPoint(at, {x, y, 0});
        const Vec3 bottomRight = small3::TransformPoint(at, {x, -y, 0});
        debugdraw::DrawTriangle(frame_, bottomLeft, topLeft, topRight, colour_);
        debugdraw::DrawTriangle(frame_, bottomLeft, topRight, bottomRight, colour_);
    }
}

void MoverPainter::Body() {
    if (mover_.agentFlag_144) colour_ = kYellow;
    Mat44 at;
    mover_.behaviours_2F4.active_18->GetTransform(&at);
    position_ = Row(at, 3);

    // As tall as the plan layer's agents, standing on the cylinder's lifted base.
    const float radius = tune_.radius_8.radius;
    const area::PlanLayer* layer = mover_.agent_138.PlanLayer();
    const float height = std::max(layer ? layer->height_10 - radius : radius * 2.0f,
                                  small2::GetCurrentContextValue() * 0.2f);
    at = MovedAlongUp(at, radius);
    Shape(at, height);

    // A stand down to the ground and a foot pointing forward.
    const Vec3 ground = Minus(Row(at, 3), Times(Row(at, 2), radius));
    Line(Row(at, 3), ground, colour_);
    Line(ground, Plus(ground, Times(Row(at, 0), radius * 0.5f)), colour_);
    if (!mover_.createdOffGraph_14) Facing(at, height);
}

void MoverPainter::Radii() {
    Mat44 at;
    mover_.behaviours_2F4.active_18->GetTransform(&at);
    const sap::Body& body = *mover_.agent_138.repulsor_60;
    at.m[3][0] = body.position_10.x;
    at.m[3][1] = body.position_10.y;
    at.m[3][2] = body.position_10.z;
    debugdraw::DrawRadiusCircles(frame_, at, body.radius_28, body.outerCushion_2C, body.innerCushion_30);
}

void MoverPainter::State() const {
    const bool turning = mover_.GetGoal(nullptr);
    const bool frozen = (mover_.flags_388 & Mover::kFlagFrozen) != 0;
    debugdraw::DrawText(frame_, position_, "%s", frozen ? "Freeze " : mover_.behaviours_2F4.active_18->GetStateName());
    if (turning) debugdraw::DrawText(frame_, Raised(position_, 0.5f), "Turning");
}

// The reachable goal point (orange), the point asked for (red), the wanted arrival direction
// and, around the goal, the arrival circles.
void MoverPainter::Goal() const {
    const float half = small2::GetCurrentContextValue() * 0.25f;
    const Vec3& goal = mover_.startPos_320;
    Line(goal, mover_.prevPos_338, kRed);
    Box(mover_.prevPos_338, half, kRed);
    Line(position_, goal, kRed);
    Box(goal, half, kOrange);

    const r8::RangeSettings& range = mover_.range_36C;
    if ((mover_.flags_388 & Mover::kFlagHasGotoGoal) && range.checkFacing_A) {
        Mat44 at;
        mover_.behaviours_2F4.active_18->GetTransform(&at);
        const Vec3 from = Plus(goal, Times(Row(at, 2), half));
        debugdraw::DrawArrow(frame_, from, Plus(from, Times(range.vector_C, small2::GetCurrentContextValue())), kYellow);
    }
    const r23::WeakProxy* proxy = mover_.agent_138.targets_64->resolvedSecondArea_90;
    if (!proxy || !proxy->target_0) return;
    const auto& area = *reinterpret_cast<const area::Area*>(proxy->target_0);
    const Vec3 up = r23::EffectiveUpForArea(area, *mover_.agent_138.contact_7C.settings_4);
    const Mat44 at = Upright(goal, up);
    debugdraw::DrawCircle(frame_, at, range.range_0, kOrange);
    debugdraw::DrawSpokes(frame_, at, range.range_0, 5, range.enabled_8 != 0, kOrange);
    if (range.arriveRadius_4 > 0.0f) debugdraw::DrawCircle(frame_, at, range.arriveRadius_4, kYellow);
}

// A follower's rank (and, flocking, its state); around a leader the follow distance.
void MoverPainter::Followers() const {
    const r23::WeakProxy* proxy = mover_.agent_138.point_10.area_10;
    const auto* leader = mover_.leader_2A0 ? static_cast<const Mover*>(mover_.leader_2A0->object_0) : nullptr;
    if (leader && leader->followers_4B8) {
        const api::FollowerList& list = *leader->followers_4B8;
        mover_.DrawFollowRank(frame_, position_);
        if (list.formation_10.formation == 1) {
            const char* const kStates[4] = {"FollowState=Uninitialized", "FollowState=Idle", "FollowState=Homing",
                                            "FollowState=NearGoal"};
            const api::FollowerEntry* entry = list.Find(&mover_);
            const uint32_t state = entry && entry->flockState_10 < 4 ? entry->flockState_10 : 0;
            debugdraw::DrawText(frame_, Raised(position_, 0.5f), kStates[state]);
        }
    }
    if (mover_.followers_4B8 && proxy && proxy->target_0) {
        const Vec3 up = r23::EffectiveUpForArea(*reinterpret_cast<const area::Area*>(proxy->target_0),
                                                *mover_.agent_138.contact_7C.settings_4);
        debugdraw::DrawCircle(frame_, Upright(position_, up), mover_.followers_4B8->formation_10.followDistance, kYellow);
    }
}

void MoverPainter::Speeds() const {
    Vec3 up;
    r22::GetSystemReferenceVector(&up);
    const Vec3 vertical = Times(up, Dot(mover_.velocity_440, up));
    const Vec3 horizontal = Minus(mover_.velocity_440, vertical);
    debugdraw::DrawText(frame_, position_, "spdHorz = %.2f\nspdVert = %.2f",
                        static_cast<double>(std::sqrt(Dot(horizontal, horizontal))),
                        static_cast<double>(std::sqrt(Dot(vertical, vertical))));
}

// Where the mover came to rest: numbered spheres that shrink from three body radii within a
// second (yellow when it was asked to stop, cyan otherwise), each tied to the point it started
// from, and the way between them up to where it is now.
void MoverPainter::Arrivals() const {
    const spatial::PodArray<ArrivalRecord>& arrivals = mover_.arrivals_474;
    const float small = small2::GetCurrentContextValue() * 0.15f;
    for (int32_t i = 0; i < arrivals.count; ++i) {
        const ArrivalRecord& a = arrivals.data[i];
        const float fresh = std::clamp(1.0f - a.age_1C, 0.0f, 1.0f);
        const float radius = small + fresh * (tune_.radius_8.radius * 3.0f - small);
        debugdraw::DrawSphere(frame_, debugdraw::Sphere{a.position_0, radius}, a.wasStopping_18 ? kYellow : kCyan);
        debugdraw::DrawText(frame_, a.position_0, "%u", static_cast<uint32_t>(i));
        Line(a.position_0, a.start_C, kGrey);
        Box(a.start_C, small * 0.5f, kGrey);
    }
    for (int32_t i = 0; i + 1 < arrivals.count; ++i) Line(arrivals.data[i].position_0, arrivals.data[i + 1].position_0, kCyan);
    Line(arrivals.data[arrivals.count - 1].position_0, position_, kCyan);
}

// The desired velocity handed to the client (blue) and the one it reported back (violet).
void MoverPainter::ClientMotion() const {
    const float unit = small2::GetCurrentContextValue();
    const Vec3 desired = Plus(position_, mover_.desiredVel_484);
    const Vec3 client = Plus(position_, mover_.clientVel_490);
    debugdraw::DrawArrow(frame_, position_, desired, kBlue);
    Box(desired, unit * 0.08f, kBlue);
    debugdraw::DrawArrow(frame_, position_, client, kViolet);
    debugdraw::DrawSphere(frame_, debugdraw::Sphere{client, unit * 0.06f}, kViolet);
}

void MoverPainter::Corners(bool labels, const Colour& colour) const {
    spatial::PodArray<r26::LocalCorner> corners{};
    corners.category = r23::g_behaviourCategory;
    if (mover_.NextCorners(corners, std::numeric_limits<int32_t>::max())) {
        Vec3 from = position_;
        for (int32_t i = 0; i < corners.count; ++i) {
            const r26::LocalCorner& corner = corners.data[i];
            Line(from, corner.position_0, colour);
            from = corner.position_0;
            if (!labels) continue;
            const char* const kKinds[3] = {"Corner", "LinkStart", "LinkEnd"};
            if (corner.flag_C)
                debugdraw::DrawText(frame_, corner.position_0, "Goal");
            else if (corner.kind_10 >= 0 && corner.kind_10 <= 2)
                debugdraw::DrawText(frame_, corner.position_0, kKinds[corner.kind_10]);
        }
    }
    corners.Release();
}

}  // namespace

// @func 0x006A6514 Mover::DebugsGoal
bool Mover::DebugsGoal() const {
    return api::System().parts_8->Movers()->featureFlags_20[api::kDrawGoals] || (debugFlags_2B4 & r23::kDebugMoverGoal);
}
// @func 0x006A6220 Mover::DebugsArrivals
bool Mover::DebugsArrivals() const {
    return api::System().parts_8->Movers()->featureFlags_20[api::kDrawArrivals] ||
           (debugFlags_2B4 & r23::kDebugMoverArrivals);
}

// @func 0x00688600 Mover::DebugDraw
void Mover::DebugDraw(const r13::PlaneRegion& view) {
    const uint8_t* features = api::System().parts_8->Movers()->featureFlags_20;
    const auto& plannerFlags = api::System().parts_8->Planner()->flags_24.flags;
    MoverPainter paint(*this);
    const bool visible = !view.Excludes(paint.Position(), activeTune_2F0->radius_8.radius * 5.0f);

    if (features[api::kDrawMovers] && visible) paint.Body();
    if (api::System().parts_8->Navigators()->featureFlags_30[3] && agent_138.repulsor_60 && visible) paint.Radii();
    if (mover_manager::gDrawMoverIds && visible) paint.Label(0.5f, "\nid %d", replayId_140);
    if (features[api::kDrawNames] && visible) paint.Name();
    if ((features[api::kDrawStates] || (debugFlags_2B4 & r23::kDebugMoverState)) && visible) paint.State();
    if (createdOffGraph_14) return;

    const bool following = leader_2A0 && leader_2A0->object_0;
    const bool drawGoal = following ? features[api::kDrawFollowerGoals] != 0 : DebugsGoal();
    if (drawGoal && (behaviours_2F4.mode_0 == r23::BehaviourSlots::kWalker ||
                     behaviours_2F4.mode_0 == r23::BehaviourSlots::kJumping))
        paint.Goal();
    if (plannerFlags[10]) paint.Label(1.2f, "   %08x", activeTune_2F0->linkUsageFlags_80);
    if (client_motion::gDrawFollowerData) paint.Followers();
    if (behaviours_2F4.active_18) behaviours_2F4.active_18->DebugDraw();
    if (r23::g_walkerSettings.drawSpeeds_13C) paint.Speeds();
    if (trail_46C) trail_46C->Draw(space_10->toWorld_3C, kWhite);
    if (!DebugsArrivals())
        arrivals_474.Release();
    else if (arrivals_474.count != 0)
        paint.Arrivals();
    if (plannerFlags[5] && visible) paint.Label(0.5f, "ObstacleFlags=%04x", activeTune_2F0->obstacleBlockageFlags_4C);
    if (activeTune_2F0->clientMotion_FC && features[api::kDrawClientMotion] &&
        behaviours_2F4.mode_0 != kMoverModePuppet && visible)
        paint.ClientMotion();
    if (features[api::kDrawCorners] || client_motion::gDrawNextCorners)
        paint.Corners(client_motion::gDrawNextCorners, features[api::kDrawCorners] ? kYellow : kBlue);
}

namespace r23 {

// @func 0x00684320 MoverRegistry::DebugDraw
void MoverRegistry::DebugDraw(const r13::PlaneRegion& view) {
    for (int32_t i = 0; i < movers_8.count; ++i) movers_8.data[i]->DebugDraw(view);
    if (replay::gWarnOnDivergence && maxDeviation_34 > 0.0f)
        r22::DebugPrintf("replay divergence = %f\n", static_cast<double>(maxDeviation_34));
}

}  // namespace r23
}  // namespace navpower
