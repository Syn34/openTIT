// hkpJacobianSchemaBuilder::buildJacobian: turns a constraint - its atoms, or the contact
// points between two bodies - into the solver records of hkJacobianSchemaWriter.h.
//
// Every atom that the solver answers with impulses owns a few solver results at the start of
// the constraint's runtime, in atom order; motors, limits and gears keep what they need to
// remember between steps further back in the runtime.
#pragma once
#include <cstdint>

#include "middleware/havok/hkConstraintAtoms.h"
#include "middleware/havok/hkConstraintDataLayouts.h"
#include "middleware/havok/hkJacobianSchemaWriter.h"

namespace hk {
struct SimpleContactConstraintAtom;
struct SimpleContactConstraintDataInfo;
class LinearParametricCurve;
class ConstraintInstanceImpl;
}

namespace hk::solver {

// hkpSolverResults
struct SolverResult {
    float impulseApplied = 0.0f;
    float internalSolverData = 0.0f;   // what the solver wants back in the next step
};

// Builds one constraint's records. The atoms are given in the order the constraint holds
// them: the ones that set the pivot frames first.
class ConstraintJacobianBuilder {
public:
    // Opens the constraint in `stream`; its solver results start at `runtime`.
    ConstraintJacobianBuilder(const SchemaBuildInfo& info, void* runtime, SchemaStream& stream);

    void add(const constraint::SetLocalTransformsAtom& atom);
    void add(const constraint::SetLocalTranslationsAtom& atom);
    void add(const constraint::SetLocalRotationsAtom& atom);
    void add(const constraint::SetupStabilizationAtom& atom);
    void add(const constraint::BallSocketAtom& atom);
    void add(const constraint::StiffSpringAtom& atom);
    void add(const constraint::LinAtom& atom);
    void add(const constraint::LinSoftAtom& atom);
    void add(const constraint::LinLimitAtom& atom);
    void add(const constraint::LinFrictionAtom& atom);
    void add(const constraint::LinMotorAtom& atom);
    void add(const constraint::Ang2dAtom& atom);
    void add(const constraint::AngAtom& atom);
    void add(const constraint::AngLimitAtom& atom);
    void add(const constraint::TwistLimitAtom& atom);
    void add(const constraint::ConeLimitAtom& atom);
    void add(const constraint::AngFrictionAtom& atom);
    void add(const constraint::AngMotorAtom& atom);
    void add(const constraint::RagdollMotorAtom& atom);
    void add(const constraint::PulleyAtom& atom);
    void add(const constraint::RackAndPinionAtom& atom);
    void add(const constraint::CogWheelAtom& atom);

private:
    // The pivot frames in world space: the axes and the pivot itself.
    struct Frame {
        Vector4 axis[3];
        Vector4 pivot;
    };

    // The free axis stays aligned between the bodies: two rows square to it.
    void addAxisAlignment(int freeAxis);
    void addOldBallSocket(const constraint::BallSocketAtom& atom);
    void addStabilizedBallSocket(const constraint::BallSocketAtom& atom);
    void noteViolation();
    // B's angle about the common axis `axis` of both frames, against A's.
    float hingeAngle(int axis) const;
    void addMotorRow(const ConstraintMotor& motor, const Vector4& axis, float target, float current,
                     float& previousTarget, const SolverResult& result);
    void skip(int numResults);

    SolverResult* results() const { return reinterpret_cast<SolverResult*>(m_runtime); }
    template <class T>
    T& runtimeAt(int offset) const { return *reinterpret_cast<T*>(m_runtime + offset); }
    void consumeResults(int count) { m_runtime += count * int(sizeof(SolverResult)); }

