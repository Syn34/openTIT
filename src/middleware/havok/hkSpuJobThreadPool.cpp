// hkSpuJobThreadPool setup and timer buffers; see hkSpuJobThreadPool.h.
#include "middleware/havok/hkSpuJobThreadPool.h"

#include <cstring>

#include "middleware/havok/hkMemory.h"

namespace hk {

// @func 0x007E2080 hkSpuJobThreadPoolCinfo::hkSpuJobThreadPoolCinfo
SpuJobThreadPoolCinfo::SpuJobThreadPoolCinfo() : m_spursTasksetName("HavokSpursTaskset")
{
    std::memset(m_priorities, 1, sizeof(m_priorities));
}

// @func 0x007FA3E4 hkSpuMonitorCache::allocateBuffer
void SpuMonitorBuffer::allocate(int numBytes)
{
    char* start = static_cast<char*>(alignedAlloc(MemoryRouter::getInstance().heap(), numBytes, 128));
    m_buffer.start = start;
    m_bufferEnd = start + numBytes;
    reset();
}

// @func 0x007FA3C8 hkSpuMonitorCache::reset (free region back to the whole buffer)
void SpuMonitorBuffer::reset()
{
    m_free = m_buffer;
    m_hasSamples = false;
}

// @func 0x007FA6F0 hkSpuMonitorCache::freeBuffer
void SpuMonitorBuffer::freeStorage()
{
    alignedFree(MemoryRouter::getInstance().heap(), m_buffer.start);
}

// @func 0x007E1AC4 hkSpuJobThreadPool::clearTimerData
void SpuJobThreadPoolTimers::clearTimerData()
{
    for (SpuMonitorBuffer* buffer : m_monitorBuffers)
        buffer->reset();
}

// The samples lie between the start of the buffer and the start of what is still free.
// @func 0x007E1B34 hkSpuJobThreadPool::appendTimerData
void SpuJobThreadPoolTimers::appendTimerData(std::vector<TimerData>& timers) const
{
    for (const SpuMonitorBuffer* buffer : m_monitorBuffers)
        timers.push_back({buffer->m_buffer.start, buffer->m_free.start});
}

namespace {
void* s_spursInstance = nullptr;
}

// @func 0x007FA7BC hkSpuUtil::setSpurs (global SPURS instance)
void setSpursInstance(void* spurs)
{
    s_spursInstance = spurs;
}

// @func 0x007FA7C8 hkSpuUtil::getSpurs (global SPURS instance)
void* getSpursInstance()
{
    return s_spursInstance;
}

} // namespace hk
