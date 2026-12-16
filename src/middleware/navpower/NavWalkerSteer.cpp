// Walker behaviour (r23::WalkerBehavior): the steering terms its step preparation adds up:
// sidestepping towards a free heading, caution near obstacles ahead, flocking, braking to
// arrive and repulsion from overlapping obstacles.
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavRound26.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSpace.h"
#include "middleware/navpower/NavSweepPrune.h"

#include <algorithm>
#include <cmath>

namespace navpower::r23 {

// Per-pair repulsion accelerations (NavBehaviourVirtuals.cpp).
extern const float (*g_repulsionAccelTable)[16][3];

namespace {

constexpr float kTiny = 1.0842022e-19f;        // 2^-63
constexpr float kMinFreeGap = 0.5235988f;      // 30 degrees
constexpr float kGapMargin = 0.2617994f;       // 15 degrees
constexpr float kSidestepEaseAngle = 0.08726646f;  // 5 degrees
constexpr float kDegToRad = 0.017453292f;

Vec3 Plus(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Minus(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Times(const Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross3(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float Length(const Vec3& v) { return std::sqrt(Dot3(v, v)); }
Vec3 UnitOrZero(const Vec3& v) {
    const float len = Length(v);
    return len - kTiny >= 0.0f ? Times(v, 1.0f / len) : Vec3{0, 0, 0};
}
Vec3 RotateByRows(const small3::Mat44& m, const Vec3& v) {
    return {v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0], v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1],
            v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2]};
}
// Distance from 0 to the interval [lo, hi] (0 when it contains 0).
float DistanceFromZero(float lo, float hi) {
    if (hi < 0.0f) return std::fabs(hi);
    if (lo > 0.0f) return std::fabs(lo);
    return 0.0f;
}
// Top speed of the agent's mover (tune speed x speed scale x caution factor x follow weight).
float MaxSpeed(const BehaviourAgent& agent) {
    return agent.tune_4->speed_0 * agent.SpeedScale() * agent.FollowSpeedScale();
}

}  // namespace

// The walker's world-space positions and directions in the unfolded space of its moving
// frame (unchanged without one).
static Vec3 ToFramePoint(const FrameHistory* frames, const Vec3& p) {
    return frames ? small3::TransformPoint(frames->frames_FA8[frames->current_1368], p) : p;
}
static Vec3 ToFrameDirection(const FrameHistory* frames, const Vec3& v) {
    return frames ? RotateByRows(frames->frames_FA8[frames->current_1368], v) : v;
}

// @func 0x0068DA1C WalkerBehavior::SidestepTowardsFreeHeading
Vec3 WalkerBehavior::SidestepTowardsFreeHeading() const {
    const int32_t count = blockedHeadings_244.count;
    if (count == 0) return {0, 0, 0};
    const HeadingArc* arcs = blockedHeadings_244.data;

    // The free gap nearest the current heading (angle 0).
    float bestFrom = 0.0f, bestTo = 0.0f;
    float gapStart = g_walkerSettings.lowest_0;
    for (int32_t i = 0; i < count; ++i) {
        const float gapEnd = arcs[i].from_4;
        if (gapEnd - gapStart >= kMinFreeGap) {
            if (i == 0) {
                bestFrom = gapStart;
                bestTo = gapEnd - kGapMargin;
            } else if (DistanceFromZero(gapStart, gapEnd) < DistanceFromZero(bestFrom, bestTo)) {
                bestFrom = gapStart + kGapMargin;
                bestTo = gapEnd - kGapMargin;
            }
        }
        gapStart = arcs[i].to_0;
    }
    const float lastEnd = g_walkerSettings.cornerDistance_4;
    if (DistanceFromZero(gapStart, lastEnd) < DistanceFromZero(bestFrom, bestTo)) {
        bestFrom = gapStart + kGapMargin;
        bestTo = lastEnd;
    }
    // The heading of that gap closest to the current one.
    float angle = 0.0f;
    if (bestFrom > 0.0f)
        angle = bestFrom;
    else if (bestTo < 0.0f)
        angle = bestTo;

    const BehaviourAgent& agent = *agent_4;
    const SurfaceContact& contact = agent.contact_7C;
    const Vec3 side = Cross3(contact.Row(2), contact.DirectionAtAngle());
    const float push = agent.tune_4->pathAcc_2C * 3.0f;
    if (std::fabs(angle) <= kSidestepEaseAngle) return Times(side, push * (angle / kSidestepEaseAngle));
    return Times(side, angle > 0.0f ? push : -push);
}

// @func 0x00691638 WalkerBehavior::CheckCaution
void WalkerBehavior::CheckCaution(const SteeringObstacleList& obstacles) {
    if (obstacles.count_4 == 0) return;
    BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    if (tune.cautionSpeedX_30 == 1.0f) return;

    const Vec3 pos = ToFramePoint(frames_58, Position());
    const Vec3 heading = ToFrameDirection(frames_58, agent.contact_7C.DirectionAtAngle());
    const float speed = Length(velocity_14);
    const float stopDistance = speed * speed * 0.5f / tune.startStopAcc_1C;

    int32_t hits = 0;
    for (int32_t i = 0; i < obstacles.count_4; ++i) {
        const SteeringObstacle& o = obstacles.data_0[i];
        if (Dot3(Minus(o.position_0, pos), heading) <= 0.0f) continue;  // behind us
        // Our path over the stopping distance, relative to the obstacle's motion.
        const Vec3 velocity = ToFrameDirection(frames_58, velocity_14);
        const float velocityLength = Length(velocity);
        const float t = velocityLength * velocityLength > stopDistance * stopDistance ? stopDistance / velocityLength
                                                                                      : 1.0f;
        const r13::Segment path{pos, Plus(pos, Times(Minus(velocity, o.velocity_C), t))};
        const float distance = r13::DistancePointToSegment(o.position_0, path);
        if (distance == g_walkerSettings.cornerDistance_4) continue;  // NOTE: the "no distance" sentinel
        if (2.0f * (tune.radius_8.radius + o.radii_18[0]) > distance) ++hits;
    }
    if (hits == 0) return;
    cautious_268 = 1;
    navpower::Mover& mover = navpower::MoverOf(agent);
    mover.cautionDistance_2C4 = stopDistance;
    mover.cautionSpeedScale_2C0 = tune.cautionSpeedX_30;
}

// @func 0x00691ABC WalkerBehavior::FlockingAcceleration
Vec3 WalkerBehavior::FlockingAcceleration(const SteeringObstacleList& obstacles) {
    const BehaviourAgent& agent = *agent_4;
    if (agent.flockId_68 == 0 || obstacles.count_4 == 0) return small::g_defaultVector;
    const replay::MoverTune& tune = *agent.tune_4;
    const float reach = tune.maxFlockAccDist_28;
    if (!(reach > 0.0f)) return small::g_defaultVector;

    const Vec3 pos = ToFramePoint(frames_58, Position());
    Vec3 sum{0, 0, 0};
    int32_t mates = 0;
    for (int32_t i = 0; i < obstacles.count_4; ++i) {
        const SteeringObstacle& o = obstacles.data_0[i];
        if (o.flockId_28 != agent.flockId_68) continue;
        const Vec3 d = Minus(o.position_0, pos);
        const float distance = Length(d);
        if (!(distance > 0.0f) || !(distance < reach)) continue;
        const float weight = std::clamp(distance / reach, 0.0f, 1.0f);
        sum = Plus(sum, Times(d, weight * tune.flockAcc_24 / distance));
        ++mates;
        if (g_drawFlockingLines) {
            const Vec3 line[2] = {Position(), o.body_24->position_10};
            const float* c = g_walkerSettings.cornerColour_64;  // NOTE: the same colour slot as the corner box
            debugdraw::DrawLines(agent.space_0->toWorld_3C, line, 2, {c[0], c[1], c[2], c[3]});
        }
    }
    if (mates <= 0) return small::g_defaultVector;
    return Times(sum, 1.0f / static_cast<float>(mates));
}

// @func 0x006953D0 WalkerBehavior::ArrivalBraking
Vec3 WalkerBehavior::ArrivalBraking(float dt, bool force) {
    // Only near a flagged corner (unless forced).
    bool flaggedCorner = false;
    if (!flag_10C) {
        const WalkerSlot* slots[2] = {&slotA_B8, &slotB_E0};
        for (int32_t i = 0; i < static_cast<int32_t>(field_108) && i < 2; ++i)
            if (slots[i]->flag_14) {
                flaggedCorner = true;
                break;
            }
    }
    if (!force && !flaggedCorner) return small::g_defaultVector;

    const BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    const Vec3 velocity = ToFrameDirection(frames_58, velocity_14);
    const float speedSq = Dot3(velocity, velocity);
    if (speedSq < 1.1754944e-38f) return small::g_defaultVector;

    // Remaining path: through the cached corners, or just the target when they are dirty.
    Vec3 target = field_30;
    float remaining = 0.0f;
    if (!flag_10C) {
        Vec3 from = ToFramePoint(frames_58, agent.point_10.position_4);
        const WalkerSlot* slots[2] = {&slotA_B8, &slotB_E0};
        for (int32_t i = 0; i < static_cast<int32_t>(field_108) && i < 2; ++i) {
            remaining += Length(Minus(slots[i]->vector_0, from));
            from = slots[i]->vector_0;
        }
        if (field_108 > 0) target = from;
    }
    const Vec3 pos = ToFramePoint(frames_58, agent.point_10.position_4);

    const float slowDistance = speedSq / (tune.pathAcc_2C * 3.0f);
    if (slowDistance * 4.0f < remaining) return small::g_defaultVector;  // still far from the end
    const float speed = std::sqrt(speedSq);
    const Vec3 dir = Times(velocity, 1.0f / speed);
    const Vec3 toTarget = Minus(target, pos);
    const float along = Dot3(dir, toTarget);
    if (along <= kTiny) return small::g_defaultVector;  // the end is behind us

    // Brake to stop at the end when we could not stop in time at 80% braking and the
    // arrival needs it (range check, or a final turn larger than the walker allows).
    float brake = 0.0f;
    const float stopDistance = speedSq / (2.0f * 0.8f * tune.startStopAcc_1C);
    if (stopDistance > remaining) {
        bool needsStop = range_9C.enabled_8 != 0;
        if (!needsStop && flag_84)
            needsStop = std::fabs(agent.contact_7C.HeadingAngleFrom(field_88)) > maxTurnDegrees_94 * kDegToRad;
        if (needsStop) {
            const float needed = std::clamp(speedSq * 0.5f / remaining, 0.0f, tune.startStopAcc_1C);
            brake = small::ClampToRatio(needed, speed, dt);
        }
    }

    // A target off to the side and inside the turning circle ahead: brake fully.
    float sideBrake = 0.0f;
    const Vec3 side = UnitOrZero(Cross3(g_walkerSettings.up_C4, dir));
    const float lateral = Dot3(toTarget, side);
    if (std::fabs(lateral) < along * 0.5f) {
        const Vec3 centre = lateral > 0.0f ? Plus(pos, Times(side, slowDistance)) : Minus(pos, Times(side, slowDistance));
        const Vec3 d = Minus(centre, target);
        if (Dot3(d, d) < slowDistance * slowDistance) sideBrake = small::ClampToRatio(tune.startStopAcc_1C, speed, dt);
    }
    return Times(dir, -std::max(brake, sideBrake));
}

// @func 0x00695990 WalkerBehavior::RepulsionAcceleration
Vec3 WalkerBehavior::RepulsionAcceleration(const SteeringObstacleList& obstacles, bool findDodge, Vec3* dodge) {
    BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    const navpower::Mover& mover = navpower::MoverOf(agent);
    // Our bulk (scaled while following a live leader).
    float ownBulk = tune.bulk_14;
    if (mover.leader_2A0 && mover.leader_2A0->object_0) ownBulk *= mover.followFrame_288[2];
    const float (*row)[3] = g_repulsionAccelTable ? g_repulsionAccelTable[tune.repulsorType_20] : nullptr;

    const Vec3 velocity = ToFrameDirection(frames_58, tune.clientMotion_FC ? ClientVelocity() : velocity_14);
    const float speed = Length(velocity);
    const float ownAccel[3] = {tune.initialAcc_DC, tune.outerCushionAcc_E0, tune.innerCushionAcc_E4};

    Vec3 acc{0, 0, 0};
    float strongest = 0.0f;
    for (int32_t i = 0; i < obstacles.count_4; ++i) {
        const SteeringObstacle& o = obstacles.data_0[i];
        const Vec3 pos = ToFramePoint(frames_58, Position());
        // Separation in the frame's x/y plane.
        const Vec3 d{pos.x - o.position_0.x, pos.y - o.position_0.y, 0.0f};
        const float distSq = d.x * d.x + d.y * d.y;
        if (!(distSq > 0.0f)) continue;
        const float reach = o.radii_18[0] + o.radii_18[1] + o.radii_18[2] + tune.radius_8.radius +
                            tune.radius_8.outerCushion + tune.radius_8.innerCushion;
        if (!(reach * reach > distSq)) continue;
        const float dist = std::sqrt(distSq);

        const float* accel = row ? row[o.field_2C] : ownAccel;  // initial, outer, inner
        const Vec3 dir = Times(d, 1.0f / dist);
        const float outerPush = small2::RampValue(reach - dist, 0.0f, tune.radius_8.outerCushion, accel[1]);
        const float innerStart = reach - (tune.radius_8.outerCushion + o.radii_18[1]);
        const float innerPush = small2::RampValue(innerStart - dist, 0.0f, tune.radius_8.innerCushion, accel[2]);
        const float stiffness = dist > innerStart ? accel[1] / std::max(tune.radius_8.outerCushion, kTiny)
                                                  : accel[2] / std::max(tune.radius_8.innerCushion, kTiny);
        const float damping = std::sqrt(stiffness);
        const float share = row ? 1.0f : o.body_24->bulk_34 / (ownBulk + o.body_24->bulk_34);
        const float closing = Dot3(dir, Minus(o.velocity_C, velocity));
        const float push = share * (outerPush + accel[0] + innerPush + damping * 0.7f * closing);
        // NOTE: the multiplier scales the running sum, as in the original.
        acc = Times(Plus(acc, Times(dir, push)), o.body_24->field_3C);

        if (!findDodge || !(push > strongest)) continue;
        // Dodge only a pusher ahead of us that is not getting out of the way.
        const float halfMaxSpeed = MaxSpeed(agent) * 0.5f;
        Vec3 heading;
        if (halfMaxSpeed >= speed)
            heading = UnitOrZero(Minus(field_30, pos));
        else
            heading = speed != 0.0f ? Times(velocity, 1.0f / speed) : small::g_defaultVector;
        if (Dot3(heading, dir) >= -0.3f) continue;
        if (Dot3(heading, o.velocity_C) >= MaxSpeed(agent) * 0.5f) continue;
        // Sideways from the pusher, on our side of the heading.
        const bool leftOfHeading = heading.y * d.x - heading.x * d.y >= 0.0f;
        const Vec3 across = leftOfHeading ? Vec3{-dir.y, dir.x, dir.z} : Vec3{dir.y, -dir.x, -dir.z};
        strongest = push;
        *dodge = Times(across, Length(acc) * 0.7f);
    }
    return acc;
}

}  // namespace navpower::r23

namespace navpower::r23 {

// @func 0x00691E64 WalkerBehavior::AvoidancePush
Vec3 WalkerBehavior::AvoidancePush(const ObstacleContact& contact) {
    BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    const SteeringObstacle& o = *contact.obstacle_0;
    const float push = tune.pathAcc_2C * 3.0f;
    const float t = contact.time_4;
    const Vec3 pos = ToFramePoint(frames_58, Position());
    const Vec3 velocity = ToFrameDirection(frames_58, velocity_14);

    // Where the obstacle will be, relative to us, and our left normal (x/y).
    const float relX = o.position_0.x + t * o.velocity_C.x - pos.x;
    const float relY = o.position_0.y + t * o.velocity_C.y - pos.y;
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y);
    const bool moving = speed >= kTiny;
    const float leftX = moving ? -velocity.y / speed : -0.0f;
    const float leftY = moving ? velocity.x / speed : 0.0f;
    const float headX = moving ? velocity.x / speed : 0.0f;
    const float headY = moving ? velocity.y / speed : 0.0f;
    const float otherSpeed = std::sqrt(o.velocity_C.x * o.velocity_C.x + o.velocity_C.y * o.velocity_C.y);
    const bool otherMoving = otherSpeed >= kTiny;
    const float otherX = otherMoving ? o.velocity_C.x / otherSpeed : 0.0f;
    const float otherY = otherMoving ? o.velocity_C.y / otherSpeed : 0.0f;
    const float cosine = headX * otherX + headY * otherY;
    const float lateral = relX * leftX + relY * leftY;  // > 0: it will be on our left

