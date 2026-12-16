// openTIT - Engine job queue front end (SPU jobs on the console).
//
// On the PS3 the engine submits work to SPURS job chains through a shared
// dispatcher guarded by one lock. The PC build has no SPUs: jobs whose work
// is known run synchronously on the calling thread.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ape {

// Serialises access to the job dispatcher (0x0116B580 on the console).
void LockJobQueue();
void UnlockJobQueue();

enum JobMemcpyFlags : uint32_t {
    kJobMemcpy_Wait = 0x1,   // block until the copy has completed
};

// Copies `size` bytes from `src` to `dst`. Copies of up to 64 bytes are
// always done in place; larger ones were handed to an SPU DMA job.
void JobMemcpy(const void* src, void* dst, size_t size, uint32_t flags);

// The engine's SPURS job chain (console instance at 0x0116B600). Callers
// take 128-byte job descriptors from a pool, fill them in and append a
// "run job" command to the chain's command list; the list is terminated by
// sync markers that the SPU kernel spins on. The PC build keeps the same
// bookkeeping so descriptors and command slots behave alike, but nothing
// consumes the commands: work whose meaning is known is done in place by
// the submitting code instead.
// Interface of the engine's job queues (console vtable 0x00B24458).
class JobQueue {
public:
    // @func 0x007A5D3C JobQueue::~JobQueue
    // @func 0x007A5D4C JobQueue::~JobQueue (deleting)
    virtual ~JobQueue() = default;
    // Creates the queue's memory (and on the console its SPURS workload).
    virtual bool Init() = 0;
    virtual void Shutdown() = 0;
    virtual void* AllocDescriptor() = 0;
    virtual void Submit(const void* descriptor) = 0;
};

class JobChain : public JobQueue {
public:
    static constexpr uint32_t kDescriptorSize = 128;
    static constexpr uint32_t kDescriptorCount = 0x800;
    static constexpr uint32_t kCommandCount = 0x800;
    static constexpr uint64_t kCommandSync = 0x7F;   // idle / end-of-list marker

    JobChain() = default;
    ~JobChain() override;

    // Allocates the descriptor pool and the command list (sync markers).
    bool Init() override;
    // Hands out the next descriptor of the pool; once the pool is used up
    // the last descriptor is returned again.
    void* AllocDescriptor() override;
    // Appends a run-job command for `descriptor` (16-byte aligned address).
    // The first command of a frame clears the list to sync markers first.
    void Submit(const void* descriptor) override;
    // Ends the frame: terminates the list and resets the command cursor.
    void Kick();
    // Stops the chain and releases its descriptor pool and command list.
    void Shutdown() override;

    uint32_t CommandCount() const { return m_commandCursor; }

private:
    void ClearCommands();

    std::vector<uint8_t> m_descriptors;        // +0x200 descriptor pool
    std::vector<uint64_t> m_commands;          // +0x20C command list
    uint32_t m_commandCursor = 0;              // +0x210
    uint32_t m_descriptorCursor = 0;           // +0x214
    bool m_needsRestart = true;                // +0x218
};

// The engine-wide job chain.
JobChain& GetJobChain();
// The second, low-priority chain (0x0116B900 on the console) that runs
// background work on whatever SPU time the main chain leaves free.
JobChain& GetBackgroundJobChain();
// Brings both chains up (the console also created SPURS and the Edge zlib
// taskset there) / takes them down again.
void InitJobChains();
void ShutdownJobChains();

// --- CPU jobs ---------------------------------------------------------------
//
// The console's job starters (0x0056E4C0-0x0056F5BC) each fill a SPURS job
// descriptor for one SPU program: the program image, the DMA list of the
// input buffers (an element array, its count and stride words, a context
// block of fixed size) and the completion counter the SPU decrements when it
// is done. On the PC the same descriptor names a CPU kernel that the owning
// system registers; starting the job runs the kernel at once and then
// releases the completion counter, so waiting code sees a finished job.

enum class JobProgram : uint8_t {
    OutlineEdges,     // SPU image 0x00CE4C80: outline edge extraction
    OutlineDraw,      // 0x00DCDC80: outline line draw commands
    VisibilityCull,   // 0x00CFF580: level scene geometry/emitter culling
    LevelDraw,        // 0x00D43B00: level scene draw commands
    SceneDraw,        // 0x00E25000: scene draw record walk
    Particles,        // 0x00DA0980: particle emitter build
    ProcAnim,         // 0x00D73D80: procedural matrix animation advance
    ShadowCasters,    // 0x00D1xxxx: shadow caster gather
    ClimbHighlights,  // 0x00C36700: climb highlight spline search
    Count
};

// One input buffer of a job.
struct JobBuffer {
    const void* data = nullptr;
    uint32_t size = 0;
};

struct JobDescriptor {
    static constexpr uint32_t kMaxBuffers = 4;
    JobProgram program = JobProgram::Count;
    JobBuffer buffers[kMaxBuffers];
    uint32_t bufferCount = 0;
    // Decremented once the job has run (incremented when it is started).
    std::atomic<uint32_t>* completion = nullptr;

    void AddBuffer(const void* data, uint32_t size);
};

using JobKernel = void (*)(const JobDescriptor& job);
// Installs the CPU implementation of a job program (null removes it).
void RegisterJobKernel(JobProgram program, JobKernel kernel);

// Array job: `count` elements of `stride` bytes at `elements`, plus a context
// block. (The count and stride are passed by address, as the SPU DMAs them.)
struct ArrayJobArgs {
    const void* elements;
    const uint32_t* count;
    const uint32_t* stride;
    const void* context;
};
// Reads the arguments back out of an array job descriptor.
ArrayJobArgs GetArrayJobArgs(const JobDescriptor& job);

void BuildOutlineEdgeJob(JobDescriptor& job, const ArrayJobArgs& args);
void BuildOutlineDrawJob(JobDescriptor& job, const ArrayJobArgs& args);
void BuildVisibilityCullJob(JobDescriptor& job, const ArrayJobArgs& args);
void BuildLevelDrawJob(JobDescriptor& job, const ArrayJobArgs& args);
void BuildParticleJob(JobDescriptor& job, const ArrayJobArgs& args);

// Starters: build the job under the job queue lock and run it. `completion`
// is the counter the waiting side polls (may be null).
void StartOutlineEdgeJob(const ArrayJobArgs& args, std::atomic<uint32_t>* completion);
void StartOutlineDrawJob(const ArrayJobArgs& args, std::atomic<uint32_t>* completion);
void StartVisibilityCullJob(const ArrayJobArgs& args, std::atomic<uint32_t>* completion);
void StartLevelDrawJob(const ArrayJobArgs& args, std::atomic<uint32_t>* completion);
void StartParticleJob(const ArrayJobArgs& args, std::atomic<uint32_t>* completion);
// Single-block jobs: one parameter block of the program's size.
void StartSceneDrawJob(const void* records, const void* params, std::atomic<uint32_t>* completion);
void StartProcAnimJob(const void* manager, std::atomic<uint32_t>* completion);
void StartShadowCasterJob(const void* records, const void* params, std::atomic<uint32_t>* completion);
// Climb highlight search: one 0xB0-byte search block.
void BuildClimbHighlightJob(JobDescriptor& job, const void* search, std::atomic<uint32_t>* completion);
void StartClimbHighlightJob(const void* search, std::atomic<uint32_t>* completion);

} // namespace ape
