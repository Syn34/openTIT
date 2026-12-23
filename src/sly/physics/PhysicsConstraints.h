// openTIT - Constraints of the PC physics world.
//
// On the console the game joins bodies with Havok constraints (hkpConstraint
// instances added to the hkpWorld). The only one the game builds at run time
// is the camera's probe link: a ball-and-socket constraint
// (hkpBallAndSocketConstraintData, 0x0090D190) wrapped in a malleable
// constraint (hkpMalleableConstraintData, 0x0090EBDC) that softens it, added
// with hkpWorld::createAndAddConstraintInstance (0x009399D0).
//
// The world solves them in one of two ways (World::SetConstraintMethod). As on
// the console every constraint becomes rows for the iterative solver
// (hkSolver.h), which works out the velocities all linked bodies move by. The
// older, direct way moves the bodies first; then every constraint pulls its two
// pivots together (velocities first, then positions), shared by the bodies'
// inverse masses (fixed and keyframed bodies do not give).
#pragma once

#include "sly/physics/PhysicsWorld.h"

#include "ape/math/ApeMath.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace hk {
class LinearParametricCurve;
} // namespace hk
namespace hk::constraint {
class BreakableData;
class ConstraintDataBase;
} // namespace hk::constraint
namespace hk::solver {
class SchemaStream;
struct ConstraintModifier;
struct SchemaBuildInfo;
} // namespace hk::solver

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

    // hkpConstraintInstance::ConstraintPriority. Above Psi a constraint is solved after the others, and in the
    // class of its priority around impacts, which gives it the last word.
    enum class Priority : uint8_t { Psi = 1, Toi = 3, ToiHigher = 4, ToiForced = 5 };
    Priority GetPriority() const { return m_priority; }
    void SetPriority(Priority priority) { m_priority = priority; }

    // One pass of the direct method for a step of `dt` seconds.
    virtual void Solve(float dt) = 0;
    // The constraint's rows for the iterative solver.
    virtual void AddRows(const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream) = 0;

protected:
    Constraint(Body* a, Body* b);

    // What the iterative solver gave the constraint in the last step and what the constraint
    // remembers from step to step (hkpConstraintRuntime).
    void* SolverRuntime() { return m_solverRuntime; }

public:
    // The largest of the console's runtimes, a ragdoll joint's, with that of a breakable constraint around it.
    static constexpr int kSolverRuntimeSize = 0xC0;

private:
    friend class World;
    alignas(16) unsigned char m_solverRuntime[kSolverRuntimeSize] = {};
    Body* m_bodies[2];
    World* m_world = nullptr;
    int m_refCount = 1;
    float m_strength = 1.0f;
    Priority m_priority = Priority::Psi;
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
    void AddRows(const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream) override;

private:
    ape::Vec3 m_pivots[2];
};

// Spring-damper motor of a hinge (hkpSpringDamperConstraintMotor): drives
// the hinge angle towards its target with a torque of
// stiffness * error + damping * error rate, at most maxForce.
struct SpringDamperMotor {
    float stiffness = 0.0f;
    float damping = 0.0f;
    float maxForce = 3.402823e38f;
};

// A hinge with optional angle limits and motor
// (hkpLimitedHingeConstraintData): body B turns about an axis through a
// pivot shared with body A. The angle is 0 where the bodies were when the
// hinge was set up, positive when B turns anticlockwise about the axis
// relative to A.
class LimitedHingeConstraint : public Constraint {
public:
    // Pivot and axis in world space, at the bodies' current transforms
    // (hkpLimitedHingeConstraintData::setInWorldSpace 0x0090CC18).
    LimitedHingeConstraint(Body* a, Body* b, const ape::Vec3& pivotWorld, const ape::Vec3& axisWorld);

    // Angle limits in radians (min <= 0 <= max; hkpLimitedHingeConstraintData
    // m_minAngle / m_maxAngle). The hinge starts unlimited.
    void SetLimits(float minAngle, float maxAngle);
    float MinAngle() const { return m_minAngle; }
    float MaxAngle() const { return m_maxAngle; }

