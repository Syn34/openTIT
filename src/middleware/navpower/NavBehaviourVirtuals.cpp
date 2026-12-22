// Virtual methods of the mover behaviours (walker, deferring, move-in-direction, puppet)
// that the mover's step drives through navpower::MoverBehaviour.
#include "middleware/navpower/NavRound23.h"
#include "middleware/navpower/NavMoverTypes.h"
#include "middleware/navpower/NavSweepPrune.h"
#include "middleware/navpower/NavSmall2.h"
#include "middleware/navpower/NavReplaySpecs.h"
#include "middleware/navpower/NavMover.h"
#include "middleware/navpower/NavSmall.h"
#include "middleware/navpower/NavRound8.h"
#include "middleware/navpower/NavRound13.h"
#include "middleware/navpower/NavSpatial.h"

#include <cmath>

namespace navpower::r23 {

// @func 0x00687708 TurnInPlaceGoal
bool TurnInPlaceGoal(navpower::MoverBehaviour& behaviour, small3::GoalInfo* out, const BehaviourAgent& agent,
                     const Vec3& velocity) {
    const SurfaceContact& contact = agent.contact_7C;
    if (contact.facingMode_8 != 2 && contact.facingMode_8 != 3) return false;
    constexpr float kRadToDeg = 57.29578f;
    const Vec3 spin = contact.ScaledEffectiveUp();
    const float turnRate = std::sqrt(spin.x * spin.x + spin.y * spin.y + spin.z * spin.z) * kRadToDeg;
    const float speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
    const replay::MoverTune& tune = *agent.tune_4;
    if (speed != 0.0f && tune.speed_0 * 0.01f <= speed) return false;
    if (!(tune.turnSpeed_CC * 0.05f <= turnRate)) return false;
    if (!out) return true;

    const Vec3 pos = behaviour.Position();
    const Vec3 noGoal{0, 0, 0};
    const Vec3 facing = contact.FacingTarget(pos, velocity, noGoal);
    const float angle = contact.AngleToFacingTarget(pos, velocity, noGoal);
    const float reach = small2::GetCurrentContextValue() * 10.0f;
    const Vec3 ahead{facing.x * reach + pos.x, facing.y * reach + pos.y, facing.z * reach + pos.z};
    out->turnDegrees = -(angle * kRadToDeg);
    out->turnSeconds = std::fabs(angle / (tune.turnSpeed_CC * 0.017453292f));
    const Vec3& from = agent.point_10.position_4;
    Vec3 dir{ahead.x - from.x, ahead.y - from.y, ahead.z - from.z};
    const float length = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    const float inv = length >= 1.0842022e-19f ? 1.0f / length : 0.0f;
    dir = {dir.x * inv, dir.y * inv, dir.z * inv};
    out->point = small3::TransformByRows(agent.space_0->ToWorldRotation(), dir);
    return true;
}

// @func 0x006BA9B4 DeferringBehaviorObject::GetGoal
bool DeferringBehaviorObject::GetGoal(small3::GoalInfo* out) {
    if (returner_14) return returner_14->GetGoal(out);
    return TurnInPlaceGoal(*this, out, *agent_8, velocity_18);
}

// @func 0x00A790D0 MoveInDirectionBehaviorObject::GetGoal
bool MoveInDirectionBehaviorObject::GetGoal(small3::GoalInfo* out) {
    return TurnInPlaceGoal(*this, out, *agent_4, vector_18);
}


Vec3 BehaviourAgent::ProbedPosition() const {
    const Vec3& p = point_10.position_4;
    if (!probe_14C) return p;
    const Vec3& o = probe_14C->offset_10;
    return {p.x + o.x, p.y + o.y, p.z + o.z};
}

// @func 0x0068F5EC WalkerBehavior::SyncPosition
void WalkerBehavior::SyncPosition() { startPos_8 = agent_4->ProbedPosition(); }

// @func 0x00686F08 BehaviourAgent::UpdateGroundProbe
void BehaviourAgent::UpdateGroundProbe(float dt) {
    if (!probe_14C) return;
    const area::Area* area = point_10.area_10 ? reinterpret_cast<const area::Area*>(point_10.area_10->target_0) : nullptr;
    probe_14C->Step(dt, PlanLayer(), area, point_10.position_4, contact_7C.EffectiveUp());
}

// ---- walker ------------------------------------------------------------------------------
// @func 0x00A77F24 WalkerBehavior::GetTransform
void WalkerBehavior::GetTransform(small3::Mat44* out) { agent_4->contact_7C.TransformAt(startPos_8, *out); }

// @func 0x00A77EF8 WalkerBehavior::SetTargetPoint
void WalkerBehavior::SetTargetPoint(const Vec3& point, WeakTarget* area) { agent_4->targets_64->SetFirst(point, area); }



// ---- deferring ---------------------------------------------------------------------------
// @func 0x00A78C0C DeferringBehaviorObject::Position
Vec3 DeferringBehaviorObject::Position() { return agent_8->ProbedPosition(); }

// @func 0x00A78CBC DeferringBehaviorObject::GetTransform
void DeferringBehaviorObject::GetTransform(small3::Mat44* out) {
    agent_8->contact_7C.TransformAt(agent_8->ProbedPosition(), *out);
}

// @func 0x00A78C90 DeferringBehaviorObject::SetTargetPoint
void DeferringBehaviorObject::SetTargetPoint(const Vec3& point, WeakTarget* area) {
    agent_8->targets_64->SetFirst(point, area);
}

// Per-pair repulsion accelerations (RepulsionAccelerationTune: initial, outer cushion,
// inner cushion) indexed by [own repulsor type][other repulsor type].
// NOTE: a table owned by the NavPower system object (+8 -> +0x10 -> +0x2C) in the original;
// not set up in the port, so the tune's own values and the bulk share are used.
const float (*g_repulsionAccelTable)[16][3] = nullptr;

namespace {
Vec3 Add3(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 Sub3(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 Mul3(const Vec3& a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
// Radius plus both cushions.
float FullExtent(const replay::MoverTune& t) { return t.radius_8.radius + t.radius_8.outerCushion + t.radius_8.innerCushion; }
float FullExtent(const sap::Body& b) { return b.radius_28 + b.outerCushion_2C + b.innerCushion_30; }
// Top speed of the agent's mover (tune speed x speed scale x further scale x follow weight).
float MaxSpeed(const BehaviourAgent& agent) {
    return agent.tune_4->speed_0 * agent.SpeedScale() * agent.FollowSpeedScale();
}
// The mover owning a body. NOTE: in the port a body's handle is its mover (or null).
navpower::Mover* MoverOfBody(const sap::Body& body) {
    return static_cast<navpower::Mover*>(const_cast<void*>(body.handle_58));
}
}  // namespace

// @func 0x006BAA50 DeferringBehaviorObject::ReturnTo
bool DeferringBehaviorObject::ReturnTo(const Vec3& point) {
    agent_8->targets_64->SetSecond(point, nullptr);
    if (!agent_8->targets_64->HasPath()) return false;
    const Vec3 end = *agent_8->targets_64->ResolvedSecondPoint();
    navpower::WalkGoal goal;
    goal.from_0 = end;
    goal.to_C = end;
    goal.face_18 = false;
    goal.faceDir_1C = {};
    goal.faceToleranceDegrees_28 = 180.0f;
    goal.atLinkAlready_2C = false;
    r8::RangeSettings range;
    range.Init();
    range.range_0 = tune_C->tetherDist_BC;
    returner_14->SetWalkGoal(goal, range);
    return true;
}

// @func 0x006BAB68 DeferringBehaviorObject::SetState
void DeferringBehaviorObject::SetState(int32_t state) {
    if (state == state_4) return;
    if (state >= 2) {
        small3::Mat44 here;
        GetTransform(&here);
        auto* walker = NewWalkerBehavior(reinterpret_cast<const uint8_t*>(&here), agent_8);
        returner_14 = walker;
        walker->TakeClientMotion(velocity_18, {here.m[0][0], here.m[0][1], here.m[0][2]});
        if (ReturnTo(position_24)) state_4 = 2;
        return;
    }
    velocity_18 = small::g_defaultVector;
    delete returner_14;
    returner_14 = nullptr;
    if (owned_10) owned_10->Destroy();
    owned_10 = nullptr;
    state_4 = state;
    if (state == 0) startPosition_30 = Position();
}

// @func 0x006BB4D4 DeferringBehaviorObject::RepulsionAcceleration
Vec3 DeferringBehaviorObject::RepulsionAcceleration(float dt) {
    sap::Body* self = agent_8->repulsor_60;
    if (!self) return small::g_defaultVector;
    spatial::PodArray<sap::Body*> others;
    others.category = g_behaviourCategory;
    self->CollectOverlaps(others, true);
    const replay::MoverTune& tune = *tune_C;
    const float (*row)[3] = g_repulsionAccelTable ? g_repulsionAccelTable[tune.repulsorType_20] : nullptr;
    const Vec3 pos = Position();

    Vec3 acc{0, 0, 0};
    bool pushed = false;
    for (int32_t i = 0; i < others.count; ++i) {
        const sap::Body& other = *others.data[i];
        const Vec3 d = Sub3(pos, other.position_10);
        const float dist = std::sqrt(Dot3(d, d));
        if (!(dist > 0.0f)) continue;
        const float reach = FullExtent(tune) + FullExtent(other);
        if (dist >= reach) continue;
        const float penetration = reach - dist;
        // A body that was already there only counts once it presses in deeper.
        bool known = false;
        for (int32_t k = 0; k < list_5C.count; ++k) {
            const refs::RefBlock* ref = list_5C.data[k].ref.block;
            if (ref && ref->object_0 && static_cast<const void*>(ref->object_0) == &other) {
                known = list_5C.data[k].penetration * 1.01f >= penetration;
                break;
            }
        }
        if (known) continue;

        const float ownAccel[3] = {tune.initialAcc_DC, tune.outerCushionAcc_E0, tune.innerCushionAcc_E4};
        const float* accel = row ? row[other.type_38] : ownAccel;  // initial, outer, inner
        const Vec3 dir = Mul3(d, 1.0f / dist);
        const float outerPush = small2::RampValue(penetration, 0.0f, tune.radius_8.outerCushion, accel[1]);
        const float innerStart = reach - (tune.radius_8.outerCushion + other.outerCushion_2C);
        const float innerPush = small2::RampValue(innerStart - dist, 0.0f, tune.radius_8.innerCushion, accel[2]);
        // Damping from the stiffness of the cushion we are in.
        const float stiffness = dist > innerStart
                                    ? accel[1] / std::max(tune.radius_8.outerCushion, 1.0842022e-19f)
                                    : accel[2] / std::max(tune.radius_8.innerCushion, 1.0842022e-19f);
        const float damping = std::sqrt(stiffness);
        const float share = row ? 1.0f : other.bulk_34 / (self->bulk_34 + other.bulk_34);
        const float closing = Dot3(dir, Sub3(other.velocity_1C, velocity_18));
        const float push = share * (outerPush + accel[0] + innerPush + damping * 0.7f * closing);
        // NOTE: the multiplier scales the running sum, as in the original.
        acc = Mul3(Add3(acc, Mul3(dir, push)), other.multiplier_3C);
        pushed = true;
    }
    if (pushed)
        timeSincePushed_3C = 0;
    else
        timeSincePushed_3C += dt;
    others.Release();
    return acc;
}

// @func 0x006BB9D0 DeferringBehaviorObject::BrakeAcceleration
Vec3 DeferringBehaviorObject::BrakeAcceleration() const {
    const float maxSpeed = MaxSpeed(*agent_8);
    if (!(maxSpeed > 0.0f)) return small::g_defaultVector;
    const float speed = std::sqrt(Dot3(velocity_18, velocity_18));
    const Vec3 dir = Mul3(velocity_18, speed > 1.0842022e-19f ? 1.0f / speed : 0.0f);
    // Gentle unless over speed, recently pushed or just started.
    float strength = speed > maxSpeed ? 1.0f : 0.1f;
    if (timeSincePushed_3C > 0.1f) strength = 1.0f;
    if (age_44 < 1.0f) strength = 1.0f;
    return Mul3(dir, -strength * tune_C->cruiseAcc_18 * (speed / maxSpeed));
}

// @func 0x006BC290 DeferringBehaviorObject::Drift
void DeferringBehaviorObject::Drift(float dt) {
    BehaviourAgent& agent = *agent_8;
    const replay::MoverTune& tune = *tune_C;
    const navpower::Mover& mover = navpower::MoverOf(agent);
    const Vec3 push = Add3(Add3(RepulsionAcceleration(dt), mover.externalForce_2CC), mover.followOffset_2A8);
    velocity_18 = Add3(velocity_18, Mul3(push, dt));

    const float speed = std::sqrt(Dot3(velocity_18, velocity_18));
    if (speed > 1.0842022e-19f) {
        Vec3 decel = BrakeAcceleration();
        if (timeSincePushed_3C > 0.1f || age_44 < 1.0f)
            decel = Add3(decel, Mul3(velocity_18, -tune.startStopAcc_1C / speed));
        // Never brake past standstill.
        const float limit = speed / dt;
        const float size = std::sqrt(Dot3(decel, decel));
        if (limit < size) decel = Mul3(decel, limit / size);
        velocity_18 = Add3(velocity_18, Mul3(decel, dt));
    } else {
        velocity_18 = {0, 0, 0};
    }

    // Beyond the tether distance: no more drifting away.
    const Vec3& normal = agent.point_10.normal_14;
    Vec3 toTether = Sub3(position_24, Position());
    toTether = Sub3(toTether, Mul3(normal, Dot3(toTether, normal)));
    const float away = std::sqrt(Dot3(toTether, toTether));
    if (tune.tetherDist_BC < away) {
        const Vec3 back = Mul3(toTether, away > 1.0842022e-19f ? 1.0f / away : 0.0f);
        const float along = Dot3(back, velocity_18);
        if (along < 0.0f) velocity_18 = Sub3(velocity_18, Mul3(back, along));
    }
    const float newSpeed = std::sqrt(Dot3(velocity_18, velocity_18));
    const float maxSpeed = MaxSpeed(agent) * tune.maxSpeedFraction_4;
    if (newSpeed > maxSpeed && newSpeed > 1.0842022e-19f) velocity_18 = Mul3(velocity_18, maxSpeed / newSpeed);

    agent.point_10.Slide(tune.clientMotion_FC ? vector_48 : velocity_18, dt);
    agent.targets_64->SetFirst(position_24, nullptr);
    small3::Mat44 here;
    GetTransform(&here);
    const Vec3 pos{here.m[3][0], here.m[3][1], here.m[3][2]};
    const Vec3 ahead{pos.x + here.m[0][0] * 100.0f, pos.y + here.m[0][1] * 100.0f, pos.z + here.m[0][2] * 100.0f};
    agent.contact_7C.TurnTowardsFacing(pos, velocity_18, dt, ahead, agent.ForceClientMotion());
    agent.UpdateGroundProbe(dt);
}

// @func 0x006BCC44 DeferringBehaviorObject::RecordContacts
void DeferringBehaviorObject::RecordContacts() {
    sap::Body* self = agent_8->repulsor_60;
    if (!self) return;
    spatial::PodArray<sap::Body*> others;
    others.category = g_behaviourCategory;
    self->CollectOverlaps(others, true);
    for (int32_t i = 0; i < others.count; ++i) {
        sap::Body* other = others.data[i];
        const float penetration = FullExtent(*tune_C) + FullExtent(*other) -
                                  std::sqrt(Dot3(Sub3(self->position_10, other->position_10),
                                                 Sub3(self->position_10, other->position_10)));
        if (!(penetration > 0.0f)) continue;
        HeldRef entry{};
        entry.ref.InitFromObject(other);
        entry.penetration = penetration;
        list_5C.PushBack(entry);  // the entry's reference moves into the list
    }
    others.Release();
}

// @func 0x006BBE80 DeferringBehaviorObject::PruneContacts
void DeferringBehaviorObject::PruneContacts() {
    sap::Body* self = agent_8->repulsor_60;
    if (!self) return;
    spatial::PodArray<sap::Body*> others;
    others.category = g_behaviourCategory;
    self->CollectOverlaps(others, true);
    int32_t i = 0;
    while (i < list_5C.count) {
        HeldRef& entry = list_5C.data[i];
        const refs::RefBlock* ref = entry.ref.block;
        const sap::Body* body = nullptr;
        if (ref && ref->object_0) {
            for (int32_t k = 0; k < others.count && !body; ++k)
                if (static_cast<const void*>(others.data[k]) == static_cast<const void*>(ref->object_0)) body = others.data[k];
        }
        if (body) {
            const Vec3 d = Sub3(self->position_10, body->position_10);
            const float penetration = FullExtent(*tune_C) + FullExtent(*body) - std::sqrt(Dot3(d, d));
            if (entry.penetration > penetration) entry.penetration = penetration;
            if (penetration > 0.0f) {
                ++i;
                continue;
            }
        }
        // Gone or no longer touching: remove the entry, shifting the rest down.
        entry.ref.Release();
        for (int32_t k = i; k + 1 < list_5C.count; ++k) list_5C.data[k] = list_5C.data[k + 1];
        list_5C.data[list_5C.count - 1].ref.block = nullptr;
        --list_5C.count;
    }
    others.Release();
}

// @func 0x006BD3F4 DeferringBehaviorObject::Update
// Without a tether distance the agent just turns and probes the ground. With one it is
// pushed around by repulsors (drifting, state 1) and, after the tune's return delay,
// walks back to its tether point (state 2), giving up the walk when it is done or keeps
// running into other movers.
void DeferringBehaviorObject::Update(float dt) {
    BehaviourAgent& agent = *agent_8;
    const replay::MoverTune& tune = *tune_C;
    if (tune.tetherDist_BC == 0.0f) {
        small3::Mat44 here;
        GetTransform(&here);
        const Vec3 pos{here.m[3][0], here.m[3][1], here.m[3][2]};
        const Vec3 ahead{pos.x + here.m[0][0] * 100.0f, pos.y + here.m[0][1] * 100.0f, pos.z + here.m[0][2] * 100.0f};
        agent.contact_7C.TurnTowardsFacing(pos, velocity_18, dt, ahead, agent.ForceClientMotion());
        agent.UpdateGroundProbe(dt);
        return;
    }

    if (sap::Body* self = agent.repulsor_60) {
        // Movers we overlap share our "bumped" timer.
        navpower::Mover* me = MoverOfBody(*self);
        spatial::PodArray<sap::Body*> others;
        others.category = g_behaviourCategory;
        self->CollectOverlaps(others, true);
        for (int32_t i = 0; i < others.count; ++i)
            if (navpower::Mover* other = MoverOfBody(*others.data[i]); other && me) me->SyncTimerWhenOverlapping(*other);
        others.Release();
    }

    if (state_4 == 0) {
        Vec3 moved = Sub3(Position(), startPosition_30);
        const Vec3& normal = agent.point_10.normal_14;
        moved = Sub3(moved, Mul3(normal, Dot3(moved, normal)));
        if (FullExtent(tune) < std::sqrt(Dot3(moved, moved))) SetState(1);
    } else if (state_4 == 1) {
        if (idleTime_40 > tune.returnDelay_C0) SetState(2);
    } else {
        if (returner_14->IsIdle() ||
            small::GetSystemTime() - navpower::MoverOf(agent).timer_2C8 < 0.25f)
            SetState(0);
    }

    idleTime_40 += dt;
    age_44 += dt;
    pruneTimer_58 += dt;
    if (age_44 > 1.0f && !contactsRecorded_54) {
        RecordContacts();
        contactsRecorded_54 = 1;
    }
    if (pruneTimer_58 > 2.0f) {
        PruneContacts();
        pruneTimer_58 = 0;
    }
    if (state_4 <= 1) {
        Drift(dt);
        const float speed = std::sqrt(Dot3(velocity_18, velocity_18));
        if (MaxSpeed(agent) * 0.01f < speed) idleTime_40 = 0;
        return;
    }
    returner_14->PrepareStep(dt);
    returner_14->Update(dt);
    idleTime_40 = 0;
}

// ---- move in direction -------------------------------------------------------------------
// @func 0x00A78FFC MoveInDirectionBehaviorObject::Position
Vec3 MoveInDirectionBehaviorObject::Position() { return agent_4->ProbedPosition(); }

// @func 0x00A79140 MoveInDirectionBehaviorObject::GetTransform
void MoveInDirectionBehaviorObject::GetTransform(small3::Mat44* out) {
    agent_4->contact_7C.TransformAt(agent_4->ProbedPosition(), *out);
}

// @func 0x00A790A4 MoveInDirectionBehaviorObject::SetTargetPoint
void MoveInDirectionBehaviorObject::SetTargetPoint(const Vec3& point, WeakTarget* area) {
    agent_4->targets_64->SetFirst(point, area);
}

namespace {
Vec3 Normalized(const Vec3& v) {
    const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const float k = len > 1.0842022e-19f ? 1.0f / len : 0.0f;
    return {v.x * k, v.y * k, v.z * k};
}
float Length(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
}  // namespace

// @func 0x006BF63C MoveInDirectionBehaviorObject::IsBlockedAhead
bool MoveInDirectionBehaviorObject::IsBlockedAhead() {
    sap::Body* self = agent_4->repulsor_60;
    if (!self) return false;
    spatial::PodArray<sap::Body*> others;
    others.category = g_behaviourCategory;
    self->CollectOverlaps(others, true);
    const Vec3 pos = Position();
    const replay::MoverTune& tune = *agent_4->tune_4;
    const Vec3 dir = tune.clientMotion_FC ? Normalized(vector_2C) : direction_8;
    bool blocked = false;
    for (int32_t i = 0; i < others.count && !blocked; ++i) {
        const sap::Body& other = *others.data[i];
        const Vec3 d{pos.x - other.position_10.x, pos.y - other.position_10.y, pos.z - other.position_10.z};
        if (-(d.x * dir.x + d.y * dir.y + d.z * dir.z) <= 0.0f) continue;  // not in front
        const float dist = Length(d);
        const float reach = flags_24.b ? tune.radius_8.radius + other.radius_28
                                       : tune.radius_8.radius + tune.radius_8.outerCushion + tune.radius_8.innerCushion +
                                             other.radius_28 + other.outerCushion_2C + other.innerCushion_30;
        blocked = dist > 0.0f && reach > dist;
    }
    others.Release();
    return blocked;
}

// @func 0x006BF8A8 MoveInDirectionBehaviorObject::Update
// Slides the agent along its direction (client velocity with client motion) unless it is
// set to stop when blocked and something is in the way; keeps the velocity, turns the
// contact towards a point far ahead and steps the ground probe.
void MoveInDirectionBehaviorObject::Update(float dt) {
    BehaviourAgent& agent = *agent_4;
    Vec3 dir = direction_8;
    const Vec3 before = agent.point_10.position_4;
    if (flags_24.a && IsBlockedAhead()) {
        blockedTime_28 += dt;
    } else {
        float distance = dt * speed_14;
        if (agent.tune_4->clientMotion_FC) {
            distance = dt * Length(vector_2C);
            dir = Normalized(vector_2C);
        }
        blockedTime_28 = 0;
        agent.point_10.Slide(dir, distance);
    }
    agent.targets_64->SetFirst(agent.point_10.position_4, nullptr);
    const Vec3& after = agent.point_10.position_4;
    vector_18 = {(after.x - before.x) / dt, (after.y - before.y) / dt, (after.z - before.z) / dt};

    const Vec3 pos = Position();
    const float far = 100.0f * small2::GetCurrentContextValue();
    const Vec3 ahead{pos.x + dir.x * far, pos.y + dir.y * far, pos.z + dir.z * far};
    agent.contact_7C.TurnTowardsFacing(pos, vector_18, dt, ahead, agent.ForceClientMotion());
    agent.UpdateGroundProbe(dt);
}

// ---- puppet ------------------------------------------------------------------------------
// @func 0x00A78B98 PuppetBehavior::GetTransform
void PuppetBehavior::GetTransform(small3::Mat44* out) { small3::BuildTransform(*out, rotation_18, position_C); }

// @func 0x00A78B6C PuppetBehavior::SetTargetPoint
void PuppetBehavior::SetTargetPoint(const Vec3& point, WeakTarget* area) { agent_4->targets_64->SetFirst(point, area); }

// @func 0x00A78AF4 PuppetBehavior::Position
Vec3 PuppetBehavior::Position() { return position_C; }

// @func 0x006BA55C PuppetBehavior::ResumeAt
void PuppetBehavior::ResumeAt(const small3::Mat44& transform, const Vec3&, const area::Area*) {
    position_C = {transform.m[3][0], transform.m[3][1], transform.m[3][2]};
    rotation_18 = QuatFromMatrix(transform);
}

// @func 0x00A78AEC PuppetBehavior::GetStateName
const char* PuppetBehavior::GetStateName() const { return "Puppet"; }
// @func 0x00A78B18 PuppetBehavior::CanEnterArea
bool PuppetBehavior::CanEnterArea(const area::Area*) { return false; }
// @func 0x00A78B20 PuppetBehavior::OnAreaChanged
void PuppetBehavior::OnAreaChanged(const Vec3&, const void*, const Vec3&, const area::Area*, const Vec3&) {}
// @func 0x006BA430 PuppetBehavior::Update
void PuppetBehavior::Update(float) {}

// NOTE: the code after this function (0x006BA454) is a static initialiser of a default table.
// @func 0x006BA434 PuppetBehavior::QueryPushable
void PuppetBehavior::QueryPushable(sap::BodyState* out) {
    out->pushable = agent_4->tune_4->repulsionConstraintMode_9C != 0 ? sap::kPushedFreely : sap::kNotPushed;
}

// @func 0x00A78B24 PuppetBehavior::SetPuppetPos
void PuppetBehavior::SetPuppetPos(const Vec3& pos) { position_C = pos; }
// @func 0x00A78B44 PuppetBehavior::SetPuppetRot
void PuppetBehavior::SetPuppetRot(const small::Vec4& rot) { rotation_18 = {rot.x, rot.y, rot.z, rot.w}; }

// @func 0x006BA5D0 PuppetBehavior::OnRepulsorMove
void PuppetBehavior::OnRepulsorMove(const Vec3& velocity, float dt) {
    const uint32_t mode = agent_4->tune_4->repulsionConstraintMode_9C;
    if (mode == 0) return;
    Vec3 move = Mul3(velocity, dt);
    // A zero normal leaves the move as it is.
    const Vec3 normal = mode == 1 ? r13::AxisDirection(small2::GetCurrentContextWord()) : normal_28;
    move = Sub3(move, Mul3(normal, Dot3(move, normal)));
    position_C = Add3(position_C, move);
}

// ---- walker: small slots -----------------------------------------------------------------
// @func 0x0068EAE4 WalkerBehavior::GetStateName
const char* WalkerBehavior::GetStateName() const {
    switch (state_120) {
        case 0: return "Walker: done_moving";
        case 1: return "Walker: initial_rotation";
        case 2: return "Walker: path_move";
        case 3: return "Walker: decel_to_stop";
        case 4: return "Walker: final_rotation";
        default: return "Walker: none";
    }
}

// @func 0x0068D9E8 WalkerBehavior::ResumeAt
void WalkerBehavior::ResumeAt(const small3::Mat44&, const Vec3&, const area::Area*) {}
// @func 0x0068D9F0 WalkerBehavior::DesiredVelocity
Vec3 WalkerBehavior::DesiredVelocity() { return velocity_14; }
// @func 0x0068D9CC WalkerBehavior::QueryPushable
void WalkerBehavior::QueryPushable(sap::BodyState* out) {
    if (state_120 == 2 || state_120 == 3) out->pushable = sap::kPushedFreely;
}
// @func 0x0068DA14 WalkerBehavior::Slot30
bool WalkerBehavior::Slot30() const { return false; }
// @func 0x00A77ED0 WalkerBehavior::FlockId
uint32_t WalkerBehavior::FlockId() const { return agent_4->flockId_68; }
// @func 0x00A77EDC WalkerBehavior::RepulsorType
int32_t WalkerBehavior::RepulsorType() const { return agent_4->tune_4->repulsorType_20; }

// @func 0x0068E0A0 WalkerBehavior::OnClientMotion
void WalkerBehavior::OnClientMotion(const Vec3& velocity) {
    Vec3 v = velocity;
    const SurfacePoint& point = agent_4->point_10;
    Vec3 up;
    if (point.GetNormal(&up)) {
        v = Sub3(v, Mul3(up, Dot3(v, up)));
        if (point.edgeMode_28 == 1) {
            const Vec3 n = point.EdgeOutwardNormal();
            const float out = Dot3(n, v);
            if (out > 0.0f) v = Sub3(v, Mul3(n, out));
        }
    }
    field_158 = v;
    flag_16C = 1;
    (field_168 == 0 ? field_170 : field_17C) = v;
    if (++field_168 > 1) field_168 = 0;
}

// ---- deferring: small slots --------------------------------------------------------------
// @func 0x00A78BD4 DeferringBehaviorObject::GetStateName
const char* DeferringBehaviorObject::GetStateName() const {
    switch (state_4) {
        case 1: return "Idle: pushed";
        case 2: return "Idle: goingHome";
        default: return "Idle: atRest";
    }
}

// @func 0x00A78DD0 DeferringBehaviorObject::OrientInDirectionOfTravel
void DeferringBehaviorObject::OrientInDirectionOfTravel() { agent_8->contact_7C.FaceDirectionOfTravel(); }
// @func 0x00A78DA0 DeferringBehaviorObject::OrientStrictlyInDirectionOfTravel
void DeferringBehaviorObject::OrientStrictlyInDirectionOfTravel() { agent_8->contact_7C.FaceStrictlyDirectionOfTravel(); }
// @func 0x00A78D70 DeferringBehaviorObject::OrientTowardsTargetPos
void DeferringBehaviorObject::OrientTowardsTargetPos(const Vec3& point) { agent_8->contact_7C.FacePoint(point); }
// @func 0x00A78D40 DeferringBehaviorObject::OrientInDirection
void DeferringBehaviorObject::OrientInDirection(const Vec3& dir) { agent_8->contact_7C.FaceFixedDirection(dir); }

// @func 0x006BAD90 DeferringBehaviorObject::CanEnterArea
bool DeferringBehaviorObject::CanEnterArea(const area::Area* area) {
    return returner_14 ? returner_14->CanEnterArea(area) : agent_8->AcceptsArea(*area);
}

// @func 0x006BB478 DeferringBehaviorObject::OnEdgeBlocked
void DeferringBehaviorObject::OnEdgeBlocked(const Vec3& outward) {
    const float into = Dot3(velocity_18, outward);
    if (into > 0.0f) velocity_18 = Sub3(velocity_18, Mul3(outward, into));
}

// @func 0x006BA888 DeferringBehaviorObject::DesiredVelocity
Vec3 DeferringBehaviorObject::DesiredVelocity() { return returner_14 ? returner_14->DesiredVelocity() : velocity_18; }

// @func 0x006BB360 DeferringBehaviorObject::OnClientMotion
void DeferringBehaviorObject::OnClientMotion(const Vec3& velocity) {
    if (returner_14)
        returner_14->OnClientMotion(velocity);
    else
        vector_48 = velocity;
}

// @func 0x006BA920 DeferringBehaviorObject::QueryPushable
void DeferringBehaviorObject::QueryPushable(sap::BodyState* out) {
    if (returner_14)
        returner_14->QueryPushable(out);
    else if (tune_C->tetherDist_BC > 0.0f)
        out->pushable = sap::kPushedFreely;
}

// @func 0x006BA9B0 DeferringBehaviorObject::DebugDraw
void DeferringBehaviorObject::DebugDraw() {}

// NOTE: this item also holds a following static initialiser.
// @func 0x006BB13C DeferringBehaviorObject::GetTetherPoint
bool DeferringBehaviorObject::GetTetherPoint(Vec3* out) const {
    if (out) *out = small3::TransformPoint(agent_8->space_0->toWorld_3C, position_24);
    return true;
}

// ---- move in direction: small slots ------------------------------------------------------
// @func 0x00A78FF4 MoveInDirectionBehaviorObject::GetStateName
const char* MoveInDirectionBehaviorObject::GetStateName() const { return "MoveInDirection"; }
// @func 0x00A79254 MoveInDirectionBehaviorObject::OrientInDirectionOfTravel
void MoveInDirectionBehaviorObject::OrientInDirectionOfTravel() { agent_4->contact_7C.FaceDirectionOfTravel(); }
// @func 0x00A79224 MoveInDirectionBehaviorObject::OrientStrictlyInDirectionOfTravel
void MoveInDirectionBehaviorObject::OrientStrictlyInDirectionOfTravel() {
    agent_4->contact_7C.FaceStrictlyDirectionOfTravel();
}
// @func 0x00A791F4 MoveInDirectionBehaviorObject::OrientTowardsTargetPos
void MoveInDirectionBehaviorObject::OrientTowardsTargetPos(const Vec3& point) { agent_4->contact_7C.FacePoint(point); }
// @func 0x00A791C4 MoveInDirectionBehaviorObject::OrientInDirection
void MoveInDirectionBehaviorObject::OrientInDirection(const Vec3& dir) { agent_4->contact_7C.FaceFixedDirection(dir); }
// @func 0x00A79080 MoveInDirectionBehaviorObject::ResumeAt
void MoveInDirectionBehaviorObject::ResumeAt(const small3::Mat44&, const Vec3&, const area::Area*) {}
// @func 0x00A7910C MoveInDirectionBehaviorObject::CanEnterArea
bool MoveInDirectionBehaviorObject::CanEnterArea(const area::Area* area) { return agent_4->AcceptsArea(*area); }
// @func 0x006BF248 MoveInDirectionBehaviorObject::OnEdgeBlocked
void MoveInDirectionBehaviorObject::OnEdgeBlocked(const Vec3&) {}
// @func 0x006BF5F0 MoveInDirectionBehaviorObject::DesiredVelocity
Vec3 MoveInDirectionBehaviorObject::DesiredVelocity() { return Mul3(direction_8, speed_14); }

// @func 0x006BFB9C MoveInDirectionBehaviorObject::OnClientMotion
void MoveInDirectionBehaviorObject::OnClientMotion(const Vec3& velocity) {
    vector_2C = velocity;
    const WeakProxy* proxy = agent_4->point_10.area_10;
    if (!proxy || !proxy->target_0) return;
    const Vec3 n = spatial::AreaNormal(*reinterpret_cast<const area::Area*>(proxy->target_0));
    vector_2C = Sub3(velocity, Mul3(n, Dot3(n, velocity)));
}

// @func 0x006BF24C MoveInDirectionBehaviorObject::QueryPushable
void MoveInDirectionBehaviorObject::QueryPushable(sap::BodyState* out) {
    out->pushable = flags_24.c ? sap::kPushedFreely : sap::kNotPushed;
}

// @func 0x00A79084 MoveInDirectionBehaviorObject::IsBlocked
bool MoveInDirectionBehaviorObject::IsBlocked() const { return blockedTime_28 > 0.0f; }

// ---- jumping: small slots ----------------------------------------------------------------
// @func 0x006BD9E0 JumpingBehavior::GetStateName
const char* JumpingBehavior::GetStateName() const {
    if (flag_9E) return "Jumping: custom";
    return IsWaiting() ? "Jumping: isWaiting" : "Jumping: DEFAULT";
}

// @func 0x00A78E3C JumpingBehavior::Position
Vec3 JumpingBehavior::Position() { return position_60; }
// @func 0x00A78ED0 JumpingBehavior::GetTransform
void JumpingBehavior::GetTransform(small3::Mat44* out) { CurrentTransform(out); }
// @func 0x00A78E60 JumpingBehavior::ResumeAt
void JumpingBehavior::ResumeAt(const small3::Mat44&, const Vec3&, const area::Area*) {}
// @func 0x00A78E64 JumpingBehavior::CanEnterArea
bool JumpingBehavior::CanEnterArea(const area::Area*) { return false; }
// @func 0x00A78E6C JumpingBehavior::OnAreaChanged
void JumpingBehavior::OnAreaChanged(const Vec3&, const void*, const Vec3&, const area::Area*, const Vec3&) {}
// @func 0x00A78E70 JumpingBehavior::DesiredVelocity
Vec3 JumpingBehavior::DesiredVelocity() { return waiting_9D ? small::g_defaultVector : velocity_88; }
// @func 0x006BDA70 JumpingBehavior::SetTargetPoint
void JumpingBehavior::SetTargetPoint(const Vec3&, WeakTarget*) {}
// @func 0x00A78E00 JumpingBehavior::HasLanded
bool JumpingBehavior::HasLanded() const { return phase_98 == 2; }
// @func 0x00A78E24 JumpingBehavior::TimeLeft
float JumpingBehavior::TimeLeft() const { return duration_50 - elapsed_94; }
// @func 0x00A78E34 JumpingBehavior::IsWaiting
bool JumpingBehavior::IsWaiting() const { return waiting_9D != 0; }
// @func 0x006BDAF4 JumpingBehavior::SetCustomLinkPos
void JumpingBehavior::SetCustomLinkPos(const Vec3& pos) { position_60 = pos; }
// @func 0x006BDACC JumpingBehavior::SetCustomLinkRot
void JumpingBehavior::SetCustomLinkRot(const small::Vec4& rot) { rotation_78 = {rot.x, rot.y, rot.z, rot.w}; }
// @func 0x00A78EC8 JumpingBehavior::IsInCustomLink
bool JumpingBehavior::IsInCustomLink() const { return flag_9E != 0; }

// ---- agent and surface point -------------------------------------------------------------
// @func 0x00686C18 BehaviourAgent::AcceptsArea
bool BehaviourAgent::AcceptsArea(const area::Area& area) const {
    return area.PassesFilter(tune_4->obstacleMode_48, tune_4->obstacleBlockageFlags_4C, tune_4->areaUsageFlags_F8);
}

// @func 0x006C259C SurfacePoint::FilterAccepts
bool SurfacePoint::FilterAccepts(const area::Area& area) const {
    return area.PassesFilter(areaFilter->obstacleMode, areaFilter->obstacleBlockageFlags, areaFilter->areaUsageFlags);
}

// @func 0x006D074C SurfacePoint::GetNormal
bool SurfacePoint::GetNormal(Vec3* out) const {
    if (!area_10 || !area_10->target_0) return false;
    *out = normal_14;
    return true;
}

// @func 0x006D0794 SurfacePoint::EdgeOutwardNormal
Vec3 SurfacePoint::EdgeOutwardNormal() const {
    if (edgeMode_28 != 1 || !area_10 || !area_10->target_0) return small::g_defaultVector;
    const uint32_t from = static_cast<uint32_t>(field_24);
    const Vec3 e = Sub3(edgeArea_20->Corner((from + 1) % edgeArea_20->EdgeCount()), edgeArea_20->Corner(from));
    const Vec3& u = normal_14;
    const Vec3 n{e.y * u.z - e.z * u.y, e.z * u.x - e.x * u.z, e.x * u.y - e.y * u.x};
    const float len = std::sqrt(Dot3(n, n));
    return Mul3(n, len >= 1.0842022e-19f ? 1.0f / len : 0.0f);
}

}  // namespace navpower::r23

namespace navpower::r23 {
// @func 0x006BB3E8 DeferringBehaviorObject::ResumeAt
void DeferringBehaviorObject::ResumeAt(const small3::Mat44& transform, const small::Vec3& velocity, const area::Area*) {
    SetState(0);
    const Vec3 position{transform.m[3][0], transform.m[3][1], transform.m[3][2]};
    startPosition_30 = position;
    position_24 = position;
    velocity_18 = velocity;
}
// ---- area changes while sliding (MoverBehaviour slot 11) -------------------------------

namespace {
// `v` turned about the crossed edge from the plane of `from` into the plane of `to`.
Vec3 TurnOverEdge(const Vec3& v, const Vec3& edgeDir, const area::Area& from, const area::Area& to) {
    return r13::ReframeAroundAxis(v, edgeDir, spatial::AreaNormal(from), spatial::AreaNormal(to));
}
}  // namespace

// @func 0x006BBB60 DeferringBehaviorObject::OnAreaChanged
void DeferringBehaviorObject::OnAreaChanged(const Vec3& oldPos, const void* oldArea, const Vec3& newPos,
                                            const area::Area* newArea, const Vec3& edgeDir) {
    if (returner_14) {
        returner_14->OnAreaChanged(oldPos, oldArea, newPos, newArea, edgeDir);
        return;
    }
    const auto& from = *static_cast<const area::Area*>(oldArea);
    agent_8->contact_7C.CrossOntoArea(from, *newArea, edgeDir);
    if (agent_8->probe_14C) agent_8->probe_14C->FollowAreaChange(oldPos, newPos);
    velocity_18 = TurnOverEdge(velocity_18, edgeDir, from, *newArea);
}

// @func 0x006BFE78 MoveInDirectionBehaviorObject::OnAreaChanged
void MoveInDirectionBehaviorObject::OnAreaChanged(const Vec3& oldPos, const void* oldArea, const Vec3& newPos,
                                                  const area::Area* newArea, const Vec3& edgeDir) {
    const auto& from = *static_cast<const area::Area*>(oldArea);
    const Vec3 d = TurnOverEdge(direction_8, edgeDir, from, *newArea);
    const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    const float inv = len - 1.0842022e-19f >= 0.0f ? 1.0f / len : 0.0f;
    direction_8 = {d.x * inv, d.y * inv, d.z * inv};
    if (agent_4->tune_4->clientMotion_FC) vector_2C = TurnOverEdge(vector_2C, edgeDir, from, *newArea);
    agent_4->contact_7C.CrossOntoArea(from, *newArea, edgeDir);
    if (agent_4->probe_14C) agent_4->probe_14C->FollowAreaChange(oldPos, newPos);
}

// @func 0x0069D618 WalkerBehavior::OnAreaChanged
void WalkerBehavior::OnAreaChanged(const Vec3& oldPos, const void* oldArea, const Vec3& newPos,
                                   const area::Area* newArea, const Vec3& edgeDir) {
    BehaviourAgent& agent = *agent_4;
    if (agent.probe_14C) agent.probe_14C->FollowAreaChange(oldPos, newPos);
    // The route now starts where the agent is.
    // NOTE: the area record's first word is its weak proxy slot (see SurfacePoint::BindArea).
    agent.targets_64->SetFirst(newPos, reinterpret_cast<WeakTarget*>(const_cast<area::Area*>(newArea)));
    int32_t count = 0;
    agent.targets_64->UpdatedAreaPath(&count);
    RefreshFrames(true);
    flag_10C = 1;
    // NOTE: the original passes no clearance (whatever is in f1); 0 is used here.
    NextWaypoint(field_30, &field_3C, nullptr, 0.0f);

    const auto& from = *static_cast<const area::Area*>(oldArea);
    agent.contact_7C.CrossOntoArea(from, *newArea, edgeDir);
    velocity_14 = TurnOverEdge(velocity_14, edgeDir, from, *newArea);
    startPos_8 = agent.ProbedPosition();
}

// @func 0x0068F670 WalkerBehavior::OnCornerStop
void WalkerBehavior::OnCornerStop(const Vec3& a, const Vec3& b) {
    auto dot = [](const Vec3& p, const Vec3& q) { return p.x * q.x + p.y * q.y + p.z * q.z; };
    auto cross = [](const Vec3& p, const Vec3& q) {
        return Vec3{p.y * q.z - p.z * q.y, p.z * q.x - p.x * q.z, p.x * q.y - p.y * q.x};
    };
    // Does `v` point out of the corner, between a and b?
    auto between = [&](const Vec3& v) {
        return dot(v, a) > 0.0f && dot(v, b) > 0.0f && dot(cross(v, a), cross(v, b)) <= 0.0f;
    };
    const bool moving = velocity_14.x != 0.0f || velocity_14.y != 0.0f || velocity_14.z != 0.0f;
    if (moving && !between(velocity_14)) velocity_14 = {0, 0, 0};

    if (state_120 != 2) return;
    const int32_t facing = agent_4->contact_7C.facingMode_8;
    if (facing == kFaceTargetPos || facing == kFaceDirection) return;
    if (between(agent_4->contact_7C.DirectionAtAngle())) return;
    BeginArrival();
}

}  // namespace navpower::r23
