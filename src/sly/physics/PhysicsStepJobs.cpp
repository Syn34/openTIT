// openTIT - The jobs of a world's step; see PhysicsStepJobs.h.
#include "sly/physics/PhysicsStepJobs.h"

#include "sly/game/PhysicsJobQueue.h"
#include "sly/physics/PhysicsContacts.h"

#include "middleware/havok/hkBodyMotion.h"
#include "middleware/havok/hkSolverInfo.h"

#include <algorithm>
#include <cstdint>

namespace sly {
namespace physics {

namespace {

constexpr int kLargeGroup = 128;          // constraints; smaller groups are one job
constexpr int kConstraintsPerBatch = 8;
constexpr int kBodiesPerJob = 32;
constexpr int kWorthThreads = 64;         // bodies, pairs and constraints together

} // namespace

// NOTE: the console's simulation is made with its critical sections, which guard the lists its jobs add to, and
// switches the broad phase to its locked version; here the jobs of one stage touch nothing in common.
// @func 0x00959B48 hkpMultiThreadedSimulation::create
StepJobs::StepJobs(const hk::SolverInfo& solverInfo, const hk::StepInfo& stepInfo)
    : m_solverInfo(&solverInfo), m_stepInfo(stepInfo)
{
}
StepJobs::StepJobs() = default;
StepJobs::~StepJobs() = default;

void StepJobs::AddGroup(Group&& group, const std::function<void(Body&, const hk::Motion&)>& onMoved)
{
    Task& task = *m_tasks.emplace_back(std::make_unique<Task>());
    task.group = std::move(group);
    task.onMoved = onMoved;
    m_weight += int(task.group.bodies.size() + task.group.constraints.size());
    StartGroup(task);
}

void StepJobs::AddRange(int count, int batch, const std::function<void(int first, int last)>& work)
{
    if (count <= 0)
        return;
    Task& task = *m_tasks.emplace_back(std::make_unique<Task>());
    task.work = work;
    task.itemsLeft = count;
    m_weight += count;
    AddJob(JobType::Range, task, 0, count, batch);
}

// A step with little to do stays on this thread.
// NOTE: the console's version begins with the actions (World::Integrate) and, once the workers are through, joins
// islands whose bodies met and handles the pairs that did not belong to one island (World::UpdateSleeping).
// @func 0x00956358 hkpMultiThreadedSimulation::stepBeginSt
// @func 0x00957FD0 hkpMultiThreadedSimulation::finishMtStep
void StepJobs::Run()
{
    m_tasksLeft = int(m_tasks.size());
    PhysicsJobQueue* const workers = GetPhysicsJobQueue();
    const bool useWorkers = workers && m_weight >= kWorthThreads;
    if (useWorkers)
        for (int i = 0; i < workers->WorkerCount(); ++i)
            workers->Push([this] { Work(); });
    Work();
    if (useWorkers)
        workers->WaitIdle();
    m_tasks.clear();
    m_weight = 0;
}

void StepJobs::Work()
{
    Job job;
    while (PopJob(job)) {
        ProcessJob(job);
        FinishJob(job);
    }
}

// --- the queue

// @func 0x00955438 hkpMultiThreadedSimulation job list growth (NOTE: name from its use)
void StepJobs::AddJob(JobType type, Task& task, int first, int last, int batch)
{
    m_jobs.push_back({ type, &task, first, last, batch });
}

// The next job, or as much of it as one thread takes at a time; the rest stays for others. Waits while all jobs
// are taken but more may come. False when everything is done.
// @func 0x00954078 hkpMultiThreadedSimulation dynamics job queue: pop (NOTE: name from its role)
bool StepJobs::PopJob(Job& out)
{
    std::unique_lock<std::mutex> guard(m_lock);
    m_wake.wait(guard, [this] { return !m_jobs.empty() || m_tasksLeft == 0; });
    if (m_jobs.empty())
        return false;
    Job& front = m_jobs.front();
    out = front;
    if (front.last - front.first > front.batch) {
        out.last = front.first + front.batch;
        front.first = out.last;
    } else {
        m_jobs.pop_front();
    }
    return true;
}

// The thread that finishes the last part of a stage starts the next one.
// @func 0x00954250 hkpMultiThreadedSimulation dynamics job queue: finish (NOTE: name from its role)
// @func 0x00954CF0 hkpMultiThreadedSimulation collision job queue: finish (NOTE: name from its role)
// @func 0x00953FC8 hkpMultiThreadedSimulation island split job queue: finish (NOTE: name from its role)
void StepJobs::FinishJob(const Job& job)
{
    {
        const std::lock_guard<std::mutex> guard(m_lock);
        job.task->itemsLeft -= job.last - job.first;
        if (job.task->itemsLeft > 0)
            return;
        StartNextStage(*job.task, job.type);
    }
    m_wake.notify_all();
}

void StepJobs::StartNextStage(Task& task, JobType finished)
{
    const int numBodies = int(task.group.bodies.size() + task.group.others.size()) + 1;   // with the fixed one
    const auto start = [&](JobType type, int first, int last, int batch) {
        task.itemsLeft = last - first;
        AddJob(type, task, first, last, batch);
    };
    const auto startColour = [&] {
        const int first = task.colour == 0 ? 0 : task.colourEnds[std::size_t(task.colour - 1)];
        start(JobType::SolveBatches, first, task.colourEnds[std::size_t(task.colour)], 1);
    };
    switch (finished) {
    case JobType::Range:
    case JobType::WholeGroup:
    case JobType::IntegrateMotions: --m_tasksLeft; return;
    case JobType::ConstraintCallbacks: start(JobType::BuildAccumulators, 1, numBodies, kBodiesPerJob); return;
    case JobType::BuildAccumulators: start(JobType::BuildRows, 0, int(task.batches.size()), 1); return;
    case JobType::BuildRows: start(JobType::ApplyGravity, 0, numBodies, kBodiesPerJob); return;
    case JobType::ApplyGravity: startColour(); return;
    case JobType::SolveBatches:
        if (++task.colour < int(task.colourEnds.size())) {
            startColour();
            return;
        }
        task.colour = 0;
        if (++task.microStep < m_solverInfo->numMicroSteps) {
            startColour();
            return;
        }
        task.microStep = 0;
        start(JobType::IntegrateVelocities, 0, numBodies, kBodiesPerJob);
        return;
    case JobType::IntegrateVelocities:
        if (++task.step < m_solverInfo->numSteps) {
            startColour();
            return;
        }
        start(JobType::ExportResults, 0, int(task.batches.size()), 1);
        return;
    case JobType::ExportResults: start(JobType::IntegrateMotions, 1, numBodies, kBodiesPerJob); return;
    }
}

// @func 0x009556D4 hkpMultiThreadedSimulation::processNextJob
void StepJobs::ProcessJob(const Job& job)
{
    Task& task = *job.task;
    switch (job.type) {
    case JobType::Range: task.work(job.first, job.last); return;
    case JobType::WholeGroup: SolveWholeGroup(task); return;
    case JobType::ConstraintCallbacks: FireConstraintCallbacks(task); return;
    case JobType::BuildAccumulators: BuildAccumulators(task, job.first, job.last); return;
    case JobType::BuildRows: BuildRows(task, job.first, job.last); return;
    case JobType::ApplyGravity: ApplyGravity(task, job.first, job.last); return;
    case JobType::SolveBatches: SolveBatches(task, job.first, job.last); return;
    case JobType::IntegrateVelocities: IntegrateVelocities(task, job.first, job.last); return;
    case JobType::ExportResults: ExportResults(task, job.first, job.last); return;
    case JobType::IntegrateMotions: IntegrateMotions(task, job.first, job.last); return;
    }
}

// --- groups

// Decides how a group is solved.
// NOTE: the console's job also runs the island's actions, splits it when that is due and works out the boxes of
// its bodies; the port's world does those for all islands at once.
// @func 0x0095E7D0 hkpMultiThreadedSimulation integrate island job (NOTE: name from its role)
void StepJobs::StartGroup(Task& task)
{
    task.itemsLeft = 1;
    if (int(task.group.constraints.size()) < kLargeGroup) {
        AddJob(JobType::WholeGroup, task, 0, 1, 1);
        return;
    }
    MakeBatches(task);
    AddJob(JobType::ConstraintCallbacks, task, 0, 1, 1);
}

// Every constraint gets the first colour none of its bodies has yet; bodies that cannot be pushed do not count.
// Constraints of a colour can be solved in any order.
void StepJobs::MakeBatches(Task& task)
{
    constexpr int kMaxColours = 64;
    std::vector<std::uint64_t> taken(task.group.bodies.size(), 0);
    std::vector<std::vector<int>> colours;
    std::vector<int> leftOver;   // too many constraints on one body
    for (int i = 0; i < int(task.group.constraints.size()); ++i) {
        const hk::solver::SolverConstraint& constraint = task.group.constraints[std::size_t(i)];
        std::uint64_t used = 0;
        for (const int body : { constraint.bodyA, constraint.bodyB })
            if (body >= 0 && body < int(taken.size()))
                used |= taken[std::size_t(body)];
        int colour = 0;
        while (colour < kMaxColours && (used >> colour) & 1)
            ++colour;
        if (colour == kMaxColours) {
            leftOver.push_back(i);
            continue;
        }
        for (const int body : { constraint.bodyA, constraint.bodyB })
            if (body >= 0 && body < int(taken.size()))
                taken[std::size_t(body)] |= std::uint64_t(1) << colour;
        if (colour >= int(colours.size()))
            colours.resize(std::size_t(colour + 1));
        colours[std::size_t(colour)].push_back(i);
    }
    for (const std::vector<int>& colour : colours) {
        for (std::size_t first = 0; first < colour.size(); first += kConstraintsPerBatch) {
            const std::size_t last = std::min(first + kConstraintsPerBatch, colour.size());
            task.batches.emplace_back().constraints.assign(colour.begin() + std::ptrdiff_t(first),
                                                           colour.begin() + std::ptrdiff_t(last));
        }
        task.colourEnds.push_back(int(task.batches.size()));
    }
    if (!leftOver.empty()) {
        task.batches.emplace_back().constraints = std::move(leftOver);
        task.colourEnds.push_back(int(task.batches.size()));
    }
}

// @func 0x0095E4E8 hkpMultiThreadedSimulation constraint callback job (NOTE: name from its timer, "StConstraintCallbacks")
void StepJobs::FireConstraintCallbacks(Task& task)
{
    for (ContactPair* contact : task.group.contacts)
        contact->RespondToNewPoints(*m_solverInfo, m_stepInfo);
    const std::size_t count = task.group.bodies.size() + task.group.others.size();
    task.motions.resize(count);
    task.motionPointers.resize(count);
    for (std::size_t i = 0; i < count; ++i)
        task.motionPointers[i] = &task.motions[i];
    task.accumulators = hk::solver::makeAccumulators(m_stepInfo, nullptr, 0);   // the fixed body
    task.accumulators.resize(count + 1);
}

// @func 0x009613A8 hkpMultiThreadedSimulation solve constraints job (NOTE: name from its timer, "StSolve")
void StepJobs::SolveWholeGroup(Task& task)
{
    FireConstraintCallbacks(task);
    const Group& group = task.group;
    for (std::size_t i = 0; i < task.motions.size(); ++i)
        task.motions[i] = hk::motionOf(i < group.bodies.size() ? *group.bodies[i] : *group.others[i - group.bodies.size()]);
    hk::solver::solveAndStep(*m_solverInfo, m_stepInfo, group.constraints, task.motionPointers.data(),
                             int(task.motionPointers.size()));
    for (std::size_t i = 0; i < group.bodies.size(); ++i)
        task.onMoved(*group.bodies[i], task.motions[i]);
}

// Bodies are counted with the fixed one from here on: number 0.
// @func 0x0095E0A0 hkpMultiThreadedSimulation build accumulators job (NOTE: name from its timer, "StBuildAccumulators")
void StepJobs::BuildAccumulators(Task& task, int first, int last)
{
    const Group& group = task.group;
    for (int i = first - 1; i < last - 1; ++i) {
        const std::size_t at = std::size_t(i);
        task.motions[at] =
            hk::motionOf(at < group.bodies.size() ? *group.bodies[at] : *group.others[at - group.bodies.size()]);
    }
    hk::RigidMotionUtil::applyDampingAndBuildAccumulators(m_stepInfo, task.motionPointers.data() + first - 1,
                                                          last - first, task.accumulators.data() + first);
}

// @func 0x0095E1B0 hkpMultiThreadedSimulation build Jacobians job (NOTE: name from its timer, "StBuildJacobians")
void StepJobs::BuildRows(Task& task, int first, int last)
{
    const hk::solver::SchemaBuildInfo buildInfo = hk::solver::makeBuildInfo(*m_solverInfo, m_stepInfo);
    for (int i = first; i < last; ++i) {
        Batch& batch = task.batches[std::size_t(i)];
        for (const int constraint : batch.constraints)
            hk::solver::buildConstraint(task.group.constraints[std::size_t(constraint)], buildInfo,
                                        task.accumulators.data(), task.motionPointers.data(), batch.stream);
    }
}

// @func 0x00961808 hkpMultiThreadedSimulation apply gravity job (NOTE: name from its timer, "StAppGrav")
void StepJobs::ApplyGravity(Task& task, int first, int last)
{
    hk::solver::ConstraintSolver::beginSteps(*m_solverInfo, task.accumulators.data() + first, last - first);
}

// @func 0x009618F0 hkpMultiThreadedSimulation solve constraint batch job (NOTE: name from its timer, "StSolve")
void StepJobs::SolveBatches(Task& task, int first, int last)
{
    for (int i = first; i < last; ++i) {
        Batch& batch = task.batches[std::size_t(i)];
        hk::solver::ConstraintSolver(*m_solverInfo, batch.stream, task.accumulators.data(),
                                     int(task.accumulators.size()), batch.temps)
            .walk(task.step, float(task.step + 1));
    }
}

// @func 0x009616FC hkpMultiThreadedSimulation integrate velocities job (NOTE: name from its timer, "StIntVel")
void StepJobs::IntegrateVelocities(Task& task, int first, int last)
{
    hk::solver::ConstraintSolver::endStep(*m_solverInfo, task.step, task.accumulators.data() + first, last - first);
}

// @func 0x00961600 hkpMultiThreadedSimulation solver export job (NOTE: name from its timer, "StSolverExport")
void StepJobs::ExportResults(Task& task, int first, int last)
{
    std::vector<hk::solver::ImpulseLimitBreach> breaches;   // nobody listens for them
    for (int i = first; i < last; ++i) {
        Batch& batch = task.batches[std::size_t(i)];
        hk::solver::ConstraintSolver(*m_solverInfo, batch.stream, task.accumulators.data(),
                                     int(task.accumulators.size()), batch.temps)
            .exportResults(breaches);
    }
}

// @func 0x00960F18 hkpMultiThreadedSimulation integrate motions job (NOTE: name from its timer, "StIntegrateMotions")
void StepJobs::IntegrateMotions(Task& task, int first, int last)
{
    hk::RigidMotionUtil::applyAccumulatorsAndStep(*m_solverInfo, m_stepInfo, task.accumulators.data() + first,
                                                  task.motionPointers.data() + first - 1, last - first);
    for (int i = first - 1; i < last - 1 && i < int(task.group.bodies.size()); ++i)
        task.onMoved(*task.group.bodies[std::size_t(i)], task.motions[std::size_t(i)]);
}

} // namespace physics
} // namespace sly
