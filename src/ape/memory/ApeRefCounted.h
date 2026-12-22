// openTIT - Intrusively reference counted engine object, the common base of the
// anim script objects and of every world object (ape::world::ApeBase).
#pragma once

#include <cstdint>

namespace ape {

// The count starts at 1 and the object deletes itself when Release() drops it
// to zero (world objects override Release() and hand themselves back to their
// instance lists instead).
class ApeRefCounted {
public:
    ApeRefCounted() = default;
    virtual ~ApeRefCounted();
    virtual void Release();

    void AddRef() { ++m_refCount; }
    int16_t GetRefCount() const { return m_refCount; }

    ApeRefCounted(const ApeRefCounted&) = delete;
    ApeRefCounted& operator=(const ApeRefCounted&) = delete;

protected:
    int16_t m_refCount = 1;
};

// Replaces a counted reference held in `slot`.
template <class T>
inline void AssignRef(T*& slot, T* value)
{
    if (value)
        value->AddRef();
    if (slot)
        slot->Release();
    slot = value;
}

} // namespace ape
