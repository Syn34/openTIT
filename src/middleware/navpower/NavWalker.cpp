// Walker behaviour (r23::WalkerBehavior) steps: turning in place.
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavSmall3.h"
#include "middleware/navpower/NavSweepPrune.h"

#include <algorithm>
#include <cmath>

namespace navpower::r23 {

namespace {
constexpr float kTurnDoneRadians = 0.08726646f;  // 5 degrees
}  // namespace

// NOTE: inlined in the original wherever the client velocity is read.
Vec3 WalkerBehavior::ClientVelocity() {
    if (flag_16C) {
        flag_16C = 0;
        field_188 = {(field_170.x + field_17C.x) * 0.5f, (field_170.y + field_17C.y) * 0.5f,
                     (field_170.z + field_17C.z) * 0.5f};
    }
    return field_188;
}

// @func 0x00699234 WalkerBehavior::GetGoal
bool WalkerBehavior::GetGoal(small3::GoalInfo* out) {
    if (!frames_58) return false;
    BehaviourAgent& agent = *agent_4;
    const Vec3 pos = agent.point_10.position_4;
    Vec3 goal;
    if (state_120 == 4) {
        const float reach = 10.0f * small2::GetCurrentContextValue();
        goal = {pos.x + field_88.x * reach, pos.y + field_88.y * reach, pos.z + field_88.z * reach};
    } else if (state_120 == 1) {
        goal = small3::TransformPoint(frames_58->frames_BE8[frames_58->current_1368], field_30);
    } else {
        return false;
    }
    const replay::MoverTune& tune = *agent.tune_4;
    const Vec3 velocity = tune.clientMotion_FC ? ClientVelocity() : velocity_14;
    const float angle = agent.contact_7C.AngleToFacingTarget(pos, velocity, goal);
    if (!out) return true;
    constexpr float kRadToDeg = 57.29578f;
    out->turnDegrees = -(angle * kRadToDeg);
    out->turnSeconds = std::fabs(angle / (tune.turnSpeed_CC * 0.017453292f));
    Vec3 dir{goal.x - pos.x, goal.y - pos.y, goal.z - pos.z};
    const float length = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    const float inv = length >= 1.0842022e-19f ? 1.0f / length : 0.0f;
    dir = {dir.x * inv, dir.y * inv, dir.z * inv};
    out->point = small3::TransformByRows(agent.space_0->ToWorldRotation(), dir);
    return true;
}

// @func 0x00692C90 WalkerBehavior::SetTarget
void WalkerBehavior::SetTarget(void* forwardArg) {
    RefreshFrames(false);
    if (!GetGoal(nullptr)) return;
    BehaviourAgent& agent = *agent_4;
    Vec3 dir;
    if (const auto* forward = static_cast<const Vec3*>(forwardArg)) {
        dir = *forward;
    } else {
        const Vec3 goal = frames_58 ? small3::TransformPoint(frames_58->frames_BE8[frames_58->current_1368], field_30)
                                    : field_30;
        const Vec3 velocity = agent.tune_4->clientMotion_FC ? ClientVelocity() : velocity_14;
        dir = agent.contact_7C.FacingTarget(Position(), velocity, goal);
    }
    agent.contact_7C.FaceDirection(dir);

    if (state_120 == 1) {
        SetState(2);
    } else if (state_120 == 4) {
        if (flags_13C[1]) {
            SurfaceContact& contact = agent.contact_7C;
            switch (facingAfterTurn_140) {
            case 0: contact.FaceDirectionOfTravel(); break;
            case 1: contact.FaceStrictlyDirectionOfTravel(); break;
            case 2: contact.FacePoint(facingAfterTurnValue_144); break;
            case 3: contact.FaceFixedDirection(facingAfterTurnValue_144); break;
            default: break;
            }
        }
        flags_13C[1] = 0;
        flag_124 = 1;
        SetState(0);
    }
}

// @func 0x006927B8 WalkerBehavior::TurnInPlace
void WalkerBehavior::TurnInPlace(float dt) {
    BehaviourAgent& agent = *agent_4;
    // Where to face: field_30, placed through the current frame when there is one.
    const Vec3 goal = frames_58 ? small3::TransformPoint(frames_58->frames_BE8[frames_58->current_1368], field_30)
                                : field_30;
    const bool clientMotion = agent.tune_4->clientMotion_FC;
    const Vec3& pos = agent.point_10.position_4;
    agent.contact_7C.TurnTowardsFacing(pos, clientMotion ? ClientVelocity() : velocity_14, dt, goal,
                                       agent.ForceClientMotion());

    if (state_120 == 1) {
        const Vec3 velocity = clientMotion ? ClientVelocity() : velocity_14;
        if (std::fabs(agent.contact_7C.AngleToFacingTarget(pos, velocity, goal)) < kTurnDoneRadians) SetState(2);
    } else if (state_120 == 4) {
        const float reach = 10.0f * small2::GetCurrentContextValue();
        const Vec3 ahead{pos.x + field_88.x * reach, pos.y + field_88.y * reach, pos.z + field_88.z * reach};
        const Vec3 velocity = clientMotion ? ClientVelocity() : velocity_14;
        if (std::fabs(agent.contact_7C.AngleToFacingTarget(pos, velocity, ahead)) < kTurnDoneRadians) {
            if (flags_13C[1]) {
                SurfaceContact& contact = agent.contact_7C;
                switch (facingAfterTurn_140) {
                case 0: contact.FaceDirectionOfTravel(); break;
                case 1: contact.FaceStrictlyDirectionOfTravel(); break;
                case 2: contact.FacePoint(facingAfterTurnValue_144); break;
                case 3: contact.FaceFixedDirection(facingAfterTurnValue_144); break;
                default: break;
                }
            }
            flags_13C[1] = 0;
            flag_124 = 1;
            SetState(0);
        }
    } else {
        return;
    }
    MoverOf(agent).speed_2D8 = 0;
}

}  // namespace navpower::r23

