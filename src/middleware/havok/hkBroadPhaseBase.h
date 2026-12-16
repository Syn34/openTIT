// hkpBroadPhase's common part: type, handle size, capabilities, the debug
// multi-thread check and the optional lock that makes it safe to use from several
// threads (hkpBroadPhase::enableMultiThreading / lock / unlock), plus the
// hkMultiThreadCheck helper it uses.
#pragma once
#include <cstdint>
#include <memory>

#include "middleware/havok/hkCriticalSection.h"

namespace hk {

// hkMultiThreadCheck: debug read/write marker of an object. The port keeps the
// state only; markForRead / markForWrite checks are not run.
struct MultiThreadCheck {
    static constexpr std::uint32_t kUnmarked = 0xFFFFFFF1u;   // -0xF
    static constexpr std::uint16_t kDisabledBit = 0x8000;

    // Turns checking (back) on with no marks, unless it is already on.
    void enableChecks();
    // Turns checking off; marks are then ignored.
    void disableChecks();
    bool isEnabled() const { return (m_markCount & kDisabledBit) == 0; }

    // Whether the checks are wanted at all (global switch).
    static bool s_checkingEnabled;

    std::uint32_t m_threadId = kUnmarked;   // +0x0
    std::uint32_t m_stackTraceId = 0;       // +0x4
    std::uint16_t m_markCount = kDisabledBit;   // +0x8
};

// The broad phase's 32-bit quantisation frame (hkpBroadPhase m_offsetLow32bit,
// m_offsetHigh32bit, m_scale32).
struct BroadPhaseQuantization {
    float offsetLow[4];    // +0x80
    float offsetHigh[4];   // +0x90
    float scale[4];        // +0xA0
};

// hkpCollidable::BoundingVolumeData: an object's box in broad-phase integer space plus
// per-axis expansion bytes (used for swept objects; zero for a plain box).
struct BoundingVolumeData {
    std::uint32_t min[3];
    std::uint8_t expansionMin[3];
    std::uint8_t expansionShift;
    std::uint32_t max[3];
    std::uint8_t expansionMax[3];
    std::uint8_t padding;
};

// Quantises a world-space box (min, max) into `out`, clamped to the broad phase's
// integer range, with no expansion.
void setBoundingVolumeFromAabb(const float aabbMin[4], const float aabbMax[4], const BroadPhaseQuantization& frame,
                               BoundingVolumeData& out);

class BroadPhaseBase {
public:
    BroadPhaseBase(std::uint16_t type, std::uint16_t handleSize, std::uint32_t caps);
    virtual ~BroadPhaseBase();

    // Gives the broad phase a lock (once) and turns its thread check on.
    void enableMultiThreading(int spinCount);
    // Recursive: the owning thread may lock again. No-ops without a lock.
    void lock();
    void unlock();

    std::uint16_t m_type;           // +0x08
    std::uint16_t m_handleSize;     // +0x0A
    std::uint32_t m_caps;           // +0x0C
    MultiThreadCheck m_multiThreadCheck;   // +0x10
    std::unique_ptr<CriticalSection> m_criticalSection;   // +0x1C
};

} // namespace hk
