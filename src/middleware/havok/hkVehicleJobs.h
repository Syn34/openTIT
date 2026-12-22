// The vehicle managers that share the vehicles' step out over the job queue: either whole
// vehicles (hkpMultithreadedVehicleManager) or only the wheels' ground queries of all of them
// (the cast batching managers), with the rest of the step on the calling thread.
#pragma once
#include <memory>
#include <vector>

#include "middleware/havok/hkJobQueue.h"
#include "middleware/havok/hkVehicle.h"

namespace hk {
class SemaphoreBusyWait;
}

namespace hk::vehicle {

// NOTE: this class's name is inferred from its base (vtable 0x00F29880): it hands out one job
// per group of vehicles.
class VehicleJobManager : public VehicleManager {
public:
    // Steps every awake vehicle and returns when all have been stepped. The vehicles are
    // split into at most `numJobs` jobs, run by `threadPool` (may be null) and the calling
    // thread; a handful of vehicles is stepped directly.
    void stepVehiclesSynchronously(sly::physics::World& world, const StepInfo& stepInfo, CpuJobThreadPool* threadPool,
                                   JobQueue& jobQueue, int numJobs);
};

// The wheel queries of a set of vehicles, one item each, and what they found. Items are
// independent, so jobs may run ranges of them side by side.
class WheelCastBatch {
public:
    virtual ~WheelCastBatch() = default;
    virtual int numCasts() const = 0;
    virtual void run(const sly::physics::World& world, int first, int count) = 0;
};

// hkpVehicleCastBatchingManager
class CastBatchingManager : public MultithreadedVehicleManager {
public:
    // Steps `activeVehicles` and returns when that is done: their wheel queries go to the
    // job queue in at most `numJobs` jobs, the vehicles then step on this thread.
    void stepVehiclesSynchronously(sly::physics::World& world, const StepInfo& stepInfo, CpuJobThreadPool* threadPool,
                                   JobQueue& jobQueue, int numJobs, const std::vector<VehicleInstance*>& activeVehicles);

    // The bytes the console's job buffer needs for `numJobs` jobs. The port keeps the
    // commands in a WheelCastBatch instead.
    virtual int getBufferSize(int numJobs, const std::vector<VehicleInstance*>& vehicles) const = 0;
    // Collects the queries of all vehicles into `batchOut` and queues them; returns how many
    // jobs were queued (0: no wheel has anything to hit). Each job releases `semaphore` once
    // when it is done.
    virtual int buildAndAddCastJobs(sly::physics::World& world, int numJobs, JobQueue& jobQueue,
                                    SemaphoreBusyWait& semaphore, std::unique_ptr<WheelCastBatch>& batchOut,
                                    const std::vector<VehicleInstance*>& vehicles) const = 0;
    // The rest of the step, from the finished queries.
    virtual void stepVehiclesUsingCastResults(const StepInfo& stepInfo, const WheelCastBatch& batch,
                                              const std::vector<VehicleInstance*>& vehicles) const = 0;
};

// hkpVehicleRayCastBatchingManager: for vehicles with a RayCastWheelCollide.
class RayCastBatchingManager : public CastBatchingManager {
public:
    int getBufferSize(int numJobs, const std::vector<VehicleInstance*>& vehicles) const override;
    int buildAndAddCastJobs(sly::physics::World& world, int numJobs, JobQueue& jobQueue, SemaphoreBusyWait& semaphore,
                            std::unique_ptr<WheelCastBatch>& batchOut,
                            const std::vector<VehicleInstance*>& vehicles) const override;
    void stepVehiclesUsingCastResults(const StepInfo& stepInfo, const WheelCastBatch& batch,
                                      const std::vector<VehicleInstance*>& vehicles) const override;
};

// hkpVehicleLinearCastBatchingManager: for vehicles with a LinearCastWheelCollide.
class LinearCastBatchingManager : public CastBatchingManager {
public:
    int getBufferSize(int numJobs, const std::vector<VehicleInstance*>& vehicles) const override;
    int buildAndAddCastJobs(sly::physics::World& world, int numJobs, JobQueue& jobQueue, SemaphoreBusyWait& semaphore,
                            std::unique_ptr<WheelCastBatch>& batchOut,
                            const std::vector<VehicleInstance*>& vehicles) const override;
    void stepVehiclesUsingCastResults(const StepInfo& stepInfo, const WheelCastBatch& batch,
                                      const std::vector<VehicleInstance*>& vehicles) const override;
};

} // namespace hk::vehicle
