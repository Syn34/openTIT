// The job-queue vehicle managers; see hkVehicleJobs.h.
//
// NOTE: the console queues the wheel casts as shape ray cast and pair linear cast jobs, which
// an SPU can take; here they are jobs of a type of their own that query the port's world. The
// buffers the jobs work on are owned by the managers' step functions.
#include "middleware/havok/hkVehicleJobs.h"

#include <algorithm>
#include <cstring>

#include "middleware/havok/hkSemaphoreBusyWait.h"
#include "middleware/havok/hkWorldQueries.h"
#include "sly/physics/PhysicsWorld.h"

namespace hk::vehicle {

namespace {

constexpr int kVehicleJobType = 16;
constexpr int kWheelCastJobType = JobQueue::kMaxJobTypes - 1;   // unused on the console

// A job's data packed into a queue entry and back.
template <class Job>
JobQueueEntry makeEntry(int jobType, const Job& job)
{
    static_assert(sizeof(Job) <= sizeof(JobQueueEntry::data) && std::is_trivially_copyable_v<Job>);
    JobQueueEntry entry{};
    entry.jobType = std::uint8_t(jobType);
    std::memcpy(entry.data, &job, sizeof job);
    return entry;
}
template <class Job>
Job jobOf(const JobQueueEntry& entry)
{
    Job job;
    std::memcpy(&job, entry.data, sizeof job);
    return job;
}

// Splits `numItems` into at most `maxJobs` runs of nearly equal length (the first ones take
// the remainder) and calls addJob(first, count) for each; returns the number of runs.
template <class AddJob>
int splitIntoJobs(int numItems, int maxJobs, AddJob addJob)
{
    const int numJobs = std::min(numItems, maxJobs);
    int first = 0;
    for (int i = 0; i < numJobs; ++i) {
        const int count = numItems / numJobs + (i < numItems % numJobs ? 1 : 0);
        addJob(first, count);
        first += count;
    }
    return numJobs;
}

// Runs everything in `jobQueue`, with the pool's help when there is one.
void runJobs(CpuJobThreadPool* threadPool, JobQueue& jobQueue)
{
    if (threadPool)
        threadPool->processAllJobs(&jobQueue);
    jobQueue.processAllJobs();
    if (threadPool)
        threadPool->waitForCompletion();
}

// --- whole vehicles -------------------------------------------------------------------------

struct VehicleJob {
    const StepInfo* stepInfo;
    VehicleInstance* const* vehicles;
    VehicleJobResults* results;   // one per vehicle
    int numVehicles;
};

JobQueue::JobStatus processVehicleJob(JobQueue&, JobQueueEntry& entry)
{
    const auto job = jobOf<VehicleJob>(entry);
    std::vector<CollisionDetectionWheelOutput> cdInfo;
    for (int i = 0; i < job.numVehicles; ++i) {
        VehicleInstance& vehicle = *job.vehicles[i];
        cdInfo.assign(std::size_t(vehicle.m_numWheels), {});
        vehicle.m_wheelCollide->collideWheels(job.stepInfo->deltaTime, vehicle, cdInfo.data());
        vehicle.stepVehicleUsingWheelCollideOutput(*job.stepInfo, cdInfo.data(), job.results[i]);
    }
    return JobQueue::JobStatus::GotNextJob;
}

// --- wheel casts ----------------------------------------------------------------------------

struct WheelCastJob {
    WheelCastBatch* batch;
    const sly::physics::World* world;
    int first;
    int count;
    SemaphoreBusyWait* done;
};

JobQueue::JobStatus processWheelCastJob(JobQueue&, JobQueueEntry& entry)
{
    const auto job = jobOf<WheelCastJob>(entry);
    job.batch->run(*job.world, job.first, job.count);
    return JobQueue::JobStatus::GotNextJob;
}

int finishWheelCastJob(JobQueue&, void*, const JobQueueEntry& entry, void*)
{
    jobOf<WheelCastJob>(entry).done->release(1);
    return 1;
}

void registerHandler(JobQueue& queue, int jobType, const JobQueue::ProcessJobFunc& process,
                     JobQueue::FinishJobFunc finish)
{
    JobQueue::JobHandlerFuncs funcs;
    funcs.numProcessFuncs = 1;
    funcs.processFuncs = const_cast<JobQueue::ProcessJobFunc*>(&process);
    funcs.finishJobFunc = finish;
    queue.registerJobHandler(jobType, funcs);
}

int addWheelCastJobs(sly::physics::World& world, int numJobs, JobQueue& queue, SemaphoreBusyWait& semaphore,
                     WheelCastBatch& batch)
{
    static const JobQueue::ProcessJobFunc kProcess = processWheelCastJob;
    registerHandler(queue, kWheelCastJobType, kProcess, finishWheelCastJob);
    return splitIntoJobs(batch.numCasts(), numJobs, [&](int first, int count) {
        queue.addJob(makeEntry(kWheelCastJobType, WheelCastJob{&batch, &world, first, count, &semaphore}),
                     JobQueue::JobPriority::Low);
    });
}

class RayCastBatch : public WheelCastBatch {
public:
    int numCasts() const override { return int(commands.size()); }
    void run(const sly::physics::World& world, int first, int count) override
    {
        for (int i = first; i < first + count; ++i)
            RayCastWheelCollide::runRayCastCommand(world, commands[std::size_t(i)]);
    }

