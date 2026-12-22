// hkSpuJobThreadPool's setup and the per-SPU timer (monitor stream) buffers it keeps.
// NOTE: the port runs no SPU jobs; these are kept so the console pool's setup and
// teardown have their counterparts. Member names follow the Havok 2011 SDK where the
// binary's strings do not give them.
#pragma once
#include <cstdint>
#include <vector>

namespace hk {

// hkSpuJobThreadPoolCinfo
struct SpuJobThreadPoolCinfo {
    static constexpr int kMaxPriorities = 8;

    // No SPURS instance yet, no SPUs, a 100 KB timer buffer per SPU, taskset named
    // "HavokSpursTaskset" running at priority 1 on every SPU.
    SpuJobThreadPoolCinfo();

    void* m_spurs = nullptr;                     // +0x00
    int m_maxNumSpus = 0;                        // +0x04
    int m_perSpuMonitorBufferSize = 0x19000;     // +0x08
    const char* m_spursTasksetName = nullptr;    // +0x0C
    std::uint8_t m_priorities[kMaxPriorities];   // +0x10
};

// One SPU's timer data: the region still free for new samples and the whole buffer.
struct SpuMonitorBuffer {
    struct Region {
        char* start = nullptr;
        char* end = nullptr;
        char* capacityEnd = nullptr;
        char* reserved = nullptr;
    };
    Region m_free;              // +0x00 where the next samples go
    Region m_buffer;            // +0x10 the whole allocation (start is the aligned block)
    char* m_bufferEnd = nullptr; // +0x20 one past the last byte of the allocation
    std::uint8_t pad24[0xC];
    bool m_hasSamples = false;  // +0x30

    // Allocates a 128-byte aligned buffer of the given size; the free region starts
    // out as the whole buffer.
    void allocate(int numBytes);
    // Forgets the recorded samples: the free region is the whole buffer again.
    void reset();
    // Returns the buffer to the heap it was aligned-allocated from.
    void freeStorage();
};

// The samples one processor recorded, as the profiler takes them (hkTimerData).
struct TimerData {
    const char* streamBegin = nullptr;
    const char* streamEnd = nullptr;
};

// The part of hkSpuJobThreadPool that owns the per-SPU timer buffers.
struct SpuJobThreadPoolTimers {
    static constexpr int kMaxSpus = 6;
    SpuMonitorBuffer* m_monitorBuffers[kMaxSpus] = {};   // +0x20

    // hkJobThreadPool::clearTimerData: resets every SPU's buffer.
    void clearTimerData();
    // hkJobThreadPool::appendTimerData: adds every SPU's recorded samples to `timers`.
    void appendTimerData(std::vector<TimerData>& timers) const;
};

// The SPURS instance the SPU helpers run on (set once by hkSpuUtil's constructor and
// read by the SPU-aware primitives). NOTE: always null on PC.
void setSpursInstance(void* spurs);
void* getSpursInstance();

} // namespace hk
