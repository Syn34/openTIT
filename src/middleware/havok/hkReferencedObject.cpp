#include "middleware/havok/hkReferencedObject.h"

#include <mutex>

namespace hk {

namespace {
ReferencedObject::LockMode s_lockMode = ReferencedObject::LockMode::None;

std::recursive_mutex& referenceLock()
{
    static std::recursive_mutex lock;
    return lock;
}
} // namespace

void ReferencedObject::setLockMode(LockMode mode) { s_lockMode = mode; }

// @func 0x007D48C4 hkReferencedObject::addReference
void ReferencedObject::addReference() const
{
    if (!isCounted())
        return;
    if (s_lockMode == LockMode::Auto) {
        std::lock_guard<std::recursive_mutex> guard(referenceLock());
        ++m_referenceCount;
    } else {
        ++m_referenceCount;
    }
}

// Dropping the last reference deletes the object (virtual destructor). The fast path
// for a count of one skips the lock: nobody else can be holding the object.
// @func 0x007D4EA8 hkReferencedObject::removeReference
void ReferencedObject::removeReference() const
{
    if (!isCounted())
        return;
    if (m_referenceCount == 1) {
        m_referenceCount = 0;
        delete this;
        return;
    }
    bool destroy = false;
    if (s_lockMode == LockMode::Auto) {
        std::lock_guard<std::recursive_mutex> guard(referenceLock());
        destroy = (m_referenceCount-- == 1);
    } else {
        destroy = (m_referenceCount-- == 1);
    }
    if (destroy)
        delete this;
}

} // namespace hk
