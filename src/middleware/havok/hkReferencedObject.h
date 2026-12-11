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

    void addReference() const;
    void removeReference() const;

    int referenceCount() const { return m_referenceCount; }
    // Objects that live inside a loaded packfile have memSize 0 and are never counted
    // or freed individually.
    bool isCounted() const { return m_memSizeAndFlags != 0; }

protected:
    std::uint16_t m_memSizeAndFlags = 0xffff;
    mutable std::int16_t m_referenceCount = 1;
};

} // namespace hk