namespace navpower::r23 {

namespace {
// Rotation part of a row-vector transform applied to a direction.
Vec3 RotateByRows(const small3::Mat44& m, const Vec3& v) {
    return {v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0], v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1],
            v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2]};
}
constexpr float kUpsideDownCos = -0.70710677f;  // more than 135 degrees apart
}  // namespace

// @func 0x0068EF50 WalkerBehavior::GatherObstacles
void WalkerBehavior::GatherObstacles(spatial::PodArray<SteeringObstacle>& out) {
    const BehaviourAgent& agent = *agent_4;
    const sap::Body* self = agent.repulsor_60;
    if (!self) return;
    const spatial::PodArray<sap::Box*>& overlaps = self->box_54->overlaps_18;
    if (out.capacity < overlaps.count) {
        out.Release();
        out.category = g_behaviourCategory;
        out.Reserve(overlaps.count);
    }
    out.count = 0;

    const FrameHistory& frames = *frames_58;
    const auto* frameAreas = static_cast<const area::Area* const*>(frames.areas_BD0.buffer_4.data);
    const int32_t frameAreaCount = static_cast<int32_t>(frames.areas_BD0.buffer_4.count);
    const small3::Mat44& currentToLocal = frames.frames_FA8[frames.current_1368];
    const Vec3 selfPos = Position();
    const replay::MoverTune& tune = *agent.tune_4;
    const float selfReach = tune.radius_8.radius + tune.radius_8.outerCushion + tune.radius_8.innerCushion;

    for (int32_t i = 0; i < overlaps.count; ++i) {
        const sap::Body& other = *overlaps.data[i]->owner_28;
        if ((self->identityFlags_40 & other.blockageFlags_44) == 0) continue;
        const void* otherArea = other.area_50 ? other.area_50->target_0 : nullptr;
        const navpower::Mover* otherMover =
            static_cast<const navpower::Mover*>(other.handle_58);  // NOTE: the port's body handle is its mover
        const uint32_t flockId = otherMover ? otherMover->agent_138.flockId_68 : 0;

        // Which frame to place it with: its own area's when that is part of the window.
        const small3::Mat44* toLocal = nullptr;
        for (int32_t k = 0; otherArea && k < frameAreaCount; ++k)
            if (frameAreas[k] == otherArea) toLocal = &frames.frames_FA8[k];
        if (!toLocal) {
            const Vec3 d{selfPos.x - other.position_10.x, selfPos.y - other.position_10.y, selfPos.z - other.position_10.z};
            const float across = std::fabs(RotateByRows(currentToLocal, d).z);
            if (!(across < selfReach + other.radius_28 + other.outerCushion_2C + other.innerCushion_30)) continue;
            if (tune.ignoreUpsideDownMovers_118 && otherMover) {
                small::Vec3 otherUp;
                if (otherMover->TryGetLinkedPosition(&otherUp)) {
                    const Vec3& up = agent.point_10.normal_14;
                    if (otherUp.x * up.x + otherUp.y * up.y + otherUp.z * up.z < kUpsideDownCos) continue;
                }
            }
            toLocal = &currentToLocal;
        }
        SteeringObstacle entry;
        entry.position_0 = small3::TransformPoint(*toLocal, other.position_10);
        entry.velocity_C = RotateByRows(*toLocal, other.velocity_1C);
        entry.radii_18[0] = other.radius_28;
        entry.radii_18[1] = other.outerCushion_2C;
        entry.radii_18[2] = other.innerCushion_30;
        entry.body_24 = &other;
        entry.flockId_28 = flockId;
        entry.field_2C = other.type_38;
        out.data[out.count++] = entry;
    }
}

}  // namespace navpower::r23

