// hkJobQueue handler table; see hkJobQueue.h.
#include "middleware/havok/hkJobQueue.h"

#include <utility>

namespace hk {

// @func 0x007E29D0 hkJobQueue::registerJobHandler
void JobQueue::registerJobHandler(int jobType, JobHandlerFuncs funcs)
{
    m_jobFuncs[jobType] = funcs;
}

// @func 0x007E2A0C hkJobQueue::popJobThroughHandler (NOTE: name guessed)
int JobQueue::popJobThroughHandler(JobQueue& queue, void* dynamicData, JobQueueEntry& jobIn, JobQueueEntry& jobOut)
{
    return queue.m_jobFuncs[jobIn.jobType].popJobFunc(queue, dynamicData, jobIn, jobOut);
}

// @func 0x007E2ADC hkJobQueue::finishJobThroughHandler (NOTE: name guessed)
int JobQueue::finishJobThroughHandler(JobQueue& queue, void* dynamicData, const JobQueueEntry& job,
                                      void* addJobOutput)
{
    return queue.m_jobFuncs[job.jobType].finishJobFunc(queue, dynamicData, job, addJobOutput);
}

// @func 0x007E2998 hkJobQueue::defaultPopJob (NOTE: name guessed)
int JobQueue::defaultPopJob(JobQueue&, void*, JobQueueEntry&, JobQueueEntry&)
{
    return 0;
}

// @func 0x007E29A0 hkJobQueue::defaultFinishJob (NOTE: name guessed)
int JobQueue::defaultFinishJob(JobQueue&, void*, const JobQueueEntry&, void*)
{
    return 1;
}

} // namespace hk

// ---------------------------------------------------------------------------
// CPU job queue

#include "sly/game/PhysicsJobQueue.h"

namespace hk {

// @func 0x007DD468 hkHardwareInfo::calcNumThreads
void HardwareInfo::calcNumThreads()
{
    m_numThreads = 2;
}

// @func 0x007E2A70 hkJobQueueHwSetup::hkJobQueueHwSetup
JobQueueHwSetup::JobQueueHwSetup()
{
    HardwareInfo info;
    info.calcNumThreads();
    m_numCpuThreads = info.m_numThreads;
}

// @func 0x007E9630 hkJobQueue::hkJobQueue
JobQueue::JobQueue() = default;

// @func 0x007E2B38 hkJobQueue::~hkJobQueue
JobQueue::~JobQueue() = default;

void JobRing::reserve(int capacity)
{
    if (capacity <= int(m_jobs.size()))
        return;
    std::vector<JobQueueEntry> grown(static_cast<std::size_t>(capacity));
    for (int i = 0; i < m_count; ++i)
        grown[std::size_t(i)] = m_jobs[std::size_t(m_first + i) % m_jobs.size()];
    m_jobs = std::move(grown);
    m_first = 0;
}

void JobRing::makeRoom()
{
    if (m_count == int(m_jobs.size()))
        reserve(m_count == 0 ? 64 : m_count * 2);
}

void JobRing::pushFront(const JobQueueEntry& job)
{
    const JobQueueEntry copy = job;   // may lie in this ring
    makeRoom();
    m_first = (m_first == 0 ? int(m_jobs.size()) : m_first) - 1;
    m_jobs[std::size_t(m_first)] = copy;
    ++m_count;
}

void JobRing::pushBack(const JobQueueEntry& job)
{
    const JobQueueEntry copy = job;
    makeRoom();
    m_jobs[std::size_t(m_first + m_count) % m_jobs.size()] = copy;
    ++m_count;
}

void JobRing::popFront()
{
    m_first = int(std::size_t(m_first + 1) % m_jobs.size());
    --m_count;
}

namespace {
thread_local int t_threadNumber = 0;
// Types looked at first: the physics step's (dynamics, collision and their successor).
constexpr int kFirstTypes[] = {0, 1, 17};
} // namespace

void JobQueue::setThreadNumber(int number) { t_threadNumber = number; }
int JobQueue::getThreadNumber() { return t_threadNumber; }

// @func 0x007E37D0 hkJobQueue::registerJobWithCpuThreadType
void JobQueue::registerJobWithCpuThreadType(int jobType, int jobSubType, int threadType)
{
    std::lock_guard<std::mutex> guard(m_lock);
    for (const ReservedKind& kind : m_reservedKinds)
        if (kind.jobType == jobType && kind.jobSubType == jobSubType && kind.threadType == threadType)
            return;
    m_reservedKinds.push_back({jobType, jobSubType, threadType, {}});
    if (m_numCpuTypes <= threadType)
        m_numCpuTypes = threadType + 1;
}

// @func 0x007E4018 hkJobQueue::reserveQueue (NOTE: name guessed)
void JobQueue::reserveQueue(int jobType, int capacity)
{
    std::lock_guard<std::mutex> guard(m_lock);
    m_queues[jobType].reserve(capacity);
    for (ReservedKind& kind : m_reservedKinds)
        kind.queue.reserve(capacity);
}

// @func 0x007E32C8 hkJobQueue::setMasterThreadFinishingFlags
void JobQueue::setMasterThreadFinishingFlags(std::uint32_t jobTypes)
{
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_masterFinishingFlags = jobTypes;
    }
    m_changed.notify_all();   // the master thread looks again
}

