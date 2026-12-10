// openTIT - Constraints of the PC physics world.
//
// On the console the game joins bodies with Havok constraints (hkpConstraint
// instances added to the hkpWorld). The only one the game builds at run time
// is the camera's probe link: a ball-and-socket constraint
// (hkpBallAndSocketConstraintData, 0x0090D190) wrapped in a malleable
// constraint (hkpMalleableConstraintData, 0x0090EBDC) that softens it, added
// with hkpWorld::createAndAddConstraintInstance (0x009399D0). This module is
// the PC replacement, new code rather than a port of Havok's solver: each
// world step, after the bodies have moved, every constraint pulls its two
// pivots together (velocities first, then positions), shared by the bodies'
// inverse masses (fixed and keyframed bodies do not give).
#pragma once

#include "sly/physics/PhysicsWorld.h"

#include "ape/math/ApeMath.h"

namespace sly {
namespace physics {

// Base of the constraints (hkpConstraintInstance). Reference counted like
// the world objects; a world holds a reference while the constraint is in
// it.
class Constraint {
public:
    virtual ~Constraint();

    void AddReference() { ++m_refCount; }
    // Drops a reference; the constraint is deleted with the last one.
    void RemoveReference();

    Body* BodyA() const { return m_bodies[0]; }
    Body* BodyB() const { return m_bodies[1]; }
    bool Involves(const Body* body) const { return m_bodies[0] == body || m_bodies[1] == body; }
    World* GetWorld() const { return m_world; }

    // How hard the constraint holds (hkpMalleableConstraintData::m_strength):
    // 1 = rigid, 0 = no effect.
    float Strength() const { return m_strength; }
    void SetStrength(float strength);

    // One solver pass for a step of `dt` seconds.
    virtual void Solve(float dt) = 0;

protected:
    Constraint(Body* a, Body* b);

private:
    friend class World;
    Body* m_bodies[2];
    World* m_world = nullptr;
    int m_refCount = 1;
    float m_strength = 1.0f;
};

// Keeps a point fixed in body A's frame on a point fixed in body B's frame
// (hkpBallAndSocketConstraintData::setInBodySpace).
class BallSocketConstraint : public Constraint {
public:
    BallSocketConstraint(Body* a, const ape::Vec3& pivotInA, Body* b, const ape::Vec3& pivotInB);

    const ape::Vec3& PivotInA() const { return m_pivots[0]; }
    const ape::Vec3& PivotInB() const { return m_pivots[1]; }
    void SetPivots(const ape::Vec3& pivotInA, const ape::Vec3& pivotInB);

    // World positions of the two pivots.
    ape::Vec3 WorldPivotA() const;
    ape::Vec3 WorldPivotB() const;

    void Solve(float dt) override;

private:
    ape::Vec3 m_pivots[2];
};

// A ball-and-socket link between two bodies with the given strength, added
// to the bodies' world (the world of `a`, else of `b`; none: not added).
// The caller owns the returned reference (release with RemoveReference;
// the world keeps the link until it is removed or one body leaves).
BallSocketConstraint* CreateBallSocketLink(Body* a, const ape::Vec3& pivotInA, Body* b, const ape::Vec3& pivotInB,
                                           float strength = 1.0f);

// Wakes `body` and the body it is linked to (0x003556AC).
void ActivateConstrainedBodies(Body* body);

} // namespace physics
} // namespace sly