    sap::Body& self = *agent.repulsor_60;
    float sign = 0.0f;  // +1 push left, -1 push right
    if (cosine < -0.7f || otherSpeed == 0.0f) {
        // Head-on (or standing): keep a side once chosen for a near-centred obstacle.
        const float reach = o.radii_18[0] + o.radii_18[1] + o.radii_18[2];
        const uint32_t kept = o.body_24->field_70;
        if (std::fabs(lateral / reach) < 0.1f && kept != 0) {
            self.field_70 = kept;
            sign = kept == 1 ? 1.0f : -1.0f;
        } else if (lateral > 0.0f) {
            self.field_70 = 2;
            sign = -1.0f;
        } else {
            self.field_70 = 1;
            sign = 1.0f;
        }
    } else if (cosine > 0.7f) {
        // Overtaking: compare our side of its line with where it will be.
        const float oLeftX = otherMoving ? -o.velocity_C.y / otherSpeed : -0.0f;
        const float oLeftY = otherMoving ? o.velocity_C.x / otherSpeed : 0.0f;
        const float usX = pos.x + t * velocity.x - o.position_0.x;
        const float usY = pos.y + t * velocity.y - o.position_0.y;
        sign = lateral > usX * oLeftX + usY * oLeftY ? -1.0f : 1.0f;
    } else {
        // Crossing: the bulkier and faster one keeps going.
        const float ourSpeed = Length(velocity);
        const float theirSpeed = Length(o.velocity_C);
        if (tune.bulk_14 >= o.body_24->bulk_34 && ourSpeed > theirSpeed) return {0, 0, 0};
        sign = o.velocity_C.x * leftX + o.velocity_C.y * leftY > 0.0f ? -1.0f : 1.0f;
    }
    const float share = o.body_24->bulk_34 / (o.body_24->bulk_34 + tune.bulk_14);
    return {share * push * sign * leftX, share * push * sign * leftY, 0.0f};
}

// @func 0x006923B4 WalkerBehavior::AvoidOncoming
Vec3 WalkerBehavior::AvoidOncoming(const SteeringObstacleList& obstacles) {
    const replay::MoverTune& tune = *agent_4->tune_4;
    const float ownReach = tune.radius_8.radius + tune.radius_8.outerCushion + tune.radius_8.innerCushion;
    const Vec3 pos = ToFramePoint(frames_58, Position());
    const Vec3 velocity = ToFrameDirection(frames_58, velocity_14);
    const float cornerDx = pos.x - field_3C.x, cornerDy = pos.y - field_3C.y;
    const float cornerDistSq = cornerDx * cornerDx + cornerDy * cornerDy;

    ObstacleContact first;
    float firstTime = g_walkerSettings.cornerDistance_4;
    for (int32_t i = 0; i < obstacles.count_4; ++i) {
        const SteeringObstacle& o = obstacles.data_0[i];
        const float relVx = o.velocity_C.x - velocity.x, relVy = o.velocity_C.y - velocity.y;
        const float relSpeedSq = relVx * relVx + relVy * relVy;
        if (!(relSpeedSq > 0.0f)) continue;
        // Ignore one well inside the arrival radius around the corner.
        const float ox = o.position_0.x - field_3C.x, oy = o.position_0.y - field_3C.y;
        const float obstacleCornerSq = ox * ox + oy * oy;
        const float reach = o.radii_18[0] + o.radii_18[1] + o.radii_18[2];
        const float arrive = range_9C.arriveRadius_4;
        if (reach < arrive && (arrive - reach) * (arrive - reach) > obstacleCornerSq) continue;
        // Not already touching, and nearer than the corner.
        const float total = reach + ownReach;
        const float dx = pos.x - o.position_0.x, dy = pos.y - o.position_0.y;
        const float distSq = dx * dx + dy * dy;
        if (total * total > distSq || cornerDistSq < distSq) continue;
        // Not sitting on the corner itself.
        const float half = o.radii_18[0] * 0.5f;
        if (half * half >= obstacleCornerSq) continue;

        // When does it reach our circle, moving relative to us?
        const float relSpeed = std::sqrt(relSpeedSq);
        const Vec3 origin{o.position_0.x, o.position_0.y, 0.0f};
        const Vec3 dir{relVx / relSpeed, relVy / relSpeed, 0.0f};
        const Vec3 centre{pos.x, pos.y, 0.0f};
        const float along = r18::RayCircleEntry(origin, dir, centre, total * 0.99f);
        if (along >= g_walkerSettings.cornerDistance_4) continue;
        const float time = along / relSpeed;
        if (time >= 0.0f && time < 3.0f && firstTime > time) {
            firstTime = time;
            first = {&o, time};
        }
    }
    return first.obstacle_0 ? AvoidancePush(first) : small::g_defaultVector;
}

}  // namespace navpower::r23