    const SchemaBuildInfo& m_info;
    std::uint8_t* m_runtime;     // the current atom's solver results
    SchemaStream& m_stream;
    Frame m_a, m_b;
    // Set by the stabilization atom: the pivots from the centres of mass, in the bodies'
    // inertia frames, and a limit from the inverse inertia over their lengths.
    Vector4 m_armA, m_armB;
    float m_stabilizationLimit;
};

// The contact points of `atom`: one row each (two points at a time where the properties ask
// for it), then one set of friction rows for the whole manifold at its centre. The points'
// properties hold their solver results. `writeHeader`: open the constraint as well.
void buildContactJacobian(SimpleContactConstraintAtom& atom, const SchemaBuildInfo& info, SchemaStream& stream,
                          bool writeHeader = true);
// Forgets the friction the solver still has to correct for.
void resetContactFriction(SimpleContactConstraintDataInfo& info);

// What a constraint is built from: a contact atom or one of the constraint datas.
struct ConstraintSource {
    SimpleContactConstraintAtom* contact = nullptr;
    const constraint::ConstraintDataBase* data = nullptr;
};

// A modifier with its parameters: vectors at +0x20 and +0x30 of the atom.
//   soft contact:  first.x tau, first.y the greatest acceleration that pushes bodies apart
//   mass changer:  factors on A's and B's inverse inertia (xyz) and mass (w)
//   moving surface: first the surface velocity in world space
//   centre of mass changer: displacements in A's and B's body space
struct ConstraintModifier : atoms::ModifierAtomView {
    Vector4 first;
    Vector4 second;
};

// The whole constraint. `modifiers` is the first of its modifier atoms (each one's child is
// the next, the last one's is not read) or null. Datas that keep their own runtime behind a
// bridge atom (paths, chains) have builders of their own and are not handled here.
void buildConstraintJacobian(const ConstraintSource& source, const ConstraintModifier* modifiers,
                             const SchemaBuildInfo& info, void* runtime, SchemaStream& stream);

// The runtime of a point-to-path constraint.
struct PointToPathRuntime {
    SolverResult results[7];
    float parameter = 0.0f;   // +0x38 where on the path the pivot was last
};
void buildPointToPathJacobian(const constraint::PointToPathData& data, const LinearParametricCurve& path,
                              const SchemaBuildInfo& info, PointToPathRuntime& runtime, SchemaStream& stream);

// Runs a generic constraint's commands. The angular limits and motors keep the last angle in
// the scheme's data.
void buildGenericJacobian(constraint::GenericConstraintData& data, const SchemaBuildInfo& info, void* runtime,
                          SchemaStream& stream);

// The breakable constraint's own part of the runtime, after its child's.
struct BreakableRuntime {
    bool isBroken = false;
    // The bodies' velocities before the solver, for going back when the constraint breaks.
    float linearVelocityA[3] = {};    // +0x04
    float linearVelocityB[3] = {};    // +0x10
    float angularVelocityA[3] = {};   // +0x1C
    float angularVelocityB[3] = {};   // +0x28
};
static_assert(sizeof(BreakableRuntime) == 0x34, "the breakable runtime is 0x34 bytes");
// Builds the wrapped constraint, or nothing but the header once it is broken. True when the
// broken constraint is to be removed from the world now.
bool buildBreakableJacobian(const constraint::BreakableData& data, const SchemaBuildInfo& info, void* childRuntime,
                            BreakableRuntime& runtime, SchemaStream& stream);

// The wrapped constraint with its softness scaled by the data's strength.
void buildMalleableJacobian(const constraint::MalleableData& data, const SchemaBuildInfo& info, void* runtime,
                            SchemaStream& stream);

// After the solver (hkpBreakableConstraintData's exit-solver callback): compares the impulse
// the wrapped constraint needed, over all its results, with the data's limit. The first time
// it is exceeded the constraint counts as broken, asks for this callback no more and the
// constraint's and the world's listeners hear about it. With m_revertBackVelocityOnBreak the
// bodies lose the share of the velocity change that lies beyond the limit. The results are
// cleared for the next step.
void checkBreakableResults(const constraint::BreakableData& data, ConstraintInstanceImpl& instance,
                           SchemaMotion& bodyA, SchemaMotion& bodyB, void* childRuntime, BreakableRuntime& runtime);

} // namespace hk::solver
