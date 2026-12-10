// openTIT - Constraints of the PC physics world (see PhysicsConstraints.h).
#include "sly/physics/PhysicsConstraints.h"

#include <algorithm>
#include <cmath>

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

BallSocketConstraint* CreateBallSocketLink(Body* a, const ape::Vec3& pivotInA, Body* b, const ape::Vec3& pivotInB,
                                           float strength)
{
    auto* link = new BallSocketConstraint(a, pivotInA, b, pivotInB);
    link->SetStrength(strength);
    World* world = a && a->GetWorld() ? a->GetWorld() : (b ? b->GetWorld() : nullptr);
    if (world)
        world->AddConstraint(link);
    return link;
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
