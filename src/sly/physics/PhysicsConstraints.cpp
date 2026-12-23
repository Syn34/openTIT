// openTIT - Constraints of the PC physics world (see PhysicsConstraints.h).
#include "sly/physics/PhysicsConstraints.h"
#include "sly/physics/HavokWorldAdapters.h"

#include <algorithm>
#include <cmath>

#include "middleware/havok/hkConstraintDataLayouts.h"
#include "middleware/havok/hkConstraintJacobians.h"
#include "middleware/havok/hkConstraintMotors.h"
#include "middleware/havok/hkParametricCurve.h"

namespace sly {
namespace physics {

namespace {

float InverseMass(const Body* body)
{
    if (!body || !body->IsDynamic())
        return 0.0f;
    const float mass = body->Mass();
    return mass > 0.0f ? 1.0f / mass : 0.0f;
}

ape::Vec3 Sub(const ape::Vec3& a, const ape::Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f}; }
ape::Vec3 AddScaled(const ape::Vec3& a, const ape::Vec3& b, float s)
{
    return {a.x + b.x * s, a.y + b.y * s, a.z + b.z * s, 0.0f};
}

// Velocity of a body's point (linear plus the turn about the centre of mass).
ape::Vec3 PointVelocity(const Body* body, const ape::Vec3& point)
{
    const ape::Vec3& v = body->LinearVelocity();
    const ape::Vec3& w = body->AngularVelocity();
    const ape::Vec3 r = Sub(point, body->CenterOfMass());
    return {v.x + w.y * r.z - w.z * r.y, v.y + w.z * r.x - w.x * r.z, v.z + w.x * r.y - w.y * r.x, 0.0f};
}

float Dot3(const ape::Vec3& a, const ape::Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
ape::Vec3 Cross3(const ape::Vec3& a, const ape::Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f};
}
ape::Vec3 Scaled(const ape::Vec3& v, float s) { return {v.x * s, v.y * s, v.z * s, 0.0f}; }
ape::Vec3 Normalized(const ape::Vec3& v)
{
    const float len = std::sqrt(Dot3(v, v));
    return len > 1e-12f ? Scaled(v, 1.0f / len) : ape::Vec3{1.0f, 0.0f, 0.0f, 0.0f};
}

// The mean of the body's moments of inertia.
float MeanInertia(const Body* body)
{
    const ape::Vec3 moments = body->LocalInertia();
    return (moments.x + moments.y + moments.z) / 3.0f;
}

// How much an angular impulse turns the body (0 for bodies that do not give).
float InverseInertia(const Body* body)
{
    if (!body || !body->IsDynamic())
        return 0.0f;
    const float inertia = MeanInertia(body);
    return inertia > 0.0f ? 1.0f / inertia : 0.0f;
}

void AddAngularVelocity(Body* body, const ape::Vec3& delta)
{
    body->SetAngularVelocity(AddScaled(body->AngularVelocity(), delta, 1.0f));
}

hk::Vector4 ToHk(const ape::Vec3& v) { return {v.x, v.y, v.z, 0.0f}; }

// The rows of a constraint of the given strength (hkpMalleableConstraintData).
void AddSoftenedRows(const hk::constraint::ConstraintDataBase& data, float strength,
                     const hk::solver::SchemaBuildInfo& info, void* runtime, hk::solver::SchemaStream& stream,
                     const hk::solver::ConstraintModifier* modifiers = nullptr)
{
    if (strength <= 0.0f)
        return;
    hk::solver::SchemaBuildInfo softened = info;
    softened.virtMassFactor *= strength;
    hk::solver::buildConstraintJacobian({nullptr, &data}, modifiers, softened, runtime, stream);
}

} // namespace

Constraint::Constraint(Body* a, Body* b) : m_bodies{a, b}
{
    for (Body* body : m_bodies)
        if (body)
            body->AddReference();
}

Constraint::~Constraint()
{
    for (Body* body : m_bodies)
        if (body)
            body->RemoveReference();
}

void Constraint::RemoveReference()
{
    if (--m_refCount <= 0)
        delete this;
}

void Constraint::SetStrength(float strength)
{
    m_strength = std::clamp(strength, 0.0f, 1.0f);
}

BallSocketConstraint::BallSocketConstraint(Body* a, const ape::Vec3& pivotInA, Body* b, const ape::Vec3& pivotInB)
    : Constraint(a, b)
{
    SetPivots(pivotInA, pivotInB);
}

void BallSocketConstraint::SetPivots(const ape::Vec3& pivotInA, const ape::Vec3& pivotInB)
{
    m_pivots[0] = {pivotInA.x, pivotInA.y, pivotInA.z, 0.0f};
    m_pivots[1] = {pivotInB.x, pivotInB.y, pivotInB.z, 0.0f};
    for (Body* body : {BodyA(), BodyB()})
        if (body)
            body->Activate();
}

ape::Vec3 BallSocketConstraint::WorldPivotA() const
{
    return BodyA() ? TransformPoint(BodyA()->Transform(), m_pivots[0]) : m_pivots[0];
}

ape::Vec3 BallSocketConstraint::WorldPivotB() const
{
    return BodyB() ? TransformPoint(BodyB()->Transform(), m_pivots[1]) : m_pivots[1];
}

void BallSocketConstraint::Solve(float dt)
{
    Body* a = BodyA();
    Body* b = BodyB();
    const float wa = InverseMass(a);
    const float wb = InverseMass(b);
    const float total = wa + wb;
    if (total <= 0.0f || dt <= 0.0f || Strength() <= 0.0f)
        return;

    // Velocities: the pivots stop moving apart.
    const ape::Vec3 pa = WorldPivotA();
    const ape::Vec3 pb = WorldPivotB();
    ape::Vec3 relative = PointVelocity(b, pb);
    if (a)
        relative = Sub(relative, PointVelocity(a, pa));
    const float share = Strength() / total;
    if (wa > 0.0f)
        a->SetLinearVelocity(AddScaled(a->LinearVelocity(), relative, share * wa));
    if (wb > 0.0f)
        b->SetLinearVelocity(AddScaled(b->LinearVelocity(), relative, -share * wb));

    // Positions: the remaining gap is closed.
    const ape::Vec3 gap = Sub(pb, pa);
    if (wa > 0.0f) {
        ape::Matrix34 m = a->Transform();
        m.translation = AddScaled(m.translation, gap, share * wa);
        a->SetTransform(m);
    }
    if (wb > 0.0f) {
        ape::Matrix34 m = b->Transform();
        m.translation = AddScaled(m.translation, gap, -share * wb);
        b->SetTransform(m);
    }
}

void BallSocketConstraint::AddRows(const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream)
{
    hk::constraint::BallAndSocketData data;
    data.setInBodySpace(ToHk(m_pivots[0]), ToHk(m_pivots[1]));
    AddSoftenedRows(data, Strength(), info, SolverRuntime(), stream);
}

float MomentOfInertiaAbout(const Body* body, const ape::Vec3& worldAxis)
{
    if (!body)
        return 0.0f;
    const ape::Vec3 axis = InverseRotateVector(body->Transform(), Normalized(worldAxis));
    const ape::Vec3 moments = body->LocalInertia();
    return axis.x * axis.x * moments.x + axis.y * axis.y * moments.y + axis.z * axis.z * moments.z;
}

LimitedHingeConstraint::LimitedHingeConstraint(Body* a, Body* b, const ape::Vec3& pivotWorld,
                                               const ape::Vec3& axisWorld)
    : Constraint(a, b)
{
    const ape::Vec3 axis = Normalized(axisWorld);
    // Any direction normal to the axis serves as the angle's zero.
    const ape::Vec3 helper = std::fabs(axis.x) < 0.9f ? ape::Vec3{1.0f, 0.0f, 0.0f, 0.0f}
                                                      : ape::Vec3{0.0f, 1.0f, 0.0f, 0.0f};
    const ape::Vec3 ref = Normalized(Cross3(axis, helper));
    Body* bodies[2] = {a, b};
    for (int i = 0; i < 2; ++i) {
        if (bodies[i]) {
            const ape::Matrix34& m = bodies[i]->Transform();
            m_pivots[i] = InverseTransformPoint(m, pivotWorld);
            m_axes[i] = InverseRotateVector(m, axis);
            m_refs[i] = InverseRotateVector(m, ref);
        } else {
            m_pivots[i] = {pivotWorld.x, pivotWorld.y, pivotWorld.z, 0.0f};
            m_axes[i] = axis;
            m_refs[i] = ref;
        }
        if (bodies[i])
            bodies[i]->Activate();
    }
}

void LimitedHingeConstraint::SetLimits(float minAngle, float maxAngle)
{
    m_minAngle = std::min(minAngle, 0.0f);
    m_maxAngle = std::max(maxAngle, 0.0f);
}

ape::Vec3 LimitedHingeConstraint::WorldAxis() const
{
    return BodyA() ? RotateVector(BodyA()->Transform(), m_axes[0]) : m_axes[0];
}

float LimitedHingeConstraint::Angle() const
{
    const ape::Vec3 axis = WorldAxis();
    const ape::Vec3 refA = BodyA() ? RotateVector(BodyA()->Transform(), m_refs[0]) : m_refs[0];
    const ape::Vec3 refB = BodyB() ? RotateVector(BodyB()->Transform(), m_refs[1]) : m_refs[1];
    return std::atan2(Dot3(Cross3(refA, refB), axis), Dot3(refA, refB));
}

void LimitedHingeConstraint::Solve(float dt)
{
    Body* a = BodyA();
    Body* b = BodyB();
    if (dt <= 0.0f || Strength() <= 0.0f)
        return;
    const float strength = Strength();
    constexpr float kBias = 0.2f;   // share of an angular error corrected per step

    // 1. The pivots stay together (velocities, then positions).
    const float wa = InverseMass(a);
    const float wb = InverseMass(b);
    if (wa + wb > 0.0f) {
        const ape::Vec3 pa = a ? TransformPoint(a->Transform(), m_pivots[0]) : m_pivots[0];
        const ape::Vec3 pb = b ? TransformPoint(b->Transform(), m_pivots[1]) : m_pivots[1];
        ape::Vec3 relative = b ? PointVelocity(b, pb) : ape::Vec3{};
        if (a)
            relative = Sub(relative, PointVelocity(a, pa));
        const float share = strength / (wa + wb);
        if (wa > 0.0f)
            a->SetLinearVelocity(AddScaled(a->LinearVelocity(), relative, share * wa));
        if (wb > 0.0f)
            b->SetLinearVelocity(AddScaled(b->LinearVelocity(), relative, -share * wb));
        const ape::Vec3 gap = Sub(pb, pa);
        if (wa > 0.0f) {
            ape::Matrix34 m = a->Transform();
            m.translation = AddScaled(m.translation, gap, share * wa);
            a->SetTransform(m);
        }
        if (wb > 0.0f) {
            ape::Matrix34 m = b->Transform();
            m.translation = AddScaled(m.translation, gap, -share * wb);
            b->SetTransform(m);
        }
    }

    // 2. The bodies turn only about the axis.
    const float ia = InverseInertia(a);
    const float ib = InverseInertia(b);
    if (ia + ib <= 0.0f)
        return;
    const float angularShare = strength / (ia + ib);
    const ape::Vec3 axis = WorldAxis();
    const ape::Vec3 axisB = b ? RotateVector(b->Transform(), m_axes[1]) : m_axes[1];
    ape::Vec3 relW = b ? b->AngularVelocity() : ape::Vec3{};
    if (a)
        relW = Sub(relW, a->AngularVelocity());
    const float axial = Dot3(relW, axis);
    ape::Vec3 offAxis = Sub(relW, Scaled(axis, axial));
    // Misalignment of B's axis: turn B's axis back onto A's.
    offAxis = AddScaled(offAxis, Cross3(axisB, axis), -kBias / dt);
    ape::Vec3 correction = Scaled(offAxis, angularShare);

    // 3. Limits and motor act along the axis.
    const float angle = Angle();
    float axialDelta = 0.0f;  // change of the relative axial velocity wanted
    if (angle > m_maxAngle) {
        const float target = -(angle - m_maxAngle) * kBias / dt;
        if (axial > target)
            axialDelta = target - axial;
    } else if (angle < m_minAngle) {
        const float target = (m_minAngle - angle) * kBias / dt;
        if (axial < target)
            axialDelta = target - axial;
    }
    if (MotorActive()) {
        float torque = -m_motor.stiffness * angle - m_motor.damping * axial;
        torque = std::clamp(torque, -m_motor.maxForce, m_motor.maxForce);
        // Torque over the step, as a change of relative angular velocity.
        axialDelta += torque * dt * (ia + ib);
    }
    correction = AddScaled(correction, axis, -axialDelta * angularShare);

    if (ia > 0.0f)
        AddAngularVelocity(a, Scaled(correction, ia));
    if (ib > 0.0f)
        AddAngularVelocity(b, Scaled(correction, -ib));
}

void LimitedHingeConstraint::AddRows(const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream)
{
    hk::constraint::LimitedHingeData data;
    data.setInBodySpace(ToHk(m_pivots[0]), ToHk(m_pivots[1]), ToHk(m_axes[0]), ToHk(m_axes[1]), ToHk(m_refs[0]),
                        ToHk(m_refs[1]));
    auto& atoms = data.m_atoms;
    // An angle never goes past half a turn, so wider limits are none.
    constexpr float kHalfTurn = 3.14159265f;
    atoms.angLimit.isEnabled = m_minAngle > -kHalfTurn || m_maxAngle < kHalfTurn;
    // The rows measure A's turn relative to B, Angle() that of B relative to A.
    atoms.angLimit.minAngle = -m_maxAngle;
    atoms.angLimit.maxAngle = -m_minAngle;
    hk::SpringDamperConstraintMotor motor(m_motor.stiffness, m_motor.damping, m_motor.maxForce);
    atoms.angMotor.isEnabled = MotorActive();
    atoms.angMotor.motor = &motor;
    AddSoftenedRows(data, Strength(), info, SolverRuntime(), stream);
    atoms.angMotor.motor = nullptr;   // not the data's to release
}

DataConstraint::DataConstraint(Body* a, Body* b, const hk::constraint::ConstraintDataBase* data,
                               std::unique_ptr<hk::LinearParametricCurve> path)
    : Constraint(a, b), m_data(data), m_path(std::move(path))
{
}

DataConstraint::~DataConstraint() { m_data->removeReference(); }

void DataConstraint::Solve(float dt)
{
    using Type = hk::constraint::ConstraintDataBase::Type;
    const auto solveAt = [&](const hk::Vector4& a, const hk::Vector4& b) {
        BallSocketConstraint pivots(BodyA(), { a.x, a.y, a.z, 0.0f }, BodyB(), { b.x, b.y, b.z, 0.0f });
        pivots.SetStrength(Strength());
        pivots.Solve(dt);
    };
    const auto solveAtFrames = [&](const hk::constraint::SetLocalTransformsAtom& frames) {
        solveAt(frames.transformA.translation, frames.transformB.translation);
    };
    switch (m_data->getType()) {
    case Type::BallAndSocket: {
        const auto& pivots = static_cast<const hk::constraint::BallAndSocketData&>(*m_data).m_atoms.pivots;
        return solveAt(pivots.translationA, pivots.translationB);
    }
    case Type::Hinge: return solveAtFrames(static_cast<const hk::constraint::HingeData&>(*m_data).m_atoms.transforms);
    case Type::LimitedHinge:
        return solveAtFrames(static_cast<const hk::constraint::LimitedHingeData&>(*m_data).m_atoms.transforms);
    case Type::Ragdoll:
        return solveAtFrames(static_cast<const hk::constraint::RagdollData&>(*m_data).m_atoms.transforms);
    default: return;
    }
}

void DataConstraint::AddRows(const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream)
{
    using Type = hk::constraint::ConstraintDataBase::Type;
    if (m_data->getType() == Type::PointToPath) {
        if (m_path)
            hk::solver::buildPointToPathJacobian(static_cast<const hk::constraint::PointToPathData&>(*m_data), *m_path,
                                                 info, *static_cast<hk::solver::PointToPathRuntime*>(SolverRuntime()),
                                                 stream);
        return;
    }
    if (m_data->getType() == Type::Generic) {
        // The commands keep their angles in the data, which is this constraint's alone.
        auto& data = const_cast<hk::constraint::GenericConstraintData&>(
            static_cast<const hk::constraint::GenericConstraintData&>(*m_data));
        hk::solver::buildGenericJacobian(data, info, SolverRuntime(), stream);
        return;
    }
    if (m_data->getType() == Type::Breakable)
        BreakIfOverloaded(static_cast<const hk::constraint::BreakableData&>(*m_data));
    AddSoftenedRows(*m_data, Strength(), info, SolverRuntime(), stream, m_modifiers.empty() ? nullptr : m_modifiers.data());
}

// NOTE: paths and generic constraints have builders of their own, which know no modifiers.
void DataConstraint::SetModifiers(std::vector<hk::solver::ConstraintModifier> modifiers)
{
    m_modifiers = std::move(modifiers);
    for (size_t i = 0; i < m_modifiers.size(); ++i)
        m_modifiers[i].child = i + 1 < m_modifiers.size() ? &m_modifiers[i + 1] : nullptr;
}

void DataConstraint::SetPath(std::unique_ptr<hk::LinearParametricCurve> path) { m_path = std::move(path); }

// NOTE: the console looks right after the solver (hk::solver::checkBreakableResults), tells listeners, which the game
// has none of, and may give the bodies part of their velocities back; here the joint lets go one step later.
void DataConstraint::BreakIfOverloaded(const hk::constraint::BreakableData& data)
{
    auto* const results = static_cast<hk::solver::SolverResult*>(SolverRuntime());
    auto& own = *reinterpret_cast<hk::solver::BreakableRuntime*>(static_cast<unsigned char*>(SolverRuntime())
                                                                 + data.m_childRuntimeSize);
    float impulseSquared = 0.0f;
    for (int i = 0; i < data.m_childNumSolverResults; ++i)
        impulseSquared += results[i].impulseApplied * results[i].impulseApplied;
    own.isBroken = own.isBroken || impulseSquared > data.m_solverResultLimit * data.m_solverResultLimit;
}

// The link waits in the world's queue while the world is locked.
// NOTE: the console makes an instance for any constraint data, and adds its action to the world when the data
// brings one along; the ball socket is the only kind the game makes, and has none.
// @func 0x009399D0 hkpWorld::createAndAddConstraintInstance
BallSocketConstraint* CreateBallSocketLink(Body* a, const ape::Vec3& pivotInA, Body* b, const ape::Vec3& pivotInB,
                                           float strength)
{
    auto* link = new BallSocketConstraint(a, pivotInA, b, pivotInB);
    link->SetStrength(strength);
    World* world = a && a->GetWorld() ? a->GetWorld() : (b ? b->GetWorld() : nullptr);
    if (world)
        havok::WorldAddConstraint(*world, link);
    return link;
}

namespace {

std::unique_ptr<hk::LinearParametricCurve> SegmentCurve(const ape::Vec3& from, const ape::Vec3& to)
{
    auto curve = std::make_unique<hk::LinearParametricCurve>();
    curve->addPoint(ToHk(from));
    curve->addPoint(ToHk(to));
    return curve;
}

} // namespace

DataConstraint* CreateSegmentLink(Body* a, Body* b, const ape::Vec3& from, const ape::Vec3& to)
{
    // Both pivots at the bodies' origins and no hold on how they turn: the data as it is made.
    auto* link = new DataConstraint(a, b, new hk::constraint::PointToPathData(), SegmentCurve(from, to));
    World* world = a && a->GetWorld() ? a->GetWorld() : (b ? b->GetWorld() : nullptr);
    if (world)
        havok::WorldAddConstraint(*world, link);
    return link;
}

void SetLinkSegment(DataConstraint& link, const ape::Vec3& from, const ape::Vec3& to)
{
    link.SetPath(SegmentCurve(from, to));
}

// @func 0x003556AC ActivateConstrainedBodies
// NOTE: the console walks the body's constraints and, for the partner of
// each, looks for the same constraint among the partner's constraints,
// waking the partner and stopping when found (else it recurses into the
// partner). The constraint is always found, so only the partner of the
// first constraint wakes; the PC function keeps that behaviour.
void ActivateConstrainedBodies(Body* body)
{
    if (!body)
        return;
    body->Activate();
    World* world = body->GetWorld();
    if (!world)
        return;
    for (Constraint* constraint : world->Constraints()) {
        if (!constraint->Involves(body))
            continue;
        Body* partner = constraint->BodyA() == body ? constraint->BodyB() : constraint->BodyA();
        if (partner)
            partner->Activate();
        return;
    }
}

} // namespace physics
} // namespace sly
