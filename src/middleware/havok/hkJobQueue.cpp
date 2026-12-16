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
