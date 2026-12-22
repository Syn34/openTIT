// hkJobQueue handler table; see hkJobQueue.h.
#include "middleware/havok/hkJobQueue.h"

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
    if (priority == JobPriority::High)
        m_queues[0].push_front(job);
    else
        m_queues[1].push_back(job);
    m_changed.notify_one();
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
    std::unique_lock<std::mutex> guard(m_lock);
    for (;;) {
        for (auto& fifo : m_queues) {
            if (fifo.empty())
                continue;
            jobOut = fifo.front();
            const PopJobFunc pop = m_jobFuncs[jobOut.jobType].popJobFunc;
            if (!pop || pop(*this, nullptr, fifo.front(), jobOut) == kPopQueueEntry)
                fifo.pop_front();
            ++m_numActiveJobs;
            return JobStatus::GotNextJob;
        }
        if (m_numActiveJobs == 0 && m_waitPolicy == WaitPolicy::UntilAllWorkComplete)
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
        --m_numActiveJobs;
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
    return int(m_queues[0].size() + m_queues[1].size()) + m_numActiveJobs;
}

// The console version also records "TtGetNextJob" / per-type timer markers
// ("TtPhysics", "TtCollision Query", ...) for the profiler.
// @func 0x007EBB20 hkJobQueue::processAllJobs
void JobQueue::processAllJobs()
{
    JobQueueEntry job;
    JobStatus status = getNextJob(job);
    while (status == JobStatus::GotNextJob) {
        const JobHandlerFuncs& funcs = m_jobFuncs[job.jobType];
        const auto* process = static_cast<const ProcessJobFunc*>(funcs.processFuncs);
        if (process && job.jobSubType < funcs.numProcessFuncs && process[job.jobSubType])
            process[job.jobSubType](*this, job);
        const JobQueueEntry finished = job;
        status = finishJobAndGetNextJob(finished, job);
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
    sly::PhysicsJobQueue* workers = sly::GetPhysicsJobQueue();
    if (!workers) {
        queue->processAllJobs();
        return;
    }
    for (int i = 0; i < m_numThreads; ++i)
        workers->Push([queue] { queue->processAllJobs(); });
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
