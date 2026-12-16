// hkCriticalSection; see hkCriticalSection.h.
#include "middleware/havok/hkCriticalSection.h"

namespace hk {

// @func 0x007E2E80 hkCriticalSection::enter
void CriticalSection::enter()
{
    const std::thread::id self = std::this_thread::get_id();
    if (m_owner.load() == self) {
        ++m_recursion;
        return;
    }
    m_mutex.lock();
    m_owner.store(self);
    m_recursion = 1;
}

// @func 0x007E2F58 hkCriticalSection::leave
void CriticalSection::leave()
{
    if (--m_recursion != 0)
        return;
    m_owner.store(std::thread::id{});
    m_mutex.unlock();
}

// @func 0x0092D4B0 hkpWorld::lockForConstraintUpdate
// @func 0x0092ED00 hkpWorld::lockForConstraintUpdate (second copy)
void WorldConstraintSection::lockForConstraintUpdate()
{
    if (m_modifyConstraintCriticalSection)
        m_modifyConstraintCriticalSection->enter();
}

// @func 0x0092DB28 hkpWorld::unlockForConstraintUpdate
// @func 0x0092E958 hkpWorld::unlockForConstraintUpdate (second copy)
void WorldConstraintSection::unlockForConstraintUpdate()
{
    if (m_modifyConstraintCriticalSection)
        m_modifyConstraintCriticalSection->leave();
}

} // namespace hk