namespace navpower::r23 {

namespace {
constexpr float kDegToRad = 0.017453292f;
float Len(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
Vec3 UnitOr0(const Vec3& v) {
    const float len = Len(v);
    return len - 1.0842022e-19f >= 0.0f ? Vec3{v.x / len, v.y / len, v.z / len} : Vec3{0, 0, 0};
}
float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
}  // namespace

// @func 0x00694BD8 WalkerBehavior::UpdateArrival
void WalkerBehavior::UpdateArrival(bool checkProgress, bool allowStop) {
    if (state_120 != 2 || flag_150) return;
    BehaviourAgent& agent = *agent_4;
    const replay::MoverTune& tune = *agent.tune_4;
    const Vec3& agentPos = agent.point_10.position_4;
    const small3::Mat44* toLocal = frames_58 ? &frames_58->frames_FA8[frames_58->current_1368] : nullptr;
    const Vec3 here = toLocal ? small3::TransformPoint(*toLocal, agentPos) : agentPos;
    const Vec3 toGoal{field_30.x - here.x, field_30.y - here.y, field_30.z - here.z};
    const float distance = Len(toGoal);

    // Arriving at the very end: a final facing still to turn to keeps flag_124 clear.
    auto arrive = [&] {
        if (!range_9C.enabled_8) {
            if (!flag_84 || std::fabs(agent.contact_7C.HeadingAngleFrom(field_88)) <= maxTurnDegrees_94 * kDegToRad)
                flag_124 = 1;
        }
        SetState(3);
    };

    if (range_9C.arriveRadius_4 > 0.0f && flag_48) {
        const Vec3 v = toLocal ? RotateByRows(*toLocal, velocity_14) : velocity_14;
        float reach = range_9C.arriveRadius_4;
        if (range_9C.enabled_8) reach += Dot3(v, v) / (tune.startStopAcc_1C + tune.startStopAcc_1C);
        const float toEnd = Len(Vec3{field_4C.x - agentPos.x, field_4C.y - agentPos.y, field_4C.z - agentPos.z});
        if (reach >= toEnd) {
            if (range_9C.arriveRadius_4 >= toEnd) arrive();
            else SetState(3);
        }
    }
    if (!checkProgress) return;

    auto settle = [&] {
        field_21C = field_220 = 0.0f;
        flag_240 = 0;
        field_224 = -1.0f;
        field_228 = {0, 0, 0};
        flag_124 = 1;
        field_238 = 0.0f;
        field_23C = -1.0f;
        field_234 = 0.0f;
    };

    if (field_21C != 0.0f) {
        if (field_224 > 0.0f && range_9C.range_0 >= field_224 && field_224 * 1.25f < distance) {
            settle();
            return;
        }
        if (range_9C.range_0 <= distance) return;
        // Lined up with the arrival direction?
        const Vec3 wanted = UnitOr0(field_88);
        SurfaceContact& contact = agent.contact_7C;
        const float cosAngle = std::min(1.0f, std::max(-1.0f, Dot3(wanted, contact.DirectionAtAngle())));
        const float angle = std::acos(cosAngle);
        bool turningAway = false;
        if (field_224 < range_9C.range_0 * 0.25f) {
            small3::Mat44 frame;
            contact.TransformAt(small::g_defaultVector, frame);
            const Vec3 side{frame.m[1][0], frame.m[1][1], frame.m[1][2]};
            const float s = Dot3(wanted, side);
            if (contact.scale_10 > 0.0f) turningAway = s < 0.0f;
            else if (contact.scale_10 < 0.0f) turningAway = s > 0.0f;
        }
        if (angle < kDegToRad || (angle < 0.08726646f && turningAway)) settle();
        return;
    }

    if (range_9C.range_0 <= distance) return;
    const Vec3 velocity = RotateByRows(frames_58->frames_FA8[frames_58->current_1368],
                                       tune.clientMotion_FC ? ClientVelocity() : velocity_14);
    const float speed = Len(velocity);
    const float maxSpeed = tune.speed_0 * agent.SpeedScale() * agent.FollowSpeedScale();
    const float context = small2::GetCurrentContextValue();
    const bool slow = maxSpeed * 0.001f > speed || context * 1e-5f > speed;
    if (Dot3(toGoal, velocity) <= 0.0f && context * 0.1f < travelled_214) {
        arrive();
        return;
    }
    if (slow && context * 0.01f > distance) {
        arrive();
        return;
    }
    if (allowStop && maxSpeed * 0.1f > speed) arrive();
}

}  // namespace navpower::r23

namespace navpower::r23 {

// NOTE: NavPower global byte 0x00F8DA74 (1): arriving walkers brake (BrakingAcceleration).
uint8_t g_brakeWhenArriving = 1;

namespace {
// The walker's heap block buffer_264 (debug record); only the braking acceleration slot
// is known. NOTE: written only when the mover's flag 0x20000 (Mover +0x2B4) is set.
struct WalkerDebugRecord {
    uint8_t pad_0[0x54];
    Vec3 brakingAcceleration_54;
};
Vec3 Plus(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Minus(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Times(const Vec3& a, float k) { return {a.x * k, a.y * k, a.z * k}; }
Vec3 RemoveAlong(const Vec3& v, const Vec3& n) { return Minus(v, Times(n, Dot3(n, v))); }
// Unit normal of the area polygon (corners 0, 1 and the normal vertex).
Vec3 AreaNormal(const area::Area& area) {
    const Vec3& a = area.Corner(0);
    const Vec3 b = Minus(area.Corner(1), a), c = Minus(area.Corner(area.NormalVertex()), a);
    return UnitOr0(Vec3{b.y * c.z - b.z * c.y, b.z * c.x - b.x * c.z, b.x * c.y - b.y * c.x});
}
}  // namespace

// @func 0x0069C748 WalkerBehavior::Update
void WalkerBehavior::Update(float dt) {
    RefreshFrames(false);
    BehaviourAgent& agent = *agent_4;
    navpower::Mover& mover = MoverOf(agent);
    const replay::MoverTune& tune = *agent.tune_4;
    const small3::Mat44* toLocal = frames_58 ? &frames_58->frames_FA8[frames_58->current_1368] : nullptr;

    // Closest approach (across the target frame's up axis) to the target field_3C so far.
    if (field_21C != 0.0f) {
        const Vec3 here = toLocal ? small3::TransformPoint(*toLocal, agent.point_10.position_4) : agent.point_10.position_4;
        small3::Mat44 target;
        TargetFrame(target);
        const Vec3 up{target.m[2][0], target.m[2][1], target.m[2][2]};
        const float distance = Len(RemoveAlong(Minus(field_3C, here), up));
        if (field_224 < 0.0f || distance < field_224) field_224 = distance;
    }

    // Integrate the acceleration, keeping the velocity on the area plane.
    const Vec3 previousVelocity = velocity_14;
    const Vec3 startPos = Position();
    const auto* area = reinterpret_cast<const area::Area*>(agent.point_10.area_10 ? agent.point_10.area_10->target_0 : nullptr);
    const Vec3 normal = area ? AreaNormal(*area) : Vec3{0, 0, 0};
    velocity_14 = RemoveAlong(Plus(velocity_14, Times(field_20, dt)), normal);
    if (g_brakeWhenArriving && state_120 == 3) {
        const Vec3 brakeLocal = reinterpret_cast<const BrakingBody*>(this)->BrakingAcceleration(dt);
        const small3::Mat44& toWorld = frames_58->frames_BE8[frames_58->current_1368];
        const Vec3 brake = RotateByRows(toWorld, brakeLocal);
        if ((mover.field_2B4 & 0x20000u) && buffer_264)
            // NOTE: the original rotates the already rotated value once more here.
            static_cast<WalkerDebugRecord*>(buffer_264)->brakingAcceleration_54 = RotateByRows(toWorld, brake);
        velocity_14 = RemoveAlong(Plus(velocity_14, Times(brake, dt)), normal);
    }
    const float topSpeed = tune.speed_0 * agent.SpeedScale() * tune.maxSpeedFraction_4;
    const float speedSq = Dot3(velocity_14, velocity_14);
    if (topSpeed * topSpeed < speedSq && speedSq > 0.0f) velocity_14 = Times(velocity_14, topSpeed / std::sqrt(speedSq));

    // A follower with an offset to keep heads along the path again.
    const bool leaderLive = mover.leader_2A0 && mover.leader_2A0->object_0;
    if (leaderLive && Dot3(mover.followOffset_2A8, mover.followOffset_2A8) > 0.0009765625f &&
        mover.followFrame_288[1] > 0.0f && state_120 != 2)
        SetState(2);

    const float maxSpeed = tune.speed_0 * agent.SpeedScale() * agent.FollowSpeedScale();
    if (state_120 == 3) {
        // Arriving: has the walker stopped (or got stuck sliding along an edge)?
        const Vec3 velocity = tune.clientMotion_FC ? ClientVelocity() : velocity_14;
        bool stuck = false;
        if (tune.clientMotion_FC && agent.point_10.edgeMode_28 == 1 && recentCount_210 > 9) {
            Vec3 lo = recentPositions_194[0], hi = lo;
            for (const Vec3& p : recentPositions_194) {
                lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
                hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
            }
            stuck = Len(Minus(hi, lo)) * 0.5f < tune.radius_8.radius * 0.05f;
        }
        const float speed = Len(velocity);
        const bool stopped = maxSpeed * 0.05f > speed || small2::GetCurrentContextValue() * 1e-5f >= speed || stuck;
        if (stopped) {
            SurfaceContact& contact = agent.contact_7C;
            if (flags_128[1]) {
                switch (facingAfterArrival_12C) {
                case kFaceDirectionOfTravel: contact.FaceDirectionOfTravel(); break;
                case kFaceStrictlyDirectionOfTravel: contact.FaceStrictlyDirectionOfTravel(); break;
                case kFaceTargetPos: contact.FacePoint(facingAfterArrivalValue_130); break;
                case kFaceDirection: contact.FaceFixedDirection(facingAfterArrivalValue_130); break;
                default: break;
                }
            }
            flags_128[1] = 0;
            if (flags_128[0]) {
                // A new path is waiting: walk it, turning first unless U-turns are allowed.
                flags_128[0] = 0;
                const bool walkAtOnce = !flag_164 && tune.enableUTurn_D8 &&
                                        static_cast<uint32_t>(agent.facing_6C) <= kFaceStrictlyDirectionOfTravel;
                SetState(walkAtOnce ? 2 : 1);
            } else if (flag_84 && std::fabs(contact.HeadingAngleFrom(field_88)) > maxTurnDegrees_94 * kDegToRad) {
                SetState(4);
            } else {
                flag_124 = 1;
                SetState(0);
            }
        }
    }

    UpdateArrival(flag_2C != 0, false);
    if (state_120 == 2 || state_120 == 3) {
        const Vec3 slideVelocity = tune.clientMotion_FC ? field_158 : Times(Plus(previousVelocity, velocity_14), 0.5f);
        agent.point_10.Slide(slideVelocity, dt);
    } else if (state_120 == 1 && tune.clientMotion_FC && mover.skidTurnAllowed_2E9) {
        agent.point_10.Slide(field_158, dt);
    }
    recentIndex_20C = (recentIndex_20C + 1) % 10;
    recentPositions_194[recentIndex_20C] = Position();
    recentCount_210 = std::min(recentCount_210 + 1, 10);
    UpdateArrival(flag_2C != 0, false);

    if (state_120 == 2) {
        if (flag_151) {
            // Start-up phase: ends at 80% of the top speed or after three seconds.
            field_154 += dt;
            if (maxSpeed * 0.8f < Len(velocity_14)) flag_151 = 0;
            if (field_154 > 3.0f) flag_151 = 0;
        }
        flag_150 = 0;
    }
    agent.UpdateGroundProbe(dt);
    flag_10C = 1;
    TurnInPlace(dt);
    startPos_8 = agent.ProbedPosition();
    travelled_214 += Len(Minus(Position(), startPos));
    ClientVelocity();
    if (agent.repulsor_60) agent.repulsor_60->field_70 = 0;
    if (dt != 0.0f && cornerRefresh_218 > 0.0f) {
        cornerRefresh_218 -= dt;
        if (cornerRefresh_218 <= 0.0f) {
            cornerRefresh_218 = 0.5f;
            const CornerRequest request{1, g_walkerSettings.cornerDistance_4, 0, 0};
            agent.targets_64->NextCorners(request);
        }
    }
}

}  // namespace navpower::r23
