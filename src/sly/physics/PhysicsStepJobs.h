// openTIT - The jobs of a world's step (hkpMultiThreadedSimulation), spread over the level's physics threads.
//
// Bodies that hold each other through constraints and contacts form a group that has to be solved together;
// different groups have nothing to do with each other. Each small group is one job. A large one goes through its
// stages with several threads at each: accumulators, rows, the solver's walks - which take the constraints in
// batches that share no body with their neighbours (colours) - and the motion at the end. Looking for contacts and
// for impacts is spread out as well.
//
// What comes out does not depend on how many threads there are, or on which one does what.
#pragma once

#include "sly/physics/PhysicsWorld.h"

#include "middleware/havok/hkConstraintSolverSetup.h"
#include "middleware/havok/hkMotion.h"
#include "middleware/havok/hkRigidMotionUtil.h"
#include "middleware/havok/hkSolver.h"
#include "middleware/havok/hkWorldComponents.h"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace sly {
class PhysicsJobQueue;

namespace physics {

class ContactPair;

// The jobs of one stage of the step: they are added, then Run does them all.
class StepJobs {
public:
    // A group of bodies to be solved and moved.
    struct Group {
        std::vector<Body*> bodies;          // the ones that can be pushed
        std::vector<Body*> others;          // keyframed and fixed ones that constraints name
        std::vector<ContactPair*> contacts;
        std::vector<hk::solver::SolverConstraint> constraints;   // bodies: index into `bodies`, then `others`
    };

    StepJobs(const hk::SolverInfo& solverInfo, const hk::StepInfo& stepInfo);
    // For jobs that solve nothing.
    StepJobs();
    ~StepJobs();
    StepJobs(const StepJobs&) = delete;
    StepJobs& operator=(const StepJobs&) = delete;

    // `onMoved(body, motion)` is called for every body of the group, from any thread.
    void AddGroup(Group&& group, const std::function<void(Body& body, const hk::Motion& motion)>& onMoved);
    // `work(first, last)` for parts of [0, count), at most `batch` at a time.
    void AddRange(int count, int batch, const std::function<void(int first, int last)>& work);
    // Does all the work, on this thread and the level's workers, and returns when it is done.
    void Run();

private:
    enum class JobType : std::uint8_t {
        Range,
        WholeGroup,
        // the stages of a large group
        ConstraintCallbacks, BuildAccumulators, BuildRows, ApplyGravity, SolveBatches, IntegrateVelocities,
        ExportResults, IntegrateMotions,
    };
    // Constraints that are solved one after the other by one thread.
    struct Batch {
        std::vector<int> constraints;
        hk::solver::SchemaStream stream;
        hk::solver::ElementTemps temps;
    };
    struct Task {
        Group group;
        std::function<void(Body&, const hk::Motion&)> onMoved;
        std::function<void(int, int)> work;
        // Of a group:
        std::vector<hk::Motion> motions;            // of its bodies, then the others
        std::vector<hk::Motion*> motionPointers;
        std::vector<hk::SolverAccumulator> accumulators;   // the fixed body first
        std::vector<Batch> batches;                 // colour by colour
        std::vector<int> colourEnds;                // where in `batches` each colour ends
        int step = 0, microStep = 0, colour = 0;
        int itemsLeft = 0;                          // of the present stage
    };
    struct Job {
        JobType type = JobType::Range;
        Task* task = nullptr;
        int first = 0, last = 0;
        int batch = 1;
    };

    void AddJob(JobType type, Task& task, int first, int last, int batch);
    bool PopJob(Job& out);
    void FinishJob(const Job& job);
    void StartNextStage(Task& task, JobType finished);
    void ProcessJob(const Job& job);
    void Work();

    void StartGroup(Task& task);
    void SolveWholeGroup(Task& task);
    void FireConstraintCallbacks(Task& task);
    void MakeBatches(Task& task);
    void BuildAccumulators(Task& task, int first, int last);
    void BuildRows(Task& task, int first, int last);
    void ApplyGravity(Task& task, int first, int last);
    void SolveBatches(Task& task, int first, int last);
    void IntegrateVelocities(Task& task, int first, int last);
    void ExportResults(Task& task, int first, int last);
    void IntegrateMotions(Task& task, int first, int last);

    const hk::SolverInfo* m_solverInfo = nullptr;
    hk::StepInfo m_stepInfo{};
    std::vector<std::unique_ptr<Task>> m_tasks;
    int m_weight = 0;   // roughly how much work there is
    std::mutex m_lock;
    std::condition_variable m_wake;
    std::deque<Job> m_jobs;
    int m_tasksLeft = 0;
};

} // namespace physics
} // namespace sly