    // hkpLimitedHingeConstraintData::setMotor (0x0090CA30) /
    // setMotorActive (0x0090CBC0); the motor drives towards angle 0.
    void SetMotor(const SpringDamperMotor& motor) { m_motor = motor; m_hasMotor = true; }
    void SetMotorActive(bool active) { m_motorActive = active; }
    bool MotorActive() const { return m_motorActive && m_hasMotor; }

    // Current angle of B about the axis relative to A.
    float Angle() const;
    // The hinge axis in world space (as body A carries it).
    ape::Vec3 WorldAxis() const;

    void Solve(float dt) override;
    void AddRows(const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream) override;

private:
    ape::Vec3 m_pivots[2];  // pivot in A's and B's frames
    ape::Vec3 m_axes[2];    // axis in A's and B's frames
    ape::Vec3 m_refs[2];    // a direction normal to the axis, in each frame
    float m_minAngle = -3.402823e38f;
    float m_maxAngle = 3.402823e38f;
    SpringDamperMotor m_motor;
    bool m_hasMotor = false;
    bool m_motorActive = false;
};

// A joint of the level's physics data: any of Havok's constraint datas between
// two bodies.
class DataConstraint : public Constraint {
public:
    // Takes over the caller's reference on `data`. `path`: the curve of a
    // point-to-path constraint.
    DataConstraint(Body* a, Body* b, const hk::constraint::ConstraintDataBase* data,
                   std::unique_ptr<hk::LinearParametricCurve> path = nullptr);
    ~DataConstraint() override;

    const hk::constraint::ConstraintDataBase& Data() const { return *m_data; }

    // Changes to how it is solved, from the outside in (hkpModifierConstraintAtom): masses, centres of mass, the
    // stiffness, or not at all.
    void SetModifiers(std::vector<hk::solver::ConstraintModifier> modifiers);
    // Another curve for a point-to-path constraint (hkpPointToPathConstraintData::setPath 0x0090E9FC).
    void SetPath(std::unique_ptr<hk::LinearParametricCurve> path);

    // NOTE: the direct method only holds the pivots together, for the kinds that have a common one.
    void Solve(float dt) override;
    void AddRows(const hk::solver::SchemaBuildInfo& info, hk::solver::SchemaStream& stream) override;

private:
    void BreakIfOverloaded(const hk::constraint::BreakableData& data);

    const hk::constraint::ConstraintDataBase* m_data;
    std::unique_ptr<hk::LinearParametricCurve> m_path;
    std::vector<hk::solver::ConstraintModifier> m_modifiers;   // each one leads to the next
};

// Moment of inertia of `body` about a world axis through its centre of mass
// (from Body::LocalInertia).
float MomentOfInertiaAbout(const Body* body, const ape::Vec3& worldAxis);

// A ball-and-socket link between two bodies with the given strength, added
// to the bodies' world (the world of `a`, else of `b`; none: not added).
// The caller owns the returned reference (release with RemoveReference;
// the world keeps the link until it is removed or one body leaves).
BallSocketConstraint* CreateBallSocketLink(Body* a, const ape::Vec3& pivotInA, Body* b, const ape::Vec3& pivotInB,
                                           float strength = 1.0f);

// A link that lets the centre of `a` slide along the segment `from`..`to` of
// `b`'s frame and nowhere else; the bodies turn freely. Added to the bodies'
// world and owned by the caller, as above.
DataConstraint* CreateSegmentLink(Body* a, Body* b, const ape::Vec3& from, const ape::Vec3& to);
// Gives such a link another segment.
void SetLinkSegment(DataConstraint& link, const ape::Vec3& from, const ape::Vec3& to);

// Wakes `body` and the body it is linked to (0x003556AC).
void ActivateConstrainedBodies(Body* body);

} // namespace physics
} // namespace sly