// @func 0x007E30C0 hkJobQueue::setWorkerPolicy (NOTE: name guessed)
JobQueue::WorkerPolicy JobQueue::setWorkerPolicy(WorkerPolicy policy)
{
    WorkerPolicy old;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        old = m_workerPolicy;
        if (old == policy)
            return old;
        m_workerPolicy = policy;
        startWorkersLocked();
    }
    m_changed.notify_all();
    return old;
}

// @func 0x007E2FB8 hkJobQueue::setNumActiveWorkers (NOTE: name guessed)
void JobQueue::setNumActiveWorkers(int count)
{
    std::lock_guard<std::mutex> guard(m_lock);
    m_numActiveWorkers = count;
}

void JobQueue::workerLeft()
{
    std::lock_guard<std::mutex> guard(m_lock);
    --m_numActiveWorkers;
    startWorkersLocked();   // jobs may have come in after its last look
}

// Started-on-demand workers: as many as there are queued jobs, up to the pool's size.
void JobQueue::startWorkersLocked()
{
    if (m_workerPolicy != WorkerPolicy::StartOnDemand || !m_pool)
        return;
    int queued = 0;
    for (const JobRing& queue : m_queues)
        queued += queue.size();
    while (m_numActiveWorkers < m_pool->getNumThreads() && m_numActiveWorkers < queued && m_pool->startWorker())
        ++m_numActiveWorkers;
}

JobRing& JobQueue::queueOf(const JobQueueEntry& job)
{
    for (ReservedKind& kind : m_reservedKinds)
        if (kind.jobType == job.jobType && kind.jobSubType == job.jobSubType)
            return kind.queue;
    return m_queues[job.jobType];
}

// The queue a thread takes its next job from: those reserved for its CPU type, the physics
// step's types, then the others in order. Null when there is nothing for it.
JobRing* JobQueue::nextQueueFor(int threadNumber)
{
    const int threadType = threadNumber % m_numCpuTypes;
    for (ReservedKind& kind : m_reservedKinds)
        if (kind.threadType == threadType && !kind.queue.empty())
            return &kind.queue;
    for (int type : kFirstTypes)
        if (!m_queues[type].empty())
            return &m_queues[type];
    for (JobRing& queue : m_queues)
        if (!queue.empty())
            return &queue;
    return nullptr;
}

// Whether a job of one of these types is queued or running.
bool JobQueue::isBusy(std::uint32_t jobTypes) const
{
    for (int type = 0; type < kMaxJobTypes; ++type)
        if ((jobTypes >> type & 1u) && (m_numActiveJobs[type] > 0 || !m_queues[type].empty()))
            return true;
    for (const ReservedKind& kind : m_reservedKinds)
        if ((jobTypes >> kind.jobType & 1u) && !kind.queue.empty())
            return true;
    return false;
}