#include "middleware/navpower/NavEdgeWalk.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::r23 {

// @func 0x00699D10 WalkerBehavior::WalkThroughWindow
bool WalkerBehavior::WalkThroughWindow(const Vec3& start, const Vec3& displacement, const FrameHistory& window,
                                       edgewalk::EdgeRef& exit, float& travelled, float& nearCornerDistance) {
    const auto* areas = static_cast<const area::Area* const*>(window.cursorList_136C->buffer_4.data);
    const int32_t areaCount = static_cast<int32_t>(window.cursorList_136C->buffer_4.count);
    int32_t index = window.cursorIndex_1370;

    Vec3 normal = spatial::AreaNormal(*areas[index]);
    Vec3 remaining = Minus(displacement, Times(normal, Dot3(displacement, normal)));  // onto the plane
    Vec3 position = start;
    travelled = 0.0f;
    bool first = true;
    for (;;) {
        const area::Area* current = areas[index];
        normal = spatial::AreaNormal(*current);
        Vec3 end;
        if (!edgewalk::FindExitEdge(position, remaining, current, normal, end, exit)) {
            // Ended inside the area.
            const float lengthSq = Dot3(displacement, displacement);
            travelled = 1.0f / g_walkerSettings.cornerDistance_4 < lengthSq ? std::sqrt(lengthSq) : 0.0f;
            return false;
        }
        const area::Area* next = index + 1 < areaCount ? areas[index + 1] : nullptr;
        const area::Area& exitArea = *exit.area;
        const uint32_t edgeCount = exitArea.EdgeCount();
        const Vec3& edgeStart = exitArea.Corner(static_cast<uint32_t>(exit.edge));
        const Vec3& edgeEnd = exitArea.Corner((static_cast<uint32_t>(exit.edge) + 1) % edgeCount);
        const area::Area* across = reinterpret_cast<const area::Area*>(
            static_cast<uintptr_t>(exitArea.Edges()[exit.edge].link_0));  // NOTE: the edge's neighbour (pointer word)
        if (first && next && across == next) {
            // A first crossing near either end of the edge.
            const float edgeLength = Length(Minus(edgeEnd, edgeStart));
            const float near = std::min(small2::GetCurrentContextValue() * 0.2f, edgeLength * 0.25f);
            if (near > Length(Minus(end, edgeStart)) || near > Length(Minus(end, edgeEnd)))
                nearCornerDistance = Length(Minus(end, start));
        }
        first = false;
        const float step = Length(Minus(end, position));
        travelled += step;
        if (!across || across != next) return true;

        // Into the next area: shorten the move and carry it into that plane.
        const float left = Length(remaining);
        if (left > kTiny) remaining = Times(remaining, (left - step) / left);
        const Vec3 axis = UnitOrZero(Minus(edgeEnd, edgeStart));
        remaining = r13::ReframeAroundAxis(remaining, axis, normal, spatial::AreaNormal(*next));
        position = end;
        ++index;
    }
}

}  // namespace navpower::r23

