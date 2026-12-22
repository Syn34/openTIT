// hkJobQueue: the per-job-type handler table. Each job type registers the functions
// that split a job when it is popped and that react when a job finishes; the queue's
// own pop/finish hooks look the handler up by the job's type byte and forward.
//
// On the console the queue is a lock-protected set of per-priority FIFOs shared by the
// PPU threads and the SPU job thread pool (SPURS tasks). The port keeps the same
// interface on the CPU: jobs wait in one FIFO per priority, every thread that calls
// processAllJobs() pops and runs jobs until the queue is drained, and the "SPU" pool
// is a set of workers on sly::GetPhysicsJobQueue().
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>

namespace hk {

class JobQueue;

// hkHardwareInfo: what the machine offers for job threads.
struct HardwareInfo {
    int m_numThreads = 0;
    // The console's answer is fixed: the Cell PPU runs two hardware threads.
    // NOTE: the port keeps that answer; worker counts come from the job thread pool.
    void calcNumThreads();
};

// hkJobQueueHwSetup: which processors take which jobs.
struct JobQueueHwSetup {
    JobQueueHwSetup();

    int m_cellRules = 1;              // +0x00 PPU may also take SPU jobs
    bool m_noSpu = false;             // +0x04
    int m_spuSchedulePolicy = 0;      // +0x08
    int m_numCpuThreads = 0;          // +0x0C one per hardware thread
    std::uint32_t* m_threadIdsToCpuTypes = nullptr;  // +0x10 hkArray<ThreadType>, empty
    int m_threadIdsSize = 0;
    int m_threadIdsCapacityAndFlags = int(0x80000000u);
};

// A queued job as the handlers see it (hkJob header: subtype, then type).
struct JobQueueEntry {
    std::uint8_t jobSubType;
    std::uint8_t jobType;   // +0x01 selects the handler
    std::uint8_t data[0x7E];
};

class JobQueue {
public:
    static constexpr int kMaxJobTypes = 21;
    // Passed to a pool's processAllJobs to mean "every job type".
    static constexpr int kAllJobTypes = kMaxJobTypes;

    enum class JobPriority { High = 0, Low = 1 };
    enum class JobStatus { GotNextJob = 0, NoJobsAvailable = 1, AllJobsFinished = 2 };
    // DontWait returns NoJobsAvailable at once; WaitUntilAllJobsFinished blocks until
    // a job can be handed out or nothing is queued or running any more.
    enum class WaitStatus { DontWait = 0, WaitUntilAllJobsFinished = 1 };

    // What a waiting thread does once nothing is queued or running: leave with
    // AllJobsFinished, or go on waiting (more jobs are coming) until the policy changes.
    enum class WaitPolicy { UntilAllWorkComplete = 0, Indefinitely = 1 };

    // Runs one job; returns what the worker should do next.
    using ProcessJobFunc = JobStatus (*)(JobQueue& queue, JobQueueEntry& job);

    using PopJobFunc = int (*)(JobQueue& queue, void* dynamicData, JobQueueEntry& jobIn, JobQueueEntry& jobOut);
    // What a pop hook answers: the whole job was handed out, or only a piece of it and
    // the rest stays queued.
    static constexpr int kPopQueueEntry = 0;
    static constexpr int kDontPopQueueEntry = 1;
    // A follow-up job a finish hook wants queued.
    struct AddJobOutput {
        bool addJob = false;
        JobPriority priority = JobPriority::Low;
        JobQueueEntry job;
    };
    using FinishJobFunc = int (*)(JobQueue& queue, void* dynamicData, const JobQueueEntry& job, void* addJobOutput);

    // hkJobQueue::JobHandlerFuncs
    struct JobHandlerFuncs {
        int numProcessFuncs = 0;
        void* processFuncs = nullptr;
        PopJobFunc popJobFunc = nullptr;
        FinishJobFunc finishJobFunc = nullptr;
    };

    JobQueue();
    ~JobQueue();
    JobQueue(const JobQueue&) = delete;
    JobQueue& operator=(const JobQueue&) = delete;

    void registerJobHandler(int jobType, JobHandlerFuncs funcs);

    // Queues a job (copied). High priority jobs are handed out first, the newest of them
    // before the others.
    void addJob(const JobQueueEntry& job, JobPriority priority);
    // The same from a pop hook, which runs with the queue locked.
    void addJobLocked(const JobQueueEntry& job, JobPriority priority);
    // Going back to UntilAllWorkComplete wakes every waiting thread.
    void setWaitPolicy(WaitPolicy policy);
    // Takes the next job; NoJobsAvailable when every FIFO is empty (or, when waiting,
    // AllJobsFinished once the queue has drained and no job is running).
    JobStatus getNextJob(JobQueueEntry& jobOut, WaitStatus wait = WaitStatus::DontWait);
    // Reports a job taken with getNextJob as done (runs the type's finish hook).
    void finishJob(const JobQueueEntry& job);
    // The worker loop's combined calls: finish the job just run, then take the next.
    JobStatus finishJobAndGetNextJob(const JobQueueEntry& oldJob, JobQueueEntry& jobOut,
                                     WaitStatus wait = WaitStatus::DontWait);
    // As above, but also queues a follow-up job first. oldJob may be null.
    JobStatus finishAddAndGetNextJob(const JobQueueEntry* oldJob, JobPriority priority,
                                     const JobQueueEntry& jobToAdd, JobQueueEntry& jobOut,
                                     WaitStatus wait = WaitStatus::DontWait);
    // Pops and runs jobs on the calling thread until none is left.
    void processAllJobs();
    // Jobs queued or running.
    int numPendingJobs() const;

    // The queue-wide hooks: forward to the handler of the job's type.
    static int popJobThroughHandler(JobQueue& queue, void* dynamicData, JobQueueEntry& jobIn, JobQueueEntry& jobOut);
    static int finishJobThroughHandler(JobQueue& queue, void* dynamicData, const JobQueueEntry& job,
                                       void* addJobOutput);
    // What job types without a handler get. NOTE: which of the two result enums each
    // value belongs to is inferred from their position next to the hooks above.
    static int defaultPopJob(JobQueue&, void*, JobQueueEntry&, JobQueueEntry&);
    static int defaultFinishJob(JobQueue&, void*, const JobQueueEntry&, void*);

private:
    JobHandlerFuncs m_jobFuncs[kMaxJobTypes] = {};   // +0x5AC
    mutable std::mutex m_lock;                       // +0x10 critical section
    std::condition_variable m_changed;               // the console's per-thread semaphores
    std::deque<JobQueueEntry> m_queues[2];           // per JobPriority
    int m_numActiveJobs = 0;
    WaitPolicy m_waitPolicy = WaitPolicy::UntilAllWorkComplete;
};

// The SPU job thread pool (hkSpuJobThreadPool) as CPU workers: processAllJobs starts
// one queue drain per worker on the level's physics job queue, waitForCompletion
// waits for them. Without a physics job queue the jobs run on the calling thread.
class CpuJobThreadPool {
public:
    explicit CpuJobThreadPool(int numThreads);
    virtual ~CpuJobThreadPool();

    virtual void processAllJobs(JobQueue* queue, int jobType = JobQueue::kAllJobTypes);
    virtual void waitForCompletion();
    bool isProcessing() const { return m_isProcessing; }
    int getNumThreads() const { return m_numThreads; }
    void setNumThreads(int numThreads) { m_numThreads = numThreads; }

private:
    int m_numThreads;              // +0x0C
    bool m_isProcessing = false;   // +0x10
    JobQueue* m_queue = nullptr;   // +0x1C
};

} // namespace hk
