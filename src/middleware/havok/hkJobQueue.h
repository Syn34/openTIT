// hkJobQueue: the per-job-type handler table. Each job type registers the functions
// that split a job when it is popped and that react when a job finishes; the queue's
// own pop/finish hooks look the handler up by the job's type byte and forward.
#pragma once
#include <cstdint>

namespace hk {

class JobQueue;

// A queued job as the handlers see it (hkJob header: subtype, then type).
struct JobQueueEntry {
    std::uint8_t jobSubType;
    std::uint8_t jobType;   // +0x01 selects the handler
    std::uint8_t data[0x7E];
};

class JobQueue {
public:
    static constexpr int kMaxJobTypes = 21;

    using PopJobFunc = int (*)(JobQueue& queue, void* dynamicData, JobQueueEntry& jobIn, JobQueueEntry& jobOut);
    using FinishJobFunc = int (*)(JobQueue& queue, void* dynamicData, const JobQueueEntry& job, void* addJobOutput);

    // hkJobQueue::JobHandlerFuncs
    struct JobHandlerFuncs {
        int numProcessFuncs = 0;
        void* processFuncs = nullptr;
        PopJobFunc popJobFunc = nullptr;
        FinishJobFunc finishJobFunc = nullptr;
    };

    void registerJobHandler(int jobType, JobHandlerFuncs funcs);

    // The queue-wide hooks: forward to the handler of the job's type.
    static int popJobThroughHandler(JobQueue& queue, void* dynamicData, JobQueueEntry& jobIn, JobQueueEntry& jobOut);
    static int finishJobThroughHandler(JobQueue& queue, void* dynamicData, const JobQueueEntry& job,
                                       void* addJobOutput);
    // What job types without a handler get. NOTE: which of the two result enums each
    // value belongs to is inferred from their position next to the hooks above.
    static int defaultPopJob(JobQueue&, void*, JobQueueEntry&, JobQueueEntry&);
    static int defaultFinishJob(JobQueue&, void*, const JobQueueEntry&, void*);

private:
    JobHandlerFuncs m_jobFuncs[kMaxJobTypes];   // +0x5AC
};

} // namespace hk