    std::vector<RayCastWheelCollide::RayCastCommand> commands;
    std::vector<WorldRayCastOutput> outputs;   // one per command
    // Per vehicle: whether its wheels have commands (one each).
    std::vector<bool> hasCommands;
};

class LinearCastBatch : public WheelCastBatch {
public:
    struct Cast {
        const VehicleInstance* vehicle;
        const LinearCastWheelCollide* collide;
        int wheel;
        LinearCastWheelCollide::WheelCastResult result;
    };
    int numCasts() const override { return int(casts.size()); }
    void run(const sly::physics::World&, int first, int count) override
    {
        for (int i = first; i < first + count; ++i) {
            Cast& cast = casts[std::size_t(i)];
            cast.collide->castSingleWheel(*cast.vehicle, cast.wheel, cast.result);
        }
    }

    std::vector<Cast> casts;   // every wheel of every vehicle, in order
};

// Finishes one vehicle's step.
void stepFromWheelOutputs(const StepInfo& stepInfo, VehicleInstance& vehicle,
                          const std::vector<CollisionDetectionWheelOutput>& cdInfo)
{
    VehicleJobResults results;
    vehicle.stepVehicleUsingWheelCollideOutput(stepInfo, cdInfo.data(), results);
    vehicle.applyForcesFromStep(results);
}

} // namespace

// The console's vehicle job (type 16); its setRunsOnSpuOrPpu always answers "PPU", as the
// components are user classes. The port's pool runs any job on the CPU.
// @func 0x009FCF10 hkpVehicleJob::setRunsOnSpuOrPpu
// @func 0x009FC880 hkpMultithreadedVehicleManager::stepVehiclesSynchronously
void VehicleJobManager::stepVehiclesSynchronously(sly::physics::World& /*world*/, const StepInfo& stepInfo,
                                                  CpuJobThreadPool* threadPool, JobQueue& jobQueue, int numJobs)
{
    std::vector<VehicleInstance*> active;
    getActiveVehicles(active);
    if (active.empty())
        return;
    // Jobs only pay off for a number of vehicles; sweeping wheels costs twice as much as rays.
    const bool sweepsWheels = dynamic_cast<const LinearCastWheelCollide*>(active[0]->m_wheelCollide) != nullptr;
    if (int(active.size()) < (sweepsWheels ? 6 : 12)) {
        stepVehicleArray(active, stepInfo);
        return;
    }

    updateBeforeCollisionDetection(active);
    std::vector<VehicleJobResults> results(active.size());
    static const JobQueue::ProcessJobFunc kProcess = processVehicleJob;
    registerHandler(jobQueue, kVehicleJobType, kProcess, nullptr);
    splitIntoJobs(int(active.size()), std::max(numJobs, 1), [&](int first, int count) {
        jobQueue.addJob(makeEntry(kVehicleJobType,
                                  VehicleJob{&stepInfo, active.data() + first, results.data() + first, count}),
                        JobQueue::JobPriority::High);
    });
    runJobs(threadPool, jobQueue);
    for (std::size_t i = 0; i < active.size(); ++i)
        active[i]->applyForcesFromStep(results[i]);
}

// @func 0x009FA474 hkpVehicleCastBatchingManager::stepVehiclesSynchronously
void CastBatchingManager::stepVehiclesSynchronously(sly::physics::World& world, const StepInfo& stepInfo,
                                                    CpuJobThreadPool* threadPool, JobQueue& jobQueue, int numJobs,
                                                    const std::vector<VehicleInstance*>& activeVehicles)
{
    updateBeforeCollisionDetection(activeVehicles);
    std::unique_ptr<WheelCastBatch> batch;
    SemaphoreBusyWait semaphore(0, 1000);
    const int numQueued =
        buildAndAddCastJobs(world, std::max(numJobs, 1), jobQueue, semaphore, batch, activeVehicles);
    if (numQueued > 0) {
        runJobs(threadPool, jobQueue);
        for (int i = 0; i < numQueued; ++i)
            semaphore.acquire();
    }
    stepVehiclesUsingCastResults(stepInfo, *batch, activeVehicles);
}

// --- ray casts --------------------------------------------------------------------------------

// @func 0x009FD518 hkpVehicleRayCastBatchingManager::buildAndAddCastJobs
int RayCastBatchingManager::buildAndAddCastJobs(sly::physics::World& world, int numJobs, JobQueue& jobQueue,
                                                SemaphoreBusyWait& semaphore,
                                                std::unique_ptr<WheelCastBatch>& batchOut,
                                                const std::vector<VehicleInstance*>& vehicles) const
{
    auto batch = std::make_unique<RayCastBatch>();
    std::size_t numWheels = 0;
    for (const VehicleInstance* vehicle : vehicles)
        numWheels += std::size_t(vehicle->m_numWheels);
    batch->commands.resize(numWheels);
    batch->outputs.resize(numWheels);
    int numCommands = 0;
    for (const VehicleInstance* vehicle : vehicles) {
        const int added = static_cast<const RayCastWheelCollide*>(vehicle->m_wheelCollide)
                              ->buildRayCastCommands(*vehicle, nullptr, batch->commands.data() + numCommands,
                                                     batch->outputs.data() + numCommands);
        batch->hasCommands.push_back(added > 0);
        numCommands += added;
    }
    batch->commands.resize(std::size_t(numCommands));
    const int numQueued = addWheelCastJobs(world, numJobs, jobQueue, semaphore, *batch);
    batchOut = std::move(batch);
    return numQueued;
}

// @func 0x009FD058 hkpVehicleRayCastBatchingManager::stepVehiclesUsingCastResults
void RayCastBatchingManager::stepVehiclesUsingCastResults(const StepInfo& stepInfo, const WheelCastBatch& batch,
                                                          const std::vector<VehicleInstance*>& vehicles) const
{
    const auto& casts = static_cast<const RayCastBatch&>(batch);
    const WorldRayCastOutput* hit = casts.outputs.data();
    for (std::size_t v = 0; v < vehicles.size(); ++v) {
        VehicleInstance& vehicle = *vehicles[v];
        std::vector<CollisionDetectionWheelOutput> cdInfo(std::size_t(vehicle.m_numWheels));
        for (int wheel = 0; wheel < vehicle.m_numWheels; ++wheel) {
            CollisionDetectionWheelOutput& out = cdInfo[std::size_t(wheel)];
            if (casts.hasCommands[v] && hit->rootCollidable)
                RayCastWheelCollide::getCollisionOutputFromCastResult(vehicle, wheel, *hit, out);
            else
                WheelCollide::getCollisionOutputWithoutHit(vehicle, wheel, out);
            if (casts.hasCommands[v])
                ++hit;
        }
        stepFromWheelOutputs(stepInfo, vehicle, cdInfo);
    }
}

// --- linear casts -----------------------------------------------------------------------------

// NOTE: one item here is a wheel with everything it may touch; the console has one command
// per wheel and body, and picks the closest hit afterwards.
// @func 0x009FBF58 hkpVehicleLinearCastBatchingManager::buildAndAddCastJobs
int LinearCastBatchingManager::buildAndAddCastJobs(sly::physics::World& world, int numJobs, JobQueue& jobQueue,
                                                   SemaphoreBusyWait& semaphore,
                                                   std::unique_ptr<WheelCastBatch>& batchOut,
                                                   const std::vector<VehicleInstance*>& vehicles) const
{
    auto batch = std::make_unique<LinearCastBatch>();
    for (const VehicleInstance* vehicle : vehicles) {
        const auto* collide = static_cast<const LinearCastWheelCollide*>(vehicle->m_wheelCollide);
        for (int wheel = 0; wheel < vehicle->m_numWheels; ++wheel)
            batch->casts.push_back({vehicle, collide, wheel, {}});
    }
    const int numQueued = addWheelCastJobs(world, numJobs, jobQueue, semaphore, *batch);
    batchOut = std::move(batch);
    return numQueued;
}

// @func 0x009FC2D8 hkpVehicleLinearCastBatchingManager::stepVehiclesUsingCastResults
void LinearCastBatchingManager::stepVehiclesUsingCastResults(const StepInfo& stepInfo, const WheelCastBatch& batch,
                                                             const std::vector<VehicleInstance*>& vehicles) const
{
    const LinearCastBatch::Cast* cast = static_cast<const LinearCastBatch&>(batch).casts.data();
    for (VehicleInstance* vehicle : vehicles) {
        std::vector<CollisionDetectionWheelOutput> cdInfo(std::size_t(vehicle->m_numWheels));
        for (int wheel = 0; wheel < vehicle->m_numWheels; ++wheel, ++cast) {
            CollisionDetectionWheelOutput& out = cdInfo[std::size_t(wheel)];
            if (cast->result.hit)
                LinearCastWheelCollide::getCollisionOutputFromCastResult(*vehicle, wheel, cast->result, out);
            else
                WheelCollide::getCollisionOutputWithoutHit(*vehicle, wheel, out);
        }
        stepFromWheelOutputs(stepInfo, *vehicle, cdInfo);
    }
}

// --- buffer sizes -------------------------------------------------------------------------------

namespace {
constexpr int kJobHeaderSize = 0x10;     // per job
constexpr int kPerWheelSize = 0x50;      // ray / cast command + output per wheel
constexpr int kPerCastCommandSize = 0x70;// shape cast command + collector per overlap
} // namespace

// Per job a header, per vehicle 16-byte aligned bookkeeping (one byte each), per wheel a
// ray command and its output.
// @func 0x009FCF60 hkpVehicleRayCastBatchingManager::getBufferSize
int RayCastBatchingManager::getBufferSize(int numJobs, const std::vector<VehicleInstance*>& vehicles) const
{
    int numWheels = 0;
    for (const VehicleInstance* vehicle : vehicles)
        numWheels += vehicle->m_numWheels;
    const int vehicleBytes = (int(vehicles.size()) + 15) & ~15;
    return vehicleBytes + numWheels * kPerWheelSize + numJobs * kJobHeaderSize;
}

// Per job a header, per wheel its command block and per overlapping body one linear
// cast command with its collector.
// @func 0x009FBE48 hkpVehicleLinearCastBatchingManager::getBufferSize
int LinearCastBatchingManager::getBufferSize(int numJobs, const std::vector<VehicleInstance*>& vehicles) const
{
    int numCommands = 0;
    int numWheels = 0;
    for (const VehicleInstance* vehicle : vehicles) {
        numCommands += static_cast<const LinearCastWheelCollide*>(vehicle->m_wheelCollide)->getTotalNumCommands();
        numWheels += vehicle->m_numWheels;
    }
    return numJobs * kJobHeaderSize + numCommands * kPerCastCommandSize + numWheels * kPerWheelSize;
}

} // namespace hk::vehicle
