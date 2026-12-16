// openTIT - Engine job queue front end.
#include "crt/libc/SpuPrintf.h"
#include "ape/sys/ApeJobs.h"

#include "platform/Platform.h"

#include <algorithm>
#include <cstring>
#include <initializer_list>
#include <mutex>

namespace ape {

namespace {
plat::Mutex& JobQueueLock()
{
    static plat::Mutex s_lock;
    return s_lock;
}
}

// @func 0x0056DFD4 LockJobQueue
void LockJobQueue()
{
    JobQueueLock().lock();
}

// @func 0x0056E008 UnlockJobQueue
void UnlockJobQueue()
{
    JobQueueLock().unlock();
}

// NOTE: the console builds a DMA job (SPU program at 0x00D67A80) for copies
// over 64 bytes and, with kJobMemcpy_Wait, waits on an event flag for it.
// Here every copy completes before returning, which satisfies both modes.
// @func 0x0056E2EC JobMemcpy
void JobMemcpy(const void* src, void* dst, size_t size, uint32_t flags)
{
    (void)flags;
    std::memcpy(dst, src, size);
}

// @func 0x0056D3B0 JobChain::Init
// The console also creates the chain's SPURS workload and its two DMA
// buffers here.
bool JobChain::Init()
{
    std::lock_guard<plat::Mutex> guard(JobQueueLock());
    m_descriptors.assign(size_t(kDescriptorCount) * kDescriptorSize, 0);
    m_commands.assign(kCommandCount, kCommandSync);
    m_commandCursor = 0;
    m_descriptorCursor = 0;
    m_needsRestart = true;
    return true;
}

// @func 0x007A5340 JobChain::~JobChain
// @func 0x007A5D90 JobChain::~JobChain (deleting)
JobChain::~JobChain() = default;

// @func 0x0056E038 GetJobChain
JobChain& GetJobChain()
{
    static JobChain s_chain;
    return s_chain;
}

JobChain& GetBackgroundJobChain()
{
    static JobChain s_chain;
    return s_chain;
}

// The console initialises SPURS here (5 SPUs, the 'SpursJob' workload names) and
// then the two chains: the main one with priority 8 on five SPUs, the background
// one with priority 8 on one SPU only. On PC both are plain CPU queues.
// @func 0x0056D630 InitJobChains
void InitJobChains()
{
    // The SPU printf server (priority 100, default output) comes up first.
    crt::SpuPrintfInitialize(100, nullptr);
    GetJobChain().Init();
    GetBackgroundJobChain().Init();
}

void ShutdownJobChains()
{
    GetBackgroundJobChain().Shutdown();
    GetJobChain().Shutdown();
}

// @func 0x0056E048 JobChain::AllocDescriptor
void* JobChain::AllocDescriptor()
{
    if (m_descriptors.empty())
        return nullptr; // shut down
    const uint32_t index = m_descriptorCursor;
    if (m_descriptorCursor != kDescriptorCount - 1)
        ++m_descriptorCursor;
    return &m_descriptors[size_t(index) * kDescriptorSize];
}

void JobChain::ClearCommands()
{
    std::fill(m_commands.begin(), m_commands.end(), kCommandSync);
}

// NOTE: the console holds a lightweight mutex (+0x220, 100 ms timeout)
// around this, restarts the chain on the first command after a Kick and
// stops accepting commands at 0x7FB (the tail is kept for the sync jumps).
// @func 0x0056E088 JobChain::Submit
void JobChain::Submit(const void* descriptor)
{
    std::lock_guard<plat::Mutex> guard(JobQueueLock());
    if (m_commands.empty())
        return;
    const uint32_t slot = m_commandCursor;
    if (m_commandCursor != kCommandCount - 5)
        ++m_commandCursor;
    if (slot == 0) {
        ClearCommands();
        m_needsRestart = false;
    }
    m_commands[slot] = uint64_t(reinterpret_cast<uintptr_t>(descriptor)) & ~uint64_t(7);
}

// @func 0x0056E1F0 JobChain::Kick
void JobChain::Kick()
{
    if (m_commands.empty())
        return;
    const uint32_t slot = m_commandCursor;
    m_commandCursor = 0;
    // The console writes a "next" jump (command type 3) back to the list
    // head here, then signals the chain; on PC the list is just reset.
    m_commands[slot] = kCommandSync;
    ClearCommands();
    m_needsRestart = true;
}

// @func 0x0056DC64 JobChain::Shutdown
// The console joins the chain's SPURS workload and frees the descriptor
// pool, command list and its two DMA buffers.
void JobChain::Shutdown()
{
    std::lock_guard<plat::Mutex> guard(JobQueueLock());
    m_descriptors.clear();
    m_descriptors.shrink_to_fit();
    m_commands.clear();
    m_commands.shrink_to_fit();
    m_commandCursor = 0;
    m_descriptorCursor = 0;
    m_needsRestart = true;
}

// --- CPU jobs ---------------------------------------------------------------

namespace {

JobKernel g_kernels[size_t(JobProgram::Count)] = {};

// Context block sizes the SPU programs DMA in (from the starters' DMA lists).
constexpr uint32_t kOutlineEdgeContextSize = 0x10;
constexpr uint32_t kOutlineDrawContextSize = 0xE0;
constexpr uint32_t kVisibilityCullContextSize = 0xD90;
constexpr uint32_t kLevelDrawContextSize = 0x90;
constexpr uint32_t kParticleContextSize = 0xA0;
constexpr uint32_t kProcAnimParamsSize = 0x70;
constexpr uint32_t kShadowCasterParamsSize = 0x1D0;
constexpr uint32_t kClimbHighlightSearchSize = 0xB0;

void BuildArrayJob(JobDescriptor& job, JobProgram program, const ArrayJobArgs& args, uint32_t contextSize)
{
    job = JobDescriptor();
    job.program = program;
    const uint32_t bytes = (args.count && args.stride) ? *args.count * *args.stride : 0;
    job.AddBuffer(args.elements, bytes);
    job.AddBuffer(args.count, sizeof(uint32_t));
    job.AddBuffer(args.stride, sizeof(uint32_t));
    job.AddBuffer(args.context, contextSize);
}

// Runs a built job the way the chain would: under the queue lock, with the
// completion counter raised while it is outstanding.
void RunJob(JobDescriptor& job, std::atomic<uint32_t>* completion)
{
    std::lock_guard<plat::Mutex> guard(JobQueueLock());
    job.completion = completion;
    if (completion)
        completion->fetch_add(1);
    if (JobKernel kernel = g_kernels[size_t(job.program)])
        kernel(job);
    if (completion)
        completion->fetch_sub(1);
}

void StartArrayJob(JobProgram program, const ArrayJobArgs& args, uint32_t contextSize,
                   std::atomic<uint32_t>* completion)
{
    JobDescriptor job;
    BuildArrayJob(job, program, args, contextSize);
    RunJob(job, completion);
}

void StartBlockJob(JobProgram program, std::initializer_list<JobBuffer> buffers,
                   std::atomic<uint32_t>* completion)
{
    JobDescriptor job;
    job.program = program;
    for (const JobBuffer& buffer : buffers)
        job.AddBuffer(buffer.data, buffer.size);
    RunJob(job, completion);
}

} // namespace

void JobDescriptor::AddBuffer(const void* data, uint32_t size)
{
    if (bufferCount < kMaxBuffers)
        buffers[bufferCount++] = JobBuffer{data, size};
}

void RegisterJobKernel(JobProgram program, JobKernel kernel)
{
    if (program < JobProgram::Count)
        g_kernels[size_t(program)] = kernel;
}

ArrayJobArgs GetArrayJobArgs(const JobDescriptor& job)
{
    return ArrayJobArgs{job.buffers[0].data, static_cast<const uint32_t*>(job.buffers[1].data),
                        static_cast<const uint32_t*>(job.buffers[2].data), job.buffers[3].data};
}

// @func 0x0056E4C0 BuildOutlineEdgeJob
void BuildOutlineEdgeJob(JobDescriptor& job, const ArrayJobArgs& args)
{
    BuildArrayJob(job, JobProgram::OutlineEdges, args, kOutlineEdgeContextSize);
}

// @func 0x0056E610 StartOutlineEdgeJob
// NOTE: the console's caller raises the counter itself before starting.
void StartOutlineEdgeJob(const ArrayJobArgs& args, std::atomic<uint32_t>* completion)
{
    StartArrayJob(JobProgram::OutlineEdges, args, kOutlineEdgeContextSize, completion);
}

// @func 0x0056E710 BuildOutlineDrawJob
void BuildOutlineDrawJob(JobDescriptor& job, const ArrayJobArgs& args)
{
    BuildArrayJob(job, JobProgram::OutlineDraw, args, kOutlineDrawContextSize);
}

// @func 0x0056E854 StartOutlineDrawJob
// The console counts the job on the context's pending counter (+0xD0).
void StartOutlineDrawJob(const ArrayJobArgs& args, std::atomic<uint32_t>* completion)
{
    StartArrayJob(JobProgram::OutlineDraw, args, kOutlineDrawContextSize, completion);
}

// @func 0x0056E970 BuildVisibilityCullJob
void BuildVisibilityCullJob(JobDescriptor& job, const ArrayJobArgs& args)
{
    BuildArrayJob(job, JobProgram::VisibilityCull, args, kVisibilityCullContextSize);
}

// @func 0x0056EA8C StartVisibilityCullJob
void StartVisibilityCullJob(const ArrayJobArgs& args, std::atomic<uint32_t>* completion)
{
    StartArrayJob(JobProgram::VisibilityCull, args, kVisibilityCullContextSize, completion);
}

// @func 0x0056EBB8 BuildLevelDrawJob
void BuildLevelDrawJob(JobDescriptor& job, const ArrayJobArgs& args)
{
    BuildArrayJob(job, JobProgram::LevelDraw, args, kLevelDrawContextSize);
}

// @func 0x0056EC80 StartLevelDrawJob
void StartLevelDrawJob(const ArrayJobArgs& args, std::atomic<uint32_t>* completion)
{
    StartArrayJob(JobProgram::LevelDraw, args, kLevelDrawContextSize, completion);
}

// @func 0x0056ED88 StartSceneDrawJob
// No DMA list: the two arguments travel in the descriptor itself.
void StartSceneDrawJob(const void* records, const void* params, std::atomic<uint32_t>* completion)
{
    StartBlockJob(JobProgram::SceneDraw, {JobBuffer{records, 0}, JobBuffer{params, 0}}, completion);
}

// @func 0x0056EEF0 BuildParticleJob
void BuildParticleJob(JobDescriptor& job, const ArrayJobArgs& args)
{
    BuildArrayJob(job, JobProgram::Particles, args, kParticleContextSize);
}

// @func 0x0056F050 StartParticleJob
void StartParticleJob(const ArrayJobArgs& args, std::atomic<uint32_t>* completion)
{
    StartArrayJob(JobProgram::Particles, args, kParticleContextSize, completion);
}

// @func 0x0056F158 StartProcAnimJob
// The manager's first 0x70 bytes go to the SPU; its pending counter
// (+0x50 on the console) tracks the job.
void StartProcAnimJob(const void* manager, std::atomic<uint32_t>* completion)
{
    StartBlockJob(JobProgram::ProcAnim, {JobBuffer{manager, kProcAnimParamsSize}}, completion);
}

// @func 0x0056F430 StartShadowCasterJob
void StartShadowCasterJob(const void* records, const void* params, std::atomic<uint32_t>* completion)
{
    StartBlockJob(JobProgram::ShadowCasters,
                  {JobBuffer{records, 0}, JobBuffer{params, kShadowCasterParamsSize}}, completion);
}

// @func 0x004567A8 BuildClimbHighlightJob
// The search block is the job's one input; the completion counter (when
// there is one) travels with it so the job can release it.
void BuildClimbHighlightJob(JobDescriptor& job, const void* search, std::atomic<uint32_t>* completion)
{
    job = JobDescriptor();
    job.program = JobProgram::ClimbHighlights;
    job.AddBuffer(search, kClimbHighlightSearchSize);
    job.completion = completion;
}

// @func 0x0045685C StartClimbHighlightJob
void StartClimbHighlightJob(const void* search, std::atomic<uint32_t>* completion)
{
    JobDescriptor job;
    BuildClimbHighlightJob(job, search, completion);
    RunJob(job, completion);
}

} // namespace ape
