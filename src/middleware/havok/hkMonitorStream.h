// hkMonitorStream: the per-thread buffer the performance timers write into.
#pragma once
#include "middleware/havok/hkMemory.h"

namespace hk {

class MonitorStream {
public:
    // The calling thread's stream, or null while it does not record timers.
    static MonitorStream* getInstance();
    // Gives the calling thread a stream with a buffer of `numBytes` from the debug heap.
    static void create(int numBytes);
    // Releases the calling thread's stream and its buffer.
    static void quit();

    char* begin() const { return m_start; }
    char* end() const { return m_end; }

private:
    char* m_start = nullptr;
    char* m_end = nullptr;
    char* m_capacity = nullptr;
    int m_bufferSize = 0;
    bool m_isBufferAllocated = false;   // false for a buffer the caller lent
};

} // namespace hk
