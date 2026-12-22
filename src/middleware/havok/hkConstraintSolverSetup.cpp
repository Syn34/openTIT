// hkpConstraintSolverSetup; see hkConstraintSolverSetup.h.
#include "middleware/havok/hkConstraintSolverSetup.h"

#include "middleware/havok/hkSolverInfo.h"
#include "middleware/havok/hkWorldComponents.h"

namespace hk::solver {

namespace {

constexpr int kFirstBodySlot = 1;   // behind the fixed body

int slotOf(int body) { return body == SolverConstraint::kFixedBody ? 0 : body + kFirstBodySlot; }

SolverAccumulator fixedAccumulator()
{
    SolverAccumulator fixed;
    fixed.type = SolverAccumulator::Keyframed;
    static_cast<Matrix3&>(fixed.coreFromWorld) = Matrix3::identity();
    return fixed;
}

SchemaMotion schemaMotionOf(const SolverAccumulator& body)
{
    SchemaMotion motion;
    motion.linearVelocity = body.linearVelocity;
    motion.angularVelocity = body.angularVelocity;
    motion.invInertiaAndMass = body.invMasses;
    motion.rotation = body.coreFromWorld;
    motion.centerOfMass = body.centerOfMassInWorld;
    return motion;
}

Transform transformOf(const Motion* motion)
{
    Transform out;
    static_cast<Matrix3&>(out.rotation) = Matrix3::identity();
    if (!motion)
        return out;
    const auto toHk = [](const Motion::Vec4& v) { return Vector4{v.x, v.y, v.z, 0.0f}; };
    for (int i = 0; i < 3; ++i)
        out.rotation.col[i] = toHk(motion->m_motionState.rotation[i]);
    out.translation = toHk(motion->m_motionState.translation_30);
    return out;
}

// Builds one constraint between the bodies in two slots.
void build(const SolverConstraint& constraint, const SchemaBuildInfo& common, const SolverAccumulator* bodies,
           int slotA, int slotB, const Motion* motionA, const Motion* motionB, SchemaStream& stream)
{
    const SchemaMotion a = schemaMotionOf(bodies[slotA]), b = schemaMotionOf(bodies[slotB]);
    const Transform transformA = transformOf(motionA), transformB = transformOf(motionB);
    SchemaBuildInfo info = common;
    info.bodyA = &a;
    info.bodyB = &b;
    info.transformA = &transformA;
    info.transformB = &transformB;
    info.bodyAOffset = std::uint16_t(slotA);
    info.bodyBOffset = std::uint16_t(slotB);
    info.constraintInstance = constraint.instance;
    if (constraint.beforeBuild)
        constraint.beforeBuild(info);
    constraint.build(info, stream);
}

} // namespace

SchemaBuildInfo makeBuildInfo(const SolverInfo& solverInfo, const StepInfo& stepInfo)
{
    SchemaBuildInfo info;
    info.subStepDeltaTime = solverInfo.deltaTime;
    info.deltaTime = solverInfo.deltaTime * solverInfo.invNumMicroSteps;
    info.errorFactor = solverInfo.invDeltaTime;
    info.frameDeltaTime = stepInfo.deltaTime;
    info.frameInvDeltaTime = stepInfo.invDeltaTime;
    info.maxFrictionFactor = solverInfo.invNumSteps * solverInfo.invNumMicroSteps;
    info.rhsFactor = solverInfo.tauDivDamp * solverInfo.invDeltaTime;
    info.virtMassFactor = solverInfo.damping;
    info.frictionRhsFactor = solverInfo.frictionTauDivDamp * solverInfo.invDeltaTime;
    info.tau = solverInfo.tau;
    info.damping = solverInfo.damping;
    info.maxConstraintErrorSquared = solverInfo.maxConstraintViolationSquared;
    return info;
}

// NOTE: the console lays the accumulators, the records and the temporaries out in one buffer here.
// @func 0x009810D0 hkpConstraintSolverSetup::initializeBuffers (NOTE: name a guess)
std::vector<SolverAccumulator> makeAccumulators(const StepInfo& stepInfo, Motion* const* motions, int count)
{
    std::vector<SolverAccumulator> bodies(std::size_t(count + kFirstBodySlot));
    bodies[0] = fixedAccumulator();
    RigidMotionUtil::applyDampingAndBuildAccumulators(stepInfo, motions, count, bodies.data() + kFirstBodySlot);
    return bodies;
}

void buildConstraint(const SolverConstraint& constraint, const SchemaBuildInfo& buildInfo,
                     const SolverAccumulator* bodies, Motion* const* motions, SchemaStream& stream)
{
    const auto motionOf = [&](int body) { return body == SolverConstraint::kFixedBody ? nullptr : motions[body]; };
    build(constraint, buildInfo, bodies, slotOf(constraint.bodyA), slotOf(constraint.bodyB),
          motionOf(constraint.bodyA), motionOf(constraint.bodyB), stream);
}

// NOTE: the console also takes memory from the solver allocator, sized by the island, and brings the bodies'
// broad-phase boxes up to date afterwards; the port's bodies have none to keep.
// @func 0x00982070 hkpConstraintSolverSetup::solve
int solveAndStep(const SolverInfo& solverInfo, const StepInfo& stepInfo,
                 const std::vector<SolverConstraint>& constraints, Motion* const* motions, int numMotions,
                 std::vector<ImpulseLimitBreach>* breaches)
{
    std::vector<SolverAccumulator> bodies = makeAccumulators(stepInfo, motions, numMotions);
    const SchemaBuildInfo buildInfo = makeBuildInfo(solverInfo, stepInfo);

    SchemaStream stream;
    for (const bool late : {false, true})
        for (const SolverConstraint& constraint : constraints)
            if (constraint.isLate == late)
                buildConstraint(constraint, buildInfo, bodies.data(), motions, stream);

    ElementTemps temps;
    ConstraintSolver solver(solverInfo, stream, bodies.data(), int(bodies.size()), temps);
    solver.solve();
    std::vector<ImpulseLimitBreach> atLimit;
    solver.exportResults(atLimit);
    const int inactiveFrames = RigidMotionUtil::applyAccumulatorsAndStep(
        solverInfo, stepInfo, bodies.data() + kFirstBodySlot, motions, numMotions);
    if (breaches)
        breaches->insert(breaches->end(), atLimit.begin(), atLimit.end());
    return inactiveFrames;
}

// ---- the local solver

// NOTE: the parts of the buffer are the console's: 10 of 65 for the accumulators, 5 for their saved rotations,
// 40 for the records and the rest for the temporaries.
// @func 0x00980BC0 hkpConstraintSolverSetup::initializeSolverState
LocalSolver::LocalSolver(const SolverInfo& solverInfo, const StepInfo& stepInfo, const SchemaBuildInfo& buildInfo,
                         int bufferSize, const std::uint8_t (&priorityClasses)[kNumPriorities],
                         const float (&classRatios)[kNumClasses])
    : m_solverInfo(solverInfo), m_stepInfo(stepInfo), m_buildInfo(buildInfo)
{
    constexpr int kAccumulatorSize = 0x80;
    constexpr int kSchemaEnd = 0x10;
    for (int i = 0; i < kNumPriorities; ++i)
        m_priorityClasses[i] = priorityClasses[i];
    const int size = bufferSize / 16 * 16;
    m_maxBodies = (size * 10 / 65 - kSchemaEnd) / kAccumulatorSize;
    int left = size - size * 15 / 65;
    for (int i = 0; i < kNumClasses; ++i) {
        m_maxSchemaBytes[i] = int(float(size - 0x30) * 40.0f * classRatios[i] / 65.0f);
        left -= m_maxSchemaBytes[i] + kSchemaEnd;
    }
    m_maxTemps = left / int(sizeof(float));
}

// @func 0x00980D7C hkpConstraintSolverSetup::hasMemoryForAccumulators (NOTE: name a guess)
bool LocalSolver::hasRoomForBodies(int count) const
{
    const int used = m_bodies.empty() ? kFirstBodySlot : int(m_bodies.size());
    return used + count <= m_maxBodies;
}

// @func 0x00980DD8 hkpConstraintSolverSetup::hasMemoryForJacobians (NOTE: name a guess)
bool LocalSolver::hasRoomForConstraints(const ConstraintSize* sizes, int count) const
{
    int schemaBytes[kNumClasses], temps = m_numTemps;
    for (int i = 0; i < kNumClasses; ++i)
        schemaBytes[i] = m_schemaBytes[i];
    for (int i = 0; i < count; ++i) {
        schemaBytes[classOf(sizes[i].priority)] += sizes[i].sizeOfSchemas;
        temps += sizes[i].numElementTemps;
    }
    for (int i = 0; i < kNumClasses; ++i)
        if (schemaBytes[i] > m_maxSchemaBytes[i])
            return false;
    return temps <= m_maxTemps;
}

// @func 0x009811F8 hkpConstraintSolverSetup::addAccumulators (NOTE: name a guess)
int LocalSolver::addBodies(Motion* const* motions, int count)
{
    const auto start = [](SolverAccumulator& body) {
        body.context = 1;
        body.coreFromWorldRotation = quaternionFromRotation(body.coreFromWorld);
        body.integrationLinearVelocity = body.integrationAngularVelocity = {};
    };
    if (m_bodies.empty()) {
        m_bodies.push_back(fixedAccumulator());
        start(m_bodies.back());
        m_motions.push_back(nullptr);
    }
    const std::size_t first = m_bodies.size();
    m_bodies.resize(first + std::size_t(count));
    RigidMotionUtil::applyDampingAndBuildAccumulators(m_stepInfo, motions, count, m_bodies.data() + first);
    for (std::size_t i = first; i < m_bodies.size(); ++i)
        start(m_bodies[i]);
    m_motions.insert(m_motions.end(), motions, motions + count);
    return int(first);
}

// NOTE: the console's accumulators give up their rotation once they are started, so it saves the rotations and
// puts them back here while the rows are built.
// @func 0x00981838 hkpConstraintSolverSetup::addConstraints (NOTE: name a guess)
int LocalSolver::addConstraint(const SolverConstraint& constraint, const ConstraintSize& size,
                               float allowedPenetration)
{
    const int slotA = constraint.bodyA == SolverConstraint::kFixedBody ? 0 : constraint.bodyA;
    const int slotB = constraint.bodyB == SolverConstraint::kFixedBody ? 0 : constraint.bodyB;
    const int number = int(m_constraints.size());
    Entry& entry = m_constraints.emplace_back();
    entry.allowedPenetration = allowedPenetration;
    build(constraint, m_buildInfo, m_bodies.data(), slotA, slotB, m_motions[std::size_t(slotA)],
          m_motions[std::size_t(slotB)], entry.stream);
    const int schemaClass = classOf(size.priority);
    m_classes[schemaClass].push_back(number);
    m_schemaBytes[schemaClass] += size.sizeOfSchemas;
    m_numTemps += size.numElementTemps;
    return number;
}

// @func 0x00980AB8 hkpConstraintSolverSetup::oneStepSolve (NOTE: name a guess)
void LocalSolver::solveOnce(Restart restart)
{
    for (int c = 0; c < kNumClasses; ++c) {
        for (std::size_t i = restart == Restart::AllConstraints ? 0 : m_solved[c]; i < m_classes[c].size(); ++i) {
            Entry& entry = m_constraints[std::size_t(m_classes[c][i])];
            // Motors stand still between the steps.
            ConstraintSolver(m_solverInfo, entry.stream, m_bodies.data(), int(m_bodies.size()), entry.temps)
                .walk(0, 0.0f);
        }
        m_solved[c] = m_classes[c].size();
    }
}

int LocalSolver::rowVelocities(int constraint, int maxRows, float* velocities) const
{
    return calcRowVelocities(m_constraints[std::size_t(constraint)].stream, m_bodies.data(), maxRows, velocities);
}

// NOTE: like solveAndStep, leaves out the bodies' broad-phase boxes.
// @func 0x00980ED8 hkpConstraintSolverSetup::moveBodies (NOTE: name a guess)
void LocalSolver::moveBodies(const StepInfo& stepInfo, Motion* const* motions, int firstSlot, int count)
{
    constexpr std::uint8_t kNoDeactivationCheck = 0xFF;
    for (int i = 0; i < count; ++i) {
        Motion& motion = *motions[i];
        SolverAccumulator body = m_bodies[std::size_t(firstSlot + i)];
        body.integrationLinearVelocity = body.linearVelocity;
        body.integrationAngularVelocity = body.angularVelocity;
        const std::uint8_t counter = motion.m_deactivationIntegrateCounter;
        motion.m_deactivationIntegrateCounter = kNoDeactivationCheck;
        Motion* const one[1] = {&motion};
        RigidMotionUtil::applyAccumulatorsAndStep(m_solverInfo, stepInfo, &body, one, 1);
        motion.m_deactivationIntegrateCounter = counter;
    }
}

} // namespace hk::solver