#include <vector>

namespace navpower::r23 {

namespace {
constexpr float kPi = 3.14159265f;
constexpr float kTwoPi = 6.28318531f;
}  // namespace

// @func 0x006CF1DC InsertHeadingArc
void InsertHeadingArc(spatial::PodArray<HeadingArc>& arcs, const AngleWindow& window) {
    HeadingArc arc{window.upper, window.lower};
    if (arc.from_4 > arc.to_0) arc.to_0 += kTwoPi;
    int32_t at = 0;
    while (at < arcs.count && !(arcs.data[at].from_4 > arc.from_4)) ++at;
    arcs.PushBack(arc);
    for (int32_t i = arcs.count - 1; i > at; --i) arcs.data[i] = arcs.data[i - 1];
    arcs.data[at] = arc;
}

// @func 0x006CF644 MergeHeadingArcs
void MergeHeadingArcs(spatial::PodArray<HeadingArc>& arcs) {
    if (arcs.count == 0) return;
    std::vector<HeadingArc> merged;
    merged.reserve(static_cast<size_t>(arcs.count));
    HeadingArc current = arcs.data[0];
    for (int32_t i = 1; i < arcs.count; ++i) {
        const HeadingArc& arc = arcs.data[i];
        if (arc.from_4 > current.to_0) {
            merged.push_back(current);
            current = arc;
        } else {
            current.from_4 = std::min(current.from_4, arc.from_4);
            current.to_0 = std::max(current.to_0, arc.to_0);
        }
    }
    merged.push_back(current);

    // Wrap-around: the last arc may cover the first ones one turn on.
    if (merged.size() > 1 && merged.back().to_0 >= kPi) {
        const float lastTo = merged.back().to_0;
        float reach = lastTo;
        size_t absorbed = 0;
        while (absorbed + 1 < merged.size() && merged[absorbed].from_4 + kTwoPi <= lastTo) {
            reach = std::max(reach, merged[absorbed].to_0 + kTwoPi);
            ++absorbed;
        }
        merged.erase(merged.begin(), merged.begin() + static_cast<std::ptrdiff_t>(absorbed));
        merged.back().to_0 = reach;
    }

    arcs.count = 0;
    arcs.Reserve(static_cast<int32_t>(merged.size()));
    for (const HeadingArc& arc : merged) arcs.data[arcs.count++] = arc;
}

}  // namespace navpower::r23

