// hkpBroadPhase base and hkMultiThreadCheck; see hkBroadPhaseBase.h.
#include "middleware/havok/hkBroadPhaseBase.h"

#include <algorithm>

namespace hk {

bool MultiThreadCheck::s_checkingEnabled = true;

// @func 0x007F039C hkMultiThreadCheck::enableChecks
void MultiThreadCheck::enableChecks()
{
    if (isEnabled() && s_checkingEnabled)
        return;
    m_markCount = 0;
    m_threadId = kUnmarked;
}

// @func 0x007F0388 hkMultiThreadCheck::disableChecks
void MultiThreadCheck::disableChecks()
{
    m_markCount |= kDisabledBit;
}

// Single-threaded until enableMultiThreading: no lock, thread check off.
// @func 0x008ED310 hkpBroadPhase::hkpBroadPhase
BroadPhaseBase::BroadPhaseBase(std::uint16_t type, std::uint16_t handleSize, std::uint32_t caps)
    : m_type(type), m_handleSize(handleSize), m_caps(caps)
{
    m_multiThreadCheck.m_threadId = MultiThreadCheck::kUnmarked;
    m_multiThreadCheck.m_markCount = MultiThreadCheck::kDisabledBit;
    m_multiThreadCheck.disableChecks();
}

// The lock (if any) goes with the broad phase.
// @func 0x008ED520 hkpBroadPhase::~hkpBroadPhase
// @func 0x008ED37C hkpBroadPhase::~hkpBroadPhase (base object copy)
// @func 0x008ED428 hkpBroadPhase::~hkpBroadPhase (deleting)
BroadPhaseBase::~BroadPhaseBase() = default;

// NOTE: the spin count of the console lightweight mutex has no meaning for the
// port's mutex.
// @func 0x008ED1F4 hkpBroadPhase::enableMultiThreading
void BroadPhaseBase::enableMultiThreading(int spinCount)
{
    (void)spinCount;
    if (m_criticalSection)
        return;
    m_criticalSection = std::make_unique<CriticalSection>();
    m_multiThreadCheck.enableChecks();
}

// @func 0x008ED134 hkpBroadPhase::lockImplementation
void BroadPhaseBase::lock()
{
    if (m_criticalSection)
        m_criticalSection->enter();
}

// @func 0x008ED0D0 hkpBroadPhase::unlockImplementation
void BroadPhaseBase::unlock()
{
    if (m_criticalSection)
        m_criticalSection->leave();
}

// @func 0x00928A48 hkpEntity::setBoundingVolumeData from an AABB (hkAabbUtil::convertAabbToUint32)
void setBoundingVolumeFromAabb(const float aabbMin[4], const float aabbMax[4], const BroadPhaseQuantization& frame,
                               BoundingVolumeData& out)
{
    // The largest float below 2^31 that survives the integer conversion.
    static constexpr float kMaxCoordinate = 2147352576.0f;
    auto quantise = [](float value, float offset, float scale) {
        const float q = std::clamp((value + offset) * scale, 0.0f, kMaxCoordinate);
        return static_cast<std::uint32_t>(q);
    };
    for (int axis = 0; axis < 3; ++axis) {
        out.min[axis] = quantise(aabbMin[axis], frame.offsetLow[axis], frame.scale[axis]);
        out.max[axis] = quantise(aabbMax[axis], frame.offsetHigh[axis], frame.scale[axis]);
        out.expansionMin[axis] = 0;
        out.expansionMax[axis] = 0;
    }
    out.expansionShift = 0;
    out.padding = 0;
}

} // namespace hk
