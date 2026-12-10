// openTIT - Engine job queue front end (SPU jobs on the console).
//
// On the PS3 the engine submits work to SPURS job chains through a shared
// dispatcher guarded by one lock. The PC build has no SPUs: jobs whose work
// is known run synchronously on the calling thread.
#pragma once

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
class JobChain {
public:
    static constexpr uint32_t kDescriptorSize = 128;
    static constexpr uint32_t kDescriptorCount = 0x800;
    static constexpr uint32_t kCommandCount = 0x800;
    static constexpr uint64_t kCommandSync = 0x7F;   // idle / end-of-list marker

    JobChain();

    // Hands out the next descriptor of the pool; once the pool is used up
    // the last descriptor is returned again.
    void* AllocDescriptor();
    // Appends a run-job command for `descriptor` (16-byte aligned address).
    // The first command of a frame clears the list to sync markers first.
    void Submit(const void* descriptor);
    // Ends the frame: terminates the list and resets the command cursor.
    void Kick();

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

} // namespace ape