namespace navpower::r23 {

// NOTE: NavPower globals 0x00F8DA78 / 0x00F8DA7C (after g_brakeWhenArriving): gains of the
// correction that keeps a circling walker on its approach circle.
float g_circleDistanceGain = 4.0f;
float g_circleRadialGain = 1.0f;

// @func 0x006969F8 WalkerBehavior::CircularApproachAcceleration
Vec3 WalkerBehavior::CircularApproachAcceleration() {
    Vec3 out = small::GetDefaultVector();
    BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    if (!tune.useCircularApproach_B4) return out;
    if (!range_9C.checkFacing_A && field_21C == 0.0f) return out;
    const float radius = field_234;
    if (radius <= kTiny) return out;

    auto dropApproach = [this]() {
        field_21C = field_220 = 0.0f;
        field_224 = -1.0f;
        flag_240 = 0;
        field_228 = {0, 0, 0};
        field_238 = 0.0f;
        field_23C = -1.0f;
        field_234 = 0.0f;
    };
    auto distanceSq = [](const Vec3& a, const Vec3& b) { return Dot3(Minus(a, b), Minus(a, b)); };
    auto row = [](const small3::Mat44& m, int r) { return Vec3{m.m[r][0], m.m[r][1], m.m[r][2]}; };

    const Vec3 here = ToFramePoint(frames_58, agent.point_10.position_4);
    const Vec3 velocity = ToFrameDirection(frames_58, velocity_14);
    const Vec3 flatVelocity = {velocity.x, velocity.y, 0.0f};
    const Vec3& goal = field_3C;
    const float gapToGoal = std::sqrt((here.x - goal.x) * (here.x - goal.x) + (here.y - goal.y) * (here.y - goal.y));

    small3::Mat44 target;
    TargetFrame(target);
    const Vec3 normal = row(target, 2);
    const bool leftSide = Dot3(Cross3(row(target, 0), Minus(here, goal)), normal) > 0.0f;
    const Vec3 side = leftSide ? row(target, 1) : Times(row(target, 1), -1.0f);

    // The goal's circle on the walker's side; too far from it there is nothing to do yet.
    Vec3 centre;
    if (field_21C == 0.0f) {
        centre = Plus(goal, Times(side, radius));
        const float limit = tune.preferredTurningRadius_B8 * 1.1f;
        if (distanceSq(centre, here) > limit * limit) return out;
    } else {
        centre = Plus(goal, Times(side, radius * field_238));
        if (distanceSq(centre, here) > radius * 1.5f * (radius * 1.5f)) {
            dropApproach();
            return out;
        }
    }

    // The walker's own turning circles (same radius, to its right and left).
    small3::Mat44 contact, world;
    agent.contact_7C.TransformAt(ToFramePoint(frames_58, agent.point_10.position_4), contact);
    const FrameHistory& window = *frames_58;
    const int32_t last = static_cast<int32_t>(window.records_BB8.buffer_4.count) - 1;
    small3::ConcatTransforms(world, window.frames_FA8[last], contact);
    const Vec3 lateral = Times(row(world, 1), radius);
    const float gapRight = distanceSq(centre, Minus(here, lateral));
    const float gapLeft = distanceSq(centre, Plus(here, lateral));
    const float nearest = std::min(gapRight, gapLeft);

    const float context = small2::GetCurrentContextValue();
    const float touch = context * context * (field_21C != 0.0f ? 0.3f : 0.2f);
    if (!(touch >= gapLeft) && !(touch >= gapRight)) {
        if (field_21C == 0.0f) {
            field_23C = nearest;
            return out;
        }
        const float slack = std::max(tune.preferredTurningRadius_B8 * 0.1f, context * 0.1f);
        if (!(slack >= std::fabs(gapToGoal - radius))) dropApproach();
        return out;
    }

    // The circles touch: start circling once the walker has reached its target point.
    const float settle = std::max(tune.preferredTurningRadius_B8 * 0.03f, context * 0.03f);
    if (field_21C == 0.0f && settle > std::sqrt(distanceSq(field_30, here))) {
        field_21C = gapLeft <= gapRight ? 1.0f : -1.0f;
        field_220 = std::sqrt(Dot3(flatVelocity, flatVelocity));
        field_238 = leftSide ? 1.0f : -1.0f;
    }
    field_23C = nearest;
    if (field_21C == 0.0f) return out;

    // Circling: centripetal acceleration for the speed the circle was entered at.
    float accel = field_220 * field_220 / radius;
    const float maxAccel = (tune.speed_0 * 2.0f) * (tune.speed_0 * 2.0f) / radius;
    if (std::fabs(accel) > maxAccel) accel = std::min(std::max(accel, -maxAccel), maxAccel);
    const float speedSq = Dot3(flatVelocity, flatVelocity);

    const Vec3 toCentre = Minus(field_228, here);
    const Vec3 towardsCentre = UnitOrZero(toCentre);
    Vec3 inward = Cross3(normal, UnitOrZero(flatVelocity));
    if (Dot3(inward, towardsCentre) < 0.0f) inward = Times(inward, -1.0f);

    // Back onto the circle when more than 1% off it.
    const float distance = std::sqrt(Dot3(toCentre, toCentre));
    Vec3 correction{0, 0, 0};
    const bool inside = radius * 0.99f > distance;
    if (inside || radius * 1.01f < distance) {
        const float radial = Dot3(flatVelocity, towardsCentre);
        const float sign = inside ? (radial <= 0.0f ? 1.0f : -1.0f) : (radial > 0.0f ? 1.0f : -1.0f);
        correction = Times(towardsCentre,
                           radial * sign * g_circleRadialGain - (radius - distance) * g_circleDistanceGain);
    }
    // Far off the circle, ease the centripetal term.
    const float off = std::fabs(distance - radius) - tune.preferredTurningRadius_B8 * 0.1f;
    if (off > 0.0f) {
        const float agentRadius = tune.radius_8.radius;
        accel *= std::fabs(std::min(std::max((agentRadius - off) / agentRadius, -1.0f), 1.0f));
    }

    circleInward_298 = inward;
    circleTurnRadius_2A4 = speedSq / accel;
    circlePosition_2A8 = here;
    return Plus(Plus(out, Times(inward, accel)), correction);
}

}  // namespace navpower::r23

