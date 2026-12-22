// hkJobQueue: the per-job-type handler table. Each job type registers the functions
// that split a job when it is popped and that react when a job finishes; the queue's
// own pop/finish hooks look the handler up by the job's type byte and forward.
//
// On the console the queue is a lock-protected set of queues shared by the PPU threads and
// the SPU job thread pool (SPURS tasks). The port keeps the same interface on the CPU: every
// job type has a queue of its own (high priority jobs go to its front), every thread that
// calls processAllJobs() takes and runs jobs until the queue is drained, and the "SPU" pool
// is a set of workers on sly::GetPhysicsJobQueue(). A kind of job can be reserved for one
// CPU thread type, and the master thread can be told to wait for some job types only.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <vector>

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

// Queued jobs of one kind: a ring that doubles when full and keeps its memory.
class JobRing {
public:
    bool empty() const { return m_count == 0; }
    int size() const { return m_count; }
    int capacity() const { return int(m_jobs.size()); }
    JobQueueEntry& front() { return m_jobs[std::size_t(m_first)]; }
    void reserve(int capacity);
    void pushFront(const JobQueueEntry& job);
    void pushBack(const JobQueueEntry& job);
    void popFront();

private:
    void makeRoom();
    std::vector<JobQueueEntry> m_jobs;
    int m_first = 0;
    int m_count = 0;
};

class CpuJobThreadPool;

class JobQueue {
public:
    static constexpr int kMaxJobTypes = 21;
    static constexpr int kMaxReservedKinds = 8;   // registerJobWithCpuThreadType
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

    // What the pool's workers do when no job is left for them: wait inside the queue until
    // all work is complete, or leave and be started again when jobs turn up.
    enum class WorkerPolicy { WaitInQueue = 0, StartOnDemand = 1 };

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

    // Jobs of this type and subtype are only handed to threads of CPU type `threadType`,
    // which look for them before anything else (e.g. work bound to the main thread).
    void registerJobWithCpuThreadType(int jobType, int jobSubType, int threadType);
    // Makes room for `capacity` queued jobs of a type (and of every reserved kind), so
    // that adding them later does not allocate.
    void reserveQueue(int jobType, int capacity);

    // Number of the calling thread: 0 is the master thread, the pool's workers count from
    // 1. A thread's CPU type is its number modulo the number of CPU types.
    static void setThreadNumber(int number);
    static int getThreadNumber();
    void setNumCpuTypes(int count) { m_numCpuTypes = count; }

    // The job types (one bit each) the master thread waits for: it leaves getNextJob as
    // soon as no job of these is queued or running, whatever else goes on. All by default.
    void setMasterThreadFinishingFlags(std::uint32_t jobTypes);
    // @func 0x007E29C0 hkJobQueue::getMasterThreadFinishingFlags
    std::uint32_t getMasterThreadFinishingFlags() const { return m_masterFinishingFlags; }

    // Changes the worker policy and returns the old one. Threads already waiting are woken
    // when the policy changes to or from starting on demand.
    WorkerPolicy setWorkerPolicy(WorkerPolicy policy);
    // The pool that works on this queue and how many of its workers are running.
    void setThreadPool(CpuJobThreadPool* pool) { m_pool = pool; }
    void setNumActiveWorkers(int count);
    void workerLeft();

    // Queues a job (copied). Within a type, high priority jobs are handed out first, the
    // newest of them before the others; types go in the order of nextQueueFor.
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
    struct ReservedKind {
        int jobType;
        int jobSubType;
        int threadType;
        JobRing queue;
    };
    JobRing& queueOf(const JobQueueEntry& job);
    JobRing* nextQueueFor(int threadNumber);
    bool isBusy(std::uint32_t jobTypes) const;
    void startWorkersLocked();

    JobHandlerFuncs m_jobFuncs[kMaxJobTypes] = {};   // +0x5AC
    mutable std::mutex m_lock;                       // +0x10 critical section
    std::condition_variable m_changed;               // the console's per-thread semaphores
    JobRing m_queues[kMaxJobTypes];
    std::vector<ReservedKind> m_reservedKinds;       // +0x7A8
    int m_numActiveJobs[kMaxJobTypes] = {};
    int m_numCpuTypes = 1;                           // +0x7C
    std::uint32_t m_masterFinishingFlags = (1u << kMaxJobTypes) - 1;
    WorkerPolicy m_workerPolicy = WorkerPolicy::WaitInQueue;   // +0x78
    CpuJobThreadPool* m_pool = nullptr;              // +0x7A4
    int m_numActiveWorkers = 0;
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

    // Starts one more worker on the queue being processed. False when the pool is not
    // processing (or has no threads to run it on).
    bool startWorker();

private:
    int m_numThreads;              // +0x0C
    bool m_isProcessing = false;   // +0x10
    JobQueue* m_queue = nullptr;   // +0x1C
    int m_nextWorker = 0;
};

} // namespace hk
