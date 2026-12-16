// Walker behaviour (r23::WalkerBehavior): the steering terms its step preparation adds up:
// sidestepping towards a free heading, caution near obstacles ahead, flocking, braking to
// arrive and repulsion from overlapping obstacles.
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavRound18.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavDebugDraw.h"
#include "middleware/navpower/NavReplaySpecs.h"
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