namespace navpower::r23 {

// @func 0x0069A574 WalkerBehavior::PathFollowingAcceleration
Vec3 WalkerBehavior::PathFollowingAcceleration(float dt, bool easeNearTarget, bool holdSpeed, bool steady) {
    constexpr float kTenDegrees = 0.17453292f;
    constexpr float kFiftyDegrees = 0.87266463f;
    constexpr float kFiveDegrees = 0.08726646f;
    constexpr float kOneTwentyDegrees = 2.0943952f;
    constexpr float kRadToDeg = 57.2957795f;
    auto clamp = [](float v, float lo, float hi) { return std::min(std::max(v, lo), hi); };
    auto limitLength = [](const Vec3& v, float limit) {
        const float length = Length(v);
        return limit < length ? Times(v, limit / length) : v;
    };

    BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    navpower::Mover& mover = navpower::MoverOf(agent);
    const float fallbackLimit = g_walkerSettings.cornerDistance_4;

    const Vec3 velocity = ToFrameDirection(frames_58, velocity_14);
    const Vec3 flatVelocity = {velocity.x, velocity.y, 0.0f};
    const Vec3 here = ToFramePoint(frames_58, agent.point_10.position_4);
    const float speedSq = Dot3(flatVelocity, flatVelocity);
    const float speed = std::sqrt(speedSq);
    const Vec3 heading = UnitOrZero(flatVelocity);

    // How close the window's walls come within the stopping distance ahead.
    const float stopping = std::max(speedSq / tune.pathAcc_2C, speedSq / (tune.startStopAcc_1C * 2.0f));
    const Vec3 probe = Times(heading, stopping);
    edgewalk::EdgeRef exit{nullptr, -1};
    float travelled = fallbackLimit, nearCorner = fallbackLimit;
    const bool blocked = WalkThroughWindow(here, probe, *frames_58, exit, travelled, nearCorner);
    float clearance = fallbackLimit;
    float obstacleFactor = 1.0f;
    if (blocked) {
        probeDistance_27C = travelled;
        const Vec3 hit = Plus(here, Times(UnitOrZero(probe), travelled));
        probeHit_270 = RotateByRows(frames_58->frames_BE8[frames_58->current_1368], hit);
    }
    if (blocked || nearCorner < fallbackLimit) {
        clearance = std::min(travelled, nearCorner);
        const float probeLength = Length(probe);
        if (probeLength == 0.0f)
            obstacleFactor = 10.0f;
        else if (probeLength > kTiny)
            obstacleFactor = clamp((probeLength - clearance) / probeLength * 9.0f + 1.0f, 1.0f, 10.0f);
    }

    // Towards the target point field_30.
    const float dx = field_30.x - here.x, dy = field_30.y - here.y;
    float nearFactor = 1.0f;
    if (easeNearTarget) {
        const float zone = small2::GetCurrentContextValue() * 5.0f;
        const float distance = std::sqrt(dx * dx + dy * dy);
        nearFactor = clamp(2.0f * (zone - distance) / zone + 1.0f, 1.0f, 3.0f);
    }
    const Vec3 toTarget = UnitOrZero({dx, dy, 0.0f});
    const float angle = std::acos(clamp(Dot3(toTarget, heading), -1.0f, 1.0f));
    float turnFactor = 1.0f;
    if (angle > kTenDegrees) turnFactor = clamp(1.0f + 4.0f * (angle - kTenDegrees) / kFiftyDegrees, 1.0f, 5.0f);
    const float urgency = steady ? 1.0f : std::max(std::max(obstacleFactor, nearFactor), turnFactor);
    const float accel = urgency * tune.pathAcc_2C;

    if (tune.cautionSpeedX_30 < 1.0f) {
        // Caution: slow down for a wall within braking distance, or a tight corner.
        const float decel = std::min(tune.cruiseAcc_18, tune.pathAcc_2C);
        const float brakeDistance = decel > kTiny ? speedSq / decel : fallbackLimit;
        if (mover.cautionSpeedScale_2C0 == 1.0f && blocked && tune.cautionSpeedX_30 != 1.0f && accel > kTiny &&
            clearance < brakeDistance) {
            mover.cautionDistance_2C4 = clearance;
            mover.cautionSpeedScale_2C0 = tune.cautionSpeedX_30;
        }
        if (brakeDistance > 0.0f && mover.cautionSpeedScale_2C0 == 1.0f) {
            CornerRequest request{};
            request.maxCorners_0 = 1;
            request.maxDistance_4 = brakeDistance * 1.1f;
            const spatial::PodArray<r26::LocalCorner>* corners = agent.targets_64->NextCorners(request);
            TargetPair::PathSample sample{};
            if (corners && corners->count != 0 && agent.targets_64->PointAlongPath(brakeDistance * 2.0f, false, sample)) {
                const Vec3 corner = corners->data[0].position_0;
                const Vec3 toCorner = Minus(corner, Position());
                if (brakeDistance * brakeDistance > Dot3(toCorner, toCorner)) {
                    const float cosTurn =
                        clamp(Dot3(UnitOrZero(Minus(sample.position_0, corner)), UnitOrZero(toCorner)), -1.0f, 1.0f);
                    if (std::acos(cosTurn) * kRadToDeg >= tune.tightTurnDegrees_34) {
                        mover.cautionSpeedScale_2C0 = tune.cautionSpeedX_30;
                        mover.cautionDistance_2C4 = Length(toCorner);
                    }
                }
            }
        }
    }

    const float maxSpeed = MaxSpeed(agent);
    const bool uTurnFacing = !flag_164 && tune.enableUTurn_D8 && static_cast<uint32_t>(agent.facing_6C) <= 1;
    const bool followPath = uTurnFacing || (angle < kOneTwentyDegrees && !(maxSpeed / 100.0f >= speed));
    if (!followPath) {
        // Head straight for the target.
        const Vec3 dir = UnitOrZero(Minus(field_30, here));
        const Vec3 push = Times(dir, std::max(tune.cruiseAcc_18, tune.pathAcc_2C) * turnFactor);
        const float limit = dt > kTiny ? Length(Minus(Times(dir, maxSpeed), flatVelocity)) / dt : fallbackLimit;
        return limitLength(push, limit);
    }

    // Turn the velocity towards the target...
    const float side = toTarget.y * heading.x - toTarget.x * heading.y >= 0.0f ? 1.0f : -1.0f;
    const float lateralAccel = accel * side * clamp(angle / kFiveDegrees, 0.0f, 1.0f);
    Vec3 lateral = {-heading.y * lateralAccel, heading.x * lateralAccel, 0.0f};
    const float lateralLimit =
        dt > kTiny ? std::fabs(toTarget.x * velocity.y - toTarget.y * velocity.x) / dt : fallbackLimit;
    if (lateralLimit < std::fabs(lateralAccel) && std::fabs(lateralAccel) > kTiny)
        lateral = Times(lateral, lateralLimit / std::fabs(lateralAccel));

    // ...and close the gap to top speed.
    float alongAccel = flag_151 ? tune.startStopAcc_1C : tune.cruiseAcc_18;
    if (mover.cautionSpeedScale_2C0 != 1.0f) {
        const float current = Length(velocity_14);
        const float cautious = tune.speed_0 * mover.speedX_2B8 * mover.cautionSpeedScale_2C0;
        const float time = mover.cautionDistance_2C4 / ((current + cautious) * 0.5f);
        if (time > kTiny) alongAccel = std::fabs((cautious - current) / time);
    }
    pathAccel_26C = alongAccel;
    float gain = maxSpeed > 0.0f ? alongAccel / maxSpeed : 0.0f;
    if (holdSpeed || steady) gain = 0.0f;
    const float deficit = maxSpeed - speed;
    const float alongLimit = dt > kTiny ? std::fabs(deficit) / dt : fallbackLimit;

    Vec3 along;
    if (uTurnFacing) {
        const Vec3 facing = ToFrameDirection(frames_58, agent.contact_7C.DirectionAtAngle());
        along = limitLength(Times(facing, gain * deficit), alongLimit);
        lateral = limitLength(lateral, speedSq / (tune.radius_8.radius * 2.0f));
    } else {
        along = limitLength(Times(heading, gain * deficit), alongLimit);
    }
    return Plus(along, lateral);
}

}  // namespace navpower::r23