// Adding a job wakes one thread waiting in getNextJob (the console releases the
// semaphore of a waiting PPU thread or SPU).
// @func 0x007E5028 hkJobQueue::addJob
// @func 0x007E6590 hkJobQueue::addJob (NOTE: second inlined copy, used by the physics step 0x0095E7D0)
void JobQueue::addJob(const JobQueueEntry& job, JobPriority priority)
{
    std::lock_guard<std::mutex> guard(m_lock);
    addJobLocked(job, priority);
}

// @func 0x007E5B48 hkJobQueue::addJob (queue already locked)
void JobQueue::addJobLocked(const JobQueueEntry& job, JobPriority priority)
{
    JobRing& queue = queueOf(job);
    if (priority == JobPriority::High)
        queue.pushFront(job);
    else
        queue.pushBack(job);
    startWorkersLocked();
    // A reserved job is not for just any waiting thread.
    if (m_reservedKinds.empty())
        m_changed.notify_one();
    else
        m_changed.notify_all();
}

// @func 0x007E3458 hkJobQueue::setWaitPolicy
void JobQueue::setWaitPolicy(WaitPolicy policy)
{
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_waitPolicy = policy;
    }
    if (policy == WaitPolicy::UntilAllWorkComplete)
        m_changed.notify_all();
}

// A job type's pop hook may split a big job: the caller gets a piece and the rest stays
// at the front of the queue.
// @func 0x007E70D8 hkJobQueue::getNextJob
JobQueue::JobStatus JobQueue::getNextJob(JobQueueEntry& jobOut, WaitStatus wait)
{
    constexpr std::uint32_t kEveryType = (1u << kMaxJobTypes) - 1;
    std::unique_lock<std::mutex> guard(m_lock);
    for (;;) {
        if (JobRing* queue = nextQueueFor(t_threadNumber)) {
            jobOut = queue->front();
            const PopJobFunc pop = m_jobFuncs[jobOut.jobType].popJobFunc;
            // The hook may queue jobs itself, so it works on a copy of the waiting job.
            JobQueueEntry waiting = jobOut;
            queue->popFront();
            if (pop && pop(*this, nullptr, waiting, jobOut) != kPopQueueEntry)
                queue->pushFront(waiting);
            ++m_numActiveJobs[jobOut.jobType];
            startWorkersLocked();
            return JobStatus::GotNextJob;
        }
        if (m_waitPolicy == WaitPolicy::UntilAllWorkComplete && !isBusy(kEveryType))
            return JobStatus::AllJobsFinished;
        if (t_threadNumber == 0 && m_masterFinishingFlags != kEveryType && !isBusy(m_masterFinishingFlags))
            return JobStatus::AllJobsFinished;
        if (wait == WaitStatus::DontWait)
            return JobStatus::NoJobsAvailable;
        m_changed.wait(guard);
    }
}

// @func 0x007ECB10 hkJobQueue::finishJob
void JobQueue::finishJob(const JobQueueEntry& job)
{
    const FinishJobFunc finish = m_jobFuncs[job.jobType].finishJobFunc;
    AddJobOutput followUp;
    if (finish)
        finish(*this, nullptr, job, &followUp);
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (followUp.addJob)
            addJobLocked(followUp.job, followUp.priority);
        --m_numActiveJobs[job.jobType];
    }
    // Waiters re-check: either a follow-up job was queued or everything is done.
    m_changed.notify_all();
}

// @func 0x007EA398 hkJobQueue::finishJobAndGetNextJob
JobQueue::JobStatus JobQueue::finishJobAndGetNextJob(const JobQueueEntry& oldJob, JobQueueEntry& jobOut,
                                                     WaitStatus wait)
{
    finishJob(oldJob);
    return getNextJob(jobOut, wait);
}

// @func 0x007E7EA0 hkJobQueue::finishAddAndGetNextJob
// The new job is queued before the old one is retired, so a waiting thread never
// sees an empty, idle queue in between.
JobQueue::JobStatus JobQueue::finishAddAndGetNextJob(const JobQueueEntry* oldJob, JobPriority priority,
                                                     const JobQueueEntry& jobToAdd, JobQueueEntry& jobOut,
                                                     WaitStatus wait)
{
    addJob(jobToAdd, priority);
    if (oldJob)
        finishJob(*oldJob);
    return getNextJob(jobOut, wait);
}

