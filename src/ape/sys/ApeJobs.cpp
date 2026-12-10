// openTIT - Engine job queue front end.
#include "ape/sys/ApeJobs.h"

#include "platform/Platform.h"

#include <algorithm>
#include <cstring>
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

JobChain::JobChain()
    : m_descriptors(size_t(kDescriptorCount) * kDescriptorSize), m_commands(kCommandCount, kCommandSync)
{
}

// @func 0x0056E038 GetJobChain
JobChain& GetJobChain()
{
    static JobChain s_chain;
    return s_chain;
}

// @func 0x0056E048 JobChain::AllocDescriptor
void* JobChain::AllocDescriptor()
{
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
    const uint32_t slot = m_commandCursor;
    m_commandCursor = 0;
    // The console writes a "next" jump (command type 3) back to the list
    // head here, then signals the chain; on PC the list is just reset.
    m_commands[slot] = kCommandSync;
    ClearCommands();
    m_needsRestart = true;
}

} // namespace ape
