// hkpSolver: the iterative constraint solver. It walks the records that the constraints were turned
// into (hkJacobianSchemaWriter.h) several times; at each row the impulse that brings the two bodies to the
// row's target velocity is worked out from their present velocities, held to the row's limits and applied
// at once. Between the walks gravity is added and the velocity that will move the bodies is averaged.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkJacobianSchemaWriter.h"

namespace hk {
struct SolverAccumulator;
struct SolverInfo;
class ConstraintInstanceImpl;
} // namespace hk

namespace hk::solver {

// What the solver remembers of the rows from walk to walk, in the order of the records: the impulse applied
// so far, and for friction and motor rows by how much the last one had to be cut.
using ElementTemps = std::vector<float>;

// A constraint that ran into its largest impulse (hkpImpulseLimitBreachedElem).
struct ImpulseLimitBreach {
    bool isContact = false;                 // +0x02
    const void* constraintInstance = nullptr;   // +0x04
    void* contactPointProperties = nullptr;     // +0x08 contacts only
};

class ConstraintSolver {
public:
    // The rows and temporaries stay the caller's; `bodies` is the array the headers' offsets index.
    ConstraintSolver(const SolverInfo& info, const SchemaStream& stream, SolverAccumulator* bodies, int numBodies,
                     ElementTemps& temps);

    // The whole solution: every sub step of `info`, with its micro steps.
    void solve();

    // --- its parts, for solvers that spread the work out

    // Before the first sub step: the mean velocities start at zero and the first gravity is given.
    static void beginSteps(const SolverInfo& info, SolverAccumulator* bodies, int numBodies);
    // One walk over the records. `step` counts the sub steps from zero; `motorTime` is how many sub steps'
    // worth of a motor's target velocity should have been covered after it.
    void walk(int step, float motorTime);
    // After a sub step: slows slow bodies down, takes the velocities into the means and adds gravity for the
    // next sub step. After the last one the means become the velocities to move the bodies by.
    static void endStep(const SolverInfo& info, int step, SolverAccumulator* bodies, int numBodies);
    // Hands the impulses to the constraints' solver results, with the part of the position errors that is
    // still to be corrected, and lists the constraints that reached their largest impulse.
    void exportResults(std::vector<ImpulseLimitBreach>& breaches);

private:
    const SolverInfo& m_info;
    const SchemaStream& m_stream;
    SolverAccumulator* m_bodies;
    int m_numBodies;
    ElementTemps& m_temps;
};

// The relative velocities at the rows of one constraint, at most `maxRows`: positive ones do not count for
// contacts (they part by themselves). Returns how many were written.
int calcRowVelocities(const SchemaStream& stream, const SolverAccumulator* bodies, int maxRows, float* velocities);

} // namespace hk::solver
