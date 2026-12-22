#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkReferenceBatch.h"
#include "middleware/havok/hkMemory.h"

#include <mutex>

namespace hk {

namespace {
ReferencedObject::LockMode s_lockMode = ReferencedObject::LockMode::None;

// The process-wide reference-count lock, created on first use (on the console by the
// singleton list hkBaseSystem::init walks).
// @func 0x007D4648 hkReferencedObjectLock singleton creation
std::recursive_mutex& referenceLock()
{
    static std::recursive_mutex lock;
    return lock;
}
} // namespace

// @func 0x007D4768 hkReferencedObject::setLockMode
void ReferencedObject::setLockMode(LockMode mode) { s_lockMode = mode; }

// @func 0x007D4B44 hkReferencedObject::lockAll
void ReferencedObject::lockAll() { referenceLock().lock(); }

// @func 0x007D4A94 hkReferencedObject::unlockAll
void ReferencedObject::unlockAll() { referenceLock().unlock(); }

// @func 0x007D44F0 hkReferencedObject::addReferenceLockUnchecked
void ReferencedObject::addReferenceLockUnchecked() const
{
    if (isCounted())
        ++m_referenceCount;
}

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

// @func 0x007D450C hkReferencedObject::removeReferenceLockUnchecked
void ReferencedObject::removeReferenceLockUnchecked() const
{
    if (isCounted() && --m_referenceCount == 0)
        delete this;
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

// The lock is taken once around the whole batch.
// @func 0x007D4C70 hkReferencedObject::addReferences
void addReferences(const ReferencedObject* const* objects, int count, int stride)
{
    std::unique_lock<std::recursive_mutex> guard(referenceLock(), std::defer_lock);
    if (s_lockMode == ReferencedObject::LockMode::Auto)
        guard.lock();
    const char* cursor = reinterpret_cast<const char*>(objects);
    for (int i = 0; i < count; ++i, cursor += stride)
        (*reinterpret_cast<const ReferencedObject* const*>(cursor))->addReferenceLockUnchecked();
}

// NOTE: the original takes the reference lock once around the whole batch;
// removeReference locks per object, which is equivalent with a recursive lock.
// @func 0x007D50F0 hkReferencedObject::removeReferences
void removeReferences(const ReferencedObject* const* objects, int count, int stride)
{
    const char* cursor = reinterpret_cast<const char*>(objects);
    for (int i = 0; i < count; ++i, cursor += stride)
        (*reinterpret_cast<const ReferencedObject* const*>(cursor))->removeReference();
}

// @func 0x00A7EF48 hkRefPtr<T>::operator=
// @func 0x0090CA30 hkpLimitedHingeConstraintData::setMotor
// @func 0x0090E9FC hkpPointToPathConstraintData::setPath
// NOTE: the next two are attributed through their vtables; the member names are guesses.
// @func 0x007EE42C hkSimpleLocalFrame::setGroup
// @func 0x00923E8C hkpMotion vtable setter of the counted member at +0x118
void assignReference(const ReferencedObject*& slot, const ReferencedObject* value)
{
    if (value)
        value->addReference();
    if (slot)
        slot->removeReference();
    slot = value;
}

void* ReferencedObject::allocate(std::size_t size)
{
    if (MemoryRouter* router = MemoryRouter::getInstancePtr())
        return router->heap().blockAlloc(static_cast<int>(size));
    return ::operator new(size);
}

void ReferencedObject::operator delete(void* p, std::size_t size)
{
    if (MemoryRouter* router = MemoryRouter::getInstancePtr())
        router->heap().blockFree(p, static_cast<int>(size));
    else
        ::operator delete(p);
}

} // namespace hk