int JobQueue::numPendingJobs() const
{
    std::lock_guard<std::mutex> guard(m_lock);
    int pending = 0;
    for (int type = 0; type < kMaxJobTypes; ++type)
        pending += m_queues[type].size() + m_numActiveJobs[type];
    for (const ReservedKind& kind : m_reservedKinds)
        pending += kind.queue.size();
    return pending;
}

// The console version also records "TtGetNextJob" / per-type timer markers
// ("TtPhysics", "TtCollision Query", ...) for the profiler.
// @func 0x007EBB20 hkJobQueue::processAllJobs
void JobQueue::processAllJobs()
{
    // Workers that are started again on demand need not stay for jobs yet to come.
    WaitStatus wait = WaitStatus::WaitUntilAllJobsFinished;
    if (t_threadNumber != 0) {
        std::lock_guard<std::mutex> guard(m_lock);
        if (m_workerPolicy == WorkerPolicy::StartOnDemand)
            wait = WaitStatus::DontWait;
    }
    JobQueueEntry job;
    JobStatus status = getNextJob(job, wait);
    while (status == JobStatus::GotNextJob) {
        const JobHandlerFuncs& funcs = m_jobFuncs[job.jobType];
        const auto* process = static_cast<const ProcessJobFunc*>(funcs.processFuncs);
        if (process && job.jobSubType < funcs.numProcessFuncs && process[job.jobSubType])
            process[job.jobSubType](*this, job);
        const JobQueueEntry finished = job;
        status = finishJobAndGetNextJob(finished, job, wait);
    }
}

// ---------------------------------------------------------------------------
// CpuJobThreadPool

// @func 0x007E20D8 hkSpuJobThreadPool::hkSpuJobThreadPool
CpuJobThreadPool::CpuJobThreadPool(int numThreads)
    : m_numThreads(numThreads)
{
}

// @func 0x007E2408 hkSpuJobThreadPool::~hkSpuJobThreadPool
// @func 0x007E26B8 hkSpuJobThreadPool::~hkSpuJobThreadPool (deleting)
CpuJobThreadPool::~CpuJobThreadPool()
{
    waitForCompletion();
}

// @func 0x007E1F58 hkSpuJobThreadPool::processAllJobs
void CpuJobThreadPool::processAllJobs(JobQueue* queue, int jobType)
{
    (void)jobType;  // the CPU workers take every job type
    m_queue = queue;
    m_isProcessing = true;
    if (!sly::GetPhysicsJobQueue()) {
        queue->processAllJobs();
        return;
    }
    queue->setThreadPool(this);
    // A single worker would be started over and over: it waits in the queue instead.
    if (m_numThreads == 1)
        queue->setWorkerPolicy(JobQueue::WorkerPolicy::WaitInQueue);
    queue->setNumActiveWorkers(m_numThreads);
    for (int i = 0; i < m_numThreads; ++i)
        startWorker();
}

// @func 0x007E1EB4 hkSpuJobThreadPool::startWorker (NOTE: name guessed)
// (the console starts one more SPURS task with the program of the job type)
bool CpuJobThreadPool::startWorker()
{
    sly::PhysicsJobQueue* workers = sly::GetPhysicsJobQueue();
    if (!m_isProcessing || !workers)
        return false;
    const int number = 1 + m_nextWorker++ % (m_numThreads > 0 ? m_numThreads : 1);
    workers->Push([queue = m_queue, number] {
        JobQueue::setThreadNumber(number);
        queue->processAllJobs();
        queue->workerLeft();
    });
    return true;
}

// @func 0x007E1E68 hkSpuJobThreadPool::waitForCompletion
void CpuJobThreadPool::waitForCompletion()
{
    if (!m_isProcessing)
        return;
    if (sly::PhysicsJobQueue* workers = sly::GetPhysicsJobQueue())
        workers->WaitIdle();
    m_isProcessing = false;
}

} // namespace hk