#include "middleware/navpower/NavRound8.h"

namespace navpower::r23 {

extern uint8_t g_brakeWhenArriving;  // NavWalker.cpp

namespace {
// The steering terms of one walker step, as kept for debugging (buffer_264, 0x78 bytes):
// each term in world space, then the walker's velocity.
struct SteeringDebugRecord {
    Vec3 avoidance, repulsion, dodge, flocking, pathFollowing, circling, arrival, braking, following;
    Vec3 velocity;
};
static_assert(sizeof(SteeringDebugRecord) == 0x78, "SteeringDebugRecord layout");
constexpr uint32_t kRecordSteeringFlag = 0x00020000u;  // mover field_2B4: keep the steering terms

bool IsZero3(const Vec3& v) { return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f; }

// The leader's velocity a follower blends in: three quarters of its scaled velocity.
Vec3 LeaderDrift(const navpower::Mover& mover) {
    if (!mover.leader_2A0 || !mover.leader_2A0->object_0) return small::GetDefaultVector();
    // NOTE: the reference block holds the leader mover (as elsewhere in the port).
    const auto& leader = *reinterpret_cast<const navpower::Mover*>(mover.leader_2A0->object_0);
    return Times(leader.velocity_440, leader.slowTime_2BC * 0.75f);
}
}  // namespace

// @func 0x0069B4B8 WalkerBehavior::PrepareStep
void WalkerBehavior::PrepareStep(float dt) {
    if (dt == 0.0f) return;
    RefreshFrames(false);
    if (!frames_58) return;
    BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    navpower::Mover& mover = navpower::MoverOf(agent);
    const FrameHistory& window = *frames_58;
    const small3::Mat44& toLocal = window.frames_FA8[window.current_1368];
    const small3::Mat44& toWorld = window.frames_BE8[window.current_1368];

    mover.cautionSpeedScale_2C0 = 1.0f;
    cautious_268 = 0;
    for (uint8_t& b : block_269) b = 0;
    pathAccel_26C = 0.0f;
    probeHit_270 = approachTangentA_280 = approachTangentB_28C = circleInward_298 = circlePosition_2A8 = {0, 0, 0};
    probeDistance_27C = circleTurnRadius_2A4 = 0.0f;
    GatherObstacles(obstacles_110);
    const SteeringObstacleList obstacles{obstacles_110.data, obstacles_110.count};
    RefreshSteeringTarget(0.0f);  // NOTE: the original passes an unset clearance here

    // A fast mover with nobody close ahead in the direction of its target restarts from rest.
    if (mover.speed_2D8 > 2.0f) {
        const Vec3 here = small3::TransformPoint(toLocal, Position());
        const float dx = field_30.x - here.x, dy = field_30.y - here.y;
        const float reach = tune.radius_8.radius + tune.radius_8.outerCushion + tune.radius_8.innerCushion;
        bool crowded = false;
        for (int32_t i = 0; i < obstacles.count_4 && !crowded; ++i) {
            const SteeringObstacle& o = obstacles.data_0[i];
            const float ox = o.position_0.x - here.x, oy = o.position_0.y - here.y;
            if (!(dx * ox + dy * oy > 0.0f)) continue;  // behind
            const float other = o.radii_18[0] + o.radii_18[1] + o.radii_18[2];
            crowded = reach + other + reach * 0.5f > std::sqrt(ox * ox + oy * oy);
        }
        if (!crowded) mover.speed_2D8 = 0.0f;
    }

    // Reciprocal velocity obstacles: the headings blocked by the nearby bodies.
    if (g_walkerSettings.useVelocityObstacles_174) {
        headingSamples_254.Release();
        const Vec3 forward = RotateByRows(toLocal, agent.contact_7C.DirectionAtAngle());
        std::vector<RvoBody> bodies;
        bodies.reserve(static_cast<size_t>(obstacles.count_4));
        for (int32_t i = 0; i < obstacles.count_4; ++i) {
            const SteeringObstacle& o = obstacles.data_0[i];
            const auto* owner = static_cast<const navpower::Mover*>(o.body_24->handle_58);
            RvoBody body{o.position_0, o.velocity_C, {o.radii_18[0], o.radii_18[1], o.radii_18[2]},
                         static_cast<int32_t>(owner ? owner->replayId_140 : o.body_24->id_74)};
            bodies.push_back(body);
        }
        RvoBody self{};
        self.position_0 = small3::TransformPoint(toLocal, Position());
        self.velocity_C = RotateByRows(toLocal, velocity_14);
        self.radii_18[0] = tune.radius_8.radius;
        self.radii_18[1] = tune.radius_8.outerCushion;
        self.radii_18[2] = tune.radius_8.innerCushion;
        self.moverId_24 = static_cast<int32_t>(mover.replayId_140);
        const Vec3 up = {0.0f, 0.0f, 1.0f};
        const RvoBodyList others{bodies.data(), static_cast<int32_t>(bodies.size())};
        BuildVelocityObstacles(self, up, forward, agent.repulsor_60->radius_48,
                               small2::GetCurrentContextValue() * 3.0f, others, blockedHeadings_244, &coneRecords_2B4);
        if (g_walkerSettings.checkVelocityObstacles_1AC && state_120 != 3) {
            const float heading[2] = {forward.x, forward.y};
            if (VelocityObstaclesMismatch(self, up, heading, others, blockedHeadings_244, headingSamples_254,
                                          probeRecords_2C4))
                small3::LogPrintf("Error: RVO-hedgehog mismatch when calculating RVOs for mover ID=%d\n",
                                  mover.replayId_140);
        }
    }

    const bool cannotStop = CannotStopBeforeObstacle(flag_2C, obstacles);
    Vec3 avoidance{0, 0, 0}, repulsion{0, 0, 0}, dodge{0, 0, 0}, flocking{0, 0, 0}, pathFollowing{0, 0, 0};
    Vec3 circling{0, 0, 0}, arrival{0, 0, 0}, braking{0, 0, 0}, following{0, 0, 0};
    const bool leaderLive = mover.leader_2A0 && mover.leader_2A0->object_0;
    const bool keepingOffset = leaderLive && Dot3(mover.followOffset_2A8, mover.followOffset_2A8) > 0.0009765625f &&
                               mover.followFrame_288[1] > 0.0f;
    const bool followActive = leaderLive && mover.followFrame_288[0] > 0.0f;  // WeightedLink::IsActive
    if (keepingOffset) following = Plus(mover.followOffset_2A8, {0, 0, 0});

    if (state_120 == 2) {
        // Following the path.
        if (!cannotStop) {
            avoidance = g_walkerSettings.sidestepToFreeHeading_190 ? SidestepTowardsFreeHeading()
                                                                   : AvoidOncoming(obstacles);
            flocking = FlockingAcceleration(obstacles);
        }
        CheckCaution(obstacles);
        repulsion = RepulsionAcceleration(obstacles, true, &dodge);
        const float context = small2::GetCurrentContextValue();
        const float quiet = context * context * 0.01f;
        if (Dot3(repulsion, repulsion) < quiet && Dot3(avoidance, avoidance) < quiet) {
            circling = CircularApproachAcceleration();
        } else {
            field_21C = field_220 = 0.0f;
            field_224 = -1.0f;
            field_228 = {0, 0, 0};
            flag_240 = 0;
            field_238 = 0.0f;
            field_23C = -1.0f;
            field_234 = 0.0f;
        }
        if (IsZero3(circling)) {
            arrival = ArrivalBraking(dt, flag_2C);
            if (!keepingOffset) pathFollowing = PathFollowingAcceleration(dt, flag_2C, !IsZero3(arrival), cannotStop);
        }
        if (cannotStop) braking = reinterpret_cast<const BrakingBody*>(this)->BrakingAcceleration(dt);
        following = Plus(following, mover.externalForce_2CC);
        if (followActive) {
            // While the follow weight counts down, the path counts for less.
            const float hold = std::min(std::max(mover.followFrame_288[0] / 1.5f, 0.0f), 1.0f);
            pathFollowing = Times(pathFollowing, 1.0f - hold);
        }
    } else if (state_120 == 3) {
        // Arriving.
        if (!cannotStop) {
            avoidance = AvoidOncoming(obstacles);
            flocking = FlockingAcceleration(obstacles);
        }
        repulsion = RepulsionAcceleration(obstacles, false, &dodge);
        if (!g_brakeWhenArriving) braking = reinterpret_cast<const BrakingBody*>(this)->BrakingAcceleration(dt);
        if (followActive) following = Plus(following, LeaderDrift(mover));
    }

    if (cannotStop) dodge = {0, 0, 0};
    if (flag_151) flocking = {0, 0, 0};
    if (keepingOffset) dodge = {0, 0, 0};

    if (!g_brakeWhenArriving && state_120 == 3) {
        // Never brake (with the pushes) past standing still within one step.
        const Vec3 velocity = RotateByRows(toLocal, velocity_14);
        const float speed = Length(velocity);
        if (speed > kTiny) {
            const Vec3 dir = Times(velocity, 1.0f / speed);
            const float slowing = -Dot3(dir, Plus(braking, repulsion));
            const float brakeSize = Length(braking);
            if (slowing > 0.0f && brakeSize > 0.0f) {
                const float allowed = small::ClampToRatio(slowing, speed, dt);
                if (slowing > allowed) {
                    const float keep = allowed > slowing - brakeSize ? allowed - (slowing - brakeSize) : 0.0f;
                    braking = Times(dir, -keep);
                }
            }
        }
    }

    Vec3 total = Plus(Plus(Plus(avoidance, repulsion), Plus(dodge, flocking)),
                      Plus(Plus(pathFollowing, circling), Plus(arrival, braking)));
    total = Plus(total, following);
    field_20 = RotateByRows(toWorld, total);

    if (mover.field_2B4 & kRecordSteeringFlag) {
        if (buffer_264) r8::Memory().Free(buffer_264);
        auto* record = static_cast<SteeringDebugRecord*>(r8::Memory().Allocate(sizeof(SteeringDebugRecord), g_behaviourCategory));
        record->avoidance = RotateByRows(toWorld, avoidance);
        record->repulsion = RotateByRows(toWorld, repulsion);
        record->dodge = RotateByRows(toWorld, dodge);
        record->flocking = RotateByRows(toWorld, flocking);
        record->pathFollowing = RotateByRows(toWorld, pathFollowing);
        record->circling = RotateByRows(toWorld, circling);
        record->arrival = RotateByRows(toWorld, arrival);
        record->braking = RotateByRows(toWorld, braking);
        record->following = RotateByRows(toWorld, following);
        record->velocity = velocity_14;
        buffer_264 = record;
    }

    UpdateArrival(flag_2C, cannotStop);
    obstacles_110.count = 0;
}

}  // namespace navpower::r23
