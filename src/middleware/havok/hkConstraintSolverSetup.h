// hkpConstraintSolverSetup: from bodies and constraints to a solved step. The bodies' velocities are handed
// to the solver (hkSolver.h), every constraint adds its rows, and the solution goes back to the constraints
// and moves the bodies.
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

#include "middleware/havok/hkJacobianSchemaWriter.h"
#include "middleware/havok/hkMotion.h"
#include "middleware/havok/hkRigidMotionUtil.h"
#include "middleware/havok/hkSolver.h"

namespace hk {
struct SolverInfo;
struct StepInfo;
} // namespace hk

namespace hk::solver {

// One constraint as the setup sees it.
struct SolverConstraint {
    static constexpr int kFixedBody = -1;   // the world itself
    int bodyA = kFixedBody;                 // indices into the motions
    int bodyB = kFixedBody;
    // Writes the constraint's records; `info` names its two bodies.
    std::function<void(const SchemaBuildInfo& info, SchemaStream& stream)> build;
    // Called before that for constraints that asked for it (contact callbacks, bridge atoms).
    std::function<void(const SchemaBuildInfo& info)> beforeBuild;
    // Set for constraints of a priority above the normal ones: they are solved after all others, which
    // gives them the last word.
    bool isLate = false;
    const void* instance = nullptr;
};

// The step values every constraint is built with (hkpConstraintQueryIn), for a step's PSI solution.
// NOTE: part of hkpSimulation's integration (0x00945AD0) on the console.
SchemaBuildInfo makeBuildInfo(const SolverInfo& solverInfo, const StepInfo& stepInfo);

// Accumulators for the motions behind the one of the fixed body, which is in slot 0.
std::vector<SolverAccumulator> makeAccumulators(const StepInfo& stepInfo, Motion* const* motions, int count);

// Adds one constraint's rows to `stream`. `bodies` has the fixed body first (see makeAccumulators), the motions
// have not.
void buildConstraint(const SolverConstraint& constraint, const SchemaBuildInfo& buildInfo,
                     const SolverAccumulator* bodies, Motion* const* motions, SchemaStream& stream);

// hkpConstraintSolverSetup::solve: the step of bodies joined by constraints: solves the constraints and moves
// the bodies. Returns for how many deactivation checks the least restful body has been at rest (see
// RigidMotionUtil::applyAccumulatorsAndStep); `breaches` gets the constraints at their impulse limits.
int solveAndStep(const SolverInfo& solverInfo, const StepInfo& stepInfo,
                 const std::vector<SolverConstraint>& constraints, Motion* const* motions, int numMotions,
                 std::vector<ImpulseLimitBreach>* breaches = nullptr);

// hkpConstraintSolverSetup's state for a small set of bodies between two steps, around a time of impact:
// bodies and constraints are added bit by bit, and it is solved one walk at a time until the bodies no longer
// approach each other. Constraints are kept in three classes, solved one after the other; the last has the
// last word.
class LocalSolver {
public:
    static constexpr int kNumClasses = 3;
    static constexpr int kNumPriorities = 6;

    // `priorityClasses` maps a constraint's priority to its class; the ratios divide the room for records
    // among the classes. `bufferSize` is the memory the console would have: it limits how much is taken on.
    LocalSolver(const SolverInfo& solverInfo, const StepInfo& stepInfo, const SchemaBuildInfo& buildInfo,
                int bufferSize, const std::uint8_t (&priorityClasses)[kNumPriorities],
                const float (&classRatios)[kNumClasses]);

    // Whether `count` more bodies, or constraints of these sizes, still fit.
    bool hasRoomForBodies(int count) const;
    struct ConstraintSize {
        int priority = 0;
        int sizeOfSchemas = 0;
        int numElementTemps = 0;
    };
    bool hasRoomForConstraints(const ConstraintSize* sizes, int count) const;

    // The new bodies get the slots from the returned one on; slot 0 is the fixed body.
    int addBodies(Motion* const* motions, int count);
    // A constraint between two bodies, which it names by their slots. Returns its number.
    int addConstraint(const SolverConstraint& constraint, const ConstraintSize& size, float allowedPenetration);

    enum class Restart { AllConstraints, OnlyNew };
    // One walk over the constraints: over all of them, or just those added since the last walk.
    void solveOnce(Restart restart);
    // The velocities the solved bodies have along a constraint's rows (calcRowVelocities).
    int rowVelocities(int constraint, int maxRows, float* velocities) const;
    float allowedPenetration(int constraint) const { return m_constraints[std::size_t(constraint)].allowedPenetration; }

    // Gives the bodies from `firstSlot` on their solved velocities and moves them on over the step. They keep
    // their deactivation counters: this is no whole step.
    void moveBodies(const StepInfo& stepInfo, Motion* const* motions, int firstSlot, int count);

    const SolverAccumulator& body(int slot) const { return m_bodies[std::size_t(slot)]; }

private:
    struct Entry {
        SchemaStream stream;
        ElementTemps temps;
        float allowedPenetration = 0.0f;
    };
    int classOf(int priority) const { return m_priorityClasses[priority]; }

    const SolverInfo& m_solverInfo;
    const StepInfo& m_stepInfo;
    SchemaBuildInfo m_buildInfo;
    std::uint8_t m_priorityClasses[kNumPriorities];
    // The room there is and what is taken, in the console's sizes.
    int m_maxBodies = 0;
    int m_maxSchemaBytes[kNumClasses] = {};
    int m_schemaBytes[kNumClasses] = {};
    int m_maxTemps = 0;
    int m_numTemps = 0;

    std::vector<SolverAccumulator> m_bodies;
    std::vector<const Motion*> m_motions;   // by slot, null for the fixed body
    std::vector<Entry> m_constraints;
    std::vector<int> m_classes[kNumClasses];   // constraint numbers
    std::size_t m_solved[kNumClasses] = {};    // how many of a class the last walk had
};

} // namespace hk::solver
