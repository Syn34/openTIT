// hkReferencedObject: intrusive reference counting for Havok objects.
#pragma once
#include <cstdint>

#include "middleware/havok/hkTypeInfo.h"

namespace hk {

class ReferencedObject : public BaseObject {
public:
    // How reference counts are updated: plain (single threaded) or under a global lock.
    enum class LockMode { None, Auto };
    static void setLockMode(LockMode mode);
    // Holds the global reference-count lock across several operations.
    static void lockAll();
    static void unlockAll();
    // addReference for callers that already hold the lock (or run single-threaded).
    void addReferenceLockUnchecked() const;

    void addReference() const;
    void removeReference() const;
    // removeReference for callers that already hold the lock (or run single-threaded).
    void removeReferenceLockUnchecked() const;

    int referenceCount() const { return m_referenceCount; }
    // Objects that live inside a loaded packfile have memSize 0 and are never counted
    // or freed individually.
    bool isCounted() const { return m_memSizeAndFlags != 0; }

    // The deleting destructor of a subclass with a trivial destructor: destroys
    // the object and returns its m_memSizeAndFlags bytes to the heap allocator.
    static void deleteWithTrivialDestructor(ReferencedObject* object);
    // The complete-object destructor of such a subclass (no storage released).
    static void destroyWithTrivialDestructor(ReferencedObject* object);

protected:
    std::uint16_t m_memSizeAndFlags = 0xffff;
    mutable std::int16_t m_referenceCount = 1;
};

// Replaces a counted reference held in `slot`: the new object gains a reference
// before the old one loses its own (safe when both are the same object). This is
// hkRefPtr<T>::operator= and the reference-holding member setters built on it.
void assignReference(const ReferencedObject*& slot, const ReferencedObject* value);

template <class T>
class RefPtr {
public:
    RefPtr() = default;
    ~RefPtr() { if (m_ptr) m_ptr->removeReference(); }
    RefPtr(const RefPtr&) = delete;
    RefPtr& operator=(const RefPtr&) = delete;
    RefPtr& operator=(T* p)
    {
        const ReferencedObject* slot = m_ptr;
        assignReference(slot, p);
        m_ptr = p;
        return *this;
    }
    T* get() const { return m_ptr; }

private:
    T* m_ptr = nullptr;
};

} // namespace hk
