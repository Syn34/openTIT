// hkMonitorStream; see hkMonitorStream.h.
#include "middleware/havok/hkMonitorStream.h"

#include <new>

namespace hk {

namespace {
thread_local MonitorStream* t_monitorStream = nullptr;
} // namespace

MonitorStream* MonitorStream::getInstance() { return t_monitorStream; }

// NOTE: the game never records timers, so nothing calls this; it is the counterpart quit()
// needs and has no address of its own.
void MonitorStream::create(int numBytes)
{
    MemoryAllocator& alloc = MemoryRouter::getInstance().debug();
    auto* stream = new (alloc.blockAlloc(int(sizeof(MonitorStream)))) MonitorStream();
    stream->m_start = static_cast<char*>(alloc.bufAlloc(numBytes));
    stream->m_end = stream->m_start;
    stream->m_capacity = stream->m_start + numBytes;
    stream->m_bufferSize = numBytes;
    stream->m_isBufferAllocated = true;
    t_monitorStream = stream;
}

// @func 0x007D4338 hkMonitorStream::quit
void MonitorStream::quit()
{
    MonitorStream* stream = t_monitorStream;
    if (!stream)
        return;
    MemoryAllocator& alloc = MemoryRouter::getInstance().debug();
    if (stream->m_start && stream->m_isBufferAllocated)
        alloc.bufFree(stream->m_start, stream->m_bufferSize);
    alloc.blockFree(stream, int(sizeof(MonitorStream)));
    t_monitorStream = nullptr;
}

} // namespace hk
